#include "core/liquid/liquid_mesh.h"
#include "core/liquid/liquid_surface.h"
#include "core/resource_manager.h"
#include "core/scene_targets.h"
#include "core/gfx_quality.h"
#include "core/vfx_render.h"
#include "environment/environment_system.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif
#define LM_TAU (6.28318530717958647692f)

#define LM_MAX_TUBE_STEPS 128
#define LM_MAX_TUBE_RINGS 32

static Shader s_lmShader = {0};
static bool s_lmShaderReady = false;
static Texture2D s_lmWaveTex = {0};

static int s_lmLocWorldFromShader = -1;
static int s_lmLocWaveTex = -1;
static int s_lmLocTime = -1;
static int s_lmLocViewPos = -1;
static int s_lmLocLightDir = -1;
static int s_lmLocInvRes = -1;
static int s_lmLocHasSnap = -1;
static int s_lmLocDeepColor = -1;
static int s_lmLocShallowColor = -1;
static int s_lmLocFoamColor = -1;
static int s_lmLocSunColor = -1;
static int s_lmLocSkyAmbient = -1;
static int s_lmLocGroundAmbient = -1;
static int s_lmLocWater = -1;
static int s_lmLocCamRight = -1;
static int s_lmLocCamUp = -1;
static int s_lmLocMatParams = -1;

static VFXRenderScope s_lmRenderScope = {0};
static bool s_lmDrawing = false;
static unsigned int s_lmBoundSceneTexId = 0;
static Vector3 s_lmCamPos = {0};
static Vector3 s_lmCamFwd = {0.0f, 0.0f, 1.0f};
static Vector3 s_lmCamRight = {1, 0, 0}, s_lmCamUp = {0, 1, 0};
static float s_lmHalfX = 1.2f, s_lmHalfY = 0.65f;
static float s_lmPlaneX = 1.6f, s_lmPlaneY = 1.2f;
static bool s_lmOrtho;
static Vector4 s_lmMaterial;

/* Scratch arrays for zero-allocation tube generation */
static LiquidMeshTubeSample s_lmSamples[LM_MAX_TUBE_STEPS + 1];
static Vector3 s_lmRingPos[2][LM_MAX_TUBE_RINGS + 1];
static Vector3 s_lmRingNrm[2][LM_MAX_TUBE_RINGS + 1];
static float s_lmRingU[2];
static float s_lmRingFoam[2];

static inline float LmClamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static inline float LmSmoothstep(float a, float b, float x)
{
    float t = LmClamp01((x - a) / fmaxf(b - a, 1e-6f));
    return t * t * (3.0f - 2.0f * t);
}

static inline unsigned char LmByte(float v)
{
    v = LmClamp01(v);
    return (unsigned char)(v * 255.0f + 0.5f);
}

static inline float LmHash01(uint32_t i)
{
    uint32_t h = (i + 657u) * 0x2a7f149bu;
    h = (h ^ (h >> 13)) * 0x45d9f3bu;
    h = (h ^ (h >> 15)) * 0x7feb352du;
    return (float)(h ^ (h >> 16)) * (1.0f / 4294967296.0f);
}

static inline Vector3 LmSafeNorm(Vector3 v, Vector3 fallback)
{
    float l2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (l2 > 1e-10f)
    {
        float inv = 1.0f / sqrtf(l2);
        return (Vector3){v.x * inv, v.y * inv, v.z * inv};
    }
    return fallback;
}

static inline float LmLodScale(void)
{
    GfxQuality q = GfxQuality_Get();
    if (q <= GFX_LOW) return 0.55f;
    if (q == GFX_MED) return 0.78f;
    return 1.0f;
}

static inline bool LmSphereVisible(Vector3 center, float radius)
{
    Vector3 toC = Vector3Subtract(center, s_lmCamPos);
    float z = Vector3DotProduct(toC, s_lmCamFwd);
    if (z < -radius - 0.5f || z > 135.0f + radius)
        return false;
    float scale = s_lmOrtho ? 1.0f : fmaxf(z, 0.0f);
    return fabsf(Vector3DotProduct(toC, s_lmCamRight)) <= scale * s_lmHalfX + radius * s_lmPlaneX + 1.2f &&
           fabsf(Vector3DotProduct(toC, s_lmCamUp)) <= scale * s_lmHalfY + radius * s_lmPlaneY + 1.2f;
}

static inline float LmDistLod(Vector3 center, float radius)
{
    if (s_lmOrtho) return LmLodScale();
    float dist = Vector3Distance(center, s_lmCamPos) - radius;
    float dScale = (dist <= 12.0f) ? 1.0f : (dist >= 55.0f ? 0.42f : (1.0f - 0.58f * ((dist - 12.0f) / 43.0f)));
    return LmLodScale() * dScale;
}

static void LiquidMesh_EnsureResources(void)
{
    if (!s_lmShaderReady || s_lmShader.id == 0)
    {
        s_lmShader = ResourceManager_LoadShader("core/liquid/shaders/liquid_mesh.vs",
                                                "core/liquid/shaders/liquid_mesh.fs");
        if (s_lmShader.id != 0 && s_lmShader.id != rlGetShaderIdDefault() && s_lmShader.locs)
        {
            s_lmShader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(s_lmShader, "matModel");
            s_lmShader.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(s_lmShader, "matNormal");
            s_lmLocWorldFromShader = GetShaderLocation(s_lmShader, "u_worldFromShaderSpace");
            s_lmLocWaveTex = GetShaderLocation(s_lmShader, "u_waveTex");
            s_lmLocTime = GetShaderLocation(s_lmShader, "u_time");
            s_lmLocViewPos = GetShaderLocation(s_lmShader, "viewPos");
            s_lmLocLightDir = GetShaderLocation(s_lmShader, "u_lightDir");
            s_lmLocInvRes = GetShaderLocation(s_lmShader, "u_invRes");
            s_lmLocHasSnap = GetShaderLocation(s_lmShader, "u_hasSceneSnap");
            s_lmLocDeepColor = GetShaderLocation(s_lmShader, "u_deepColor");
            s_lmLocShallowColor = GetShaderLocation(s_lmShader, "u_shallowColor");
            s_lmLocFoamColor = GetShaderLocation(s_lmShader, "u_foamColor");
            s_lmLocSunColor = GetShaderLocation(s_lmShader, "u_sunColor");
            s_lmLocSkyAmbient = GetShaderLocation(s_lmShader, "u_skyAmbient");
            s_lmLocGroundAmbient = GetShaderLocation(s_lmShader, "u_groundAmbient");
            s_lmLocWater = GetShaderLocation(s_lmShader, "u_waterOptics");
            s_lmLocCamRight = GetShaderLocation(s_lmShader, "u_camRight");
            s_lmLocCamUp = GetShaderLocation(s_lmShader, "u_camUp");
            s_lmLocMatParams = GetShaderLocation(s_lmShader, "u_matParams");

            BeginShaderMode(s_lmShader);
            int waveSlot = 1;
            if (s_lmLocWaveTex >= 0)
                SetShaderValue(s_lmShader, s_lmLocWaveTex, &waveSlot, SHADER_UNIFORM_INT);
            EndShaderMode();

            s_lmShaderReady = true;
        }
    }
    (void)LiquidMesh_GetWaveTexture();
}

