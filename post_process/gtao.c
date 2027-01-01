#include "post_process/gtao.h"
#include "core/gfx_quality.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stdlib.h>

#if defined(__GNUC__) || defined(__clang__)
extern bool rlvkSetFramebufferDiscardOnBegin(unsigned int fbId, bool discard) __attribute__((weak));
#endif

static RenderTexture2D s_aoRaw, s_aoDenoised;
static Shader s_gtaoShader, s_denoiseShader;
static int s_locTexelSize = -1, s_locProjScale = -1, s_locRadius = -1, s_locBias = -1, s_locMaxSteps = -1;
static int s_locGBufferNormalRM = -1, s_locHasGBufferNormals = -1;
static int s_locViewMatrix = -1, s_locInvViewMatrix = -1;
static int s_locDenDepthTex = -1, s_locDenTexelSize = -1;
static int s_locContactRadius = -1, s_locDenContactRadius = -1;
static int s_width, s_height, s_aoWidth, s_aoHeight;
static bool s_initialized, s_enabled = true, s_explicitEnvEnable = false, s_allocationFailed;
static int  s_userOverride = -1; // -1 = follow tier/map, 0 = force OFF, 1 = force ON
static bool s_denoiseAllocationFailed;
static bool s_ambientOnlyMode = false;
static Texture2D s_currentOutput = {0};

