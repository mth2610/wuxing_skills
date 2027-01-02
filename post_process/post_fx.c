#include "post_process/post_fx.h"
#include "core/time_fx.h"
#include "core/tuning.h"
#include "post_process/scene_targets.h"
#include "post_process/screen_distort.h"  // legacy declaration of SceneTargets_IsHDR
#include "core/gfx_quality.h"             // E8 — the tier budget for the two new passes
#include "core/gfx_debug.h"               // Unified debug views & pass-isolation flags
#include "post_process/color_grade_lut.h" // G5 — display-referred grading strip
#include "post_process/taa.h"             // P1 — HDR Temporal Anti-Aliasing
#include "post_process/smaa.h"            // Analytical SMAA 1x (zero-blur morphological AA)
#include "post_process/gtao.h"
#include "post_process/dof.h"
#include "post_process/motion_blur.h"
#include "post_process/exposure_histogram.h"
#include "post_process/post_fx_debug_internal.inl"
#include "rlgl.h"
#include "post_process/render_scale.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
extern void rlvkPassMark(const char *label) __attribute__((weak));
#define POSTFX_PASS_MARK(label) do { if (rlvkPassMark) rlvkPassMark(label); } while (0)
#else
#define POSTFX_PASS_MARK(label) ((void)0)
#endif

static RenderTexture2D mainRenderTex;
static RenderTexture2D bloomTex; // bright-pass output + final upsampled result (1/4)
/* Composite lands here instead of the swapchain when FXAA is on, so the AA pass has
   something to sample. LDR by definition: FXAA thresholds on perceptual luma and must
   run after the tone map. */
static RenderTexture2D ldrTex;
static Shader fxaaShader;
static int fxaaTexelLoc = -1;
static int fxaaSharpenLoc = -1;
static int sceneTexelLoc = -1;
static int rcasSharpnessLoc = -1;
static int gtaoTexLoc = -1;
static int gtaoEnabledLoc = -1;
static int gtaoStrengthLoc = -1;
static int gtaoTintLoc = -1;
static int writeLumaAlphaLoc = -1;
static int gfxDebugViewLoc = -1;
static Camera3D s_taaCamera = {0};
static bool s_initialized = false;
static bool s_mainInProgress = false;
static bool s_mainReady = false;
static bool s_mainAttempted = false;
static bool s_ldrAttempted = false;
static bool s_bloomAttempted = false;
static bool s_bloomGrowthFailed = false;

static bool PostFX_ValidTexture(Texture2D tex)
{
  return tex.id != 0 && tex.width > 0 && tex.height > 0;
}

static bool PostFX_ValidTarget(RenderTexture2D target)
{
  return target.id != 0 && PostFX_ValidTexture(target.texture);
}

static bool PostFX_ValidShader(Shader shader)
{
  return shader.id != 0 && shader.locs != NULL && shader.id != rlGetShaderIdDefault();
}

static int PostFX_UniformLocation(Shader shader, const char *name)
{
  return PostFX_ValidShader(shader) ? GetShaderLocation(shader, name) : -1;
}

static void PostFX_SetUniform(Shader shader, int location, const void *value, int type)
{
  if (location >= 0) SetShaderValue(shader, location, value, type);
}

static void PostFX_BindSampler(Shader shader, int location, Texture2D texture)
{
  if (location >= 0 && PostFX_ValidTexture(texture))
    SetShaderValueTexture(shader, location, texture);
}

static float PostFX_Finite(float value, float fallback)
{
  return isfinite(value) ? value : fallback;
}

static float PostFX_Clamp(float value, float lo, float hi)
{
  return fminf(hi, fmaxf(lo, PostFX_Finite(value, lo)));
}