Texture2D LiquidMesh_GetWaveTexture(void)
{
    if (s_lmWaveTex.id > 0)
        return s_lmWaveTex;

    const int n = 256;
    const int cells = n * n;
    float *hField = (float *)calloc((size_t)cells, sizeof(float));
    unsigned char *rgba = (unsigned char *)malloc((size_t)cells * 4u);
    float *tab = (float *)malloc((size_t)(128 * 128) * sizeof(float));
    if (!hField || !rgba || !tab)
    {
        free(hField);
        free(rgba);
        free(tab);
        return s_lmWaveTex;
    }

    for (int k = 4; k <= 128; k *= 2)
    {
        const int mask = k - 1;
        for (int i = 0; i < k * k; i++)
            tab[i] = LmHash01((uint32_t)(i + k * 133));
        const float amp = powf(4.0f / (float)k, 0.78f);
        const float scale = (float)k / (float)n;
        for (int y = 0; y < n; y++)
        {
            float v = (float)y * scale;
            int j0 = (int)v;
            float fy = v - (float)j0;
            float gy = fy * fy * (3.0f - 2.0f * fy);
            int r0 = (j0 & mask) * k;
            int r1 = ((j0 + 1) & mask) * k;
            int dstRow = y * n;
            for (int x = 0; x < n; x++)
            {
                float u = (float)x * scale;
                int i0 = (int)u;
                float fx = u - (float)i0;
                float gx = fx * fx * (3.0f - 2.0f * fx);
                int c0 = i0 & mask;
                int c1 = (i0 + 1) & mask;
                float h00 = tab[r0 + c0];
                float h10 = tab[r0 + c1];
                float h01 = tab[r1 + c0];
                float h11 = tab[r1 + c1];
                float h = (h00 + (h10 - h00) * gx) +
                          ((h01 + (h11 - h01) * gx) - (h00 + (h10 - h00) * gx)) * gy;
                hField[dstRow + x] += (h - 0.5f) * amp;
            }
        }
    }

    for (int y = 0; y < n; y++)
    {
        int yPrev = ((y - 1) & 255) * n;
        int yCurr = y * n;
        int yNext = ((y + 1) & 255) * n;
        for (int x = 0; x < n; x++)
        {
            int xPrev = (x - 1) & 255;
            int xNext = (x + 1) & 255;
            int idx = yCurr + x;
            float dhx = (hField[yCurr + xNext] - hField[yCurr + xPrev]) * 6.73f;
            float dhy = (hField[yNext + x] - hField[yPrev + x]) * 6.73f;
            rgba[idx * 4 + 0] = LmByte(0.5f + dhx);
            rgba[idx * 4 + 1] = LmByte(0.5f + dhy);
            rgba[idx * 4 + 2] = LmByte(0.5f + hField[idx] * 0.83f);
            rgba[idx * 4 + 3] = LmByte(LmHash01((uint32_t)(idx + 1245)));
        }
    }

    Image img = {
        .data = rgba,
        .width = n,
        .height = n,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    s_lmWaveTex = LoadTextureFromImage(img);
    if (s_lmWaveTex.id > 0)
    {
        GenTextureMipmaps(&s_lmWaveTex);
        SetTextureFilter(s_lmWaveTex, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(s_lmWaveTex, TEXTURE_WRAP_REPEAT);
    }

    free(hField);
    free(rgba);
    free(tab);
    return s_lmWaveTex;
}

static void LmEnsureSheetProfiles(void);

void LiquidMesh_Init(void)
{
    LiquidMesh_EnsureResources();
    LmEnsureSheetProfiles();
}

Shader LiquidMesh_GetShader(void)
{
    return s_lmShader;
}

void LiquidMesh_Unload(void)
{
    if (s_lmWaveTex.id > 0)
    {
        UnloadTexture(s_lmWaveTex);
        s_lmWaveTex = (Texture2D){0};
    }
    s_lmShader = (Shader){0};
    s_lmShaderReady = false;
    s_lmDrawing = false;
}

static void LiquidMesh_RebindSamplers(void)
{
    const unsigned int defTex = rlGetTextureIdDefault();
    rlActiveTextureSlot(1);
    rlEnableTexture(s_lmWaveTex.id > 0 ? s_lmWaveTex.id : defTex);
    rlActiveTextureSlot(0);
    rlSetTexture(s_lmBoundSceneTexId > 0 ? s_lmBoundSceneTexId : defTex);
}

bool LiquidMesh_Begin(Camera3D cam, float time, Color deepColor, Color shallowColor, Color foamColor)
{
    LiquidMesh_EnsureResources();
    if (!s_lmShaderReady || s_lmShader.id == 0)
        return false;

    const Texture2D sceneSnap = SceneTargets_GetSceneSnapshotTexture();
    const int hasSnap = (sceneSnap.id > 0) ? 1 : 0;
    s_lmBoundSceneTexId = hasSnap ? sceneSnap.id : rlGetTextureIdDefault();

    const int w = (sceneSnap.id > 0 && sceneSnap.width > 0)
                      ? sceneSnap.width
                      : (SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : GetScreenWidth());
    const int h = (sceneSnap.id > 0 && sceneSnap.height > 0)
                      ? sceneSnap.height
                      : (SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : GetScreenHeight());
    const Vector2 invRes = {1.0f / (float)(w > 1 ? w : 1), 1.0f / (float)(h > 1 ? h : 1)};

    const Matrix worldFromShader = MatrixInvert(rlGetMatrixTransform());
    const Vector3 lightDir = Vector3Negate(Environment_GetSunDirection());
    const Vector4 sunC = ColorNormalize(Environment_GetSunColor());
    const float sunI = Environment_GetSunIntensity();
    const Vector3 sunRgb = {sunC.x * sunI, sunC.y * sunI, sunC.z * sunI};
    const Vector4 skyC = ColorNormalize(Environment_GetSkyAmbient());
    const Vector3 skyRgb = {skyC.x, skyC.y, skyC.z};
    const Vector4 groundC = ColorNormalize(Environment_GetGroundAmbient());
    const Vector3 groundRgb = {groundC.x, groundC.y, groundC.z};
    const LiquidDesc water = LiquidSurface_ProfileDesc(LIQUID_MOTION_WATER);
    const Vector2 optics = {water.opacityPerMetre, water.roughnessScale};

    const Vector3 deepRgb = {deepColor.r / 255.0f, deepColor.g / 255.0f, deepColor.b / 255.0f};
    const Vector3 shallowRgb = {shallowColor.r / 255.0f, shallowColor.g / 255.0f, shallowColor.b / 255.0f};
    const Vector3 foamRgb = {foamColor.r / 255.0f, foamColor.g / 255.0f, foamColor.b / 255.0f};

    Vector3 camFwd = LmSafeNorm(Vector3Subtract(cam.target, cam.position), (Vector3){0.0f, 0.0f, 1.0f});
    Vector3 camRight = LmSafeNorm(Vector3CrossProduct(camFwd, cam.up), (Vector3){1.0f, 0.0f, 0.0f});
    Vector3 camUp = LmSafeNorm(Vector3CrossProduct(camRight, camFwd), (Vector3){0.0f, 1.0f, 0.0f});
    s_lmCamPos = cam.position;
    s_lmCamFwd = camFwd;
    s_lmCamRight = camRight;
    s_lmCamUp = camUp;
    s_lmOrtho = cam.projection == CAMERA_ORTHOGRAPHIC;
    s_lmHalfY = s_lmOrtho ? cam.fovy * 0.5f : tanf(cam.fovy * DEG2RAD * 0.5f);
    s_lmHalfX = s_lmHalfY * ((w > 0 && h > 0) ? (float)w / (float)h : 1.0f);
    s_lmPlaneX = s_lmOrtho ? 1.0f : sqrtf(1.0f + s_lmHalfX * s_lmHalfX);
    s_lmPlaneY = s_lmOrtho ? 1.0f : sqrtf(1.0f + s_lmHalfY * s_lmHalfY);
    const Vector4 defaultMatParams = {0.92f, 0.055f, 1.333f, 0.0f};

    s_lmRenderScope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, true);
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlEnableDepthTest();
    rlEnableDepthMask();

    BeginShaderMode(s_lmShader);
    if (s_lmLocWorldFromShader >= 0)
        SetShaderValueMatrix(s_lmShader, s_lmLocWorldFromShader, worldFromShader);
    if (s_lmLocTime >= 0)
        SetShaderValue(s_lmShader, s_lmLocTime, &time, SHADER_UNIFORM_FLOAT);
    if (s_lmLocViewPos >= 0)
        SetShaderValue(s_lmShader, s_lmLocViewPos, &cam.position, SHADER_UNIFORM_VEC3);
    if (s_lmLocLightDir >= 0)
        SetShaderValue(s_lmShader, s_lmLocLightDir, &lightDir, SHADER_UNIFORM_VEC3);
    if (s_lmLocInvRes >= 0)
        SetShaderValue(s_lmShader, s_lmLocInvRes, &invRes, SHADER_UNIFORM_VEC2);
    if (s_lmLocHasSnap >= 0)
        SetShaderValue(s_lmShader, s_lmLocHasSnap, &hasSnap, SHADER_UNIFORM_INT);
    if (s_lmLocDeepColor >= 0)
        SetShaderValue(s_lmShader, s_lmLocDeepColor, &deepRgb, SHADER_UNIFORM_VEC3);
    if (s_lmLocShallowColor >= 0)
        SetShaderValue(s_lmShader, s_lmLocShallowColor, &shallowRgb, SHADER_UNIFORM_VEC3);
    if (s_lmLocFoamColor >= 0)
        SetShaderValue(s_lmShader, s_lmLocFoamColor, &foamRgb, SHADER_UNIFORM_VEC3);
    if (s_lmLocSunColor >= 0)
        SetShaderValue(s_lmShader, s_lmLocSunColor, &sunRgb, SHADER_UNIFORM_VEC3);
    if (s_lmLocSkyAmbient >= 0)
        SetShaderValue(s_lmShader, s_lmLocSkyAmbient, &skyRgb, SHADER_UNIFORM_VEC3);
    if (s_lmLocGroundAmbient >= 0)
        SetShaderValue(s_lmShader, s_lmLocGroundAmbient, &groundRgb, SHADER_UNIFORM_VEC3);
    if (s_lmLocWater >= 0)
        SetShaderValue(s_lmShader, s_lmLocWater, &optics, SHADER_UNIFORM_VEC2);
    if (s_lmLocCamRight >= 0)
        SetShaderValue(s_lmShader, s_lmLocCamRight, &camRight, SHADER_UNIFORM_VEC3);
    if (s_lmLocCamUp >= 0)
        SetShaderValue(s_lmShader, s_lmLocCamUp, &camUp, SHADER_UNIFORM_VEC3);
    if (s_lmLocMatParams >= 0)
        SetShaderValue(s_lmShader, s_lmLocMatParams, &defaultMatParams, SHADER_UNIFORM_VEC4);

    LiquidMesh_RebindSamplers();
    s_lmMaterial = defaultMatParams;
    s_lmDrawing = true;
    return true;
}

void LiquidMesh_SetMaterialParams(float transmission, float roughness, float ior, float emission)
{
    if (!s_lmDrawing || s_lmLocMatParams < 0)
        return;
    Vector4 p = {
        LmClamp01(transmission),
        fmaxf(0.03f, fminf(0.95f, roughness)),
        fmaxf(1.05f, fminf(2.8f, ior)),
        fmaxf(0.0f, fminf(4.0f, emission))};
    if (p.x == s_lmMaterial.x && p.y == s_lmMaterial.y &&
        p.z == s_lmMaterial.z && p.w == s_lmMaterial.w) return;
    rlDrawRenderBatchActive();
    s_lmMaterial = p;
    SetShaderValue(s_lmShader, s_lmLocMatParams, &p, SHADER_UNIFORM_VEC4);
    LiquidMesh_RebindSamplers();
}

void LiquidMesh_End(void)
{
    if (!s_lmDrawing)
        return;
    rlDrawRenderBatchActive();
    rlSetTexture(0);
    rlActiveTextureSlot(1);
    rlDisableTexture();
    rlActiveTextureSlot(0);
    EndShaderMode();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&s_lmRenderScope);
    s_lmDrawing = false;
}

