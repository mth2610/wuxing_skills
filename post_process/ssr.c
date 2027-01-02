#include "post_process/ssr.h"
#include "post_process/hiz_pyramid.h"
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

static Texture2D s_hitTex = {0};
static Texture2D s_resolveTex[2] = {{0}, {0}};
static int s_histIdx = 0;
static int s_width = 0, s_height = 0;
static unsigned int s_traceComp = 0;
static unsigned int s_resolveComp = 0;
static unsigned int s_frameCounter = 0;
static bool s_ready = false;
static int s_fullWidth, s_fullHeight;
static bool s_allocFailed;
static bool s_activeThisFrame = false;
static bool s_historyValid = false;
static int  s_userOverride = -1; // -1 = tier default (>= HIGH), 0 = OFF, 1 = ON
#define SSR_MAX_WATER_BOXES 8
static BoundingBox s_waterBoxes[SSR_MAX_WATER_BOXES];
static int s_waterBoxCount = 0;

void SSR_SetWaterBounds(const BoundingBox *boxes, int count) {
    if (!boxes || count <= 0) {
        s_waterBoxCount = 0;
        return;
    }
    if (count > SSR_MAX_WATER_BOXES) count = SSR_MAX_WATER_BOXES;
    for (int i = 0; i < count; ++i) s_waterBoxes[i] = boxes[i];
    s_waterBoxCount = count;
}

void SSR_SetEnabled(bool enabled) {
    int next = enabled ? 1 : 0;
    if (s_userOverride != next) {
        s_activeThisFrame = s_historyValid = s_allocFailed = false;
    }
    s_userOverride = next;
}
bool SSR_IsEnabled(void) {
    return (s_userOverride >= 0) ? (s_userOverride != 0) : (GfxQuality_Get() >= GFX_HIGH);
}

#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
static Camera3D s_lastRenderCamera;

// Velocity is optional and may be zero on static world geometry. Attenuate
// untracked history by actual camera motion since this pass last rendered,
// including skipped frames. Leave still-camera convergence unchanged.
static float HistoryMotion(Camera3D camera)
{
    Vector3 oldDir = Vector3Normalize(Vector3Subtract(s_lastRenderCamera.target, s_lastRenderCamera.position));
    Vector3 newDir = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    float turn = Vector3LengthSqr(Vector3Subtract(newDir, oldDir));
    float roll = Vector3LengthSqr(Vector3Subtract(camera.up, s_lastRenderCamera.up));
    float move = Vector3LengthSqr(Vector3Subtract(camera.position, s_lastRenderCamera.position));
    float zoom = camera.fovy - s_lastRenderCamera.fovy;
    float metric = (turn + roll) * 1600.0f + move * 6.25f + zoom * zoom * 0.25f;
    return metric < 1.0f ? metric : 1.0f;
}

static int s_locDepth = -1;
static int s_locHiz = -1;
static int s_locGbuf = -1;
static int s_locView = -1;
static int s_locProj = -1;
static int s_locInvP = -1;
static int s_locOut = -1;
static int s_locPI = -1;
static int s_locInvView = -1;
static int s_locWaterBoxCount = -1;
static int s_locWaterBoxMin = -1;
static int s_locWaterBoxMax = -1;
static int s_locColor = -1;
static int s_locHit = -1;
static int s_locHist = -1;
static int s_locVel = -1;
static int s_locOut2 = -1;
static int s_locMeta = -1;

static unsigned int SSR_LoadCompute(const char *path)
{
    char *code = LoadFileText(path);
    if (!code) return 0;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    return rlLoadShaderProgramCompute(cs);
}
#endif

static void SSR_ReleaseTargets(void)
{
    if (s_hitTex.id)        { rlUnloadTexture(s_hitTex.id);        s_hitTex = (Texture2D){0}; }
    if (s_resolveTex[0].id) { rlUnloadTexture(s_resolveTex[0].id); s_resolveTex[0] = (Texture2D){0}; }
    if (s_resolveTex[1].id) { rlUnloadTexture(s_resolveTex[1].id); s_resolveTex[1] = (Texture2D){0}; }
    s_width = s_height = 0;
    s_activeThisFrame = s_historyValid = false;
}

