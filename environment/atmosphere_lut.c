#include "environment/atmosphere_lut.h"
#include "environment/environment_system.h"
#include "post_process/scene_targets.h"
#include "core/ibl_system.h"
#include "core/gfx_quality.h"
#include "core/gfx_debug.h"
#include "core/shading/shader_preprocessor.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>

#if defined(__GNUC__) || defined(__clang__)
extern unsigned int rlvkLoadTexture2DMips(int width, int height, int format, int mipmaps) __attribute__((weak));
extern unsigned int rlvkLoadTexture3D(int width, int height, int depth, int format, int mipmaps) __attribute__((weak));
extern void rlvkBindComputeStorageImage(unsigned int slot, unsigned int texId, int mipLevel, bool layered) __attribute__((weak));
extern void rlvkMemoryBarrierImage(unsigned int texId, bool toShaderRead) __attribute__((weak));
extern bool rlvkFormatSupportsStorageImage(int rlFormat) __attribute__((weak));
extern void rlvkPassMark(const char *label) __attribute__((weak));
#endif

#define ATMO_TRANS_W 256
#define ATMO_TRANS_H 64
#define ATMO_MS_SIZE 32
#define ATMO_SKY_W   192
#define ATMO_SKY_H   108
#define ATMO_AP_SIZE 32

static Texture2D s_transLut = {0};
static Texture2D s_msLut    = {0};
static Texture2D s_skyLut   = {0};
static Texture2D s_apLut3D  = {0};

static unsigned int s_transComp  = 0;
static unsigned int s_msComp     = 0;
static unsigned int s_skyComp    = 0;
static unsigned int s_apComp     = 0;

static bool s_ready = false;
static bool s_staticLutsBuilt = false;
static bool s_dirty = true;
static Vector3 s_lastSun = {0};
static float s_lastCamAlt = -9999.0f;
static Vector3 s_lastApCamPos = {0};
static Vector3 s_lastApCamFwd = {0};
static float s_lastApFar = -1.0f;
static bool s_apBuiltOnce = false;

// Unified Full-Screen Sky-Matched Aerial Perspective Pass state
static Shader s_aerialShader = {0};
static int s_locApSkyLut = -1, s_locApBakedSky = -1;
static int s_locApHasSkyLut = -1, s_locApHasBakedSky = -1;
static int s_locApInvVP = -1, s_locApCamPos = -1, s_locApViewFwd = -1;
static int s_locApOrtho = -1, s_locApDepthFar = -1;
static int s_locApSunDir = -1, s_locApSunColor = -1, s_locApSkyAmb = -1, s_locApHaze = -1;
static int s_locApAtmoParams = -1, s_locApRange = -1;

static Texture2D s_activeBakedSky = {0};
static bool s_hasActiveBakedSky = false;
static bool s_hasSkyDomeThisFrame = false;
static bool s_hadSkyDomePrevFrame = false;
static float s_activeSkyNightFloor = 0.0f;

static bool Atmo_AerialShaderValid(void)
{
    return s_aerialShader.id != 0 && s_aerialShader.id != rlGetShaderIdDefault();
}

