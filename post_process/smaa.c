#include "post_process/smaa.h"
#include "rlgl.h"
#include <math.h>
#include <stdlib.h>

#if defined(__GNUC__) || defined(__clang__)
extern bool rlvkSetFramebufferDiscardOnBegin(unsigned int fbId, bool discard) __attribute__((weak));
#endif

static Shader s_edgesShader;
static Shader s_weightsShader;
static Shader s_blendShader;

static int s_locEdgesTexel   = -1;
static int s_locWeightsTexel = -1;
static int s_locBlendTex     = -1;
static int s_locBlendTexel   = -1;
static int s_locBlendSharpen = -1;

static RenderTexture2D s_edgesTex;
static RenderTexture2D s_blendTex;

static int  s_width = 0, s_height = 0;
static bool s_initialized = false;
static bool s_enabled = false;
static bool s_envPinned = false;
static bool s_allocFailed = false;

static bool SmaaValidShader(Shader sh)
{
    return sh.id != 0 && sh.locs != NULL && sh.id != rlGetShaderIdDefault();
}

static bool SmaaValidTarget(RenderTexture2D t, int w, int h)
{
    return t.id != 0 && t.texture.id != 0 && t.texture.width == w && t.texture.height == h;
}

static void SmaaDestroyTargets(void)
{
    if (s_edgesTex.id || s_blendTex.id) rlDrawRenderBatchActive();
    if (s_edgesTex.id) UnloadRenderTexture(s_edgesTex);
    if (s_blendTex.id) UnloadRenderTexture(s_blendTex);
    s_edgesTex = (RenderTexture2D){0};
    s_blendTex = (RenderTexture2D){0};
}

