/* SCENE TARGETS — the render targets the whole frame is built in. */
#include "post_process/scene_targets.h"
#include "core/gfx_quality.h"
#include "core/gfx_settings.h"
#include "core/vfx_render.h"
#include "post_process/render_target_probe.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h> // getenv/atoi (WUXING_NO_HDR, WUXING_MSAA)

#define SOFT_PARTICLE_SCENE_NEAR 1.0f
#define SOFT_PARTICLE_SCENE_FAR 1000.0f

static float s_clipNear = SOFT_PARTICLE_SCENE_NEAR;
static float s_clipFar  = SOFT_PARTICLE_SCENE_FAR;

#if defined(GRAPHICS_API_VULKAN)
#define SCENE_PIXELFORMAT_R11G11B10F 101
extern bool rlvkSetFramebufferDiscardOnBegin(unsigned int fbId, bool discard);
extern bool rlvkFormatSupportsColorAttachment(int rlFormat) __attribute__((weak));
extern bool rlvkFormatSupportsLinearFilter(int rlFormat) __attribute__((weak));
#endif

static RenderTexture2D renderTex;
/* A full snapshot is shared by GTAO and soft particles.  A cropped snapshot
 * cannot be exposed as a valid full-screen texture to either consumer. */
static bool s_depthRequested;
static bool s_fullResolutionDepth;
static bool s_nativeDepthRequested, s_lastNativeDepth;
static bool s_depthResizeFailed;
static bool s_depthValid;
static bool s_sceneFinished;
static bool s_worldRefraction;
static uint64_t s_frameSerial, s_depthSerial;
static Texture2D s_farDepth;
static bool s_depthAllocationFailed;
static bool s_snapshotAllocationFailed;
static bool s_sceneSnapshotValid;
static bool s_initialized;
static bool s_inScenePass = false;

// --- Soft particles & temporal volumetric: 2-slot linear depth ping-pong ---
static RenderTexture2D prevDepthTex[2];
static int s_depthCur = 0;
static bool s_prevDepthValid = false;
static uint64_t s_prevDepthSerial = 0;
static SceneDepthCamera s_prevSnapshotCamera;
static bool s_prevSnapshotCameraValid = false;
static float s_exposureAccumDt = 0.0f;
static Shader depthCopyShader;
static int depthCopyNearLoc;
static int depthCopyFarLoc;
static Shader cameraDepthCopyShader;
static int s_cameraDepthNearLoc, s_cameraDepthFarLoc, s_cameraDepthOrthoLoc;
static SceneDepthCamera s_sceneCamera, s_snapshotCamera;
static bool s_sceneCameraValid, s_snapshotCameraValid, s_cameraDepthShaderTried;
// Mode 0: same UV; 1: full clip reprojection; 3: XY-only clip translation (TAA jitter).
static int s_softReprojectionMode;
static bool s_softReprojectionEnabled = true;
static Matrix s_softReprojection;

// --- Refraction tap: sample-safe copy of the finished scene ---
static RenderTexture2D s_sceneSnapshot;
static bool s_sceneSnapshotRequested = false;

// The geometry prepass writes normal/velocity/flags. Dynamic motion only needs
// the last two textures and shares them without touching the normal attachment.
static unsigned int s_gbufferFbo = 0;
static unsigned int s_velocityFbo = 0;
static Texture2D s_gbNormalRM = {0};
static Texture2D s_gbVelocity = {0};
static Texture2D s_gbFlags = {0};
static bool s_gbufferAllocFailed = false;
static bool s_velocityAllocFailed = false;
static bool s_inPrePass = false;
static bool s_inVelocityPass = false;
static bool s_prePassPopulated = false;
static uint64_t s_prePassFrame = 0;
static bool s_velocityPopulated = false;
static Shader s_prePassShader = {0};
static Shader s_prePassSkinnedShader = {0};
static bool s_prePassShadersTried = false;
#if !defined(GRAPHICS_API_VULKAN)
static Shader s_velClearShader = {0};
static bool s_velClearShaderTried = false;
#endif
static Matrix s_currViewProjNoJitter;
static Matrix s_prevViewProjNoJitter;
static bool s_hasCameraMatrices = false;
static bool s_hasPrevCameraMatrices = false;

