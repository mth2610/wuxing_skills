#include "taa.h"
#include "scene_targets.h"
#include "core/gfx_quality.h"
#include "core/gfx_debug.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
extern bool rlvkSetFramebufferDiscardOnBegin(unsigned int fbId, bool discard) __attribute__((weak));
extern void rlvkSetGlobalMipLodBias(float bias) __attribute__((weak));
#endif

typedef struct {
    Shader shader;
    int historyTex, texelSize, historyTexelSize, firstFrame, historySamples;
    int currDepthTex, prevDepthTex, depthValid, depthTexelSize, fastTaps, depthFar;
    int velocityTex, flagsTex, hasVelocity, hasCameraReproj;
    int invCurrVP, prevVP, camPos, camForward, jitterUV, prevJitterUV, gfxDebugView;
} TaaProgram;

enum {
    TAA_VAR_FULL = 0,
    TAA_VAR_MOVING,
    TAA_VAR_STATIC_VEL,
    TAA_VAR_STATIC_NOVEL,
    TAA_VAR_COUNT
};

static RenderTexture2D s_history[2];
static TaaProgram s_taaVars[TAA_VAR_COUNT];
static Vector2 s_prevJitterUV;
static int s_historyDebugView;

static void TAA_ClearProgram(TaaProgram *p)
{
    memset(p, 0, sizeof(*p));
    p->historyTex = p->texelSize = p->historyTexelSize = p->firstFrame = p->historySamples = -1;
    p->currDepthTex = p->prevDepthTex = p->depthValid = p->depthTexelSize = p->fastTaps = p->depthFar = -1;
    p->velocityTex = p->flagsTex = p->hasVelocity = p->hasCameraReproj = -1;
    p->invCurrVP = p->prevVP = p->camPos = p->camForward = p->jitterUV = p->prevJitterUV = p->gfxDebugView = -1;
}

