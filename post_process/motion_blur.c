#include "post_process/motion_blur.h"
#include "post_process/scene_targets.h"
#include "core/gfx_quality.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>

static bool            s_enabled = false; // opt-in / Dev Drawer & cinematic combat bursts
static float           s_strength = 0.55f;
static Shader          s_mbShader = {0};
static RenderTexture2D s_outRT = {0};
static int s_locVel = -1, s_locDepth = -1, s_locParams = -1;
static int s_w = 0, s_h = 0;
static bool s_ready = false;
static bool s_allocFailed;
static int s_targetFormat;

static bool MB_AllocTarget(int w, int h)
{
    if (w < 8 || h < 8) return false;
    int fmt = SceneTargets_GetColorFormat();
    if (w == s_w && h == s_h && fmt == s_targetFormat) {
        if (s_outRT.id) return true;
        if (s_allocFailed) return false;
    }
    if (s_outRT.id) {
        rlDrawRenderBatchActive();
        UnloadRenderTexture(s_outRT);
    }
    s_w = w;
    s_h = h;
    s_targetFormat = fmt;
    s_outRT = SceneTargets_CreatePostColorTarget(w, h, true);
    // An RGBA8 fallback would clamp HDR highlights before bloom and tonemapping.
    if (s_outRT.id && fmt != RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 &&
        s_outRT.texture.format == RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) {
        UnloadRenderTexture(s_outRT);
        s_outRT = (RenderTexture2D){0};
    }
    s_allocFailed = !s_outRT.id;
    if (s_allocFailed) return false;
    SetTextureFilter(s_outRT.texture, TEXTURE_FILTER_BILINEAR);
    return true;
}

void MotionBlur_Init(int width, int height)
{
    MotionBlur_Shutdown();
    s_mbShader = LoadShader(0, "post_process/shaders/motion_blur.fs");
    if (!s_mbShader.id || !s_mbShader.locs || s_mbShader.id == rlGetShaderIdDefault()) {
        if (s_mbShader.id && s_mbShader.id != rlGetShaderIdDefault()) UnloadShader(s_mbShader);
        s_mbShader = (Shader){0};
        return;
    }
    s_locVel    = GetShaderLocation(s_mbShader, "u_velocityTex");
    s_locDepth  = GetShaderLocation(s_mbShader, "u_linearDepthTex");
    s_locParams = GetShaderLocation(s_mbShader, "u_mbParams");
    s_w = width;
    s_h = height;
    s_ready = true;
}

void MotionBlur_Resize(int width, int height)
{
    if (!s_ready || width < 8 || height < 8) return;
    // The actual input may be a larger TAA result. Delay allocation until Apply.
    s_allocFailed = false;
    if (s_outRT.id && (width != s_w || height != s_h) && !s_enabled) {
        rlDrawRenderBatchActive();
        UnloadRenderTexture(s_outRT);
        s_outRT = (RenderTexture2D){0};
    }
}

void MotionBlur_Shutdown(void)
{
    if (s_outRT.id)    { UnloadRenderTexture(s_outRT); s_outRT = (RenderTexture2D){0}; }
    if (s_mbShader.id) { UnloadShader(s_mbShader);     s_mbShader = (Shader){0}; }
    s_w = s_h = s_targetFormat = 0;
    s_allocFailed = false;
    s_ready = false;
}

void MotionBlur_SetEnabled(bool enabled)
{
    if (enabled != s_enabled) s_allocFailed = false;
    s_enabled = enabled;
}
void MotionBlur_SetStrength(float strength) { s_strength = fminf(fmaxf(strength, 0.0f), 1.5f); }
bool MotionBlur_IsEnabled(void) { return s_ready && s_enabled && s_strength > 0.0f && GfxQuality_Get() >= GFX_LOW; }

Texture2D MotionBlur_Apply(Texture2D sceneTex, Texture2D velocityTex, Texture2D linearDepthTex)
{
    if (!MotionBlur_IsEnabled() || !sceneTex.id || !velocityTex.id || !linearDepthTex.id)
        return sceneTex;
    if (sceneTex.id == s_outRT.texture.id || linearDepthTex.id == s_outRT.texture.id ||
        linearDepthTex.width < 1 || linearDepthTex.height < 1) return sceneTex;
    if (velocityTex.id == s_outRT.texture.id || velocityTex.width < 1 || velocityTex.height < 1)
        return sceneTex;
    if (!MB_AllocTarget(sceneTex.width, sceneTex.height)) return sceneTex;

    float params[4] = { s_strength, 1.0f / (float)sceneTex.width, 1.0f / (float)sceneTex.height, 0.045f /*maxUVSpan*/ };
    BeginTextureMode(s_outRT);
    BeginShaderMode(s_mbShader);
    if (s_locVel    >= 0) SetShaderValueTexture(s_mbShader, s_locVel, velocityTex);
    if (s_locDepth  >= 0) SetShaderValueTexture(s_mbShader, s_locDepth, linearDepthTex);
    if (s_locParams >= 0) SetShaderValue(s_mbShader, s_locParams, params, SHADER_UNIFORM_VEC4);
    // Scene alpha is undefined. Fully replace the discarded color attachment.
    rlDisableColorBlend();
    DrawTexturePro(sceneTex,
                   (Rectangle){0.0f, 0.0f, (float)sceneTex.width, -(float)sceneTex.height},
                   (Rectangle){0.0f, 0.0f, (float)s_outRT.texture.width, (float)s_outRT.texture.height},
                   (Vector2){0.0f, 0.0f}, 0.0f, WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    EndShaderMode();
    EndTextureMode();
    return s_outRT.texture;
}
