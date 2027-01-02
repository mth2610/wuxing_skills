#include "core/liquid/liquid_capture_cpu.h"
#include "core/resource_manager.h"
#include "raymath.h"
#include "rlgl.h"
#include <stddef.h>
#include <stdint.h>

#define LIQUID_CAPTURE_CPU_VERTEX_CAPACITY (LIQUID_CAPTURE_CPU_MAX_INSTANCES * 4)
#if LIQUID_CAPTURE_CPU_VERTEX_CAPACITY > 65536
#error "Liquid capture exceeds the uint16 index range"
#endif
/* rlvk's canonical mesh streams have fixed strides. Keep planar attributes in
 * one persistent buffer; an interleaved stride is not a supported backend path. */
typedef struct LiquidCaptureCPUVertices
{
    Vector3 position[LIQUID_CAPTURE_CPU_VERTEX_CAPACITY];
    Vector2 ndc[LIQUID_CAPTURE_CPU_VERTEX_CAPACITY];
    Vector4 radii[LIQUID_CAPTURE_CPU_VERTEX_CAPACITY];
} LiquidCaptureCPUVertices;

static LiquidCaptureCPUVertices s_vertices;
static unsigned int s_vao, s_vbo, s_ebo;
static Shader s_shader;
static bool s_ready;
static int s_preparedCount, s_vertexCount;
static Matrix s_projection, s_inverseProjection, s_viewToWorld;
static int s_orthographic;
static Texture2D s_frontDepth;

void LiquidCaptureCPU_SetFrontDepth(Texture2D frontDepth) { s_frontDepth = frontDepth; }

static struct
{
    int projection, inverseProjection, viewToWorld, orthographic, backDepth, frontDepth, matchMaterial;
} s_uniform;

static void LiquidCaptureCPU_Attribute(unsigned int location, int components, size_t offset)
{
    rlSetVertexAttribute(location, components, RL_FLOAT, false, 0, (int)offset);
    rlEnableVertexAttribute(location);
}

bool LiquidCaptureCPU_Init(void)
{
    if (s_ready)
        return true;
    s_shader = ResourceManager_LoadShader("core/liquid/shaders/liquid_capture_ellipsoid.vs",
                                          "core/liquid/shaders/liquid_capture_ellipsoid.fs");
    if (!s_shader.id || s_shader.id == rlGetShaderIdDefault())
        return false;
    s_uniform.projection = GetShaderLocation(s_shader, "u_projection");
    s_uniform.inverseProjection = GetShaderLocation(s_shader, "u_inverseProjection");
    s_uniform.viewToWorld = GetShaderLocation(s_shader, "u_viewToWorld");
    s_uniform.orthographic = GetShaderLocation(s_shader, "u_orthographic");
    s_uniform.backDepth = GetShaderLocation(s_shader, "u_backDepth");
    s_uniform.frontDepth = GetShaderLocation(s_shader, "u_frontDepthTex");
    s_uniform.matchMaterial = GetShaderLocation(s_shader, "u_matchFrontMaterial");
    if (s_uniform.projection < 0 || s_uniform.inverseProjection < 0 ||
        s_uniform.viewToWorld < 0 || s_uniform.orthographic < 0 || s_uniform.backDepth < 0)
        return false;
    s_vao = rlLoadVertexArray();
    if (!s_vao)
        return false;
    rlEnableVertexArray(s_vao);
    s_vbo = rlLoadVertexBuffer(NULL, sizeof(s_vertices), true);
    if (!s_vbo)
    {
        rlDisableVertexArray();
        rlUnloadVertexArray(s_vao);
        s_vao = 0;
        return false;
    }
    rlEnableVertexBuffer(s_vbo);
    LiquidCaptureCPU_Attribute(0, 3, offsetof(LiquidCaptureCPUVertices, position));
    LiquidCaptureCPU_Attribute(1, 2, offsetof(LiquidCaptureCPUVertices, ndc));
    LiquidCaptureCPU_Attribute(4, 4, offsetof(LiquidCaptureCPUVertices, radii));
    /* Each splat has four unique corners. The front and back passes share
     * this immutable index buffer and the same four-vertex upload. */
    uint16_t indices[LIQUID_CAPTURE_CPU_MAX_INSTANCES * 6];
    for (int i = 0; i < LIQUID_CAPTURE_CPU_MAX_INSTANCES; ++i)
    {
        const int base = 4 * i;
        const int offset = 6 * i;
        indices[offset] = indices[offset + 3] = (uint16_t)base;
        indices[offset + 1] = (uint16_t)(base + 1);
        indices[offset + 2] = indices[offset + 4] = (uint16_t)(base + 2);
        indices[offset + 5] = (uint16_t)(base + 3);
    }
    s_ebo = rlLoadVertexBufferElement(indices, sizeof(indices), false);
    if (s_ebo) rlEnableVertexBufferElement(s_ebo);
    rlDisableVertexBuffer();
    rlDisableVertexArray();
    if (!s_ebo)
    {
        LiquidCaptureCPU_Unload();
        return false;
    }
    s_ready = true;
    return true;
}