/* Emit each grid cell in 10,00,01,11 order. rlgl indexes the same two
 * triangles across the 10-01 diagonal without duplicating edge vertices. */
static inline void LmEmitVert(Vector3 p, Vector3 n, float u, float v,
                              unsigned char foamB, unsigned char kindB,
                              unsigned char fadeB, unsigned char covB)
{
    rlColor4ub(foamB, kindB, fadeB, covB);
    rlTexCoord2f(u, v);
    rlNormal3f(n.x, n.y, n.z);
    rlVertex3f(p.x, p.y, p.z);
}

void LiquidMesh_DrawTube(int steps, int rings, LiquidMeshTubeEvalFn evalFn, void *userData,
                         LiquidMeshKind kind, float rough, Vector3 refUp, float time, float fade)
{
    if (!s_lmDrawing || !evalFn || fade <= 0.005f)
        return;

    const float lod = LmLodScale();
    steps = (int)roundf((float)steps * lod);
    rings = (int)roundf((float)rings * (0.48f + 0.52f * lod));
    if (steps < 3) steps = 3;
    if (steps > LM_MAX_TUBE_STEPS) steps = LM_MAX_TUBE_STEPS;
    if (rings < 4) rings = 4;
    if (rings > LM_MAX_TUBE_RINGS) rings = LM_MAX_TUBE_RINGS;

    for (int i = 0; i <= steps; i++)
    {
        float u = (float)i / (float)steps;
        s_lmSamples[i] = evalFn(u, userData);
        if (s_lmSamples[i].radiusX < 0.0005f) s_lmSamples[i].radiusX = 0.0005f;
        if (s_lmSamples[i].radiusY < 0.0005f) s_lmSamples[i].radiusY = 0.0005f;
    }

    const unsigned char kindB = LmByte((float)kind / 15.0f);
    const unsigned char fadeB = LmByte(fade);
    /* Alpha is otherwise constant on tubes. Encode the diameter in metres
     * with a square-root curve for thin tips. 255 identifies an open sheet. */
    unsigned char diameter[2];

    float angles[LM_MAX_TUBE_RINGS], cosA[LM_MAX_TUBE_RINGS], sinA[LM_MAX_TUBE_RINGS];
    for (int j = 0; j < rings; ++j) {
        angles[j] = (float)j * LM_TAU / (float)rings;
        cosA[j] = cosf(angles[j]);
        sinA[j] = sinf(angles[j]);
    }
    bool hasB = false;
    Vector3 B = {0};
    float arcLen = 0.0f;

    rlBegin(RL_QUADS);
    for (int i = 0; i <= steps; i++)
    {
        const LiquidMeshTubeSample *cur = &s_lmSamples[i];
        const LiquidMeshTubeSample *prev = &s_lmSamples[(i > 0) ? (i - 1) : 0];
        const LiquidMeshTubeSample *next = &s_lmSamples[(i < steps) ? (i + 1) : steps];

        Vector3 D = Vector3Subtract(next->pos, prev->pos);
        float dLen = Vector3Length(D);
        float invD = (dLen > 1e-4f) ? (1.0f / dLen) : 1.0f;
        Vector3 T = (dLen > 1e-4f) ? Vector3Scale(D, invD) : (Vector3){0.0f, 0.0f, 1.0f};
        if (i > 0)
            arcLen += Vector3Distance(cur->pos, prev->pos);

        Vector3 X;
        if (hasB)
        {
            X = Vector3Subtract(B, Vector3Scale(T, Vector3DotProduct(B, T)));
            if (Vector3LengthSqr(X) < 0.01f)
                X = Vector3CrossProduct(refUp, T);
        }
        else
        {
            X = Vector3CrossProduct(refUp, T);
        }
        if (Vector3LengthSqr(X) < 0.01f)
            X = Vector3CrossProduct((Vector3){1.0f, 0.0f, 0.0f}, T);
        X = LmSafeNorm(X, (Vector3){1.0f, 0.0f, 0.0f});
        B = X;
        hasB = true;

        Vector3 Y = LmSafeNorm(Vector3CrossProduct(T, X), (Vector3){0.0f, 1.0f, 0.0f});
        if (fabsf(cur->bank) > 1e-4f)
        {
            float cb = cosf(cur->bank);
            float sb = sinf(cur->bank);
            X = Vector3Add(Vector3Scale(X, cb), Vector3Scale(Y, sb));
            Y = Vector3CrossProduct(T, X);
        }

        const float w = cur->radiusX;
        const float h = cur->radiusY;
        const float wh = sqrtf(w * h);
        const float dw = next->radiusX - prev->radiusX;
        const float dh = next->radiusY - prev->radiusY;

        const int curSlot = i & 1;
        const int prevSlot = curSlot ^ 1;
        s_lmRingU[curSlot] = arcLen;
        s_lmRingFoam[curSlot] = cur->foam;
        diameter[curSlot] = (unsigned char)fminf(254.0f, 127.0f * sqrtf(2.0f * wh) + 0.5f);

        for (int j = 0; j < rings; j++)
        {
            float a = angles[j], ca = cosA[j], sa = sinA[j];
            float off = rough == 0.0f ? 0.0f : rough * (0.48f * sinf(3.0f * a + arcLen * 10.0f - time * 7.0f) +
                                 0.27f * cosf(5.0f * a - arcLen * 13.0f + time * 11.0f) +
                                 0.25f * sinf(2.0f * a + arcLen * 23.0f + time * 6.0f));
            float slope = (ca * ca * dw + sa * sa * dh) * invD * wh;
            float dx = ca * w * (1.0f + off);
            float dy = sa * h * (1.0f + off);

            Vector3 P = {
                cur->pos.x + X.x * dx + Y.x * dy,
                cur->pos.y + X.y * dx + Y.y * dy,
                cur->pos.z + X.z * dx + Y.z * dy};
            Vector3 N = {
                X.x * (ca * h) + Y.x * (sa * w) - T.x * slope,
                X.y * (ca * h) + Y.y * (sa * w) - T.y * slope,
                X.z * (ca * h) + Y.z * (sa * w) - T.z * slope};
            s_lmRingPos[curSlot][j] = P;
            s_lmRingNrm[curSlot][j] = LmSafeNorm(N, Y);
        }
        /* Exact seam closure, including large time offsets. */
        s_lmRingPos[curSlot][rings] = s_lmRingPos[curSlot][0];
        s_lmRingNrm[curSlot][rings] = s_lmRingNrm[curSlot][0];

        if (i > 0)
        {
            if (rlCheckRenderBatchLimit(rings * 4))
                LiquidMesh_RebindSamplers();

            const unsigned char f0 = LmByte(s_lmRingFoam[prevSlot]);
            const unsigned char f1 = LmByte(s_lmRingFoam[curSlot]);
            const float u0 = s_lmRingU[prevSlot];
            const float u1 = s_lmRingU[curSlot];
            const float invRings = 1.0f / (float)rings;

            for (int j = 0; j < rings; j++)
            {
                const float v0 = (float)j * invRings;
                const float v1 = (float)(j + 1) * invRings;
                const Vector3 p00 = s_lmRingPos[prevSlot][j];
                const Vector3 p01 = s_lmRingPos[prevSlot][j + 1];
                const Vector3 p10 = s_lmRingPos[curSlot][j];
                const Vector3 p11 = s_lmRingPos[curSlot][j + 1];
                const Vector3 n00 = s_lmRingNrm[prevSlot][j];
                const Vector3 n01 = s_lmRingNrm[prevSlot][j + 1];
                const Vector3 n10 = s_lmRingNrm[curSlot][j];
                const Vector3 n11 = s_lmRingNrm[curSlot][j + 1];

                LmEmitVert(p10, n10, u1, v0, f1, kindB, fadeB, diameter[curSlot]);
                LmEmitVert(p00, n00, u0, v0, f0, kindB, fadeB, diameter[prevSlot]);
                LmEmitVert(p01, n01, u0, v1, f0, kindB, fadeB, diameter[prevSlot]);
                LmEmitVert(p11, n11, u1, v1, f1, kindB, fadeB, diameter[curSlot]);
            }
        }
    }
    rlEnd();
}

