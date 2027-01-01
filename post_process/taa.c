#include "taa.h"
#include "scene_targets.h"
#include "core/gfx_quality.h"
#include "core/gfx_debug.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stdlib.h>

#if defined(__GNUC__) || defined(__clang__)
extern bool rlvkSetFramebufferDiscardOnBegin(unsigned int fbId, bool discard) __attribute__((weak));
extern void rlvkSetGlobalMipLodBias(float bias) __attribute__((weak));
#endif

static RenderTexture2D s_history[2];
static Shader s_taaShader;
static int s_locHistoryTex = -1, s_locTexelSize = -1, s_locHistoryTexelSize = -1, s_locFirstFrame = -1;
static int s_locHistorySamples = -1;
static int s_locCurrDepthTex = -1, s_locPrevDepthTex = -1, s_locDepthValid = -1, s_locDepthTexelSize = -1, s_locFastTaps = -1;
static int s_locDepthFar = -1;
static int s_locVelocityTex = -1, s_locFlagsTex = -1, s_locHasVelocity = -1;
static int s_locHasCameraReproj = -1, s_locInvCurrVP = -1, s_locPrevVP = -1;
static int s_locCamPos = -1, s_locCamForward = -1, s_locJitterUV = -1;
static int s_locGfxDebugView = -1;
static int s_locPrevJitterUV = -1;
static Vector2 s_prevJitterUV;
static int s_historyDebugView;

static int s_width, s_height, s_outWidth, s_outHeight, s_format;
static int s_writeIdx, s_frameIdx, s_historySamples;
static bool s_enabled = true, s_initialized, s_frameActive, s_historyValid;
static bool s_allocationFailed, s_resolvedThisFrame;
static Texture2D s_resolvedSource, s_resolvedTexture;
static Camera3D s_currCamera, s_prevCamera;
static bool s_hasPrevCamera;
static Matrix s_currVP, s_prevVP;
static bool s_hasPrevVP;
static unsigned int s_idleFrames;
enum { TAA_MAX_HISTORY = 8, TAA_IDLE_RELEASE_FRAMES = 300 };
static float s_jitterX, s_jitterY;
static bool s_cameraMoved;

/* 8-sample Halton(2,3) subpixel jitter (compact +/-0.34 px span, zero mean).
   Balances Karis SIGGRAPH 2014 temporal supersampling coverage against crisp
   texture retention, paired with negative mipLodBias (-0.35) on rlvk. */
static const Vector2 s_jitter[8] = {
    { 0.041015625f, -0.145833333f},
    {-0.146484375f,  0.229166667f},
    { 0.228515625f, -0.312500000f},
    {-0.240234375f, -0.062500000f},
    { 0.134765625f,  0.312500000f},
    {-0.052734375f, -0.229166667f},
    { 0.322265625f,  0.145833333f},
    {-0.287109375f,  0.062500000f}
};

static int SceneFormat(void)
{
    return SceneTargets_GetColorFormat();
}

// Zero means follow the render size. An explicit display size survives scale changes.
static bool UseDisplaySize(void)
{
    return s_outWidth >= s_width && s_outHeight >= s_height && s_outWidth >= 8 && s_outHeight >= 8;
}

static int ActiveOutW(void) { return UseDisplaySize() ? s_outWidth : s_width; }
static int ActiveOutH(void) { return UseDisplaySize() ? s_outHeight : s_height; }

static void TAA_SyncMipBias(bool active)
{
#if defined(__GNUC__) || defined(__clang__)
    if (!rlvkSetGlobalMipLodBias) return;
    if (!active || s_width < 8) {
        rlvkSetGlobalMipLodBias(0.0f);
        return;
    }
    int ow = ActiveOutW();
    float scaleBias = (ow > s_width) ? log2f((float)s_width / (float)ow) : 0.0f;
    float bias = -0.35f + scaleBias;
    if (bias < -1.0f) bias = -1.0f;
    rlvkSetGlobalMipLodBias(bias);
#else
    (void)active;
#endif
}

