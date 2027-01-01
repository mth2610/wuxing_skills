#include "post_process/contact_shadows.h"
#include "post_process/scene_targets.h"
#include "core/gfx_quality.h"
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

static Texture2D s_maskTex = {0};
static unsigned int s_compShader = 0;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
static int s_locDepth = -1;
static int s_locProj = -1;
static int s_locInvProj = -1;
static int s_locSunDirView = -1;
static int s_locParams = -1;
static int s_locOutSize = -1;
#endif
static int s_width = 0, s_height = 0;
static bool s_ready = false;
static int s_fullWidth, s_fullHeight;
static bool s_allocFailed;
static bool s_activeThisFrame = false;
static bool s_hasValidResult = false;
static int  s_userOverride = -1; // -1 = tier default (>= HIGH), 0 = OFF, 1 = ON

void ContactShadows_SetEnabled(bool enabled) {
    int next = enabled ? 1 : 0;
    if (s_userOverride != next) {
        s_activeThisFrame = s_hasValidResult = s_allocFailed = false;
    }
    s_userOverride = next;
}
bool ContactShadows_IsEnabled(void) {
    return (s_userOverride >= 0) ? (s_userOverride != 0) : (GfxQuality_Get() >= GFX_HIGH);
}

#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
static unsigned int CS_LoadCompute(const char *path)
{
    char *code = LoadFileText(path);
    if (!code) return 0;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    return rlLoadShaderProgramCompute(cs);
}
#endif

static void CS_ReleaseTarget(void)
{
    if (s_maskTex.id != 0) {
        rlUnloadTexture(s_maskTex.id);
        s_maskTex = (Texture2D){0};
    }
    s_width = s_height = 0;
    s_activeThisFrame = s_hasValidResult = false;
}

static bool CS_AllocTarget(int width, int height)
{
    CS_ReleaseTarget();
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips) return false;
    // Quarter-resolution screen-space contact mask (320x180 at 720p) matches SSR/SSGI
    // and is bilinearly sampled on lit characters with 4x fewer raymarch invocations.
    int w = width / 4;
    int h = height / 4;
    if (w < 4) w = 4;
    if (h < 4) h = 4;

    int fmt = RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    if (rlvkFormatSupportsStorageImage && !rlvkFormatSupportsStorageImage(fmt))
        return false;

    unsigned int texId = rlvkLoadTexture2DMips(w, h, fmt, 1);
    if (!texId) return false;
    s_maskTex = (Texture2D){.id = texId, .width = w, .height = h, .mipmaps = 1, .format = fmt};
    SetTextureFilter(s_maskTex, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(s_maskTex, TEXTURE_WRAP_CLAMP);
    s_width = w;
    s_height = h;
    return true;
#else
    (void)width;
    (void)height;
    return false;
#endif
}

void ContactShadows_Init(int width, int height)
{
    ContactShadows_Shutdown();
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips || !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage)
        return;
    s_compShader = CS_LoadCompute("post_process/shaders/contact_shadows.comp");
    if (!s_compShader) return;

    s_locDepth      = rlGetLocationUniform(s_compShader, "u_linearDepthTex");
    s_locProj       = rlGetLocationUniform(s_compShader, "u_proj");
    s_locInvProj    = rlGetLocationUniform(s_compShader, "u_invProj");
    s_locSunDirView = rlGetLocationUniform(s_compShader, "u_sunDirView");
    s_locParams     = rlGetLocationUniform(s_compShader, "u_csParams");
    s_locOutSize    = rlGetLocationUniform(s_compShader, "u_outSize");

    s_ready = true;
    ContactShadows_Resize(width, height);
#else
    (void)width;
    (void)height;
#endif
}

void ContactShadows_Resize(int width, int height)
{
    if (!s_ready || width < 8 || height < 8) return;
    if (width == s_fullWidth && height == s_fullHeight) return;
    s_fullWidth = width;
    s_fullHeight = height;
    s_activeThisFrame = s_hasValidResult = s_allocFailed = false;
    int w = width / 4, h = height / 4;
    if (w < 4) w = 4;
    if (h < 4) h = 4;
    if (!ContactShadows_IsEnabled()) {
        CS_ReleaseTarget();
        return;
    }
    if (w != s_width || h != s_height) s_allocFailed = !CS_AllocTarget(width, height);
}

