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
static bool s_activeThisFrame = false;
static bool s_historyValid = false;
static int  s_userOverride = -1; // -1 = tier default (>= HIGH), 0 = OFF, 1 = ON

void SSR_SetEnabled(bool enabled) {
    int next = enabled ? 1 : 0;
    if (s_userOverride != next) s_historyValid = false;
    s_userOverride = next;
}
bool SSR_IsEnabled(void) {
    return (s_userOverride >= 0) ? (s_userOverride != 0) : (GfxQuality_Get() >= GFX_HIGH);
}

static unsigned int SSR_LoadCompute(const char *path)
{
    char *code = LoadFileText(path);
    if (!code) return 0;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    return rlLoadShaderProgramCompute(cs);
}

static void SSR_ReleaseTargets(void)
{
    if (s_hitTex.id)        { rlUnloadTexture(s_hitTex.id);        s_hitTex = (Texture2D){0}; }
    if (s_resolveTex[0].id) { rlUnloadTexture(s_resolveTex[0].id); s_resolveTex[0] = (Texture2D){0}; }
    if (s_resolveTex[1].id) { rlUnloadTexture(s_resolveTex[1].id); s_resolveTex[1] = (Texture2D){0}; }
    s_width = s_height = 0;
    s_historyValid = false;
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
    if (!SSR_AllocTargets(width, height)) {
        SSR_Shutdown();
        return;
    }
    s_ready = true;
    TraceLog(LOG_INFO, "SSR: Hi-Z stochastic reflections ready (%dx%d RGBA16F)", s_width, s_height);
#else
    (void)width; (void)height;
#endif
}

void SSR_Resize(int width, int height)
{
    if (!s_ready) return;
    int w = width / 2, h = height / 2;
    if (w < 8) w = 8;
    if (h < 8) h = 8;
    if (w == s_width && h == s_height) return;
    s_ready = SSR_AllocTargets(width, height);
}

void SSR_InvalidateHistory(void) { s_historyValid = false; }

void SSR_Shutdown(void)
{
    SSR_ReleaseTargets();
    if (s_traceComp)   { rlUnloadShaderProgram(s_traceComp);   s_traceComp = 0; }
    if (s_resolveComp) { rlUnloadShaderProgram(s_resolveComp); s_resolveComp = 0; }
    s_ready = false;
    s_activeThisFrame = false;
}

