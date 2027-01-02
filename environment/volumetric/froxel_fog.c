#include "environment/volumetric/froxel_fog.h"
#include "environment/volumetric/volumetric_fog.h"
#include "environment/environment_system.h"
#include "environment/env_shadow.h"
#include "core/clustered_lights.h"
#include "core/gfx_quality.h"
#include "core/time_fx.h"
#include "post_process/scene_targets.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>

#if defined(__GNUC__) || defined(__clang__)
extern unsigned int rlvkLoadTexture3D(int width, int height, int depth, int format, int mipmaps) __attribute__((weak));
extern void rlvkBindComputeStorageImage(unsigned int slot, unsigned int texId, int mipLevel, bool layered) __attribute__((weak));
extern void rlvkMemoryBarrierImage(unsigned int texId, bool toShaderRead) __attribute__((weak));
extern bool rlvkFormatSupportsStorageImage(int rlFormat) __attribute__((weak));
#endif

static Texture2D s_rawMedia = {0};
static Texture2D s_mediaVol[2] = {{0}, {0}}; // RGBA16F: rgb = scattered radiance, a = extinction
static Texture2D s_scatterVol  = {0};        // RGBA16F: rgb = accumulated in-scatter, a = transmittance
static int s_histIdx = 0;
static bool s_historyValid = false;
static Matrix s_prevViewProj;
static Vector3 s_prevCamPos;
static int s_allocationRetry;
static int s_injectLoc[13], s_temporalLoc[8], s_scatterLoc[4];

static unsigned int s_injectComp   = 0;
static unsigned int s_temporalComp = 0;
static unsigned int s_scatterComp  = 0;

static bool s_ready = false;
static bool s_volumesAllocated = false;
static bool s_consumerRequested = false;
static bool s_activeThisFrame = false;
static int  s_userOverride = -1; // -1 = tier default (>= HIGH), 0 = OFF, 1 = ON

void FroxelFog_SetEnabled(bool enabled) {
    int next = enabled ? 1 : 0;
    if (s_userOverride != next) { s_historyValid = false; s_activeThisFrame = false; }
    s_userOverride = next;
}
bool FroxelFog_IsEnabled(void) {
    return (s_userOverride >= 0) ? (s_userOverride != 0) : (GfxQuality_Get() >= GFX_HIGH);
}
static float s_nearP = 1.0f;
static float s_farP  = 180.0f;
static int s_gridX = FROXEL_GRID_X, s_gridY = FROXEL_GRID_Y, s_gridZ = FROXEL_GRID_Z;

static unsigned int FF_LoadCompute(const char *path)
{
    char *code = LoadFileText(path);
    if (!code) return 0;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    return rlLoadShaderProgramCompute(cs);
}

static bool FF_EnsureVolumes(void)
{
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    int fmt = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    // Use compact 128x72x48 on HIGH and full 160x90x64 on ULTRA
    bool ultra = GfxQuality_Get() >= GFX_ULTRA;
    int x = ultra ? FROXEL_GRID_X : 128;
    int y = ultra ? FROXEL_GRID_Y : 72;
    int z = ultra ? FROXEL_GRID_Z : 48;
    if (s_volumesAllocated && s_gridX == x && s_gridY == y && s_gridZ == z) return true;
    if (s_allocationRetry > 0) { --s_allocationRetry; return s_volumesAllocated; }
    if (!rlvkLoadTexture3D) return false;

    unsigned int m0 = rlvkLoadTexture3D(x, y, z, fmt, 1);
    unsigned int m1 = rlvkLoadTexture3D(x, y, z, fmt, 1);
    unsigned int sc = rlvkLoadTexture3D(x, y, z, fmt, 1);
    unsigned int raw = rlvkLoadTexture3D(x, y, z, fmt, 1);
    if (!m0 || !m1 || !sc || !raw) {
        if (m0) rlUnloadTexture(m0);
        if (m1) rlUnloadTexture(m1);
        if (sc) rlUnloadTexture(sc);
        if (raw) rlUnloadTexture(raw);
        s_allocationRetry = 60;
        return s_volumesAllocated;
    }

    if (s_rawMedia.id) rlUnloadTexture(s_rawMedia.id);
    if (s_mediaVol[0].id) rlUnloadTexture(s_mediaVol[0].id);
    if (s_mediaVol[1].id) rlUnloadTexture(s_mediaVol[1].id);
    if (s_scatterVol.id) rlUnloadTexture(s_scatterVol.id);
    s_gridX = x; s_gridY = y; s_gridZ = z;
    s_allocationRetry = 0;
    s_rawMedia = (Texture2D){.id=raw, .width=x, .height=y, .mipmaps=1, .format=fmt};
    s_mediaVol[0] = (Texture2D){.id = m0, .width = s_gridX, .height = s_gridY, .mipmaps = 1, .format = fmt};
    s_mediaVol[1] = (Texture2D){.id = m1, .width = s_gridX, .height = s_gridY, .mipmaps = 1, .format = fmt};
    s_scatterVol  = (Texture2D){.id = sc, .width = s_gridX, .height = s_gridY, .mipmaps = 1, .format = fmt};
    s_histIdx = 0;
    s_historyValid = false;
    s_volumesAllocated = true;
    TraceLog(LOG_INFO, "FROXEL_FOG: 3D volumetric grid allocated (%dx%dx%d RGBA16F)", s_gridX, s_gridY, s_gridZ);
    return true;
#else
    return false;
#endif
}

