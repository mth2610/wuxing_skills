#include "taa.h"
#include "scene_targets.h"
#include "core/gfx_quality.h"
#include "rlgl.h"
#include <math.h>
#include <stdlib.h>

#if defined(__GNUC__) || defined(__clang__)
extern bool rlvkSetFramebufferDiscardOnBegin(unsigned int fbId, bool discard) __attribute__((weak));
#endif

static RenderTexture2D s_history[2];
static Shader s_taaShader;
static int s_locHistoryTex = -1, s_locTexelSize = -1, s_locFirstFrame = -1;
static int s_locHistorySamples = -1;
static int s_locCurrDepthTex = -1, s_locPrevDepthTex = -1, s_locDepthValid = -1, s_locDepthTexelSize = -1, s_locFastTaps = -1;
static int s_width, s_height, s_format;
static int s_writeIdx, s_frameIdx, s_historySamples;
static bool s_enabled = true, s_initialized, s_frameActive, s_historyValid;
static bool s_allocationFailed, s_resolvedThisFrame;
static Texture2D s_resolvedSource, s_resolvedTexture;
static Camera3D s_cameraAnchor;
static bool s_hasCameraAnchor;
static int s_steadyFrames;
static unsigned int s_idleFrames;
enum { TAA_SETTLE_FRAMES = 5, TAA_MAX_HISTORY = 8, TAA_IDLE_RELEASE_FRAMES = 300 };
static float s_jitterX, s_jitterY;

/* Halton(2,3), eight samples, recentered to exactly zero mean per cycle.
 * All samples remain within half a pixel. No divisions/loops per frame. */
static const Vector2 s_jitter[8] = {
    {0.5f-0.4453125f, 1.0f/3.0f-0.5f},
    {0.25f-0.4453125f, 2.0f/3.0f-0.5f},
    {0.75f-0.4453125f, 1.0f/9.0f-0.5f},
    {0.125f-0.4453125f, 4.0f/9.0f-0.5f},
    {0.625f-0.4453125f, 7.0f/9.0f-0.5f},
    {0.375f-0.4453125f, 2.0f/9.0f-0.5f},
    {0.875f-0.4453125f, 5.0f/9.0f-0.5f},
    {0.0625f-0.4453125f, 8.0f/9.0f-0.5f}
};

static int SceneFormat(void)
{
    return SceneTargets_IsHDR() ? RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16
                                : RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
}

static bool ValidTarget(RenderTexture2D t)
{
    return t.id != 0 && t.texture.id != 0 && t.texture.width == s_width &&
           t.texture.height == s_height && t.texture.format == s_format;
}

static void DestroyTargets(void)
{
    if (s_history[0].id || s_history[1].id) rlDrawRenderBatchActive();
    for (int i = 0; i < 2; ++i) {
        if (s_history[i].id) UnloadRenderTexture(s_history[i]);
        s_history[i] = (RenderTexture2D){0};
    }
    s_historyValid = false;
    s_historySamples = 0;
    s_writeIdx = 0;
}