static bool SSR_AllocTargets(int fullW, int fullH)
{
    SSR_ReleaseTargets();
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips) return false;
    // Half-res SSR (640x360 at 720p) on a 4-frame staggered cadence: crisp reflection
    // silhouettes on rivers/puddles without 4x4 quarter-res blocky blobs.
    int w = fullW / 2;
    int h = fullH / 2;
    if (w < 8) w = 8;
    if (h < 8) h = 8;

    int fmt = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    if (rlvkFormatSupportsStorageImage && !rlvkFormatSupportsStorageImage(fmt))
        return false;

    unsigned int hitId = rlvkLoadTexture2DMips(w, h, fmt, 1);
    unsigned int r0Id  = rlvkLoadTexture2DMips(w, h, fmt, 1);
    unsigned int r1Id  = rlvkLoadTexture2DMips(w, h, fmt, 1);
    if (!hitId || !r0Id || !r1Id) {
        if (hitId) rlUnloadTexture(hitId);
        if (r0Id)  rlUnloadTexture(r0Id);
        if (r1Id)  rlUnloadTexture(r1Id);
        return false;
    }

    s_hitTex        = (Texture2D){.id = hitId, .width = w, .height = h, .mipmaps = 1, .format = fmt};
    s_resolveTex[0] = (Texture2D){.id = r0Id,  .width = w, .height = h, .mipmaps = 1, .format = fmt};
    s_resolveTex[1] = (Texture2D){.id = r1Id,  .width = w, .height = h, .mipmaps = 1, .format = fmt};
    SetTextureFilter(s_hitTex,        TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(s_resolveTex[0], TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(s_resolveTex[1], TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(s_hitTex,          TEXTURE_WRAP_CLAMP);
    SetTextureWrap(s_resolveTex[0],   TEXTURE_WRAP_CLAMP);
    SetTextureWrap(s_resolveTex[1],   TEXTURE_WRAP_CLAMP);
    s_width = w;
    s_height = h;
    s_histIdx = 0;
    s_historyValid = false;
    return true;
#else
    (void)fullW; (void)fullH;
    return false;
#endif
}

void SSR_Init(int width, int height)
{
    SSR_Shutdown();
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips || !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage)
        return;
    s_traceComp   = SSR_LoadCompute("post_process/shaders/ssr_trace.comp");
    s_resolveComp = SSR_LoadCompute("post_process/shaders/ssr_resolve.comp");
    if (!s_traceComp || !s_resolveComp) {
        SSR_Shutdown();
        return;
    }
    // Locations are program-specific and refreshed on every successful init.
    s_locDepth = rlGetLocationUniform(s_traceComp, "u_linearDepthTex");
    s_locHiz = rlGetLocationUniform(s_traceComp, "u_hizTex");
    s_locGbuf = rlGetLocationUniform(s_traceComp, "u_gbufNormalTex");
    s_locView = rlGetLocationUniform(s_traceComp, "u_view");
    s_locProj = rlGetLocationUniform(s_traceComp, "u_proj");
    s_locInvP = rlGetLocationUniform(s_traceComp, "u_invProj");
    s_locOut = rlGetLocationUniform(s_traceComp, "u_outSize");
    s_locPI = rlGetLocationUniform(s_traceComp, "u_paramsI");
    s_locInvView = rlGetLocationUniform(s_traceComp, "u_invView");
    s_locWaterBoxCount = rlGetLocationUniform(s_traceComp, "u_waterBoxCount");
    s_locWaterBoxMin = rlGetLocationUniform(s_traceComp, "u_waterBoxMin");
    s_locWaterBoxMax = rlGetLocationUniform(s_traceComp, "u_waterBoxMax");
    s_locColor = rlGetLocationUniform(s_resolveComp, "u_sceneColorTex");
    s_locHit = rlGetLocationUniform(s_resolveComp, "u_hitTex");
    s_locHist = rlGetLocationUniform(s_resolveComp, "u_historyTex");
    s_locVel = rlGetLocationUniform(s_resolveComp, "u_velocityTex");
    s_locOut2 = rlGetLocationUniform(s_resolveComp, "u_outSize");
    s_locMeta = rlGetLocationUniform(s_resolveComp, "u_resolveMeta");

    s_ready = true;
    SSR_Resize(width, height);
#else
    (void)width; (void)height;
#endif
}

void SSR_Resize(int width, int height)
{
    if (!s_ready || width < 8 || height < 8) return;
    if (width == s_fullWidth && height == s_fullHeight) return;
    s_fullWidth = width;
    s_fullHeight = height;
    s_activeThisFrame = s_historyValid = s_allocFailed = false;
    int w = width / 2, h = height / 2;
    if (w < 8) w = 8;
    if (h < 8) h = 8;
    if (!SSR_IsEnabled()) {
        SSR_ReleaseTargets();
        return;
    }
    if (w != s_width || h != s_height) s_allocFailed = !SSR_AllocTargets(width, height);
}

void SSR_InvalidateHistory(void) { s_historyValid = s_activeThisFrame = false; }

void SSR_Shutdown(void)
{
    SSR_ReleaseTargets();
    if (s_traceComp)   { rlUnloadShaderProgram(s_traceComp);   s_traceComp = 0; }
    if (s_resolveComp) { rlUnloadShaderProgram(s_resolveComp); s_resolveComp = 0; }
    s_ready = s_allocFailed = false;
    s_fullWidth = s_fullHeight = 0;
    s_frameCounter = 0;
}

void SSR_Render(Texture2D sceneColorTex, Texture2D linearDepthTex,
                Texture2D gbufferNormalTex, Texture2D velocityTex,
                Camera3D camera)
{
    s_activeThisFrame = false;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_ready || !SSR_IsEnabled() || !linearDepthTex.id || linearDepthTex.width < 1 ||
        linearDepthTex.height < 1 || camera.projection != CAMERA_PERSPECTIVE ||
        !(camera.fovy > 0.0f && camera.fovy < 180.0f) || !sceneColorTex.id) {
        s_historyValid = false;
        return;
    }
    if (!s_width && !s_allocFailed && s_fullWidth && s_fullHeight)
        s_allocFailed = !SSR_AllocTargets(s_fullWidth, s_fullHeight);
    if (!s_width) return;

    Texture2D hizTex = HiZ_BuildFirstMinLevel(linearDepthTex);
    int hizLevel = 0;
    if (!hizTex.id) {
        if (HiZ_BuildMaxMips(linearDepthTex, 2) && HiZ_GetMipCount() >= 2) {
            hizTex = HiZ_GetCurrentTexture();
            hizLevel = 1;
        } else {
            hizTex = linearDepthTex;
            hizLevel = -1;
        }
    }

    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    double aspect = (double)s_fullWidth / (double)s_fullHeight;
    Matrix proj = MatrixPerspective((double)camera.fovy * DEG2RAD, aspect,
                                    (double)SceneTargets_GetNearPlane(), (double)SceneTargets_GetFarPlane());
    Matrix invProj = MatrixInvert(proj);

    int outSize[2] = { s_width, s_height };
    int hasGbuf = (gbufferNormalTex.id != 0) ? 1 : 0;
    int maxSteps = (hasGbuf && GfxQuality_Get() >= GFX_ULTRA) ? 28 : 20;
    int paramsI[4] = { maxSteps, hizLevel, hasGbuf, (int)(s_frameCounter & 1023u) };

    // Per-surface 3D world-space AABB mask for water-only SSR (no G-Buffer):
    // avoids clippedNear full-screen fallback on wide rivers and rejects dry village
    // ground/buildings/trees cleanly before normal reconstruction and 20-step raymarching.
    Matrix invView = MatrixInvert(view);
    int boxCount = (!hasGbuf && s_waterBoxCount > 0) ? s_waterBoxCount : 0;
    if (boxCount > SSR_MAX_WATER_BOXES) boxCount = SSR_MAX_WATER_BOXES;
    float boxMin[SSR_MAX_WATER_BOXES * 4] = {0};
    float boxMax[SSR_MAX_WATER_BOXES * 4] = {0};
    for (int b = 0; b < boxCount; ++b) {
        boxMin[b * 4 + 0] = s_waterBoxes[b].min.x;
        boxMin[b * 4 + 1] = s_waterBoxes[b].min.y;
        boxMin[b * 4 + 2] = s_waterBoxes[b].min.z;
        boxMin[b * 4 + 3] = 0.0f;
        boxMax[b * 4 + 0] = s_waterBoxes[b].max.x;
        boxMax[b * 4 + 1] = s_waterBoxes[b].max.y;
        boxMax[b * 4 + 2] = s_waterBoxes[b].max.z;
        boxMax[b * 4 + 3] = 0.0f;
    }

    // Pass 1: Hi-Z VNDF Stochastic Raymarch -> s_hitTex (xy = hitUV, z = hitDist/-1 reject, w = confidence)
    rlEnableShader(s_traceComp);
    if (s_locDepth >= 0) rlSetUniformSampler(s_locDepth, linearDepthTex.id);
    if (s_locHiz   >= 0) rlSetUniformSampler(s_locHiz,   hizTex.id);
    if (s_locGbuf  >= 0) rlSetUniformSampler(s_locGbuf,  hasGbuf ? gbufferNormalTex.id : linearDepthTex.id);
    if (s_locView  >= 0) rlSetUniformMatrix(s_locView, view);
    if (s_locProj  >= 0) rlSetUniformMatrix(s_locProj, proj);
    if (s_locInvP  >= 0) rlSetUniformMatrix(s_locInvP, invProj);
    if (s_locInvView >= 0) rlSetUniformMatrix(s_locInvView, invView);
    if (s_locOut   >= 0) rlSetUniform(s_locOut, outSize, RL_SHADER_UNIFORM_IVEC2, 1);
    if (s_locPI    >= 0) rlSetUniform(s_locPI,  paramsI, RL_SHADER_UNIFORM_IVEC4, 1);
    if (s_locWaterBoxCount >= 0) rlSetUniform(s_locWaterBoxCount, &boxCount, RL_SHADER_UNIFORM_INT, 1);
    if (s_locWaterBoxMin >= 0) rlSetUniform(s_locWaterBoxMin, boxMin, RL_SHADER_UNIFORM_VEC4, SSR_MAX_WATER_BOXES);
    if (s_locWaterBoxMax >= 0) rlSetUniform(s_locWaterBoxMax, boxMax, RL_SHADER_UNIFORM_VEC4, SSR_MAX_WATER_BOXES);
    rlvkBindComputeStorageImage(0, s_hitTex.id, 0, false);
    rlComputeShaderDispatch((unsigned int)((s_width + 7) / 8),
                            (unsigned int)((s_height + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_hitTex.id, true);

    // Pass 2: Spatiotemporal BRDF Resolve -> s_resolveTex[writeIdx]
    int readIdx = s_histIdx;
    int writeIdx = 1 - s_histIdx;
    int hasVel = (velocityTex.id != 0 && s_locVel >= 0) ? 1 : 0;
    float cameraMotion = s_historyValid ? HistoryMotion(camera) : 0.0f;
    float blendFactor = s_historyValid ? 0.84f : 0.0f;

    rlEnableShader(s_resolveComp);
    float meta[4] = { blendFactor, (float)hasVel, cameraMotion, 0.0f };
    if (s_locColor >= 0) rlSetUniformSampler(s_locColor, sceneColorTex.id);
    if (s_locHit   >= 0) rlSetUniformSampler(s_locHit,   s_hitTex.id);
    if (s_locHist  >= 0) rlSetUniformSampler(s_locHist,  s_historyValid ? s_resolveTex[readIdx].id : sceneColorTex.id);
    if (s_locVel   >= 0) rlSetUniformSampler(s_locVel,   hasVel ? velocityTex.id : linearDepthTex.id);
    if (s_locOut2  >= 0) rlSetUniform(s_locOut2, outSize, RL_SHADER_UNIFORM_IVEC2, 1);
    if (s_locMeta  >= 0) rlSetUniform(s_locMeta, meta,    RL_SHADER_UNIFORM_VEC4, 1);
    rlvkBindComputeStorageImage(0, s_resolveTex[writeIdx].id, 0, false);
    rlComputeShaderDispatch((unsigned int)((s_width + 7) / 8),
                            (unsigned int)((s_height + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_resolveTex[writeIdx].id, true);

    s_histIdx = writeIdx;
    s_lastRenderCamera = camera;
    s_historyValid = true;
    s_frameCounter++;
    s_activeThisFrame = true;
#else
    (void)sceneColorTex; (void)linearDepthTex; (void)gbufferNormalTex; (void)velocityTex; (void)camera;
#endif
}

Texture2D SSR_GetTexture(void) { return s_resolveTex[s_histIdx]; }
bool      SSR_IsActive(void)   { return s_ready && s_activeThisFrame && SSR_IsEnabled(); }
bool      SSR_HasValidHistory(void) { return s_ready && s_historyValid && SSR_IsEnabled(); }
void      SSR_KeepActiveFromHistory(void) { s_activeThisFrame = s_ready && s_historyValid && SSR_IsEnabled(); }
