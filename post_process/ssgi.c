#include "post_process/ssgi.h"
#include "post_process/hiz_pyramid.h"
#include "post_process/scene_targets.h"
#include "core/gfx_quality.h"
#include "rlgl.h"
#include "raymath.h"
#include <stddef.h>

#if defined(__GNUC__) || defined(__clang__)
extern unsigned int rlvkLoadTexture2DMips(int width, int height, int format, int mipmaps) __attribute__((weak));
extern void rlvkBindComputeStorageImage(unsigned int slot, unsigned int texId, int mipLevel, bool layered) __attribute__((weak));
extern void rlvkMemoryBarrierImage(unsigned int texId, bool toShaderRead) __attribute__((weak));
extern bool rlvkFormatSupportsStorageImage(int rlFormat) __attribute__((weak));
#endif

static Texture2D s_rawTex = {0};
static Texture2D s_denoiseTex[2] = {{0}, {0}};
static int s_histIdx = 0;
static int s_width = 0, s_height = 0;
static unsigned int s_traceComp = 0;
static unsigned int s_denoiseComp = 0;
static unsigned int s_frameCounter = 0;
static bool s_ready = false;
static bool s_activeThisFrame = false;
static bool s_historyValid = false;
static int  s_userOverride = -1; // -1 = tier default (>= ULTRA), 0 = OFF, 1 = ON

void SSGI_SetEnabled(bool enabled) {
    int next = enabled ? 1 : 0;
    if (s_userOverride != next) s_historyValid = false;
    s_userOverride = next;
}
bool SSGI_IsEnabled(void) {
    return (s_userOverride >= 0) ? (s_userOverride != 0) : (GfxQuality_Get() >= GFX_ULTRA);
}

static unsigned int SSGI_LoadCompute(const char *path)
{
    char *code = LoadFileText(path);
    if (!code) return 0;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    return rlLoadShaderProgramCompute(cs);
}

static void SSGI_ReleaseTargets(void)
{
    if (s_rawTex.id)        { rlUnloadTexture(s_rawTex.id);        s_rawTex = (Texture2D){0}; }
    if (s_denoiseTex[0].id) { rlUnloadTexture(s_denoiseTex[0].id); s_denoiseTex[0] = (Texture2D){0}; }
    if (s_denoiseTex[1].id) { rlUnloadTexture(s_denoiseTex[1].id); s_denoiseTex[1] = (Texture2D){0}; }
    s_width = s_height = 0;
    s_historyValid = false;
}