void LiquidCaptureCPU_Unload(void)
{
    if (s_ebo)
        rlUnloadVertexBuffer(s_ebo);
    if (s_vbo)
        rlUnloadVertexBuffer(s_vbo);
    if (s_vao)
        rlUnloadVertexArray(s_vao);
    s_ebo = s_vbo = s_vao = 0;
    s_shader = (Shader){0};
    s_frontDepth = (Texture2D){0};
    s_orthographic = 0;
    s_ready = false;
    s_preparedCount = s_vertexCount = 0;
}

/* Tangents of a projected world-axis ellipsoid. For t = coord/w + delta,
 * the tangent condition is (delta*w)^2 = |axis - t*wAxis|^2. Solve in
 * delta to retain precision for small particles far from the screen centre. */
static inline void LiquidCaptureCPU_Tangents(float coord, Vector3 axis, Vector3 wAxis,
                                            float invW, float invDen, float *lo, float *hi)
{
    float t = coord * invW;
    Vector3 r = Vector3Subtract(axis, Vector3Scale(wAxis, t));
    float shift = -Vector3DotProduct(r, wAxis) * invDen;
    float halfWidth = sqrtf(shift * shift + Vector3LengthSqr(r) * invDen);
    *lo = (t + shift) - halfWidth;
    *hi = (t + shift) + halfWidth;
}

static bool LiquidCaptureCPU_SplatBounds(Vector3 p, Vector3 r, Matrix vp, Vector4 *out)
{
    Vector4 c = LiquidCaptureCPU_Transform4(vp, (Vector4){p.x,p.y,p.z,1.0f});
    if (!isfinite(c.x) || !isfinite(c.y) || !isfinite(c.z) || !isfinite(c.w)) return false;
    Vector3 w = {vp.m3*r.x, vp.m7*r.y, vp.m11*r.z};
    Vector3 z = {vp.m2*r.x, vp.m6*r.y, vp.m10*r.z};
    /* Test near and far planes without dividing by a possibly negative w. */
    float nearGap = c.z + c.w, farGap = c.w - c.z;
    if ((nearGap < 0.0f && nearGap*nearGap > Vector3LengthSqr(Vector3Add(w,z))) ||
        (farGap < 0.0f && farGap*farGap > Vector3LengthSqr(Vector3Subtract(w,z)))) return false;
    float den = c.w*c.w - Vector3LengthSqr(w);
    if (c.w <= 1e-5f || den <= 1e-5f*c.w*c.w || !isfinite(den))
        return LiquidCaptureCPU_ProjectBoundsVP(p,r,vp,out);
    float invW = 1.0f/c.w, invDen = 1.0f/den;
    Vector3 x = {vp.m0*r.x, vp.m4*r.y, vp.m8*r.z};
    Vector3 y = {vp.m1*r.x, vp.m5*r.y, vp.m9*r.z};
    Vector4 b;
    LiquidCaptureCPU_Tangents(c.x,x,w,invW,invDen,&b.x,&b.z);
    LiquidCaptureCPU_Tangents(c.y,y,w,invW,invDen,&b.y,&b.w);
    const float pad = 8e-6f;
    if (b.z < -1.0f-pad || b.x > 1.0f+pad || b.w < -1.0f-pad || b.y > 1.0f+pad) return false;
    *out = (Vector4){fmaxf(-1.0f,b.x-pad),fmaxf(-1.0f,b.y-pad),
                     fminf(1.0f,b.z+pad),fminf(1.0f,b.w+pad)};
    return out->x < out->z && out->y < out->w;
}

