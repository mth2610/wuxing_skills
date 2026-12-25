#include "environment/atmosphere_lut.h"
#include "environment/environment_system.h"
#include "core/ibl_system.h"
#include "core/gfx_quality.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>

#if defined(__GNUC__) || defined(__clang__)
extern unsigned int rlvkLoadTexture2DMips(int width, int height, int format, int mipmaps) __attribute__((weak));
extern unsigned int rlvkLoadTexture3D(int width, int height, int depth, int format, int mipmaps) __attribute__((weak));
extern void rlvkBindComputeStorageImage(unsigned int slot, unsigned int texId, int mipLevel, bool layered) __attribute__((weak));
extern void rlvkMemoryBarrierImage(unsigned int texId, bool toShaderRead) __attribute__((weak));
extern bool rlvkFormatSupportsStorageImage(int rlFormat) __attribute__((weak));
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
    IBL_SetSkyViewLutTexture(0);
    s_ready = false;
    s_staticLutsBuilt = false;
    s_dirty = true;
}

void AtmosphereLUT_ForceRebuild(void) { s_dirty = true; }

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
    if (!s_dirty && !sunMoved && !altMoved) return;

    s_lastSun = sunToLight;
    s_lastCamAlt = camAltKm;
    s_dirty = false;

    Color sc = Environment_GetSunColor();
    float sunI = Environment_GetSunIntensity();
    Vector3 sunColor = { (sc.r / 255.0f) * sunI, (sc.g / 255.0f) * sunI, (sc.b / 255.0f) * sunI };
    float nightFactor = Environment_GetNightFactor();
    int skySize[2] = { ATMO_SKY_W, ATMO_SKY_H };
    float skyMeta[4] = { camAltKm, nightFactor, 0.80f /*mieG*/, 1.0f };

    // 2. Sky-View Panoramic LUT (192x108)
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

    // 3. Aerial Perspective 3D Frustum Volume (32x32x32)
    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    Matrix proj = MatrixPerspective((double)camera.fovy * DEG2RAD, 16.0 / 9.0, 1.0, 1000.0);
    Matrix invVP = MatrixInvert(MatrixMultiply(view, proj));
    int apSize[3] = { ATMO_AP_SIZE, ATMO_AP_SIZE, ATMO_AP_SIZE };
    rlEnableShader(s_apComp);
    int locATrans = rlGetLocationUniform(s_apComp, "u_transLut");
    int locAMs    = rlGetLocationUniform(s_apComp, "u_msLut");
    int locAInvVP = rlGetLocationUniform(s_apComp, "u_invViewProj");
    int locACam   = rlGetLocationUniform(s_apComp, "u_camPos");
    int locASunD  = rlGetLocationUniform(s_apComp, "u_sunDir");
    int locASunC  = rlGetLocationUniform(s_apComp, "u_sunColor");
    int locAMeta  = rlGetLocationUniform(s_apComp, "u_atmoMeta");
    int locASize  = rlGetLocationUniform(s_apComp, "u_volSize");
    if (locATrans >= 0) rlSetUniformSampler(locATrans, s_transLut.id);
    if (locAMs    >= 0) rlSetUniformSampler(locAMs,    s_msLut.id);
    if (locAInvVP >= 0) rlSetUniformMatrix(locAInvVP, invVP);
    if (locACam   >= 0) rlSetUniform(locACam,  &camera.position, RL_SHADER_UNIFORM_VEC3, 1);
    if (locASunD  >= 0) rlSetUniform(locASunD, &sunToLight,      RL_SHADER_UNIFORM_VEC3, 1);
    if (locASunC  >= 0) rlSetUniform(locASunC, &sunColor,        RL_SHADER_UNIFORM_VEC3, 1);
    if (locAMeta  >= 0) rlSetUniform(locAMeta, skyMeta,          RL_SHADER_UNIFORM_VEC4, 1);
    if (locASize  >= 0) rlSetUniform(locASize, apSize,           RL_SHADER_UNIFORM_IVEC3, 1);
    rlvkBindComputeStorageImage(0, s_apLut3D.id, 0, true);
    rlComputeShaderDispatch((ATMO_AP_SIZE + 3) / 4, (ATMO_AP_SIZE + 3) / 4, (ATMO_AP_SIZE + 3) / 4);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_apLut3D.id, true);

    // Feed live physical Sky-View LUT directly into Dynamic Sky IBL cubemap bake!
    IBL_SetSkyViewLutTexture(s_skyLut.id);
#else
    (void)camera;
#endif
}

bool      AtmosphereLUT_IsReady(void)              { return s_ready && s_staticLutsBuilt; }
Texture2D AtmosphereLUT_GetTransmittanceLUT(void)  { return s_transLut; }
Texture2D AtmosphereLUT_GetMultiScatterLUT(void)   { return s_msLut; }
Texture2D AtmosphereLUT_GetSkyViewLUT(void)        { return s_skyLut; }
Texture2D AtmosphereLUT_GetAerialPerspective3D(void) { return s_apLut3D; }