static int HalfSize(int v) { return v/2 + v%2; }
static bool ShaderValid(Shader s)
{
    return s.id != 0 && s.id != rlGetShaderIdDefault() && s.locs != NULL;
}
static bool TargetValid(RenderTexture2D t)
{
    return t.id != 0 && t.texture.id != 0 && t.texture.width == s_aoWidth &&
           t.texture.height == s_aoHeight;
}
static void DestroyTargets(void)
{
    s_currentOutput = (Texture2D){0};
    if (s_aoRaw.id || s_aoDenoised.id) rlDrawRenderBatchActive();
    if (s_aoRaw.id) UnloadRenderTexture(s_aoRaw);
    if (s_aoDenoised.id) UnloadRenderTexture(s_aoDenoised);
    s_aoRaw = s_aoDenoised = (RenderTexture2D){0};
}
static RenderTexture2D LoadAoTarget(void)
{
    RenderTexture2D t = {0};
    t.id = rlLoadFramebuffer();
    if (!t.id) return t;
    t.texture = (Texture2D){.id = rlLoadTexture(NULL,s_aoWidth,s_aoHeight,RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,1),
                            .width = s_aoWidth, .height = s_aoHeight, .mipmaps = 1,
                            .format = RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    if (!t.texture.id) {
        rlUnloadFramebuffer(t.id);
        return (RenderTexture2D){0};
    }
    rlEnableFramebuffer(t.id);
    rlFramebufferAttach(t.id,t.texture.id,RL_ATTACHMENT_COLOR_CHANNEL0,RL_ATTACHMENT_TEXTURE2D,0);
    bool complete = rlFramebufferComplete(t.id);
    rlDisableFramebuffer();
    if (!complete) {
        UnloadRenderTexture(t);
        return (RenderTexture2D){0};
    }
    SetTextureFilter(t.texture,TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(t.texture,TEXTURE_WRAP_CLAMP);
#if defined(__GNUC__) || defined(__clang__)
    if (rlvkSetFramebufferDiscardOnBegin) rlvkSetFramebufferDiscardOnBegin(t.id,true);
#endif
    // Both passes overwrite the entire target; no preservation is required.
    BeginTextureMode(t);
    ClearBackground(WHITE);
    EndTextureMode();
    return t;
}
static bool EnsureTargets(void)
{
    if (!TargetValid(s_aoRaw)) {
        if (s_allocationFailed) return false;
        s_aoRaw = LoadAoTarget();
        if (!TargetValid(s_aoRaw)) {
            s_allocationFailed = true;
            TraceLog(LOG_WARNING,"GTAO: raw AO allocation failed; AO disabled until resize or re-enable");
            return false;
        }
        TraceLog(LOG_INFO,"GTAO: %dx%d linear depth grid",s_aoWidth,s_aoHeight);
    }
    if (ShaderValid(s_denoiseShader) && !TargetValid(s_aoDenoised) && !s_denoiseAllocationFailed) {
        s_aoDenoised = LoadAoTarget();
        if (!TargetValid(s_aoDenoised)) {
            s_denoiseAllocationFailed = true;
            TraceLog(LOG_WARNING,"GTAO: denoise allocation failed; using raw AO");
        }
    }
    return true;
}
static Shader LoadCustomShader(const char *path)
{
    Shader s = LoadShader(0,path);
    if (!ShaderValid(s)) {
        if (s.id && s.id != rlGetShaderIdDefault()) UnloadShader(s);
        TraceLog(LOG_WARNING,"GTAO: shader unavailable: %s",path);
        return (Shader){0};
    }
    return s;
}

void GTAO_Init(int width, int height)
{
    if (s_initialized) GTAO_Shutdown();
    const char *env = getenv("WUXING_GTAO");
    s_explicitEnvEnable = (env != NULL && atoi(env) != 0);
    if (env) s_enabled = atoi(env) != 0;
    s_initialized = true;
    s_gtaoShader = LoadCustomShader("post_process/shaders/gtao.fs");
    if (ShaderValid(s_gtaoShader)) {
        s_locTexelSize = GetShaderLocation(s_gtaoShader,"u_texelSize");
        s_locProjScale = GetShaderLocation(s_gtaoShader,"u_projScale");
        s_locRadius = GetShaderLocation(s_gtaoShader,"u_radius");
        s_locContactRadius = GetShaderLocation(s_gtaoShader,"u_contactRadius");
        s_locBias = GetShaderLocation(s_gtaoShader,"u_bias");
        s_locMaxSteps = GetShaderLocation(s_gtaoShader,"u_maxSteps");
        s_locGBufferNormalRM = GetShaderLocation(s_gtaoShader,"u_gbufferNormalRM");
        s_locHasGBufferNormals = GetShaderLocation(s_gtaoShader,"u_hasGBufferNormals");
        s_locViewMatrix = GetShaderLocation(s_gtaoShader,"u_viewMatrix");
        s_locInvViewMatrix = GetShaderLocation(s_gtaoShader,"u_invViewMatrix");
        if (s_locTexelSize < 0 || s_locProjScale < 0 || s_locRadius < 0 || s_locBias < 0) {
            TraceLog(LOG_WARNING,"GTAO: missing horizon shader uniforms");
            UnloadShader(s_gtaoShader);
            s_gtaoShader = (Shader){0};
        }
    }
    if (ShaderValid(s_gtaoShader)) {
        s_denoiseShader = LoadCustomShader("post_process/shaders/gtao_denoise.fs");
        if (ShaderValid(s_denoiseShader)) {
            s_locDenDepthTex = GetShaderLocation(s_denoiseShader,"u_depthTex");
            s_locDenTexelSize = GetShaderLocation(s_denoiseShader,"u_texelSize");
            s_locDenContactRadius = GetShaderLocation(s_denoiseShader,"u_contactRadius");
            if (s_locDenDepthTex < 0 || s_locDenTexelSize < 0) {
                TraceLog(LOG_WARNING,"GTAO: missing denoise uniforms; using raw AO");
                UnloadShader(s_denoiseShader);
                s_denoiseShader = (Shader){0};
            }
        }
    }
    GTAO_Resize(width,height);
}

void GTAO_Resize(int width, int height)
{
    if (width < 8 || height < 8) return;
    if (width == s_width && height == s_height) return;
    DestroyTargets();
    s_width = width; s_height = height;
    s_aoWidth = s_aoHeight = 0;
    s_allocationFailed = s_denoiseAllocationFailed = false;
}

void GTAO_Shutdown(void)
{
    DestroyTargets();
    if (s_gtaoShader.id || s_denoiseShader.id) rlDrawRenderBatchActive();
    if (ShaderValid(s_gtaoShader)) UnloadShader(s_gtaoShader);
    if (ShaderValid(s_denoiseShader)) UnloadShader(s_denoiseShader);
    s_gtaoShader = s_denoiseShader = (Shader){0};
    s_width = s_height = s_aoWidth = s_aoHeight = 0;
    s_locTexelSize = s_locProjScale = s_locRadius = s_locBias = s_locMaxSteps = -1;
    s_locGBufferNormalRM = s_locHasGBufferNormals = s_locViewMatrix = s_locInvViewMatrix = -1;
    s_locDenDepthTex = s_locDenTexelSize = -1;
    s_locContactRadius = s_locDenContactRadius = -1;
    s_currentOutput = (Texture2D){0};
    s_ambientOnlyMode = false;
    s_initialized = s_allocationFailed = s_denoiseAllocationFailed = false;
}

void GTAO_SetEnabled(bool enabled)
{
    const char *env = getenv("WUXING_GTAO");
    if (env) enabled = atoi(env) != 0;
    if (enabled && !s_enabled) s_allocationFailed = s_denoiseAllocationFailed = false;
    s_enabled = enabled;
    if (!s_enabled && s_userOverride != 1) s_currentOutput = (Texture2D){0};
}

void GTAO_SetUserOverride(int overrideMode)
{
    if (overrideMode < -1) overrideMode = -1;
    if (overrideMode > 1) overrideMode = 1;
    if (overrideMode == 1 && s_userOverride != 1) {
        s_allocationFailed = s_denoiseAllocationFailed = false;
    }
    s_userOverride = overrideMode;
    if (overrideMode == 0 || (overrideMode < 0 && !s_enabled)) s_currentOutput = (Texture2D){0};
}

int GTAO_GetUserOverride(void)
{
    return s_userOverride;
}

bool GTAO_IsExplicitlyEnabled(void)
{
    if (s_userOverride == 0) return false;
    if (s_userOverride == 1) return true;
    return s_explicitEnvEnable;
}

bool GTAO_IsEnabled(void)
{
    // Availability, not whether this frame already allocated/rendered AO.
    // The caller may use this to request the current scene's depth snapshot.
    if (s_userOverride == 0) return false;
    bool effectiveEnabled = (s_userOverride == 1) ? true : s_enabled;
    return s_initialized && effectiveEnabled && !s_allocationFailed &&
           ShaderValid(s_gtaoShader) && s_width > 0 && s_height > 0;
}

static void DrawFullscreen(Texture2D src)
{
    rlDisableColorBlend();
    DrawTexturePro(src,(Rectangle){0,0,(float)src.width,-(float)src.height},
                   (Rectangle){0,0,(float)s_aoWidth,(float)s_aoHeight},(Vector2){0,0},0,WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
}

Texture2D GTAO_Render(Texture2D linearDepth, Camera3D camera)
{
    return GTAO_RenderEx(linearDepth, (Texture2D){0}, camera, 0.0f);
}

Texture2D GTAO_RenderWithRadius(Texture2D linearDepth, Camera3D camera, float radiusMeters)
{
    return GTAO_RenderEx(linearDepth, (Texture2D){0}, camera, radiusMeters);
}

Texture2D GTAO_GetCurrentTexture(void) { return s_currentOutput; }
void GTAO_SetAmbientOnlyMode(bool enabled) { s_ambientOnlyMode = enabled; }
bool GTAO_IsAmbientOnlyMode(void) { return s_ambientOnlyMode && s_currentOutput.id != 0; }

Texture2D GTAO_RenderEx(Texture2D linearDepth, Texture2D gbufferNormalRM, Camera3D camera, float radiusMeters)
{
    s_currentOutput = (Texture2D){0};
    bool validDepthSize = (linearDepth.width == HalfSize(s_width) && linearDepth.height == HalfSize(s_height)) ||
                          (linearDepth.width == s_width && linearDepth.height == s_height);
    if (!GTAO_IsEnabled() || camera.projection != CAMERA_PERSPECTIVE ||
        !isfinite(camera.fovy) || camera.fovy <= 0.1f || camera.fovy >= 179.0f ||
        !linearDepth.id || !validDepthSize ||
        (s_aoRaw.texture.id && linearDepth.id == s_aoRaw.texture.id) ||
        (s_aoDenoised.texture.id && linearDepth.id == s_aoDenoised.texture.id)) return (Texture2D){0};

    float tanHalf = tanf(camera.fovy*0.5f*DEG2RAD);
    float projScale[2] = {tanHalf*(float)s_width/(float)s_height,tanHalf};
    if (!(tanHalf > 0.0f) || !isfinite(projScale[0])) return (Texture2D){0};
    int wantW = HalfSize(HalfSize(s_width));
    int wantH = HalfSize(HalfSize(s_height));
    if (wantW < 4) wantW = 4;
    if (wantH < 4) wantH = 4;
    if (s_aoWidth != wantW || s_aoHeight != wantH) {
        DestroyTargets();
        s_aoWidth = wantW;
        s_aoHeight = wantH;
        s_denoiseAllocationFailed = false;
    }
    if (!EnsureTargets()) return (Texture2D){0};
    float texelSize[2] = {1.0f/(float)s_aoWidth,1.0f/(float)s_aoHeight};
    bool detailed = radiusMeters > 0.0f && isfinite(radiusMeters);
    float radius = detailed ? fminf(5.0f, fmaxf(0.5f, radiusMeters)) : 2.05f;
    float contactRadius = detailed ? fminf(0.60f, 0.34f * radius) : 0.50f;
    float bias = detailed ? 0.022f : 0.024f;

    float hasGB = (s_locGBufferNormalRM >= 0 && gbufferNormalRM.id &&
                   gbufferNormalRM.id != s_aoRaw.texture.id &&
                   gbufferNormalRM.width == s_width && gbufferNormalRM.height == s_height) ? 1.0f : 0.0f;

    BeginTextureMode(s_aoRaw);
    BeginShaderMode(s_gtaoShader);
    SetShaderValue(s_gtaoShader,s_locTexelSize,texelSize,SHADER_UNIFORM_VEC2);
    SetShaderValue(s_gtaoShader,s_locProjScale,projScale,SHADER_UNIFORM_VEC2);
    SetShaderValue(s_gtaoShader,s_locRadius,&radius,SHADER_UNIFORM_FLOAT);
    if (s_locContactRadius >= 0)
        SetShaderValue(s_gtaoShader,s_locContactRadius,&contactRadius,SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_gtaoShader,s_locBias,&bias,SHADER_UNIFORM_FLOAT);
    if (s_locMaxSteps >= 0) {
        float maxSteps = (GfxQuality_Get() >= GFX_ULTRA) ? 4.0f : 3.0f;
        SetShaderValue(s_gtaoShader,s_locMaxSteps,&maxSteps,SHADER_UNIFORM_FLOAT);
    }
    if (s_locHasGBufferNormals >= 0)
        SetShaderValue(s_gtaoShader,s_locHasGBufferNormals,&hasGB,SHADER_UNIFORM_FLOAT);
    if (s_locGBufferNormalRM >= 0)
        SetShaderValueTexture(s_gtaoShader,s_locGBufferNormalRM,hasGB > 0.5f ? gbufferNormalRM : linearDepth);
    if (s_locViewMatrix >= 0 || s_locInvViewMatrix >= 0) {
        Matrix viewMat = MatrixLookAt(camera.position, camera.target, camera.up);
        if (s_locViewMatrix >= 0)
            SetShaderValueMatrix(s_gtaoShader,s_locViewMatrix,viewMat);
        if (s_locInvViewMatrix >= 0)
            SetShaderValueMatrix(s_gtaoShader,s_locInvViewMatrix,MatrixInvert(viewMat));
    }
    DrawFullscreen(linearDepth);
    EndShaderMode();
    if (!TargetValid(s_aoDenoised)) {
        EndTextureMode();
        s_currentOutput = s_aoRaw.texture;
        return s_aoRaw.texture;
    }

    rlEnableFramebuffer(s_aoDenoised.id);
    rlViewport(0,0,s_aoWidth,s_aoHeight);
    BeginShaderMode(s_denoiseShader);
    SetShaderValueTexture(s_denoiseShader,s_locDenDepthTex,linearDepth);
    SetShaderValue(s_denoiseShader,s_locDenTexelSize,texelSize,SHADER_UNIFORM_VEC2);
    if (s_locDenContactRadius >= 0)
        SetShaderValue(s_denoiseShader,s_locDenContactRadius,&contactRadius,SHADER_UNIFORM_FLOAT);
    DrawFullscreen(s_aoRaw.texture);
    EndShaderMode();
    EndTextureMode();
    s_currentOutput = s_aoDenoised.texture;
    return s_aoDenoised.texture;
}
