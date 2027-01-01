#include "post_process/dof.h"
#include "post_process/scene_targets.h"
#include "core/gfx_quality.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>

static DoFConfig       s_cfg = { false, 4.5f, 50.0f, 2.8f, 10.0f };
static Shader          s_dofShader = {0};
static RenderTexture2D s_outRT = {0};
static int s_locDepth = -1, s_locTexel = -1, s_locParams = -1;
static int s_w = 0, s_h = 0;
static bool s_ready = false;
static bool s_allocFailed;
static int s_targetFormat;

static void DoF_DrawFSQuad(Texture2D tex, int w, int h)
{
    DrawTexturePro(tex,
                   (Rectangle){0.0f, 0.0f, (float)tex.width, -(float)tex.height},
                   (Rectangle){0.0f, 0.0f, (float)w, (float)h},
                   (Vector2){0.0f, 0.0f}, 0.0f, WHITE);
}

static bool DoF_AllocTarget(int w, int h)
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

void DoF_Init(int width, int height)
{
    DoF_Shutdown();
    s_dofShader = LoadShader(0, "post_process/shaders/dof_gather.fs");
    if (!s_dofShader.id || !s_dofShader.locs || s_dofShader.id == rlGetShaderIdDefault()) {
        if (s_dofShader.id && s_dofShader.id != rlGetShaderIdDefault()) UnloadShader(s_dofShader);
        s_dofShader = (Shader){0};
        return;
    }
    s_locDepth  = GetShaderLocation(s_dofShader, "u_linearDepthTex");
    s_locTexel  = GetShaderLocation(s_dofShader, "u_texelSize");
    s_locParams = GetShaderLocation(s_dofShader, "u_dofParams");
    s_w = width;
    s_h = height;
    s_ready = true;
}

void DoF_Resize(int width, int height)
{
    if (!s_ready || width < 8 || height < 8) return;
    // The actual input may be a larger TAA result. Delay allocation until Apply.
    s_allocFailed = false;
    if (s_outRT.id && (width != s_w || height != s_h) && !s_cfg.enabled) {
        rlDrawRenderBatchActive();
        UnloadRenderTexture(s_outRT);
        s_outRT = (RenderTexture2D){0};
    }
}

void DoF_Shutdown(void)
{
    if (s_outRT.id)     { UnloadRenderTexture(s_outRT); s_outRT = (RenderTexture2D){0}; }
    if (s_dofShader.id) { UnloadShader(s_dofShader);    s_dofShader = (Shader){0}; }
    s_w = s_h = s_targetFormat = 0;
    s_allocFailed = false;
    s_ready = false;
}

void DoF_SetConfig(DoFConfig config)
{
    if (config.enabled != s_cfg.enabled) s_allocFailed = false;
    if (!isfinite(config.focusDistance)) config.focusDistance = 4.5f;
    if (!isfinite(config.focalLengthMm)) config.focalLengthMm = 50.0f;
    if (!isfinite(config.apertureFStop)) config.apertureFStop = 2.8f;
    if (!isfinite(config.maxBlurPx)) config.maxBlurPx = 10.0f;
    s_cfg = config;
}
DoFConfig DoF_GetConfig(void)             { return s_cfg; }
bool      DoF_IsEnabled(void)             { return s_ready && s_cfg.enabled && s_cfg.maxBlurPx > 0.0f && GfxQuality_Get() >= GFX_LOW; }

Texture2D DoF_Apply(Texture2D sceneTex, Texture2D linearDepthTex)
{
    if (!DoF_IsEnabled() || !sceneTex.id || !linearDepthTex.id) return sceneTex;
    if (sceneTex.id == s_outRT.texture.id || linearDepthTex.id == s_outRT.texture.id ||
        linearDepthTex.width < 1 || linearDepthTex.height < 1) return sceneTex;
    if (!DoF_AllocTarget(sceneTex.width, sceneTex.height)) return sceneTex;

    float focusDist = fmaxf(s_cfg.focusDistance, 0.35f);
    float fMeters   = fmaxf(s_cfg.focalLengthMm, 12.0f) * 0.001f;
    float aperture  = fMeters / fmaxf(s_cfg.apertureFStop, 1.2f);
    float maxBlur   = fminf(fmaxf(s_cfg.maxBlurPx, 2.0f), 20.0f);

    float texel[2]  = { 1.0f / (float)sceneTex.width, 1.0f / (float)sceneTex.height };
    float params[4] = { focusDist, fMeters, aperture * 220.0f, maxBlur };

    BeginTextureMode(s_outRT);
    BeginShaderMode(s_dofShader);
    if (s_locDepth  >= 0) SetShaderValueTexture(s_dofShader, s_locDepth, linearDepthTex);
    if (s_locTexel  >= 0) SetShaderValue(s_dofShader, s_locTexel,  texel,  SHADER_UNIFORM_VEC2);
    if (s_locParams >= 0) SetShaderValue(s_dofShader, s_locParams, params, SHADER_UNIFORM_VEC4);
    // Scene alpha is undefined. Fully replace the discarded color attachment.
    rlDisableColorBlend();
    DoF_DrawFSQuad(sceneTex, s_outRT.texture.width, s_outRT.texture.height);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    EndShaderMode();
    EndTextureMode();
    return s_outRT.texture;
}