static RenderTexture2D SmaaCreateTarget(int w, int h)
{
    RenderTexture2D t = {0};
    t.id = rlLoadFramebuffer();
    if (!t.id) return t;
    t.texture.id = rlLoadTexture(NULL, w, h, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
    if (!t.texture.id) {
        rlUnloadFramebuffer(t.id);
        return (RenderTexture2D){0};
    }
    t.texture.width = w;
    t.texture.height = h;
    t.texture.mipmaps = 1;
    t.texture.format = RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;

    rlEnableFramebuffer(t.id);
    rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    bool ok = rlFramebufferComplete(t.id);
    rlDisableFramebuffer();
    if (!ok) {
        UnloadRenderTexture(t);
        return (RenderTexture2D){0};
    }
    SetTextureFilter(t.texture, TEXTURE_FILTER_POINT);
    SetTextureWrap(t.texture, TEXTURE_WRAP_CLAMP);
#if defined(__GNUC__) || defined(__clang__)
    if (rlvkSetFramebufferDiscardOnBegin) rlvkSetFramebufferDiscardOnBegin(t.id, true);
#endif
    BeginTextureMode(t);
    ClearBackground(BLACK);
    EndTextureMode();
    return t;
}

static bool SmaaEnsureTargets(int w, int h)
{
    if (SmaaValidTarget(s_edgesTex, w, h) && SmaaValidTarget(s_blendTex, w, h)) return true;
    if (s_allocFailed || w < 8 || h < 8) return false;
    SmaaDestroyTargets();
    s_edgesTex = SmaaCreateTarget(w, h);
    if (SmaaValidTarget(s_edgesTex, w, h)) s_blendTex = SmaaCreateTarget(w, h);
    if (!SmaaValidTarget(s_edgesTex, w, h) || !SmaaValidTarget(s_blendTex, w, h)) {
        SmaaDestroyTargets();
        s_allocFailed = true;
        TraceLog(LOG_WARNING, "SMAA: target allocation failed (%dx%d); falling back", w, h);
        return false;
    }
    return true;
}

void SMAA_Init(int width, int height)
{
    if (s_initialized) SMAA_Shutdown();
    s_initialized = true;
    s_width = (width >= 8 && height >= 8) ? width : 0;
    s_height = s_width ? height : 0;
    s_allocFailed = false;

    const char *env = getenv("WUXING_SMAA");
    if (env && env[0] != '\0') {
        s_enabled = atoi(env) != 0;
        s_envPinned = true;
    } else {
        s_envPinned = false;
    }

    s_edgesShader   = LoadShader(0, "post_process/shaders/smaa_edges.fs");
    s_weightsShader = LoadShader(0, "post_process/shaders/smaa_weights.fs");
    s_blendShader   = LoadShader(0, "post_process/shaders/smaa_blend.fs");

    if (!SmaaValidShader(s_edgesShader) || !SmaaValidShader(s_weightsShader) || !SmaaValidShader(s_blendShader)) {
        if (SmaaValidShader(s_edgesShader)) UnloadShader(s_edgesShader);
        if (SmaaValidShader(s_weightsShader)) UnloadShader(s_weightsShader);
        if (SmaaValidShader(s_blendShader)) UnloadShader(s_blendShader);
        s_edgesShader = s_weightsShader = s_blendShader = (Shader){0};
        TraceLog(LOG_WARNING, "SMAA: one or more shaders failed to compile; SMAA unavailable");
        return;
    }

    s_locEdgesTexel   = GetShaderLocation(s_edgesShader,   "u_texel");
    s_locWeightsTexel = GetShaderLocation(s_weightsShader, "u_texel");
    s_locBlendTex     = GetShaderLocation(s_blendShader,   "u_blendTex");
    s_locBlendTexel   = GetShaderLocation(s_blendShader,   "u_texel");
    s_locBlendSharpen = GetShaderLocation(s_blendShader,   "u_sharpen");

    if (s_locEdgesTexel < 0 || s_locWeightsTexel < 0 || s_locBlendTex < 0 || s_locBlendTexel < 0) {
        UnloadShader(s_edgesShader);
        UnloadShader(s_weightsShader);
        UnloadShader(s_blendShader);
        s_edgesShader = s_weightsShader = s_blendShader = (Shader){0};
        TraceLog(LOG_WARNING, "SMAA: required uniforms missing; SMAA unavailable");
    }
}

void SMAA_Resize(int width, int height)
{
    if (!s_initialized || width < 8 || height < 8) return;
    if (width == s_width && height == s_height) return;
    SmaaDestroyTargets();
    s_width = width;
    s_height = height;
    s_allocFailed = false;
}

void SMAA_Shutdown(void)
{
    SmaaDestroyTargets();
    if (SmaaValidShader(s_edgesShader)) UnloadShader(s_edgesShader);
    if (SmaaValidShader(s_weightsShader)) UnloadShader(s_weightsShader);
    if (SmaaValidShader(s_blendShader)) UnloadShader(s_blendShader);
    s_edgesShader = s_weightsShader = s_blendShader = (Shader){0};
    s_locEdgesTexel = s_locWeightsTexel = s_locBlendTex = s_locBlendTexel = s_locBlendSharpen = -1;
    s_width = s_height = 0;
    s_initialized = s_allocFailed = false;
}

void SMAA_SetEnabled(bool enabled)
{
    if (s_envPinned) return;
    if (s_enabled != enabled) {
        s_enabled = enabled;
        s_allocFailed = false;
        if (!enabled) SmaaDestroyTargets();
    }
}

bool SMAA_IsAvailable(void)
{
    return s_initialized &&
           SmaaValidShader(s_edgesShader) &&
           SmaaValidShader(s_weightsShader) &&
           SmaaValidShader(s_blendShader) &&
           !s_allocFailed;
}

bool SMAA_IsEnabled(void)
{
    return s_enabled && SMAA_IsAvailable();
}

bool SMAA_Resolve(Texture2D ldrTex, int outW, int outH, float subNativeSharpen)
{
    if (!SMAA_IsAvailable() || ldrTex.id == 0 || ldrTex.width < 8 || ldrTex.height < 8 ||
        outW <= 0 || outH <= 0)
        return false;

    int w = ldrTex.width, h = ldrTex.height;
    if (ldrTex.id == s_edgesTex.texture.id || ldrTex.id == s_blendTex.texture.id) return false;
    SMAA_Resize(w, h);
    if (!SmaaEnsureTargets(w, h)) return false;

    float texel[2] = { 1.0f / (float)w, 1.0f / (float)h };
    Rectangle srcRect = { 0.0f, 0.0f, (float)w, -(float)h };
    Rectangle rtDst   = { 0.0f, 0.0f, (float)w, (float)h };
    Rectangle outDst  = { 0.0f, 0.0f, (float)outW, (float)outH };

    // Pass 1: Color + Luma Edge Detection -> s_edgesTex
    BeginTextureMode(s_edgesTex);
    BeginShaderMode(s_edgesShader);
    SetShaderValue(s_edgesShader, s_locEdgesTexel, texel, SHADER_UNIFORM_VEC2);
    rlDisableColorBlend();
    rlDisableDepthTest();
    rlDisableDepthMask();
    DrawTexturePro(ldrTex, srcRect, rtDst, (Vector2){0, 0}, 0.0f, WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    EndShaderMode();

    // Pass 2: Edge Search + Analytical Jimenez Area -> s_blendTex
    rlEnableFramebuffer(s_blendTex.id);
    rlViewport(0, 0, w, h);
    rlMatrixMode(RL_PROJECTION);
    rlLoadIdentity();
    rlOrtho(0.0, (double)w, (double)h, 0.0, 0.0, 1.0);
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();

    BeginShaderMode(s_weightsShader);
    SetShaderValue(s_weightsShader, s_locWeightsTexel, texel, SHADER_UNIFORM_VEC2);
    rlDisableColorBlend();
    DrawTexturePro(s_edgesTex.texture, srcRect, rtDst, (Vector2){0, 0}, 0.0f, WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    EndShaderMode();
    EndTextureMode();

    // Pass 3: Directional Neighborhood Blending -> active swapchain
    BeginShaderMode(s_blendShader);
    SetShaderValueTexture(s_blendShader, s_locBlendTex, s_blendTex.texture);
    SetShaderValue(s_blendShader, s_locBlendTexel, texel, SHADER_UNIFORM_VEC2);
    if (s_locBlendSharpen >= 0) {
        float sharp = isfinite(subNativeSharpen) ? fminf(1.0f, fmaxf(0.0f, subNativeSharpen)) : 0.0f;
        SetShaderValue(s_blendShader, s_locBlendSharpen, &sharp, SHADER_UNIFORM_FLOAT);
    }
    rlDisableColorBlend();
    DrawTexturePro(ldrTex, srcRect, outDst, (Vector2){0, 0}, 0.0f, WHITE);
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    rlEnableColorBlend();
    EndShaderMode();
    return true;
}
