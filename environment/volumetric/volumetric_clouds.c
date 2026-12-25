#include "environment/volumetric/volumetric_clouds.h"
#include "environment/environment_system.h"
#include "core/gfx_quality.h"
#include "core/time_fx.h"
#include "rlgl.h"
#include "raymath.h"
#include <stddef.h>

#if defined(__GNUC__) || defined(__clang__)
extern unsigned int rlvkLoadTexture2DMips(int width, int height, int format, int mipmaps) __attribute__((weak));
extern void rlvkBindComputeStorageImage(unsigned int slot, unsigned int texId, int mipLevel, bool layered) __attribute__((weak));
extern void rlvkMemoryBarrierImage(unsigned int texId, bool toShaderRead) __attribute__((weak));
extern bool rlvkFormatSupportsStorageImage(int rlFormat) __attribute__((weak));
#endif

static Texture2D s_cloudTex = {0};
static Texture2D s_shadowTex = {0};
static unsigned int s_cloudComp = 0;
static int s_width = 0, s_height = 0;
static unsigned int s_frameIdx = 0;
static bool s_ready = false;
static bool s_activeThisFrame = false;
static int  s_userOverride = -1; // -1 = tier default (>= ULTRA), 0 = OFF, 1 = ON

void VolumetricClouds_SetEnabled(bool enabled) { s_userOverride = enabled ? 1 : 0; }
bool VolumetricClouds_IsEnabled(void) {
    return (s_userOverride >= 0) ? (s_userOverride != 0) : (GfxQuality_Get() >= GFX_ULTRA);
}

static unsigned int VC_LoadCompute(const char *path)
{
    char *code = LoadFileText(path);
    if (!code) return 0;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    return rlLoadShaderProgramCompute(cs);
}

static bool VC_AllocTarget(int fullW, int fullH)
{
    if (s_cloudTex.id) { rlUnloadTexture(s_cloudTex.id); s_cloudTex = (Texture2D){0}; }
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips) return false;
    int w = fullW / 2;
    int h = fullH / 2;
    if (w < 16) w = 16;
    if (h < 16) h = 16;
    int fmt = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    if (rlvkFormatSupportsStorageImage && !rlvkFormatSupportsStorageImage(fmt))
        return false;
    unsigned int id = rlvkLoadTexture2DMips(w, h, fmt, 1);
    if (!id) return false;
    s_cloudTex = (Texture2D){.id = id, .width = w, .height = h, .mipmaps = 1, .format = fmt};
    SetTextureFilter(s_cloudTex, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(s_cloudTex, TEXTURE_WRAP_CLAMP);
    s_width = w;
    s_height = h;
    return true;
#else
    (void)fullW; (void)fullH;
    return false;
#endif
}

void VolumetricClouds_Init(int width, int height)
{
    VolumetricClouds_Shutdown();
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips || !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage)
        return;
    s_cloudComp = VC_LoadCompute("environment/volumetric/shaders/volumetric_clouds.comp");
    if (!s_cloudComp) return;
    if (!VC_AllocTarget(width, height)) {
        VolumetricClouds_Shutdown();
        return;
    }
    s_ready = true;
    TraceLog(LOG_INFO, "VOLUMETRIC_CLOUDS: temporal cloud layer ready (%dx%d RGBA16F, GFX_ULTRA)",
             s_width, s_height);
#else
    (void)width; (void)height;
#endif
}

void VolumetricClouds_Resize(int width, int height)
{
    if (!s_ready) return;
    int w = width / 2, h = height / 2;
    if (w < 16) w = 16;
    if (h < 16) h = 16;
    if (w == s_width && h == s_height) return;
    s_ready = VC_AllocTarget(width, height);
}

void VolumetricClouds_Shutdown(void)
{
    if (s_cloudTex.id)  { rlUnloadTexture(s_cloudTex.id);  s_cloudTex = (Texture2D){0}; }
    if (s_shadowTex.id) { rlUnloadTexture(s_shadowTex.id); s_shadowTex = (Texture2D){0}; }
    if (s_cloudComp)    { rlUnloadShaderProgram(s_cloudComp); s_cloudComp = 0; }
    s_width = s_height = 0;
    s_ready = false;
    s_activeThisFrame = false;
}

