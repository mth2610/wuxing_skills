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
static int s_fullWidth, s_fullHeight;
static bool s_allocFailed;
static bool s_activeThisFrame = false;
static bool s_historyValid = false;
static int  s_userOverride = -1; // -1 = tier default (>= ULTRA), 0 = OFF, 1 = ON

void SSGI_SetEnabled(bool enabled) {
    int next = enabled ? 1 : 0;
    if (s_userOverride != next) {
        s_activeThisFrame = s_historyValid = s_allocFailed = false;
    }
    s_userOverride = next;
}
bool SSGI_IsEnabled(void) {
    return (s_userOverride >= 0) ? (s_userOverride != 0) : (GfxQuality_Get() >= GFX_ULTRA);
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

static int s_locCol = -1;
static int s_locDep = -1;
static int s_locGbuf = -1;
static int s_locView = -1;
static int s_locProj = -1;
static int s_locInvP = -1;
static int s_locOut = -1;
static int s_locPI = -1;
static int s_locRaw = -1;
static int s_locDep2 = -1;
static int s_locHist = -1;
static int s_locVel = -1;
static int s_locOut2 = -1;
static int s_locMeta = -1;

static unsigned int SSGI_LoadCompute(const char *path)
{
    char *code = LoadFileText(path);
    if (!code) return 0;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    return rlLoadShaderProgramCompute(cs);
}
#endif

static void SSGI_ReleaseTargets(void)
{
    if (s_rawTex.id)        { rlUnloadTexture(s_rawTex.id);        s_rawTex = (Texture2D){0}; }
    if (s_denoiseTex[0].id) { rlUnloadTexture(s_denoiseTex[0].id); s_denoiseTex[0] = (Texture2D){0}; }
    if (s_denoiseTex[1].id) { rlUnloadTexture(s_denoiseTex[1].id); s_denoiseTex[1] = (Texture2D){0}; }
    s_width = s_height = 0;
    s_activeThisFrame = s_historyValid = false;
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
    // Locations are program-specific and refreshed on every successful init.
    s_locCol = rlGetLocationUniform(s_traceComp, "u_sceneColorTex");
    s_locDep = rlGetLocationUniform(s_traceComp, "u_linearDepthTex");
    s_locGbuf = rlGetLocationUniform(s_traceComp, "u_gbufNormalTex");
    s_locView = rlGetLocationUniform(s_traceComp, "u_view");
    s_locProj = rlGetLocationUniform(s_traceComp, "u_proj");
    s_locInvP = rlGetLocationUniform(s_traceComp, "u_invProj");
    s_locOut = rlGetLocationUniform(s_traceComp, "u_outSize");
    s_locPI = rlGetLocationUniform(s_traceComp, "u_paramsI");
    s_locRaw = rlGetLocationUniform(s_denoiseComp, "u_rawGiTex");
    s_locDep2 = rlGetLocationUniform(s_denoiseComp, "u_linearDepthTex");
    s_locHist = rlGetLocationUniform(s_denoiseComp, "u_historyTex");
    s_locVel = rlGetLocationUniform(s_denoiseComp, "u_velocityTex");
    s_locOut2 = rlGetLocationUniform(s_denoiseComp, "u_outSize");
    s_locMeta = rlGetLocationUniform(s_denoiseComp, "u_meta");

    s_ready = true;
    SSGI_Resize(width, height);
#else
    (void)width; (void)height;
#endif
}

void SSGI_Resize(int width, int height)
{
    if (!s_ready || width < 8 || height < 8) return;
    if (width == s_fullWidth && height == s_fullHeight) return;
    s_fullWidth = width;
    s_fullHeight = height;
    s_activeThisFrame = s_historyValid = s_allocFailed = false;
    int w = width / 4, h = height / 4;
    if (w < 8) w = 8;
    if (h < 8) h = 8;
    if (!SSGI_IsEnabled()) {
        SSGI_ReleaseTargets();
        return;
    }
    if (w != s_width || h != s_height) s_allocFailed = !SSGI_AllocTargets(width, height);
}

void SSGI_InvalidateHistory(void) { s_historyValid = s_activeThisFrame = false; }

void SSGI_Shutdown(void)
{
    SSGI_ReleaseTargets();
    if (s_traceComp)   { rlUnloadShaderProgram(s_traceComp);   s_traceComp = 0; }
    if (s_denoiseComp) { rlUnloadShaderProgram(s_denoiseComp); s_denoiseComp = 0; }
    s_ready = s_allocFailed = false;
    s_fullWidth = s_fullHeight = 0;
    s_frameCounter = 0;
}

void SSGI_Render(Texture2D sceneColorTex, Texture2D linearDepthTex,
                 Texture2D gbufferNormalTex, Texture2D velocityTex,
                 Camera3D camera)
{
    s_activeThisFrame = false;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_ready || !SSGI_IsEnabled() || !linearDepthTex.id || linearDepthTex.width < 1 ||
        linearDepthTex.height < 1 || camera.projection != CAMERA_PERSPECTIVE ||
        !(camera.fovy > 0.0f && camera.fovy < 180.0f) || !sceneColorTex.id) {
        s_historyValid = false;
        return;
    }
    if (!s_width && !s_allocFailed && s_fullWidth && s_fullHeight)
        s_allocFailed = !SSGI_AllocTargets(s_fullWidth, s_fullHeight);
    if (!s_width) return;

    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    double aspect = (double)s_fullWidth / (double)s_fullHeight;
    Matrix proj = MatrixPerspective((double)camera.fovy * DEG2RAD, aspect,
                                    (double)SceneTargets_GetNearPlane(), (double)SceneTargets_GetFarPlane());
    Matrix invProj = MatrixInvert(proj);

    int outSize[2] = { s_width, s_height };
    int hasGbuf = (gbufferNormalTex.id != 0) ? 1 : 0;
    // 1 temporally-jittered cosine ray x 8 steps converges cleanly via 0.88 temporal blend.
    int paramsI[4] = { 1, 8, hasGbuf, (int)(s_frameCounter & 1023u) };

    // Pass 1: Cosine-hemisphere 1-bounce screen-space trace
    rlEnableShader(s_traceComp);
    if (s_locCol  >= 0) rlSetUniformSampler(s_locCol,  sceneColorTex.id);
    if (s_locDep  >= 0) rlSetUniformSampler(s_locDep,  linearDepthTex.id);
    if (s_locGbuf >= 0) rlSetUniformSampler(s_locGbuf, hasGbuf ? gbufferNormalTex.id : linearDepthTex.id);
    if (s_locView >= 0) rlSetUniformMatrix(s_locView, view);
    if (s_locProj >= 0) rlSetUniformMatrix(s_locProj, proj);
    if (s_locInvP >= 0) rlSetUniformMatrix(s_locInvP, invProj);
    if (s_locOut  >= 0) rlSetUniform(s_locOut, outSize, RL_SHADER_UNIFORM_IVEC2, 1);
    if (s_locPI   >= 0) rlSetUniform(s_locPI,  paramsI, RL_SHADER_UNIFORM_IVEC4, 1);
    rlvkBindComputeStorageImage(0, s_rawTex.id, 0, false);
    rlComputeShaderDispatch((unsigned int)((s_width + 7) / 8),
                            (unsigned int)((s_height + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_rawTex.id, true);

    // Pass 2: Edge-preserving bilateral denoise + temporal accumulation
    int readIdx = s_histIdx;
    int writeIdx = 1 - s_histIdx;
    int hasVel = (velocityTex.id != 0 && s_locVel >= 0) ? 1 : 0;
    float cameraMotion = s_historyValid ? HistoryMotion(camera) : 0.0f;
    float meta[4] = { s_historyValid ? 0.88f : 0.0f, (float)hasVel, cameraMotion, 0.0f };

    rlEnableShader(s_denoiseComp);
    if (s_locRaw  >= 0) rlSetUniformSampler(s_locRaw,  s_rawTex.id);
    if (s_locDep2 >= 0) rlSetUniformSampler(s_locDep2, linearDepthTex.id);
    if (s_locHist >= 0) rlSetUniformSampler(s_locHist, s_historyValid ? s_denoiseTex[readIdx].id : s_rawTex.id);
    if (s_locVel  >= 0) rlSetUniformSampler(s_locVel,  hasVel ? velocityTex.id : linearDepthTex.id);
    if (s_locOut2 >= 0) rlSetUniform(s_locOut2, outSize, RL_SHADER_UNIFORM_IVEC2, 1);
    if (s_locMeta >= 0) rlSetUniform(s_locMeta, meta,    RL_SHADER_UNIFORM_VEC4, 1);
    rlvkBindComputeStorageImage(0, s_denoiseTex[writeIdx].id, 0, false);
    rlComputeShaderDispatch((unsigned int)((s_width + 7) / 8),
                            (unsigned int)((s_height + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_denoiseTex[writeIdx].id, true);

    s_histIdx = writeIdx;
    s_lastRenderCamera = camera;
    s_historyValid = true;
    s_frameCounter++;
    s_activeThisFrame = true;
#else
    (void)sceneColorTex; (void)linearDepthTex; (void)gbufferNormalTex; (void)velocityTex; (void)camera;
#endif
}

Texture2D SSGI_GetTexture(void) { return s_denoiseTex[s_histIdx]; }
bool      SSGI_IsActive(void)   { return s_ready && s_activeThisFrame && SSGI_IsEnabled(); }
bool      SSGI_HasValidHistory(void) { return s_ready && s_historyValid && SSGI_IsEnabled(); }
void      SSGI_KeepActiveFromHistory(void) { s_activeThisFrame = s_ready && s_historyValid && SSGI_IsEnabled(); }