void FroxelFog_Init(void)
{
    FroxelFog_Shutdown();
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture3D || !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage)
        return;

    int fmt = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    if (rlvkFormatSupportsStorageImage && !rlvkFormatSupportsStorageImage(fmt))
        return;

    s_injectComp   = FF_LoadCompute("environment/volumetric/shaders/froxel_inject.comp");
    s_temporalComp = FF_LoadCompute("environment/volumetric/shaders/froxel_temporal.comp");
    s_scatterComp  = FF_LoadCompute("environment/volumetric/shaders/froxel_scatter.comp");
    if (!s_injectComp || !s_temporalComp || !s_scatterComp) {
        FroxelFog_Shutdown();
        return;
    }

    s_injectLoc[0] = rlGetLocationUniform(s_injectComp, "u_invViewProj");
    s_injectLoc[1] = rlGetLocationUniform(s_injectComp, "u_camPos");
    s_injectLoc[2] = rlGetLocationUniform(s_injectComp, "u_sunDir");
    s_injectLoc[3] = rlGetLocationUniform(s_injectComp, "u_sunColor");
    s_injectLoc[4] = rlGetLocationUniform(s_injectComp, "u_fogColor");
    s_injectLoc[5] = rlGetLocationUniform(s_injectComp, "u_gridDims");
    s_injectLoc[6] = rlGetLocationUniform(s_injectComp, "u_depthMeta");
    s_injectLoc[7] = rlGetLocationUniform(s_injectComp, "u_fogMeta");
    s_injectLoc[8] = rlGetLocationUniform(s_injectComp, "u_sigMeta");
    s_injectLoc[9] = rlGetLocationUniform(s_injectComp, "u_lightVP");
    s_injectLoc[10] = rlGetLocationUniform(s_injectComp, "u_shadowMap");
    s_injectLoc[11] = rlGetLocationUniform(s_injectComp, "u_shadowEnabled");
    s_injectLoc[12] = rlGetLocationUniform(s_injectComp, "u_viewForward");
    s_temporalLoc[0] = rlGetLocationUniform(s_temporalComp, "u_currMedia");
    s_temporalLoc[1] = rlGetLocationUniform(s_temporalComp, "u_prevMedia");
    s_temporalLoc[2] = rlGetLocationUniform(s_temporalComp, "u_invViewProj");
    s_temporalLoc[3] = rlGetLocationUniform(s_temporalComp, "u_prevViewProj");
    s_temporalLoc[4] = rlGetLocationUniform(s_temporalComp, "u_gridDims");
    s_temporalLoc[5] = rlGetLocationUniform(s_temporalComp, "u_depthMeta");
    s_temporalLoc[6] = rlGetLocationUniform(s_temporalComp, "u_camPos");
    s_temporalLoc[7] = rlGetLocationUniform(s_temporalComp, "u_viewForward");
    s_scatterLoc[0] = rlGetLocationUniform(s_scatterComp, "u_mediaVol");
    s_scatterLoc[1] = rlGetLocationUniform(s_scatterComp, "u_gridDims");
    s_scatterLoc[2] = rlGetLocationUniform(s_scatterComp, "u_depthMeta");
    s_scatterLoc[3] = rlGetLocationUniform(s_scatterComp, "u_rayScale");

    const char *envForce = getenv("WUXING_FROXEL_FORCE");
    s_consumerRequested = (envForce != NULL && atoi(envForce) != 0);
    s_ready = true;
    if (s_consumerRequested) FF_EnsureVolumes();
#endif
}

void FroxelFog_InvalidateHistory(void) { s_historyValid = false; }