void VolumetricClouds_Update(Camera3D camera)
{
    s_activeThisFrame = false;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_ready || !VolumetricClouds_IsEnabled() || !s_cloudTex.id) return;

    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    double aspect = (s_height > 0) ? ((double)s_width / (double)s_height) : (16.0 / 9.0);
    Matrix proj = MatrixPerspective((double)camera.fovy * DEG2RAD, aspect, 1.0, 2000.0);
    Matrix invVP = MatrixInvert(MatrixMultiply(view, proj));

    Vector3 sunDir = Vector3Normalize(Vector3Negate(Environment_GetSunDirection()));
    Color sc = Environment_GetSunColor();
    float sunI = Environment_GetSunIntensity();
    Vector3 sunCol = { (sc.r / 255.0f) * sunI, (sc.g / 255.0f) * sunI, (sc.b / 255.0f) * sunI };
    Color skyC = Environment_GetSkyAmbient();
    Vector3 skyCol = { skyC.r / 255.0f, skyC.g / 255.0f, skyC.b / 255.0f };

    int outSize[2] = { s_width, s_height };
    float meta[4]  = { TimeFX_Elapsed(), 0.48f /*coverage*/, 1200.0f /*baseAlt*/, 2400.0f /*topAlt*/ };
    int frameMod   = (int)(s_frameIdx & 15u);

    rlEnableShader(s_cloudComp);
    int locInvVP = rlGetLocationUniform(s_cloudComp, "u_invViewProj");
    int locCam   = rlGetLocationUniform(s_cloudComp, "u_camPos");
    int locSunD  = rlGetLocationUniform(s_cloudComp, "u_sunDir");
    int locSunC  = rlGetLocationUniform(s_cloudComp, "u_sunColor");
    int locSkyC  = rlGetLocationUniform(s_cloudComp, "u_skyColor");
    int locOut   = rlGetLocationUniform(s_cloudComp, "u_outSize");
    int locMeta  = rlGetLocationUniform(s_cloudComp, "u_cloudMeta");
    int locFMod  = rlGetLocationUniform(s_cloudComp, "u_frameMod");
    if (locInvVP >= 0) rlSetUniformMatrix(locInvVP, invVP);
    if (locCam   >= 0) rlSetUniform(locCam,  &camera.position, RL_SHADER_UNIFORM_VEC3, 1);
    if (locSunD  >= 0) rlSetUniform(locSunD, &sunDir,          RL_SHADER_UNIFORM_VEC3, 1);
    if (locSunC  >= 0) rlSetUniform(locSunC, &sunCol,          RL_SHADER_UNIFORM_VEC3, 1);
    if (locSkyC  >= 0) rlSetUniform(locSkyC, &skyCol,          RL_SHADER_UNIFORM_VEC3, 1);
    if (locOut   >= 0) rlSetUniform(locOut,  outSize,          RL_SHADER_UNIFORM_IVEC2, 1);
    if (locMeta  >= 0) rlSetUniform(locMeta, meta,             RL_SHADER_UNIFORM_VEC4, 1);
    if (locFMod  >= 0) rlSetUniform(locFMod, &frameMod,        RL_SHADER_UNIFORM_INT, 1);
    rlvkBindComputeStorageImage(0, s_cloudTex.id, 0, false);
    rlComputeShaderDispatch((unsigned int)((s_width + 7) / 8),
                            (unsigned int)((s_height + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_cloudTex.id, true);

    s_frameIdx++;
    s_activeThisFrame = true;
#else
    (void)camera;
#endif
}

bool      VolumetricClouds_IsActive(void)        { return s_ready && s_activeThisFrame; }
Texture2D VolumetricClouds_GetCloudTexture(void) { return s_cloudTex; }
Texture2D VolumetricClouds_GetShadowMap(void)    { return s_shadowTex; }