typedef struct {
    const LiquidMeshControlPt *pts;
    int count;
    float foam;
} LmStrokeCtx;

static inline float LmCatmull(float p0, float p1, float p2, float p3, float t)
{
    return p1 + 0.5f * t * (p2 - p0 + t * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 +
           t * (3.0f * (p1 - p2) + p3 - p0)));
}

static LiquidMeshTubeSample LmEvalStroke(float u, void *userData)
{
    const LmStrokeCtx *ctx = (const LmStrokeCtx *)userData;
    float a = u * (float)(ctx->count - 1);
    int i = (int)floorf(a);
    if (i > ctx->count - 2) i = ctx->count - 2;
    if (i < 0) i = 0;
    float t = a - (float)i;

    int i0 = (i > 0) ? (i - 1) : 0;
    int i1 = i;
    int i2 = i + 1;
    int i3 = (i + 2 < ctx->count) ? (i + 2) : (ctx->count - 1);

    const LiquidMeshControlPt *p0 = &ctx->pts[i0];
    const LiquidMeshControlPt *p1 = &ctx->pts[i1];
    const LiquidMeshControlPt *p2 = &ctx->pts[i2];
    const LiquidMeshControlPt *p3 = &ctx->pts[i3];

    LiquidMeshTubeSample out = {0};
    out.pos.x = LmCatmull(p0->pos.x, p1->pos.x, p2->pos.x, p3->pos.x, t);
    out.pos.y = LmCatmull(p0->pos.y, p1->pos.y, p2->pos.y, p3->pos.y, t);
    out.pos.z = LmCatmull(p0->pos.z, p1->pos.z, p2->pos.z, p3->pos.z, t);
    out.radiusX = fmaxf(0.0008f, LmCatmull(p0->radiusX, p1->radiusX, p2->radiusX, p3->radiusX, t));
    out.radiusY = fmaxf(0.0008f, LmCatmull(p0->radiusY, p1->radiusY, p2->radiusY, p3->radiusY, t));
    out.foam = ctx->foam;
    out.bank = 0.0f;
    return out;
}

void LiquidMesh_DrawStroke(const LiquidMeshControlPt *pts, int count, int detail, int rings,
                           LiquidMeshKind kind, float foam, float rough, Vector3 refUp,
                           float time, float fade)
{
    if (!pts || count < 2 || detail < 1)
        return;
    LmStrokeCtx ctx = {.pts = pts, .count = count, .foam = foam};
    LiquidMesh_DrawTube((count - 1) * detail, rings, LmEvalStroke, &ctx,
                        kind, rough, refUp, time, fade);
}

typedef struct {
    Vector3 origin;
    Vector3 vel;
    float gravity;
    float age;
    float frac;
    float width0;
    float aspectY;
    float phaseSeed;
    float time;
} LmJetCtx;

static LiquidMeshTubeSample LmEvalBallisticJet(float u, void *userData)
{
    const LmJetCtx *c = (const LmJetCtx *)userData;
    float tauStart = 0.14f + 0.84f * c->frac;
    float tau = c->age * (tauStart + (1.0f - tauStart) * u);
    float dragFactor = tau * (1.0f - 0.28f * tau);
    if (dragFactor < 0.0f) dragFactor = 0.0f;

    float sway = 0.14f * sinf(7.0f * tau + c->phaseSeed);
    Vector3 horiz = {c->vel.x, 0.0f, c->vel.z};
    Vector3 perp = {-horiz.z, 0.0f, horiz.x};
    float hLen = Vector3Length(horiz);
    if (hLen > 1e-4f)
    {
        perp.x /= hLen;
        perp.z /= hLen;
    }

    LiquidMeshTubeSample s = {0};
    s.pos.x = c->origin.x + horiz.x * dragFactor + perp.x * sway * tau;
    s.pos.y = c->origin.y + c->vel.y * tau - 0.5f * c->gravity * tau * tau;
    s.pos.z = c->origin.z + horiz.z * dragFactor + perp.z * sway * tau;

    float w = 0.0004f + c->width0 * powf(fmaxf(0.0f, sinf(PI * u)), 0.53f) *
              (0.81f + 0.27f * sinf(c->phaseSeed + 15.0f * u + 6.0f * c->age));
    s.radiusX = w;
    s.radiusY = w * c->aspectY;
    s.foam = 0.12f + 0.31f * u;
    s.bank = u * 3.0f;
    return s;
}