static bool SSGI_AllocTargets(int fullW, int fullH)
{
    SSGI_ReleaseTargets();
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips) return false;
    // Quarter-res diffuse 1-bounce GI (320x180 at 720p): low-frequency indirect bounce
    // denoised bilaterally and accumulated temporally (4x fewer invocations).
    int w = fullW / 4;
    int h = fullH / 4;
    if (w < 8) w = 8;
    if (h < 8) h = 8;

    int fmt = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    if (rlvkFormatSupportsStorageImage && !rlvkFormatSupportsStorageImage(fmt))
        return false;

    unsigned int rawId = rlvkLoadTexture2DMips(w, h, fmt, 1);
    unsigned int d0Id  = rlvkLoadTexture2DMips(w, h, fmt, 1);
    unsigned int d1Id  = rlvkLoadTexture2DMips(w, h, fmt, 1);
    if (!rawId || !d0Id || !d1Id) {
        if (rawId) rlUnloadTexture(rawId);
        if (d0Id)  rlUnloadTexture(d0Id);
        if (d1Id)  rlUnloadTexture(d1Id);
        return false;
    }

    s_rawTex        = (Texture2D){.id = rawId, .width = w, .height = h, .mipmaps = 1, .format = fmt};
    s_denoiseTex[0] = (Texture2D){.id = d0Id,  .width = w, .height = h, .mipmaps = 1, .format = fmt};
    s_denoiseTex[1] = (Texture2D){.id = d1Id,  .width = w, .height = h, .mipmaps = 1, .format = fmt};
    SetTextureFilter(s_rawTex,        TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(s_denoiseTex[0], TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(s_denoiseTex[1], TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(s_rawTex,          TEXTURE_WRAP_CLAMP);
    SetTextureWrap(s_denoiseTex[0],   TEXTURE_WRAP_CLAMP);
    SetTextureWrap(s_denoiseTex[1],   TEXTURE_WRAP_CLAMP);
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

void SSGI_Init(int width, int height)
{
    SSGI_Shutdown();
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips || !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage)
        return;
    s_traceComp   = SSGI_LoadCompute("post_process/shaders/ssgi_trace.comp");
    s_denoiseComp = SSGI_LoadCompute("post_process/shaders/ssgi_denoise.comp");
    if (!s_traceComp || !s_denoiseComp) {
        SSGI_Shutdown();
        return;
    }
    if (!SSGI_AllocTargets(width, height)) {
        SSGI_Shutdown();
        return;
    }
    s_ready = true;
    TraceLog(LOG_INFO, "SSGI: half-res 1-bounce GI ready (%dx%d RGBA16F, GFX_ULTRA)", s_width, s_height);
#else
    (void)width; (void)height;
#endif
}

void SSGI_Resize(int width, int height)
{
    if (!s_ready) return;
    int w = width / 4, h = height / 4;
    if (w < 8) w = 8;
    if (h < 8) h = 8;
    if (w == s_width && h == s_height) return;
    s_ready = SSGI_AllocTargets(width, height);
}

void SSGI_InvalidateHistory(void) { s_historyValid = false; }

void SSGI_Shutdown(void)
{
    SSGI_ReleaseTargets();
    if (s_traceComp)   { rlUnloadShaderProgram(s_traceComp);   s_traceComp = 0; }
    if (s_denoiseComp) { rlUnloadShaderProgram(s_denoiseComp); s_denoiseComp = 0; }
    s_ready = false;
    s_activeThisFrame = false;
}

void SSGI_Render(Texture2D sceneColorTex, Texture2D linearDepthTex,
                 Texture2D gbufferNormalTex, Texture2D velocityTex,
                 Camera3D camera)
{
    s_activeThisFrame = false;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_ready || !SSGI_IsEnabled() || !sceneColorTex.id || !linearDepthTex.id)
        return;

    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    double aspect = (s_height > 0) ? ((double)s_width / (double)s_height) : (16.0 / 9.0);
    Matrix proj = MatrixPerspective((double)camera.fovy * DEG2RAD, aspect,
                                    (double)SceneTargets_GetNearPlane(), (double)SceneTargets_GetFarPlane());
    Matrix invProj = MatrixInvert(proj);

    int outSize[2] = { s_width, s_height };
    int hasGbuf = (gbufferNormalTex.id != 0) ? 1 : 0;
    // 1 temporally-jittered cosine ray x 8 steps converges cleanly via 0.88 temporal blend.
    int paramsI[4] = { 1, 8, hasGbuf, (int)(s_frameCounter & 1023u) };

    // Pass 1: Cosine-hemisphere 1-bounce screen-space trace
    rlEnableShader(s_traceComp);
    int locCol  = rlGetLocationUniform(s_traceComp, "u_sceneColorTex");
    int locDep  = rlGetLocationUniform(s_traceComp, "u_linearDepthTex");
    int locGbuf = rlGetLocationUniform(s_traceComp, "u_gbufNormalTex");
    int locView = rlGetLocationUniform(s_traceComp, "u_view");
    int locProj = rlGetLocationUniform(s_traceComp, "u_proj");
    int locInvP = rlGetLocationUniform(s_traceComp, "u_invProj");
    int locOut  = rlGetLocationUniform(s_traceComp, "u_outSize");
    int locPI   = rlGetLocationUniform(s_traceComp, "u_paramsI");
    if (locCol  >= 0) rlSetUniformSampler(locCol,  sceneColorTex.id);
    if (locDep  >= 0) rlSetUniformSampler(locDep,  linearDepthTex.id);
    if (locGbuf >= 0) rlSetUniformSampler(locGbuf, hasGbuf ? gbufferNormalTex.id : linearDepthTex.id);
    if (locView >= 0) rlSetUniformMatrix(locView, view);
    if (locProj >= 0) rlSetUniformMatrix(locProj, proj);
    if (locInvP >= 0) rlSetUniformMatrix(locInvP, invProj);
    if (locOut  >= 0) rlSetUniform(locOut, outSize, RL_SHADER_UNIFORM_IVEC2, 1);
    if (locPI   >= 0) rlSetUniform(locPI,  paramsI, RL_SHADER_UNIFORM_IVEC4, 1);
    rlvkBindComputeStorageImage(0, s_rawTex.id, 0, false);
    rlComputeShaderDispatch((unsigned int)((s_width + 7) / 8),
                            (unsigned int)((s_height + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_rawTex.id, true);

    // Pass 2: Edge-preserving bilateral denoise + temporal accumulation
    int readIdx = s_histIdx;
    int writeIdx = 1 - s_histIdx;
    int hasVel = (velocityTex.id != 0) ? 1 : 0;
    float meta[4] = { s_historyValid ? 0.88f : 0.0f, (float)hasVel, 0.0f, 0.0f };

    rlEnableShader(s_denoiseComp);
    int locRaw  = rlGetLocationUniform(s_denoiseComp, "u_rawGiTex");
    int locDep2 = rlGetLocationUniform(s_denoiseComp, "u_linearDepthTex");
    int locHist = rlGetLocationUniform(s_denoiseComp, "u_historyTex");
    int locVel  = rlGetLocationUniform(s_denoiseComp, "u_velocityTex");
    int locOut2 = rlGetLocationUniform(s_denoiseComp, "u_outSize");
    int locMeta = rlGetLocationUniform(s_denoiseComp, "u_meta");
    if (locRaw  >= 0) rlSetUniformSampler(locRaw,  s_rawTex.id);
    if (locDep2 >= 0) rlSetUniformSampler(locDep2, linearDepthTex.id);
    if (locHist >= 0) rlSetUniformSampler(locHist, s_denoiseTex[readIdx].id);
    if (locVel  >= 0) rlSetUniformSampler(locVel,  hasVel ? velocityTex.id : linearDepthTex.id);
    if (locOut2 >= 0) rlSetUniform(locOut2, outSize, RL_SHADER_UNIFORM_IVEC2, 1);
    if (locMeta >= 0) rlSetUniform(locMeta, meta,    RL_SHADER_UNIFORM_VEC4, 1);
    rlvkBindComputeStorageImage(0, s_denoiseTex[writeIdx].id, 0, false);
    rlComputeShaderDispatch((unsigned int)((s_width + 7) / 8),
                            (unsigned int)((s_height + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_denoiseTex[writeIdx].id, true);

    s_histIdx = writeIdx;
    s_historyValid = true;
    s_frameCounter++;
    s_activeThisFrame = true;
#else
    (void)sceneColorTex; (void)linearDepthTex; (void)gbufferNormalTex; (void)velocityTex; (void)camera;
#endif
}

Texture2D SSGI_GetTexture(void) { return s_denoiseTex[s_histIdx]; }
bool      SSGI_IsActive(void)   { return s_ready && s_activeThisFrame; }
bool      SSGI_HasValidHistory(void) { return s_ready && s_historyValid && SSGI_IsEnabled(); }
void      SSGI_KeepActiveFromHistory(void) { s_activeThisFrame = s_ready && s_historyValid && SSGI_IsEnabled(); }
