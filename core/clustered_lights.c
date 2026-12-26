#include "core/clustered_lights.h"
#include "core/vfx_light.h"
#include "core/gfx_quality.h"
#include "core/tuning.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
extern void rlvkBindGraphicsSSBO(unsigned int slot, unsigned int ssboId) __attribute__((weak));
extern int  rlvkGetMaxGraphicsSSBOs(void) __attribute__((weak));
extern void rlvkShaderBuffersPrepareWrite(const unsigned int *ids, unsigned int count) __attribute__((weak));
#endif

// Exact std430 layout matching core/shaders/cluster_cull.comp & clustered_lights.glsl (64 bytes)
typedef struct {
    float posRadius[4];      // xyz = world pos, w = radius (m)
    float colorIntensity[4]; // rgb = linear HDR color * intensity, w = type (0=pt,1=spot,2=cap)
    float dirSpot[4];        // xyz = spot dir or capsule end, w = cos(outerAngle)
    float extra[4];          // x = cos(innerAngle), y = sourceRadius, z = shadowSlot, w = volGain
} GpuClusteredLight;

typedef struct {
    uint32_t offset;
    uint32_t count;
} GpuClusterCell;

static SceneLightDesc s_staticLights[CLUSTERED_MAX_LIGHTS];
static int s_staticCount = 0;

static SceneLightDesc s_dynamicLights[CLUSTERED_MAX_LIGHTS];
static int s_dynamicCount = 0;

static GpuClusteredLight s_gpuLights[CLUSTERED_MAX_LIGHTS];
static int s_activeCount = 0;

static unsigned int s_lightSsbo = 0;
static unsigned int s_gridSsbo = 0;
static unsigned int s_indexSsbo = 0;
static unsigned int s_cullComp = 0;

static int s_locViewMat = -1, s_locInvProj = -1, s_locLightCount = -1;
static int s_locNearFar = -1, s_locGridDims = -1;

static bool s_initialized = false;
static bool s_gpuReady = false;
static bool s_activeThisFrame = false;
static float s_nearPlane = 1.0f;
static float s_farPlane = 240.0f;
static int s_sceneW = 1280, s_sceneH = 720;

static unsigned int CL_LoadCompute(const char *path)
{
    char *code = LoadFileText(path);
    if (!code) {
        TraceLog(LOG_WARNING, "ClusteredLights: compute shader missing: %s", path);
        return 0;
    }
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    return rlLoadShaderProgramCompute(cs);
}

static void CL_PackLight(const SceneLightDesc *src, GpuClusteredLight *dst)
{
    float gain = (src->intensity > 0.0f && isfinite(src->intensity)) ? src->intensity : 1.0f;
    dst->posRadius[0] = src->position.x;
    dst->posRadius[1] = src->position.y;
    dst->posRadius[2] = src->position.z;
    dst->posRadius[3] = (src->radius > 0.05f) ? src->radius : 0.05f;

    // Convert sRGB Color byte to linear HDR radiance
    float r = powf(src->color.r / 255.0f, 2.2f) * gain;
    float g = powf(src->color.g / 255.0f, 2.2f) * gain;
    float b = powf(src->color.b / 255.0f, 2.2f) * gain;
    dst->colorIntensity[0] = r;
    dst->colorIntensity[1] = g;
    dst->colorIntensity[2] = b;
    dst->colorIntensity[3] = (float)src->type;

    Vector3 dir = src->direction;
    if (src->type == SCENE_LIGHT_SPOT) {
        float len = Vector3Length(dir);
        dir = (len > 1e-4f) ? Vector3Scale(dir, 1.0f / len) : (Vector3){0.0f, -1.0f, 0.0f};
    }
    dst->dirSpot[0] = dir.x;
    dst->dirSpot[1] = dir.y;
    dst->dirSpot[2] = dir.z;
    dst->dirSpot[3] = cosf(src->outerConeDeg * DEG2RAD);

    dst->extra[0] = cosf(src->innerConeDeg * DEG2RAD);
    dst->extra[1] = (src->sourceRadius > 0.0f) ? src->sourceRadius : 0.12f;
    dst->extra[2] = (float)src->shadowSlot;
    dst->extra[3] = (src->volumetricGain > 0.0f) ? src->volumetricGain : 1.0f;
}

