#include "maps/toolkit/gpu_scene_cull.h"
#include "post_process/hiz_pyramid.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__GNUC__) || defined(__clang__)
extern void rlvkShaderBuffersPrepareWrite(const unsigned int *ids, unsigned int count) __attribute__((weak));
#endif

static unsigned int s_cullComp = 0;
static unsigned int s_inSsbo = 0;
static unsigned int s_visSsbo = 0;
static unsigned int s_cntSsbo = 0;
static bool s_ready = false;

static void ExtractFrustumPlanes(Matrix vp, Vector4 planes[6])
{
    // Gribb-Hartmann frustum plane extraction from column-major raylib VP matrix
    float m[16];
    float16 f16 = MatrixToFloatV(vp);
    for (int i = 0; i < 16; i++) m[i] = f16.v[i];

    // Row vectors of M: r0=(m0,m4,m8,m12), r1=(m1,m5,m9,m13), r2=(m2,m6,m10,m14), r3=(m3,m7,m11,m15)
    Vector4 r0 = {m[0], m[4], m[8],  m[12]};
    Vector4 r1 = {m[1], m[5], m[9],  m[13]};
    Vector4 r2 = {m[2], m[6], m[10], m[14]};
    Vector4 r3 = {m[3], m[7], m[11], m[15]};

    planes[0] = (Vector4){r3.x + r0.x, r3.y + r0.y, r3.z + r0.z, r3.w + r0.w}; // Left
    planes[1] = (Vector4){r3.x - r0.x, r3.y - r0.y, r3.z - r0.z, r3.w - r0.w}; // Right
    planes[2] = (Vector4){r3.x + r1.x, r3.y + r1.y, r3.z + r1.z, r3.w + r1.w}; // Bottom
    planes[3] = (Vector4){r3.x - r1.x, r3.y - r1.y, r3.z - r1.z, r3.w - r1.w}; // Top
    planes[4] = (Vector4){r3.x + r2.x, r3.y + r2.y, r3.z + r2.z, r3.w + r2.w}; // Near
    planes[5] = (Vector4){r3.x - r2.x, r3.y - r2.y, r3.z - r2.z, r3.w - r2.w}; // Far

    for (int i = 0; i < 6; i++) {
        float l = sqrtf(planes[i].x * planes[i].x + planes[i].y * planes[i].y + planes[i].z * planes[i].z);
        if (l > 1e-6f) {
            planes[i].x /= l; planes[i].y /= l; planes[i].z /= l; planes[i].w /= l;
        }
    }
}

void GpuSceneCull_Init(void)
{
    GpuSceneCull_Shutdown();
#if defined(GRAPHICS_API_VULKAN)
    char *code = LoadFileText("maps/toolkit/shaders/prop_cull.comp");
    if (!code) return;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return;
    s_cullComp = rlLoadShaderProgramCompute(cs);
    if (!s_cullComp) return;

    s_inSsbo  = rlLoadShaderBuffer(GPU_CULL_MAX_INSTANCES * sizeof(GpuCullInstance), NULL, RL_DYNAMIC_DRAW);
    s_visSsbo = rlLoadShaderBuffer(GPU_CULL_MAX_INSTANCES * sizeof(uint32_t),        NULL, RL_DYNAMIC_COPY);
    uint32_t zero = 0;
    s_cntSsbo = rlLoadShaderBuffer(sizeof(uint32_t) * 4, &zero, RL_DYNAMIC_COPY);
    if (!s_inSsbo || !s_visSsbo || !s_cntSsbo) {
        GpuSceneCull_Shutdown();
        return;
    }
    s_ready = true;
    TraceLog(LOG_INFO, "GPU_SCENE_CULL: frustum + Hi-Z occlusion culling ready (max %d instances)",
             GPU_CULL_MAX_INSTANCES);
#endif
}

