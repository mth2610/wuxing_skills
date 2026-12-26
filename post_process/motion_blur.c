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

static bool MB_AllocTarget(int w, int h)
{
    if (s_outRT.id) { UnloadRenderTexture(s_outRT); s_outRT = (RenderTexture2D){0}; }
    if (w < 8 || h < 8) return false;
    s_outRT = SceneTargets_CreatePostColorTarget(w, h, true);
    if (!s_outRT.id) return false;
    SetTextureFilter(s_outRT.texture, TEXTURE_FILTER_BILINEAR);
    s_w = w;
    s_h = h;
    return true;
}

void MotionBlur_Init(int width, int height)
{
    MotionBlur_Shutdown();
    s_mbShader = LoadShader(0, "post_process/shaders/motion_blur.fs");
    if (!s_mbShader.id || s_mbShader.id == rlGetShaderIdDefault()) {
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
    if (!s_ready) return;
    if (width == s_w && height == s_h) return;
    s_w = width;
    s_h = height;
    if (s_outRT.id) MB_AllocTarget(width, height);
}

void MotionBlur_Shutdown(void)
{
    if (s_outRT.id)    { UnloadRenderTexture(s_outRT); s_outRT = (RenderTexture2D){0}; }
    if (s_mbShader.id) { UnloadShader(s_mbShader);     s_mbShader = (Shader){0}; }
    s_w = s_h = 0;
    s_ready = false;
}

void MotionBlur_SetEnabled(bool enabled) { s_enabled = enabled; }
void MotionBlur_SetStrength(float strength) { s_strength = fminf(fmaxf(strength, 0.0f), 1.5f); }
bool MotionBlur_IsEnabled(void) { return s_ready && s_enabled && GfxQuality_Get() >= GFX_LOW; }

Texture2D MotionBlur_Apply(Texture2D sceneTex, Texture2D velocityTex, Texture2D linearDepthTex)
{
    if (!MotionBlur_IsEnabled() || !sceneTex.id || !velocityTex.id || !linearDepthTex.id)
        return sceneTex;
    if (sceneTex.id == s_outRT.texture.id) return sceneTex;
    if (!s_outRT.id && !MB_AllocTarget(sceneTex.width, sceneTex.height)) return sceneTex;
    if (s_outRT.texture.width != sceneTex.width || s_outRT.texture.height != sceneTex.height) {
        if (!MB_AllocTarget(sceneTex.width, sceneTex.height)) return sceneTex;
    }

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