void LiquidMesh_DrawBallisticJet(Vector3 origin, Vector3 initVel, float gravity,
                                 float age, float life, float width0, float aspectY,
                                 int steps, int rings, LiquidMeshKind kind,
                                 float phaseSeed, float time, float fade)
{
    if (!s_lmDrawing || age <= 0.0f || life <= 0.01f || age >= life || fade <= 0.005f)
        return;

    float f = age / life;
    float wEnv = width0 * (1.0f - LmSmoothstep(0.03f, 1.0f, f)) * LmSmoothstep(0.0f, 0.054f, age);
    if (wEnv <= 0.001f)
        return;

    LmJetCtx ctx = {
        .origin = origin,
        .vel = initVel,
        .gravity = (gravity > 0.1f) ? gravity : 14.3f,
        .age = age,
        .frac = f,
        .width0 = wEnv,
        .aspectY = (aspectY > 0.1f) ? aspectY : 1.5f,
        .phaseSeed = phaseSeed,
        .time = time};
    LiquidMesh_DrawTube(steps, rings, LmEvalBallisticJet, &ctx,
                        kind, 0.38f, (Vector3){0.0f, 1.0f, 0.0f}, time, fade);
}

void LiquidMesh_DrawOrientedCrown(Vector3 center, Vector3 surfaceNormal, Vector3 forwardHint,
                                  float arcSpanRad, float age, float duration,
                                  float baseRadius, float expandSpeed, float peakHeight,
                                  int cells, int layers, float phaseOffset, float time, float fade)
{
    if (!s_lmDrawing || age <= 0.0f || duration <= 0.05f || age >= duration || fade <= 0.005f)
        return;

    float power = LmSmoothstep(0.0f, duration * 0.11f, age) *
                  (1.0f - LmSmoothstep(duration * 0.24f, duration, age));
    if (power <= 0.002f)
        return;

    float maxExtent = baseRadius + expandSpeed * age + peakHeight + 0.8f;
    if (!LmSphereVisible(center, maxExtent))
        return;

    Vector3 axisN = LmSafeNorm(surfaceNormal, (Vector3){0.0f, 1.0f, 0.0f});
    Vector3 fProj = Vector3Subtract(forwardHint, Vector3Scale(axisN, Vector3DotProduct(forwardHint, axisN)));
    if (Vector3LengthSqr(fProj) < 1e-5f)
    {
        Vector3 alt = (fabsf(axisN.y) < 0.90f) ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){1.0f, 0.0f, 0.0f};
        fProj = Vector3Subtract(alt, Vector3Scale(axisN, Vector3DotProduct(alt, axisN)));
    }
    Vector3 axisX = LmSafeNorm(fProj, (Vector3){1.0f, 0.0f, 0.0f});
    Vector3 axisZ = LmSafeNorm(Vector3CrossProduct(axisN, axisX), (Vector3){0.0f, 0.0f, 1.0f});

    bool fullRing = (arcSpanRad <= 0.01f || arcSpanRad >= LM_TAU - 0.08f);
    float span = fullRing ? LM_TAU : fmaxf(0.35f, fminf(LM_TAU, arcSpanRad));

    const float lod = LmDistLod(center, maxExtent);
    cells = (int)roundf((float)cells * lod);
    int minCells = fullRing ? 32 : 18;
    if (cells < minCells) cells = minCells;
    if (cells > 144) cells = 144;
    if (layers < 6) layers = 6;
    if (layers > 12) layers = 12;

    const unsigned char kindB = LmByte((float)LIQUID_MESH_KIND_TORN_CROWN / 15.0f);
    const unsigned char fadeB = LmByte(fade);
    const unsigned char covB = 255;

    Vector3 prevPts[13];
    Vector3 prevNrm[13];
    Vector3 currPts[13];
    Vector3 currNrm[13];

    const float invCells = 1.0f / (float)cells;
    const float invLayers = 1.0f / (float)layers;
    const float spinOff = fullRing ? (age * age * 0.12f + phaseOffset) : 0.0f;

    rlBegin(RL_QUADS);
    for (int i = 0; i <= cells; i++)
    {
        float frac = (float)i * invCells;
        float ang = fullRing ? (frac * LM_TAU + spinOff) : ((frac - 0.5f) * span);
        float ca = cosf(ang);
        float sa = sinf(ang);
        float endTaper = fullRing ? 1.0f : powf(fmaxf(0.0f, sinf(frac * PI)), 0.45f);

        float wavePhase = ang + phaseOffset;
        float freq = 0.55f * sinf(wavePhase * 6.0f + age * 3.8f) +
                     0.38f * sinf(wavePhase * 11.0f - 5.2f * age) +
                     0.24f * cosf(wavePhase * 17.0f - age * 4.5f);

        Vector3 radDir = Vector3Add(Vector3Scale(axisX, ca), Vector3Scale(axisZ, sa));
        for (int j = 0; j <= layers; j++)
        {
            float y = (float)j * invLayers;
            float arch = sinf(y * PI * 0.72f);
            float flare = y * y * (0.48f + 0.18f * power);
            float r = baseRadius + (0.16f + flare) * power +
                      expandSpeed * age * (1.0f - 0.24f * age) + 0.055f * freq * y;
            float h = power * endTaper *
                      (0.76f + 0.18f * freq + 0.06f * cosf(4.0f * wavePhase + 6.0f * age)) *
                      peakHeight * (0.35f * y + 0.65f * arch);
            Vector3 radialPos = Vector3Scale(radDir, r);
            Vector3 liftPos = Vector3Scale(axisN, h - 0.018f);
            currPts[j] = Vector3Add(center, Vector3Add(radialPos, liftPos));
            currNrm[j] = LmSafeNorm(Vector3Add(radDir, Vector3Scale(axisN, 0.44f - y * 0.42f)), axisN);
        }

        if (i > 0)
        {
            if (rlCheckRenderBatchLimit(layers * 4))
                LiquidMesh_RebindSamplers();

            float u0 = (((float)(i - 1) * invCells) * span + spinOff) * 1.4f;
            float u1 = (frac * span + spinOff) * 1.4f;
            for (int j = 0; j < layers; j++)
            {
                float y0 = (float)j * invLayers;
                float y1 = (float)(j + 1) * invLayers;
                float v0 = y0 * 0.41f;
                float v1 = y1 * 0.41f;
                unsigned char f0 = LmByte(y0 * y0 * 0.53f);
                unsigned char f1 = LmByte(y1 * y1 * 0.53f);

                LmEmitVert(currPts[j],     currNrm[j],     u1, v0, f0, kindB, fadeB, covB);
                LmEmitVert(prevPts[j],     prevNrm[j],     u0, v0, f0, kindB, fadeB, covB);
                LmEmitVert(prevPts[j + 1], prevNrm[j + 1], u0, v1, f1, kindB, fadeB, covB);
                LmEmitVert(currPts[j + 1], currNrm[j + 1], u1, v1, f1, kindB, fadeB, covB);
            }
        }

        memcpy(prevPts, currPts, (size_t)(layers + 1) * sizeof(Vector3));
        memcpy(prevNrm, currNrm, (size_t)(layers + 1) * sizeof(Vector3));
    }
    rlEnd();
    (void)time;
}

void LiquidMesh_DrawTornCrown(Vector3 center, float age, float duration,
                              float baseRadius, float expandSpeed, float peakHeight,
                              int cells, int layers, float phaseOffset, float time, float fade)
{
    LiquidMesh_DrawOrientedCrown(center, (Vector3){0.0f, 1.0f, 0.0f}, (Vector3){1.0f, 0.0f, 0.0f},
                                 LM_TAU, age, duration, baseRadius, expandSpeed, peakHeight,
                                 cells, layers, phaseOffset, time, fade);
}