int LiquidCaptureCPU_Prepare(const LiquidCaptureCPUInstance *instances, int count,
                             Matrix view, Matrix projection)
{
    /* Quad corners: 0=(minX,minY), 1=(maxX,minY), 2=(maxX,maxY), 3=(minX,maxY).
     * NDC goes directly to clip space. Pack the slot in the unused radius lane. */
    s_preparedCount = s_vertexCount = 0;
    if (!s_ready || !instances || count <= 0)
        return 0;
    if (count > LIQUID_CAPTURE_CPU_MAX_INSTANCES)
        count = LIQUID_CAPTURE_CPU_MAX_INSTANCES;

    s_projection = projection;
    s_inverseProjection = MatrixInvert(projection);
    s_viewToWorld = MatrixInvert(view);
    s_orthographic = fabsf(projection.m15 - 1.0f) < 1e-6f;

    Matrix viewProj = LiquidCaptureCPU_MulMat4(projection, view);
    for (int i = 0; i < count; ++i)
    {
        const LiquidCaptureCPUInstance *instance = &instances[i];
        if (!(instance->radii.x > 1e-5f && instance->radii.y > 1e-5f && instance->radii.z > 1e-5f) ||
            !isfinite(instance->radii.x) || !isfinite(instance->radii.y) || !isfinite(instance->radii.z))
            continue;

        Vector4 bounds;
        if (!LiquidCaptureCPU_SplatBounds(instance->position, instance->radii, viewProj, &bounds))
            continue;

        Vector2 cornerNDC[4] = {
            {bounds.x, bounds.y},
            {bounds.z, bounds.y},
            {bounds.z, bounds.w},
            {bounds.x, bounds.w}};

        Vector3 p = instance->position;
        Vector3 centerView = {
            view.m0 * p.x + view.m4 * p.y + view.m8 * p.z + view.m12,
            view.m1 * p.x + view.m5 * p.y + view.m9 * p.z + view.m13,
            view.m2 * p.x + view.m6 * p.y + view.m10 * p.z + view.m14};
        Vector4 radii4 = {instance->radii.x, instance->radii.y, instance->radii.z, 0.0f};
        int matClamped = instance->material;
        if (matClamped < 0)
            matClamped = 0;
        if (matClamped > 255)
            matClamped = 255;
        radii4.w = (float)matClamped;

        int base = s_vertexCount;
        for (int vertex = 0; vertex < 4; ++vertex)
        {
            int v = base + vertex;
            s_vertices.position[v] = centerView;
            s_vertices.ndc[v] = cornerNDC[vertex];
            s_vertices.radii[v] = radii4;
        }
        s_vertexCount = base + 4;
        s_preparedCount++;
    }

    if (s_vertexCount > 0)
    {
        /* Upload only active planar sub-ranges unless nearly full, keeping
         * staging bandwidth minimal even at 4096-instance capacity. */
        if (s_vertexCount * 4 < LIQUID_CAPTURE_CPU_VERTEX_CAPACITY * 3)
        {
            int n = s_vertexCount;
            rlUpdateVertexBuffer(s_vbo, s_vertices.position, n * (int)sizeof(Vector3),
                                 (int)offsetof(LiquidCaptureCPUVertices, position));
            rlUpdateVertexBuffer(s_vbo, s_vertices.ndc, n * (int)sizeof(Vector2),
                                 (int)offsetof(LiquidCaptureCPUVertices, ndc));
            rlUpdateVertexBuffer(s_vbo, s_vertices.radii, n * (int)sizeof(Vector4),
                                 (int)offsetof(LiquidCaptureCPUVertices, radii));
        }
        else
        {
            rlUpdateVertexBuffer(s_vbo, &s_vertices, sizeof(s_vertices), 0);
        }
    }
    return s_preparedCount;
}

void LiquidCaptureCPU_Draw(bool backDepth)
{
    if (!s_ready || s_vertexCount <= 0)
        return;
    rlDrawRenderBatchActive();
    BeginShaderMode(s_shader);
    SetShaderValueMatrix(s_shader, s_uniform.projection, s_projection);
    SetShaderValueMatrix(s_shader, s_uniform.inverseProjection, s_inverseProjection);
    SetShaderValueMatrix(s_shader, s_uniform.viewToWorld, s_viewToWorld);
    SetShaderValue(s_shader, s_uniform.orthographic, &s_orthographic, SHADER_UNIFORM_INT);
    int back = backDepth ? 1 : 0;
    SetShaderValue(s_shader, s_uniform.backDepth, &back, SHADER_UNIFORM_INT);
    float match = (backDepth && s_frontDepth.id) ? 1.0f : 0.0f;
    if (s_uniform.matchMaterial >= 0)
        SetShaderValue(s_shader, s_uniform.matchMaterial, &match, SHADER_UNIFORM_FLOAT);
    int slot = 0;
    if (s_uniform.frontDepth >= 0)
        SetShaderValue(s_shader, s_uniform.frontDepth, &slot, SHADER_UNIFORM_INT);
    rlActiveTextureSlot(0);
    if (match > 0.5f)
        rlEnableTexture(s_frontDepth.id);
    rlEnableShader(s_shader.id);
    rlEnableVertexArray(s_vao);
    rlDrawVertexArrayElements(0, s_preparedCount * 6, NULL);
    rlDisableVertexArray();
    rlDisableShader();
    if (match > 0.5f)
        rlDisableTexture();
    EndShaderMode();
}

int LiquidCaptureCPU_GetPreparedCount(void) { return s_preparedCount; }