void SSR_Render(Texture2D sceneColorTex, Texture2D linearDepthTex,
                Texture2D gbufferNormalTex, Texture2D velocityTex,
                Camera3D camera)
{
    s_activeThisFrame = false;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_ready || !SSR_IsEnabled() || !sceneColorTex.id || !linearDepthTex.id)
        return;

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
    double aspect = (s_height > 0) ? ((double)s_width / (double)s_height) : (16.0 / 9.0);
    Matrix proj = MatrixPerspective((double)camera.fovy * DEG2RAD, aspect,
                                    (double)SceneTargets_GetNearPlane(), (double)SceneTargets_GetFarPlane());
    Matrix invProj = MatrixInvert(proj);

    int outSize[2] = { s_width, s_height };
    int hasGbuf = (gbufferNormalTex.id != 0) ? 1 : 0;
    int maxSteps = (GfxQuality_Get() >= GFX_ULTRA) ? 28 : 20;
    int paramsI[4] = { maxSteps, hizLevel, hasGbuf, (int)(s_frameCounter & 1023u) };

    // Pass 1: Hi-Z VNDF Stochastic Raymarch -> s_hitTex (xy = hitUV, z = hitDist, w = confidence)
    rlEnableShader(s_traceComp);
    int locDepth = rlGetLocationUniform(s_traceComp, "u_linearDepthTex");
    int locHiz   = rlGetLocationUniform(s_traceComp, "u_hizTex");
    int locGbuf  = rlGetLocationUniform(s_traceComp, "u_gbufNormalTex");
    int locView  = rlGetLocationUniform(s_traceComp, "u_view");
    int locProj  = rlGetLocationUniform(s_traceComp, "u_proj");
    int locInvP  = rlGetLocationUniform(s_traceComp, "u_invProj");
    int locOut   = rlGetLocationUniform(s_traceComp, "u_outSize");
    int locPI    = rlGetLocationUniform(s_traceComp, "u_paramsI");
    if (locDepth >= 0) rlSetUniformSampler(locDepth, linearDepthTex.id);
    if (locHiz   >= 0) rlSetUniformSampler(locHiz,   hizTex.id);
    if (locGbuf  >= 0) rlSetUniformSampler(locGbuf,  hasGbuf ? gbufferNormalTex.id : linearDepthTex.id);
    if (locView  >= 0) rlSetUniformMatrix(locView, view);
    if (locProj  >= 0) rlSetUniformMatrix(locProj, proj);
    if (locInvP  >= 0) rlSetUniformMatrix(locInvP, invProj);
    if (locOut   >= 0) rlSetUniform(locOut, outSize, RL_SHADER_UNIFORM_IVEC2, 1);
    if (locPI    >= 0) rlSetUniform(locPI,  paramsI, RL_SHADER_UNIFORM_IVEC4, 1);
    rlvkBindComputeStorageImage(0, s_hitTex.id, 0, false);
    rlComputeShaderDispatch((unsigned int)((s_width + 7) / 8),
                            (unsigned int)((s_height + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_hitTex.id, true);

    // Pass 2: Spatiotemporal BRDF Resolve -> s_resolveTex[writeIdx]
    int readIdx = s_histIdx;
    int writeIdx = 1 - s_histIdx;
    int hasVel = (velocityTex.id != 0) ? 1 : 0;
    float blendFactor = s_historyValid ? 0.84f : 0.0f;

    rlEnableShader(s_resolveComp);
    int locColor = rlGetLocationUniform(s_resolveComp, "u_sceneColorTex");
    int locHit   = rlGetLocationUniform(s_resolveComp, "u_hitTex");
    int locHist  = rlGetLocationUniform(s_resolveComp, "u_historyTex");
    int locVel   = rlGetLocationUniform(s_resolveComp, "u_velocityTex");
    int locOut2  = rlGetLocationUniform(s_resolveComp, "u_outSize");
    int locMeta  = rlGetLocationUniform(s_resolveComp, "u_resolveMeta");
    float meta[4] = { blendFactor, (float)hasVel, 0.0f, 0.0f };
    if (locColor >= 0) rlSetUniformSampler(locColor, sceneColorTex.id);
    if (locHit   >= 0) rlSetUniformSampler(locHit,   s_hitTex.id);
    if (locHist  >= 0) rlSetUniformSampler(locHist,  s_resolveTex[readIdx].id);
    if (locVel   >= 0) rlSetUniformSampler(locVel,   hasVel ? velocityTex.id : linearDepthTex.id);
    if (locOut2  >= 0) rlSetUniform(locOut2, outSize, RL_SHADER_UNIFORM_IVEC2, 1);
    if (locMeta  >= 0) rlSetUniform(locMeta, meta,    RL_SHADER_UNIFORM_VEC4, 1);
    rlvkBindComputeStorageImage(0, s_resolveTex[writeIdx].id, 0, false);
    rlComputeShaderDispatch((unsigned int)((s_width + 7) / 8),
                            (unsigned int)((s_height + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_resolveTex[writeIdx].id, true);

    s_histIdx = writeIdx;
    s_historyValid = true;
    s_frameCounter++;
    s_activeThisFrame = true;
#else
    (void)sceneColorTex; (void)linearDepthTex; (void)gbufferNormalTex; (void)velocityTex; (void)camera;
#endif
}

Texture2D SSR_GetTexture(void) { return s_resolveTex[s_histIdx]; }
bool      SSR_IsActive(void)   { return s_ready && s_activeThisFrame; }
bool      SSR_HasValidHistory(void) { return s_ready && s_historyValid && SSR_IsEnabled(); }
void      SSR_KeepActiveFromHistory(void) { s_activeThisFrame = s_ready && s_historyValid && SSR_IsEnabled(); }