void LiquidMesh_DrawSlashArc(Vector3 center, Vector3 forward, Vector3 planeNormal,
                             float radius, float arcSpanRad, float bladeWidth,
                             float thickness, float sweepProgress, float curlAmount,
                             int arcSteps, int crossSteps, float time, float fade)
{
    if (!s_lmDrawing || fade <= 0.005f || radius <= 0.05f || bladeWidth <= 0.02f)
        return;

    float prog = LmClamp01(sweepProgress);
    if (prog <= 0.01f || prog >= 0.998f)
        return;

    float maxExtent = radius + bladeWidth + thickness + 0.6f;
    if (!LmSphereVisible(center, maxExtent))
        return;

    Vector3 axisN = LmSafeNorm(planeNormal, (Vector3){0.0f, 1.0f, 0.0f});
    Vector3 fProj = Vector3Subtract(forward, Vector3Scale(axisN, Vector3DotProduct(forward, axisN)));
    if (Vector3LengthSqr(fProj) < 1e-5f)
    {
        Vector3 alt = (fabsf(axisN.y) < 0.90f) ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){1.0f, 0.0f, 0.0f};
        fProj = Vector3Subtract(alt, Vector3Scale(axisN, Vector3DotProduct(alt, axisN)));
    }
    Vector3 axisF = LmSafeNorm(fProj, (Vector3){1.0f, 0.0f, 0.0f});
    Vector3 axisR = LmSafeNorm(Vector3CrossProduct(axisN, axisF), (Vector3){0.0f, 0.0f, 1.0f});

    float span = fmaxf(0.45f, fminf(LM_TAU * 0.96f, arcSpanRad));
    /* Leading crescent wave advances rapidly; trailing wake chases behind smoothly */
    float headT = powf(prog, 0.68f);
    float tailT = LmClamp01((prog - 0.14f) / 0.86f);
    tailT = tailT * tailT * (3.0f - 2.0f * tailT);
    if (headT <= tailT + 0.015f)
        return;

    const float lod = LmDistLod(center, maxExtent);
    arcSteps = (int)roundf((float)arcSteps * lod);
    if (arcSteps < 14) arcSteps = 14;
    if (arcSteps > 72) arcSteps = 72;
    if (crossSteps < 6) crossSteps = 6;
    if (crossSteps > 12) crossSteps = 12;

    /* Double-sided sculpted closed profile around cross-section (top surface + underside)
     * so the crescent liquid wave reads with real 3D thickness from EVERY viewing angle. */
    const int ringVerts = crossSteps * 2;
    Vector3 prevPts[25];
    Vector3 prevNrm[25];
    Vector3 currPts[25];
    Vector3 currNrm[25];
    float   prevFoam[25];
    float   currFoam[25];

    const unsigned char kindB = LmByte((float)LIQUID_MESH_KIND_WATER_BODY / 15.0f);
    const unsigned char fadeB = LmByte(fade);
    const unsigned char covB = 255;

    const float invArc = 1.0f / (float)arcSteps;
    const float invCross = 1.0f / (float)crossSteps;
    const float safeThick = fmaxf(thickness, 0.025f);

    rlBegin(RL_QUADS);
    for (int i = 0; i <= arcSteps; i++)
    {
        float u = (float)i * invArc; /* 0 = trailing tail, 1 = leading blade tip */
        float arcT = tailT + (headT - tailT) * u;
        float ang = (arcT - 0.5f) * span;
        float ca = cosf(ang);
        float sa = sinf(ang);

        Vector3 radDir = Vector3Add(Vector3Scale(axisF, ca), Vector3Scale(axisR, sa));
        /* Asymmetric hydrodynamic blade envelope: sharp swept leading tip, thick mid wave, tapering tail */
        float leadEnv = powf(LmClamp01(u / 0.28f), 0.65f) *
                        sqrtf(LmClamp01(1.0f - powf(LmClamp01((u - 0.84f) / 0.16f), 2.1f)));
        float swell = 0.72f + 0.36f * sinf(u * PI);
        float localW = bladeWidth * leadEnv * swell;
        float localH = safeThick * leadEnv * (0.75f + 0.35f * sinf(u * PI));

        /* Dynamic radial expansion + organic wave ripple along the slash rim */
        float waveRip = 0.055f * sinf(u * 14.0f - time * 16.0f) + 0.028f * cosf(u * 23.0f - time * 22.0f);
        float rOuter = radius * (0.86f + 0.24f * prog) + waveRip * bladeWidth;

        for (int c = 0; c <= ringVerts; c++)
        {
            /* c in [0..crossSteps]: upper surface (outer edge -> inner wake);
             * c in [crossSteps..2*crossSteps]: lower surface (inner wake -> outer edge) */
            bool upper = (c <= crossSteps);
            float v = upper ? ((float)c * invCross) : ((float)(ringVerts - c) * invCross);

            float rPos = rOuter - v * localW;
            /* Curved curling wave crest near outer lip (v ~ 0.22) + convex lens thickness */
            float camber = sinf(v * PI) * curlAmount * leadEnv * (1.0f - 0.35f * v);
            float halfT = localH * 0.5f * sinf(powf(LmClamp01(v), 0.72f) * PI);
            float waveUndul = 0.22f * localH * sinf(u * 11.0f + v * 6.5f - time * 14.0f);
            float nOff = camber + (upper ? halfT : -halfT) + waveUndul;

            Vector3 p = Vector3Add(center, Vector3Add(Vector3Scale(radDir, rPos),
                                                      Vector3Scale(axisN, nOff)));
            /* Analytic outward surface normal combining blade curvature and leading edge */
            float nRadial = (v < 0.12f) ? (1.0f - v * 6.5f) : (v > 0.88f ? -(v - 0.88f) * 6.5f : 0.18f * (0.4f - v));
            float nLift = upper ? (0.88f - 0.25f * fabsf(v - 0.35f)) : -(0.88f - 0.25f * fabsf(v - 0.35f));
            Vector3 nrm = LmSafeNorm(Vector3Add(Vector3Scale(radDir, nRadial), Vector3Scale(axisN, nLift)),
                                     upper ? axisN : Vector3Negate(axisN));

            currPts[c] = p;
            currNrm[c] = nrm;
            /* Aerated breaking foam concentrated along outer leading lip and feathered inner wake */
            float lipFoam = (1.0f - LmSmoothstep(0.0f, 0.26f, v)) * 0.42f;
            float wakeFoam = LmSmoothstep(0.68f, 1.0f, v) * 0.36f;
            currFoam[c] = LmClamp01(lipFoam + wakeFoam + (1.0f - u) * 0.18f);
        }

        if (i > 0)
        {
            if (rlCheckRenderBatchLimit(ringVerts * 4))
                LiquidMesh_RebindSamplers();

            float u0 = ((float)(i - 1) * invArc) * span * radius * 0.65f;
            float u1 = u * span * radius * 0.65f;
            for (int c = 0; c < ringVerts; c++)
            {
                float tv0 = (float)c / (float)ringVerts;
                float tv1 = (float)(c + 1) / (float)ringVerts;
                unsigned char fp0 = LmByte(prevFoam[c]);
                unsigned char fp1 = LmByte(prevFoam[c + 1]);
                unsigned char fc0 = LmByte(currFoam[c]);
                unsigned char fc1 = LmByte(currFoam[c + 1]);

                LmEmitVert(currPts[c],     currNrm[c],     u1, tv0, fc0, kindB, fadeB, covB);
                LmEmitVert(prevPts[c],     prevNrm[c],     u0, tv0, fp0, kindB, fadeB, covB);
                LmEmitVert(prevPts[c + 1], prevNrm[c + 1], u0, tv1, fp1, kindB, fadeB, covB);
                LmEmitVert(currPts[c + 1], currNrm[c + 1], u1, tv1, fc1, kindB, fadeB, covB);
            }
        }

        memcpy(prevPts, currPts, (size_t)(ringVerts + 1) * sizeof(Vector3));
        memcpy(prevNrm, currNrm, (size_t)(ringVerts + 1) * sizeof(Vector3));
        memcpy(prevFoam, currFoam, (size_t)(ringVerts + 1) * sizeof(float));
    }
    rlEnd();
}

/* ── Thuy-Anh Lagrangian Ballistic Water Sheets (64x256 Rayleigh-Taylor Profiles) ── */
#define LM_SHEET_PROFILE_COLS 256
#define LM_SHEET_PROFILE_ROWS 64
#define LM_SHEET_MAX_ROWS     16

static unsigned char s_lmSheetProfiles[LM_SHEET_PROFILE_ROWS * LM_SHEET_PROFILE_COLS * 4];
static bool s_lmSheetProfilesReady = false;

static inline uint32_t LmLcgNext(uint32_t *state)
{
    *state = (*state) * 1664525u + 1013904223u;
    return *state;
}

static inline float LmLcg01(uint32_t *state)
{
    return (float)LmLcgNext(state) * (1.0f / 4294967296.0f);
}

