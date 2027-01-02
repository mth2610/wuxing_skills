#include "environment/volumetric/volumetric_clouds.h"
#include "environment/environment_system.h"
#include "core/gfx_quality.h"
#include "core/time_fx.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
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
static bool s_hasCachedCloud = false;
static Vector3 s_lastCamPos = {0};
static Vector3 s_lastCamFwd = {0};
static Vector3 s_lastCamUp = {0};
static float s_lastFovy;
static int s_fullWidth, s_fullHeight, s_resizeRetry;
static int s_cloudLoc[8];
static int  s_userOverride = -1; // -1 = tier default (>= ULTRA), 0 = OFF, 1 = ON

void VolumetricClouds_SetEnabled(bool enabled) {
    int next = enabled ? 1 : 0;
    if (s_userOverride != next) { s_hasCachedCloud = false; s_activeThisFrame = false; }
    s_userOverride = next;
}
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
    if (fullW <= 0 || fullH <= 0) return false;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips) return false;
    // Quarter-res cloud slab (320x180 at 720p): clouds are soft high-altitude billows
    // sampled with bilinear filtering in sky_dome.fs.
    int w = fullW / 4;
    int h = fullH / 4;
    if (w < 16) w = 16;
    if (h < 16) h = 16;
    int fmt = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    if (rlvkFormatSupportsStorageImage && !rlvkFormatSupportsStorageImage(fmt))
        return false;
    unsigned int id = rlvkLoadTexture2DMips(w, h, fmt, 1);
    if (!id) return false;
    if (s_cloudTex.id) rlUnloadTexture(s_cloudTex.id);
    s_cloudTex = (Texture2D){.id = id, .width = w, .height = h, .mipmaps = 1, .format = fmt};
    SetTextureFilter(s_cloudTex, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(s_cloudTex, TEXTURE_WRAP_CLAMP);
    s_width = w;
    s_height = h;
    s_hasCachedCloud = false;
    s_activeThisFrame = false;
    s_resizeRetry = 0;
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
    s_fullWidth = width; s_fullHeight = height;
    s_ready = true;
    s_cloudLoc[0] = rlGetLocationUniform(s_cloudComp, "u_invViewProj");
    s_cloudLoc[1] = rlGetLocationUniform(s_cloudComp, "u_camPos");
    s_cloudLoc[2] = rlGetLocationUniform(s_cloudComp, "u_sunDir");
    s_cloudLoc[3] = rlGetLocationUniform(s_cloudComp, "u_sunColor");
    s_cloudLoc[4] = rlGetLocationUniform(s_cloudComp, "u_skyColor");
    s_cloudLoc[5] = rlGetLocationUniform(s_cloudComp, "u_outSize");
    s_cloudLoc[6] = rlGetLocationUniform(s_cloudComp, "u_cloudMeta");
    s_cloudLoc[7] = rlGetLocationUniform(s_cloudComp, "u_frameMod");
    if (!VC_AllocTarget(width, height)) { s_resizeRetry = 60; return; }
    TraceLog(LOG_INFO, "VOLUMETRIC_CLOUDS: temporal cloud layer ready (%dx%d RGBA16F, GFX_ULTRA)",
             s_width, s_height);
#else
    (void)width; (void)height;
#endif
}

void VolumetricClouds_Resize(int width, int height)
{
    if (!s_ready || width <= 0 || height <= 0) return;
    if (width != s_fullWidth || height != s_fullHeight) {
        s_fullWidth = width; s_fullHeight = height;
        s_resizeRetry = 0;
        s_hasCachedCloud = false;
        s_activeThisFrame = false;
    }
    int w = width / 4, h = height / 4;
    if (w < 16) w = 16;
    if (h < 16) h = 16;
    if (s_cloudTex.id && w == s_width && h == s_height) return;
    if (s_resizeRetry > 0) return;
    if (!VC_AllocTarget(width, height)) s_resizeRetry = 60;
}

void VolumetricClouds_Shutdown(void)
{
    if (s_cloudTex.id)  { rlUnloadTexture(s_cloudTex.id);  s_cloudTex = (Texture2D){0}; }
    if (s_shadowTex.id) { rlUnloadTexture(s_shadowTex.id); s_shadowTex = (Texture2D){0}; }
    if (s_cloudComp)    { rlUnloadShaderProgram(s_cloudComp); s_cloudComp = 0; }
    s_width = s_height = s_fullWidth = s_fullHeight = s_resizeRetry = 0;
    s_frameIdx = 0;
    s_ready = false;
    s_activeThisFrame = false;
    s_hasCachedCloud = false;
}

// Conservative upper bound on ray.y across the entire perspective frustum.
// Unlike corner probes this cannot miss an interior ray or a rolled camera.
static bool VC_FrustumSeesCloudSlab(Vector3 fwd, Vector3 right, Vector3 up,
                                    float tanHalf, float aspect)
{
    return fwd.y + tanHalf * (fabsf(right.y) * aspect + fabsf(up.y)) > 0.03f;
}