void ContactShadows_Shutdown(void)
{
    CS_ReleaseTarget();
    if (s_compShader) { rlUnloadShaderProgram(s_compShader); s_compShader = 0; }
    s_ready = s_allocFailed = false;
    s_fullWidth = s_fullHeight = 0;

}

void ContactShadows_Build(Texture2D linearDepthTex, Camera3D camera, Vector3 sunToLightWorld)
{
    s_activeThisFrame = false;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_ready || !ContactShadows_IsEnabled() || !linearDepthTex.id || linearDepthTex.width < 1 ||
        linearDepthTex.height < 1 || camera.projection != CAMERA_PERSPECTIVE ||
        !(camera.fovy > 0.0f && camera.fovy < 180.0f)) {
        s_hasValidResult = false;
        return;
    }
    if (!s_width && !s_allocFailed && s_fullWidth && s_fullHeight)
        s_allocFailed = !CS_AllocTarget(s_fullWidth, s_fullHeight);
    if (!s_width) return;

    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    double aspect = (double)s_fullWidth / (double)s_fullHeight;
    Matrix proj = MatrixPerspective((double)camera.fovy * DEG2RAD, aspect,
                                    (double)SceneTargets_GetNearPlane(), (double)SceneTargets_GetFarPlane());
    Matrix invProj = MatrixInvert(proj);

    Vector3 s = Vector3Normalize(sunToLightWorld);
    Vector3 sunView = {
        view.m0 * s.x + view.m4 * s.y + view.m8  * s.z,
        view.m1 * s.x + view.m5 * s.y + view.m9  * s.z,
        view.m2 * s.x + view.m6 * s.y + view.m10 * s.z
    };
    sunView = Vector3Normalize(sunView);

    // x=rayLength(m), y=thickness(m), z=steps, w=fadeMaxDist(m)
    float params[4] = { 0.45f, 0.08f, (GfxQuality_Get() >= GFX_ULTRA) ? 5.0f : 4.0f, 22.0f };
    int outSize[2] = { s_width, s_height };

    rlEnableShader(s_compShader);
    if (s_locDepth      >= 0) rlSetUniformSampler(s_locDepth, linearDepthTex.id);
    if (s_locProj       >= 0) rlSetUniformMatrix(s_locProj, proj);
    if (s_locInvProj    >= 0) rlSetUniformMatrix(s_locInvProj, invProj);
    if (s_locSunDirView >= 0) rlSetUniform(s_locSunDirView, &sunView, RL_SHADER_UNIFORM_VEC3, 1);
    if (s_locParams     >= 0) rlSetUniform(s_locParams, params, RL_SHADER_UNIFORM_VEC4, 1);
    if (s_locOutSize    >= 0) rlSetUniform(s_locOutSize, outSize, RL_SHADER_UNIFORM_IVEC2, 1);

    rlvkBindComputeStorageImage(0, s_maskTex.id, 0, false);
    rlComputeShaderDispatch((unsigned int)((s_width + 7) / 8),
                            (unsigned int)((s_height + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_maskTex.id, true);
    s_activeThisFrame = true;
    s_hasValidResult = true;
#else
    (void)linearDepthTex;
    (void)camera;
    (void)sunToLightWorld;
#endif
}

Texture2D ContactShadows_GetTexture(void) { return s_maskTex; }
bool      ContactShadows_IsActive(void)   { return s_ready && s_activeThisFrame && ContactShadows_IsEnabled(); }
bool      ContactShadows_HasValidResult(void) { return s_ready && s_hasValidResult && ContactShadows_IsEnabled(); }
void      ContactShadows_KeepActiveFromHistory(void) { s_activeThisFrame = s_ready && s_hasValidResult && ContactShadows_IsEnabled(); }
