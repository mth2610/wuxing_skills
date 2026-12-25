#include "core/ibl_system.h"
#include "core/gfx_quality.h"
#include "environment/environment_system.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
extern unsigned int rlvkLoadTexture2DMips(int width, int height, int format, int mipmaps) __attribute__((weak));
extern unsigned int rlvkLoadTextureCubemapEmpty(int size, int format, int mipmaps) __attribute__((weak));
extern void rlvkBindComputeStorageImage(unsigned int slot, unsigned int texId, int mipLevel, bool layered) __attribute__((weak));
extern void rlvkMemoryBarrierImage(unsigned int texId, bool toShaderRead) __attribute__((weak));
extern bool rlvkFormatSupportsStorageImage(int rlFormat) __attribute__((weak));
#endif

#define IBL_BRDF_LUT_SIZE 128
#define IBL_CUBE_SIZE     64
#define IBL_CUBE_MIPS     5

static Texture2D s_brdfLut = {0};
static Texture2D s_specCube = {0};
static unsigned int s_shSsbo = 0;
static unsigned int s_brdfComp = 0;
static unsigned int s_skyBakeComp = 0;
static unsigned int s_prefilterComp = 0;
static unsigned int s_shReduceComp = 0;

static Vector4 s_shCoeffs[IBL_SH_COEFF_COUNT];
static IBLReflectionProbe s_probes[IBL_MAX_LOCAL_PROBES];
static int s_probeCount = 0;

static bool s_initialized = false;
static bool s_ready = false;
static bool s_dirty = true;
static Vector3 s_lastSunDir = {0};
static Vector3 s_lastSunColor = {0};
static Vector3 s_lastSkyAmb = {0};
static Vector3 s_lastGroundAmb = {0};
static unsigned int s_skyViewLutTexId = 0;

static unsigned int IBL_LoadCompute(const char *path)
{
    char *code = LoadFileText(path);
    if (!code) {
        TraceLog(LOG_WARNING, "IBL: compute shader missing: %s", path);
        return 0;
    }
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    return rlLoadShaderProgramCompute(cs);
}

static Vector3 IBL_ColorToVec3(Color c)
{
    return (Vector3){ c.r / 255.0f, c.g / 255.0f, c.b / 255.0f };
}

static void IBL_BuildAnalyticSHFallback(Vector3 skyCol, Vector3 groundCol)
{
    // Analytical hemisphere L2 SH fallback (exact for sky above Y>0, ground below Y<0)
    memset(s_shCoeffs, 0, sizeof(s_shCoeffs));
    Vector3 avg = Vector3Scale(Vector3Add(skyCol, groundCol), 0.5f);
    Vector3 diff = Vector3Scale(Vector3Subtract(skyCol, groundCol), 0.5f);
    // Band 0 (DC): Y00 = 0.282095 -> coeff = avg / 0.282095
    s_shCoeffs[0] = (Vector4){ avg.x * 3.5449f, avg.y * 3.5449f, avg.z * 3.5449f, 0.0f };
    // Band 1 Y-axis: Y10 = 0.488603 * y
    s_shCoeffs[1] = (Vector4){ diff.x * 1.0233f, diff.y * 1.0233f, diff.z * 1.0233f, 0.0f };
}

void IBL_SetSkyViewLutTexture(unsigned int texId)
{
    if (s_skyViewLutTexId != texId) {
        s_skyViewLutTexId = texId;
        s_dirty = true;
    }
}