static void Atmo_LoadAerialShader(void)
{
    if (Atmo_AerialShaderValid()) return;
    const char *path = "environment/shaders/aerial_perspective_pass.fs";
    char *code = ShaderPreprocessor_Load(path);
    if (code) {
        s_aerialShader = LoadShaderFromMemory(NULL, code);
        RL_FREE(code);
    } else {
        s_aerialShader = LoadShader(NULL, path);
    }
    if (!Atmo_AerialShaderValid()) return;
    s_locApSkyLut      = GetShaderLocation(s_aerialShader, "u_skyViewLut");
    s_locApBakedSky    = GetShaderLocation(s_aerialShader, "u_bakedSkyTex");
    s_locApHasSkyLut   = GetShaderLocation(s_aerialShader, "u_hasSkyViewLut");
    s_locApHasBakedSky = GetShaderLocation(s_aerialShader, "u_hasBakedSky");
    s_locApInvVP       = GetShaderLocation(s_aerialShader, "u_invViewProj");
    s_locApCamPos      = GetShaderLocation(s_aerialShader, "u_camPos");
    s_locApViewFwd     = GetShaderLocation(s_aerialShader, "u_viewForward");
    s_locApOrtho       = GetShaderLocation(s_aerialShader, "u_orthographic");
    s_locApDepthFar    = GetShaderLocation(s_aerialShader, "u_depthFar");
    s_locApSunDir      = GetShaderLocation(s_aerialShader, "u_sunDir");
    s_locApSunColor    = GetShaderLocation(s_aerialShader, "u_sunColor");
    s_locApSkyAmb      = GetShaderLocation(s_aerialShader, "u_skyAmbient");
    s_locApHaze        = GetShaderLocation(s_aerialShader, "u_hazeColor");
    s_locApAtmoParams  = GetShaderLocation(s_aerialShader, "u_atmoParams");
    s_locApRange       = GetShaderLocation(s_aerialShader, "u_aerialRange");
}

static unsigned int Atmo_LoadCompute(const char *path)
{
    char *code = LoadFileText(path);
    if (!code) return 0;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    return rlLoadShaderProgramCompute(cs);
}