void ClusteredLights_Init(void)
{
    if (s_initialized) ClusteredLights_Shutdown();
    s_initialized = true;
    s_gpuReady = false;
    s_staticCount = s_dynamicCount = s_activeCount = 0;

#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkGetMaxGraphicsSSBOs || rlvkGetMaxGraphicsSSBOs() < 7) {
        TraceLog(LOG_INFO, "ClusteredLights: device exposes <7 graphics SSBOs; using top-4 VFXLight fallback");
        return;
    }
    s_cullComp = CL_LoadCompute("core/shaders/cluster_cull.comp");
    if (!s_cullComp) return;

    s_locViewMat    = rlGetLocationUniform(s_cullComp, "u_viewMatrix");
    s_locInvProj    = rlGetLocationUniform(s_cullComp, "u_invProj");
    s_locLightCount = rlGetLocationUniform(s_cullComp, "u_lightCount");
    s_locNearFar    = rlGetLocationUniform(s_cullComp, "u_nearFar");
    s_locGridDims   = rlGetLocationUniform(s_cullComp, "u_gridDims");

    s_lightSsbo = rlLoadShaderBuffer((unsigned int)sizeof(s_gpuLights), s_gpuLights, RL_DYNAMIC_DRAW);
    s_gridSsbo  = rlLoadShaderBuffer((unsigned int)(CLUSTERED_TOTAL_CLUSTERS * sizeof(GpuClusterCell)), NULL, RL_DYNAMIC_COPY);
    s_indexSsbo = rlLoadShaderBuffer((unsigned int)(CLUSTERED_TOTAL_CLUSTERS * CLUSTERED_MAX_LIGHTS_PER_CELL * sizeof(uint32_t)), NULL, RL_DYNAMIC_COPY);
    if (!s_lightSsbo || !s_gridSsbo || !s_indexSsbo) {
        ClusteredLights_Shutdown();
        s_initialized = true;
        TraceLog(LOG_WARNING, "ClusteredLights: SSBO allocation failed; using fallback");
        return;
    }
    s_gpuReady = true;
    TraceLog(LOG_INFO, "ClusteredLights: Forward+ %dx%dx%d grid ready (max %d lights)",
             CLUSTERED_GRID_X, CLUSTERED_GRID_Y, CLUSTERED_GRID_Z, CLUSTERED_MAX_LIGHTS);
#endif
}

void ClusteredLights_Shutdown(void)
{
    if (s_lightSsbo) { rlUnloadShaderBuffer(s_lightSsbo); s_lightSsbo = 0; }
    if (s_gridSsbo)  { rlUnloadShaderBuffer(s_gridSsbo);  s_gridSsbo = 0; }
    if (s_indexSsbo) { rlUnloadShaderBuffer(s_indexSsbo); s_indexSsbo = 0; }
    if (s_cullComp)  { rlUnloadShaderProgram(s_cullComp); s_cullComp = 0; }
    s_staticCount = s_dynamicCount = s_activeCount = 0;
    s_gpuReady = s_activeThisFrame = s_initialized = false;
}

int ClusteredLights_AddStatic(const SceneLightDesc *desc)
{
    if (!desc || s_staticCount >= CLUSTERED_MAX_LIGHTS) return -1;
    int idx = s_staticCount++;
    s_staticLights[idx] = *desc;
    return idx;
}

void ClusteredLights_ClearStatic(void) { s_staticCount = 0; }
int  ClusteredLights_GetStaticCount(void) { return s_staticCount; }

void ClusteredLights_PushDynamic(const SceneLightDesc *desc)
{
    if (!desc || s_dynamicCount >= CLUSTERED_MAX_LIGHTS) return;
    s_dynamicLights[s_dynamicCount++] = *desc;
}