// The scene FBO owns depth. GL's rlUnloadFramebuffer may delete an attached
// depth object, so detach borrowed depth on MRT teardown and rollback.
static void SceneTargets_UnloadMrt(unsigned int fbo)
{
  if (!fbo) return;
#if !defined(GRAPHICS_API_VULKAN)
  rlEnableFramebuffer(fbo);
  rlFramebufferAttach(fbo, 0, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
  rlDisableFramebuffer();
#endif
  rlUnloadFramebuffer(fbo);
}

static void SceneTargets_DestroyGBuffer(void)
{
  SceneTargets_UnloadMrt(s_velocityFbo);
  SceneTargets_UnloadMrt(s_gbufferFbo);
  if (s_gbNormalRM.id) rlUnloadTexture(s_gbNormalRM.id);
  if (s_gbVelocity.id) rlUnloadTexture(s_gbVelocity.id);
  if (s_gbFlags.id) rlUnloadTexture(s_gbFlags.id);
  s_gbufferFbo = s_velocityFbo = 0;
  s_gbNormalRM = s_gbVelocity = s_gbFlags = (Texture2D){0};
  s_gbufferAllocFailed = s_velocityAllocFailed = false;
  s_prePassPopulated = false;
  s_prePassFrame = 0;
  s_velocityPopulated = false;
}

#define SOFT_PARTICLE_SHADER_CACHE_SIZE 24
typedef struct
{
  unsigned int shaderId;
  const int *shaderLocs;
  int depthLoc, nearLoc, farLoc, resLoc;
  int orthoLoc, modeLoc, reprojectionLoc;
  float nearValue, farValue, orthoValue;
  int modeValue;
  uint64_t reprojectionSerial;
  bool reprojectionUploaded;
} SoftParticleShaderCacheEntry;
static SoftParticleShaderCacheEntry s_softCache[SOFT_PARTICLE_SHADER_CACHE_SIZE];
static int s_softCacheCount = 0;
static unsigned int s_softCacheNext;

static inline SoftParticleShaderCacheEntry *GetSoftParticleLocs(Shader shader)
{
  for (int i = 0; i < s_softCacheCount; i++)
  {
    if (s_softCache[i].shaderId == shader.id && s_softCache[i].shaderLocs == shader.locs)
      return &s_softCache[i];
  }
  int index = s_softCacheCount < SOFT_PARTICLE_SHADER_CACHE_SIZE
                  ? s_softCacheCount++
                  : (int)(s_softCacheNext++ % SOFT_PARTICLE_SHADER_CACHE_SIZE);
  SoftParticleShaderCacheEntry *entry = &s_softCache[index];
  *entry = (SoftParticleShaderCacheEntry){0};
  entry->shaderId = shader.id;
  entry->shaderLocs = shader.locs;
  entry->depthLoc = GetShaderLocation(shader, "u_cameraDepthTex");
  entry->nearLoc = GetShaderLocation(shader, "u_cameraNear");
  entry->farLoc = GetShaderLocation(shader, "u_cameraFar");
  entry->resLoc = GetShaderLocation(shader, "u_resolution");
  entry->orthoLoc = GetShaderLocation(shader, "u_cameraOrthographic");
  entry->modeLoc = GetShaderLocation(shader, "u_softDepthMode");
  entry->reprojectionLoc = GetShaderLocation(shader, "u_softDepthReprojection");
  entry->orthoValue = -1.0f;
  entry->modeValue = -1;

  float nearVal = s_clipNear;
  float farVal = s_clipFar;
  entry->nearValue=nearVal; entry->farValue=farVal;
  if (entry->nearLoc >= 0)
    SetShaderValue(shader, entry->nearLoc, &nearVal, SHADER_UNIFORM_FLOAT);
  if (entry->farLoc >= 0)
    SetShaderValue(shader, entry->farLoc, &farVal, SHADER_UNIFORM_FLOAT);

  return entry;
}

static bool s_hdrActive = false;
static bool s_depthTextureActive = false;

static bool TargetValid(RenderTexture2D t)
{
  return t.id != 0 && t.texture.id != 0 && t.texture.width > 0 && t.texture.height > 0;
}

static bool ShaderValid(Shader s)
{
  return s.id != 0 && s.locs != NULL && s.id != rlGetShaderIdDefault();
}

static Shader LoadSceneShader(const char *path)
{
  Shader shader = LoadShader(NULL, path);
  if (ShaderValid(shader)) return shader;
  TraceLog(LOG_WARNING, "SceneTargets: shader unavailable: %s", path);
  if (shader.id && shader.id != rlGetShaderIdDefault()) UnloadShader(shader);
  return (Shader){0};
}

static void DestroyTarget(RenderTexture2D *t)
{
  if (t->id) UnloadRenderTexture(*t);
  *t = (RenderTexture2D){0};
}

/* Raylib owns the attached depth object through the framebuffer.  Allocate
 * both attachments before attaching; clean up unattached objects explicitly. */
static RenderTexture2D LoadSceneTarget(int width, int height, int format, bool depth, bool sampleDepth)
{
  RenderTexture2D t = {0};
  if (width <= 0 || height <= 0) return t;
  t.id = rlLoadFramebuffer();
  if (!t.id) return t;
  t.texture = (Texture2D){.id = rlLoadTexture(NULL, width, height, format, 1),
                         .width = width, .height = height, .mipmaps = 1, .format = format};
  if (!t.texture.id) { rlUnloadFramebuffer(t.id); return (RenderTexture2D){0}; }
  if (depth) {
    t.depth = (Texture2D){.id = rlLoadTextureDepth(width, height, !sampleDepth),
                          .width = width, .height = height, .mipmaps = 1, .format = 19};
    if (!t.depth.id) {
      rlUnloadTexture(t.texture.id);
      rlUnloadFramebuffer(t.id);
      return (RenderTexture2D){0};
    }
  }
  rlEnableFramebuffer(t.id);
  rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
  if (depth) rlFramebufferAttach(t.id, t.depth.id, RL_ATTACHMENT_DEPTH,
                                  sampleDepth ? RL_ATTACHMENT_TEXTURE2D : RL_ATTACHMENT_RENDERBUFFER, 0);
  bool complete = rlFramebufferComplete(t.id);
  rlDisableFramebuffer();
  if (!complete) {
    TraceLog(LOG_WARNING, "SceneTargets: incomplete framebuffer (%dx%d, format %d)", width, height, format);
    DestroyTarget(&t);
  }
  return t;
}

static RenderTexture2D LoadColorOnlyTarget(int width, int height, int format)
{
  RenderTexture2D target = LoadSceneTarget(width, height, format, false, false);
#if defined(GRAPHICS_API_VULKAN)
  /* Copies and exposure passes fully overwrite these private attachments. */
  if (target.id) rlvkSetFramebufferDiscardOnBegin(target.id, true);
#endif
  return target;
}

static void ConfigureTarget(RenderTexture2D t, int filter)
{
  if (!TargetValid(t)) return;
  SetTextureFilter(t.texture, filter);
  SetTextureWrap(t.texture, TEXTURE_WRAP_CLAMP);
}

RenderTexture2D SceneTargets_CreatePostColorTarget(int width, int height, bool preferHDR)
{
  if (s_inScenePass || s_inPrePass || s_worldRefraction || !s_initialized) return (RenderTexture2D){0};
  RenderTexture2D t = {0};
  if (preferHDR && s_hdrActive)
    t = LoadColorOnlyTarget(width,height,RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16);
  if (!TargetValid(t)) t = LoadColorOnlyTarget(width,height,RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  ConfigureTarget(t,TEXTURE_FILTER_POINT);
  return t;
}

static int DivUp(int n, int d) { return n / d + (n % d != 0); }

#define SOFT_DEPTH_DOWNSCALE 2
#define BG_LUMA_DOWNSCALE 16
#define BG_LUMA_KEEPALIVE_FRAMES 15

static RenderTexture2D s_bgLuma;
static Shader s_bgLumaShader;
static int s_bgLumaTexelLoc = -1, s_bgLumaDstTexelLoc = -1;
static int s_bgLumaHDRLoc = -1;
static bool s_bgLumaValid = false;
static int s_bgLumaIdleFrames = BG_LUMA_KEEPALIVE_FRAMES + 1;
static int s_vfxLumaIdleFrames = BG_LUMA_KEEPALIVE_FRAMES + 1;
static bool s_bgLumaThrottled;
static uint64_t s_lumaSerial, s_lumaThrottleSerial;
static bool s_forceLuma = true;

static RenderTexture2D s_exposure[2];
static int s_exposureCur = 0;
static Shader s_exposureShader;
static int s_expLocLuma = -1, s_expLocSize = -1, s_expLocDt = -1;
static int s_expLocGrey = -1, s_expLocMin = -1, s_expLocDown = -1, s_expLocUp = -1;
static bool s_exposureReady = false;
static bool s_exposureUpdated = false;
static int s_expMeterLoc = -1;
static bool s_hdrMetering, s_primeExposure;
static uint64_t s_exposureSerial;
static int s_probeFrame = 0;

static RenderTexture2D LoadLinearDepthTarget(int width, int height)
{
  int fmt = RL_PIXELFORMAT_UNCOMPRESSED_R32;
#if defined(GRAPHICS_API_VULKAN)
  // R16F (VK_FORMAT_R16_SFLOAT, spec-mandatory in Vulkan 1.1) halves linear-depth
  // DRAM traffic across depth_snap, TAA (x2), GTAO, VolumetricFog, ContactShadows & SSR
  // while preserving 1:1 full-resolution silhouettes (exact up to 65504 m).
  if (!rlvkFormatSupportsColorAttachment ||
      rlvkFormatSupportsColorAttachment(RL_PIXELFORMAT_UNCOMPRESSED_R16)) {
    fmt = RL_PIXELFORMAT_UNCOMPRESSED_R16;
  }
#endif
  RenderTexture2D target = LoadColorOnlyTarget(width, height, fmt);
  if (!TargetValid(target) && fmt != RL_PIXELFORMAT_UNCOMPRESSED_R32)
    target = LoadColorOnlyTarget(width, height, RL_PIXELFORMAT_UNCOMPRESSED_R32);
  ConfigureTarget(target, TEXTURE_FILTER_POINT);
  return target;
}

#if defined(GRAPHICS_API_VULKAN)
extern int rlvkSetFramebufferSamples(unsigned int fbId, int samples);
extern bool rlvkSetFramebufferDepthSampleOnDemand(unsigned int fbId, bool enabled);
extern bool rlvkRefreshFramebufferDepthTexture(unsigned int fbId);
#endif
static bool s_depthSampleOnDemand = false;
static int s_sceneSamples = 1;

int SceneTargets_GetSceneSamples(void) { return s_sceneSamples; }

static int s_targetWidth = 0;
static int s_targetHeight = 0;
static Matrix s_auxProjection, s_auxModelview;

/* Chuyển trực tiếp sang FBO phụ mà không gọi EndTextureMode() khi đang ở giữa
 * SceneTargets_Begin()..End(), tránh kích hoạt swapchain RenderPass rỗng trên rlvk
 * và giữ nguyên cờ useRenderTexture của Raylib. */
static void SceneTargets_BeginAuxTarget(RenderTexture2D target)
{
  if (s_inScenePass)
  {
    rlDrawRenderBatchActive();
    s_auxProjection = rlGetMatrixProjection();
    s_auxModelview = rlGetMatrixModelview();
    rlEnableFramebuffer(target.id);
    rlViewport(0, 0, target.texture.width, target.texture.height);
    rlMatrixMode(RL_PROJECTION);
    rlLoadIdentity();
    rlOrtho(0.0, (double)target.texture.width, (double)target.texture.height, 0.0, 0.0, 1.0);
    rlMatrixMode(RL_MODELVIEW);
    /* Push preserves rlgl's software transform stack (3D view matrix, ENGINE_LANDMINES §28). */
    rlPushMatrix();
    rlLoadIdentity();
  }
  else
  {
    BeginTextureMode(target);
  }
}

static void SceneTargets_EndAuxTarget(void)
{
  if (s_inScenePass)
  {
    rlDrawRenderBatchActive();
    rlEnableFramebuffer(renderTex.id);
    rlViewport(0, 0, s_targetWidth, s_targetHeight);
    rlMatrixMode(RL_MODELVIEW);
    rlPopMatrix();
    rlSetMatrixProjection(s_auxProjection);
    rlSetMatrixModelview(s_auxModelview);
    rlMatrixMode(RL_MODELVIEW);
  }
  else
  {
    EndTextureMode();
  }
}

static void SceneTargets_PrimeTarget(RenderTexture2D target)
{
  if (target.id == 0 || target.texture.id == 0)
    return;
  BeginTextureMode(target);
  ClearBackground(BLACK);
  EndTextureMode();
}

static void SceneTargets_DestroySizedTargets(void)
{
  rlDrawRenderBatchActive();
  SceneTargets_DestroyGBuffer();
  DestroyTarget(&renderTex);
  DestroyTarget(&prevDepthTex[0]);
  DestroyTarget(&prevDepthTex[1]);
  s_depthCur = 0;
  s_prevDepthValid = false;
  s_prevSnapshotCameraValid = false;
  s_prevDepthSerial = 0;
  DestroyTarget(&s_bgLuma);
  DestroyTarget(&s_sceneSnapshot);
  s_bgLumaValid = s_depthValid = s_sceneSnapshotValid = s_sceneFinished = false;
  s_depthTextureActive = s_hdrActive = s_depthSampleOnDemand = false;
  s_sceneSamples = 1;
  s_targetWidth = s_targetHeight = 0;
  s_forceLuma = true;
  s_bgLumaThrottled = false;
  s_exposureUpdated = false;
  s_exposureAccumDt = 0.0f;
  s_depthAllocationFailed = s_snapshotAllocationFailed = s_depthResizeFailed = false;
  s_sceneCameraValid = s_snapshotCameraValid = false;
  s_sceneCamera = s_snapshotCamera = (SceneDepthCamera){0};
  s_hasCameraMatrices = s_hasPrevCameraMatrices = false;
}

/* Transactional mandatory scene allocation: retain old scene on resize failure.
 * Optional linear depth and refraction targets never downgrade the scene. */
static bool SceneTargets_CreateSizedTargets(int width, int height)
{
  rlDrawRenderBatchActive();
  const bool forceLdr = getenv("WUXING_NO_HDR") != NULL;
#if defined(GRAPHICS_API_VULKAN)
  const char *probePrefix = getenv("WUXING_VFX_PROBE_PREFIX");
  const bool forceRgba16f = getenv("WUXING_FORCE_RGBA16F") != NULL ||
                            (probePrefix != NULL && probePrefix[0] != '\0');
#endif
  int formats[3];
  int fmtCount = 0;
  if (!forceLdr) {
#if defined(GRAPHICS_API_VULKAN)
    if (!forceRgba16f && rlvkFormatSupportsColorAttachment && rlvkFormatSupportsLinearFilter &&
        rlvkFormatSupportsColorAttachment(SCENE_PIXELFORMAT_R11G11B10F) &&
        rlvkFormatSupportsLinearFilter(SCENE_PIXELFORMAT_R11G11B10F)) {
      formats[fmtCount++] = SCENE_PIXELFORMAT_R11G11B10F;
    }
#endif
    formats[fmtCount++] = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
  }
  formats[fmtCount++] = RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;

  RenderTexture2D next = {0};
  bool sampled = false;
  for (int i = 0; i < fmtCount && !TargetValid(next); ++i) {
    next = LoadSceneTarget(width, height, formats[i], true, true);
    sampled = TargetValid(next);
    if (!sampled) next = LoadSceneTarget(width, height, formats[i], true, false);
  }
  if (!TargetValid(next)) {
    TraceLog(LOG_WARNING, "SceneTargets: allocation failed; retaining previous scene");
    return false;
  }
  SceneTargets_DestroySizedTargets();
  renderTex = next;
  s_targetWidth = width;
  s_targetHeight = height;
  s_hdrActive = (next.texture.format != RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  s_depthTextureActive = sampled;
  ConfigureTarget(renderTex, TEXTURE_FILTER_BILINEAR);
  if (sampled) {
    SetTextureFilter(renderTex.depth, TEXTURE_FILTER_POINT);
    SetTextureWrap(renderTex.depth, TEXTURE_WRAP_CLAMP);
  }
#if defined(GRAPHICS_API_VULKAN)
  const char *msaaEnv = getenv("WUXING_MSAA");
  int wanted = msaaEnv && msaaEnv[0] == '4' && msaaEnv[1] == '\0' ? 4 :
               msaaEnv && msaaEnv[0] == '2' && msaaEnv[1] == '\0' ? 2 : 1;
  if (wanted > 1) {
    int actual = rlvkSetFramebufferSamples(renderTex.id, wanted);
    s_sceneSamples = actual > 0 ? actual : 1;
  }
#endif
  if (ShaderValid(s_bgLumaShader)) {
    int lw = DivUp(width, BG_LUMA_DOWNSCALE), lh = DivUp(height, BG_LUMA_DOWNSCALE);
    if (lw < 4) lw = 4;
    if (lh < 4) lh = 4;
    /* RGB remains the VFX background. Alpha can carry log luminance for the 1x1 meter. */
    s_bgLuma = LoadColorOnlyTarget(lw, lh, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    ConfigureTarget(s_bgLuma, TEXTURE_FILTER_BILINEAR);
  }
  SceneTargets_PrimeTarget(renderTex);
#if defined(GRAPHICS_API_VULKAN)
  if (sampled) s_depthSampleOnDemand = rlvkSetFramebufferDepthSampleOnDemand(renderTex.id, true);
#endif
  TraceLog(LOG_INFO, "SceneTargets: %dx%d %s (fmt=%d), depth sampling=%d, MSAA x%d", width, height,
           s_hdrActive ? "HDR" : "LDR", next.texture.format, sampled, s_sceneSamples);
  return true;
}

static void SceneTargets_EnsureExposure(void)
{
  if (s_exposureReady) return;
  if (ShaderValid(s_exposureShader) && TargetValid(s_bgLuma)) {
    for (int i = 0; i < 2; i++) {
      s_exposure[i] = LoadColorOnlyTarget(1, 1, RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16);
      if (!TargetValid(s_exposure[i])) break;
      ConfigureTarget(s_exposure[i], TEXTURE_FILTER_POINT);
      BeginTextureMode(s_exposure[i]);
      ClearBackground(WHITE);
      EndTextureMode();
    }
    s_exposureReady = TargetValid(s_exposure[0]) && TargetValid(s_exposure[1]);
    if (!s_exposureReady) {
      DestroyTarget(&s_exposure[0]);
      DestroyTarget(&s_exposure[1]);
    }
  }
}

void SceneTargets_Init(int width, int height)
{
  if (width < 8 || height < 8 || s_inScenePass || s_inPrePass || s_worldRefraction) return;
  if (s_initialized) SceneTargets_Unload();
  s_initialized = true;
  s_softReprojectionEnabled = getenv("WUXING_NO_SOFT_DEPTH_REPROJECT") == NULL;
  s_bgLumaShader = LoadSceneShader("post_process/shaders/bg_luma.fs");
  s_exposureShader = LoadSceneShader("post_process/shaders/exposure.fs");
  depthCopyShader = LoadSceneShader("post_process/shaders/depth_copy.fs");
  if (ShaderValid(s_bgLumaShader)) {
    s_bgLumaTexelLoc = GetShaderLocation(s_bgLumaShader, "u_srcTexel");
    s_bgLumaDstTexelLoc = GetShaderLocation(s_bgLumaShader, "u_dstTexel");
    s_bgLumaHDRLoc = GetShaderLocation(s_bgLumaShader, "u_hdrMetering");
  }
  if (ShaderValid(s_exposureShader)) {
    s_expLocLuma = GetShaderLocation(s_exposureShader, "u_lumaTex");
    s_expLocSize = GetShaderLocation(s_exposureShader, "u_lumaSize");
    s_expLocDt = GetShaderLocation(s_exposureShader, "u_dt");
    s_expLocGrey = GetShaderLocation(s_exposureShader, "u_targetGrey");
    s_expLocMin = GetShaderLocation(s_exposureShader, "u_minExposure");
    s_expLocDown = GetShaderLocation(s_exposureShader, "u_speedDown");
    s_expLocUp = GetShaderLocation(s_exposureShader, "u_speedUp");
    s_expMeterLoc = GetShaderLocation(s_exposureShader, "u_meter");
    if (s_expLocLuma < 0 || s_expLocSize < 0) {
      UnloadShader(s_exposureShader);
      s_exposureShader = (Shader){0};
    }
  }
  if (ShaderValid(depthCopyShader)) {
    depthCopyNearLoc = GetShaderLocation(depthCopyShader, "u_near");
    depthCopyFarLoc = GetShaderLocation(depthCopyShader, "u_far");
  }
  /* A real far-plane value, not a black/white UNORM clear of linear depth. */
  float farDepth = s_clipFar;
  s_farDepth = (Texture2D){rlLoadTexture(&farDepth, 1, 1, RL_PIXELFORMAT_UNCOMPRESSED_R32, 1),
                           1, 1, 1, RL_PIXELFORMAT_UNCOMPRESSED_R32};
  if (s_farDepth.id) {
    SetTextureFilter(s_farDepth, TEXTURE_FILTER_POINT);
    SetTextureWrap(s_farDepth, TEXTURE_WRAP_CLAMP);
  }
  if (!SceneTargets_CreateSizedTargets(width, height)) return;
  SceneTargets_EnsureExposure();
}

void SceneTargets_Resize(int width, int height)
{
  if (!s_initialized || s_inScenePass || s_inPrePass || s_worldRefraction || width < 8 || height < 8) return;
  if (width == s_targetWidth && height == s_targetHeight && TargetValid(renderTex)) return;
  if (SceneTargets_CreateSizedTargets(width, height)) SceneTargets_EnsureExposure();
}

int SceneTargets_GetWidth(void) { return s_targetWidth; }
int SceneTargets_GetHeight(void) { return s_targetHeight; }

void SceneTargets_SetClipPlanes(float nearPlane, float farPlane)
{
  // Keep valid sub-metre near planes in sync with the scene projection.
  if (!isfinite(nearPlane) || nearPlane <= 0.0f) nearPlane = SOFT_PARTICLE_SCENE_NEAR;
  if (!isfinite(farPlane) || farPlane <= nearPlane) {
    farPlane = SOFT_PARTICLE_SCENE_FAR;
    if (nearPlane >= farPlane) nearPlane = SOFT_PARTICLE_SCENE_NEAR;
  }
  if (fabsf(s_clipNear - nearPlane) < 1e-4f && fabsf(s_clipFar - farPlane) < 1e-2f) return;
  s_clipNear = nearPlane;
  s_clipFar = farPlane;
  if (s_farDepth.id) UpdateTexture(s_farDepth, &s_clipFar);
  SceneTargets_InvalidateDepthHistory();
}

float SceneTargets_GetNearPlane(void) { return s_clipNear; }
float SceneTargets_GetFarPlane(void) { return s_clipFar; }

bool SceneTargets_IsHDR(void) { return s_hdrActive; }

int SceneTargets_GetColorFormat(void)
{
  if (renderTex.texture.id != 0 && renderTex.texture.format != 0)
    return renderTex.texture.format;
  return s_hdrActive ? RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16
                     : RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
}

void SceneTargets_Unload(void)
{
  if (!s_initialized || s_inScenePass || s_inPrePass || s_worldRefraction) return;
  SceneTargets_DestroySizedTargets();
  for (int i = 0; i < 2; i++) DestroyTarget(&s_exposure[i]);
  if (s_farDepth.id) rlUnloadTexture(s_farDepth.id);
  s_farDepth = (Texture2D){0};
  if (ShaderValid(s_bgLumaShader)) UnloadShader(s_bgLumaShader);
  if (ShaderValid(s_exposureShader)) UnloadShader(s_exposureShader);
  if (ShaderValid(depthCopyShader)) UnloadShader(depthCopyShader);
  if (ShaderValid(cameraDepthCopyShader)) UnloadShader(cameraDepthCopyShader);
  if (ShaderValid(s_prePassShader)) UnloadShader(s_prePassShader);
  if (ShaderValid(s_prePassSkinnedShader)) UnloadShader(s_prePassSkinnedShader);
  s_prePassShader = s_prePassSkinnedShader = (Shader){0};
  s_prePassShadersTried = false;
#if !defined(GRAPHICS_API_VULKAN)
  if (ShaderValid(s_velClearShader)) UnloadShader(s_velClearShader);
  s_velClearShader = (Shader){0};
  s_velClearShaderTried = false;
#endif
  s_hasCameraMatrices = s_hasPrevCameraMatrices = false;
  cameraDepthCopyShader = (Shader){0};
  s_cameraDepthShaderTried = false;
  s_bgLumaShader = s_exposureShader = depthCopyShader = (Shader){0};
  s_exposureReady = s_exposureUpdated = false;
  s_primeExposure = s_hdrMetering;
  s_exposureCur = 0;
  s_bgLumaIdleFrames = BG_LUMA_KEEPALIVE_FRAMES + 1;
  s_vfxLumaIdleFrames = BG_LUMA_KEEPALIVE_FRAMES + 1;
  s_sceneSnapshotRequested = s_depthRequested = false;
  s_fullResolutionDepth = s_nativeDepthRequested = s_lastNativeDepth = false;
  s_softCacheCount = 0;
  s_softCacheNext = 0;
  s_frameSerial = s_depthSerial = s_lumaSerial = s_lumaThrottleSerial = s_exposureSerial = 0;
  s_probeFrame = 0;
  s_initialized = false;
}

void SceneTargets_Begin(void)
{
  if (!TargetValid(renderTex) || s_inScenePass || s_inPrePass || s_worldRefraction) return;
  BeginTextureMode(renderTex);
  s_inScenePass = true;
  s_sceneFinished = false;
  s_sceneSnapshotValid = false;
  s_sceneCameraValid = false;
  s_softReprojectionMode = 0;
  ++s_frameSerial;
  // An optional geometry prepass precedes Begin. Otherwise, never sample a
  // previous frame's motion when this frame has no dynamic velocity writers.
  s_prePassPopulated = s_prePassPopulated && s_prePassFrame == s_frameSerial;
  s_velocityPopulated = s_prePassPopulated;
}

void SceneTargets_End(void)
{
  if (!s_inScenePass) return;
  EndTextureMode();
  s_inScenePass = false;
  s_sceneFinished = true;
  if (s_bgLumaIdleFrames <= BG_LUMA_KEEPALIVE_FRAMES) ++s_bgLumaIdleFrames;
  if (s_vfxLumaIdleFrames <= BG_LUMA_KEEPALIVE_FRAMES) ++s_vfxLumaIdleFrames;
  if (RenderTargetProbe_MatchesFrame(s_probeFrame)) {
    RenderTargetProbe_Dump(renderTex, "scene", true);
    if (s_bgLumaValid) RenderTargetProbe_Dump(s_bgLuma, "bgluma", false);
    if (s_exposureReady) RenderTargetProbe_Dump(s_exposure[s_exposureCur], "exposure", false);
  }
  s_probeFrame = s_probeFrame == INT_MAX ? 0 : s_probeFrame + 1;
}

void SceneTargets_BeginVFXBody(void)
{
  if (!TargetValid(renderTex)) return;
  rlDrawRenderBatchActive();
  rlEnableFramebuffer(renderTex.id);
  rlViewport(0, 0, s_targetWidth, s_targetHeight);
}
void SceneTargets_BeginVFXEmission(void)
{
  if (!TargetValid(renderTex)) return;
  rlDrawRenderBatchActive();
  rlEnableFramebuffer(renderTex.id);
  rlViewport(0, 0, s_targetWidth, s_targetHeight);
}
void SceneTargets_EndVFXLayer(void)
{
  if (!TargetValid(renderTex)) return;
  rlDrawRenderBatchActive();
  rlEnableFramebuffer(renderTex.id);
  rlViewport(0, 0, s_targetWidth, s_targetHeight);
}

void SceneTargets_BeginWorldRefraction(void)
{
  if (!TargetValid(renderTex) || s_inScenePass || s_inPrePass || s_worldRefraction) return;
  s_worldRefraction = true;
  rlDrawRenderBatchActive();
  rlEnableFramebuffer(renderTex.id);
  rlViewport(0, 0, s_targetWidth, s_targetHeight);
}

/* The refraction pass ends on the window, not the scaled scene viewport. */
void SceneTargets_EndWorldRefraction(void)
{
  if (!s_worldRefraction) return;
  s_worldRefraction = false;
  rlDrawRenderBatchActive();
  rlDisableFramebuffer();
  rlViewport(0, 0, GetRenderWidth(), GetRenderHeight());
}

static bool SceneTargets_EnsureGBuffer(bool velocityOnly)
{
  unsigned int *target = velocityOnly ? &s_velocityFbo : &s_gbufferFbo;
  bool *allocationFailed = velocityOnly ? &s_velocityAllocFailed : &s_gbufferAllocFailed;
  if (s_gbVelocity.id && (s_gbVelocity.width != s_targetWidth || s_gbVelocity.height != s_targetHeight))
    SceneTargets_DestroyGBuffer();
  if (GfxQuality_Get() < GFX_HIGH && !GfxSettings_NeedsGBuffer())
    return false;
  if (*target) return true;
  if (*allocationFailed || s_sceneSamples > 1 || !TargetValid(renderTex) || !renderTex.depth.id)
    return false;
  int w = s_targetWidth, h = s_targetHeight;
  int normFmt = s_hdrActive ? RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16 : RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
#if defined(GRAPHICS_API_VULKAN)
  int velFmt = 100;  // RLVK_PIXELFORMAT_R16G16F
  int flagFmt = 103; // RLVK_PIXELFORMAT_R8G8_UNORM (2B/px vs 4B/px; only .r/.g used)
#else
  int velFmt = s_hdrActive ? RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16 : RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
  int flagFmt = RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
#endif

  unsigned int fbo = rlLoadFramebuffer();
  if (!fbo) { *allocationFailed = true; return false; }

  const bool allocateMotion = !s_gbVelocity.id;
  unsigned int tNorm = velocityOnly ? 0 : rlLoadTexture(NULL, w, h, normFmt, 1);
  unsigned int tVel  = allocateMotion ? rlLoadTexture(NULL, w, h, velFmt, 1) : s_gbVelocity.id;
  unsigned int tFlag = allocateMotion ? rlLoadTexture(NULL, w, h, flagFmt, 1) : s_gbFlags.id;
  if ((!velocityOnly && !tNorm) || !tVel || !tFlag) goto failed;

  rlEnableFramebuffer(fbo);
  if (!velocityOnly)
    rlFramebufferAttach(fbo, tNorm, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferAttach(fbo, tVel, velocityOnly ? RL_ATTACHMENT_COLOR_CHANNEL0 : RL_ATTACHMENT_COLOR_CHANNEL1,
                      RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferAttach(fbo, tFlag, velocityOnly ? RL_ATTACHMENT_COLOR_CHANNEL1 : RL_ATTACHMENT_COLOR_CHANNEL2,
                      RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferAttach(fbo, renderTex.depth.id, RL_ATTACHMENT_DEPTH,
                      s_depthTextureActive ? RL_ATTACHMENT_TEXTURE2D : RL_ATTACHMENT_RENDERBUFFER, 0);
  rlActiveDrawBuffers(velocityOnly ? 2 : 3);
  bool complete = rlFramebufferComplete(fbo);
  rlDisableFramebuffer();

  if (!complete) goto failed;

  *target = fbo;
  if (!velocityOnly) {
    s_gbNormalRM = (Texture2D){.id = tNorm, .width = w, .height = h, .mipmaps = 1, .format = normFmt};
    SetTextureFilter(s_gbNormalRM, TEXTURE_FILTER_POINT);
    SetTextureWrap(s_gbNormalRM, TEXTURE_WRAP_CLAMP);
  }
  if (allocateMotion) {
    s_gbVelocity = (Texture2D){.id = tVel, .width = w, .height = h, .mipmaps = 1, .format = velFmt};
    s_gbFlags = (Texture2D){.id = tFlag, .width = w, .height = h, .mipmaps = 1, .format = flagFmt};
    SetTextureFilter(s_gbVelocity, TEXTURE_FILTER_POINT);
    SetTextureWrap(s_gbVelocity, TEXTURE_WRAP_CLAMP);
    SetTextureFilter(s_gbFlags, TEXTURE_FILTER_POINT);
    SetTextureWrap(s_gbFlags, TEXTURE_WRAP_CLAMP);
  }
  TraceLog(LOG_INFO, "SceneTargets: %s MRT ready (%dx%d, %d RTs + shared depth)",
           velocityOnly ? "Velocity" : "Thin G-Buffer", w, h, velocityOnly ? 2 : 3);
  return true;

failed:
  SceneTargets_UnloadMrt(fbo);
  if (tNorm) rlUnloadTexture(tNorm);
  if (allocateMotion && tVel) rlUnloadTexture(tVel);
  if (allocateMotion && tFlag) rlUnloadTexture(tFlag);
  *allocationFailed = true;
  TraceLog(LOG_WARNING, "SceneTargets: %s MRT allocation failed (%dx%d)",
           velocityOnly ? "Velocity" : "Thin G-Buffer", w, h);
  return false;
}

static void SceneTargets_EnsurePrePassShaders(void)
{
  if (s_prePassShadersTried) return;
  s_prePassShadersTried = true;
  s_prePassShader = LoadShader("core/shaders/gbuffer_prepass.vs", "core/shaders/gbuffer_prepass.fs");
  if (!ShaderValid(s_prePassShader)) s_prePassShader = (Shader){0};
  else {
    s_prePassShader.locs[SHADER_LOC_MATRIX_MODEL]  = GetShaderLocation(s_prePassShader, "matModel");
    s_prePassShader.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(s_prePassShader, "matNormal");
    s_prePassShader.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(s_prePassShader, "colDiffuse");
    s_prePassShader.locs[SHADER_LOC_VERTEX_TANGENT] = GetShaderLocationAttrib(s_prePassShader, "vertexTangent");
  }
  s_prePassSkinnedShader = LoadShader("core/shaders/gbuffer_prepass_skinned.vs", "core/shaders/gbuffer_prepass.fs");
  if (!ShaderValid(s_prePassSkinnedShader)) s_prePassSkinnedShader = (Shader){0};
  else {
    s_prePassSkinnedShader.locs[SHADER_LOC_MATRIX_MODEL]  = GetShaderLocation(s_prePassSkinnedShader, "matModel");
    s_prePassSkinnedShader.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(s_prePassSkinnedShader, "matNormal");
    s_prePassSkinnedShader.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(s_prePassSkinnedShader, "colDiffuse");
    s_prePassSkinnedShader.locs[SHADER_LOC_VERTEX_TANGENT] = GetShaderLocationAttrib(s_prePassSkinnedShader, "vertexTangent");
  }
}

bool SceneTargets_HasGBuffer(void)
{
  return s_gbufferFbo && s_prePassPopulated && s_gbNormalRM.id != 0;
}

bool SceneTargets_PrePassPopulatedThisFrame(void)
{
  return s_prePassPopulated;
}

bool SceneTargets_BeginPrePass(Camera3D camera)
{
  (void)camera;
  if (s_inScenePass || s_inPrePass || s_worldRefraction) return false;
  s_prePassPopulated = false;
  s_velocityPopulated = false;
  if (!SceneTargets_EnsureGBuffer(false)) return false;
  SceneTargets_EnsurePrePassShaders();

  rlDrawRenderBatchActive();
  rlEnableFramebuffer(s_gbufferFbo);
  rlActiveDrawBuffers(3);
  rlViewport(0, 0, s_targetWidth, s_targetHeight);
  rlClearColor(0, 0, 0, 0);
  rlClearScreenBuffers();
  rlDisableColorBlend();
  rlEnableDepthTest();
  rlEnableDepthMask();
  s_inPrePass = true;
  return true;
}

void SceneTargets_EndPrePass(void)
{
  if (!s_inPrePass || s_inVelocityPass) return;
  rlDrawRenderBatchActive();
  rlEnableColorBlend();
  rlDisableFramebuffer();
  rlViewport(0, 0, GetRenderWidth(), GetRenderHeight());
  s_inPrePass = false;
  s_prePassPopulated = true;
  s_prePassFrame = s_frameSerial + 1;
  s_velocityPopulated = true;
}

bool SceneTargets_BeginVelocityPass(void)
{
  if (s_inScenePass || s_inPrePass || s_worldRefraction || !s_sceneFinished) return false;
  if (!SceneTargets_EnsureGBuffer(true)) return false;
#if !defined(GRAPHICS_API_VULKAN)
  if (!s_velClearShaderTried) {
    s_velClearShaderTried = true;
    s_velClearShader = LoadShader("core/shaders/vel_clear.vs", "core/shaders/vel_clear.fs");
    if (!ShaderValid(s_velClearShader)) s_velClearShader = (Shader){0};
  }
  if (!ShaderValid(s_velClearShader)) return false;
#endif

  s_velocityPopulated = false;
  rlDrawRenderBatchActive();
  rlEnableFramebuffer(s_velocityFbo);
  rlActiveDrawBuffers(2);
  rlViewport(0, 0, s_targetWidth, s_targetHeight);
  rlDisableDepthMask();
  rlDisableColorBlend();
#if defined(GRAPHICS_API_VULKAN)
  // rlvk folds the color clear into the MRT load. The depth mask keeps scene depth intact.
  rlClearColor(0, 0, 0, 0);
  rlClearScreenBuffers();
#else
  rlDisableDepthTest();
  rlMatrixMode(RL_PROJECTION);
  rlPushMatrix();
  rlLoadIdentity();
  rlOrtho(0.0, (double)s_targetWidth, (double)s_targetHeight, 0.0, -1.0, 1.0);
  rlMatrixMode(RL_MODELVIEW);
  rlPushMatrix();
  rlLoadIdentity();
  BeginShaderMode(s_velClearShader);
  DrawRectangle(0, 0, s_targetWidth, s_targetHeight, WHITE);
  rlDrawRenderBatchActive();
  EndShaderMode();
  rlMatrixMode(RL_PROJECTION);
  rlPopMatrix();
  rlMatrixMode(RL_MODELVIEW);
  rlPopMatrix();
#endif

  rlEnableDepthTest();
  s_inPrePass = s_inVelocityPass = true;
  return true;
}

void SceneTargets_EndVelocityPass(void)
{
  if (!s_inVelocityPass) return;
  rlDrawRenderBatchActive();
  rlEnableDepthMask();
  rlEnableColorBlend();
  rlDisableFramebuffer();
  rlViewport(0, 0, GetRenderWidth(), GetRenderHeight());
  s_inPrePass = s_inVelocityPass = false;
  s_velocityPopulated = true;
}

Shader SceneTargets_GetPrePassShader(void)
{
  SceneTargets_EnsurePrePassShaders();
  return s_prePassShader;
}

Shader SceneTargets_GetPrePassSkinnedShader(void)
{
  SceneTargets_EnsurePrePassShaders();
  return s_prePassSkinnedShader;
}

Texture2D SceneTargets_GetGBufferNormalRM(void) { return s_prePassPopulated  ? s_gbNormalRM : (Texture2D){0}; }
Texture2D SceneTargets_GetGBufferVelocity(void) { return s_velocityPopulated ? s_gbVelocity : (Texture2D){0}; }
Texture2D SceneTargets_GetGBufferFlags(void)    { return s_velocityPopulated ? s_gbFlags    : (Texture2D){0}; }

void SceneTargets_PublishCameraMatrices(Matrix currViewProjNoJitter, Matrix prevViewProjNoJitter, bool hasPrev)
{
  s_currViewProjNoJitter = currViewProjNoJitter;
  s_prevViewProjNoJitter = prevViewProjNoJitter;
  s_hasCameraMatrices = true;
  s_hasPrevCameraMatrices = hasPrev;
}

bool SceneTargets_GetCameraMatrices(Matrix *outCurrVP, Matrix *outPrevVP)
{
  if (!s_hasCameraMatrices) return false;
  if (outCurrVP) *outCurrVP = s_currViewProjNoJitter;
  if (outPrevVP) *outPrevVP = s_hasPrevCameraMatrices ? s_prevViewProjNoJitter : s_currViewProjNoJitter;
  return s_hasPrevCameraMatrices;
}

void VFXRender_BeginPass(VFXRenderPass pass)
{
  if (pass == VFX_RENDER_PASS_EMISSION)
    SceneTargets_BeginVFXEmission();
  else
    SceneTargets_BeginVFXBody();
}

void VFXRender_EndPass(void)
{
  SceneTargets_EndVFXLayer();
}

bool VFXRender_AppearanceDrawsPass(VFXResolvedAppearance appearance,
                                   VFXRenderPass pass)
{
  return pass == VFX_RENDER_PASS_EMISSION
             ? VFXResolvedAppearance_UsesEmission(appearance)
             : VFXResolvedAppearance_UsesBody(appearance);
}

const char *VFXRender_OutputDefines(VFXSurfaceMode surface)
{
  switch (surface)
  {
  case VFX_SURFACE_ADDITIVE:
    return "#define OUTPUT_EMISSION 1\n";
  case VFX_SURFACE_PREMULTIPLIED:
    return "#define OUTPUT_PREMULTIPLIED 1\n";
  case VFX_SURFACE_ALPHA:
  default:
    return "#define OUTPUT_BODY 1\n";
  }
}

VFXContrastLayer VFXRender_ContrastLayer(VFXRenderPass pass)
{
  return pass == VFX_RENDER_PASS_EMISSION
             ? VFX_CONTRAST_EMISSION
             : VFX_CONTRAST_BODY;
}

VFXRenderScope VFXRender_BeginDraw(VFXRenderPass pass,
                                   VFXSurfaceMode surface,
                                   bool depthWrite)
{
  if (!TargetValid(renderTex)) return (VFXRenderScope){0};
  VFXRenderScope scope = {true, depthWrite, pass, surface};
  VFXRender_BeginPass(pass);
  if (depthWrite)
    rlEnableDepthMask();
  else
    rlDisableDepthMask();
  BeginBlendMode(surface == VFX_SURFACE_ADDITIVE
                     ? BLEND_ADDITIVE
                     : (surface == VFX_SURFACE_PREMULTIPLIED
                            ? BLEND_ALPHA_PREMULTIPLY
                            : BLEND_ALPHA));
  return scope;
}

VFXRenderScope VFXRender_BeginAppearance(VFXRenderPass pass,
                                         VFXAppearanceId appearanceId,
                                         VFXResolvedAppearance legacy,
                                         bool depthWrite,
                                         VFXResolvedAppearance *outResolved)
{
  VFXResolvedAppearance resolved = VFXAppearance_Resolve(appearanceId, legacy);
  if (outResolved != NULL)
    *outResolved = resolved;
  if (!VFXRender_AppearanceDrawsPass(resolved, pass))
    return (VFXRenderScope){0};
  VFXSurfaceMode passSurface = resolved.surface;
  return VFXRender_BeginDraw(pass, passSurface, depthWrite);
}

void VFXRender_EndDraw(VFXRenderScope *scope)
{
  if (scope == NULL || !scope->active)
    return;
  rlDrawRenderBatchActive();
  EndBlendMode();
  rlEnableDepthMask();
  VFXRender_EndPass();
  scope->active = false;
}

Rectangle SceneTargets_WindowRectToTarget(Rectangle windowRect)
{
  const float sx = (GetScreenWidth() > 0 && s_targetWidth > 0)
                       ? (float)s_targetWidth / (float)GetScreenWidth()
                       : 1.0f;
  const float sy = (GetScreenHeight() > 0 && s_targetHeight > 0)
                       ? (float)s_targetHeight / (float)GetScreenHeight()
                       : 1.0f;
  return (Rectangle){windowRect.x * sx, windowRect.y * sy,
                     windowRect.width * sx, windowRect.height * sy};
}

void SceneTargets_RequestSoftDepthRegion(Rectangle region)
{
  if (!isfinite(region.x) || !isfinite(region.y) || !isfinite(region.width) ||
      !isfinite(region.height) || region.width <= 0 || region.height <= 0 ||
      s_targetWidth <= 0 || s_targetHeight <= 0) return;
  const double margin = 48.0;
  if (region.x >= s_targetWidth + margin || region.y >= s_targetHeight + margin ||
      (double)region.x + region.width <= -margin || (double)region.y + region.height <= -margin) return;
  s_depthRequested = true;
}

void SceneTargets_RequestSceneSnapshot(void)
{
  s_sceneSnapshotRequested = true;
  /* Refraction can also consume linear scene depth. */
  s_depthRequested = true;
}

static RenderTexture2D LoadSceneSnapshotTarget(int width, int height, int format)
{
  RenderTexture2D target = LoadColorOnlyTarget(width, height, format);
  ConfigureTarget(target, TEXTURE_FILTER_BILINEAR);
  return target;
}

void SceneTargets_SnapshotScene(void)
{
  if (!s_sceneSnapshotRequested || s_inScenePass || s_inPrePass || s_worldRefraction || !s_sceneFinished)
    return;
  s_sceneSnapshotRequested = false;
  if (renderTex.id == 0 || renderTex.texture.id == 0)
    return;

  const int w = renderTex.texture.width;
  const int h = renderTex.texture.height;
  if (!TargetValid(s_sceneSnapshot) && !s_snapshotAllocationFailed) {
    s_sceneSnapshot = LoadSceneSnapshotTarget(w, h, renderTex.texture.format);
    s_snapshotAllocationFailed = !TargetValid(s_sceneSnapshot);
  }
  if (!TargetValid(s_sceneSnapshot)) return;

  SceneTargets_BeginAuxTarget(s_sceneSnapshot);
  rlDisableColorBlend();
  DrawTextureRec(renderTex.texture,
                 (Rectangle){0, 0, (float)w, -(float)h}, (Vector2){0, 0}, WHITE);
  rlDrawRenderBatchActive();
  rlEnableColorBlend();
  SceneTargets_EndAuxTarget();
  s_sceneSnapshotValid = true;
}

Texture2D SceneTargets_GetSceneSnapshotTexture(void) {
  return s_sceneSnapshotValid ? s_sceneSnapshot.texture : (Texture2D){0};
}

bool SceneTargets_NeedsBackgroundLuma(void)
{
  if (!TargetValid(s_bgLuma) || !ShaderValid(s_bgLumaShader)) return false;
  if (s_bgLumaValid && s_lumaSerial == s_frameSerial) return false;
  const bool probeActive = RenderTargetProbe_MatchesFrame(s_probeFrame);
  if (!s_bgLumaValid || probeActive || s_forceLuma)
    return true;
  if (s_bgLumaIdleFrames > BG_LUMA_KEEPALIVE_FRAMES ||
      s_lumaThrottleSerial == s_frameSerial)
    return false;
  if (s_bgLumaThrottled) return true;
  /* Keep the alternate-frame phase across probes and wakeups. Record the
   * skipped frame so repeated queries leave that decision intact. */
  s_lumaThrottleSerial = s_frameSerial;
  s_bgLumaThrottled = true;
  return false;
}

bool SceneTargets_NeedsMidFrameBackgroundLuma(void)
{
  // Avoid splitting fb=1 mid-3D-pass when only post-scene auto-exposure consumes luma.
  if (s_vfxLumaIdleFrames > BG_LUMA_KEEPALIVE_FRAMES) return false;
  return SceneTargets_NeedsBackgroundLuma();
}

void SceneTargets_CaptureBackgroundLuma(void)
{
  if (!TargetValid(renderTex) || s_inPrePass || s_worldRefraction || (!s_inScenePass && !s_sceneFinished) ||
      !SceneTargets_NeedsBackgroundLuma()) return;
  const int lw = s_bgLuma.texture.width, lh = s_bgLuma.texture.height;
  const int sw = renderTex.texture.width, sh = renderTex.texture.height;
  if (lw <= 0 || lh <= 0 || sw <= 0 || sh <= 0)
    return;

  const bool probeActive = RenderTargetProbe_MatchesFrame(s_probeFrame);
  if (s_bgLumaValid && !probeActive && !s_forceLuma) s_bgLumaThrottled = false;
  s_forceLuma = false;

  SceneTargets_BeginAuxTarget(s_bgLuma);
  BeginShaderMode(s_bgLumaShader);
  if (s_bgLumaHDRLoc >= 0) {
    const float hdr = s_hdrMetering && s_expMeterLoc >= 0 ? 1.0f : 0.0f;
    SetShaderValue(s_bgLumaShader, s_bgLumaHDRLoc, &hdr, SHADER_UNIFORM_FLOAT);
  }
  if (s_bgLumaTexelLoc >= 0)
  {
    float texel[2] = {1.0f / (float)sw, 1.0f / (float)sh};
    SetShaderValue(s_bgLumaShader, s_bgLumaTexelLoc, texel, SHADER_UNIFORM_VEC2);
  }
  if (s_bgLumaDstTexelLoc >= 0) {
    const float dstTexel[2] = {1.0f / (float)lw, 1.0f / (float)lh};
    SetShaderValue(s_bgLumaShader, s_bgLumaDstTexelLoc, dstTexel, SHADER_UNIFORM_VEC2);
  }
  rlDisableColorBlend();
  DrawTexturePro(renderTex.texture,
                 (Rectangle){0, 0, (float)sw, -(float)sh},
                 (Rectangle){0, 0, (float)lw, (float)lh},
                 (Vector2){0, 0}, 0.0f, WHITE);
  rlDrawRenderBatchActive();
  rlEnableColorBlend();
  EndShaderMode();
  SceneTargets_EndAuxTarget();

  s_bgLumaValid = true;
  s_lumaSerial = s_frameSerial;
}

Texture2D SceneTargets_GetBackgroundLuma(void)
{
  if (s_bgLumaIdleFrames > BG_LUMA_KEEPALIVE_FRAMES) s_forceLuma = true;
  s_bgLumaIdleFrames = 0;
  s_vfxLumaIdleFrames = 0;
  return s_bgLumaValid && s_frameSerial - s_lumaSerial <= 1u ? s_bgLuma.texture : (Texture2D){0};
}

Texture2D SceneTargets_GetPostBackgroundLuma(void)
{
  if (s_bgLumaIdleFrames > BG_LUMA_KEEPALIVE_FRAMES) s_forceLuma = true;
  s_bgLumaIdleFrames = 0;
  return s_bgLumaValid && s_frameSerial - s_lumaSerial <= 1u ? s_bgLuma.texture : (Texture2D){0};
}

unsigned long long SceneTargets_GetBackgroundLumaSerial(void)
{
  return (unsigned long long)s_lumaSerial;
}

static void SceneTargets_PrimeExposure(void)
{
  s_primeExposure = true;
  s_exposureUpdated = false;
  s_exposureAccumDt = 0.0f;
  s_bgLumaValid = s_bgLumaThrottled = false;
  s_forceLuma = true;
}

void SceneTargets_SetHDRMetering(bool enabled)
{
  if (s_hdrMetering == enabled) return;
  s_hdrMetering = enabled;
  SceneTargets_PrimeExposure();
}

void SceneTargets_UpdateExposure(float dt, float targetGrey, float minExposure,
                                 float speedDown, float speedUp)
{
  if (!s_exposureReady || !ShaderValid(s_exposureShader) || !s_bgLumaValid ||
      !s_sceneFinished || s_inScenePass || s_inPrePass || s_worldRefraction) return;
  if (s_exposureUpdated && s_exposureSerial == s_frameSerial) return;
  if (s_frameSerial - s_lumaSerial > 1u) return;
  if (!isfinite(dt) || dt < 0.0f || (dt == 0.0f && !s_primeExposure) ||
      !isfinite(targetGrey) || targetGrey <= 0.0f ||
      !isfinite(minExposure) || !isfinite(speedDown) || !isfinite(speedUp)) return;
  minExposure = fmaxf(0.0f, fminf(1.0f, minExposure));
  speedDown = fmaxf(0.0f, speedDown);
  speedUp = fmaxf(0.0f, speedUp);

  const bool probeActive = RenderTargetProbe_MatchesFrame(s_probeFrame == 0 ? INT_MAX : s_probeFrame - 1);
  if (s_exposureUpdated && !probeActive && s_lumaSerial != s_frameSerial) {
    // Account for a skipped meter frame once, even if two consumers request it.
    s_exposureSerial = s_frameSerial;
    s_exposureAccumDt = fminf(s_exposureAccumDt + dt, 0.25f);
    return;
  }

  // Kẹp dt để tránh nhảy sáng đột ngột sau khi khựng frame hoặc chuyển map
  float safeDt = fmaxf(0.0f, fminf(dt + s_exposureAccumDt, 0.25f));
  s_exposureAccumDt = 0.0f;
  const int dst = 1 - s_exposureCur;

  SceneTargets_BeginAuxTarget(s_exposure[dst]);
  BeginShaderMode(s_exposureShader);
  if (s_expMeterLoc >= 0) {
    const float meter[2] = {s_hdrMetering && s_bgLumaHDRLoc >= 0 ? 1.0f : 0.0f,
                            s_primeExposure ? 1.0f : 0.0f};
    SetShaderValue(s_exposureShader, s_expMeterLoc, meter, SHADER_UNIFORM_VEC2);
  }
  float sz[2] = {(float)s_bgLuma.texture.width, (float)s_bgLuma.texture.height};
  if (s_expLocLuma >= 0)
    SetShaderValueTexture(s_exposureShader, s_expLocLuma, s_bgLuma.texture);
  if (s_expLocSize >= 0)
    SetShaderValue(s_exposureShader, s_expLocSize, sz, SHADER_UNIFORM_VEC2);
  if (s_expLocDt >= 0)
    SetShaderValue(s_exposureShader, s_expLocDt, &safeDt, SHADER_UNIFORM_FLOAT);
  if (s_expLocGrey >= 0)
    SetShaderValue(s_exposureShader, s_expLocGrey, &targetGrey, SHADER_UNIFORM_FLOAT);
  if (s_expLocMin >= 0)
    SetShaderValue(s_exposureShader, s_expLocMin, &minExposure, SHADER_UNIFORM_FLOAT);
  if (s_expLocDown >= 0)
    SetShaderValue(s_exposureShader, s_expLocDown, &speedDown, SHADER_UNIFORM_FLOAT);
  if (s_expLocUp >= 0)
    SetShaderValue(s_exposureShader, s_expLocUp, &speedUp, SHADER_UNIFORM_FLOAT);
  rlDisableColorBlend();
  DrawTexturePro(s_exposure[s_exposureCur].texture,
                 (Rectangle){0, 0, 1, -1}, (Rectangle){0, 0, 1, 1},
                 (Vector2){0, 0}, 0.0f, WHITE);
  rlDrawRenderBatchActive();
  rlEnableColorBlend();
  EndShaderMode();
  SceneTargets_EndAuxTarget();

  s_exposureCur = dst;
  s_primeExposure = false;
  s_exposureUpdated = true;
  s_exposureSerial = s_frameSerial;
}

Texture2D SceneTargets_GetExposureTexture(void)
{
  if (s_bgLumaIdleFrames > BG_LUMA_KEEPALIVE_FRAMES) s_forceLuma = true;
  s_bgLumaIdleFrames = 0;
  return s_exposureReady && s_exposureUpdated && TargetValid(s_bgLuma) ? s_exposure[s_exposureCur].texture : (Texture2D){0};
}

void SceneTargets_SnapshotDepth(void)
{
  if (!s_depthRequested || !s_sceneFinished || s_inScenePass || s_inPrePass || s_worldRefraction) return;
  if (s_depthValid && s_depthSerial == s_frameSerial) return;
  s_depthRequested = false;
  bool nativeDepth = s_fullResolutionDepth || s_nativeDepthRequested;
  s_nativeDepthRequested = false;
  if (s_lastNativeDepth != nativeDepth) {
    s_lastNativeDepth = nativeDepth;
    s_depthResizeFailed = s_depthAllocationFailed = false;
  }
  if (!s_depthTextureActive) return;
  Shader copy = depthCopyShader;
  bool useCameraShader = false;
  if (s_sceneCameraValid) {
    if (!s_cameraDepthShaderTried) {
      s_cameraDepthShaderTried = true;
      cameraDepthCopyShader = LoadSceneShader("post_process/shaders/depth_copy_camera.fs");
      if (ShaderValid(cameraDepthCopyShader)) {
        s_cameraDepthNearLoc = GetShaderLocation(cameraDepthCopyShader,"u_near");
        s_cameraDepthFarLoc = GetShaderLocation(cameraDepthCopyShader,"u_far");
        s_cameraDepthOrthoLoc = GetShaderLocation(cameraDepthCopyShader,"u_orthographic");
        if (s_cameraDepthNearLoc<0 || s_cameraDepthFarLoc<0 || s_cameraDepthOrthoLoc<0) {
          UnloadShader(cameraDepthCopyShader); cameraDepthCopyShader=(Shader){0};
        }
      }
    }
    if (ShaderValid(cameraDepthCopyShader)) {
      copy = cameraDepthCopyShader;
      useCameraShader = true;
    } else if (s_sceneCamera.camera.projection == CAMERA_PERSPECTIVE && ShaderValid(depthCopyShader)) {
      /* Fallback to perspective depth_copy.fs when depth_copy_camera.fs is unavailable. */
      copy = depthCopyShader;
    } else {
      return;
    }
  }
  if (!ShaderValid(copy)) return;
  int div = nativeDepth ? 1 : SOFT_DEPTH_DOWNSCALE;
  int w = DivUp(s_targetWidth,div), h = DivUp(s_targetHeight,div);

  /* Rotate 2-slot ping-pong so previous frame's linear depth remains readable for temporal reprojection. */
  int dstIdx = (s_depthValid && TargetValid(prevDepthTex[s_depthCur])) ? (1 - s_depthCur) : s_depthCur;
  if ((!TargetValid(prevDepthTex[dstIdx]) || prevDepthTex[dstIdx].texture.width!=w || prevDepthTex[dstIdx].texture.height!=h)
      && !s_depthResizeFailed) {
    RenderTexture2D next=LoadLinearDepthTarget(w,h);
    if (TargetValid(next)) { DestroyTarget(&prevDepthTex[dstIdx]); prevDepthTex[dstIdx]=next; }
    else s_depthResizeFailed=true;
  }
  /* On full-res allocation failure keep the previous half-res target, or
   * allocate a half-res fallback once if there was no target yet. */
  if (!TargetValid(prevDepthTex[dstIdx]) && nativeDepth && !s_depthAllocationFailed) {
    prevDepthTex[dstIdx]=LoadLinearDepthTarget(DivUp(s_targetWidth,SOFT_DEPTH_DOWNSCALE),DivUp(s_targetHeight,SOFT_DEPTH_DOWNSCALE));
    s_depthAllocationFailed=!TargetValid(prevDepthTex[dstIdx]);
  }
  if (!TargetValid(prevDepthTex[dstIdx]) || !SceneTargets_PrepareRawDepth()) return;

  SceneTargets_BeginAuxTarget(prevDepthTex[dstIdx]);
  BeginShaderMode(copy);
  if (useCameraShader) {
    float ortho=s_sceneCamera.camera.projection==CAMERA_ORTHOGRAPHIC ? 1.0f : 0.0f;
    SetShaderValue(copy,s_cameraDepthNearLoc,&s_sceneCamera.nearPlane,SHADER_UNIFORM_FLOAT);
    SetShaderValue(copy,s_cameraDepthFarLoc,&s_sceneCamera.farPlane,SHADER_UNIFORM_FLOAT);
    SetShaderValue(copy,s_cameraDepthOrthoLoc,&ortho,SHADER_UNIFORM_FLOAT);
  } else {
    float nearVal = s_sceneCameraValid ? s_sceneCamera.nearPlane : s_clipNear;
    float farVal  = s_sceneCameraValid ? s_sceneCamera.farPlane  : s_clipFar;
    if (depthCopyNearLoc >= 0) SetShaderValue(copy, depthCopyNearLoc, &nearVal, SHADER_UNIFORM_FLOAT);
    if (depthCopyFarLoc >= 0)  SetShaderValue(copy, depthCopyFarLoc, &farVal, SHADER_UNIFORM_FLOAT);
  }
  rlDisableColorBlend();
  DrawTexturePro(renderTex.depth,
                 (Rectangle){0, 0, (float)s_targetWidth, -(float)s_targetHeight},
                 (Rectangle){0, 0, (float)prevDepthTex[dstIdx].texture.width, (float)prevDepthTex[dstIdx].texture.height},
                 (Vector2){0, 0}, 0.0f, WHITE);
  rlDrawRenderBatchActive();
  rlEnableColorBlend();
  EndShaderMode();
  SceneTargets_EndAuxTarget();

  if (s_depthValid && dstIdx != s_depthCur && TargetValid(prevDepthTex[s_depthCur]) &&
      s_frameSerial - s_depthSerial == 1u &&
      prevDepthTex[dstIdx].texture.width == prevDepthTex[s_depthCur].texture.width &&
      prevDepthTex[dstIdx].texture.height == prevDepthTex[s_depthCur].texture.height) {
    s_prevDepthValid = true;
    s_prevDepthSerial = s_depthSerial;
    s_prevSnapshotCameraValid = s_snapshotCameraValid;
    if (s_snapshotCameraValid) s_prevSnapshotCamera = s_snapshotCamera;
  } else {
    s_prevDepthValid = false;
    s_prevSnapshotCameraValid = false;
  }

  s_depthCur = dstIdx;
  s_depthValid = true;
  s_depthSerial = s_frameSerial;
  s_snapshotCameraValid = s_sceneCameraValid;
  if (s_sceneCameraValid) s_snapshotCamera = s_sceneCamera;
}

void SceneTargets_RequestDepth(void) { s_depthRequested = true; }
void SceneTargets_RequestFullResolutionDepth(void)
{
  s_nativeDepthRequested = s_depthRequested = true;
}

void SceneTargets_SetFullResolutionDepth(bool enabled)
{
  if (s_fullResolutionDepth==enabled) return;
  s_fullResolutionDepth=enabled;
  s_depthResizeFailed=s_depthAllocationFailed=false;
  s_depthRequested=true;
}

static bool SceneTargets_FiniteMatrix(Matrix matrix)
{
  float m[16];
  memcpy(m, &matrix, sizeof m);
  bool nonzero = false;
  for (int i = 0; i < 16; ++i) {
    if (!isfinite(m[i])) return false;
    nonzero |= m[i] != 0.0f;
  }
  return nonzero;
}

static bool SceneTargets_CameraCut(const SceneDepthCamera *a, const SceneDepthCamera *b)
{
  if (a->camera.projection != b->camera.projection || a->nearPlane != b->nearPlane ||
      a->farPlane != b->farPlane) return true;
  const Camera3D *c = &a->camera, *p = &b->camera;
  if (fabsf(c->fovy - p->fovy) > 0.2f * p->fovy) return true;
  Vector3 v = Vector3Subtract(c->target,c->position);
  Vector3 old = Vector3Subtract(p->target,p->position);
  float vv = Vector3LengthSqr(v), oo = Vector3LengthSqr(old);
  if (!(vv > 1e-10f) || !(oo > 1e-10f) || !isfinite(vv) || !isfinite(oo)) return true;
  v = Vector3Scale(v, 1.0f/sqrtf(vv)); old = Vector3Scale(old,1.0f/sqrtf(oo));
  if (v.x*old.x + v.y*old.y + v.z*old.z < 0.9063078f) return true; // 25 degrees
  float limit = fmaxf(2.0f, 0.35f * sqrtf(oo));
  return Vector3LengthSqr(Vector3Subtract(c->position,p->position)) > limit*limit;
}

bool SceneTargets_SetDepthCamera(const SceneDepthCamera *value)
{
  if (!s_inScenePass || !value || !isfinite(value->nearPlane) || !isfinite(value->farPlane) ||
      value->nearPlane<=0 || value->farPlane<=value->nearPlane ||
      (value->camera.projection!=CAMERA_ORTHOGRAPHIC && value->camera.projection!=CAMERA_PERSPECTIVE)) return false;
  /* Matrix is in raylib's GL clip-space convention, not Vulkan-remapped. */
  if (!SceneTargets_FiniteMatrix(value->inverseViewProjection)) return false;
  const Camera3D *c=&value->camera;
  if (!isfinite(c->position.x)||!isfinite(c->position.y)||!isfinite(c->position.z)||
      !isfinite(c->target.x)||!isfinite(c->target.y)||!isfinite(c->target.z)||
      !isfinite(c->up.x)||!isfinite(c->up.y)||!isfinite(c->up.z)||!isfinite(c->fovy)||c->fovy<=0) return false;
  if (c->projection == CAMERA_PERSPECTIVE && c->fovy >= 180.0f) return false;
  Vector3 forward = Vector3Subtract(c->target, c->position);
  float basis = Vector3LengthSqr(Vector3CrossProduct(forward, c->up));
  if (!isfinite(basis) || basis <= 1e-12f) return false;
  // Use consecutive scene cameras even when no depth consumer requested a snapshot.
  if (s_hdrMetering && s_sceneCamera.camera.fovy > 0.0f &&
      SceneTargets_CameraCut(value, &s_sceneCamera))
    SceneTargets_PrimeExposure();
  s_sceneCamera=*value; s_sceneCameraValid=true;
  s_softReprojectionMode=0;
  if (s_depthValid && s_frameSerial - s_depthSerial == 1u) {
    if (!s_snapshotCameraValid || SceneTargets_CameraCut(value,&s_snapshotCamera)) {
      SceneTargets_InvalidateDepthHistory();
    } else if (s_softReprojectionEnabled &&
               memcmp(&value->inverseViewProjection, &s_snapshotCamera.inverseViewProjection,
                      sizeof(Matrix)) != 0) {
      Matrix previousVP = MatrixInvert(s_snapshotCamera.inverseViewProjection);
      // raymath multiplication convention: first current inverse VP, then previous VP.
      Matrix clipToClip = MatrixMultiply(value->inverseViewProjection, previousVP);
      if (SceneTargets_FiniteMatrix(previousVP) && SceneTargets_FiniteMatrix(clipToClip)) {
        s_softReprojection = clipToClip;
        s_softReprojectionMode = 3;
        // Pure TAA jitter changes only the homogeneous X/Y offset. Avoid a
        // matrix multiply and second depth conversion at each particle pixel.
        float16 m = MatrixToFloatV(clipToClip);
        for (int i = 0; i < 16; ++i) {
          if (i == 12 || i == 13) continue;
          if (fabsf(m.v[i] - (i % 5 == 0 ? 1.0f : 0.0f)) > 1e-5f) {
            s_softReprojectionMode = 1;
            break;
          }
        }
      } else SceneTargets_InvalidateDepthHistory();
    }
  }
  return true;
}

bool SceneTargets_GetCurrentDepthCamera(SceneDepthCamera *out)
{
  if (!out || !s_snapshotCameraValid || !SceneTargets_GetCurrentDepthTexture().id) return false;
  *out=s_snapshotCamera; return true;
}

bool SceneTargets_CanRunPostPass(void)
{
  return TargetValid(renderTex) && s_sceneFinished && !s_inScenePass && !s_inPrePass && !s_worldRefraction;
}

void SceneTargets_InvalidateDepthHistory(void)
{
  s_depthValid = false;
  s_prevDepthValid = false;
  s_snapshotCameraValid = s_prevSnapshotCameraValid = false;
  s_depthRequested = true;
  s_softReprojectionMode = 0;
}

void SceneTargets_InvalidateViewHistory(void)
{
  SceneTargets_InvalidateDepthHistory();
  s_hasCameraMatrices = s_hasPrevCameraMatrices = false;
  s_prePassPopulated = s_velocityPopulated = false;
  s_sceneSnapshotValid = false;
  if (s_hdrMetering) {
    SceneTargets_PrimeExposure();
    return;
  }
  // Do not expose another map's background contrast to new effects. Keep the
  // exposure adaptation value itself, but require fresh metering.
  s_bgLumaValid = false;
  s_bgLumaThrottled = false;
  s_forceLuma = true;
}

static bool HasCurrentDepth(void)
{
  return s_depthValid && TargetValid(prevDepthTex[s_depthCur]) &&
         s_frameSerial - s_depthSerial == (s_inScenePass ? 1u : 0u);
}

Texture2D SceneTargets_GetDepthTexture(void)
{
  /* Legacy consumers may sample while rendering and queue the next snapshot. */
  s_depthRequested = true;
  return HasCurrentDepth() ? prevDepthTex[s_depthCur].texture : (Texture2D){0};
}

Texture2D SceneTargets_GetCurrentDepthTexture(void)
{
  return s_sceneFinished && !s_inScenePass && HasCurrentDepth()
             ? prevDepthTex[s_depthCur].texture : (Texture2D){0};
}

Texture2D SceneTargets_GetPreviousDepthTexture(void)
{
  int prevIdx = 1 - s_depthCur;
  return s_sceneFinished && !s_inScenePass && s_prevDepthValid &&
         TargetValid(prevDepthTex[prevIdx]) && s_frameSerial - s_prevDepthSerial == 1u
             ? prevDepthTex[prevIdx].texture : (Texture2D){0};
}

bool SceneTargets_GetPreviousDepthCamera(SceneDepthCamera *out)
{
  if (!out || !s_prevSnapshotCameraValid || !SceneTargets_GetPreviousDepthTexture().id)
    return false;
  *out = s_prevSnapshotCamera;
  return true;
}

bool SceneTargets_HasSceneSnapshotRequest(void)
{
  return s_sceneSnapshotRequested;
}

Texture2D SceneTargets_GetSceneTexture(void) { return renderTex.texture; }
unsigned int SceneTargets_GetFramebufferId(void) { return renderTex.id; }
bool SceneTargets_PrepareRawDepth(void)
{
  if (!s_depthTextureActive || !s_sceneFinished || s_inScenePass || s_inPrePass || s_worldRefraction)
    return false;
#if defined(GRAPHICS_API_VULKAN)
  if (s_depthSampleOnDemand)
    return rlvkRefreshFramebufferDepthTexture(renderTex.id);
#endif
  return true;
}
Texture2D SceneTargets_GetRawDepthTexture(void) { return s_depthTextureActive ? renderTex.depth : (Texture2D){0}; }

void SceneTargets_InvalidateSoftShaderCache(void)
{
  s_softCacheCount = 0;
  s_softCacheNext = 0;
}

bool SceneTargets_CanBindSoftDepth(void)
{
  return HasCurrentDepth() || s_farDepth.id != 0;
}

void SceneTargets_BindDepthForSoftParticles(Shader shader, int textureSlot)
{
  if (!TargetValid(renderTex) || !ShaderValid(shader) || textureSlot <= 0) return;
  SoftParticleShaderCacheEntry *locs = GetSoftParticleLocs(shader);
  if (locs == NULL) return;
  const SceneDepthCamera *dc = s_inScenePass ? (s_sceneCameraValid?&s_sceneCamera:NULL) :
                               (s_snapshotCameraValid && HasCurrentDepth()?&s_snapshotCamera:NULL);
  float nearVal=dc?dc->nearPlane:s_clipNear;
  float farVal=dc?dc->farPlane:s_clipFar;
  if (locs->nearLoc>=0 && locs->nearValue!=nearVal) {
    SetShaderValue(shader,locs->nearLoc,&nearVal,SHADER_UNIFORM_FLOAT);locs->nearValue=nearVal;
  }
  if (locs->farLoc>=0 && locs->farValue!=farVal) {
    SetShaderValue(shader,locs->farLoc,&farVal,SHADER_UNIFORM_FLOAT);locs->farValue=farVal;
  }

  if (locs->depthLoc >= 0) s_depthRequested = true;
  bool hasDepth = HasCurrentDepth();
  float ortho = dc && dc->camera.projection == CAMERA_ORTHOGRAPHIC ? 1.0f : 0.0f;
  int mode = hasDepth ? (s_inScenePass ? s_softReprojectionMode : 0) : 2;
  // Custom shaders lacking the new reprojection interface keep their old UV path.
  if ((mode == 1 || mode == 3) && locs->reprojectionLoc < 0) mode = 0;
  if (locs->orthoLoc >= 0 && locs->orthoValue != ortho) {
    SetShaderValue(shader,locs->orthoLoc,&ortho,SHADER_UNIFORM_FLOAT);locs->orthoValue=ortho;
  }
  if (locs->modeLoc >= 0 && locs->modeValue != mode) {
    SetShaderValue(shader,locs->modeLoc,&mode,SHADER_UNIFORM_INT);locs->modeValue=mode;
  }
  if ((mode == 1 || mode == 3) && locs->modeLoc >= 0 && locs->reprojectionLoc >= 0 &&
      (!locs->reprojectionUploaded || locs->reprojectionSerial != s_frameSerial)) {
    SetShaderValueMatrix(shader,locs->reprojectionLoc,s_softReprojection);
    locs->reprojectionSerial=s_frameSerial; locs->reprojectionUploaded=true;
  }
  Texture2D depth = hasDepth ? prevDepthTex[s_depthCur].texture : s_farDepth;
  if (!depth.id) return;

  if (locs->depthLoc >= 0)
  {
    SetShaderValue(shader, locs->depthLoc, &textureSlot, SHADER_UNIFORM_INT);
    rlActiveTextureSlot(textureSlot);
    rlEnableTexture(depth.id);
    rlActiveTextureSlot(0);
  }

  if (locs->resLoc >= 0)
  {
    Vector2 res = {(float)renderTex.texture.width, (float)renderTex.texture.height};
    SetShaderValue(shader, locs->resLoc, &res, SHADER_UNIFORM_VEC2);
  }
}

void SceneTargets_UnbindSoftParticleDepth(int textureSlot)
{
  if (textureSlot <= 0) return;
  /* Flush while the manually assigned sampler is still bound. */
  rlDrawRenderBatchActive();
  rlActiveTextureSlot(textureSlot);
  rlDisableTexture();
  rlActiveTextureSlot(0);
}