void AtmosphereLUT_Init(void)
{
    AtmosphereLUT_Shutdown();
    Atmo_LoadAerialShader();
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips || !rlvkLoadTexture3D ||
        !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage)
        return;

    int fmt = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    if (rlvkFormatSupportsStorageImage && !rlvkFormatSupportsStorageImage(fmt))
        return;

    s_transComp = Atmo_LoadCompute("environment/shaders/atmo_transmittance.comp");
    s_msComp    = Atmo_LoadCompute("environment/shaders/atmo_multiscatter.comp");
    s_skyComp   = Atmo_LoadCompute("environment/shaders/atmo_skyview.comp");
    s_apComp    = Atmo_LoadCompute("environment/shaders/atmo_aerial_lut.comp");
    if (!s_transComp || !s_msComp || !s_skyComp || !s_apComp) {
        AtmosphereLUT_Shutdown();
        return;
    }

    unsigned int tId = rlvkLoadTexture2DMips(ATMO_TRANS_W, ATMO_TRANS_H, fmt, 1);
    unsigned int mId = rlvkLoadTexture2DMips(ATMO_MS_SIZE, ATMO_MS_SIZE, fmt, 1);
    unsigned int sId = rlvkLoadTexture2DMips(ATMO_SKY_W,   ATMO_SKY_H,   fmt, 1);
    unsigned int aId = rlvkLoadTexture3D(ATMO_AP_SIZE, ATMO_AP_SIZE, ATMO_AP_SIZE, fmt, 1);
    if (!tId || !mId || !sId || !aId) {
        if (tId) rlUnloadTexture(tId);
        if (mId) rlUnloadTexture(mId);
        if (sId) rlUnloadTexture(sId);
        if (aId) rlUnloadTexture(aId);
        AtmosphereLUT_Shutdown();
        return;
    }

    s_transLut = (Texture2D){.id = tId, .width = ATMO_TRANS_W, .height = ATMO_TRANS_H, .mipmaps = 1, .format = fmt};
    s_msLut    = (Texture2D){.id = mId, .width = ATMO_MS_SIZE, .height = ATMO_MS_SIZE, .mipmaps = 1, .format = fmt};
    s_skyLut   = (Texture2D){.id = sId, .width = ATMO_SKY_W,   .height = ATMO_SKY_H,   .mipmaps = 1, .format = fmt};
    s_apLut3D  = (Texture2D){.id = aId, .width = ATMO_AP_SIZE, .height = ATMO_AP_SIZE, .mipmaps = 1, .format = fmt};

    SetTextureFilter(s_transLut, TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(s_msLut,    TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(s_skyLut,   TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(s_transLut, TEXTURE_WRAP_CLAMP);
    SetTextureWrap(s_msLut,    TEXTURE_WRAP_CLAMP);
    SetTextureWrap(s_skyLut,   TEXTURE_WRAP_CLAMP);

    s_ready = true;
    s_staticLutsBuilt = false;
    s_dirty = true;
    TraceLog(LOG_INFO, "ATMOSPHERE_LUT: Hillaire physical sky LUTs ready (Trans %dx%d, MS %d^2, Sky %dx%d, AP %d^3)",
             ATMO_TRANS_W, ATMO_TRANS_H, ATMO_MS_SIZE, ATMO_SKY_W, ATMO_SKY_H, ATMO_AP_SIZE);
#endif
}

void AtmosphereLUT_Shutdown(void)
{
    if (s_transLut.id) { rlUnloadTexture(s_transLut.id); s_transLut = (Texture2D){0}; }
    if (s_msLut.id)    { rlUnloadTexture(s_msLut.id);    s_msLut    = (Texture2D){0}; }
    if (s_skyLut.id)   { rlUnloadTexture(s_skyLut.id);   s_skyLut   = (Texture2D){0}; }
    if (s_apLut3D.id)  { rlUnloadTexture(s_apLut3D.id);  s_apLut3D  = (Texture2D){0}; }
    if (s_transComp)   { rlUnloadShaderProgram(s_transComp); s_transComp = 0; }
    if (s_msComp)      { rlUnloadShaderProgram(s_msComp);    s_msComp    = 0; }
    if (s_skyComp)     { rlUnloadShaderProgram(s_skyComp);   s_skyComp   = 0; }
    if (s_apComp)      { rlUnloadShaderProgram(s_apComp);    s_apComp    = 0; }
    if (Atmo_AerialShaderValid()) { UnloadShader(s_aerialShader); s_aerialShader = (Shader){0}; }
    IBL_SetSkyViewLutTexture(0);
    s_ready = false;
    s_staticLutsBuilt = false;
    s_dirty = true;
    s_apBuiltOnce = false;
    s_hasActiveBakedSky = false;
    s_hasSkyDomeThisFrame = false;
    s_hadSkyDomePrevFrame = false;
    s_activeBakedSky = (Texture2D){0};
}

void AtmosphereLUT_ForceRebuild(void) { s_dirty = true; s_apBuiltOnce = false; }

void AtmosphereLUT_SetActiveSkyDome(Texture2D bakedSkyTex, bool hasBakedSky,
                                    float nightFloor, float moonVisibility)
{
    (void)moonVisibility;
    s_activeBakedSky = bakedSkyTex;
    s_hasActiveBakedSky = hasBakedSky && bakedSkyTex.id != 0;
    s_activeSkyNightFloor = nightFloor;
    s_hasSkyDomeThisFrame = true;
}

bool AtmosphereLUT_IsAerialPassActive(void)
{
    // Safe to call BOTH during MapManager_Draw (inside SceneTargets_Begin) and post-scene:
    // do NOT gate on SceneTargets_CanRunPostPass() here because that returns false while
    // s_inScenePass == true, which would leave legacy per-shader haze double-applied!
    if (!Atmo_AerialShaderValid()) return false;
    if (SceneTargets_GetWidth() <= 0 || SceneTargets_GetHeight() <= 0) return false;
    if (GfxDebug_GetView() != GFX_DEBUG_NONE) return false;
    EnvFogConfig fog = Environment_GetFogConfig();
    bool hasAtmo = s_hasSkyDomeThisFrame || s_hadSkyDomePrevFrame ||
                   (fog.enabled && fog.density > 0.0001f) ||
                   (SceneTargets_GetFarPlane() > 1500.0f);
    return hasAtmo;
}

void AtmosphereLUT_PreFrame(void)
{
    s_hadSkyDomePrevFrame = s_hasSkyDomeThisFrame;
    s_hasSkyDomeThisFrame = false;
    if (!Atmo_AerialShaderValid()) return;
    if (SceneTargets_GetWidth() <= 0 || SceneTargets_GetHeight() <= 0) return;
    EnvFogConfig fog = Environment_GetFogConfig();
    if (s_hadSkyDomePrevFrame || fog.enabled || SceneTargets_GetFarPlane() > 1500.0f) {
        // Full-resolution linear depth keeps mountain/sky silhouettes 1-to-1 aligned
        // with sceneColor (prevents half-res 1px dark ridge outlines).
        SceneTargets_RequestFullResolutionDepth();
    }
}

void AtmosphereLUT_Update(Camera3D camera)
{
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_ready || GfxQuality_Get() < GFX_MED) return;

    // 1. One-time static LUTs: Transmittance (256x64) + Multi-Scattering (32x32)
    if (!s_staticLutsBuilt) {
        int tSize[2] = { ATMO_TRANS_W, ATMO_TRANS_H };
        rlEnableShader(s_transComp);
        int locTSize = rlGetLocationUniform(s_transComp, "u_outSize");
        if (locTSize >= 0) rlSetUniform(locTSize, tSize, RL_SHADER_UNIFORM_IVEC2, 1);
        rlvkBindComputeStorageImage(0, s_transLut.id, 0, false);
        rlComputeShaderDispatch((ATMO_TRANS_W + 7) / 8, (ATMO_TRANS_H + 7) / 8, 1);
        rlDisableShader();
        rlvkMemoryBarrierImage(s_transLut.id, true);

        int mSize[2] = { ATMO_MS_SIZE, ATMO_MS_SIZE };
        rlEnableShader(s_msComp);
        int locMTrans = rlGetLocationUniform(s_msComp, "u_transLut");
        int locMSize  = rlGetLocationUniform(s_msComp, "u_outSize");
        if (locMTrans >= 0) rlSetUniformSampler(locMTrans, s_transLut.id);
        if (locMSize  >= 0) rlSetUniform(locMSize, mSize, RL_SHADER_UNIFORM_IVEC2, 1);
        rlvkBindComputeStorageImage(0, s_msLut.id, 0, false);
        rlComputeShaderDispatch((ATMO_MS_SIZE + 7) / 8, (ATMO_MS_SIZE + 7) / 8, 1);
        rlDisableShader();
        rlvkMemoryBarrierImage(s_msLut.id, true);

        s_staticLutsBuilt = true;
        s_dirty = true;
    }

    Vector3 sunToLight = Vector3Normalize(Vector3Negate(Environment_GetSunDirection()));
    float camAltKm = fmaxf(camera.position.y * 0.001f, 0.002f);
    Vector3 dSun = Vector3Subtract(sunToLight, s_lastSun);
    bool sunMoved = (dSun.x * dSun.x + dSun.y * dSun.y + dSun.z * dSun.z) > 1e-5f;
    bool altMoved = fabsf(camAltKm - s_lastCamAlt) > 0.05f;
    bool rebuildSky = s_dirty || sunMoved || altMoved;

    Vector3 camFwd = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    float nearP = SceneTargets_GetNearPlane();
    float farP  = SceneTargets_GetFarPlane();
    Vector3 dPos = Vector3Subtract(camera.position, s_lastApCamPos);
    Vector3 dFwd = Vector3Subtract(camFwd, s_lastApCamFwd);
    bool apPoseChanged = !s_apBuiltOnce ||
                         (dPos.x * dPos.x + dPos.y * dPos.y + dPos.z * dPos.z) > 4.0f ||
                         (dFwd.x * dFwd.x + dFwd.y * dFwd.y + dFwd.z * dFwd.z) > 1e-4f ||
                         fabsf(farP - s_lastApFar) > 1.0f;

    if (!rebuildSky && !apPoseChanged) return;

    Color sc = Environment_GetSunColor();
    float sunI = Environment_GetSunIntensity();
    Vector3 sunColor = { (sc.r / 255.0f) * sunI, (sc.g / 255.0f) * sunI, (sc.b / 255.0f) * sunI };
    float nightFactor = Environment_GetNightFactor();
    float skyMeta[4] = { camAltKm, nightFactor, 0.80f /*mieG*/, 1.0f };

    // 2. Sky-View Panoramic LUT (192x108) — rebuild only on sun / altitude change
    if (rebuildSky) {
        s_lastSun = sunToLight;
        s_lastCamAlt = camAltKm;
        s_dirty = false;

        int skySize[2] = { ATMO_SKY_W, ATMO_SKY_H };
        rlEnableShader(s_skyComp);
        int locSTrans = rlGetLocationUniform(s_skyComp, "u_transLut");
        int locSMs    = rlGetLocationUniform(s_skyComp, "u_msLut");
        int locSSunD  = rlGetLocationUniform(s_skyComp, "u_sunDir");
        int locSSunC  = rlGetLocationUniform(s_skyComp, "u_sunColor");
        int locSMeta  = rlGetLocationUniform(s_skyComp, "u_atmoMeta");
        int locSSize  = rlGetLocationUniform(s_skyComp, "u_outSize");
        if (locSTrans >= 0) rlSetUniformSampler(locSTrans, s_transLut.id);
        if (locSMs    >= 0) rlSetUniformSampler(locSMs,    s_msLut.id);
        if (locSSunD  >= 0) rlSetUniform(locSSunD, &sunToLight, RL_SHADER_UNIFORM_VEC3, 1);
        if (locSSunC  >= 0) rlSetUniform(locSSunC, &sunColor,   RL_SHADER_UNIFORM_VEC3, 1);
        if (locSMeta  >= 0) rlSetUniform(locSMeta, skyMeta,     RL_SHADER_UNIFORM_VEC4, 1);
        if (locSSize  >= 0) rlSetUniform(locSSize, skySize,     RL_SHADER_UNIFORM_IVEC2, 1);
        rlvkBindComputeStorageImage(0, s_skyLut.id, 0, false);
        rlComputeShaderDispatch((ATMO_SKY_W + 7) / 8, (ATMO_SKY_H + 7) / 8, 1);
        rlDisableShader();
        rlvkMemoryBarrierImage(s_skyLut.id, true);

        // Feed live physical Sky-View LUT directly into Dynamic Sky IBL cubemap bake!
        IBL_SetSkyViewLutTexture(s_skyLut.id);
    }

    // 3. Aerial Perspective 3D Frustum Volume (32x32x32) — tracks live camera & far plane
    if (rebuildSky || apPoseChanged) {
        s_lastApCamPos = camera.position;
        s_lastApCamFwd = camFwd;
        s_lastApFar = farP;
        s_apBuiltOnce = true;

        int sw = SceneTargets_GetWidth();
        int sh = SceneTargets_GetHeight();
        double aspect = (sw > 0 && sh > 0) ? ((double)sw / (double)sh) : (16.0 / 9.0);
        Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
        Matrix proj = MatrixPerspective((double)camera.fovy * DEG2RAD, aspect, (double)nearP, (double)farP);
        Matrix invVP = MatrixInvert(MatrixMultiply(view, proj));
        int apSize[3] = { ATMO_AP_SIZE, ATMO_AP_SIZE, ATMO_AP_SIZE };
        float farDistKm = fmaxf(farP * 0.001f, 1.0f);

        rlEnableShader(s_apComp);
        int locATrans = rlGetLocationUniform(s_apComp, "u_transLut");
        int locAMs    = rlGetLocationUniform(s_apComp, "u_msLut");
        int locAInvVP = rlGetLocationUniform(s_apComp, "u_invViewProj");
        int locACam   = rlGetLocationUniform(s_apComp, "u_camPos");
        int locASunD  = rlGetLocationUniform(s_apComp, "u_sunDir");
        int locASunC  = rlGetLocationUniform(s_apComp, "u_sunColor");
        int locAMeta  = rlGetLocationUniform(s_apComp, "u_atmoMeta");
        int locASize  = rlGetLocationUniform(s_apComp, "u_volSize");
        int locAFarKm = rlGetLocationUniform(s_apComp, "u_farDistKm");
        if (locATrans >= 0) rlSetUniformSampler(locATrans, s_transLut.id);
        if (locAMs    >= 0) rlSetUniformSampler(locAMs,    s_msLut.id);
        if (locAInvVP >= 0) rlSetUniformMatrix(locAInvVP, invVP);
        if (locACam   >= 0) rlSetUniform(locACam,  &camera.position, RL_SHADER_UNIFORM_VEC3, 1);
        if (locASunD  >= 0) rlSetUniform(locASunD, &sunToLight,      RL_SHADER_UNIFORM_VEC3, 1);
        if (locASunC  >= 0) rlSetUniform(locASunC, &sunColor,        RL_SHADER_UNIFORM_VEC3, 1);
        if (locAMeta  >= 0) rlSetUniform(locAMeta, skyMeta,          RL_SHADER_UNIFORM_VEC4, 1);
        if (locASize  >= 0) rlSetUniform(locASize, apSize,           RL_SHADER_UNIFORM_IVEC3, 1);
        if (locAFarKm >= 0) rlSetUniform(locAFarKm, &farDistKm,      RL_SHADER_UNIFORM_FLOAT, 1);
        rlvkBindComputeStorageImage(0, s_apLut3D.id, 0, true);
        rlComputeShaderDispatch((ATMO_AP_SIZE + 3) / 4, (ATMO_AP_SIZE + 3) / 4, (ATMO_AP_SIZE + 3) / 4);
        rlDisableShader();
        rlvkMemoryBarrierImage(s_apLut3D.id, true);
    }
#else
    (void)camera;
#endif
}

bool AtmosphereLUT_GetAerialParams(Camera3D camera, AtmosphereAerialParams *out)
{
    if (!out) return false;
    if (!SceneTargets_CanRunPostPass()) return false;
    if (GfxDebug_GetView() != GFX_DEBUG_NONE) return false;
    EnvFogConfig fog = Environment_GetFogConfig();
    if (!s_hasSkyDomeThisFrame && !(fog.enabled && fog.density > 0.0001f) &&
        !(SceneTargets_GetFarPlane() > 1500.0f))
        return false;

    Texture2D sceneDepth = SceneTargets_GetCurrentDepthTexture();
    int sw = SceneTargets_GetWidth();
    int sh = SceneTargets_GetHeight();
    if (!sceneDepth.id || sceneDepth.width <= 0 || sceneDepth.height <= 0 || sw <= 0 || sh <= 0)
        return false;

    SceneDepthCamera depthCam;
    bool exactCam = SceneTargets_GetCurrentDepthCamera(&depthCam);
    if (exactCam) camera = depthCam.camera;

    float farP = exactCam ? depthCam.farPlane : SceneTargets_GetFarPlane();
    if (!(farP > 10.0f)) farP = SceneTargets_GetFarPlane();
    float nearP = SceneTargets_GetNearPlane();

    Vector3 viewForward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    if (Vector3LengthSqr(viewForward) < 0.5f) return false;

    Matrix invVP;
    float ortho = (camera.projection == CAMERA_ORTHOGRAPHIC) ? 1.0f : 0.0f;
    if (exactCam) {
        invVP = depthCam.inverseViewProjection;
    } else {
        double aspect = (double)sw / (double)sh;
        Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
        Matrix proj = (ortho > 0.5f)
            ? MatrixOrtho(-camera.fovy * 0.5 * aspect, camera.fovy * 0.5 * aspect,
                          -camera.fovy * 0.5, camera.fovy * 0.5, 0.0001, 150.0)
            : MatrixPerspective((double)camera.fovy * DEG2RAD, aspect, (double)nearP, (double)farP);
        invVP = MatrixInvert(MatrixMultiply(view, proj));
    }

    EnvFrameLighting lighting = Environment_GetFrameLighting();
    Vector3 sunToLight = Vector3Normalize(Vector3Negate(lighting.sunDirection));
    const float inv255 = 1.0f / 255.0f;
    const float sunScale = lighting.sunIntensity * inv255;
    Vector3 sunColor = { lighting.sunColor.r * sunScale, lighting.sunColor.g * sunScale, lighting.sunColor.b * sunScale };
    Vector3 skyAmb   = { lighting.skyAmbient.r * inv255, lighting.skyAmbient.g * inv255, lighting.skyAmbient.b * inv255 };
    Vector3 hazeCol  = { lighting.atmosphere.color.r * inv255, lighting.atmosphere.color.g * inv255, lighting.atmosphere.color.b * inv255 };

    float night = fmaxf(Environment_GetNightFactor(), s_hasSkyDomeThisFrame ? s_activeSkyNightFloor : 0.0f);
    float densityScale = 0.85f;
    if (lighting.atmosphere.enabled && isfinite(lighting.atmosphere.density.baseDensity)) {
        float d = lighting.atmosphere.density.baseDensity;
        densityScale = Clamp(0.55f + d * 88.0f, 0.55f, 1.55f);
    }
    float heightFalloff = (farP > 1500.0f) ? 0.011f : 0.022f;
    float baseAlt = isfinite(lighting.atmosphere.density.baseAltitude) ? lighting.atmosphere.density.baseAltitude : 0.0f;
    float mieG = isfinite(lighting.atmosphere.optics.mieAnisotropy) ? Clamp(lighting.atmosphere.optics.mieAnisotropy, 0.45f, 0.85f) : 0.76f;

    float startDist = (farP > 1500.0f) ? 55.0f : 48.0f;
    float fadeStartFrac = (farP > 1500.0f) ? 0.68f : 0.78f;

    Texture2D skyLut = AtmosphereLUT_GetSkyViewLUT();
    float hasSkyLut = (AtmosphereLUT_IsReady() && skyLut.id != 0) ? 1.0f : 0.0f;
    float hasBaked = (s_hasSkyDomeThisFrame && s_hasActiveBakedSky && s_activeBakedSky.id != 0 && night <= 0.05f) ? 1.0f : 0.0f;

    out->invViewProj = invVP;
    out->camPos = camera.position;
    out->viewForward = viewForward;
    out->orthographic = ortho;
    out->depthFar = farP;
    out->sunDir = sunToLight;
    out->sunColor = sunColor;
    out->skyAmbient = skyAmb;
    out->hazeColor = hazeCol;
    out->atmoParams[0] = night;
    out->atmoParams[1] = densityScale;
    out->atmoParams[2] = heightFalloff;
    out->atmoParams[3] = baseAlt;
    out->aerialRange[0] = startDist;
    out->aerialRange[1] = farP;
    out->aerialRange[2] = fadeStartFrac;
    out->aerialRange[3] = mieG;
    out->skyViewLut = skyLut;
    out->bakedSkyTex = s_activeBakedSky;
    out->hasSkyViewLut = hasSkyLut;
    out->hasBakedSky = hasBaked;
    return true;
}

void AtmosphereLUT_RenderAerialPerspective(Camera3D camera)
{
    if (!Atmo_AerialShaderValid()) return;
    AtmosphereAerialParams ap;
    if (!AtmosphereLUT_GetAerialParams(camera, &ap)) return;

    Texture2D sceneDepth = SceneTargets_GetCurrentDepthTexture();
    int sw = SceneTargets_GetWidth();
    int sh = SceneTargets_GetHeight();
    Texture2D fallback = { rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };

    SceneTargets_BeginVFXBody();
    rlDrawRenderBatchActive();
    rlViewport(0, 0, sw, sh);
    rlMatrixMode(RL_PROJECTION);
    rlPushMatrix();
    rlLoadIdentity();
    rlOrtho(0, sw, sh, 0, 0.0f, 1.0f);
    rlMatrixMode(RL_MODELVIEW);
    rlPushMatrix();
    rlLoadIdentity();
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    BeginShaderMode(s_aerialShader);

    if (s_locApInvVP >= 0)      SetShaderValueMatrix(s_aerialShader, s_locApInvVP, ap.invViewProj);
    if (s_locApCamPos >= 0)     SetShaderValue(s_aerialShader, s_locApCamPos, &ap.camPos, SHADER_UNIFORM_VEC3);
    if (s_locApViewFwd >= 0)    SetShaderValue(s_aerialShader, s_locApViewFwd, &ap.viewForward, SHADER_UNIFORM_VEC3);
    if (s_locApOrtho >= 0)      SetShaderValue(s_aerialShader, s_locApOrtho, &ap.orthographic, SHADER_UNIFORM_FLOAT);
    if (s_locApDepthFar >= 0)   SetShaderValue(s_aerialShader, s_locApDepthFar, &ap.depthFar, SHADER_UNIFORM_FLOAT);
    if (s_locApSunDir >= 0)     SetShaderValue(s_aerialShader, s_locApSunDir, &ap.sunDir, SHADER_UNIFORM_VEC3);
    if (s_locApSunColor >= 0)   SetShaderValue(s_aerialShader, s_locApSunColor, &ap.sunColor, SHADER_UNIFORM_VEC3);
    if (s_locApSkyAmb >= 0)     SetShaderValue(s_aerialShader, s_locApSkyAmb, &ap.skyAmbient, SHADER_UNIFORM_VEC3);
    if (s_locApHaze >= 0)       SetShaderValue(s_aerialShader, s_locApHaze, &ap.hazeColor, SHADER_UNIFORM_VEC3);
    if (s_locApAtmoParams >= 0) SetShaderValue(s_aerialShader, s_locApAtmoParams, ap.atmoParams, SHADER_UNIFORM_VEC4);
    if (s_locApRange >= 0)      SetShaderValue(s_aerialShader, s_locApRange, ap.aerialRange, SHADER_UNIFORM_VEC4);
    if (s_locApHasSkyLut >= 0)  SetShaderValue(s_aerialShader, s_locApHasSkyLut, &ap.hasSkyViewLut, SHADER_UNIFORM_FLOAT);
    if (s_locApHasBakedSky >= 0) SetShaderValue(s_aerialShader, s_locApHasBakedSky, &ap.hasBakedSky, SHADER_UNIFORM_FLOAT);
    if (s_locApSkyLut >= 0)     SetShaderValueTexture(s_aerialShader, s_locApSkyLut, ap.hasSkyViewLut > 0.5f ? ap.skyViewLut : fallback);
    if (s_locApBakedSky >= 0)   SetShaderValueTexture(s_aerialShader, s_locApBakedSky, ap.hasBakedSky > 0.5f ? ap.bakedSkyTex : fallback);

    Rectangle srcRect = { 0.0f, 0.0f, (float)sceneDepth.width, -(float)sceneDepth.height };
    Rectangle dstRect = { 0.0f, 0.0f, (float)sw, (float)sh };
    DrawTexturePro(sceneDepth, srcRect, dstRect, (Vector2){0, 0}, 0.0f, WHITE);

    rlDrawRenderBatchActive();
    EndShaderMode();
    EndBlendMode();
    rlMatrixMode(RL_PROJECTION);
    rlPopMatrix();
    rlMatrixMode(RL_MODELVIEW);
    rlPopMatrix();
    SceneTargets_EndVFXLayer();

#if defined(__GNUC__) || defined(__clang__)
    if (rlvkPassMark) rlvkPassMark("aerial");
#endif
}

bool      AtmosphereLUT_IsReady(void)              { return s_ready && s_staticLutsBuilt; }
Texture2D AtmosphereLUT_GetTransmittanceLUT(void)  { return s_transLut; }
Texture2D AtmosphereLUT_GetMultiScatterLUT(void)   { return s_msLut; }
Texture2D AtmosphereLUT_GetSkyViewLUT(void)        { return s_skyLut; }
Texture2D AtmosphereLUT_GetAerialPerspective3D(void) { return s_apLut3D; }