void FroxelFog_Shutdown(void)
{
    if (s_rawMedia.id) { rlUnloadTexture(s_rawMedia.id); s_rawMedia = (Texture2D){0}; }
    s_allocationRetry = 0;
    if (s_mediaVol[0].id) { rlUnloadTexture(s_mediaVol[0].id); s_mediaVol[0] = (Texture2D){0}; }
    if (s_mediaVol[1].id) { rlUnloadTexture(s_mediaVol[1].id); s_mediaVol[1] = (Texture2D){0}; }
    if (s_scatterVol.id)  { rlUnloadTexture(s_scatterVol.id);  s_scatterVol  = (Texture2D){0}; }
    if (s_injectComp)     { rlUnloadShaderProgram(s_injectComp);   s_injectComp = 0; }
    if (s_temporalComp)   { rlUnloadShaderProgram(s_temporalComp); s_temporalComp = 0; }
    if (s_scatterComp)    { rlUnloadShaderProgram(s_scatterComp);  s_scatterComp = 0; }
    s_ready = false;
    s_volumesAllocated = false;
    s_consumerRequested = false;
    s_activeThisFrame = false;
    s_historyValid = false;
}

void FroxelFog_Update(Camera3D camera, float nearPlane, float farPlane)
{
    s_activeThisFrame = false;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    // Skip 3-pass 3D compute dispatch (921k voxels) when no shader consumes u_froxelFogTex.
    if (!s_ready || !s_consumerRequested || !FroxelFog_IsEnabled() ||
        !VolumetricFog_IsEnabled() || Fog_GetRenderMode() == FOG_MODE_OFF)
        { s_historyValid = false; return; }
    // Perspective-only froxels use positive axial view depth (clip.w).
    int width = SceneTargets_GetWidth(), height = SceneTargets_GetHeight();
    Vector3 fwd = Vector3Subtract(camera.target, camera.position);
    Vector3 side = Vector3CrossProduct(fwd, camera.up);
    if (width <= 0 || height <= 0 || camera.projection != CAMERA_PERSPECTIVE ||
        !isfinite(camera.fovy) || camera.fovy <= 0.0f || camera.fovy >= 179.0f ||
        !isfinite(Vector3LengthSqr(side)) || Vector3LengthSqr(side) < 1e-12f ||
        !isfinite(Vector3LengthSqr(camera.position))) {
        s_historyValid = false; return;
    }
    fwd = Vector3Normalize(fwd);
    if (!FF_EnsureVolumes()) { s_historyValid = false; return; }

    float nearP = isfinite(nearPlane) && nearPlane > 0.0f ? fmaxf(nearPlane, 0.01f) : 1.0f;
    float farP = isfinite(farPlane) && farPlane > 0.0f ? fminf(farPlane, 220.0f) : 180.0f;
    if (farP <= nearP || farP / nearP <= 1.00001f) { s_historyValid = false; return; }
    if (nearP != s_nearP || farP != s_farP ||
        Vector3DistanceSqr(camera.position, s_prevCamPos) > 400.0f)
        s_historyValid = false;
    s_nearP = nearP; s_farP = farP;
    double aspect = (double)width / height;
    float tanHalf = tanf(camera.fovy * DEG2RAD * 0.5f);
    float rayScale[2] = {tanHalf * (float)aspect, tanHalf};

    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    Matrix proj = MatrixPerspective((double)camera.fovy * DEG2RAD, aspect, (double)s_nearP, (double)s_farP);
    Matrix viewProj = MatrixMultiply(view, proj);
    Matrix invVP = MatrixInvert(viewProj);

    EnvFogConfig fog = Environment_GetFogConfig();
    AtmosphereProfile atmos = Environment_GetAtmosphereProfile();
    if (!atmos.enabled) { s_historyValid = false; return; }
    Vector3 sunToLight = Vector3Normalize(Vector3Negate(Environment_GetSunDirection()));
    Color sc = Environment_GetSunColor();
    float sunI = fmaxf(0.0f, Environment_GetSunIntensity());
    Vector3 sunCol = { (sc.r / 255.0f) * sunI, (sc.g / 255.0f) * sunI, (sc.b / 255.0f) * sunI };
    Vector3 fogCol = { fog.color.r / 255.0f, fog.color.g / 255.0f, fog.color.b / 255.0f };

    unsigned int lightBuffer = ClusteredLights_GetLightSSBO();
    int lightCount = lightBuffer ? ClusteredLights_GetActiveLightCount() : 0;
    if (lightCount < 0) lightCount = 0;
    if (lightCount > 64) lightCount = 64;
    int gridDims[4] = { s_gridX, s_gridY, s_gridZ, lightCount };
    float depthMeta[4] = { s_nearP, s_farP, logf(s_farP / s_nearP), TimeFX_Elapsed() };
    float fogMeta[4]   = {
        fmaxf(atmos.density.baseDensity, 0.004f),
        fmaxf(0.0f, atmos.density.heightFalloff),
        isfinite(atmos.density.baseAltitude) ? atmos.density.baseAltitude : 0.0f,
        isfinite(atmos.optics.mieAnisotropy) ? atmos.optics.mieAnisotropy : 0.65f
    };
    float sigMeta[4] = {
        atmos.density.enableSigmoidLayer ? 1.0f : 0.0f,
        atmos.density.layerAltitude,
        atmos.density.layerThickness,
        atmos.density.layerDensity
    };

    int writeIdx = 1 - s_histIdx;
    int readIdx  = s_histIdx;
    // First frame can inject directly into the history destination.
    unsigned int injectTarget = s_historyValid ? s_rawMedia.id : s_mediaVol[writeIdx].id;

    // Pass 1: Media & Lighting Injection (Height/Sigmoid Fog + Sun Shadow + Clustered Lights)
    rlEnableShader(s_injectComp);
    int locInvVP  = s_injectLoc[0];
    int locCam    = s_injectLoc[1];
    int locSunD   = s_injectLoc[2];
    int locSunC   = s_injectLoc[3];
    int locFogC   = s_injectLoc[4];
    int locGrid   = s_injectLoc[5];
    int locDepthM = s_injectLoc[6];
    int locFogM   = s_injectLoc[7];
    int locSigM   = s_injectLoc[8];
    int locShVP   = s_injectLoc[9];
    int locShMap  = s_injectLoc[10];
    int locShEn   = s_injectLoc[11];
    if (locInvVP  >= 0) rlSetUniformMatrix(locInvVP, invVP);
    if (locCam    >= 0) rlSetUniform(locCam,    &camera.position, RL_SHADER_UNIFORM_VEC3, 1);
    if (locSunD   >= 0) rlSetUniform(locSunD,   &sunToLight,      RL_SHADER_UNIFORM_VEC3, 1);
    if (locSunC   >= 0) rlSetUniform(locSunC,   &sunCol,          RL_SHADER_UNIFORM_VEC3, 1);
    if (locFogC   >= 0) rlSetUniform(locFogC,   &fogCol,          RL_SHADER_UNIFORM_VEC3, 1);
    if (locGrid   >= 0) rlSetUniform(locGrid,   gridDims,         RL_SHADER_UNIFORM_IVEC4, 1);
    if (locDepthM >= 0) rlSetUniform(locDepthM, depthMeta,        RL_SHADER_UNIFORM_VEC4, 1);
    if (locFogM   >= 0) rlSetUniform(locFogM,   fogMeta,          RL_SHADER_UNIFORM_VEC4, 1);
    if (locSigM   >= 0) rlSetUniform(locSigM,   sigMeta,          RL_SHADER_UNIFORM_VEC4, 1);
    if (s_injectLoc[12] >= 0) rlSetUniform(s_injectLoc[12], &fwd, RL_SHADER_UNIFORM_VEC3, 1);
    Texture2D sm = EnvShadow_IsEnabled() ? EnvShadow_GetShadowMap() : (Texture2D){0};
    float shEn = sm.id ? 1.0f : 0.0f;
    if (locShEn >= 0) rlSetUniform(locShEn, &shEn, RL_SHADER_UNIFORM_FLOAT, 1);
    if (sm.id) {
        Matrix lvp = EnvShadow_GetLightVP();
        if (locShVP  >= 0) rlSetUniformMatrix(locShVP, lvp);
        if (locShMap >= 0 && sm.id) rlSetUniformSampler(locShMap, sm.id);
    }
    if (lightBuffer) rlBindShaderBuffer(lightBuffer, 0);
    rlvkMemoryBarrierImage(injectTarget, false);
    rlvkBindComputeStorageImage(0, injectTarget, 0, true);
    rlComputeShaderDispatch((unsigned int)((s_gridX + 3) / 4),
                            (unsigned int)((s_gridY + 3) / 4),
                            (unsigned int)((s_gridZ + 3) / 4));
    rlDisableShader();
    rlvkMemoryBarrierImage(injectTarget, true);

    // Pass 2: Temporal Exponential Blending (stabilizes sub-voxel shafts & light flickers)
    if (s_historyValid) {
        rlEnableShader(s_temporalComp);
        int locCur   = s_temporalLoc[0];
        int locHist  = s_temporalLoc[1];
        int locInv2  = s_temporalLoc[2];
        int locPrev2 = s_temporalLoc[3];
        int locGrid2 = s_temporalLoc[4];
        int locDep2  = s_temporalLoc[5];
        if (locCur   >= 0) rlSetUniformSampler(locCur, s_rawMedia.id);
        if (locHist  >= 0) rlSetUniformSampler(locHist, s_mediaVol[readIdx].id);
        if (locInv2  >= 0) rlSetUniformMatrix(locInv2,  invVP);
        if (locPrev2 >= 0) rlSetUniformMatrix(locPrev2, s_prevViewProj);
        if (locGrid2 >= 0) rlSetUniform(locGrid2, gridDims,  RL_SHADER_UNIFORM_IVEC4, 1);
        if (locDep2  >= 0) rlSetUniform(locDep2,  depthMeta, RL_SHADER_UNIFORM_VEC4, 1);
        if (s_temporalLoc[6] >= 0) rlSetUniform(s_temporalLoc[6], &camera.position, RL_SHADER_UNIFORM_VEC3, 1);
        if (s_temporalLoc[7] >= 0) rlSetUniform(s_temporalLoc[7], &fwd, RL_SHADER_UNIFORM_VEC3, 1);
        rlvkMemoryBarrierImage(s_mediaVol[writeIdx].id, false);
        rlvkBindComputeStorageImage(0, s_mediaVol[writeIdx].id, 0, true);
        rlComputeShaderDispatch((unsigned int)((s_gridX + 3) / 4),
                                (unsigned int)((s_gridY + 3) / 4),
                                (unsigned int)((s_gridZ + 3) / 4));
        rlDisableShader();
        rlvkMemoryBarrierImage(s_mediaVol[writeIdx].id, true);
    }

    // Pass 3: Front-to-Back Beer-Lambert Scatter Integration -> s_scatterVol
    rlEnableShader(s_scatterComp);
    int locMed   = s_scatterLoc[0];
    int locGrid3 = s_scatterLoc[1];
    int locDep3  = s_scatterLoc[2];
    if (locMed   >= 0) rlSetUniformSampler(locMed, s_mediaVol[writeIdx].id);
    if (locGrid3 >= 0) rlSetUniform(locGrid3, gridDims,  RL_SHADER_UNIFORM_IVEC4, 1);
    if (locDep3  >= 0) rlSetUniform(locDep3,  depthMeta, RL_SHADER_UNIFORM_VEC4, 1);
    if (s_scatterLoc[3] >= 0) rlSetUniform(s_scatterLoc[3], rayScale, RL_SHADER_UNIFORM_VEC2, 1);
    rlvkMemoryBarrierImage(s_scatterVol.id, false);
    rlvkBindComputeStorageImage(0, s_scatterVol.id, 0, true);
    rlComputeShaderDispatch((unsigned int)((s_gridX + 7) / 8),
                            (unsigned int)((s_gridY + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_scatterVol.id, true);

    s_histIdx = writeIdx;
    s_prevViewProj = viewProj;
    s_prevCamPos = camera.position;
    s_historyValid = true;
    s_activeThisFrame = true;
#else
    (void)camera; (void)nearPlane; (void)farPlane;
#endif
}

bool      FroxelFog_IsActive(void)           { return s_ready && s_activeThisFrame; }
Texture2D FroxelFog_GetScatterVolume3D(void) { return s_scatterVol; }

Vector4 FroxelFog_GetDepthParams(void)
{
    float logRatio = logf(fmaxf(s_farP / s_nearP, 1.00001f));
    float scale = 1.0f / logRatio;
    float bias  = -logf(s_nearP) / logRatio;
    return (Vector4){ s_nearP, s_farP, scale, bias };
}

void FroxelFog_BindToShader(Shader sh)
{
    if (!sh.id || sh.id == rlGetShaderIdDefault()) return;
    int locEn = GetShaderLocation(sh, "u_froxelFogEnabled");
    if (locEn < 0) return;
    s_consumerRequested = true;
    float en = FroxelFog_IsActive() ? 1.0f : 0.0f;
    if (locEn >= 0) SetShaderValue(sh, locEn, &en, SHADER_UNIFORM_FLOAT);
    if (en > 0.5f) {
        int locTex = GetShaderLocation(sh, "u_froxelFogTex");
        int locDep = GetShaderLocation(sh, "u_froxelDepthParams");
        Vector4 dp = FroxelFog_GetDepthParams();
        if (locTex >= 0 && s_scatterVol.id) SetShaderValueTexture(sh, locTex, s_scatterVol);
        if (locDep >= 0) SetShaderValue(sh, locDep, &dp, SHADER_UNIFORM_VEC4);
    }
}