void GpuSceneCull_Shutdown(void)
{
    if (s_inSsbo)   { rlUnloadShaderBuffer(s_inSsbo);  s_inSsbo = 0; }
    if (s_visSsbo)  { rlUnloadShaderBuffer(s_visSsbo); s_visSsbo = 0; }
    if (s_cntSsbo)  { rlUnloadShaderBuffer(s_cntSsbo); s_cntSsbo = 0; }
    if (s_cullComp) { rlUnloadShaderProgram(s_cullComp); s_cullComp = 0; }
    s_ready = false;
}

bool GpuSceneCull_IsReady(void) { return s_ready; }

void GpuSceneCull_Dispatch(const GpuCullInstance *instances, int count,
                           Camera3D camera, int screenW, int screenH)
{
#if defined(GRAPHICS_API_VULKAN)
    if (!s_ready || !instances || count <= 0) return;
    if (count > GPU_CULL_MAX_INSTANCES) count = GPU_CULL_MAX_INSTANCES;

    unsigned int prep[3] = { s_inSsbo, s_visSsbo, s_cntSsbo };
    if (rlvkShaderBuffersPrepareWrite) rlvkShaderBuffersPrepareWrite(prep, 3);
    rlUpdateShaderBuffer(s_inSsbo, instances, (unsigned int)(count * sizeof(GpuCullInstance)), 0);
    uint32_t zeros[4] = {0, 1, 0, 0};
    rlUpdateShaderBuffer(s_cntSsbo, zeros, sizeof(zeros), 0);

    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    double aspect = (screenH > 0) ? ((double)screenW / (double)screenH) : (16.0 / 9.0);
    Matrix proj = MatrixPerspective((double)camera.fovy * DEG2RAD, aspect, 1.0, 1000.0);
    Matrix vp   = MatrixMultiply(view, proj);
    Vector4 planes[6];
    ExtractFrustumPlanes(vp, planes);

    bool useHiZ = HiZ_IsReady() && HiZ_HasPrevious();
    Texture2D prevHiZ = useHiZ ? HiZ_GetPreviousTexture() : (Texture2D){0};
    int meta[4] = { count, useHiZ ? 1 : 0, HiZ_GetMipCount(), 0 };

    rlEnableShader(s_cullComp);
    int locVP     = rlGetLocationUniform(s_cullComp, "u_viewProj");
    int locPlanes = rlGetLocationUniform(s_cullComp, "u_frustumPlanes[0]");
    if (locPlanes < 0) locPlanes = rlGetLocationUniform(s_cullComp, "u_frustumPlanes");
    int locCam    = rlGetLocationUniform(s_cullComp, "u_camPos");
    int locMeta   = rlGetLocationUniform(s_cullComp, "u_cullMeta");
    int locHiZ    = rlGetLocationUniform(s_cullComp, "u_prevHiZTex");
    if (locVP     >= 0) rlSetUniformMatrix(locVP, vp);
    if (locPlanes >= 0) rlSetUniform(locPlanes, planes, RL_SHADER_UNIFORM_VEC4, 6);
    if (locCam    >= 0) rlSetUniform(locCam, &camera.position, RL_SHADER_UNIFORM_VEC3, 1);
    if (locMeta   >= 0) rlSetUniform(locMeta, meta, RL_SHADER_UNIFORM_IVEC4, 1);
    if (locHiZ    >= 0 && prevHiZ.id) rlSetUniformSampler(locHiZ, prevHiZ.id);

    rlBindShaderBuffer(s_inSsbo,  0);
    rlBindShaderBuffer(s_visSsbo, 1);
    rlBindShaderBuffer(s_cntSsbo, 2);
    rlComputeShaderDispatch((unsigned int)((count + 63) / 64), 1, 1);
    rlDisableShader();
#else
    (void)instances; (void)count; (void)camera; (void)screenW; (void)screenH;
#endif
}

unsigned int GpuSceneCull_GetVisibleIndexSSBO(void) { return s_visSsbo; }
unsigned int GpuSceneCull_GetCounterSSBO(void)      { return s_cntSsbo; }