void IBL_Init(void)
{
    if (s_initialized) IBL_Shutdown();
    s_initialized = true;
    s_ready = false;
    s_dirty = true;
    s_probeCount = 0;
    memset(s_probes, 0, sizeof(s_probes));
    IBL_BuildAnalyticSHFallback((Vector3){0.35f, 0.45f, 0.65f}, (Vector3){0.18f, 0.16f, 0.14f});

#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips || !rlvkLoadTextureCubemapEmpty ||
        !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage)
        return;

    int fmt = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    if (rlvkFormatSupportsStorageImage && !rlvkFormatSupportsStorageImage(fmt))
        return;

    s_brdfComp      = IBL_LoadCompute("core/shaders/ibl_brdf_lut.comp");
    s_skyBakeComp   = IBL_LoadCompute("core/shaders/ibl_sky_bake.comp");
    s_prefilterComp = IBL_LoadCompute("core/shaders/ibl_prefilter.comp");
    s_shReduceComp  = IBL_LoadCompute("core/shaders/ibl_sh_reduce.comp");

    if (!s_brdfComp || !s_skyBakeComp || !s_prefilterComp || !s_shReduceComp) {
        TraceLog(LOG_WARNING, "IBL: compute shaders unavailable; falling back to analytic SH");
        return;
    }

    unsigned int brdfId = rlvkLoadTexture2DMips(IBL_BRDF_LUT_SIZE, IBL_BRDF_LUT_SIZE, fmt, 1);
    unsigned int cubeId = rlvkLoadTextureCubemapEmpty(IBL_CUBE_SIZE, fmt, IBL_CUBE_MIPS);
    s_shSsbo = rlLoadShaderBuffer(sizeof(s_shCoeffs), s_shCoeffs, RL_DYNAMIC_COPY);
    if (!brdfId || !cubeId || !s_shSsbo) {
        if (brdfId) rlUnloadTexture(brdfId);
        if (cubeId) rlUnloadTexture(cubeId);
        if (s_shSsbo) { rlUnloadShaderBuffer(s_shSsbo); s_shSsbo = 0; }
        TraceLog(LOG_WARNING, "IBL: GPU texture allocation failed; using analytic SH fallback");
        return;
    }

    s_brdfLut  = (Texture2D){.id = brdfId, .width = IBL_BRDF_LUT_SIZE, .height = IBL_BRDF_LUT_SIZE, .mipmaps = 1, .format = fmt};
    s_specCube = (Texture2D){.id = cubeId, .width = IBL_CUBE_SIZE, .height = IBL_CUBE_SIZE, .mipmaps = IBL_CUBE_MIPS, .format = fmt};
    SetTextureFilter(s_brdfLut, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(s_brdfLut, TEXTURE_WRAP_CLAMP);

    // Precompute Split-Sum GGX + Charlie BRDF LUT once at startup
    int lutSz = IBL_BRDF_LUT_SIZE;
    int locSize = rlGetLocationUniform(s_brdfComp, "u_lutSize");
    rlEnableShader(s_brdfComp);
    if (locSize >= 0) rlSetUniform(locSize, &lutSz, RL_SHADER_UNIFORM_INT, 1);
    rlvkBindComputeStorageImage(0, s_brdfLut.id, 0, false);
    rlComputeShaderDispatch((unsigned int)((IBL_BRDF_LUT_SIZE + 7) / 8),
                            (unsigned int)((IBL_BRDF_LUT_SIZE + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_brdfLut.id, true);

    s_ready = true;
    s_dirty = true;
    TraceLog(LOG_INFO, "IBL: Dynamic Sky IBL ready (BRDF %d^2, Specular Cube %d^2 x %d mips + L2 SH)",
             IBL_BRDF_LUT_SIZE, IBL_CUBE_SIZE, IBL_CUBE_MIPS);
#endif
}

void IBL_Shutdown(void)
{
    if (s_brdfLut.id)  { rlUnloadTexture(s_brdfLut.id);  s_brdfLut = (Texture2D){0}; }
    if (s_specCube.id) { rlUnloadTexture(s_specCube.id); s_specCube = (Texture2D){0}; }
    if (s_shSsbo)      { rlUnloadShaderBuffer(s_shSsbo); s_shSsbo = 0; }
    if (s_brdfComp)      { rlUnloadShaderProgram(s_brdfComp);      s_brdfComp = 0; }
    if (s_skyBakeComp)   { rlUnloadShaderProgram(s_skyBakeComp);   s_skyBakeComp = 0; }
    if (s_prefilterComp) { rlUnloadShaderProgram(s_prefilterComp); s_prefilterComp = 0; }
    if (s_shReduceComp)  { rlUnloadShaderProgram(s_shReduceComp);  s_shReduceComp = 0; }
    s_probeCount = 0;
    s_ready = false;
    s_initialized = false;
}

void IBL_ForceRebuild(void) { s_dirty = true; }

static bool Vec3Changed(Vector3 a, Vector3 b, float epsSq)
{
    Vector3 d = Vector3Subtract(a, b);
    return (d.x * d.x + d.y * d.y + d.z * d.z) > epsSq;
}

void IBL_Update(void)
{
    if (!s_initialized) return;

    Vector3 sunToLight = Vector3Negate(Vector3Normalize(Environment_GetSunDirection()));
    float sunI = Environment_GetSunIntensity();
    Vector3 sunCol = Vector3Scale(IBL_ColorToVec3(Environment_GetSunColor()), sunI);
    Vector3 skyAmb = IBL_ColorToVec3(Environment_GetSkyAmbient());
    Vector3 gndAmb = IBL_ColorToVec3(Environment_GetGroundAmbient());
    Vector3 bounce = Environment_GetGroundBounceTint();
    gndAmb = (Vector3){ gndAmb.x * bounce.x * 1.4f, gndAmb.y * bounce.y * 1.4f, gndAmb.z * bounce.z * 1.4f };

    bool envChanged = s_dirty ||
                      Vec3Changed(sunToLight, s_lastSunDir, 1e-4f) ||
                      Vec3Changed(sunCol, s_lastSunColor, 4e-4f) ||
                      Vec3Changed(skyAmb, s_lastSkyAmb, 4e-4f) ||
                      Vec3Changed(gndAmb, s_lastGroundAmb, 4e-4f);
    if (!envChanged) return;

    s_lastSunDir = sunToLight;
    s_lastSunColor = sunCol;
    s_lastSkyAmb = skyAmb;
    s_lastGroundAmb = gndAmb;
    s_dirty = false;

    IBL_BuildAnalyticSHFallback(skyAmb, gndAmb);

#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_ready || GfxQuality_Get() < GFX_MED) return;

    EnvFogConfig fog = Environment_GetFogConfig();
    Vector3 fogCol = IBL_ColorToVec3(fog.color);
    float nightFactor = (sunToLight.y < 0.08f) ? 1.0f : 0.0f;
    int cubeSz = IBL_CUBE_SIZE;
    int hasSkyLut = (s_skyViewLutTexId != 0) ? 1 : 0;

    // 1. Bake Sky + Ground-Bounce into Cubemap Mip 0
    rlEnableShader(s_skyBakeComp);
    int locCubeSz   = rlGetLocationUniform(s_skyBakeComp, "u_cubeSize");
    int locHasLut   = rlGetLocationUniform(s_skyBakeComp, "u_hasSkyLut");
    int locSkyLut   = rlGetLocationUniform(s_skyBakeComp, "u_skyViewLut");
    int locSunDir   = rlGetLocationUniform(s_skyBakeComp, "u_sunToLight");
    int locSunCol   = rlGetLocationUniform(s_skyBakeComp, "u_sunColor");
    int locSkyAmb   = rlGetLocationUniform(s_skyBakeComp, "u_skyAmbient");
    int locGndAmb   = rlGetLocationUniform(s_skyBakeComp, "u_groundAmbient");
    int locFogCol   = rlGetLocationUniform(s_skyBakeComp, "u_fogColor");
    int locNight    = rlGetLocationUniform(s_skyBakeComp, "u_nightFactor");
    if (locCubeSz >= 0) rlSetUniform(locCubeSz, &cubeSz, RL_SHADER_UNIFORM_INT, 1);
    if (locHasLut >= 0) rlSetUniform(locHasLut, &hasSkyLut, RL_SHADER_UNIFORM_INT, 1);
    if (locSkyLut >= 0 && s_skyViewLutTexId != 0) rlSetUniformSampler(locSkyLut, s_skyViewLutTexId);
    if (locSunDir >= 0) rlSetUniform(locSunDir, &sunToLight, RL_SHADER_UNIFORM_VEC3, 1);
    if (locSunCol >= 0) rlSetUniform(locSunCol, &sunCol, RL_SHADER_UNIFORM_VEC3, 1);
    if (locSkyAmb >= 0) rlSetUniform(locSkyAmb, &skyAmb, RL_SHADER_UNIFORM_VEC3, 1);
    if (locGndAmb >= 0) rlSetUniform(locGndAmb, &gndAmb, RL_SHADER_UNIFORM_VEC3, 1);
    if (locFogCol >= 0) rlSetUniform(locFogCol, &fogCol, RL_SHADER_UNIFORM_VEC3, 1);
    if (locNight  >= 0) rlSetUniform(locNight, &nightFactor, RL_SHADER_UNIFORM_FLOAT, 1);
    rlvkBindComputeStorageImage(0, s_specCube.id, 0, true);
    rlComputeShaderDispatch((unsigned int)((IBL_CUBE_SIZE + 7) / 8),
                            (unsigned int)((IBL_CUBE_SIZE + 7) / 8), 6);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_specCube.id, true);

    // 2. GGX Prefilter Mips 1..4 from Mip 0
    rlEnableShader(s_prefilterComp);
    int locSrcCube = rlGetLocationUniform(s_prefilterComp, "u_envCubeSrc");
    int locMipSz   = rlGetLocationUniform(s_prefilterComp, "u_mipSize");
    int locRough   = rlGetLocationUniform(s_prefilterComp, "u_roughness");
    if (locSrcCube >= 0) rlSetUniformSampler(locSrcCube, s_specCube.id);
    for (int mip = 1; mip < IBL_CUBE_MIPS; mip++) {
        int mSize = IBL_CUBE_SIZE >> mip;
        if (mSize < 1) mSize = 1;
        float rough = (float)mip / (float)(IBL_CUBE_MIPS - 1);
        if (locMipSz >= 0) rlSetUniform(locMipSz, &mSize, RL_SHADER_UNIFORM_INT, 1);
        if (locRough >= 0) rlSetUniform(locRough, &rough, RL_SHADER_UNIFORM_FLOAT, 1);
        rlvkBindComputeStorageImage(0, s_specCube.id, mip, true);
        rlComputeShaderDispatch((unsigned int)((mSize + 7) / 8),
                                (unsigned int)((mSize + 7) / 8), 6);
    }
    rlDisableShader();
    rlvkMemoryBarrierImage(s_specCube.id, true);

    // 3. Reduce Cubemap into L2 SH9 Diffuse Irradiance (GPU compute -> SSBO)
    rlEnableShader(s_shReduceComp);
    int locShCube = rlGetLocationUniform(s_shReduceComp, "u_envCubeSrc");
    if (locShCube >= 0) rlSetUniformSampler(locShCube, s_specCube.id);
    rlBindShaderBuffer(s_shSsbo, 0);
    rlComputeShaderDispatch(1, 1, 1);
    rlDisableShader();
#endif
}

bool      IBL_IsReady(void) { return s_ready; }
Texture2D IBL_GetBrdfLut(void) { return s_brdfLut; }
Texture2D IBL_GetSpecularCubemap(void) { return s_specCube; }

void IBL_GetIrradianceSH9(Vector4 outCoeffs[IBL_SH_COEFF_COUNT])
{
    if (!outCoeffs) return;
    memcpy(outCoeffs, s_shCoeffs, sizeof(s_shCoeffs));
}

void IBL_BindSHOnly(Shader sh)
{
    if (!sh.id || sh.id == rlGetShaderIdDefault()) return;
    int locEnabled = GetShaderLocation(sh, "u_iblEnabled");
    float en = (s_initialized && GfxQuality_Get() >= GFX_MED) ? 1.0f : 0.0f;
    if (locEnabled >= 0) SetShaderValue(sh, locEnabled, &en, SHADER_UNIFORM_FLOAT);

    int locSh = GetShaderLocation(sh, "u_iblSH[0]");
    if (locSh < 0) locSh = GetShaderLocation(sh, "u_iblSH");
    if (locSh >= 0) SetShaderValueV(sh, locSh, s_shCoeffs, SHADER_UNIFORM_VEC4, IBL_SH_COEFF_COUNT);
}

void IBL_BindToShader(Shader sh, int brdfSlot, int specCubeSlot)
{
    (void)brdfSlot;
    (void)specCubeSlot;
    if (!sh.id || sh.id == rlGetShaderIdDefault()) return;
    int locEnabled = GetShaderLocation(sh, "u_iblEnabled");
    float en = (s_ready && GfxQuality_Get() >= GFX_MED) ? 1.0f : 0.0f;
    if (locEnabled >= 0) SetShaderValue(sh, locEnabled, &en, SHADER_UNIFORM_FLOAT);

    int locSh = GetShaderLocation(sh, "u_iblSH[0]");
    if (locSh < 0) locSh = GetShaderLocation(sh, "u_iblSH");
    if (locSh >= 0) SetShaderValueV(sh, locSh, s_shCoeffs, SHADER_UNIFORM_VEC4, IBL_SH_COEFF_COUNT);

    if (en > 0.5f) {
        int locBrdf = GetShaderLocation(sh, "u_brdfLut");
        int locCube = GetShaderLocation(sh, "u_iblSpecCube");
        if (locBrdf >= 0 && s_brdfLut.id) {
            SetShaderValueTexture(sh, locBrdf, s_brdfLut);
        }
        if (locCube >= 0 && s_specCube.id) {
            SetShaderValueTexture(sh, locCube, s_specCube);
        }
    }
}

int IBL_AddLocalProbe(const IBLReflectionProbe *probe)
{
    if (!probe || s_probeCount >= IBL_MAX_LOCAL_PROBES) return -1;
    int id = s_probeCount++;
    s_probes[id] = *probe;
    s_probes[id].active = true;
    return id;
}

void IBL_ClearLocalProbes(void)
{
    s_probeCount = 0;
    memset(s_probes, 0, sizeof(s_probes));
}

int IBL_GetLocalProbeCount(void) { return s_probeCount; }

const IBLReflectionProbe *IBL_GetLocalProbe(int index)
{
    if (index < 0 || index >= s_probeCount) return NULL;
    return &s_probes[index];
}