void VolumetricClouds_Update(Camera3D camera)
{
    s_activeThisFrame = false;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_ready || !VolumetricClouds_IsEnabled()) { s_hasCachedCloud = false; return; }
    if (s_resizeRetry > 0) --s_resizeRetry;
    VolumetricClouds_Resize(s_fullWidth, s_fullHeight);
    int targetW = s_fullWidth / 4, targetH = s_fullHeight / 4;
    if (targetW < 16) targetW = 16;
    if (targetH < 16) targetH = 16;
    if (!s_cloudTex.id || s_width != targetW || s_height != targetH ||
        s_fullWidth <= 0 || s_fullHeight <= 0) return;
    Vector3 fwd = Vector3Subtract(camera.target, camera.position);
    Vector3 right = Vector3CrossProduct(fwd, camera.up);
    if (camera.projection != CAMERA_PERSPECTIVE || !isfinite(camera.fovy) ||
        camera.fovy <= 0.0f || camera.fovy >= 179.0f ||
        !isfinite(Vector3LengthSqr(right)) || Vector3LengthSqr(right) < 1e-12f ||
        !isfinite(Vector3LengthSqr(camera.position))) {
        s_hasCachedCloud = false; return;
    }
    fwd = Vector3Normalize(fwd);
    right = Vector3Normalize(right);
    Vector3 up = Vector3CrossProduct(right, fwd);
    double aspect = (double)s_fullWidth / s_fullHeight;
    float tanHalf = tanf(camera.fovy * DEG2RAD * 0.5f);
    if (!VC_FrustumSeesCloudSlab(fwd, right, up, tanHalf, (float)aspect)) {
        s_hasCachedCloud = false; return;
    }

    // Reuse previous cloud slab across frames: clouds sit at 1200-2400m altitude
    // and drift slowly (~1 px every few seconds), so 4-frame cadence when steady
    // (2-frame while moving slowly) looks silky smooth at 75% lower compute cost.
    bool projectionStable = s_hasCachedCloud &&
        fabsf(camera.fovy - s_lastFovy) < 0.001f &&
        Vector3DotProduct(up, s_lastCamUp) > 0.999995f;
    bool camSteady = projectionStable &&
                     Vector3DistanceSqr(camera.position, s_lastCamPos) < 0.04f &&
                     Vector3DotProduct(fwd, s_lastCamFwd) > 0.99995f;
    bool camSlowMove = projectionStable &&
                       Vector3DistanceSqr(camera.position, s_lastCamPos) < 4.0f &&
                       Vector3DotProduct(fwd, s_lastCamFwd) > 0.9985f;
    // Stagger cloud update onto frame slot 3 (the HiZ/CS/SSGI breathing slot)
    // so cloud raymarching never collides with HiZ+SSR (slot 0) on the same frame.
    if ((camSteady && (s_frameIdx & 3u) != 3u) ||
        (!camSteady && camSlowMove && (s_frameIdx & 1u) == 0u)) {
        s_frameIdx++;
        s_activeThisFrame = true;
        return;
    }
    s_lastCamPos = camera.position;
    s_lastCamFwd = fwd;
    s_lastCamUp = up;
    s_lastFovy = camera.fovy;
    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    Matrix proj = MatrixPerspective((double)camera.fovy * DEG2RAD, aspect, 1.0, 2000.0);
    Matrix invVP = MatrixInvert(MatrixMultiply(view, proj));
    s_hasCachedCloud = true;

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
    int locInvVP = s_cloudLoc[0];
    int locCam   = s_cloudLoc[1];
    int locSunD  = s_cloudLoc[2];
    int locSunC  = s_cloudLoc[3];
    int locSkyC  = s_cloudLoc[4];
    int locOut   = s_cloudLoc[5];
    int locMeta  = s_cloudLoc[6];
    int locFMod  = s_cloudLoc[7];
    if (locInvVP >= 0) rlSetUniformMatrix(locInvVP, invVP);
    if (locCam   >= 0) rlSetUniform(locCam,  &camera.position, RL_SHADER_UNIFORM_VEC3, 1);
    if (locSunD  >= 0) rlSetUniform(locSunD, &sunDir,          RL_SHADER_UNIFORM_VEC3, 1);
    if (locSunC  >= 0) rlSetUniform(locSunC, &sunCol,          RL_SHADER_UNIFORM_VEC3, 1);
    if (locSkyC  >= 0) rlSetUniform(locSkyC, &skyCol,          RL_SHADER_UNIFORM_VEC3, 1);
    if (locOut   >= 0) rlSetUniform(locOut,  outSize,          RL_SHADER_UNIFORM_IVEC2, 1);
    if (locMeta  >= 0) rlSetUniform(locMeta, meta,             RL_SHADER_UNIFORM_VEC4, 1);
    if (locFMod  >= 0) rlSetUniform(locFMod, &frameMod,        RL_SHADER_UNIFORM_INT, 1);
    rlvkMemoryBarrierImage(s_cloudTex.id, false);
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