static bool ValidTarget(RenderTexture2D t)
{
    int ow = ActiveOutW(), oh = ActiveOutH();
    return t.id != 0 && t.texture.id != 0 && t.texture.width == ow &&
           t.texture.height == oh && t.texture.format == s_format;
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
    int ow = ActiveOutW(), oh = ActiveOutH();
    RenderTexture2D t = {0};
    t.id = rlLoadFramebuffer();
    if (!t.id) return t;
    t.texture = (Texture2D){.id = rlLoadTexture(NULL, ow, oh, s_format, 1),
                           .width = ow, .height = oh, .mipmaps = 1, .format = s_format};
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
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return x * x + y * y + z * z;
}
static bool ValidCamera(Camera3D c)
{
    double x = (double)c.target.x - c.position.x, y = (double)c.target.y - c.position.y, z = (double)c.target.z - c.position.z;
    double ux = c.up.x, uy = c.up.y, uz = c.up.z;
    double d2 = x * x + y * y + z * z, u2 = ux * ux + uy * uy + uz * uz;
    double cx = y * uz - z * uy, cy = z * ux - x * uz, cz = x * uy - y * ux;
    return c.projection == CAMERA_PERSPECTIVE && Finite3(c.position) &&
           Finite3(c.target) && Finite3(c.up) && isfinite(c.fovy) &&
           c.fovy > 0.0f && c.fovy < 180.0f &&
           d2 > 1e-12 && u2 > 1e-12 && d2 < 1e30 && u2 < 1e30 &&
           cx * cx + cy * cy + cz * cz > 1e-12 * d2 * u2;
}

static bool IsCameraCut(Camera3D a, Camera3D b)
{
    if (a.projection != b.projection) return true;
    if (fabsf(a.fovy - b.fovy) > 12.0f) return true;
    if (DistanceSquared(a.position, b.position) > 64.0f) return true; // >8 m teleport
    Vector3 fa = Vector3Normalize(Vector3Subtract(a.target, a.position));
    Vector3 fb = Vector3Normalize(Vector3Subtract(b.target, b.position));
    return Vector3DotProduct(fa, fb) < 0.35f; // >~70 deg snap cut
}

static bool IsCameraStationary(Camera3D a, Camera3D b)
{
    return a.projection == b.projection &&
           fabsf(a.fovy - b.fovy) < 1e-4f &&
           DistanceSquared(a.position, b.position) < 1e-8f &&
           DistanceSquared(a.target, b.target) < 1e-8f &&
           DistanceSquared(a.up, b.up) < 1e-8f;
}

static Matrix ComputeViewProj(Camera3D cam, int w, int h)
{
    double aspect = (h > 0) ? ((double)w / (double)h) : 1.0;
    Matrix view = MatrixLookAt(cam.position, cam.target, cam.up);
    Matrix proj = MatrixPerspective(cam.fovy * DEG2RAD, aspect,
                                    (double)SceneTargets_GetNearPlane(),
                                    (double)SceneTargets_GetFarPlane());
    return MatrixMultiply(view, proj);
}