static RenderTexture2D LoadHistoryTarget(void)
{
    RenderTexture2D t = {0};
    t.id = rlLoadFramebuffer();
    if (!t.id) return t;
    t.texture = (Texture2D){.id = rlLoadTexture(NULL, s_width, s_height, s_format, 1),
                           .width = s_width, .height = s_height, .mipmaps = 1, .format = s_format};
    if (!t.texture.id) {
        rlUnloadFramebuffer(t.id);
        return (RenderTexture2D){0};
    }
    rlEnableFramebuffer(t.id);
    rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    bool complete = rlFramebufferComplete(t.id);
    rlDisableFramebuffer();
    if (!complete) {
        UnloadRenderTexture(t);
        return (RenderTexture2D){0};
    }
    SetTextureFilter(t.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(t.texture, TEXTURE_WRAP_CLAMP);
#if defined(__GNUC__) || defined(__clang__)
    if (rlvkSetFramebufferDiscardOnBegin) rlvkSetFramebufferDiscardOnBegin(t.id, true);
#endif
    /* Prime both targets so the first-frame sampler has a defined resource
       and Vulkan can establish its initial image layout. Resolve overwrites all pixels. */
    BeginTextureMode(t);
    ClearBackground(BLACK);
    EndTextureMode();
    return t;
}

static bool EnsureTargets(void)
{
    if (ValidTarget(s_history[0]) && ValidTarget(s_history[1])) return true;
    if (s_allocationFailed || s_width < 8 || s_height < 8) return false;
    DestroyTargets();
    s_history[0] = LoadHistoryTarget();
    if (ValidTarget(s_history[0])) s_history[1] = LoadHistoryTarget();
    if (!ValidTarget(s_history[0]) || !ValidTarget(s_history[1])) {
        DestroyTargets();
        s_allocationFailed = true;
        TraceLog(LOG_WARNING, "TAA: history allocation failed; using spatial AA fallback");
        return false;
    }
    return true;
}

static bool Finite3(Vector3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}
static float DistanceSquared(Vector3 a, Vector3 b)
{
    float x = a.x-b.x, y = a.y-b.y, z = a.z-b.z;
    return x*x+y*y+z*z;
}
static bool ValidCamera(Camera3D c)
{
    double x=(double)c.target.x-c.position.x, y=(double)c.target.y-c.position.y, z=(double)c.target.z-c.position.z;
    double ux=c.up.x, uy=c.up.y, uz=c.up.z;
    double d2=x*x+y*y+z*z, u2=ux*ux+uy*uy+uz*uz;
    double cx=y*uz-z*uy, cy=z*ux-x*uz, cz=x*uy-y*ux;
    return c.projection == CAMERA_PERSPECTIVE && Finite3(c.position) &&
           Finite3(c.target) && Finite3(c.up) && isfinite(c.fovy) &&
           c.fovy > 0.0f && c.fovy < 180.0f &&
           d2 > 1e-12 && u2 > 1e-12 && d2 < 1e30 && u2 < 1e30 &&
           cx*cx+cy*cy+cz*cz > 1e-12*d2*u2;
}
static bool SameCameraPose(Camera3D a, Camera3D b)
{
    const float eps2 = 1e-8f;
    return a.projection == b.projection && DistanceSquared(a.position,b.position) <= eps2 &&
           DistanceSquared(a.target,b.target) <= eps2 && DistanceSquared(a.up,b.up) <= eps2 &&
           fabsf(a.fovy-b.fovy) <= 0.001f;
}

void TAA_InvalidateHistory(void)
{
    s_historyValid = false;
    s_historySamples = 0;
    s_hasCameraAnchor = false;
    s_frameActive = false;
    s_resolvedThisFrame = false;
    s_resolvedSource = s_resolvedTexture = (Texture2D){0};
    s_steadyFrames = s_frameIdx = 0;
    s_jitterX = s_jitterY = 0.0f;
}

void TAA_Init(int width, int height)
{
    if (s_initialized) TAA_Shutdown();
    const char *env = getenv("WUXING_TAA");
    if (env) s_enabled = atoi(env) != 0;
    s_initialized = true;
    s_width = width >= 8 && height >= 8 ? width : 0;
    s_height = s_width ? height : 0;
    s_format = SceneFormat();
    s_allocationFailed = false;
    s_idleFrames = 0;
    s_taaShader = LoadShader(0, "post_process/shaders/taa.fs");
    if (s_taaShader.id == rlGetShaderIdDefault()) s_taaShader = (Shader){0};
    if (s_taaShader.id && s_taaShader.locs) {
        s_locHistoryTex = GetShaderLocation(s_taaShader, "u_historyTex");
        s_locTexelSize = GetShaderLocation(s_taaShader, "u_texelSize");
        s_locFirstFrame = GetShaderLocation(s_taaShader, "u_firstFrame");
        s_locHistorySamples = GetShaderLocation(s_taaShader, "u_historySamples");
        s_locCurrDepthTex = GetShaderLocation(s_taaShader, "u_currDepthTex");
        s_locPrevDepthTex = GetShaderLocation(s_taaShader, "u_prevDepthTex");
        s_locDepthValid = GetShaderLocation(s_taaShader, "u_depthValid");
        s_locDepthTexelSize = GetShaderLocation(s_taaShader, "u_depthTexelSize");
        s_locFastTaps = GetShaderLocation(s_taaShader, "u_fastTaps");
    }
    if (!s_taaShader.id || !s_taaShader.locs || s_locHistoryTex < 0 ||
        s_locTexelSize < 0 || s_locFirstFrame < 0 || s_locHistorySamples < 0) {
        if (s_taaShader.id) UnloadShader(s_taaShader);
        s_taaShader = (Shader){0};
        TraceLog(LOG_WARNING, "TAA: resolve shader unavailable or incompatible");
    }
    TAA_InvalidateHistory();
}

void TAA_Resize(int width, int height)
{
    if (!s_initialized || width < 8 || height < 8) return;
    int format = SceneFormat();
    if (width == s_width && height == s_height && format == s_format) return;
    DestroyTargets();
    s_width = width; s_height = height; s_format = format;
    s_allocationFailed = false;
    TAA_InvalidateHistory();
}

void TAA_Shutdown(void)
{
    DestroyTargets();
    if (s_taaShader.id) UnloadShader(s_taaShader);
    s_taaShader = (Shader){0};
    s_locHistoryTex = s_locTexelSize = s_locFirstFrame = s_locHistorySamples = -1;
    s_locCurrDepthTex = s_locPrevDepthTex = s_locDepthValid = s_locDepthTexelSize = s_locFastTaps = -1;
    s_width = s_height = s_format = 0;
    s_initialized = s_allocationFailed = false;
    s_idleFrames = 0;
    TAA_InvalidateHistory();
}

void TAA_ReleaseTargets(void)
{
    DestroyTargets();
    TAA_InvalidateHistory();
    s_idleFrames = 0;
}

void TAA_SetEnabled(bool enabled)
{
    const char *env = getenv("WUXING_TAA");
    if (env) enabled = atoi(env) != 0;
    if (s_enabled != enabled) {
        s_enabled = enabled;
        s_allocationFailed = false;
        if (!enabled) DestroyTargets();
        TAA_InvalidateHistory();
    }
}

bool TAA_IsEnabled(void) { return s_frameActive; }
bool TAA_HasValidHistory(void) { return s_frameActive && s_historyValid && s_historySamples >= 2; }

/* Keep allocations through short movement bursts, reclaim after sustained
 * inactivity. Never free a target in the middle of a render pass. */
static void TAA_IdleFrame(void)
{
    if (s_idleFrames < TAA_IDLE_RELEASE_FRAMES) ++s_idleFrames;
    if (s_idleFrames == TAA_IDLE_RELEASE_FRAMES && (s_history[0].id || s_history[1].id))
        DestroyTargets();
}

void TAA_NextFrame(Camera3D camera, int width, int height)
{
    /* Call at a frame boundary, before any framebuffer or camera is opened. */
    if (s_frameActive && !s_resolvedThisFrame) TAA_InvalidateHistory();
    s_frameActive = s_resolvedThisFrame = false;
    s_resolvedSource = s_resolvedTexture = (Texture2D){0};
    s_jitterX = s_jitterY = 0.0f;
    if (!s_initialized) return;
    if (width >= 8 && height >= 8) TAA_Resize(width, height);
    if (!s_enabled || !s_taaShader.id || width < 8 || height < 8 || !ValidCamera(camera)) {
        TAA_InvalidateHistory();
        TAA_IdleFrame();
        return;
    }
    if (!s_hasCameraAnchor || !SameCameraPose(camera, s_cameraAnchor)) {
        TAA_InvalidateHistory();
        s_cameraAnchor = camera;
        s_hasCameraAnchor = true;
        TAA_IdleFrame();
        return;
    }
    if (s_steadyFrames < TAA_SETTLE_FRAMES && ++s_steadyFrames < TAA_SETTLE_FRAMES) { TAA_IdleFrame(); return; }
    if (!EnsureTargets()) return;
    s_idleFrames = 0;
    s_frameActive = true;
    s_jitterX = s_jitter[s_frameIdx].x;
    s_jitterY = s_jitter[s_frameIdx].y;
    s_frameIdx = (s_frameIdx + 1) & 7;
}

void TAA_GetJitterPixels(float *outJitterX, float *outJitterY)
{
    if (outJitterX) *outJitterX = s_frameActive ? s_jitterX : 0.0f;
    if (outJitterY) *outJitterY = s_frameActive ? s_jitterY : 0.0f;
}

Texture2D TAA_Resolve(Texture2D currHdr)
{
    if (!s_frameActive) return currHdr;
    if (!currHdr.id || currHdr.width != s_width || currHdr.height != s_height ||
        currHdr.format != s_format || !ValidTarget(s_history[0]) || !ValidTarget(s_history[1])) {
        TAA_InvalidateHistory();
        return currHdr;
    }
    if (s_resolvedThisFrame) {
        if (currHdr.id == s_resolvedSource.id) return s_resolvedTexture;
        if (currHdr.id == s_resolvedTexture.id) return currHdr;
        TAA_InvalidateHistory();
        return currHdr;
    }
    int writeIdx = s_writeIdx, readIdx = 1 - writeIdx;
    RenderTexture2D dst = s_history[writeIdx];
    Texture2D hist = s_history[readIdx].texture;
    /* Reject an accidental history texture as input, avoiding feedback and
       treating an already-resolved texture as a new frame. */
    if (currHdr.id == dst.texture.id || currHdr.id == hist.id) {
        TAA_InvalidateHistory();
        return currHdr;
    }
    float texel[2] = {1.0f/(float)s_width, 1.0f/(float)s_height};
    float first = s_historyValid ? 0.0f : 1.0f;
    float samples = (float)s_historySamples;
    Texture2D currDepth = SceneTargets_GetCurrentDepthTexture();
    Texture2D prevDepth = SceneTargets_GetPreviousDepthTexture();
    bool hasDepthPair = s_historyValid &&
                        currDepth.id != 0 && prevDepth.id != 0 &&
                        currDepth.width == prevDepth.width && currDepth.height == prevDepth.height &&
                        currDepth.id != dst.texture.id && prevDepth.id != dst.texture.id &&
                        currDepth.id != hist.id && prevDepth.id != hist.id;
    float depthValid = hasDepthPair ? 1.0f : 0.0f;
    BeginTextureMode(dst);
    BeginShaderMode(s_taaShader);
    SetShaderValueTexture(s_taaShader, s_locHistoryTex, hist);
    SetShaderValue(s_taaShader, s_locTexelSize, texel, SHADER_UNIFORM_VEC2);
    SetShaderValue(s_taaShader, s_locFirstFrame, &first, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_taaShader, s_locHistorySamples, &samples, SHADER_UNIFORM_FLOAT);
    if (s_locCurrDepthTex >= 0) SetShaderValueTexture(s_taaShader, s_locCurrDepthTex, hasDepthPair ? currDepth : currHdr);
    if (s_locPrevDepthTex >= 0) SetShaderValueTexture(s_taaShader, s_locPrevDepthTex, hasDepthPair ? prevDepth : currHdr);
    if (s_locDepthValid >= 0) SetShaderValue(s_taaShader, s_locDepthValid, &depthValid, SHADER_UNIFORM_FLOAT);
    if (s_locDepthTexelSize >= 0) {
        float depthTexel[2] = {
            (hasDepthPair && currDepth.width > 0) ? (1.0f / (float)currDepth.width) : texel[0],
            (hasDepthPair && currDepth.height > 0) ? (1.0f / (float)currDepth.height) : texel[1]
        };
        SetShaderValue(s_taaShader, s_locDepthTexelSize, depthTexel, SHADER_UNIFORM_VEC2);
    }
    if (s_locFastTaps >= 0) {
        /* 5-tap axial cross on HIGH (matches taa.fs contract, 44% fewer full-res
           RGBA16F fetches); full 3x3 rounded neighborhood reserved for ULTRA. */
        float fastTaps = (GfxQuality_Get() >= GFX_ULTRA) ? 0.0f : 1.0f;
        SetShaderValue(s_taaShader, s_locFastTaps, &fastTaps, SHADER_UNIFORM_FLOAT);
    }
    rlDisableColorBlend();
    rlDisableDepthTest();
    rlDisableDepthMask();
    DrawTexturePro(currHdr, (Rectangle){0,0,(float)s_width,-(float)s_height},
                   (Rectangle){0,0,(float)s_width,(float)s_height}, (Vector2){0}, 0.0f, WHITE);
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    rlEnableColorBlend();
    EndShaderMode();
    EndTextureMode();
    s_historyValid = true;
    if (s_historySamples < TAA_MAX_HISTORY) ++s_historySamples;
    s_writeIdx = readIdx;
    s_resolvedThisFrame = true;
    s_resolvedSource = currHdr;
    s_resolvedTexture = dst.texture;
    return dst.texture;
}