void ClusteredLights_UpdateAndCull(Camera3D camera, int sceneWidth, int sceneHeight, float nearPlane, float farPlane)
{
    s_activeThisFrame = false;
    s_activeCount = 0;
    if (!s_initialized || !s_gpuReady || GfxQuality_Get() < GFX_MED || sceneWidth < 8 || sceneHeight < 8) {
        s_dynamicCount = 0;
        return;
    }

    int tierCap = (GfxQuality_Get() >= GFX_ULTRA) ? CLUSTERED_MAX_LIGHTS
                : (GfxQuality_Get() >= GFX_HIGH)  ? 128 : 64;

    // 1. Pack live VFXLight spell lights first (highest gameplay visibility!)
    VFXLightData vfxLights[MAX_VFX_LIGHTS];
    int vfxCount = 0;
    VFXLight_GetActive(vfxLights, &vfxCount, MAX_VFX_LIGHTS);
    for (int i = 0; i < vfxCount && s_activeCount < tierCap; i++) {
        SceneLightDesc d = {0};
        d.position = vfxLights[i].position;
        d.radius = vfxLights[i].radius;
        d.color = vfxLights[i].color;
        d.intensity = (vfxLights[i].color.a / 255.0f) * 3.2f;
        d.type = SCENE_LIGHT_POINT;
        d.sourceRadius = 0.25f;
        d.volumetricGain = 1.6f;
        d.shadowSlot = -1;
        CL_PackLight(&d, &s_gpuLights[s_activeCount++]);
    }

    // 2. Pack transient frame dynamic lights
    for (int i = 0; i < s_dynamicCount && s_activeCount < tierCap; i++)
        CL_PackLight(&s_dynamicLights[i], &s_gpuLights[s_activeCount++]);
    s_dynamicCount = 0;

    // 3. Pack static map lights (lanterns, braziers, torches, runes)
    for (int i = 0; i < s_staticCount && s_activeCount < tierCap; i++)
        CL_PackLight(&s_staticLights[i], &s_gpuLights[s_activeCount++]);

    s_nearPlane = (nearPlane > 0.05f) ? nearPlane : 1.0f;
    s_farPlane  = (farPlane > s_nearPlane + 1.0f) ? farPlane : 240.0f;
    s_sceneW = sceneWidth;
    s_sceneH = sceneHeight;

    // Skip compute culling and per-fragment cluster SSBO reads when zero lights are active.
    if (s_activeCount == 0) return;

#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    unsigned int prep[3] = {s_lightSsbo, s_gridSsbo, s_indexSsbo};
    if (rlvkShaderBuffersPrepareWrite) rlvkShaderBuffersPrepareWrite(prep, 3);

    if (s_activeCount > 0)
        rlUpdateShaderBuffer(s_lightSsbo, s_gpuLights, (unsigned int)(s_activeCount * sizeof(GpuClusteredLight)), 0);

    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    double aspect = (double)sceneWidth / (double)sceneHeight;
    Matrix proj = MatrixPerspective(camera.fovy * DEG2RAD, aspect, (double)s_nearPlane, (double)s_farPlane);
    Matrix invProj = MatrixInvert(proj);

    float nearFar[4] = {s_nearPlane, s_farPlane, logf(s_farPlane / s_nearPlane), (float)CLUSTERED_GRID_Z / logf(s_farPlane / s_nearPlane)};
    int gridDims[4]  = {CLUSTERED_GRID_X, CLUSTERED_GRID_Y, CLUSTERED_GRID_Z, CLUSTERED_MAX_LIGHTS_PER_CELL};

    rlEnableShader(s_cullComp);
    if (s_locViewMat >= 0)    rlSetUniformMatrix(s_locViewMat, view);
    if (s_locInvProj >= 0)    rlSetUniformMatrix(s_locInvProj, invProj);
    if (s_locLightCount >= 0) rlSetUniform(s_locLightCount, &s_activeCount, RL_SHADER_UNIFORM_INT, 1);
    if (s_locNearFar >= 0)    rlSetUniform(s_locNearFar, nearFar, RL_SHADER_UNIFORM_VEC4, 1);
    if (s_locGridDims >= 0)   rlSetUniform(s_locGridDims, gridDims, RL_SHADER_UNIFORM_IVEC4, 1);

    rlBindShaderBuffer(s_lightSsbo, 0);
    rlBindShaderBuffer(s_gridSsbo, 1);
    rlBindShaderBuffer(s_indexSsbo, 2);
    rlComputeShaderDispatch((unsigned int)((CLUSTERED_TOTAL_CLUSTERS + 63) / 64), 1, 1);
    rlDisableShader();

    s_activeThisFrame = true;
#endif
}

void ClusteredLights_BindGraphicsSSBOs(void)
{
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_gpuReady || !rlvkBindGraphicsSSBO) return;
    rlvkBindGraphicsSSBO(4, s_lightSsbo);
    rlvkBindGraphicsSSBO(5, s_gridSsbo);
    rlvkBindGraphicsSSBO(6, s_indexSsbo);
#endif
}

void ClusteredLights_BindUniforms(Shader shader)
{
    if (!shader.id || shader.id == rlGetShaderIdDefault()) return;
    int locEn = GetShaderLocation(shader, "u_clusteredEnabled");
    float en = s_activeThisFrame ? 1.0f : 0.0f;
    if (locEn >= 0) SetShaderValue(shader, locEn, &en, SHADER_UNIFORM_FLOAT);
    if (!s_activeThisFrame) return;

    int locGrid = GetShaderLocation(shader, "u_clusterParams");
    if (locGrid >= 0) {
        float scale = (float)CLUSTERED_GRID_Z / logf(s_farPlane / s_nearPlane);
        float bias  = -((float)CLUSTERED_GRID_Z * logf(s_nearPlane)) / logf(s_farPlane / s_nearPlane);
        float p[4]  = {(float)CLUSTERED_GRID_X, (float)CLUSTERED_GRID_Y, scale, bias};
        SetShaderValue(shader, locGrid, p, SHADER_UNIFORM_VEC4);
    }
    int locRes = GetShaderLocation(shader, "u_clusterScreenInv");
    if (locRes >= 0) {
        float inv[2] = {1.0f / (float)s_sceneW, 1.0f / (float)s_sceneH};
        SetShaderValue(shader, locRes, inv, SHADER_UNIFORM_VEC2);
    }
}

bool         ClusteredLights_IsActive(void) { return s_activeThisFrame; }
int          ClusteredLights_GetActiveLightCount(void) { return s_activeCount; }
unsigned int ClusteredLights_GetLightSSBO(void) { return s_lightSsbo; }
unsigned int ClusteredLights_GetGridSSBO(void)  { return s_gridSsbo; }
unsigned int ClusteredLights_GetIndexSSBO(void) { return s_indexSsbo; }