static bool TAA_InitProgram(TaaProgram *p, const char *src, const char *defines)
{
    TAA_ClearProgram(p);
    Shader sh = {0};
    if (!defines || !defines[0]) {
        sh = LoadShaderFromMemory(NULL, src);
    } else {
        const char *nl = strchr(src, '\n');
        if (!nl) return false;
        size_t pre = (size_t)(nl - src);
        size_t dlen = strlen(defines);
        size_t rest = strlen(nl + 1);
        char *buf = (char *)malloc(pre + 1 + dlen + rest + 2);
        if (!buf) return false;
        memcpy(buf, src, pre);
        buf[pre] = '\n';
        memcpy(buf + pre + 1, defines, dlen);
        memcpy(buf + pre + 1 + dlen, nl + 1, rest + 1);
        sh = LoadShaderFromMemory(NULL, buf);
        free(buf);
    }
    if (!sh.id || sh.id == rlGetShaderIdDefault() || !sh.locs) {
        if (sh.id && sh.id != rlGetShaderIdDefault()) UnloadShader(sh);
        return false;
    }
    p->shader = sh;
    p->historyTex = GetShaderLocation(sh, "u_historyTex");
    p->texelSize = GetShaderLocation(sh, "u_texelSize");
    p->historyTexelSize = GetShaderLocation(sh, "u_historyTexelSize");
    p->firstFrame = GetShaderLocation(sh, "u_firstFrame");
    p->historySamples = GetShaderLocation(sh, "u_historySamples");
    p->currDepthTex = GetShaderLocation(sh, "u_currDepthTex");
    p->prevDepthTex = GetShaderLocation(sh, "u_prevDepthTex");
    p->depthValid = GetShaderLocation(sh, "u_depthValid");
    p->depthTexelSize = GetShaderLocation(sh, "u_depthTexelSize");
    p->fastTaps = GetShaderLocation(sh, "u_fastTaps");
    p->depthFar = GetShaderLocation(sh, "u_depthFar");
    p->velocityTex = GetShaderLocation(sh, "u_velocityTex");
    p->flagsTex = GetShaderLocation(sh, "u_flagsTex");
    p->hasVelocity = GetShaderLocation(sh, "u_hasVelocity");
    p->hasCameraReproj = GetShaderLocation(sh, "u_hasCameraReproj");
    p->invCurrVP = GetShaderLocation(sh, "u_invCurrViewProj");
    p->prevVP = GetShaderLocation(sh, "u_prevViewProj");
    p->camPos = GetShaderLocation(sh, "u_camPos");
    p->camForward = GetShaderLocation(sh, "u_camForward");
    p->jitterUV = GetShaderLocation(sh, "u_jitterUV");
    p->prevJitterUV = GetShaderLocation(sh, "u_prevJitterUV");
    p->gfxDebugView = GetShaderLocation(sh, "u_gfxDebugView");
    if (p->historyTex < 0 || p->texelSize < 0 || p->firstFrame < 0 || p->historySamples < 0) {
        UnloadShader(sh);
        TAA_ClearProgram(p);
        return false;
    }
    return true;
}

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
    for (int i = 0; i < TAA_VAR_COUNT; ++i) TAA_ClearProgram(&s_taaVars[i]);
    char *src = LoadFileText("post_process/shaders/taa.fs");
    if (src) {
        TAA_InitProgram(&s_taaVars[TAA_VAR_FULL], src, NULL);
        TAA_InitProgram(&s_taaVars[TAA_VAR_MOVING], src,
                        "#define TAA_NO_DEBUG 1\n#define TAA_NATIVE_RES 1\n");
        TAA_InitProgram(&s_taaVars[TAA_VAR_STATIC_VEL], src,
                        "#define TAA_NO_DEBUG 1\n#define TAA_STATIC_CAM 1\n#define TAA_NATIVE_RES 1\n#define TAA_VEL_ONLY_FLAGS 1\n");
        TAA_InitProgram(&s_taaVars[TAA_VAR_STATIC_NOVEL], src,
                        "#define TAA_NO_DEBUG 1\n#define TAA_STATIC_CAM 1\n#define TAA_NO_VELOCITY 1\n#define TAA_NATIVE_RES 1\n");
        UnloadFileText(src);
    }
    if (!s_taaVars[TAA_VAR_FULL].shader.id) {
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
    for (int i = 0; i < TAA_VAR_COUNT; ++i) {
        if (s_taaVars[i].shader.id) UnloadShader(s_taaVars[i].shader);
        TAA_ClearProgram(&s_taaVars[i]);
    }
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
    if (!s_enabled || !s_taaVars[TAA_VAR_FULL].shader.id || width < 8 || height < 8 || !ValidCamera(camera)) {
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
    if (s_taaVars[TAA_VAR_FULL].currDepthTex >= 0 && s_taaVars[TAA_VAR_FULL].prevDepthTex >= 0) SceneTargets_RequestDepth();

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
    const TaaProgram *fullP = &s_taaVars[TAA_VAR_FULL];
    bool hasDepthPair = s_historyValid && fullP->currDepthTex >= 0 && fullP->prevDepthTex >= 0 &&
                        currDepth.id != 0 && prevDepth.id != 0 && currDepth.id != prevDepth.id &&
                        currDepth.width > 0 && currDepth.height > 0 &&
                        currDepth.width == prevDepth.width && currDepth.height == prevDepth.height &&
                        currDepth.id != dst.texture.id && prevDepth.id != dst.texture.id &&
                        currDepth.id != hist.id && prevDepth.id != hist.id;
    float depthValid = hasDepthPair ? 1.0f : 0.0f;

    Texture2D velTex = SceneTargets_GetGBufferVelocity();
    Texture2D flagsTex = SceneTargets_GetGBufferFlags();
    float hasVel = (fullP->velocityTex >= 0 && fullP->flagsTex >= 0 &&
                    velTex.id && flagsTex.id && velTex.id != dst.texture.id && flagsTex.id != dst.texture.id &&
                    velTex.width == s_width && velTex.height == s_height &&
                    flagsTex.width == s_width && flagsTex.height == s_height) ? 1.0f : 0.0f;
    // Missing depth binds a color fallback, never reconstruct positions from it.
    float hasCamReproj = (hasDepthPair && s_hasPrevVP && s_cameraMoved &&
                          fullP->invCurrVP >= 0 && fullP->prevVP >= 0) ? 1.0f : 0.0f;
    if (s_cameraMoved && hasCamReproj == 0.0f && hasVel == 0.0f) {
        first = 1.0f;
        samples = 0.0f;
        s_historySamples = 0;
    }
    const bool nativeRes = (ow == s_width && oh == s_height);
    const bool prePassActive = SceneTargets_PrePassPopulatedThisFrame();
    int varIdx = TAA_VAR_FULL;
    if (debugOutput == 0 && nativeRes) {
        if (hasCamReproj < 0.5f && hasVel < 0.5f && s_taaVars[TAA_VAR_STATIC_NOVEL].shader.id)
            varIdx = TAA_VAR_STATIC_NOVEL;
        else if (hasCamReproj < 0.5f && !prePassActive && s_taaVars[TAA_VAR_STATIC_VEL].shader.id)
            varIdx = TAA_VAR_STATIC_VEL;
        else if (s_taaVars[TAA_VAR_MOVING].shader.id)
            varIdx = TAA_VAR_MOVING;
    }
    const TaaProgram *p = &s_taaVars[varIdx];
    Shader activeSh = p->shader;
    Vector3 fwd = Vector3Normalize(Vector3Subtract(s_currCamera.target, s_currCamera.position));
    float jitterUV[2] = {s_jitterX / (float)s_width, s_jitterY / (float)s_height};

    BeginTextureMode(dst);
    BeginShaderMode(activeSh);
    SetShaderValueTexture(activeSh, p->historyTex, hist);
    SetShaderValue(activeSh, p->texelSize, texel, SHADER_UNIFORM_VEC2);
    if (p->historyTexelSize >= 0) SetShaderValue(activeSh, p->historyTexelSize, histTexel, SHADER_UNIFORM_VEC2);
    SetShaderValue(activeSh, p->firstFrame, &first, SHADER_UNIFORM_FLOAT);
    SetShaderValue(activeSh, p->historySamples, &samples, SHADER_UNIFORM_FLOAT);
    if (p->currDepthTex >= 0) SetShaderValueTexture(activeSh, p->currDepthTex, hasDepthPair ? currDepth : currHdr);
    if (p->prevDepthTex >= 0) SetShaderValueTexture(activeSh, p->prevDepthTex, hasDepthPair ? prevDepth : currHdr);
    if (p->depthValid >= 0) SetShaderValue(activeSh, p->depthValid, &depthValid, SHADER_UNIFORM_FLOAT);
    if (p->depthTexelSize >= 0) {
        float depthTexel[2] = {
            (hasDepthPair && currDepth.width > 0) ? (1.0f / (float)currDepth.width) : texel[0],
            (hasDepthPair && currDepth.height > 0) ? (1.0f / (float)currDepth.height) : texel[1]
        };
        SetShaderValue(activeSh, p->depthTexelSize, depthTexel, SHADER_UNIFORM_VEC2);
    }
    if (p->fastTaps >= 0) {
        // Full 3x3 rounded YCoCg bounds on >= GFX_HIGH prevent diagonal foliage/roof-edge
        // variance clipping oscillation (shimmering); 5-tap cross kept for MED/LOW mobile.
        float fastTaps = (GfxQuality_Get() >= GFX_HIGH) ? 0.0f : 1.0f;
        SetShaderValue(activeSh, p->fastTaps, &fastTaps, SHADER_UNIFORM_FLOAT);
    }
    if (p->depthFar >= 0) {
        float depthFar = SceneTargets_GetFarPlane();
        SetShaderValue(activeSh, p->depthFar, &depthFar, SHADER_UNIFORM_FLOAT);
    }
    if (p->velocityTex >= 0) SetShaderValueTexture(activeSh, p->velocityTex, hasVel > 0.5f ? velTex : currHdr);
    if (p->flagsTex >= 0) SetShaderValueTexture(activeSh, p->flagsTex, hasVel > 0.5f ? flagsTex : currHdr);
    if (p->hasVelocity >= 0) SetShaderValue(activeSh, p->hasVelocity, &hasVel, SHADER_UNIFORM_FLOAT);
    if (p->hasCameraReproj >= 0) SetShaderValue(activeSh, p->hasCameraReproj, &hasCamReproj, SHADER_UNIFORM_FLOAT);
    if (hasCamReproj > 0.5f && p->invCurrVP >= 0 && p->prevVP >= 0) {
        SetShaderValueMatrix(activeSh, p->invCurrVP, MatrixInvert(s_currVP));
        SetShaderValueMatrix(activeSh, p->prevVP, s_prevVP);
    }
    if (p->camPos >= 0) SetShaderValue(activeSh, p->camPos, &s_currCamera.position, SHADER_UNIFORM_VEC3);
    if (p->camForward >= 0) SetShaderValue(activeSh, p->camForward, &fwd, SHADER_UNIFORM_VEC3);
    if (p->jitterUV >= 0) SetShaderValue(activeSh, p->jitterUV, jitterUV, SHADER_UNIFORM_VEC2);
    if (p->prevJitterUV >= 0)
        SetShaderValue(activeSh, p->prevJitterUV, &s_prevJitterUV, SHADER_UNIFORM_VEC2);
    if (p->gfxDebugView >= 0) {
        SetShaderValue(activeSh, p->gfxDebugView, &dv, SHADER_UNIFORM_INT);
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