static void LmEnsureSheetProfiles(void)
{
    if (s_lmSheetProfilesReady)
        return;

    uint32_t rng = 5321u;
    for (int j = 0; j < LM_SHEET_PROFILE_ROWS; j++)
    {
        float p[8];
        for (int k = 0; k < 8; k++)
            p[k] = LmLcg01(&rng) * LM_TAU;

        float tipC[22], tipR[22], tipS[22];
        for (int k = 0; k < 22; k++)
        {
            tipC[k] = LmLcg01(&rng);
            tipR[k] = 0.003f + LmLcg01(&rng) * 0.014f;
            tipS[k] = 0.14f + LmLcg01(&rng) * 0.59f;
        }

        for (int i = 0; i < LM_SHEET_PROFILE_COLS; i++)
        {
            float u = (float)i / (float)LM_SHEET_PROFILE_COLS;
            float w = u * LM_TAU;
            float finger = 0.0f;
            for (int k = 0; k < 22; k++)
            {
                float d = fabsf(u - tipC[k]);
                float md = fminf(d, 1.0f - d) / tipR[k];
                if (md < 3.5f)
                    finger += tipS[k] * expf(-(md * md));
            }
            float lobes  = 0.39f + 0.107f * sinf(w * 3.0f + p[0]) + 0.087f * sinf(w * 7.0f + p[1]) + 0.087f * cosf(w * 11.0f + p[2]);
            float spread = 0.50f + 0.180f * sinf(w * 5.0f + p[3]) + 0.120f * sinf(w * 9.0f + p[4]) + 0.085f * sinf(w * 16.0f + p[5]);
            float pulse  = 0.50f + 0.200f * sinf(w * 4.0f + p[6]) + 0.135f * cosf(w * 9.0f + p[2]) + 0.080f * sinf(w * 14.0f + p[0]);

            int q = (j * LM_SHEET_PROFILE_COLS + i) * 4;
            s_lmSheetProfiles[q + 0] = LmByte(fmaxf(0.04f, fminf(1.0f, lobes + finger * 0.83f)));
            s_lmSheetProfiles[q + 1] = LmByte(spread);
            s_lmSheetProfiles[q + 2] = LmByte(pulse);
            s_lmSheetProfiles[q + 3] = LmByte(fminf(1.0f, finger));
        }
    }
    s_lmSheetProfilesReady = true;
}

static void LmBuildSheetBasis(Vector3 forward, Vector3 surfaceNormal, float rollRad,
                              Vector3 *outF, Vector3 *outR, Vector3 *outN)
{
    Vector3 n = LmSafeNorm(surfaceNormal, (Vector3){0.0f, 1.0f, 0.0f});
    Vector3 f = LmSafeNorm(forward, (Vector3){1.0f, 0.0f, 0.0f});
    Vector3 fProj = Vector3Subtract(f, Vector3Scale(n, Vector3DotProduct(f, n)));
    if (Vector3LengthSqr(fProj) < 1e-5f)
    {
        Vector3 alt = (fabsf(n.y) < 0.90f) ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){1.0f, 0.0f, 0.0f};
        fProj = Vector3Subtract(alt, Vector3Scale(n, Vector3DotProduct(alt, n)));
    }
    f = LmSafeNorm(fProj, (Vector3){1.0f, 0.0f, 0.0f});
    Vector3 r = LmSafeNorm(Vector3CrossProduct(n, f), (Vector3){0.0f, 0.0f, 1.0f});
    if (fabsf(rollRad) > 1e-4f)
    {
        float cr = cosf(rollRad), sr = sinf(rollRad);
        Vector3 rNew = Vector3Add(Vector3Scale(r, cr), Vector3Scale(n, sr));
        Vector3 nNew = Vector3Subtract(Vector3Scale(n, cr), Vector3Scale(r, sr));
        r = LmSafeNorm(rNew, r);
        n = LmSafeNorm(nNew, n);
    }
    *outF = f;
    *outR = r;
    *outN = n;
}

/* For a fixed u, launch direction, timing and finger profile are shared by
 * every row. Both drawing and detached droplets use the same evaluator. */
typedef struct {
    float px, pz, dirX, dirZ, movX, movZ, t0, delay, weight, l, w, grav;
} LmSheetColumn;

static LmSheetColumn LmPrepareColumn(const LiquidMeshSheetDesc *desc, float u)
{
    const int row = (desc->profileRow & (LM_SHEET_PROFILE_ROWS - 1));
    const int col = ((int)roundf(u * (float)LM_SHEET_PROFILE_COLS)) & (LM_SHEET_PROFILE_COLS - 1);
    const int q = (row * LM_SHEET_PROFILE_COLS + col) * 4;
    const float l = (float)s_lmSheetProfiles[q + 0] * (1.0f / 255.0f);
    const float w = (float)s_lmSheetProfiles[q + 1] * (1.0f / 255.0f);
    const float h = (float)s_lmSheetProfiles[q + 2] * (1.0f / 255.0f);


    const bool slash = (desc->mode == LIQUID_SHEET_SLASH_LEFT || desc->mode == LIQUID_SHEET_SLASH_RIGHT);
    const bool jet   = (desc->mode == LIQUID_SHEET_REBOUND_JET);
    const bool wake  = (desc->mode == LIQUID_SHEET_WAKE_FAN);
    const float sigma = (desc->mode == LIQUID_SHEET_SLASH_RIGHT) ? -1.0f : 1.0f;
    const float grav = (desc->gravity > 0.1f) ? desc->gravity : 9.81f;

    float ang = desc->arcSpanRad * (u - 0.5f);
    float dirX = cosf(ang);
    float dirZ = sinf(ang);
    float px = 0.0f, pz = 0.0f;
    float movX = desc->driftOrDur, movZ = 0.0f;
    float t0 = desc->bornTime;
    float s0 = desc->radiusOrLen;
    float weight = 1.0f;

    if (slash)
    {
        /* Exact Thuy-Anh half-angle chord along straight or curved 3D cutting path */
        float turn = desc->arcSpanRad;
        float halfQ = 0.5f * turn * u;
        float q2 = halfQ * halfQ;
        float sinc = 1.0f + q2 * (-1.0f / 6.0f + q2 * (1.0f / 120.0f - q2 / 5040.0f));
        float mid = -0.5f * turn + halfQ;
        px = cosf(mid) * (desc->radiusOrLen * u * sinc);
        pz = sinf(mid) * (desc->radiusOrLen * u * sinc);
        t0 += u * desc->driftOrDur;
        movX = dirX * 0.50f;
        movZ = dirZ * 0.50f;
        float tmpX = -sigma * dirZ;
        float tmpZ =  sigma * dirX;
        dirX = tmpX;
        dirZ = tmpZ;
        s0 = 0.026f;
    }

    if (slash || wake)
    {
        float endBand = slash ? 0.16f : 0.25f;
        float p = LmClamp01(fminf(u, 1.0f - u) / endBand);
        weight = 0.18f + 0.82f * p * p * (3.0f - 2.0f * p);
    }

    float delay = (jet ? 0.165f : (wake ? 0.068f : 0.108f)) * (0.65f + 0.65f * h);
    return (LmSheetColumn){px + dirX * s0, pz + dirZ * s0, dirX, dirZ, movX, movZ,
                           t0, delay, weight, l, w, grav};
}