void TAA_InvalidateHistory(void)
{
    if (s_frameActive) TAA_SyncMipBias(false);
    s_historyValid = false;
    s_historySamples = 0;
    s_hasPrevCamera = false;
    s_hasPrevVP = false;
    s_frameActive = false;
    s_resolvedThisFrame = false;
    s_resolvedSource = s_resolvedTexture = (Texture2D){0};
    s_prevJitterUV = (Vector2){0};
    s_historyDebugView = 0;
    s_frameIdx = 0;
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
    s_outWidth = s_outHeight = 0;
    s_format = SceneFormat();
    s_allocationFailed = false;
    s_idleFrames = 0;
    s_taaShader = LoadShader(0, "post_process/shaders/taa.fs");
    if (s_taaShader.id == rlGetShaderIdDefault()) s_taaShader = (Shader){0};
    if (s_taaShader.id && s_taaShader.locs) {
        s_locHistoryTex = GetShaderLocation(s_taaShader, "u_historyTex");
        s_locTexelSize = GetShaderLocation(s_taaShader, "u_texelSize");
        s_locHistoryTexelSize = GetShaderLocation(s_taaShader, "u_historyTexelSize");
        s_locFirstFrame = GetShaderLocation(s_taaShader, "u_firstFrame");
        s_locHistorySamples = GetShaderLocation(s_taaShader, "u_historySamples");
        s_locCurrDepthTex = GetShaderLocation(s_taaShader, "u_currDepthTex");
        s_locPrevDepthTex = GetShaderLocation(s_taaShader, "u_prevDepthTex");
        s_locDepthValid = GetShaderLocation(s_taaShader, "u_depthValid");
        s_locDepthTexelSize = GetShaderLocation(s_taaShader, "u_depthTexelSize");
        s_locFastTaps = GetShaderLocation(s_taaShader, "u_fastTaps");
        s_locDepthFar = GetShaderLocation(s_taaShader, "u_depthFar");
        s_locVelocityTex = GetShaderLocation(s_taaShader, "u_velocityTex");
        s_locFlagsTex = GetShaderLocation(s_taaShader, "u_flagsTex");
        s_locHasVelocity = GetShaderLocation(s_taaShader, "u_hasVelocity");
        s_locHasCameraReproj = GetShaderLocation(s_taaShader, "u_hasCameraReproj");
        s_locInvCurrVP = GetShaderLocation(s_taaShader, "u_invCurrViewProj");
        s_locPrevVP = GetShaderLocation(s_taaShader, "u_prevViewProj");
        s_locCamPos = GetShaderLocation(s_taaShader, "u_camPos");
        s_locCamForward = GetShaderLocation(s_taaShader, "u_camForward");
        s_locJitterUV = GetShaderLocation(s_taaShader, "u_jitterUV");
        s_locPrevJitterUV = GetShaderLocation(s_taaShader, "u_prevJitterUV");
        s_locGfxDebugView = GetShaderLocation(s_taaShader, "u_gfxDebugView");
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
    s_width = width; s_height = height; s_format = format;
    // Dynamic render scale can change while both history images still fit.
    if (!ValidTarget(s_history[0]) || !ValidTarget(s_history[1])) DestroyTargets();
    s_allocationFailed = false;
    TAA_InvalidateHistory();
}

void TAA_SetOutputSize(int displayWidth, int displayHeight)
{
    if (!s_initialized || displayWidth < 8 || displayHeight < 8) return;
    if (displayWidth == s_outWidth && displayHeight == s_outHeight) return;
    int oldW = ActiveOutW(), oldH = ActiveOutH();
    s_outWidth = displayWidth;
    s_outHeight = displayHeight;
    if (oldW == ActiveOutW() && oldH == ActiveOutH()) return;
    DestroyTargets();
    s_allocationFailed = false;
    TAA_InvalidateHistory();
}

void TAA_Shutdown(void)
{
    DestroyTargets();
    if (s_taaShader.id) UnloadShader(s_taaShader);
    s_taaShader = (Shader){0};
    s_locHistoryTex = s_locTexelSize = s_locHistoryTexelSize = s_locFirstFrame = s_locHistorySamples = -1;
    s_locCurrDepthTex = s_locPrevDepthTex = s_locDepthValid = s_locDepthTexelSize = s_locFastTaps = s_locDepthFar = -1;
    s_locVelocityTex = s_locFlagsTex = s_locHasVelocity = s_locHasCameraReproj = -1;
    s_locInvCurrVP = s_locPrevVP = s_locCamPos = s_locCamForward = s_locJitterUV = -1;
    s_locPrevJitterUV = s_locGfxDebugView = -1;
    s_width = s_height = s_outWidth = s_outHeight = s_format = 0;
    s_initialized = s_allocationFailed = false;
    s_idleFrames = 0;
    TAA_InvalidateHistory();
}

void TAA_ReleaseTargets(void)
{
    DestroyTargets();
    TAA_InvalidateHistory();
    s_allocationFailed = false;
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

static void TAA_IdleFrame(void)
{
    if (s_idleFrames < TAA_IDLE_RELEASE_FRAMES) ++s_idleFrames;
    if (s_idleFrames == TAA_IDLE_RELEASE_FRAMES && (s_history[0].id || s_history[1].id))
        DestroyTargets();
}

void TAA_NextFrame(Camera3D camera, int width, int height)
{
    if (s_frameActive && !s_resolvedThisFrame) TAA_InvalidateHistory();
    s_frameActive = s_resolvedThisFrame = false;
    s_resolvedSource = s_resolvedTexture = (Texture2D){0};
    s_jitterX = s_jitterY = 0.0f;
    if (!s_initialized) return;
    if (width >= 8 && height >= 8) TAA_Resize(width, height);
    if (!s_enabled || !s_taaShader.id || width < 8 || height < 8 || !ValidCamera(camera)) {
        TAA_SyncMipBias(false);
        TAA_InvalidateHistory();
        TAA_IdleFrame();
        return;
    }

    if (!EnsureTargets()) {
        TAA_SyncMipBias(false);
        TAA_InvalidateHistory();
        return;
    }
    Matrix nextVP = ComputeViewProj(camera, width, height);
    if (!s_hasPrevCamera || IsCameraCut(camera, s_prevCamera)) {
        TAA_InvalidateHistory();
        s_prevVP = nextVP;
        s_hasPrevVP = false;
        s_cameraMoved = false;
    } else {
        s_cameraMoved = !IsCameraStationary(camera, s_prevCamera);
        s_prevVP = s_currVP;
        s_hasPrevVP = true;
    }
    s_currCamera = camera;
    s_prevCamera = camera;
    s_hasPrevCamera = true;
    s_currVP = nextVP;
    SceneTargets_PublishCameraMatrices(s_currVP, s_prevVP, s_hasPrevVP);
    if (s_locCurrDepthTex >= 0 && s_locPrevDepthTex >= 0) SceneTargets_RequestDepth();

    TAA_SyncMipBias(true);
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
    // A second call with the already upscaled result is idempotent too.
    if (s_resolvedThisFrame && currHdr.id == s_resolvedTexture.id &&
        currHdr.width == s_resolvedTexture.width && currHdr.height == s_resolvedTexture.height &&
        currHdr.format == s_resolvedTexture.format) return currHdr;
    if (!currHdr.id || currHdr.width != s_width || currHdr.height != s_height ||
        currHdr.format != s_format || !ValidTarget(s_history[0]) || !ValidTarget(s_history[1])) {
        TAA_InvalidateHistory();
        return currHdr;
    }
    if (s_resolvedThisFrame) {
        if (currHdr.id == s_resolvedSource.id) return s_resolvedTexture;
        TAA_InvalidateHistory();
        return currHdr;
    }
    int writeIdx = s_writeIdx, readIdx = 1 - writeIdx;
    RenderTexture2D dst = s_history[writeIdx];
    Texture2D hist = s_history[readIdx].texture;
    if (currHdr.id == dst.texture.id || currHdr.id == hist.id) {
        TAA_InvalidateHistory();
        return currHdr;
    }

    int ow = dst.texture.width, oh = dst.texture.height;
    float texel[2] = {1.0f / (float)s_width, 1.0f / (float)s_height};
    float histTexel[2] = {1.0f / (float)ow, 1.0f / (float)oh};
    int dv = (int)GfxDebug_GetView();
    int debugOutput = (dv == 11 || dv == 12) ? dv : 0;
    // Views 11/12 write diagnostic data into the ping-pong attachment.
    // Never blend that data into a normal frame on exit.
    if (s_historyDebugView && !debugOutput) {
        s_historyValid = false;
        s_historySamples = 0;
    }
    float first = s_historyValid ? 0.0f : 1.0f;
    float samples = (float)s_historySamples;
    Texture2D currDepth = SceneTargets_GetCurrentDepthTexture();
    Texture2D prevDepth = SceneTargets_GetPreviousDepthTexture();
    bool hasDepthPair = s_historyValid && s_locCurrDepthTex >= 0 && s_locPrevDepthTex >= 0 &&
                        currDepth.id != 0 && prevDepth.id != 0 && currDepth.id != prevDepth.id &&
                        currDepth.width > 0 && currDepth.height > 0 &&
                        currDepth.width == prevDepth.width && currDepth.height == prevDepth.height &&
                        currDepth.id != dst.texture.id && prevDepth.id != dst.texture.id &&
                        currDepth.id != hist.id && prevDepth.id != hist.id;
    float depthValid = hasDepthPair ? 1.0f : 0.0f;

    Texture2D velTex = SceneTargets_GetGBufferVelocity();
    Texture2D flagsTex = SceneTargets_GetGBufferFlags();
    float hasVel = (s_locVelocityTex >= 0 && s_locFlagsTex >= 0 &&
                    velTex.id && flagsTex.id && velTex.id != dst.texture.id && flagsTex.id != dst.texture.id &&
                    velTex.width == s_width && velTex.height == s_height &&
                    flagsTex.width == s_width && flagsTex.height == s_height) ? 1.0f : 0.0f;
    // Missing depth binds a color fallback, never reconstruct positions from it.
    float hasCamReproj = (hasDepthPair && s_hasPrevVP && s_cameraMoved &&
                          s_locInvCurrVP >= 0 && s_locPrevVP >= 0) ? 1.0f : 0.0f;
    if (s_cameraMoved && hasCamReproj == 0.0f && hasVel == 0.0f) {
        first = 1.0f;
        samples = 0.0f;
        s_historySamples = 0;
    }
    Vector3 fwd = Vector3Normalize(Vector3Subtract(s_currCamera.target, s_currCamera.position));
    float jitterUV[2] = {s_jitterX / (float)s_width, s_jitterY / (float)s_height};

    BeginTextureMode(dst);
    BeginShaderMode(s_taaShader);
    SetShaderValueTexture(s_taaShader, s_locHistoryTex, hist);
    SetShaderValue(s_taaShader, s_locTexelSize, texel, SHADER_UNIFORM_VEC2);
    if (s_locHistoryTexelSize >= 0) SetShaderValue(s_taaShader, s_locHistoryTexelSize, histTexel, SHADER_UNIFORM_VEC2);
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
        // Full 3x3 rounded YCoCg bounds on >= GFX_HIGH prevent diagonal foliage/roof-edge
        // variance clipping oscillation (shimmering); 5-tap cross kept for MED/LOW mobile.
        float fastTaps = (GfxQuality_Get() >= GFX_HIGH) ? 0.0f : 1.0f;
        SetShaderValue(s_taaShader, s_locFastTaps, &fastTaps, SHADER_UNIFORM_FLOAT);
    }
    if (s_locDepthFar >= 0) {
        float depthFar = SceneTargets_GetFarPlane();
        SetShaderValue(s_taaShader, s_locDepthFar, &depthFar, SHADER_UNIFORM_FLOAT);
    }
    if (s_locVelocityTex >= 0) SetShaderValueTexture(s_taaShader, s_locVelocityTex, hasVel > 0.5f ? velTex : currHdr);
    if (s_locFlagsTex >= 0) SetShaderValueTexture(s_taaShader, s_locFlagsTex, hasVel > 0.5f ? flagsTex : currHdr);
    if (s_locHasVelocity >= 0) SetShaderValue(s_taaShader, s_locHasVelocity, &hasVel, SHADER_UNIFORM_FLOAT);
    if (s_locHasCameraReproj >= 0) SetShaderValue(s_taaShader, s_locHasCameraReproj, &hasCamReproj, SHADER_UNIFORM_FLOAT);
    if (hasCamReproj > 0.5f) {
        SetShaderValueMatrix(s_taaShader, s_locInvCurrVP, MatrixInvert(s_currVP));
        SetShaderValueMatrix(s_taaShader, s_locPrevVP, s_prevVP);
    }
    if (s_locCamPos >= 0) SetShaderValue(s_taaShader, s_locCamPos, &s_currCamera.position, SHADER_UNIFORM_VEC3);
    if (s_locCamForward >= 0) SetShaderValue(s_taaShader, s_locCamForward, &fwd, SHADER_UNIFORM_VEC3);
    if (s_locJitterUV >= 0) SetShaderValue(s_taaShader, s_locJitterUV, jitterUV, SHADER_UNIFORM_VEC2);
    if (s_locPrevJitterUV >= 0)
        SetShaderValue(s_taaShader, s_locPrevJitterUV, &s_prevJitterUV, SHADER_UNIFORM_VEC2);
    if (s_locGfxDebugView >= 0) {
        SetShaderValue(s_taaShader, s_locGfxDebugView, &dv, SHADER_UNIFORM_INT);
    }

    rlDisableColorBlend();
    rlDisableDepthTest();
    rlDisableDepthMask();
    DrawTexturePro(currHdr, (Rectangle){0, 0, (float)s_width, -(float)s_height},
                   (Rectangle){0, 0, (float)ow, (float)oh}, (Vector2){0}, 0.0f, WHITE);
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    rlEnableColorBlend();
    EndShaderMode();
    EndTextureMode();
    s_historyDebugView = debugOutput;
    s_prevJitterUV = (Vector2){jitterUV[0], jitterUV[1]};
    s_historyValid = true;
    if (s_historySamples < TAA_MAX_HISTORY) ++s_historySamples;
    s_writeIdx = readIdx;
    s_resolvedThisFrame = true;
    s_resolvedSource = currHdr;
    s_resolvedTexture = dst.texture;
    return dst.texture;
}