static bool PostFX_Finite3(Vector3 v)
{
  return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static Vector3 PostFX_Tint(Vector3 v, Vector3 fallback)
{
  if (!PostFX_Finite3(v) || (v.x <= 0.0f && v.y <= 0.0f && v.z <= 0.0f))
    return fallback;
  return (Vector3){fmaxf(0.0f, v.x), fmaxf(0.0f, v.y), fmaxf(0.0f, v.z)};
}

// HDR (Đợt G) — the whole offscreen chain (scene + bloom pyramid) uses a
// 16-bit half-float color format so additive VFX / emissive can exceed 1.0 and
// survive until the composite pass tone-maps HDR→LDR.
static bool s_hdrActive = false;
static int s_sceneFormat;
static int s_ldrWidth, s_ldrHeight;
static int s_envTonemap = -1;

/* Set for ONE frame by PostFX_UseDirectSource, and consumed by PostFX_Draw. */
static Texture2D s_directSource = {0};

// Bloom pyramid below the 1/4 bright-pass target: dfTex[0]=1/8 … dfTex[3]=1/64.
#define DUAL_FILTER_LEVELS 4
static RenderTexture2D dfTex[DUAL_FILTER_LEVELS];
static int s_dfLevels = 0;

static Shader brightShader;
static Shader dsShader; // dual-filter downsample
static Shader usShader; // dual-filter upsample
static Shader compositeShader;
static Shader compositeLeanShader;

typedef struct {
  int bloomEnabled, bloomIntensity, bloomVeil, bloomTex, bloomTexel;
  int chromaticEnabled, chromaticStrength;
  int vignetteEnabled, vignetteRadius, vignetteSoftness;
  int colorGradeEnabled, contrast, saturation, colorTint, shadowTint, highlightTint;
  int tonemapEnabled, tonemapMode, exposure, exposureTex, autoExposure;
  int highlightProtection, gamutCompression, hueRestore, shoulderView;
  int lutTex, lutEnabled, lutStrength, lutParams, lutSize;
  int sceneTexel, rcasSharpness;
  int gtaoTex, gtaoEnabled, gtaoStrength, gtaoTint;
  int writeLumaAlpha, gfxDebugView;
  int radialBlurEnabled, radialBlurCenter, radialBlurStrength, radialBlurFalloff;
} PostFXCompositeLocs;

static PostFXCompositeLocs s_compFullLocs;
static PostFXCompositeLocs s_compLeanLocs;

static void PostFX_QueryCompositeLocs(Shader sh, PostFXCompositeLocs *l)
{
  l->bloomEnabled = PostFX_UniformLocation(sh, "u_bloomEnabled");
  l->bloomIntensity = PostFX_UniformLocation(sh, "u_bloomIntensity");
  l->bloomVeil = PostFX_UniformLocation(sh, "u_bloomVeil");
  l->bloomTex = PostFX_UniformLocation(sh, "u_bloomTex");
  l->bloomTexel = PostFX_UniformLocation(sh, "u_bloomTexel");
  l->chromaticEnabled = PostFX_UniformLocation(sh, "u_chromaticEnabled");
  l->chromaticStrength = PostFX_UniformLocation(sh, "u_chromaticStrength");
  l->vignetteEnabled = PostFX_UniformLocation(sh, "u_vignetteEnabled");
  l->vignetteRadius = PostFX_UniformLocation(sh, "u_vignetteRadius");
  l->vignetteSoftness = PostFX_UniformLocation(sh, "u_vignetteSoftness");
  l->colorGradeEnabled = PostFX_UniformLocation(sh, "u_colorGradeEnabled");
  l->contrast = PostFX_UniformLocation(sh, "u_contrast");
  l->saturation = PostFX_UniformLocation(sh, "u_saturation");
  l->colorTint = PostFX_UniformLocation(sh, "u_colorTint");
  l->shadowTint = PostFX_UniformLocation(sh, "u_shadowTint");
  l->highlightTint = PostFX_UniformLocation(sh, "u_highlightTint");
  l->tonemapEnabled = PostFX_UniformLocation(sh, "u_tonemapEnabled");
  l->tonemapMode = PostFX_UniformLocation(sh, "u_tonemapMode");
  l->exposure = PostFX_UniformLocation(sh, "u_exposure");
  l->exposureTex = PostFX_UniformLocation(sh, "u_exposureTex");
  l->autoExposure = PostFX_UniformLocation(sh, "u_autoExposure");
  l->highlightProtection = PostFX_UniformLocation(sh, "u_highlightProtection");
  l->gamutCompression = PostFX_UniformLocation(sh, "u_gamutCompression");
  l->hueRestore = PostFX_UniformLocation(sh, "u_hueRestore");
  l->shoulderView = PostFX_UniformLocation(sh, "u_shoulderView");
  l->lutTex = PostFX_UniformLocation(sh, "u_lutTex");
  l->lutEnabled = PostFX_UniformLocation(sh, "u_lutEnabled");
  l->lutStrength = PostFX_UniformLocation(sh, "u_lutStrength");
  l->lutParams = PostFX_UniformLocation(sh, "u_lutParams");
  l->lutSize = PostFX_UniformLocation(sh, "u_lutSize");
  l->sceneTexel = PostFX_UniformLocation(sh, "u_sceneTexel");
  l->rcasSharpness = PostFX_UniformLocation(sh, "u_rcasSharpness");
  l->gtaoTex = PostFX_UniformLocation(sh, "u_gtaoTex");
  l->gtaoEnabled = PostFX_UniformLocation(sh, "u_gtaoEnabled");
  l->gtaoStrength = PostFX_UniformLocation(sh, "u_gtaoStrength");
  l->gtaoTint = PostFX_UniformLocation(sh, "u_gtaoTint");
  l->writeLumaAlpha = PostFX_UniformLocation(sh, "u_writeLumaAlpha");
  l->gfxDebugView = PostFX_UniformLocation(sh, "u_gfxDebugView");
  l->radialBlurEnabled = PostFX_UniformLocation(sh, "u_radialBlurEnabled");
  l->radialBlurCenter = PostFX_UniformLocation(sh, "u_radialBlurCenter");
  l->radialBlurStrength = PostFX_UniformLocation(sh, "u_radialBlurStrength");
  l->radialBlurFalloff = PostFX_UniformLocation(sh, "u_radialBlurFalloff");
}

static Shader PostFX_LoadLeanCompositeShader(void)
{
  char *src = LoadFileText("post_process/shaders/post_process.fs");
  if (!src) return (Shader){0};
  const char *nl = strchr(src, '\n');
  if (!nl) { UnloadFileText(src); return (Shader){0}; }
  const char *inject = "\n#define POSTFX_LEAN 1\n#define POSTFX_NO_LUT 1\n#define POSTFX_NO_GAMUT 1\n";
  size_t prefixLen = (size_t)(nl - src);
  size_t injectLen = strlen(inject);
  size_t restLen = strlen(nl + 1);
  char *patched = (char *)malloc(prefixLen + injectLen + restLen + 2);
  if (!patched) { UnloadFileText(src); return (Shader){0}; }
  memcpy(patched, src, prefixLen);
  memcpy(patched + prefixLen, inject, injectLen);
  memcpy(patched + prefixLen + injectLen, nl + 1, restLen + 1);
  UnloadFileText(src);
  Shader sh = LoadShaderFromMemory(NULL, patched);
  free(patched);
  return sh;
}

// Uniform locations — composite
static int bloomEnabledLoc;
static int bloomIntensityLoc;
static int bloomVeilLoc;
static int bloomTexLoc;
static int bloomTexelLoc;
static int chromaticEnabledLoc;
static int chromaticStrengthLoc;
static int vignetteEnabledLoc;
static int vignetteRadiusLoc;
static int vignetteSoftnessLoc;
static float s_monochrome = 0.0f; // Thái Cực overlay — see PostFX_SetMonochrome

static int colorGradeEnabledLoc;
static int contrastLoc;
static int saturationLoc;
static int colorTintLoc;
static int shadowTintLoc;
static int highlightTintLoc;
static int tonemapEnabledLoc;
static int tonemapModeLoc = -1;
static PostFXTonemapMode s_tonemapMode = POSTFX_TONEMAP_ACES;
static float s_tonemapModeTuning = -1.0f;
static bool  s_fxaaUserEnabled = true;
static int exposureLoc;
static int exposureTexLoc;
static int autoExposureLoc;
static int highlightProtectionLoc;
static int gamutCompressionLoc;
static float s_autoExposure = 0.60f;
static int hueRestoreLoc;
static int shoulderViewLoc;
static int lutTexLoc;
static int lutEnabledLoc;
static int lutStrengthLoc;
static int lutParamsLoc;
static int lutSizeLoc;
static float s_lutStrengthOverride = 0.0f;
static float s_contrastOverride = 0.0f;
static float s_saturationOverride = 0.0f;
static PostFXMapProfile s_mapProfile = {0};

void PostFX_SetTonemapMode(PostFXTonemapMode mode) {
  if (mode < POSTFX_TONEMAP_ACES || mode > POSTFX_TONEMAP_ACES2) mode = POSTFX_TONEMAP_ACES;
  s_tonemapMode = mode;
}

void PostFX_SetFXAAEnabled(bool enabled) {
  s_fxaaUserEnabled = enabled;
}

bool PostFX_IsFXAAEnabled(void) {
  return s_fxaaUserEnabled;
}

void PostFX_SetSMAAEnabled(bool enabled) {
  SMAA_SetEnabled(enabled);
}

bool PostFX_IsSMAAEnabled(void) {
  return SMAA_IsEnabled();
}

PostFXTonemapMode PostFX_GetTonemapMode(void) {
  return s_tonemapMode;
}

void PostFX_SetMapProfile(PostFXMapProfile profile) {
  profile.highlightProtection = profile.enabled ? PostFX_Clamp(profile.highlightProtection, 0.0f, 1.0f) : 0.0f;
  profile.gamutCompression = profile.enabled ? PostFX_Clamp(profile.gamutCompression, 0.0f, 1.0f) : 0.0f;
  if (!profile.enabled || !isfinite(profile.gtaoRadius) || profile.gtaoRadius <= 0.0f)
    profile.gtaoRadius = 0.0f;
  s_mapProfile = profile;
  SceneTargets_SetHDRMetering(profile.highlightProtection > 0.0f);
}
void PostFX_ClearMapProfile(void) {
  PostFX_SetMapProfile((PostFXMapProfile){0});
  if (s_initialized) TAA_InvalidateHistory();
}

// Uniform locations — radial blur (E1a, lives in the composite shader)
static int radialBlurEnabledLoc;
static int radialBlurCenterLoc;
static int radialBlurStrengthLoc;
static int radialBlurFalloffLoc;

// Uniform locations — anamorphic streak (E1b, lives in the DOWNSAMPLE shader)
static int streakEnabledLoc;
static int streakStrengthLoc;
static int streakAngleLoc;

// ── Transient radial burst state (E1a) ──────────────────────────────────────
static Vector3 s_burstWorldPos;
static float s_burstStrength; // peak strength as requested
static float s_burstElapsed;
static float s_burstDuration; // 0 = no burst live
static Vector2 s_burstUV;     // projected screen UV, updated per frame
static float s_burstCurrent;  // decayed strength this frame

// Uniform locations — bright pass
static int brightThresholdLoc;
static int brightExposureLoc;
static int brightExposureTexLoc;
static int brightAutoExposureLoc;
static int brightHighlightProtectionLoc;
static int brightMaxEnergyLoc;
static int brightKneeLoc;
static int brightSourceTexelSizeLoc;
static int brightTargetTexelSizeLoc;
static float s_bloomMaxEnergy = 0.0f;
static float s_bloomIntensityOverride = 0.0f;
static float s_bloomThresholdOverride = 0.0f;
static float s_bloomKnee = 0.0f; // 0 = shader default
static float s_bloomVeil = 0.62f;
static float s_hueRestore = -1.0f; // negative = use map / engine default
static float s_shoulderView = 0.0f;
static float s_fxaa = 1.0f;
static float s_sharpen = -1.0f;
static float s_bloomScatterOverride = 0.0f;
static float s_bloomKaris = 1.0f; // 1 = firefly weighting on

// Uniform locations — dual-filter passes
static int dsTexSizeLoc;
static int dsKarisLoc;
static int usTexSizeLoc;
static int usScatterLoc;

#define BLOOM_SCATTER_DEFAULT 0.65f

static int s_targetWidth = 0;
static int s_targetHeight = 0;

extern bool rlvkSetFramebufferDiscardOnBegin(unsigned int fbId, bool discard) __attribute__((weak));
extern bool Environment_IsNightMode(void) __attribute__((weak));

static void PostFX_SetDiscard(RenderTexture2D target, bool discard)
{
  if (rlvkSetFramebufferDiscardOnBegin && target.id != 0)
    rlvkSetFramebufferDiscardOnBegin(target.id, discard);
}

static RenderTexture2D LoadRenderTextureWithFormat(int width, int height, int format)
{
  RenderTexture2D target = {0};
  if (width <= 0 || height <= 0) return target;
  target.id = rlLoadFramebuffer();
  if (!target.id) return target;
  target.texture.id = rlLoadTexture(NULL, width, height, format, 1);
  if (!target.texture.id) {
    rlUnloadFramebuffer(target.id);
    return (RenderTexture2D){0};
  }
  target.texture.width = width;
  target.texture.height = height;
  target.texture.format = format;
  target.texture.mipmaps = 1;
  rlEnableFramebuffer(target.id);
  rlFramebufferAttach(target.id, target.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0,
                      RL_ATTACHMENT_TEXTURE2D, 0);
  bool complete = rlFramebufferComplete(target.id);
  rlDisableFramebuffer();
  if (!complete) {
    UnloadRenderTexture(target);
    TraceLog(LOG_WARNING, "PostFX: incomplete target %dx%d (format %d)", width, height, format);
    return (RenderTexture2D){0};
  }
  SetTextureFilter(target.texture, TEXTURE_FILTER_BILINEAR);
  SetTextureWrap(target.texture, TEXTURE_WRAP_CLAMP);
  // Retain the backend's original priming convention for newly allocated images.
  PostFX_SetDiscard(target, true);
  BeginTextureMode(target);
  ClearBackground(BLACK);
  EndTextureMode();
  return target;
}

static int PostFX_ColorFormat(void)
{
  return s_hdrActive ? s_sceneFormat
                     : RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
}

/* All allocations occur outside the bloom/composite render pass. A failed
 * allocation is not retried every frame; a size/HDR change or reinit permits retry. */
static void PostFX_EnsureMainTarget(void)
{
  if (s_mainAttempted || s_targetWidth <= 0 || s_targetHeight <= 0) return;
  s_mainAttempted = true;
  mainRenderTex = LoadRenderTextureWithFormat(s_targetWidth, s_targetHeight, PostFX_ColorFormat());
  if (!PostFX_ValidTarget(mainRenderTex))
    TraceLog(LOG_WARNING, "PostFX: distortion copy unavailable; using scene source");
}

static void PostFX_EnsureLdrTarget(int width, int height)
{
  if (width < 8 || height < 8) return;
  if (s_ldrAttempted && s_ldrWidth == width && s_ldrHeight == height) return;
  if (ldrTex.id) {
    rlDrawRenderBatchActive();
    UnloadRenderTexture(ldrTex);
  }
  s_ldrAttempted = true;
  s_ldrWidth = width;
  s_ldrHeight = height;
  ldrTex = LoadRenderTextureWithFormat(width, height,
                                      RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  if (!PostFX_ValidTarget(ldrTex))
    TraceLog(LOG_WARNING, "PostFX: spatial AA target unavailable; using direct composite");
}

static int PostFX_CeilDiv(int value, int divisor)
{
  return value / divisor + (value % divisor != 0);
}

static void PostFX_EnsureBloomTargets(int requestedLevels)
{
  if (!s_bloomAttempted) {
    s_bloomAttempted = true;
    bloomTex = LoadRenderTextureWithFormat(PostFX_CeilDiv(s_targetWidth, 4),
                   PostFX_CeilDiv(s_targetHeight, 4), PostFX_ColorFormat());
    if (!PostFX_ValidTarget(bloomTex)) {
      TraceLog(LOG_WARNING, "PostFX: bloom target unavailable; disabling bloom");
      return;
    }
  }
  if (!PostFX_ValidTarget(bloomTex) || s_bloomGrowthFailed) return;
  while (s_dfLevels < requestedLevels && s_dfLevels < DUAL_FILTER_LEVELS) {
    Texture2D parent = s_dfLevels ? dfTex[s_dfLevels - 1].texture : bloomTex.texture;
    int w = PostFX_CeilDiv(parent.width, 2), h = PostFX_CeilDiv(parent.height, 2);
    if (w < 4 || h < 4) { s_bloomGrowthFailed = true; break; }
    RenderTexture2D level = LoadRenderTextureWithFormat(w, h, PostFX_ColorFormat());
    if (!PostFX_ValidTarget(level)) {
      s_bloomGrowthFailed = true;
      TraceLog(LOG_WARNING, "PostFX: bloom pyramid truncated at %d levels", s_dfLevels + 1);
      break;
    }
    dfTex[s_dfLevels++] = level;
  }
}

static void PostFX_DestroySizedTargets(void)
{
  rlDrawRenderBatchActive();
  if (mainRenderTex.id) UnloadRenderTexture(mainRenderTex);
  if (bloomTex.id) UnloadRenderTexture(bloomTex);
  if (ldrTex.id) UnloadRenderTexture(ldrTex);
  mainRenderTex = (RenderTexture2D){0};
  bloomTex = (RenderTexture2D){0};
  ldrTex = (RenderTexture2D){0};
  for (int i = 0; i < s_dfLevels; i++) UnloadRenderTexture(dfTex[i]);
  memset(dfTex, 0, sizeof(dfTex));
  s_dfLevels = 0;
  s_mainAttempted = s_ldrAttempted = s_bloomAttempted = s_bloomGrowthFailed = false;
  s_mainReady = false;
  s_directSource = (Texture2D){0};
}

static void PostFX_CreateSizedTargets(int width, int height)
{
  // Targets are lazy: neither TAA-only frames nor bloom-off frames allocate
  // unused full-screen copies or bloom images.
  s_hdrActive = SceneTargets_IsHDR();
  s_sceneFormat = SceneTargets_GetColorFormat();
  s_targetWidth = width;
  s_targetHeight = height;
}

int PostFX_GetWidth(void) { return s_targetWidth; }
int PostFX_GetHeight(void) { return s_targetHeight; }

void PostFX_Resize(int width, int height)
{
  if (!s_initialized || s_mainInProgress || width < 8 || height < 8)
    return;
  if (width == s_targetWidth && height == s_targetHeight && s_sceneFormat == SceneTargets_GetColorFormat())
    return;
  PostFX_DestroySizedTargets();
  PostFX_CreateSizedTargets(width, height);
  // TAA_NextFrame may already have committed this resize and applied jitter.
  TAA_Resize(width, height);
  SMAA_Resize(width, height);
  GTAO_Resize(width, height);
  TraceLog(LOG_INFO, "PostFX: chain resized to %dx%d", width, height);
}

void PostFX_Init(int width, int height)
{
  if (width < 8 || height < 8) {
    TraceLog(LOG_WARNING, "PostFX: invalid initialization size %dx%d", width, height);
    return;
  }
  if (s_initialized) PostFX_Unload();

  PostFX_CreateSizedTargets(width, height);
  TAA_Init(width, height);
  SMAA_Init(width, height);
  GTAO_Init(width, height);
  TraceLog(LOG_INFO, "PostFX: %s pipeline (format %d)", s_hdrActive ? "HDR float" : "LDR", s_sceneFormat);
  const char *tmEnv = getenv("WUXING_TONEMAP_MODE");
  s_envTonemap = -1;
  if (tmEnv && *tmEnv) {
    char *end = NULL;
    long mode = strtol(tmEnv, &end, 10);
    s_envTonemap = (*end == 0 && mode >= 0 && mode <= 2) ? (int)mode : 0;
  }

  brightShader = LoadShader(0, "post_process/shaders/bloom_bright.fs");
  dsShader = LoadShader(0, "post_process/shaders/bloom_downsample.fs");
  usShader = LoadShader(0, "post_process/shaders/bloom_upsample.fs");
  compositeShader = LoadShader(0, "post_process/shaders/post_process.fs");
  compositeLeanShader = PostFX_LoadLeanCompositeShader();
  PostFX_QueryCompositeLocs(compositeShader, &s_compFullLocs);
  if (PostFX_ValidShader(compositeLeanShader))
    PostFX_QueryCompositeLocs(compositeLeanShader, &s_compLeanLocs);

  brightThresholdLoc = PostFX_UniformLocation(brightShader, "u_threshold");
  brightExposureLoc = PostFX_UniformLocation(brightShader, "u_exposure");
  brightExposureTexLoc = PostFX_UniformLocation(brightShader, "u_exposureTex");
  brightAutoExposureLoc = PostFX_UniformLocation(brightShader, "u_autoExposure");
  brightHighlightProtectionLoc = PostFX_UniformLocation(brightShader, "u_highlightProtection");
  brightMaxEnergyLoc = PostFX_UniformLocation(brightShader, "u_maxEnergy");
  brightKneeLoc = PostFX_UniformLocation(brightShader, "u_knee");
  brightSourceTexelSizeLoc = PostFX_UniformLocation(brightShader, "u_sourceTexelSize");
  brightTargetTexelSizeLoc = PostFX_UniformLocation(brightShader, "u_brightTexelSize");
  dsTexSizeLoc = PostFX_UniformLocation(dsShader, "u_texelSize");
  dsKarisLoc = PostFX_UniformLocation(dsShader, "u_karis");
  usTexSizeLoc = PostFX_UniformLocation(usShader, "u_texelSize");
  usScatterLoc = PostFX_UniformLocation(usShader, "u_scatter");

  bloomEnabledLoc = PostFX_UniformLocation(compositeShader, "u_bloomEnabled");
  bloomIntensityLoc = PostFX_UniformLocation(compositeShader, "u_bloomIntensity");
  bloomVeilLoc = PostFX_UniformLocation(compositeShader, "u_bloomVeil");
  bloomTexLoc = PostFX_UniformLocation(compositeShader, "u_bloomTex");
  bloomTexelLoc = PostFX_UniformLocation(compositeShader, "u_bloomTexel");
  chromaticEnabledLoc = PostFX_UniformLocation(compositeShader, "u_chromaticEnabled");
  chromaticStrengthLoc = PostFX_UniformLocation(compositeShader, "u_chromaticStrength");
  vignetteEnabledLoc = PostFX_UniformLocation(compositeShader, "u_vignetteEnabled");
  vignetteRadiusLoc = PostFX_UniformLocation(compositeShader, "u_vignetteRadius");
  vignetteSoftnessLoc = PostFX_UniformLocation(compositeShader, "u_vignetteSoftness");
  colorGradeEnabledLoc = PostFX_UniformLocation(compositeShader, "u_colorGradeEnabled");
  contrastLoc = PostFX_UniformLocation(compositeShader, "u_contrast");
  saturationLoc = PostFX_UniformLocation(compositeShader, "u_saturation");
  colorTintLoc = PostFX_UniformLocation(compositeShader, "u_colorTint");
  shadowTintLoc = PostFX_UniformLocation(compositeShader, "u_shadowTint");
  highlightTintLoc = PostFX_UniformLocation(compositeShader, "u_highlightTint");
  tonemapEnabledLoc = PostFX_UniformLocation(compositeShader, "u_tonemapEnabled");
  tonemapModeLoc = PostFX_UniformLocation(compositeShader, "u_tonemapMode");
  exposureLoc = PostFX_UniformLocation(compositeShader, "u_exposure");
  static bool s_tmReg = false;
  if (!s_tmReg) {
    s_tmReg = true;
    Tuning_RegisterFloat("postfx_tonemap_mode", &s_tonemapModeTuning, -1.0f);
  }
  exposureTexLoc = PostFX_UniformLocation(compositeShader, "u_exposureTex");
  autoExposureLoc = PostFX_UniformLocation(compositeShader, "u_autoExposure");
  highlightProtectionLoc = PostFX_UniformLocation(compositeShader, "u_highlightProtection");
  gamutCompressionLoc = PostFX_UniformLocation(compositeShader, "u_gamutCompression");
  hueRestoreLoc = PostFX_UniformLocation(compositeShader, "u_hueRestore");
  shoulderViewLoc = PostFX_UniformLocation(compositeShader, "u_shoulderView");
  lutTexLoc = PostFX_UniformLocation(compositeShader, "u_lutTex");
  lutEnabledLoc = PostFX_UniformLocation(compositeShader, "u_lutEnabled");
  lutStrengthLoc = PostFX_UniformLocation(compositeShader, "u_lutStrength");
  lutParamsLoc = PostFX_UniformLocation(compositeShader, "u_lutParams");
  lutSizeLoc = PostFX_UniformLocation(compositeShader, "u_lutSize");
  ColorGradeLut_Init();

  fxaaShader = LoadShader(0, "post_process/shaders/fxaa.fs");
  fxaaTexelLoc = PostFX_UniformLocation(fxaaShader, "u_texel");
  fxaaSharpenLoc = PostFX_UniformLocation(fxaaShader, "u_sharpen");
  sceneTexelLoc = PostFX_UniformLocation(compositeShader, "u_sceneTexel");
  rcasSharpnessLoc = PostFX_UniformLocation(compositeShader, "u_rcasSharpness");
  gtaoTexLoc = PostFX_UniformLocation(compositeShader, "u_gtaoTex");
  gtaoEnabledLoc = PostFX_UniformLocation(compositeShader, "u_gtaoEnabled");
  gtaoStrengthLoc = PostFX_UniformLocation(compositeShader, "u_gtaoStrength");
  gtaoTintLoc = PostFX_UniformLocation(compositeShader, "u_gtaoTint");
  writeLumaAlphaLoc = PostFX_UniformLocation(compositeShader, "u_writeLumaAlpha");
  gfxDebugViewLoc = PostFX_UniformLocation(compositeShader, "u_gfxDebugView");
  radialBlurEnabledLoc = PostFX_UniformLocation(compositeShader, "u_radialBlurEnabled");
  radialBlurCenterLoc = PostFX_UniformLocation(compositeShader, "u_radialBlurCenter");
  radialBlurStrengthLoc = PostFX_UniformLocation(compositeShader, "u_radialBlurStrength");
  radialBlurFalloffLoc = PostFX_UniformLocation(compositeShader, "u_radialBlurFalloff");
  streakEnabledLoc = PostFX_UniformLocation(dsShader, "u_streakEnabled");
  streakStrengthLoc = PostFX_UniformLocation(dsShader, "u_streakStrength");
  streakAngleLoc = PostFX_UniformLocation(dsShader, "u_streakAngle");
  s_initialized = true;
  if (!PostFX_ValidShader(compositeShader))
    TraceLog(LOG_WARNING, "PostFX: composite shader unavailable; raw scene fallback");
  if (!PostFX_ValidShader(brightShader))
    TraceLog(LOG_WARNING, "PostFX: bright shader unavailable; bloom disabled");
}

bool PostFX_IsHDR(void) { return s_hdrActive; }

void PostFX_Unload(void)
{
  if (!s_initialized) return;
  if (s_mainInProgress) PostFX_End();
  PostFX_DestroySizedTargets();
  // raylib may return its default shader on compile failure: never unload it.
  if (PostFX_ValidShader(fxaaShader)) UnloadShader(fxaaShader);
  if (PostFX_ValidShader(brightShader)) UnloadShader(brightShader);
  if (PostFX_ValidShader(dsShader)) UnloadShader(dsShader);
  if (PostFX_ValidShader(usShader)) UnloadShader(usShader);
  if (PostFX_ValidShader(compositeShader)) UnloadShader(compositeShader);
  if (PostFX_ValidShader(compositeLeanShader)) UnloadShader(compositeLeanShader);
  fxaaShader = brightShader = dsShader = usShader = compositeShader = compositeLeanShader = (Shader){0};
  ColorGradeLut_Unload();
  TAA_Shutdown();
  SMAA_Shutdown();
  GTAO_Shutdown();
  s_initialized = false;
  s_targetWidth = s_targetHeight = 0;
  s_hdrActive = false;
  s_taaCamera = (Camera3D){0};
  s_burstDuration = s_burstElapsed = s_burstCurrent = s_burstStrength = 0.0f;
  s_monochrome = 0.0f;
  PostFX_ClearMapProfile();
}

void PostFX_Begin(void)
{
  if (!s_initialized || s_mainInProgress) return;
  if (s_sceneFormat != SceneTargets_GetColorFormat())
    PostFX_Resize(s_targetWidth, s_targetHeight);
  s_mainReady = false;
  s_directSource = (Texture2D){0};
  PostFX_EnsureMainTarget();
  if (!PostFX_ValidTarget(mainRenderTex)) return;
  PostFX_SetDiscard(mainRenderTex, true);
  BeginTextureMode(mainRenderTex);
  s_mainInProgress = true;
}

void PostFX_End(void)
{
  if (!s_mainInProgress) return;
  EndTextureMode();
  s_mainInProgress = false;
  s_mainReady = true;
}

static void DualFilterPass(Shader sh, int texSizeLoc, Texture2D src,
                           int srcW, int srcH, int dstW, int dstH,
                           const PostFXConfig *streakCfg, float karis,
                           float mixAlpha)
{
  BeginShaderMode(sh);

  if (karis >= 0.0f && streakEnabledLoc >= 0)
  {
    // All downsample levels share one shader; explicitly reset on deeper levels.
    float on = (float)(streakCfg != NULL && streakCfg->bloomStreakEnabled);
    PostFX_SetUniform(sh, streakEnabledLoc, &on, SHADER_UNIFORM_FLOAT);
    if (on > 0.5f)
    {
      float str = streakCfg->bloomStreakStrength;
      float ang = PostFX_Finite(streakCfg->bloomStreakAngle, 0.0f);
      if (str < 0.0f)
        str = 0.0f;
      else if (str > 1.0f)
        str = 1.0f;
      PostFX_SetUniform(sh, streakStrengthLoc, &str, SHADER_UNIFORM_FLOAT);
      PostFX_SetUniform(sh, streakAngleLoc, &ang, SHADER_UNIFORM_FLOAT);
    }
  }
  if (karis >= 0.0f && dsKarisLoc >= 0)
    PostFX_SetUniform(sh, dsKarisLoc, &karis, SHADER_UNIFORM_FLOAT);

  Vector2 ts = {1.0f / (float)srcW, 1.0f / (float)srcH};
  PostFX_SetUniform(sh, texSizeLoc, &ts, SHADER_UNIFORM_VEC2);

  // [FIX VISUAL]: Truyền -(float)srcH để đồng nhất chiều dọc UV giữa mọi tầng FBO
  // của tháp Bloom, tránh lỗi các tầng lẻ bị lật ngược đỉnh-đáy khi blend upsample.
  Rectangle srcRect = {0, 0, (float)srcW, -(float)srcH};
  Rectangle dstRect = {0, 0, (float)dstW, (float)dstH};

  if (mixAlpha > 0.0f)
  {
    if (mixAlpha > 1.0f)
      mixAlpha = 1.0f;
    if (usScatterLoc >= 0)
      PostFX_SetUniform(sh, usScatterLoc, &mixAlpha, SHADER_UNIFORM_FLOAT);
    BeginBlendMode(BLEND_ALPHA);
    DrawTexturePro(src, srcRect, dstRect, (Vector2){0, 0}, 0.0f, WHITE);
    rlDrawRenderBatchActive(); // submit before changing blend state
    EndBlendMode();
  }
  else
  {
    rlDisableColorBlend();
    DrawTexturePro(src, srcRect, dstRect, (Vector2){0, 0}, 0.0f, WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
  }

  EndShaderMode();
}

void PostFX_RadialBurst(Vector3 worldPos, float strength, float duration)
{
  if (!PostFX_Finite3(worldPos) || !isfinite(strength) || !isfinite(duration) ||
      strength <= 0.0f || duration <= 0.0f)
    return;

  if (s_burstDuration > 0.0f && s_burstCurrent > strength)
    return;

  s_burstWorldPos = worldPos;
  s_burstStrength = strength;
  s_burstDuration = duration;
  s_burstElapsed = 0.0f;
  s_burstCurrent = strength;
  s_burstUV = (Vector2){0.5f, 0.5f};
}

void PostFX_UpdateTransient(Camera3D cam, float dt)
{
  if (s_burstDuration <= 0.0f)
    return;

  s_burstElapsed += fmaxf(0.0f, PostFX_Finite(dt, 0.0f));
  if (s_burstElapsed >= s_burstDuration)
  {
    s_burstDuration = 0.0f;
    s_burstCurrent = 0.0f;
    return;
  }

  // Kiểm tra điểm nổ có nằm phía trước mặt phẳng camera không để tránh lỗi lật tâm
  // khi chia phối cảnh w < 0 trong GetWorldToScreen.
  Vector3 camFwd = {
      cam.target.x - cam.position.x,
      cam.target.y - cam.position.y,
      cam.target.z - cam.position.z};
  Vector3 toBurst = {
      s_burstWorldPos.x - cam.position.x,
      s_burstWorldPos.y - cam.position.y,
      s_burstWorldPos.z - cam.position.z};
  float fwdDot = camFwd.x * toBurst.x + camFwd.y * toBurst.y + camFwd.z * toBurst.z;
  float fwdLenSq = camFwd.x*camFwd.x + camFwd.y*camFwd.y + camFwd.z*camFwd.z;
  if (!isfinite(fwdDot) || !isfinite(fwdLenSq) || fwdLenSq <= 1e-12f ||
      fwdDot <= 0.01f * sqrtf(fwdLenSq))
  {
    s_burstCurrent = 0.0f;
    return;
  }

  float k = 1.0f - (s_burstElapsed / s_burstDuration);
  float baseStrength = s_burstStrength * k * k;

  Vector2 sp = GetWorldToScreen(s_burstWorldPos, cam);
  if (!isfinite(sp.x) || !isfinite(sp.y)) { s_burstCurrent = 0.0f; return; }
  float sw = (float)GetScreenWidth();
  float sh_ = (float)GetScreenHeight();
  float ux = (sw > 0.0f) ? (sp.x / sw) : 0.5f;
  float uy = (sh_ > 0.0f) ? (1.0f - sp.y / sh_) : 0.5f;

  // Giảm dần cường độ khi tâm nổ trôi ra ngoài biên màn hình và kẹp UV an toàn
  float dx = (ux < 0.0f) ? -ux : ((ux > 1.0f) ? (ux - 1.0f) : 0.0f);
  float dy = (uy < 0.0f) ? -uy : ((uy > 1.0f) ? (uy - 1.0f) : 0.0f);
  float offDist = hypotf(dx, dy);
  float edgeFade = 1.0f - fminf(1.0f, offDist * 2.0f);

  s_burstUV.x = fmaxf(-0.25f, fminf(1.25f, ux));
  s_burstUV.y = fmaxf(-0.25f, fminf(1.25f, uy));
  s_burstCurrent = baseStrength * edgeFade;
}

bool PostFX_HasTransient(void)
{
  return s_burstDuration > 0.0f && s_burstCurrent > 0.0f;
}

void PostFX_ApplyTransient(PostFXConfig *config)
{
  if (config == NULL || !PostFX_HasTransient())
    return;
  config->radialBlurEnabled = true;
  config->radialBlurCenter = s_burstUV;
  config->radialBlurStrength = s_burstCurrent;
  if (config->radialBlurFalloff <= 0.0f)
    config->radialBlurFalloff = 0.45f;
}

static float s_tuneStreak = 0.0f;
static float s_tuneStreakAngle = 0.0f;
static float s_tuneRadial = 0.0f;
static float s_tuneBloom = -1.0f;
static bool s_tuneReg = false;

static void PostFX_ApplyTuning(PostFXConfig *c)
{
  if (!s_tuneReg)
  {
    s_tuneReg = true;
    Tuning_RegisterFloat("postfx_streak", &s_tuneStreak, 0.0f);
    Tuning_RegisterFloat("postfx_streak_angle", &s_tuneStreakAngle, 0.0f);
    Tuning_RegisterFloat("postfx_radial", &s_tuneRadial, 0.0f);
    Tuning_RegisterFloat("postfx_bloom", &s_tuneBloom, -1.0f);
  }
  c->bloomEnabled = PostFX_ApplyBloomOverrideValue(c->bloomEnabled, s_tuneBloom);
  if (s_tuneStreak > 0.0f)
  {
    c->bloomStreakEnabled = true;
    c->bloomStreakStrength = s_tuneStreak;
    c->bloomStreakAngle = s_tuneStreakAngle;
  }
  if (s_tuneRadial > 0.0f)
  {
    c->radialBlurEnabled = true;
    c->radialBlurStrength = s_tuneRadial;
    if (c->radialBlurCenter.x == 0.0f && c->radialBlurCenter.y == 0.0f)
      c->radialBlurCenter = (Vector2){0.5f, 0.5f};
    if (c->radialBlurFalloff <= 0.0f)
      c->radialBlurFalloff = 0.45f;
  }
}

static void PostFX_ApplyQualityTier(PostFXConfig *c)
{
  GfxQuality q = GfxQuality_Get();

  bool allowStreak = (q >= GFX_MED);
  bool allowRadial = (q >= GFX_HIGH);

  bool cutStreak = c->bloomStreakEnabled && !allowStreak;
  bool cutRadial = c->radialBlurEnabled && !allowRadial;

  if (!allowStreak)
    c->bloomStreakEnabled = false;
  if (!allowRadial)
    c->radialBlurEnabled = false;

  static int s_lastTier = -1;
  static int s_lastCut = -1;
  int cutBits = (cutStreak ? 1 : 0) | (cutRadial ? 2 : 0);
  if ((int)q != s_lastTier || cutBits != s_lastCut)
  {
    s_lastTier = (int)q;
    s_lastCut = cutBits;
    if (cutBits)
      TraceLog(LOG_INFO, "POSTFX tier %d: dropped%s%s (budget, not a bug — "
                         "raise GfxQuality to get them back)",
               (int)q, cutStreak ? " streak-bloom" : "",
               cutRadial ? " radial-blur" : "");
    else
      TraceLog(LOG_INFO, "POSTFX tier %d: streak %s, radial %s", (int)q,
               allowStreak ? "allowed" : "blocked",
               allowRadial ? "allowed" : "blocked");
  }
}

static int PostFX_GetRequestedBloomLevels(void)
{
  // 1 dual-filter level (1/4 bright -> 1/8 13-tap Karis ds -> 1/4 4-tap bilinear tent us)
  // saves 2 render passes + 2 Vulkan barriers while preserving wide glow + firefly suppression.
  return 1;
}

static float s_perfLog = 0.0f;
static bool s_perfReg = false;

static void PostFX_PerfSample(const PostFXConfig *c, int width, int height, int activeLevels)
{
  if (!s_perfReg)
  {
    s_perfReg = true;
    Tuning_RegisterFloat("postfx_perf_log", &s_perfLog, 0.0f);
  }
  if (s_perfLog < 0.5f)
    return;

  static double s_accum = 0.0;
  static int s_frames = 0;
  static double s_last = 0.0;

  double now = GetTime();
  if (s_last == 0.0)
    s_last = now;
  s_accum += (double)GetFrameTime();
  s_frames++;
  if (now - s_last < 1.0 || s_frames == 0)
    return;

  float avgMs = (float)(s_accum / (double)s_frames * 1000.0);
  TraceLog(LOG_INFO,
           "POSTFX perf: %.2f ms/frame avg over %d frames at %dx%d | tier=%d "
           "bloom=%d/%dlv streak=%d radial=%.2f tonemap=%d chroma=%d",
           avgMs, s_frames, width, height, (int)GfxQuality_Get(),
           c->bloomEnabled ? 1 : 0, c->bloomEnabled ? activeLevels + 1 : 0,
           (c->bloomEnabled && activeLevels > 0 && c->bloomStreakEnabled) ? 1 : 0,
           (c->radialBlurEnabled ? c->radialBlurStrength : 0.0f),
           c->tonemapEnabled ? 1 : 0, c->chromaticEnabled ? 1 : 0);

  s_accum = 0.0;
  s_frames = 0;
  s_last = now;
}

static void PostFX_BeginOrSwitchTarget(RenderTexture2D target, bool *inTextureMode, bool preserve)
{
  // Upsampling blends into the previous downsample image: LOAD, not DONT_CARE.
  // Flush the old pass before changing the next target's Vulkan load policy.
  if (*inTextureMode) rlDrawRenderBatchActive();
  PostFX_SetDiscard(target, !preserve);
  if (!*inTextureMode)
  {
    BeginTextureMode(target);
    *inTextureMode = true;
  }
  else
  {
    rlEnableFramebuffer(target.id);
    rlViewport(0, 0, target.texture.width, target.texture.height);
    rlMatrixMode(RL_PROJECTION);
    rlLoadIdentity();
    rlOrtho(0.0, (double)target.texture.width, (double)target.texture.height, 0.0, 0.0, 1.0);
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
  }
}

static bool PostFX_UsesGTAO(Camera3D view)
{
  const GfxDebugState *dbg = GfxDebug_Get();
  if (dbg->noGtao) return false;
  if (dbg->view != GFX_DEBUG_AO_BUFFER && GfxDebug_BypassPostGrading()) return false;
  const int tier = GfxQuality_Get();
  const bool authoredAO = s_mapProfile.enabled && s_mapProfile.gtaoStrength > 0.0f;
  return s_initialized && PostFX_ValidShader(compositeShader) &&
         (tier >= GFX_ULTRA || (tier >= GFX_HIGH && authoredAO) || GTAO_IsExplicitlyEnabled()) &&
         gtaoEnabledLoc >= 0 && gtaoTexLoc >= 0 &&
         !(s_mapProfile.enabled && s_mapProfile.gtaoStrength < 0.0f) &&
         view.projection == CAMERA_PERSPECTIVE &&
         view.fovy > 0.1f && view.fovy < 179.0f &&
         PostFX_Finite3(view.position) && PostFX_Finite3(view.target) &&
         PostFX_Finite3(view.up) && GTAO_IsEnabled();
}

void PostFX_Draw(const PostFXConfig *config)
{
  if (s_mainInProgress) PostFX_End();
  Texture2D direct = s_directSource;
  bool mainReady = s_mainReady;
  s_directSource = (Texture2D){0};
  s_mainReady = false;
  if (!s_initialized || config == NULL) return;

  PostFXConfig local = *config;
  if (s_mapProfile.enabled)
  {
    local.colorGradeEnabled = true;
    if (s_mapProfile.contrast > 0.0f)
      local.contrast = s_mapProfile.contrast;
    if (s_mapProfile.saturation > 0.0f)
      local.saturation = s_mapProfile.saturation;
    if (s_mapProfile.shadowTint.x + s_mapProfile.shadowTint.y + s_mapProfile.shadowTint.z > 0.0f)
      local.shadowTint = s_mapProfile.shadowTint;
    if (s_mapProfile.highlightTint.x + s_mapProfile.highlightTint.y + s_mapProfile.highlightTint.z > 0.0f)
      local.highlightTint = s_mapProfile.highlightTint;
    if (s_mapProfile.bloomIntensity > 0.0f)
      local.bloomIntensity = s_mapProfile.bloomIntensity;
    if (s_mapProfile.exposure > 0.0f)
      local.exposure = s_mapProfile.exposure;
    if (s_mapProfile.bloomThreshold > 0.0f)
      local.bloomThreshold = s_mapProfile.bloomThreshold;
    if (s_mapProfile.bloomScatter > 0.0f)
      local.bloomScatter = s_mapProfile.bloomScatter;
  }
  if (PostFX_HasTransient())
    PostFX_ApplyTransient(&local);
  PostFX_ApplyTuning(&local);
  PostFX_ApplyQualityTier(&local);
  if (Environment_IsNightMode && Environment_IsNightMode())
  {
    local.exposure = (local.exposure > 0.0f ? local.exposure : 1.0f) * 0.94f;
    local.saturation = (local.saturation > 0.0f ? local.saturation : 1.0f) * 0.88f;
    const Vector3 neutral = {1.0f, 1.0f, 1.0f};
    local.shadowTint = PostFX_Tint(local.shadowTint, neutral);
    local.highlightTint = PostFX_Tint(local.highlightTint, neutral);
    local.shadowTint.x *= 0.74f;
    local.shadowTint.y *= 0.84f;
    local.shadowTint.z *= 1.18f;
    local.highlightTint.x *= 0.86f;
    local.highlightTint.y *= 0.95f;
    local.highlightTint.z *= 1.16f;
  }

  static bool s_tunablesReg = false;
  if (!s_tunablesReg)
  {
    Tuning_RegisterFloat("bloom_max_energy", &s_bloomMaxEnergy, 0.0f);
    Tuning_RegisterFloat("bloom_intensity", &s_bloomIntensityOverride, 0.0f);
    Tuning_RegisterFloat("bloom_threshold", &s_bloomThresholdOverride, 0.0f);
    Tuning_RegisterFloat("bloom_knee", &s_bloomKnee, 0.0f);
    Tuning_RegisterFloat("bloom_veil", &s_bloomVeil, 0.62f);
    Tuning_RegisterFloat("bloom_scatter", &s_bloomScatterOverride, 0.0f);
    Tuning_RegisterFloat("postfx_hue_restore", &s_hueRestore, -1.0f);
    Tuning_RegisterFloat("postfx_shoulder_view", &s_shoulderView, 0.0f);
    Tuning_RegisterFloat("postfx_fxaa", &s_fxaa, 1.0f);
    Tuning_RegisterFloat("postfx_sharpen", &s_sharpen, -1.0f);
    Tuning_RegisterFloat("postfx_auto_exposure", &s_autoExposure, 0.60f);
    Tuning_RegisterFloat("bloom_karis", &s_bloomKaris, 1.0f);
    Tuning_RegisterFloat("lut_strength", &s_lutStrengthOverride, 0.0f);
    Tuning_RegisterFloat("postfx_contrast", &s_contrastOverride, 0.0f);
    Tuning_RegisterFloat("postfx_saturation", &s_saturationOverride, 0.0f);
    s_tunablesReg = true;
  }
  local.contrast = PostFX_Finite(local.contrast, 1.0f);
  local.saturation = fmaxf(0.0f, PostFX_Finite(local.saturation, 1.0f));
  local.chromaticStrength = fmaxf(0.0f, PostFX_Finite(local.chromaticStrength, 0.0f));
  local.vignetteRadius = PostFX_Clamp(PostFX_Finite(local.vignetteRadius, 1.0f), 0.0f, 1.5f);
  local.vignetteSoftness = PostFX_Clamp(PostFX_Finite(local.vignetteSoftness, 0.2f), 0.0001f, 1.0f);
  local.radialBlurStrength = fmaxf(0.0f, PostFX_Finite(local.radialBlurStrength, 0.0f));
  local.radialBlurFalloff = PostFX_Finite(local.radialBlurFalloff, 0.45f);
  local.radialBlurCenter.x = PostFX_Finite(local.radialBlurCenter.x, 0.5f);
  local.radialBlurCenter.y = PostFX_Finite(local.radialBlurCenter.y, 0.5f);
  local.bloomStreakStrength = PostFX_Clamp(local.bloomStreakStrength, 0.0f, 1.0f);
  local.bloomStreakEnabled = local.bloomStreakEnabled && local.bloomStreakStrength > 0.0f;
  local.chromaticEnabled = local.chromaticEnabled && local.chromaticStrength > 0.0f;
  const Vector3 neutralTint = {1.0f, 1.0f, 1.0f};
  local.colorTint = PostFX_Tint(local.colorTint, neutralTint);
  local.shadowTint = PostFX_Tint(local.shadowTint, neutralTint);
  local.highlightTint = PostFX_Tint(local.highlightTint, neutralTint);
  const GfxDebugState *dbg = GfxDebug_Get();
  const bool dbgBypass = GfxDebug_BypassPostGrading();
  const bool dbgRawGtao = (dbg->view == GFX_DEBUG_AO_BUFFER);
  if (dbgBypass || dbg->noGrade) {
    local.colorGradeEnabled = false;
    local.lutEnabled = false;
    local.vignetteEnabled = false;
  }
  if (dbgBypass || dbg->noTonemap) {
    local.tonemapEnabled = false;
  }
  if (dbgBypass) {
    local.bloomEnabled = false;
    local.chromaticEnabled = false;
    local.radialBlurEnabled = false;
  }
  config = &local;

  Texture2D srcTex = PostFX_ValidTexture(direct) ? direct :
                    (mainReady ? mainRenderTex.texture : SceneTargets_GetSceneTexture());
  if (!PostFX_ValidTexture(srcTex)) srcTex = SceneTargets_GetSceneTexture();
  if (!PostFX_ValidTexture(srcTex)) return;

  int width = srcTex.width, height = srcTex.height;
  // Never destroy a texture that is about to be sampled by this frame.
  if (width != s_targetWidth || height != s_targetHeight || s_sceneFormat != SceneTargets_GetColorFormat()) {
    if (srcTex.id != mainRenderTex.texture.id && srcTex.id != ldrTex.texture.id &&
        srcTex.id != bloomTex.texture.id) {
      bool owned = false;
      for (int i = 0; i < s_dfLevels; ++i) owned |= srcTex.id == dfTex[i].texture.id;
      if (!owned) PostFX_Resize(width, height);
    }
  }
  const bool sizeMatches = width == s_targetWidth && height == s_targetHeight;
  if (!PostFX_ValidShader(compositeShader) || !sizeMatches) {
    TAA_InvalidateHistory();
    rlDisableColorBlend();
    DrawTexturePro(srcTex, (Rectangle){0,0,(float)width,-(float)height},
                   (Rectangle){0,0,(float)GetRenderWidth(),(float)GetRenderHeight()},
                   (Vector2){0,0}, 0.0f, WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    return;
  }

  // Scene depth, velocity, GTAO and the bloom pyramid stay on the render grid.
  // Color texels and any spatial AA must instead follow the TAA output grid.
  const int sceneW = width, sceneH = height;
  Texture2D resolved = TAA_Resolve(srcTex);
  POSTFX_PASS_MARK("post_taa");
  bool taaActive = PostFX_ValidTexture(resolved) && resolved.id != srcTex.id &&
                   resolved.width >= sceneW && resolved.height >= sceneH;
  if (taaActive) {
    srcTex = resolved;
    width = resolved.width;
    height = resolved.height;
  } else if (!PostFX_ValidTexture(resolved) || resolved.id != srcTex.id) {
    TAA_InvalidateHistory();
  }
  /* Only suppress FXAA and enable RCAS once >= 2 consecutive frames have blended,
     eliminating the 1st-frame settle pop on a raw jittered seed frame. */
  bool taaSettled = taaActive && TAA_HasValidHistory();

  Texture2D gtaoTex = {0};
  // Use the projection that wrote this snapshot when the scene published one.
  // When Forward+ already applied GTAO exclusively to ambient/IBL (ambient-only mode),
  // skip the legacy post-process HDR multiply so direct sunlight & emissives stay un-darkened!
  SceneDepthCamera snapshot;
  Camera3D aoCamera = SceneTargets_GetCurrentDepthCamera(&snapshot) ? snapshot.camera : s_taaCamera;
  if (dbgRawGtao && GTAO_IsAmbientOnlyMode() && !dbg->noGtao) {
    gtaoTex = GTAO_GetCurrentTexture();
  } else if (!GTAO_IsAmbientOnlyMode() && PostFX_UsesGTAO(aoCamera)) {
    Texture2D depth = SceneTargets_GetCurrentDepthTexture();
    /* SceneTargets stores linear view-Z at ceil(scene resolution / 2) or full-res. */
    bool validDepthSize = PostFX_ValidTexture(depth) &&
                          ((depth.width == sceneW / 2 + sceneW % 2 && depth.height == sceneH / 2 + sceneH % 2) ||
                           (depth.width == sceneW && depth.height == sceneH));
    if (validDepthSize) {
      Texture2D gbNorm = SceneTargets_GetGBufferNormalRM();
      gtaoTex = GTAO_RenderEx(depth, gbNorm, aoCamera, s_mapProfile.gtaoRadius);
    }
  }
  POSTFX_PASS_MARK("post_gtao");

  // Allocate lazy targets BEFORE opening any fullscreen pass; allocation/priming
  // changes the active framebuffer and raylib's viewport/matrix state.
  // SMAA 1x (morphological edge-only AA) takes precedence when enabled and TAA is not settled.
  // Skip FXAA + ldrTex write/read once TAA has settled (>= 2 frames), letting composite
  // RCAS restore crispness with zero double-AA blur.
  const bool wantSmaa = SMAA_IsEnabled() && !taaSettled && !dbgBypass && !dbgRawGtao;
  const bool wantFxaa = !wantSmaa && s_fxaaUserEnabled && s_fxaa > 0.5f && !taaSettled && !dbgBypass && !dbgRawGtao && PostFX_ValidShader(fxaaShader);
  if (wantSmaa || wantFxaa) PostFX_EnsureLdrTarget(width, height);
  const bool useSmaa = wantSmaa && PostFX_ValidTarget(ldrTex) && srcTex.id != ldrTex.texture.id;
  const bool useFxaa = wantFxaa && PostFX_ValidTarget(ldrTex) && srcTex.id != ldrTex.texture.id;
  const bool useLdrPass = useSmaa || useFxaa;
  const float bloomI = fmaxf(0.0f, PostFX_Finite(s_bloomIntensityOverride > 0.0f ?
                                              s_bloomIntensityOverride : local.bloomIntensity, 0.0f));
  const bool wantBloom = !dbgRawGtao && local.bloomEnabled && bloomI > 0.0001f &&
                         PostFX_ValidShader(brightShader) && bloomTexLoc >= 0 && bloomEnabledLoc >= 0;
  float scatter = PostFX_Clamp(s_bloomScatterOverride > 0.0f ? s_bloomScatterOverride :
                     (local.bloomScatter > 0.0f ? local.bloomScatter : BLOOM_SCATTER_DEFAULT), 0.0f, 1.0f);
  int requestedLevels = (wantBloom && scatter > 0.0f && PostFX_ValidShader(dsShader) &&
                         PostFX_ValidShader(usShader) && usScatterLoc >= 0) ?
                         PostFX_GetRequestedBloomLevels() : 0;
  if (wantBloom) PostFX_EnsureBloomTargets(requestedLevels);
  local.bloomEnabled = wantBloom && PostFX_ValidTarget(bloomTex) && srcTex.id != bloomTex.texture.id;
  int activeLevels = local.bloomEnabled ? (s_dfLevels < requestedLevels ? s_dfLevels : requestedLevels) : 0;
  for (int i = 0; i < activeLevels; ++i) {
    if (srcTex.id == dfTex[i].texture.id) { activeLevels = 0; break; }
  }
  bool inTextureMode = false;

  // AAA Phase 7 — Optional Bokeh DoF & Depth-Aware Motion Blur (before bloom & tone mapping)
  const bool allowLens = !dbgBypass && !dbgRawGtao;
  const bool useDof = allowLens && DoF_IsEnabled();
  const bool useMotion = allowLens && MotionBlur_IsEnabled();
  if (useDof || useMotion) {
    Texture2D curDepth = SceneTargets_GetCurrentDepthTexture();
    if (useDof && PostFX_ValidTexture(curDepth)) {
      srcTex = DoF_Apply(srcTex, curDepth);
    }
    if (useMotion && PostFX_ValidTexture(curDepth)) {
      Texture2D velTex = SceneTargets_GetGBufferVelocity();
      if (PostFX_ValidTexture(velTex)) {
        srcTex = MotionBlur_Apply(srcTex, velTex, curDepth);
      }
    }
  }

  // Keep sampler bindings valid in both GL's batch-local slots and Vulkan's
  // descriptors, even when optional passes are disabled or assets are missing.
  Texture2D exposureTex = {0};
  if (s_autoExposure > 0.001f) {
    if (ExposureHistogram_IsReady()) exposureTex = ExposureHistogram_GetExposureTexture();
    if (!PostFX_ValidTexture(exposureTex)) exposureTex = SceneTargets_GetExposureTexture();
  }
  float effectiveAuto = PostFX_ValidTexture(exposureTex) ? PostFX_Clamp(s_autoExposure, 0.0f, 1.0f) : 0.0f;
  if (!PostFX_ValidTexture(exposureTex)) exposureTex = srcTex;
  float exposureVal = (local.exposure > 0.0f && isfinite(local.exposure)) ? local.exposure : 1.0f;

  if (local.bloomEnabled)
  {
    // PASS 1: Extract bright pixels → bloomTex (1/4)
    PostFX_BeginOrSwitchTarget(bloomTex, &inTextureMode, false);
    BeginShaderMode(brightShader);
    float threshold = (s_bloomThresholdOverride > 0.0f) ? s_bloomThresholdOverride
                                                        : local.bloomThreshold;
    threshold = fmaxf(0.0f, PostFX_Finite(threshold, 1.0f));
    PostFX_SetUniform(brightShader, brightThresholdLoc, &threshold,
                   SHADER_UNIFORM_FLOAT);
    PostFX_SetUniform(brightShader, brightExposureLoc, &exposureVal,
                   SHADER_UNIFORM_FLOAT);
    float brightAuto = brightAutoExposureLoc >= 0 && brightExposureTexLoc >= 0 && exposureTex.id != bloomTex.texture.id ? effectiveAuto : 0.0f;
    PostFX_SetUniform(brightShader, brightAutoExposureLoc, &brightAuto, SHADER_UNIFORM_FLOAT);
    PostFX_SetUniform(brightShader, brightHighlightProtectionLoc, &s_mapProfile.highlightProtection, SHADER_UNIFORM_FLOAT);
    PostFX_BindSampler(brightShader, brightExposureTexLoc, brightAuto > 0.0f ? exposureTex : srcTex);
    float maxEnergy = fmaxf(0.0f, PostFX_Finite(s_bloomMaxEnergy, 0.0f));
    PostFX_SetUniform(brightShader, brightMaxEnergyLoc, &maxEnergy, SHADER_UNIFORM_FLOAT);
    float kneeVal = s_bloomKnee > 0.0f ? s_bloomKnee :
                   (s_mapProfile.enabled && s_mapProfile.bloomKnee > 0.0f ? s_mapProfile.bloomKnee : 0.0f);
    kneeVal = fmaxf(0.0f, PostFX_Finite(kneeVal, 0.0f));
    PostFX_SetUniform(brightShader, brightKneeLoc, &kneeVal, SHADER_UNIFORM_FLOAT);

    Vector2 brightTexelSize = {1.0f / (float)bloomTex.texture.width, 1.0f / (float)bloomTex.texture.height};
    PostFX_SetUniform(brightShader, brightTargetTexelSizeLoc, &brightTexelSize, SHADER_UNIFORM_VEC2);
    Vector2 sourceTexelSize = {1.0f / (float)width, 1.0f / (float)height};
    PostFX_SetUniform(brightShader, brightSourceTexelSizeLoc, &sourceTexelSize,
                   SHADER_UNIFORM_VEC2);

    rlDisableColorBlend();
    DrawTexturePro(srcTex,
                   (Rectangle){0, 0, (float)width, -(float)height},
                   (Rectangle){0, 0, (float)bloomTex.texture.width,
                               (float)bloomTex.texture.height},
                   (Vector2){0, 0}, 0.0f, WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();

    EndShaderMode();

    // DOWNSAMPLE chain
    Texture2D prevTex = bloomTex.texture;
    int prevW = bloomTex.texture.width, prevH = bloomTex.texture.height;

    for (int i = 0; i < activeLevels; i++)
    {
      int dstW = dfTex[i].texture.width, dstH = dfTex[i].texture.height;
      float karis = (i == 0) ? PostFX_Clamp(s_bloomKaris, 0.0f, 1.0f) : 0.0f;
      PostFX_BeginOrSwitchTarget(dfTex[i], &inTextureMode, false);
      DualFilterPass(dsShader, dsTexSizeLoc, prevTex, prevW, prevH, dstW, dstH,
                     (i == 0) ? config : NULL, karis, -1.0f);
      prevTex = dfTex[i].texture;
      prevW = dstW;
      prevH = dstH;
    }

    // UPSAMPLE chain
    for (int i = activeLevels - 1; i >= 0; i--)
    {
      RenderTexture2D dst = (i == 0) ? bloomTex : dfTex[i - 1];
      int dstW = dst.texture.width, dstH = dst.texture.height;
      PostFX_BeginOrSwitchTarget(dst, &inTextureMode, true);
      DualFilterPass(usShader, usTexSizeLoc, prevTex, prevW, prevH, dstW, dstH,
                     NULL, -1.0f, scatter);
      prevTex = dst.texture;
      prevW = dstW;
      prevH = dstH;
    }
  }
  POSTFX_PASS_MARK("post_bloom");

  // PASS 6: Composite → screen (hoặc ldrTex nếu dùng SMAA / FXAA)
  if (useLdrPass)
  {
    PostFX_BeginOrSwitchTarget(ldrTex, &inTextureMode, false);
  }
  else if (inTextureMode)
  {
    EndTextureMode();
    inTextureMode = false;
  }

  // Select lean ACES composite shader when radial blur, chromatic aberration, AgX/ACES2,
  // LUT, gamut compression, shoulder diagnostic, and debug views are all inactive.
  // Supports u_hueRestore so maps like Bai Dau (hueRestore=0.16..0.30) hit the lean path!
  int tmMode = (s_tonemapModeTuning >= 0.0f && s_tonemapModeTuning < 2.5f)
                   ? (int)(s_tonemapModeTuning + 0.5f)
                   : (int)s_tonemapMode;
  if (s_envTonemap >= 0) tmMode = s_envTonemap;
  float effectiveHueRestore = (s_hueRestore >= 0.0f && isfinite(s_hueRestore)) ? s_hueRestore :
      (s_mapProfile.enabled && s_mapProfile.hueRestore > 0.0f ? s_mapProfile.hueRestore : 0.0f);
  effectiveHueRestore = PostFX_Clamp(effectiveHueRestore, 0.0f, 1.0f);
  float shoulderView = PostFX_Finite(s_shoulderView, 0.0f);
  float radialOn = (float)(config->radialBlurEnabled && config->radialBlurStrength > 0.0f);
  Texture2D lutTex = config->lutEnabled ? ColorGradeLut_Texture() : (Texture2D){0};
  float lutStrength = (s_lutStrengthOverride > 0.0f) ? s_lutStrengthOverride
                                                     : config->lutStrength;
  lutStrength = PostFX_Clamp(lutStrength, 0.0f, 1.0f);
  float lutOn = (float)(config->lutEnabled && lutEnabledLoc >= 0 && lutTexLoc >= 0 && PostFX_ValidTexture(lutTex) &&
                         (!useLdrPass || lutTex.id != ldrTex.texture.id) && lutStrength > 0.0f &&
                         !ColorGradeLut_IsNeutral());
  const bool useLeanComp = PostFX_ValidShader(compositeLeanShader) &&
                           !config->chromaticEnabled && radialOn < 0.5f &&
                           shoulderView <= 0.5f && dbg->view == 0 &&
                           tmMode == 0 && lutOn < 0.5f &&
                           s_mapProfile.gamutCompression <= 0.0f;
  Shader activeComp = useLeanComp ? compositeLeanShader : compositeShader;
  const PostFXCompositeLocs *cl = useLeanComp ? &s_compLeanLocs : &s_compFullLocs;

  BeginShaderMode(activeComp);

  float bloomEnabledVal = (float)config->bloomEnabled;
  PostFX_SetUniform(activeComp, cl->bloomEnabled, &bloomEnabledVal, SHADER_UNIFORM_FLOAT);
  PostFX_BindSampler(activeComp, cl->bloomTex, local.bloomEnabled ? bloomTex.texture : srcTex);
  if (local.bloomEnabled)
  {
    PostFX_SetUniform(activeComp, cl->bloomIntensity, &bloomI, SHADER_UNIFORM_FLOAT);
    if (cl->bloomVeil >= 0)
    {
      float veil = PostFX_Clamp(s_bloomVeil, 0.0f, 1.0f);
      PostFX_SetUniform(activeComp, cl->bloomVeil, &veil, SHADER_UNIFORM_FLOAT);
    }
    if (cl->bloomTexel >= 0 && bloomTex.texture.width > 0 && bloomTex.texture.height > 0)
    {
      float bloomTexel[2] = {1.0f / (float)bloomTex.texture.width,
                             1.0f / (float)bloomTex.texture.height};
      PostFX_SetUniform(activeComp, cl->bloomTexel, bloomTexel, SHADER_UNIFORM_VEC2);
    }
  }

  float chromaticEnabledVal = (float)config->chromaticEnabled;
  PostFX_SetUniform(activeComp, cl->chromaticEnabled, &chromaticEnabledVal, SHADER_UNIFORM_FLOAT);
  if (config->chromaticEnabled)
  {
    PostFX_SetUniform(activeComp, cl->chromaticStrength, &config->chromaticStrength, SHADER_UNIFORM_FLOAT);
  }

  float vignetteEnabledVal = (float)config->vignetteEnabled;
  PostFX_SetUniform(activeComp, cl->vignetteEnabled, &vignetteEnabledVal, SHADER_UNIFORM_FLOAT);
  if (config->vignetteEnabled)
  {
    PostFX_SetUniform(activeComp, cl->vignetteRadius, &config->vignetteRadius, SHADER_UNIFORM_FLOAT);
    PostFX_SetUniform(activeComp, cl->vignetteSoftness, &config->vignetteSoftness, SHADER_UNIFORM_FLOAT);
  }

  float colorGradeEnabledVal = (float)(config->colorGradeEnabled || (!dbgBypass && !dbg->noGrade && s_monochrome > 0.0f));
  PostFX_SetUniform(activeComp, cl->colorGradeEnabled, &colorGradeEnabledVal, SHADER_UNIFORM_FLOAT);
  if (colorGradeEnabledVal > 0.5f)
  {
    float rawSat = config->colorGradeEnabled ? config->saturation : 1.0f;
    if (s_saturationOverride <= 0.0f && rawSat > 1.26f)
    {
      rawSat = 1.26f + (rawSat - 1.26f) * 0.25f;
    }
    float saturationVal = (s_saturationOverride > 0.0f) ? s_saturationOverride : rawSat;
    saturationVal = fmaxf(0.0f, PostFX_Finite(saturationVal, rawSat)) * (1.0f - s_monochrome);

    float contrastVal = config->colorGradeEnabled
                            ? ((s_contrastOverride > 0.0f) ? s_contrastOverride : config->contrast)
                            : ((s_contrastOverride > 0.0f) ? s_contrastOverride : 1.0f);
    if (!isfinite(contrastVal) || contrastVal <= 0.0f)
      contrastVal = 1.0f;
    PostFX_SetUniform(activeComp, cl->contrast, &contrastVal, SHADER_UNIFORM_FLOAT);
    PostFX_SetUniform(activeComp, cl->saturation, &saturationVal, SHADER_UNIFORM_FLOAT);

    Vector3 colorTint = config->colorGradeEnabled ? config->colorTint : (Vector3){1.0f, 1.0f, 1.0f};
    if (colorTint.x <= 0.0f && colorTint.y <= 0.0f && colorTint.z <= 0.0f)
      colorTint = (Vector3){1.0f, 1.0f, 1.0f};
    PostFX_SetUniform(activeComp, cl->colorTint, &colorTint, SHADER_UNIFORM_VEC3);

    Vector3 shadowTint = config->colorGradeEnabled ? config->shadowTint : neutralTint;
    Vector3 highlightTint = config->colorGradeEnabled ? config->highlightTint : neutralTint;
    PostFX_SetUniform(activeComp, cl->shadowTint, &shadowTint, SHADER_UNIFORM_VEC3);
    PostFX_SetUniform(activeComp, cl->highlightTint, &highlightTint, SHADER_UNIFORM_VEC3);
  }

  float tonemapEnabledVal = (float)config->tonemapEnabled;
  PostFX_SetUniform(activeComp, cl->tonemapEnabled, &tonemapEnabledVal, SHADER_UNIFORM_FLOAT);
  if (cl->tonemapMode >= 0) {
    PostFX_SetUniform(activeComp, cl->tonemapMode, &tmMode, SHADER_UNIFORM_INT);
  }
  PostFX_SetUniform(activeComp, cl->exposure, &exposureVal, SHADER_UNIFORM_FLOAT);
  float compositeAuto = cl->autoExposure >= 0 && cl->exposureTex >= 0 && (!useLdrPass || exposureTex.id != ldrTex.texture.id) ? effectiveAuto : 0.0f;
  PostFX_SetUniform(activeComp, cl->autoExposure, &compositeAuto, SHADER_UNIFORM_FLOAT);
  PostFX_SetUniform(activeComp, cl->highlightProtection, &s_mapProfile.highlightProtection, SHADER_UNIFORM_FLOAT);
  PostFX_SetUniform(activeComp, cl->gamutCompression, &s_mapProfile.gamutCompression, SHADER_UNIFORM_FLOAT);
  PostFX_BindSampler(activeComp, cl->exposureTex, compositeAuto > 0.0f ? exposureTex : srcTex);

  PostFX_SetUniform(activeComp, cl->hueRestore, &effectiveHueRestore, SHADER_UNIFORM_FLOAT);
  PostFX_SetUniform(activeComp, cl->shoulderView, &shoulderView, SHADER_UNIFORM_FLOAT);

  // G5 — LUT (only bound when full composite shader is active; stripped in POSTFX_NO_LUT)
  if (cl->lutEnabled >= 0 && cl->lutTex >= 0)
  {
    PostFX_BindSampler(activeComp, cl->lutTex, lutOn > 0.5f ? lutTex : srcTex);
    PostFX_SetUniform(activeComp, cl->lutEnabled, &lutOn, SHADER_UNIFORM_FLOAT);
    if (lutOn > 0.5f)
    {
      Vector2 lutParams = {1.0f / (float)(COLOR_GRADE_LUT_SIZE * COLOR_GRADE_LUT_SIZE),
                           1.0f / (float)COLOR_GRADE_LUT_SIZE};
      float lutSize = (float)COLOR_GRADE_LUT_SIZE;
      PostFX_SetUniform(activeComp, cl->lutStrength, &lutStrength, SHADER_UNIFORM_FLOAT);
      PostFX_SetUniform(activeComp, cl->lutParams, &lutParams, SHADER_UNIFORM_VEC2);
      PostFX_SetUniform(activeComp, cl->lutSize, &lutSize, SHADER_UNIFORM_FLOAT);
    }
  }

  // E1a — radial blur
  PostFX_SetUniform(activeComp, cl->radialBlurEnabled, &radialOn, SHADER_UNIFORM_FLOAT);
  if (radialOn > 0.5f)
  {
    Vector2 radialCenter = config->radialBlurCenter;
    float radialStrength = config->radialBlurStrength;
    float radialFalloff = (config->radialBlurFalloff > 0.0f) ? config->radialBlurFalloff : 0.45f;
    PostFX_SetUniform(activeComp, cl->radialBlurCenter, &radialCenter, SHADER_UNIFORM_VEC2);
    PostFX_SetUniform(activeComp, cl->radialBlurStrength, &radialStrength, SHADER_UNIFORM_FLOAT);
    PostFX_SetUniform(activeComp, cl->radialBlurFalloff, &radialFalloff, SHADER_UNIFORM_FLOAT);
  }
  if (cl->sceneTexel >= 0) {
    float st[2] = {1.0f / (float)width, 1.0f / (float)height};
    PostFX_SetUniform(activeComp, cl->sceneTexel, st, SHADER_UNIFORM_VEC2);
  }
  if (cl->rcasSharpness >= 0) {
    /* Calibrated FidelityFX RCAS when TAA is settled: 0.26 restores crisp architecture/rock
       detail without amplifying 1-px grass/bamboo high-frequency shimmer. */
    float rcas = (taaSettled && !useLdrPass && !dbgBypass && !dbg->noSharpen)
                     ? PostFX_Clamp(s_sharpen >= 0.0f ? s_sharpen : 0.26f, 0.0f, 1.0f)
                     : 0.0f;
    PostFX_SetUniform(activeComp, cl->rcasSharpness, &rcas, SHADER_UNIFORM_FLOAT);
  }
  if (cl->gfxDebugView >= 0) {
    int dv = (int)dbg->view;
    PostFX_SetUniform(activeComp, cl->gfxDebugView, &dv, SHADER_UNIFORM_INT);
  }
  if (cl->writeLumaAlpha >= 0) {
    float writeLuma = useLdrPass ? 1.0f : 0.0f;
    PostFX_SetUniform(activeComp, cl->writeLumaAlpha, &writeLuma, SHADER_UNIFORM_FLOAT);
  }
  if (cl->gtaoEnabled >= 0) {
    float gtaoOn = (PostFX_ValidTexture(gtaoTex) && (!useLdrPass || gtaoTex.id != ldrTex.texture.id)) ? 1.0f : 0.0f;
    PostFX_BindSampler(activeComp, cl->gtaoTex, gtaoOn > 0.5f ? gtaoTex : srcTex);
    PostFX_SetUniform(activeComp, cl->gtaoEnabled, &gtaoOn, SHADER_UNIFORM_FLOAT);
    if (gtaoOn > 0.5f) {
      if (cl->gtaoStrength >= 0) {
        float gtaoStrength = (s_mapProfile.enabled && s_mapProfile.gtaoStrength > 0.0f)
                                 ? s_mapProfile.gtaoStrength
                                 : 0.42f;
        gtaoStrength = PostFX_Clamp(gtaoStrength, 0.0f, 1.0f);
        PostFX_SetUniform(activeComp, cl->gtaoStrength, &gtaoStrength, SHADER_UNIFORM_FLOAT);
      }
      if (cl->gtaoTint >= 0) {
        Vector3 gtaoTint = s_mapProfile.enabled ? s_mapProfile.gtaoTint : (Vector3){0.0f, 0.0f, 0.0f};
        gtaoTint = PostFX_Tint(gtaoTint, (Vector3){0.0f, 0.0f, 0.0f});
        PostFX_SetUniform(activeComp, cl->gtaoTint, &gtaoTint, SHADER_UNIFORM_VEC3);
      }
    }
  }

  const float outW = (float)(useLdrPass ? width : GetRenderWidth());
  const float outH = (float)(useLdrPass ? height : GetRenderHeight());
  rlDisableColorBlend();
  DrawTexturePro(srcTex,
                 (Rectangle){0, 0, (float)width, -(float)height},
                 (Rectangle){0, 0, outW, outH},
                 (Vector2){0, 0}, 0.0f, WHITE);
  rlDrawRenderBatchActive();
  rlEnableColorBlend();

  EndShaderMode();

  if (useLdrPass) EndTextureMode();
  float sharpen = 0.0f;
  if (useLdrPass && !dbg->noSharpen) {
    sharpen = PostFX_Finite(s_sharpen, -1.0f);
    if (sharpen < 0.0f) {
      const float scale = taaActive && width > sceneW ? 1.0f : RenderScale_GetScale();
      sharpen = (scale > 0.01f && scale < 0.999f) ? fminf(0.45f, 0.45f * (1.0f / scale - 1.0f)) : 0.0f;
    }
    sharpen = PostFX_Clamp(sharpen, 0.0f, 1.0f);
  }
  if (useSmaa)
  {
    if (!SMAA_Resolve(ldrTex.texture, GetRenderWidth(), GetRenderHeight(), sharpen))
    {
      rlDisableColorBlend();
      DrawTexturePro(ldrTex.texture,
                     (Rectangle){0, 0, (float)ldrTex.texture.width,
                                 -(float)ldrTex.texture.height},
                     (Rectangle){0, 0, (float)GetRenderWidth(), (float)GetRenderHeight()},
                     (Vector2){0, 0}, 0.0f, WHITE);
      rlDrawRenderBatchActive();
      rlEnableColorBlend();
    }
  }
  else if (useFxaa)
  {
    BeginShaderMode(fxaaShader);
    if (fxaaTexelLoc >= 0)
    {
      float texel[2] = {1.0f / (float)ldrTex.texture.width,
                        1.0f / (float)ldrTex.texture.height};
      PostFX_SetUniform(fxaaShader, fxaaTexelLoc, texel, SHADER_UNIFORM_VEC2);
    }
    if (fxaaSharpenLoc >= 0)
    {
      PostFX_SetUniform(fxaaShader, fxaaSharpenLoc, &sharpen, SHADER_UNIFORM_FLOAT);
    }
    rlDisableColorBlend();
    DrawTexturePro(ldrTex.texture,
                   (Rectangle){0, 0, (float)ldrTex.texture.width,
                               -(float)ldrTex.texture.height},
                   (Rectangle){0, 0, (float)GetRenderWidth(), (float)GetRenderHeight()},
                   (Vector2){0, 0}, 0.0f, WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    EndShaderMode();
  }

  PostFX_PerfSample(config, width, height, activeLevels);
}

void PostFX_UseDirectSource(Texture2D sceneTex)
{
  s_directSource = PostFX_ValidTexture(sceneTex) ? sceneTex : (Texture2D){0};
  s_mainReady = false;
}
void PostFX_SetCamera(Camera3D camera)
{
  s_taaCamera = camera;
  if (PostFX_UsesGTAO(camera)) {
    // GTAO runs at quarter-res (HalfSize(HalfSize(w))) and snaps UVs to quarter-res
    // centers, so half-res linear depth is identical for GTAO while cutting depth_copy
    // by 4x when Aerial Perspective is not active (AtmosphereLUT_PreFrame still requests
    // full-res depth independently whenever aerial/fog is active).
    SceneTargets_RequestDepth();
  } else if (s_initialized && !GfxDebug_BypassPostGrading() &&
             (DoF_IsEnabled() || MotionBlur_IsEnabled())) {
    // Cinematic effects still need linear depth with AO and TAA switched off.
    SceneTargets_RequestDepth();
  }
}

void PostFX_SetMonochrome(float intensity01)
{
  s_monochrome = PostFX_Clamp(intensity01, 0.0f, 1.0f);
}