static inline LiquidMeshSheetSample LmSampleColumn(const LiquidMeshSheetDesc *desc,
                                                   const LmSheetColumn *c, float v, float now,
                                                   Vector3 axisF, Vector3 axisR, Vector3 axisN)
{
    LiquidMeshSheetSample out = {0};
    float px = c->px, pz = c->pz, dirX = c->dirX, dirZ = c->dirZ;
    float movX = c->movX, movZ = c->movZ, t0 = c->t0, delay = c->delay;
    float weight = c->weight, l = c->l, w = c->w, grav = c->grav;
    float born = t0 + delay * (1.0f - v);
    float yv = desc->upSpeed * (0.602f + 0.39f * l) * weight * (0.074f + 0.926f * sqrtf(fmaxf(v, 0.0f)) * (0.89f + 0.11f * v));
    float vn = desc->spreadSpeed * (0.755f + 0.39f * w) * (0.33f + 0.67f * weight) * (0.064f + 0.936f * v * (0.324f + 0.676f * v));
    float vxL = dirX * vn + movX;
    float vzL = dirZ * vn + movZ;

    float age = now - born;
    float t = (age > 0.0f) ? age : 0.0f;
    float flight = (2.0f * yv) / grav;
    float lx = px + vxL * t;
    float lz = pz + vzL * t;
    float ly = (age < 0.0f) ? fmaxf(-0.045f, age * 1.8f) : (t * (yv - 0.5f * grav * t));

    out.pos = Vector3Add(desc->origin,
                         Vector3Add(Vector3Scale(axisF, lx),
                                    Vector3Add(Vector3Scale(axisR, lz), Vector3Scale(axisN, ly))));
    out.vel = Vector3Add(Vector3Scale(axisF, vxL),
                         Vector3Add(Vector3Scale(axisR, vzL), Vector3Scale(axisN, yv - grav * t)));
    out.born = born;
    out.flight = flight;
    out.fingerL = l;
    out.weight = weight;
    out.live = (age >= 0.0f && age <= flight);
    return out;
}

LiquidMeshSheetSample LiquidMesh_EvalSheetPoint(const LiquidMeshSheetDesc *desc,
                                                float u, float v, float now)
{
    LiquidMeshSheetSample out = {0};
    if (!desc || !isfinite(u) || !isfinite(v) || !isfinite(now))
        return out;

    LmEnsureSheetProfiles();

    Vector3 axisF, axisR, axisN;
    LmBuildSheetBasis(desc->forward, desc->surfaceNormal, desc->rollRad, &axisF, &axisR, &axisN);
    LmSheetColumn col = LmPrepareColumn(desc, LmClamp01(u));
    return LmSampleColumn(desc, &col, v, now, axisF, axisR, axisN);
}

void LiquidMesh_DrawLagrangianSheet(const LiquidMeshSheetDesc *desc, float now,
                                    int cols, int rows, float fade)
{
    if (!s_lmDrawing || !desc || fade <= 0.005f)
        return;

    LmEnsureSheetProfiles();

    const bool slash = (desc->mode == LIQUID_SHEET_SLASH_LEFT || desc->mode == LIQUID_SHEET_SLASH_RIGHT);
    const bool jet   = (desc->mode == LIQUID_SHEET_REBOUND_JET);
    const bool wake  = (desc->mode == LIQUID_SHEET_WAKE_FAN);

    float maxReach = desc->radiusOrLen + desc->spreadSpeed * 0.9f + desc->upSpeed * 0.65f + 1.0f;
    if (!LmSphereVisible(desc->origin, maxReach))
        return;

    const float lod = LmDistLod(desc->origin, maxReach);
    cols = (int)roundf((float)cols * lod);
    if (cols < (wake ? 16 : 36)) cols = wake ? 16 : 36;
    if (cols > 144) cols = 144;
    if (rows < 7) rows = 7;
    if (rows > LM_SHEET_MAX_ROWS) rows = LM_SHEET_MAX_ROWS;

    const float span = slash ? desc->radiusOrLen : fmaxf(0.08f, desc->radiusOrLen * fmaxf(fabsf(desc->arcSpanRad), 0.35f));
    const float baseStock = (jet ? 0.0045f : (wake ? 0.0024f : 0.0041f)) * span * fminf(desc->upSpeed * 0.29f, 1.35f);
    const float ageNormDenom = wake ? 0.23f : (desc->mode == LIQUID_SHEET_OUTER_SPLASH ? 0.29f : (jet ? 0.43f : 0.383f));
    /* Even the last row of the slowest launch profile has zero support
     * once ageRatio reaches 1.52 in liquid_mesh.fs. Include slash travel. */
    float lastBorn = desc->bornTime + (slash ? fmaxf(desc->driftOrDur, 0.0f) : 0.0f)
                   + 1.30f * (jet ? 0.165f : (wake ? 0.068f : 0.108f));
    if (now > lastBorn + 1.52f * ageNormDenom) return;
    const float uvScaleU = slash ? 6.0f : (jet ? 2.0f : (wake ? 2.0f : 8.0f));

    /* Store U in texture periods. The Jacobian grows by uvScaleU, so
     * divide the stock by the same factor to preserve film thickness. */
    const float stockScale = 100.0f * baseStock / uvScaleU;
    const unsigned char kindB    = LmByte((float)LIQUID_MESH_KIND_LAGRANGIAN_SHEET / 15.0f);
    const unsigned char fadeB    = LmByte(fade);

    Vector3 axisF, axisR, axisN;
    LmBuildSheetBasis(desc->forward, desc->surfaceNormal, desc->rollRad, &axisF, &axisR, &axisN);

    Vector3 pts[2][LM_SHEET_MAX_ROWS + 1];
    Vector3 meta[2][LM_SHEET_MAX_ROWS + 1]; /* ageRatio, scaled stock, 1 */
    unsigned char fingers[2];
    unsigned char weights[2][LM_SHEET_MAX_ROWS + 1];

    const float invCols = 1.0f / (float)cols;
    const float invRows = 1.0f / (float)rows;

    rlBegin(RL_QUADS);
    for (int i = 0; i <= cols; i++)
    {
        float u = (float)i * invCols;
        LmSheetColumn col = LmPrepareColumn(desc, u);
        int curr = i & 1, prev = curr ^ 1;
        Vector3 *currPts = pts[curr], *prevPts = pts[prev];
        Vector3 *currMeta = meta[curr], *prevMeta = meta[prev];
        unsigned char *currW = weights[curr], *prevW = weights[prev];
        fingers[curr] = LmByte(col.l);
        bool colHasLive = false;
        for (int j = 0; j <= rows; j++)
        {
            float v = (float)j * invRows;
            LiquidMeshSheetSample s = LmSampleColumn(desc, &col, v, now, axisF, axisR, axisN);
            float age = now - s.born;
            float ageRatio = (age > 0.0f) ? (age / ageNormDenom) : 0.0f;
            float stock = stockScale * s.weight * (0.59f + 0.66f * s.fingerL);
            /* Suppress sunken parcels that have fallen back below origin surface plane */
            float belowFade = 1.0f;
            if (age > s.flight * 0.85f && s.flight > 0.05f)
            {
                belowFade = 1.0f - LmSmoothstep(s.flight * 0.85f, s.flight * 1.08f, age);
            }
            if (age > 0.001f && belowFade > 0.01f)
                colHasLive = true;

            currPts[j] = s.pos;
            currMeta[j] = (Vector3){ageRatio, stock, 1.0f};
            currW[j] = LmByte(s.weight * belowFade);
        }

        if (i > 0 && colHasLive)
        {
            if (rlCheckRenderBatchLimit(rows * 4))
                LiquidMesh_RebindSamplers();

            float u0 = (float)(i - 1) * invCols * uvScaleU;
            float u1 = u * uvScaleU;
            for (int j = 0; j < rows; j++)
            {
                if (!(prevW[j] | prevW[j + 1] | currW[j] | currW[j + 1])) continue;
                if (prevMeta[j].x >= 1.52f && prevMeta[j + 1].x >= 1.52f &&
                    currMeta[j].x >= 1.52f && currMeta[j + 1].x >= 1.52f)
                    continue;
                if (prevMeta[j].x <= 0.0005f && prevMeta[j + 1].x <= 0.0005f &&
                    currMeta[j].x <= 0.0005f && currMeta[j + 1].x <= 0.0005f)
                    continue;

                float v0 = (float)j * invRows;
                float v1 = (float)(j + 1) * invRows;

                LmEmitVert(currPts[j],     currMeta[j],     u1, v0, fingers[curr], kindB, fadeB, currW[j]);
                LmEmitVert(prevPts[j],     prevMeta[j],     u0, v0, fingers[prev], kindB, fadeB, prevW[j]);
                LmEmitVert(prevPts[j + 1], prevMeta[j + 1], u0, v1, fingers[prev], kindB, fadeB, prevW[j + 1]);
                LmEmitVert(currPts[j + 1], currMeta[j + 1], u1, v1, fingers[curr], kindB, fadeB, currW[j + 1]);
            }
        }

    }
    rlEnd();
}
