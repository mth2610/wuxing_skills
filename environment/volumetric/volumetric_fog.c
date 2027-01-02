#include "environment/volumetric/volumetric_fog.h"
#include "environment/volumetric/volumetric_fog_distance.h"
#include "environment/volumetric/volumetric_fog_quality.h"
#include "environment/volumetric/volumetric_render_internal.h"
#include "environment/volumetric/fog_blue_noise.h"
#include "environment/environment_system.h"
#include "environment/atmosphere_lut.h"
#include "environment/env_shadow.h"
#include "post_process/scene_targets.h"
#include "core/gfx_quality.h"
#include "core/shading/shader_preprocessor.h"
#include "core/time_fx.h"
#include "core/tuning.h"
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "environment/volumetric/volumetric_fog_volume.inl"
extern void rlvkPassMark(const char *label) __attribute__((weak));
#define PASS_MARK(label) do { if (rlvkPassMark) rlvkPassMark(label); } while (0)

static bool s_enabled = true;
static bool s_ready = false;
static float s_tuningEnabled = 1.0f;
static bool s_tuningRegistered = false;
static float s_godRayIntensity = 1.0f;
static float s_distantCoverage = 1.0f;

static int s_lowWidth = 0;
static int s_lowHeight = 0;
static int s_failedWidth, s_failedHeight, s_retryFrames, s_historyRetry;
static bool s_targetHdrRequested;

static FogRenderMode s_fogRenderMode = FOG_MODE_HEIGHT;

/* P2.4: 2-slot ping-pong target; slot 1 allocated lazily only when temporal is enabled. */
static RenderTexture2D s_volumetricTarget[2];
static int             s_volCur = 0;
static bool            s_temporalEnabled = true;
static bool            s_volHistoryValid = false;
static unsigned int    s_temporalFrameIdx = 0;
static Shader          s_raymarchShader;
static Shader          s_compositeShader;
static Shader          s_heightFogCompositeShader;
static Shader          s_heightFogShader;
static int             s_locHfCompDepthFar, s_locHfCompFullDepth, s_locHfCompLowTexel, s_locHfCompDepthThreshold;
static int             s_locHfCompAerialEnabled;
static int             s_locHfCompSkyLut, s_locHfCompBakedSky, s_locHfCompHasSkyLut, s_locHfCompHasBakedSky;
static int             s_locHfCompInvVP, s_locHfCompCamPos, s_locHfCompViewFwd, s_locHfCompOrtho;
static int             s_locHfCompSunDir, s_locHfCompSunColor, s_locHfCompSkyAmb, s_locHfCompHaze;
static int             s_locHfCompAtmoParams, s_locHfCompAerialRange;
static Texture2D       s_jitterTex;

// Uniform locations — height fog
static int s_locHfInvViewProj;
static int s_locHfOrthographic, s_locHfDepthFar;
static int s_locHfCamPos;
static int s_locHfViewForward;
static int s_locHfSunDir;
static int s_locHfSunColor;
static int s_locHfFogColor;
static int s_locHfFogDensity;
static int s_locHfFogStart;
static int s_locHfFogFocus;
static int s_locHfFogForward;
static int s_locHfFogSpan;
static int s_locHfDistantCoverage;
static int s_locHfMaxDist;
static int s_locHfHeightFalloff;
static int s_locHfBaseAltitude;
static int s_locHfSigmoidEnabled;
static int s_locHfSigmoidParams;
static int s_locHfMieAnisotropy;
static int s_locHfGodRayIntensity;
static int s_locHfVolumeCount;
static int s_locHfVolPosShape;
static int s_locHfVolExtentsDense;
static int s_locHfVolColorSoft;
static int s_locHfVolAdvect;
static int s_locHfWindTravel;
static int s_locHfLayerVariation;
static int s_locHfVolEmit;
static int s_locHfVolOptics;
static int s_locHfVolYBounds;
static int s_locHfVolTime;
static int s_locHfCarverCount;
static int s_locHfCarvA, s_locHfCarvB, s_locHfCarvC, s_locHfCarvD;

// Uniform locations — raymarch
static int s_locShadowMap;
static int s_locStaticShadowMap;
static int s_locShadowEnabled;
static int s_locStaticShadowEnabled;
static int s_locInvViewProj;
static int s_locOrthographic, s_locDepthFar;
static int s_locLightVP;
static int s_locStaticLightVP;
static int s_locCamPos;
static int s_locSunDir;
static int s_locSunColor;
static int s_locFogColor;
static int s_locFogDensity;
static int s_locFogStart;
static int s_locFogFocus;
static int s_locFogForward;
static int s_locViewForward;
static int s_locFogSpan;
static int s_locDistantCoverage;
static int s_locHeightFalloff;
static int s_locBaseAltitude;
static int s_locSigmoidEnabled;
static int s_locSigmoidParams;
static int s_locMieAnisotropy;
static int s_locGodRayIntensity;
static int s_locMaxDist;
static int s_locStepCount;
static int s_locScreenRes;
static int s_locJitterTex;
static int s_locJitterTexel;
static int s_locVolumeCount;
static int s_locVolPosShape;
static int s_locVolExtentsDense;
static int s_locVolColorSoft;
static int s_locVolAdvect;
static int s_locWindTravel;
static int s_locLayerVariation;
static int s_locVolEmit;
static int s_locVolOptics;
static int s_locVolYBounds;
static int s_locVolTime;
static int s_locCarverCount;
static int s_locCarvA, s_locCarvB, s_locCarvC, s_locCarvD;
static int s_locTemporalEnabled, s_locTemporalPhase, s_locPrevViewProj, s_locPrevVolTex, s_locPrevDepthTex;

// Uniform locations — composite
static int s_locCompFullDepth;
static int s_locCompLowTexel;
static int s_locCompDepthThreshold, s_locCompDepthFar;

static inline Vector3 ColorToV3(Color c) {
    return (Vector3){ (float)c.r / 255.0f, (float)c.g / 255.0f, (float)c.b / 255.0f };
}

static bool FogShaderValid(Shader shader) {
    return shader.id != 0 && shader.id != rlGetShaderIdDefault();
}

static int FogShaderLocation(Shader shader, const char *name) {
    return FogShaderValid(shader) ? GetShaderLocation(shader,name) : -1;
}

static int FogShaderArrayLoc(Shader shader, const char *base) {
    int loc = FogShaderLocation(shader, base);
    if (loc >= 0) return loc;
    char buf[64];
    snprintf(buf, sizeof(buf), "%s[0]", base);
    return FogShaderLocation(shader, buf);
}

static Shader FogLoadPreprocessedShader(const char *fsPath) {
    if (!fsPath) return (Shader){0};
    char *src = ShaderPreprocessor_Load(fsPath);
    if (!src) return LoadShader(NULL, fsPath);
    Shader sh = LoadShaderFromMemory(NULL, src);
    RL_FREE(src);
    return sh;
}

static void FogReleaseTarget(void) {
    for (int i = 0; i < 2; ++i) {
        if (s_volumetricTarget[i].id != 0) UnloadRenderTexture(s_volumetricTarget[i]);
        s_volumetricTarget[i] = (RenderTexture2D){0};
    }
    s_volCur = 0;
    s_volHistoryValid = false;
    s_historyRetry = 0;
    s_lowWidth = s_lowHeight = 0;
}

// The raymarch and the reduced-resolution height pass share this target.
// Failed allocations keep the old target for a future valid size, but render
// through the height shader for this frame.
static bool FogEnsureTarget(int width, int height, int divisor) {
    if (width <= 0 || height <= 0) return false;
    if (divisor < 1) divisor = 1;
    int w = (width + divisor - 1) / divisor;
    int h = (height + divisor - 1) / divisor;
    if (w < 8) w = 8;
    if (h < 8) h = 8;
    bool preferHDR = SceneTargets_IsHDR();
    bool slot0Ok = s_volumetricTarget[0].id && s_volumetricTarget[0].texture.id &&
                   s_lowWidth == w && s_lowHeight == h && s_targetHdrRequested == preferHDR;
    if (slot0Ok) {
        if (s_temporalEnabled && !s_volumetricTarget[1].id) {
            if (s_historyRetry > 0) --s_historyRetry;
            else {
                RenderTexture2D h1 = SceneTargets_CreatePostColorTarget(w, h, preferHDR);
                if (h1.id && h1.texture.id) {
                    s_volumetricTarget[1] = h1;
                    SetTextureFilter(h1.texture, TEXTURE_FILTER_BILINEAR);
                    SetTextureWrap(h1.texture, TEXTURE_WRAP_CLAMP);
                }
                else { if (h1.id) UnloadRenderTexture(h1); s_historyRetry = 60; }
            }
        }
        return true;
    }
    if (w==s_failedWidth && h==s_failedHeight && s_retryFrames>0) { --s_retryFrames; return false; }
    RenderTexture2D next = SceneTargets_CreatePostColorTarget(w,h,preferHDR);
    if (!next.id || !next.texture.id) {
        if (next.id) UnloadRenderTexture(next);
        s_failedWidth=w; s_failedHeight=h; s_retryFrames=60;
        return false;
    }
    FogReleaseTarget();
    s_retryFrames=0;
    s_volumetricTarget[0] = next;
    SetTextureFilter(next.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(next.texture, TEXTURE_WRAP_CLAMP);
    if (s_temporalEnabled) {
        RenderTexture2D next1 = SceneTargets_CreatePostColorTarget(w,h,preferHDR);
        if (next1.id && next1.texture.id) {
            s_volumetricTarget[1] = next1;
            SetTextureFilter(next1.texture, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(next1.texture, TEXTURE_WRAP_CLAMP);
        }
        else { if (next1.id) UnloadRenderTexture(next1); s_historyRetry = 60; }
    }
    s_targetHdrRequested=preferHDR;
    s_lowWidth=w; s_lowHeight=h;
    s_volHistoryValid=false;

    return true;
}

static FogRenderMode FogResolveAvailable(GfxQuality tier) {
    FogRenderMode mode=VolumetricFog_ResolveMode(s_fogRenderMode,tier);
    if (mode==FOG_MODE_VOLUMETRIC && (!FogShaderValid(s_raymarchShader) || !FogShaderValid(s_compositeShader)))
        mode=FOG_MODE_HEIGHT;
    if (mode==FOG_MODE_HEIGHT && !FogShaderValid(s_heightFogShader)) mode=FOG_MODE_OFF;
    return mode;
}

void VolumetricFog_Init(int width, int height) {
    if (s_ready) VolumetricFog_Unload();

    (void)width; (void)height;
    s_retryFrames=0;

    // Image borrows immutable ranks; LoadTextureFromImage copies them to GPU.
    Image samplingImage = {.data = (void *)kFogBlueNoise,
        .width = FOG_BLUE_NOISE_SIZE, .height = FOG_BLUE_NOISE_SIZE,
        .mipmaps = 1, .format = PIXELFORMAT_UNCOMPRESSED_GRAYSCALE};
    s_jitterTex = LoadTextureFromImage(samplingImage);
    if (s_jitterTex.id != 0) {
        SetTextureFilter(s_jitterTex, TEXTURE_FILTER_POINT);
        SetTextureWrap(s_jitterTex, TEXTURE_WRAP_REPEAT);
    }

    const char *envTemp = getenv("WUXING_VOL_TEMPORAL");
    if (envTemp) s_temporalEnabled = atoi(envTemp) != 0;
    const char *envMode = getenv("WUXING_FOG_MODE");
    if (envMode) {
        if (atoi(envMode) == 0) s_fogRenderMode = FOG_MODE_VOLUMETRIC;
        else if (atoi(envMode) == 1) s_fogRenderMode = FOG_MODE_HEIGHT;
        else if (atoi(envMode) == 2) s_fogRenderMode = FOG_MODE_OFF;
    }

    const char *raymarchFs =
#ifdef __ANDROID__
        "environment/volumetric/shaders/volumetric_fog.fs";
#else
        FileExists("environment/volumetric/shaders/volumetric_fog.fs")
            ? "environment/volumetric/shaders/volumetric_fog.fs" : "core/volumetric/shaders/volumetric_fog.fs";
#endif
    s_raymarchShader = FogLoadPreprocessedShader(raymarchFs);
    s_locDepthFar=FogShaderLocation(s_raymarchShader,"u_depthFar");
    s_locShadowMap         = FogShaderLocation(s_raymarchShader, "u_shadowMap");
    s_locStaticShadowMap   = FogShaderLocation(s_raymarchShader, "u_staticShadowMap");
    s_locShadowEnabled     = FogShaderLocation(s_raymarchShader, "u_shadowEnabled");
    s_locStaticShadowEnabled = FogShaderLocation(s_raymarchShader, "u_staticShadowEnabled");
    s_locInvViewProj       = FogShaderLocation(s_raymarchShader, "u_invViewProj");
    s_locOrthographic     = FogShaderLocation(s_raymarchShader,"u_orthographic");
    s_locLightVP           = FogShaderLocation(s_raymarchShader, "u_lightVP");
    s_locStaticLightVP     = FogShaderLocation(s_raymarchShader, "u_staticLightVP");
    s_locCamPos            = FogShaderLocation(s_raymarchShader, "u_camPos");
    s_locSunDir            = FogShaderLocation(s_raymarchShader, "u_sunDir");
    s_locSunColor          = FogShaderLocation(s_raymarchShader, "u_sunColor");
    s_locFogColor          = FogShaderLocation(s_raymarchShader, "u_fogColor");
    s_locFogDensity        = FogShaderLocation(s_raymarchShader, "u_fogDensity");
    s_locFogStart          = FogShaderLocation(s_raymarchShader, "u_fogStart");
    s_locFogFocus = FogShaderLocation(s_raymarchShader, "u_fogFocus");
    s_locViewForward = FogShaderLocation(s_raymarchShader, "u_viewForward");
    s_locFogForward = FogShaderLocation(s_raymarchShader, "u_fogForward");
    s_locFogSpan = FogShaderLocation(s_raymarchShader, "u_fogSpan");
    s_locDistantCoverage = FogShaderLocation(s_raymarchShader, "u_distantCoverage");
    s_locHeightFalloff     = FogShaderLocation(s_raymarchShader, "u_heightFalloff");
    s_locBaseAltitude      = FogShaderLocation(s_raymarchShader, "u_baseAltitude");
    s_locSigmoidEnabled    = FogShaderLocation(s_raymarchShader, "u_sigmoidEnabled");
    s_locSigmoidParams     = FogShaderLocation(s_raymarchShader, "u_sigmoidParams");
    s_locMieAnisotropy     = FogShaderLocation(s_raymarchShader, "u_mieAnisotropy");
    s_locGodRayIntensity   = FogShaderLocation(s_raymarchShader, "u_godRayIntensity");
    s_locMaxDist           = FogShaderLocation(s_raymarchShader, "u_maxDist");
    s_locStepCount         = FogShaderLocation(s_raymarchShader, "u_stepCount");
    s_locScreenRes         = FogShaderLocation(s_raymarchShader, "u_screenResolution");
    s_locJitterTex         = FogShaderLocation(s_raymarchShader, "u_jitterTex");
    s_locJitterTexel       = FogShaderLocation(s_raymarchShader, "u_jitterTexel");
    s_locVolumeCount       = FogShaderLocation(s_raymarchShader, "u_volumeCount");
    s_locVolPosShape       = FogShaderLocation(s_raymarchShader, "u_volPosShape");
    if (s_locVolPosShape < 0) s_locVolPosShape = FogShaderLocation(s_raymarchShader, "u_volPosShape[0]");
    s_locVolExtentsDense   = FogShaderLocation(s_raymarchShader, "u_volExtentsDense");
    if (s_locVolExtentsDense < 0) s_locVolExtentsDense = FogShaderLocation(s_raymarchShader, "u_volExtentsDense[0]");
    s_locVolColorSoft      = FogShaderArrayLoc(s_raymarchShader, "u_volColorSoft");
    s_locVolAdvect         = FogShaderArrayLoc(s_raymarchShader, "u_volAdvect");
    s_locWindTravel        = FogShaderLocation(s_raymarchShader, "u_fogWindTravel");
    s_locLayerVariation    = FogShaderLocation(s_raymarchShader, "u_layerVariation");
    s_locVolEmit           = FogShaderArrayLoc(s_raymarchShader, "u_volEmit");
    s_locVolOptics         = FogShaderArrayLoc(s_raymarchShader, "u_volOptics");
    s_locVolYBounds        = FogShaderLocation(s_raymarchShader, "u_volYBounds");
    s_locVolTime           = FogShaderLocation(s_raymarchShader, "u_volTime");
    s_locCarverCount       = FogShaderLocation(s_raymarchShader, "u_carverCount");
    s_locCarvA             = FogShaderArrayLoc(s_raymarchShader, "u_carvA");
    s_locCarvB             = FogShaderArrayLoc(s_raymarchShader, "u_carvB");
    s_locCarvC             = FogShaderArrayLoc(s_raymarchShader, "u_carvC");
    s_locCarvD             = FogShaderArrayLoc(s_raymarchShader, "u_carvD");
    s_locTemporalEnabled   = FogShaderLocation(s_raymarchShader, "u_temporalEnabled");
    s_locTemporalPhase     = FogShaderLocation(s_raymarchShader, "u_temporalPhase");
    s_locPrevViewProj      = FogShaderLocation(s_raymarchShader, "u_prevViewProj");
    s_locPrevVolTex        = FogShaderLocation(s_raymarchShader, "u_prevVolTex");
    s_locPrevDepthTex      = FogShaderLocation(s_raymarchShader, "u_prevDepthTex");

    const char *compositeFs =
#ifdef __ANDROID__
        "environment/volumetric/shaders/volumetric_composite.fs";
#else
        FileExists("environment/volumetric/shaders/volumetric_composite.fs")
            ? "environment/volumetric/shaders/volumetric_composite.fs" : "core/volumetric/shaders/volumetric_composite.fs";
#endif
    s_compositeShader = FogLoadPreprocessedShader(compositeFs);
    s_locCompDepthFar=FogShaderLocation(s_compositeShader,"u_depthFar");
    s_locCompFullDepth     = FogShaderLocation(s_compositeShader, "u_fullResDepthTex");
    s_locCompLowTexel      = FogShaderLocation(s_compositeShader, "u_lowResTexel");
    s_locCompDepthThreshold= FogShaderLocation(s_compositeShader, "u_depthThreshold");

    const char *heightFogCompFs =
#ifdef __ANDROID__
        "environment/volumetric/shaders/height_fog_composite.fs";
#else
        FileExists("environment/volumetric/shaders/height_fog_composite.fs")
            ? "environment/volumetric/shaders/height_fog_composite.fs" : "environment/volumetric/shaders/volumetric_composite.fs";
#endif
    s_heightFogCompositeShader = FogLoadPreprocessedShader(heightFogCompFs);
    s_locHfCompDepthFar = FogShaderLocation(s_heightFogCompositeShader, "u_depthFar");
    s_locHfCompFullDepth = FogShaderLocation(s_heightFogCompositeShader, "u_fullResDepthTex");
    s_locHfCompLowTexel = FogShaderLocation(s_heightFogCompositeShader, "u_lowResTexel");
    s_locHfCompDepthThreshold = FogShaderLocation(s_heightFogCompositeShader, "u_depthThreshold");
    s_locHfCompAerialEnabled = FogShaderLocation(s_heightFogCompositeShader, "u_aerialEnabled");
    s_locHfCompSkyLut        = FogShaderLocation(s_heightFogCompositeShader, "u_skyViewLut");
    s_locHfCompBakedSky      = FogShaderLocation(s_heightFogCompositeShader, "u_bakedSkyTex");
    s_locHfCompHasSkyLut     = FogShaderLocation(s_heightFogCompositeShader, "u_hasSkyViewLut");
    s_locHfCompHasBakedSky   = FogShaderLocation(s_heightFogCompositeShader, "u_hasBakedSky");
    s_locHfCompInvVP         = FogShaderLocation(s_heightFogCompositeShader, "u_invViewProj");
    s_locHfCompCamPos        = FogShaderLocation(s_heightFogCompositeShader, "u_camPos");
    s_locHfCompViewFwd       = FogShaderLocation(s_heightFogCompositeShader, "u_viewForward");
    s_locHfCompOrtho         = FogShaderLocation(s_heightFogCompositeShader, "u_orthographic");
    s_locHfCompSunDir        = FogShaderLocation(s_heightFogCompositeShader, "u_sunDir");
    s_locHfCompSunColor      = FogShaderLocation(s_heightFogCompositeShader, "u_sunColor");
    s_locHfCompSkyAmb        = FogShaderLocation(s_heightFogCompositeShader, "u_skyAmbient");
    s_locHfCompHaze          = FogShaderLocation(s_heightFogCompositeShader, "u_hazeColor");
    s_locHfCompAtmoParams    = FogShaderLocation(s_heightFogCompositeShader, "u_atmoParams");
    s_locHfCompAerialRange   = FogShaderLocation(s_heightFogCompositeShader, "u_aerialRange");

    const char *heightFogFs =
#ifdef __ANDROID__
        "environment/volumetric/shaders/height_fog.fs";
#else
        FileExists("environment/volumetric/shaders/height_fog.fs")
            ? "environment/volumetric/shaders/height_fog.fs" : "core/volumetric/shaders/height_fog.fs";
#endif
    s_heightFogShader = FogLoadPreprocessedShader(heightFogFs);
    s_locHfDepthFar=FogShaderLocation(s_heightFogShader,"u_depthFar");
    s_locHfInvViewProj        = FogShaderLocation(s_heightFogShader, "u_invViewProj");
    s_locHfOrthographic      = FogShaderLocation(s_heightFogShader,"u_orthographic");
    s_locHfCamPos             = FogShaderLocation(s_heightFogShader, "u_camPos");
    s_locHfViewForward        = FogShaderLocation(s_heightFogShader, "u_viewForward");
    s_locHfSunDir             = FogShaderLocation(s_heightFogShader, "u_sunDir");
    s_locHfSunColor           = FogShaderLocation(s_heightFogShader, "u_sunColor");
    s_locHfFogColor           = FogShaderLocation(s_heightFogShader, "u_fogColor");
    s_locHfFogDensity         = FogShaderLocation(s_heightFogShader, "u_fogDensity");
    s_locHfFogStart           = FogShaderLocation(s_heightFogShader, "u_fogStart");
    s_locHfFogFocus           = FogShaderLocation(s_heightFogShader, "u_fogFocus");
    s_locHfFogForward         = FogShaderLocation(s_heightFogShader, "u_fogForward");
    s_locHfFogSpan            = FogShaderLocation(s_heightFogShader, "u_fogSpan");
    s_locHfDistantCoverage    = FogShaderLocation(s_heightFogShader, "u_distantCoverage");
    s_locHfMaxDist            = FogShaderLocation(s_heightFogShader, "u_maxDist");
    s_locHfHeightFalloff      = FogShaderLocation(s_heightFogShader, "u_heightFalloff");
    s_locHfBaseAltitude       = FogShaderLocation(s_heightFogShader, "u_baseAltitude");
    s_locHfSigmoidEnabled     = FogShaderLocation(s_heightFogShader, "u_sigmoidEnabled");
    s_locHfSigmoidParams      = FogShaderLocation(s_heightFogShader, "u_sigmoidParams");
    s_locHfMieAnisotropy      = FogShaderLocation(s_heightFogShader, "u_mieAnisotropy");
    s_locHfGodRayIntensity    = FogShaderLocation(s_heightFogShader, "u_godRayIntensity");
    s_locHfVolumeCount        = FogShaderLocation(s_heightFogShader, "u_volumeCount");
    s_locHfVolPosShape        = FogShaderLocation(s_heightFogShader, "u_volPosShape");
    if (s_locHfVolPosShape < 0) s_locHfVolPosShape = FogShaderLocation(s_heightFogShader, "u_volPosShape[0]");
    s_locHfVolExtentsDense    = FogShaderLocation(s_heightFogShader, "u_volExtentsDense");
    if (s_locHfVolExtentsDense < 0) s_locHfVolExtentsDense = FogShaderLocation(s_heightFogShader, "u_volExtentsDense[0]");
    s_locHfVolColorSoft       = FogShaderArrayLoc(s_heightFogShader, "u_volColorSoft");
    s_locHfVolAdvect          = FogShaderArrayLoc(s_heightFogShader, "u_volAdvect");
    s_locHfWindTravel         = FogShaderLocation(s_heightFogShader, "u_fogWindTravel");
    s_locHfLayerVariation     = FogShaderLocation(s_heightFogShader, "u_layerVariation");
    s_locHfVolEmit            = FogShaderArrayLoc(s_heightFogShader, "u_volEmit");
    s_locHfVolOptics          = FogShaderArrayLoc(s_heightFogShader, "u_volOptics");
    s_locHfVolYBounds         = FogShaderLocation(s_heightFogShader, "u_volYBounds");
    s_locHfVolTime            = FogShaderLocation(s_heightFogShader, "u_volTime");
    s_locHfCarverCount        = FogShaderLocation(s_heightFogShader, "u_carverCount");
    s_locHfCarvA              = FogShaderArrayLoc(s_heightFogShader, "u_carvA");
    s_locHfCarvB              = FogShaderArrayLoc(s_heightFogShader, "u_carvB");
    s_locHfCarvC              = FogShaderArrayLoc(s_heightFogShader, "u_carvC");
    s_locHfCarvD              = FogShaderArrayLoc(s_heightFogShader, "u_carvD");

    s_ready = true;
}

void VolumetricFog_Unload(void) {
    if (!s_ready) return;
    FogReleaseTarget();
    if (FogShaderValid(s_raymarchShader)) UnloadShader(s_raymarchShader);
    if (FogShaderValid(s_compositeShader)) UnloadShader(s_compositeShader);
    if (FogShaderValid(s_heightFogCompositeShader)) UnloadShader(s_heightFogCompositeShader);
    if (FogShaderValid(s_heightFogShader)) UnloadShader(s_heightFogShader);
    s_raymarchShader=(Shader){0}; s_compositeShader=(Shader){0}; s_heightFogCompositeShader=(Shader){0}; s_heightFogShader=(Shader){0};
    if (s_jitterTex.id != 0) UnloadTexture(s_jitterTex);
    s_jitterTex = (Texture2D){0};
    s_ready = false;
}

void VolumetricFog_Resize(int width, int height) {
    if (!s_ready) return;
    if (width <= 0 || height <= 0) return;
    s_retryFrames=0;
    // Target is resized lazily against the actual SceneTargets dimensions.
}

void Fog_SetRenderMode(FogRenderMode mode) {
    if (mode >= FOG_MODE_VOLUMETRIC && mode <= FOG_MODE_OFF) {
        if (s_fogRenderMode != mode) s_volHistoryValid = false;
        s_fogRenderMode = mode;
    }
}

void VolumetricFog_SetTemporalEnabled(bool enabled) {
    if (s_temporalEnabled != enabled) {
        s_temporalEnabled = enabled;
        s_historyRetry = 0;
        s_volHistoryValid = false;
        if (!enabled && s_volumetricTarget[1].id) {
            UnloadRenderTexture(s_volumetricTarget[1]);
            s_volumetricTarget[1] = (RenderTexture2D){0};
            s_volCur = 0;
        }
    }
}
bool VolumetricFog_IsTemporalEnabled(void) { return s_temporalEnabled; }
void VolumetricFog_InvalidateTemporal(void) { s_volHistoryValid = false; }

FogRenderMode Fog_GetRenderMode(void) {
    return s_fogRenderMode;
}

const char* Fog_GetRenderModeName(FogRenderMode mode) {
    switch (mode) {
        case FOG_MODE_VOLUMETRIC: return "Volumetric";
        case FOG_MODE_HEIGHT:     return "Height Fog";
        case FOG_MODE_OFF:        return "Off";
        default:                  return "Unknown";
    }
}

void Fog_CycleRenderMode(void) {
    Fog_SetRenderMode((FogRenderMode)((s_fogRenderMode + 1) % 3));
}

bool VolumetricFog_IsEnabled(void) { return s_enabled && s_tuningEnabled > 0.5f; }
void VolumetricFog_SetEnabled(bool enabled) { if (s_enabled != enabled) s_volHistoryValid = false; s_enabled = enabled; }

void  VolumetricFog_SetGodRayIntensity(float intensity) { s_godRayIntensity = isfinite(intensity) ? fmaxf(0.0f,intensity) : 0.0f; }
float VolumetricFog_GetGodRayIntensity(void) { return s_godRayIntensity; }

void VolumetricFog_SetDistantCoverage(float areaRatio) {
    s_distantCoverage = VolumetricFog_ClampDistantCoverage(areaRatio);
}
float VolumetricFog_GetDistantCoverage(void) { return s_distantCoverage; }

static bool FogHasVisibleLocalVolume(Camera3D cam, float maxDist) {
    int count = FogVolume_GetActiveCount();
    if (count <= 0) return false;
    Vector3 fwd = Vector3Subtract(cam.target, cam.position);
    float fwdLenSq = Vector3LengthSqr(fwd);
    if (!(fwdLenSq > 1e-8f)) return true; // degenerate cam -> conservative
    fwd = Vector3Scale(fwd, 1.0f / sqrtf(fwdLenSq));
    for (int i = 0; i < count; ++i) {
        const LocalFogVolume *v = FogVolume_GetByIndex(i);
        if (!v || !v->active) continue;
        float r = fmaxf(v->extents.x, fmaxf(v->extents.y, v->extents.z));
        if (!(r > 0.0f) || !isfinite(r)) continue;
        float boundR = r * 1.732051f;
        // Orthographic rays can originate away from the camera centre.
        if (cam.projection == CAMERA_ORTHOGRAPHIC) return true;
        Vector3 toV = Vector3Subtract(v->position, cam.position);
        float distSq = Vector3LengthSqr(toV);
        float maxR = maxDist + boundR;
        if (distSq > maxR * maxR) continue;
        if (distSq <= boundR * boundR) return true; // camera inside/near volume
        float along = Vector3DotProduct(toV, fwd);
        if (along + boundR < 0.0f) continue; // strictly behind camera
        return true; // Conservative: GPU clips the actual ray interval.
    }
    return false;
}

void VolumetricFog_PreFrame(void) {
    if (!s_tuningRegistered) {
        s_tuningRegistered = true;
        Tuning_RegisterFloat("volumetric_fog_enabled", &s_tuningEnabled, 1.0f);
    }
    if (!s_ready || !VolumetricFog_IsEnabled()) { s_volHistoryValid = false; return; }
    if (FogResolveAvailable(GfxQuality_Get()) == FOG_MODE_OFF) { s_volHistoryValid = false; return; }
    AtmosphereProfile atmos = Environment_GetAtmosphereProfile();
    bool hasGlobal = atmos.enabled && (atmos.density.baseDensity > 0.0f) && !(atmos.start > 3.0f && s_distantCoverage <= 0.0f);
    int activeVols = FogVolume_GetActiveCount();
    if (!hasGlobal && activeVols == 0) { s_volHistoryValid = false; return; }
    int w=SceneTargets_GetWidth(), h=SceneTargets_GetHeight();
    if (w>0 && h>0) SceneTargets_RequestSoftDepthRegion((Rectangle){0,0,(float)w,(float)h});
}

static void FogBindFusedAerialUniforms(Shader sh, const AtmosphereAerialParams *ap) {
    Texture2D fallback = { rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    float aerialOn = ap ? 1.0f : 0.0f;
    if (s_locHfCompAerialEnabled >= 0)
        SetShaderValue(sh, s_locHfCompAerialEnabled, &aerialOn, SHADER_UNIFORM_FLOAT);
    if (ap) {
        if (s_locHfCompInvVP >= 0)       SetShaderValueMatrix(sh, s_locHfCompInvVP, ap->invViewProj);
        if (s_locHfCompCamPos >= 0)      SetShaderValue(sh, s_locHfCompCamPos, &ap->camPos, SHADER_UNIFORM_VEC3);
        if (s_locHfCompViewFwd >= 0)     SetShaderValue(sh, s_locHfCompViewFwd, &ap->viewForward, SHADER_UNIFORM_VEC3);
        if (s_locHfCompOrtho >= 0)       SetShaderValue(sh, s_locHfCompOrtho, &ap->orthographic, SHADER_UNIFORM_FLOAT);
        if (s_locHfCompSunDir >= 0)      SetShaderValue(sh, s_locHfCompSunDir, &ap->sunDir, SHADER_UNIFORM_VEC3);
        if (s_locHfCompSunColor >= 0)    SetShaderValue(sh, s_locHfCompSunColor, &ap->sunColor, SHADER_UNIFORM_VEC3);
        if (s_locHfCompSkyAmb >= 0)      SetShaderValue(sh, s_locHfCompSkyAmb, &ap->skyAmbient, SHADER_UNIFORM_VEC3);
        if (s_locHfCompHaze >= 0)        SetShaderValue(sh, s_locHfCompHaze, &ap->hazeColor, SHADER_UNIFORM_VEC3);
        if (s_locHfCompAtmoParams >= 0)  SetShaderValue(sh, s_locHfCompAtmoParams, ap->atmoParams, SHADER_UNIFORM_VEC4);
        if (s_locHfCompAerialRange >= 0) SetShaderValue(sh, s_locHfCompAerialRange, ap->aerialRange, SHADER_UNIFORM_VEC4);
        if (s_locHfCompHasSkyLut >= 0)   SetShaderValue(sh, s_locHfCompHasSkyLut, &ap->hasSkyViewLut, SHADER_UNIFORM_FLOAT);
        if (s_locHfCompHasBakedSky >= 0) SetShaderValue(sh, s_locHfCompHasBakedSky, &ap->hasBakedSky, SHADER_UNIFORM_FLOAT);
        if (s_locHfCompSkyLut >= 0)      SetShaderValueTexture(sh, s_locHfCompSkyLut, ap->hasSkyViewLut > 0.5f ? ap->skyViewLut : fallback);
        if (s_locHfCompBakedSky >= 0)    SetShaderValueTexture(sh, s_locHfCompBakedSky, ap->hasBakedSky > 0.5f ? ap->bakedSkyTex : fallback);
    } else {
        float zero = 0.0f;
        if (s_locHfCompHasSkyLut >= 0)   SetShaderValue(sh, s_locHfCompHasSkyLut, &zero, SHADER_UNIFORM_FLOAT);
        if (s_locHfCompHasBakedSky >= 0) SetShaderValue(sh, s_locHfCompHasBakedSky, &zero, SHADER_UNIFORM_FLOAT);
        if (s_locHfCompSkyLut >= 0)      SetShaderValueTexture(sh, s_locHfCompSkyLut, fallback);
        if (s_locHfCompBakedSky >= 0)    SetShaderValueTexture(sh, s_locHfCompBakedSky, fallback);
    }
}

void VolumetricFog_RenderWithPreComposite(Camera3D camera, void (*preCompositeFn)(Camera3D)) {
    bool historyWasValid = s_volHistoryValid;
    if (!s_ready || !VolumetricFog_IsEnabled()) {
        s_volHistoryValid = false;
        if (preCompositeFn) preCompositeFn(camera);
        return;
    }
    if (s_fogRenderMode == FOG_MODE_OFF) {
        s_volHistoryValid = false;
        if (preCompositeFn) preCompositeFn(camera);
        return;
    }

    GfxQuality tier = GfxQuality_Get();
    FogRenderMode renderMode = FogResolveAvailable(tier);
    if (renderMode == FOG_MODE_OFF) {
        s_volHistoryValid = false;
        if (preCompositeFn) preCompositeFn(camera);
        return;
    }

    AtmosphereProfile atmos = Environment_GetAtmosphereProfile();
    bool hasGlobal = atmos.enabled && (atmos.density.baseDensity > 0.0f) && !(atmos.start > 3.0f && s_distantCoverage <= 0.0f);
    int activeVols = FogVolume_GetActiveCount();
    float visibleRange = isfinite(atmos.end) && atmos.end > 0.0f ? atmos.end : 120.0f;
    if (!hasGlobal && activeVols == 0) {
        s_volHistoryValid = false;
        if (preCompositeFn) preCompositeFn(camera);
        return;
    }

    if (!SceneTargets_CanRunPostPass()) {
        s_volHistoryValid = false;
        if (preCompositeFn) preCompositeFn(camera);
        return;
    }
    Texture2D sceneDepth = SceneTargets_GetCurrentDepthTexture();
    SceneDepthCamera depthCamera;
    bool exactCamera=SceneTargets_GetCurrentDepthCamera(&depthCamera);
    if (exactCamera) camera=depthCamera.camera;
    if (!hasGlobal && !FogHasVisibleLocalVolume(camera, visibleRange)) {
        s_volHistoryValid = false;
        if (preCompositeFn) preCompositeFn(camera);
        return;
    }
    float depthFar=exactCamera?depthCamera.farPlane:0.0f;
    int sceneWidth=SceneTargets_GetWidth(), sceneHeight=SceneTargets_GetHeight();
    if (!sceneDepth.id || sceneDepth.width<=0 || sceneDepth.height<=0 || sceneWidth<=0 || sceneHeight<=0) {
        s_volHistoryValid = false;
        if (preCompositeFn) preCompositeFn(camera);
        return;
    }
    // Volumetric raymarch runs at 1/4 res (320x180 at 720p) with P2.4 temporal accumulation
    // and depth-aware bilateral upsample so foreground silhouettes stay razor-sharp.
    const bool nativeMist = tier >= GFX_HIGH && sceneDepth.width == sceneWidth &&
                            sceneDepth.height == sceneHeight;
    const int raymarchDivisor = (sceneWidth >= 960) ? 4 : 2;
    if (renderMode == FOG_MODE_VOLUMETRIC && !FogEnsureTarget(sceneWidth, sceneHeight, raymarchDivisor)) {
        if (!FogShaderValid(s_heightFogShader)) {
            s_volHistoryValid = false;
            if (preCompositeFn) preCompositeFn(camera);
            return;
        }
        renderMode=FOG_MODE_HEIGHT;
    }
    Texture2D shadowMap={0}, staticShadowMap={0};
    Matrix lightVP=MatrixIdentity(), staticLightVP=MatrixIdentity();
    float shadowEnabled=0.0f, staticShadowEnabled=0.0f;
    if (renderMode == FOG_MODE_VOLUMETRIC && s_godRayIntensity>0.0f && EnvShadow_IsEnabled()) {
        shadowMap=EnvShadow_GetShadowMap();
        if (shadowMap.id) { shadowEnabled=1.0f; lightVP=EnvShadow_GetLightVP(); }
        if (shadowEnabled>0.5f && EnvShadow_HasStaticCache()) {
            staticShadowMap=EnvShadow_GetStaticShadowMap();
            if (staticShadowMap.id) { staticShadowEnabled=1.0f; staticLightVP=EnvShadow_GetStaticLightVP(); }
        }
    }

    // Reject a degenerate camera rather than upload a singular inverse matrix.
    if (!FogFiniteVector(camera.position) || !FogFiniteVector(camera.target) || !FogFiniteVector(camera.up)) { s_volHistoryValid = false; return; }
    Vector3 cameraDelta=Vector3Subtract(camera.target,camera.position);
    Vector3 cameraCross={cameraDelta.y*camera.up.z-cameraDelta.z*camera.up.y,
                         cameraDelta.z*camera.up.x-cameraDelta.x*camera.up.z,
                         cameraDelta.x*camera.up.y-cameraDelta.y*camera.up.x};
    if (!FogFiniteVector(cameraCross) || !(Vector3LengthSqr(cameraCross)>1e-12f)) { s_volHistoryValid = false; return; }
    // Compute camera inverse View-Projection matrix matching main.c MyBeginMode3D
    Matrix invViewProj;
    float aspect = (float)sceneWidth / (float)sceneHeight;
    float orthographic = camera.projection == CAMERA_ORTHOGRAPHIC ? 1.0f : 0.0f;
    if (!isfinite(camera.fovy) || camera.fovy <= 0.0f || (orthographic < 0.5f && camera.fovy >= 179.0f)) { s_volHistoryValid = false; return; }
    if (exactCamera) {
        invViewProj = depthCamera.inverseViewProjection;
    } else {
        Matrix matView = MatrixLookAt(camera.position, camera.target, camera.up);
        Matrix matProj = Volumetric_MakeProjection(camera, aspect);
        invViewProj = MatrixInvert(MatrixMultiply(matView, matProj));
    }

    Vector3 sunDir   = Environment_GetSunDirection();
    Vector3 sunColor = Vector3Scale(ColorToV3(Environment_GetSunColor()),
                                   Environment_GetSunIntensity());
    if (!FogFiniteVector(sunDir)) sunDir = (Vector3){0.0f,-1.0f,0.0f};
    if (!FogFiniteVector(sunColor)) sunColor = (Vector3){0};
    Vector3 fogColor = ColorToV3(atmos.color);
    /* Wire AtmosphereProfile.optics.rayleighLMS & mieScattering coherently into fog. */
    float mieScale = (isfinite(atmos.optics.mieScattering) && atmos.optics.mieScattering > 0.0f)
        ? fminf(1.6f, fmaxf(0.5f, atmos.optics.mieScattering / 0.002f))
        : 1.0f;
    if (FogFiniteVector(atmos.optics.rayleighLMS) && Vector3LengthSqr(atmos.optics.rayleighLMS) > 1e-8f) {
        Vector3 rNorm = Vector3Normalize(atmos.optics.rayleighLMS);
        fogColor = (Vector3){
            fminf(1.5f, fogColor.x * (0.88f + 0.20f * rNorm.x)),
            fminf(1.5f, fogColor.y * (0.88f + 0.20f * rNorm.y)),
            fminf(1.5f, fogColor.z * (0.88f + 0.20f * rNorm.z))
        };
    }

    float maxDist = (isfinite(atmos.end) && atmos.end > 0.0f) ? atmos.end : 120.0f;
    float fogStart = VolumetricFog_EffectiveStart(
        atmos.start, Vector3Distance(camera.position, camera.target));
    Vector3 viewForward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    if (!FogFiniteVector(viewForward) || Vector3LengthSqr(viewForward)<0.5f) { s_volHistoryValid = false; return; }
    Vector3 horizFwd = { viewForward.x, 0.0f, viewForward.z };
    float horizLenSq = Vector3LengthSqr(horizFwd);
    Vector3 fogForward = (horizLenSq > 1e-6f)
        ? Vector3Scale(horizFwd, 1.0f / sqrtf(horizLenSq))
        : (Vector3){ 0.0f, 0.0f, 1.0f };
    float halfViewHeight = camera.projection == CAMERA_ORTHOGRAPHIC ? camera.fovy * 0.5f
        : Vector3Distance(camera.position, camera.target) * tanf(camera.fovy * DEG2RAD * 0.5f);
    float fogSpan = atmos.start > 3.0f
        ? VolumetricFog_GroundSpan(halfViewHeight, viewForward.y) : 0.0f;
    Vector2 screenRes = { (float)s_lowWidth, (float)s_lowHeight };
    float godRay = s_godRayIntensity * mieScale;
    float volTime = TimeFX_Elapsed();

    float heightFalloff  = fmaxf(0.0f, atmos.density.heightFalloff);
    float baseAltitude   = isfinite(atmos.density.baseAltitude) ? atmos.density.baseAltitude : 0.0f;
    float sigmoidEnabled = atmos.density.enableSigmoidLayer ? 1.0f : 0.0f;
    Vector3 sigmoidParams= { atmos.density.layerAltitude, atmos.density.layerThickness, atmos.density.layerDensity };
    float mieAniso       = isfinite(atmos.optics.mieAnisotropy) ? atmos.optics.mieAnisotropy : 0.65f;
    float density        = (atmos.enabled && isfinite(atmos.density.baseDensity)) ? fmaxf(0.0f,atmos.density.baseDensity) : 0.0f;

    // Rank local fog volumes: transient VFX first, then nearest distance to camera.
    Vector4 volPosShape[8] = {0};
    Vector4 volExtentsDense[8] = {0};
    Vector4 volColorSoft[8] = {0};
    Vector4 volAdvect[8] = {0};
    float layerVariation = sigmoidEnabled > 0.0f && density > 0.0f && sigmoidParams.z > 0.0f
        ? atmos.density.layerVariation : 0.0f;
    bool windMist = layerVariation > 0.0f;
    const Vector2 windTravel = FogVolume_GetWindTravel();
    Vector4 volEmit[8] = {0};
    Vector4 volOptics[8] = {0};
    int volCount = 0;
    int totalActive = FogVolume_GetActiveCount();

    typedef struct { int index; int priority; float distSq; } FogRank;
    FogRank ranked[MAX_LOCAL_FOG_VOLUMES];
    int rankedCount = 0;
    for (int i = 0; i < totalActive && rankedCount < MAX_LOCAL_FOG_VOLUMES; ++i) {
        const LocalFogVolume *v = FogVolume_GetByIndex(i);
        if (!v || !v->active) continue;
        ranked[rankedCount++] = (FogRank){
            .index = i,
            .priority = (v->maxLifetime > 0.0f) ? 0 : 1,
            .distSq = Vector3DistanceSqr(v->position, camera.position)
        };
    }
    /* Insertion sort (N <= 64, zero heap alloc) */
    for (int i = 1; i < rankedCount; ++i) {
        FogRank key = ranked[i];
        int j = i - 1;
        while (j >= 0 && (ranked[j].priority > key.priority ||
                          (ranked[j].priority == key.priority && ranked[j].distSq > key.distSq))) {
            ranked[j + 1] = ranked[j];
            --j;
        }
        ranked[j + 1] = key;
    }

    for (int r = 0; r < rankedCount && volCount < 8; ++r) {
        const LocalFogVolume *v = FogVolume_GetByIndex(ranked[r].index);
        if (!v) continue;
        FogVolumeOptics opt = { .scatteringAlbedo = 1.0f, .absorptionScale = 0.0f, .phaseG = mieAniso };
        bool hasOpt = FogVolume_GetOptics(v->id, &opt);
        bool hasLegacyEmit = isfinite(v->emissive) && v->emissive > 0.001f;
        bool hasEmit = (hasOpt && opt.emissionIntensity > 0.001f &&
                        (opt.emissionColor.x > 0.0f || opt.emissionColor.y > 0.0f || opt.emissionColor.z > 0.0f)) ||
                       hasLegacyEmit;
        float lifeEnv = 1.0f;
        if (!VolumetricFog_PackVolumeEx(v, camera.position, viewForward, maxDist, orthographic > 0.5f,
                hasEmit, &volPosShape[volCount], &volExtentsDense[volCount], &volColorSoft[volCount], &lifeEnv))
            continue;

        FogVolumeAdvection adv = {0};
        if (FogVolume_GetAdvection(v->id, &adv) && adv.mode != FOG_ADVECT_NONE) {
            if (adv.mode == FOG_ADVECT_WIND) windMist = true;
            volAdvect[volCount] = (Vector4){ (float)adv.mode, adv.speed, adv.noiseScale, adv.strength };
        }
        if (hasOpt) {
            float eScale = opt.emissionIntensity * (opt.lifetimeFadeEmission ? lifeEnv : 1.0f);
            volEmit[volCount] = (Vector4){
                opt.emissionColor.x * eScale,
                opt.emissionColor.y * eScale,
                opt.emissionColor.z * eScale,
                (float)opt.emissionProfile
            };
        } else if (hasLegacyEmit) {
            float eScale = v->emissive * lifeEnv;
            volEmit[volCount] = (Vector4){
                (v->color.r / 255.0f) * eScale,
                (v->color.g / 255.0f) * eScale,
                (v->color.b / 255.0f) * eScale,
                0.0f
            };
        }
        unsigned int flags = FogVolume_GetFlags(v->id);
        volOptics[volCount] = (Vector4){
            hasOpt ? opt.scatteringAlbedo : 1.0f,
            hasOpt ? opt.absorptionScale : 0.0f,
            hasOpt ? opt.phaseG : mieAniso,
            (flags & FOG_VOL_FLAG_IGNORE_FOCUS_CLEARANCE) ? 1.0f : 0.0f
        };
        ++volCount;
    }
    if ((density<=0.0f || (fogSpan>0.0f && s_distantCoverage<=0.0f)) && volCount==0) { s_volHistoryValid = false; return; }

    Vector4 carvA[8] = {0}, carvB[8] = {0}, carvC[8] = {0}, carvD[8] = {0};
    int carverCount = FogCarver_CollectGpu(camera.position, viewForward, maxDist, carvA, carvB, carvC, carvD, 8);
    if (carverCount < 0) carverCount = 0;
    if (carverCount > 8) carverCount = 8;

    Vector2 volYBounds = { -3.0f, 8.5f };
    if (volCount > 0) {
        float minY = 1e9f;
        float maxY = -1e9f;
        for (int i = 0; i < volCount; i++) {
            float cy = volPosShape[i].y;
            float ey = volExtentsDense[i].y;
            if (ey < 0.0f) ey = -ey;
            if (cy - ey < minY) minY = cy - ey;
            if (cy + ey > maxY) maxY = cy + ey;
        }
        volYBounds.x = minY - 0.5f;
        volYBounds.y = maxY + 0.5f;
    }

    if (renderMode == FOG_MODE_HEIGHT) {
        const bool useFastComp = FogShaderValid(s_heightFogCompositeShader);
        Shader compSh = useFastComp ? s_heightFogCompositeShader : s_compositeShader;
        const int locLowTexel = useFastComp ? s_locHfCompLowTexel : s_locCompLowTexel;
        const int locDepthThresh = useFastComp ? s_locHfCompDepthThreshold : s_locCompDepthThreshold;
        const int locDepthFar = useFastComp ? s_locHfCompDepthFar : s_locCompDepthFar;
        const int locFullDepth = useFastComp ? s_locHfCompFullDepth : s_locCompFullDepth;
        const bool useHalfRes = !nativeMist && FogShaderValid(compSh) &&
                                FogEnsureTarget(sceneWidth, sceneHeight, 2) &&
                                s_volumetricTarget[0].id != 0;
        s_volHistoryValid = false;
        if (useHalfRes) {
            BeginTextureMode(s_volumetricTarget[0]);
            rlDisableColorBlend();
        } else {
            if (preCompositeFn) preCompositeFn(camera);
            SceneTargets_BeginVFXBody();
            rlDrawRenderBatchActive();
            rlViewport(0, 0, SceneTargets_GetWidth(), SceneTargets_GetHeight());
            rlMatrixMode(RL_PROJECTION);
            rlPushMatrix();
            rlLoadIdentity();
            rlOrtho(0, SceneTargets_GetWidth(), SceneTargets_GetHeight(), 0, 0.0f, 1.0f);
            rlMatrixMode(RL_MODELVIEW);
            rlPushMatrix();
            rlLoadIdentity();
            BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
        }
        BeginShaderMode(s_heightFogShader);

        SetShaderValueMatrix(s_heightFogShader, s_locHfInvViewProj, invViewProj);
        SetShaderValue(s_heightFogShader,s_locHfOrthographic,&orthographic,SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_heightFogShader,s_locHfDepthFar,&depthFar,SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_heightFogShader, s_locHfCamPos, &camera.position, SHADER_UNIFORM_VEC3);
        SetShaderValue(s_heightFogShader, s_locHfViewForward, &viewForward, SHADER_UNIFORM_VEC3);
        SetShaderValue(s_heightFogShader, s_locHfSunDir, &sunDir, SHADER_UNIFORM_VEC3);
        SetShaderValue(s_heightFogShader, s_locHfSunColor, &sunColor, SHADER_UNIFORM_VEC3);
        SetShaderValue(s_heightFogShader, s_locHfFogColor, &fogColor, SHADER_UNIFORM_VEC3);
        SetShaderValue(s_heightFogShader, s_locHfFogDensity, &density, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_heightFogShader, s_locHfFogStart, &fogStart, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_heightFogShader, s_locHfFogFocus, &camera.target, SHADER_UNIFORM_VEC3);
        SetShaderValue(s_heightFogShader, s_locHfFogForward, &fogForward, SHADER_UNIFORM_VEC3);
        SetShaderValue(s_heightFogShader, s_locHfFogSpan, &fogSpan, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_heightFogShader, s_locHfDistantCoverage, &s_distantCoverage, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_heightFogShader, s_locHfMaxDist, &maxDist, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_heightFogShader, s_locHfHeightFalloff, &heightFalloff, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_heightFogShader, s_locHfBaseAltitude, &baseAltitude, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_heightFogShader, s_locHfSigmoidEnabled, &sigmoidEnabled, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_heightFogShader, s_locHfSigmoidParams, &sigmoidParams, SHADER_UNIFORM_VEC3);
        SetShaderValue(s_heightFogShader, s_locHfMieAnisotropy, &mieAniso, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_heightFogShader, s_locHfGodRayIntensity, &godRay, SHADER_UNIFORM_FLOAT);

        if (s_locHfVolumeCount >= 0) SetShaderValue(s_heightFogShader, s_locHfVolumeCount, &volCount, SHADER_UNIFORM_INT);
        if (volCount > 0 && s_locHfVolPosShape >= 0) SetShaderValueV(s_heightFogShader, s_locHfVolPosShape, volPosShape, SHADER_UNIFORM_VEC4, volCount);
        if (volCount > 0 && s_locHfVolExtentsDense >= 0) SetShaderValueV(s_heightFogShader, s_locHfVolExtentsDense, volExtentsDense, SHADER_UNIFORM_VEC4, volCount);
        if (volCount > 0 && s_locHfVolColorSoft >= 0) SetShaderValueV(s_heightFogShader, s_locHfVolColorSoft, volColorSoft, SHADER_UNIFORM_VEC4, volCount);
        if (volCount > 0 && s_locHfVolAdvect >= 0) SetShaderValueV(s_heightFogShader, s_locHfVolAdvect, volAdvect, SHADER_UNIFORM_VEC4, volCount);
        if (s_locHfLayerVariation >= 0) SetShaderValue(s_heightFogShader, s_locHfLayerVariation, &layerVariation, SHADER_UNIFORM_FLOAT);
        if (windMist && s_locHfWindTravel >= 0) SetShaderValue(s_heightFogShader, s_locHfWindTravel, &windTravel, SHADER_UNIFORM_VEC2);
        if (volCount > 0 && s_locHfVolEmit >= 0) SetShaderValueV(s_heightFogShader, s_locHfVolEmit, volEmit, SHADER_UNIFORM_VEC4, volCount);
        if (volCount > 0 && s_locHfVolOptics >= 0) SetShaderValueV(s_heightFogShader, s_locHfVolOptics, volOptics, SHADER_UNIFORM_VEC4, volCount);
        if (s_locHfVolYBounds >= 0) SetShaderValue(s_heightFogShader, s_locHfVolYBounds, &volYBounds, SHADER_UNIFORM_VEC2);
        if (s_locHfVolTime >= 0) SetShaderValue(s_heightFogShader, s_locHfVolTime, &volTime, SHADER_UNIFORM_FLOAT);
        if (s_locHfCarverCount >= 0) SetShaderValue(s_heightFogShader, s_locHfCarverCount, &carverCount, SHADER_UNIFORM_INT);
        if (carverCount > 0) {
            if (s_locHfCarvA >= 0) SetShaderValueV(s_heightFogShader, s_locHfCarvA, carvA, SHADER_UNIFORM_VEC4, carverCount);
            if (s_locHfCarvB >= 0) SetShaderValueV(s_heightFogShader, s_locHfCarvB, carvB, SHADER_UNIFORM_VEC4, carverCount);
            if (s_locHfCarvC >= 0) SetShaderValueV(s_heightFogShader, s_locHfCarvC, carvC, SHADER_UNIFORM_VEC4, carverCount);
            if (s_locHfCarvD >= 0) SetShaderValueV(s_heightFogShader, s_locHfCarvD, carvD, SHADER_UNIFORM_VEC4, carverCount);
        }

        Rectangle srcRect = { 0.0f, 0.0f, (float)sceneDepth.width, -(float)sceneDepth.height };
        Rectangle dstRect = { 0.0f, 0.0f,
                              (float)(useHalfRes ? s_lowWidth : SceneTargets_GetWidth()),
                              (float)(useHalfRes ? s_lowHeight : SceneTargets_GetHeight()) };
        DrawTexturePro(sceneDepth, srcRect, dstRect, (Vector2){ 0, 0 }, 0.0f, WHITE);

        if (useHalfRes) {
            rlDrawRenderBatchActive();
            EndShaderMode();
            rlEnableColorBlend();
            EndTextureMode();
            AtmosphereAerialParams fusedAp;
            const bool fuseAerial = useFastComp && s_locHfCompAerialEnabled >= 0 &&
                                    preCompositeFn == AtmosphereLUT_RenderAerialPerspective &&
                                    AtmosphereLUT_GetAerialParams(camera, &fusedAp);
            if (preCompositeFn && !fuseAerial) preCompositeFn(camera);
            SceneTargets_BeginVFXBody();
            rlDrawRenderBatchActive();
            rlViewport(0, 0, SceneTargets_GetWidth(), SceneTargets_GetHeight());
            rlMatrixMode(RL_PROJECTION);
            rlPushMatrix();
            rlLoadIdentity();
            rlOrtho(0, SceneTargets_GetWidth(), SceneTargets_GetHeight(), 0, 0.0f, 1.0f);
            rlMatrixMode(RL_MODELVIEW);
            rlPushMatrix();
            rlLoadIdentity();
            BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
            BeginShaderMode(compSh);
            Vector2 lowTexel = { 1.0f / (float)s_lowWidth, 1.0f / (float)s_lowHeight };
            float depthThreshold = 2.0f;
            SetShaderValue(compSh, locLowTexel, &lowTexel, SHADER_UNIFORM_VEC2);
            SetShaderValue(compSh, locDepthThresh, &depthThreshold, SHADER_UNIFORM_FLOAT);
            SetShaderValue(compSh, locDepthFar, &depthFar, SHADER_UNIFORM_FLOAT);
            SetShaderValueTexture(compSh, locFullDepth, sceneDepth);
            if (useFastComp) FogBindFusedAerialUniforms(compSh, fuseAerial ? &fusedAp : NULL);
            Rectangle volSrcRect = { 0.0f, 0.0f, (float)s_lowWidth, -(float)s_lowHeight };
            Rectangle fullDstRect = { 0.0f, 0.0f, (float)SceneTargets_GetWidth(), (float)SceneTargets_GetHeight() };
            DrawTexturePro(s_volumetricTarget[0].texture, volSrcRect, fullDstRect, (Vector2){ 0, 0 }, 0.0f, WHITE);
            EndShaderMode();
            EndBlendMode();
            rlDrawRenderBatchActive();
            rlMatrixMode(RL_PROJECTION);
            rlPopMatrix();
            rlMatrixMode(RL_MODELVIEW);
            rlPopMatrix();
            SceneTargets_EndVFXLayer();
        } else {
            EndShaderMode();
            EndBlendMode();
            rlDrawRenderBatchActive();
            rlMatrixMode(RL_PROJECTION);
            rlPopMatrix();
            rlMatrixMode(RL_MODELVIEW);
            rlPopMatrix();
            SceneTargets_EndVFXLayer();
        }
        PASS_MARK("fog_height");
        { s_volHistoryValid = false; return; }
    }

    // --- PASS 1: Volumetric Raymarch (with optional P2.4 temporal ping-pong) ---
    Texture2D prevDepthTex = {0};
    SceneDepthCamera prevDepthCam = {0};
    bool useTemporal = s_temporalEnabled && historyWasValid && s_volHistoryValid &&
                       s_volumetricTarget[1].id != 0 &&
                       s_locTemporalEnabled >= 0 && s_locPrevVolTex >= 0 && s_locPrevDepthTex >= 0;
    if (useTemporal) {
        prevDepthTex = SceneTargets_GetPreviousDepthTexture();
        if (!prevDepthTex.id || !SceneTargets_GetPreviousDepthCamera(&prevDepthCam) ||
            !exactCamera || orthographic > 0.5f ||
            prevDepthCam.camera.projection != camera.projection ||
            fabsf(prevDepthCam.camera.fovy - camera.fovy) > 0.01f ||
            fabsf(prevDepthCam.farPlane - depthFar) > 0.01f ||
            Vector3DistanceSqr(camera.position, prevDepthCam.camera.position) > 400.0f)
            useTemporal = false;
    }
    int writeSlot = (s_temporalEnabled && s_volumetricTarget[1].id) ? (1 - s_volCur) : 0;
    int readSlot = s_volCur;
    // Sample enough light-space positions to resolve tree shafts across a
    // wide valley, even on the first frame after history invalidation.
    int stepCount = tier >= GFX_ULTRA ? (useTemporal ? 7 : 16)
                  : tier >= GFX_HIGH  ? (useTemporal ? 6 : 12) : 6;

    BeginTextureMode(s_volumetricTarget[writeSlot]);
    // Color-only target, full-screen overwrite. No clear, no blending, no
    // depth attachment. Flush before restoring blending so the batch cannot
    // accidentally use scene compositing state.
    rlDisableColorBlend();
    BeginShaderMode(s_raymarchShader);
    Vector2 jitterTexel = {0};
    if (s_jitterTex.id != 0) {
        jitterTexel = (Vector2){1.0f / s_jitterTex.width, 1.0f / s_jitterTex.height};
        if (s_locJitterTex >= 0)
            SetShaderValueTexture(s_raymarchShader, s_locJitterTex, s_jitterTex);
    }
    if (s_locJitterTexel >= 0)
        SetShaderValue(s_raymarchShader, s_locJitterTexel, &jitterTexel, SHADER_UNIFORM_VEC2);
    SetShaderValueMatrix(s_raymarchShader, s_locInvViewProj, invViewProj);
    SetShaderValue(s_raymarchShader,s_locOrthographic,&orthographic,SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader,s_locDepthFar,&depthFar,SHADER_UNIFORM_FLOAT);
    SetShaderValueMatrix(s_raymarchShader, s_locLightVP, lightVP);
    SetShaderValueMatrix(s_raymarchShader, s_locStaticLightVP, staticLightVP);
    SetShaderValue(s_raymarchShader, s_locShadowEnabled, &shadowEnabled, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locStaticShadowEnabled, &staticShadowEnabled, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locCamPos, &camera.position, SHADER_UNIFORM_VEC3);
    SetShaderValue(s_raymarchShader, s_locSunDir, &sunDir, SHADER_UNIFORM_VEC3);
    SetShaderValue(s_raymarchShader, s_locSunColor, &sunColor, SHADER_UNIFORM_VEC3);
    SetShaderValue(s_raymarchShader, s_locFogColor, &fogColor, SHADER_UNIFORM_VEC3);
    SetShaderValue(s_raymarchShader, s_locFogDensity, &density, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locFogStart, &fogStart, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locFogFocus, &camera.target, SHADER_UNIFORM_VEC3);
    SetShaderValue(s_raymarchShader, s_locFogForward, &fogForward, SHADER_UNIFORM_VEC3);
    SetShaderValue(s_raymarchShader, s_locViewForward, &viewForward, SHADER_UNIFORM_VEC3);
    SetShaderValue(s_raymarchShader, s_locFogSpan, &fogSpan, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locDistantCoverage, &s_distantCoverage, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locHeightFalloff, &heightFalloff, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locBaseAltitude, &baseAltitude, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locSigmoidEnabled, &sigmoidEnabled, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locSigmoidParams, &sigmoidParams, SHADER_UNIFORM_VEC3);
    SetShaderValue(s_raymarchShader, s_locMieAnisotropy, &mieAniso, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locGodRayIntensity, &godRay, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locMaxDist, &maxDist, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_raymarchShader, s_locStepCount, &stepCount, SHADER_UNIFORM_INT);
    SetShaderValue(s_raymarchShader, s_locScreenRes, &screenRes, SHADER_UNIFORM_VEC2);
    if (s_locVolumeCount >= 0) SetShaderValue(s_raymarchShader, s_locVolumeCount, &volCount, SHADER_UNIFORM_INT);
    if (volCount > 0 && s_locVolPosShape >= 0) SetShaderValueV(s_raymarchShader, s_locVolPosShape, volPosShape, SHADER_UNIFORM_VEC4, volCount);
    if (volCount > 0 && s_locVolExtentsDense >= 0) SetShaderValueV(s_raymarchShader, s_locVolExtentsDense, volExtentsDense, SHADER_UNIFORM_VEC4, volCount);
    if (volCount > 0 && s_locVolColorSoft >= 0) SetShaderValueV(s_raymarchShader, s_locVolColorSoft, volColorSoft, SHADER_UNIFORM_VEC4, volCount);
    if (volCount > 0 && s_locVolAdvect >= 0) SetShaderValueV(s_raymarchShader, s_locVolAdvect, volAdvect, SHADER_UNIFORM_VEC4, volCount);
    if (s_locLayerVariation >= 0) SetShaderValue(s_raymarchShader, s_locLayerVariation, &layerVariation, SHADER_UNIFORM_FLOAT);
    if (windMist && s_locWindTravel >= 0) SetShaderValue(s_raymarchShader, s_locWindTravel, &windTravel, SHADER_UNIFORM_VEC2);
    if (volCount > 0 && s_locVolEmit >= 0) SetShaderValueV(s_raymarchShader, s_locVolEmit, volEmit, SHADER_UNIFORM_VEC4, volCount);
    if (volCount > 0 && s_locVolOptics >= 0) SetShaderValueV(s_raymarchShader, s_locVolOptics, volOptics, SHADER_UNIFORM_VEC4, volCount);
    if (s_locVolYBounds >= 0) SetShaderValue(s_raymarchShader, s_locVolYBounds, &volYBounds, SHADER_UNIFORM_VEC2);
    if (s_locVolTime >= 0) SetShaderValue(s_raymarchShader, s_locVolTime, &volTime, SHADER_UNIFORM_FLOAT);
    if (s_locCarverCount >= 0) SetShaderValue(s_raymarchShader, s_locCarverCount, &carverCount, SHADER_UNIFORM_INT);
    if (carverCount > 0) {
        if (s_locCarvA >= 0) SetShaderValueV(s_raymarchShader, s_locCarvA, carvA, SHADER_UNIFORM_VEC4, carverCount);
        if (s_locCarvB >= 0) SetShaderValueV(s_raymarchShader, s_locCarvB, carvB, SHADER_UNIFORM_VEC4, carverCount);
        if (s_locCarvC >= 0) SetShaderValueV(s_raymarchShader, s_locCarvC, carvC, SHADER_UNIFORM_VEC4, carverCount);
        if (s_locCarvD >= 0) SetShaderValueV(s_raymarchShader, s_locCarvD, carvD, SHADER_UNIFORM_VEC4, carverCount);
    }
    if (s_locTemporalEnabled >= 0) {
        float tOn = useTemporal ? 1.0f : 0.0f;
        float tPhase = (float)fmod((double)(++s_temporalFrameIdx) * 0.6180339887498949, 1.0);
        SetShaderValue(s_raymarchShader, s_locTemporalEnabled, &tOn, SHADER_UNIFORM_FLOAT);
        if (s_locTemporalPhase >= 0) SetShaderValue(s_raymarchShader, s_locTemporalPhase, &tPhase, SHADER_UNIFORM_FLOAT);
        if (useTemporal) {
            Matrix prevVP = prevDepthCam.hasViewProjection
                                ? prevDepthCam.viewProjection
                                : MatrixInvert(prevDepthCam.inverseViewProjection);
            if (s_locPrevViewProj >= 0) SetShaderValueMatrix(s_raymarchShader, s_locPrevViewProj, prevVP);
            SetShaderValueTexture(s_raymarchShader, s_locPrevVolTex, s_volumetricTarget[readSlot].texture);
            SetShaderValueTexture(s_raymarchShader, s_locPrevDepthTex, prevDepthTex);
        }
    }

    if (shadowEnabled > 0.5f)
        SetShaderValueTexture(s_raymarchShader, s_locShadowMap, shadowMap);
    if (staticShadowEnabled > 0.5f)
        SetShaderValueTexture(s_raymarchShader, s_locStaticShadowMap, staticShadowMap);

    Rectangle srcRect = { 0.0f, 0.0f, (float)sceneDepth.width, -(float)sceneDepth.height };
    Rectangle dstRect = { 0.0f, 0.0f, (float)s_lowWidth, (float)s_lowHeight };
    DrawTexturePro(sceneDepth, srcRect, dstRect, (Vector2){ 0, 0 }, 0.0f, WHITE);

    rlDrawRenderBatchActive();
    EndShaderMode();
    rlEnableColorBlend();
    EndTextureMode();
    s_volCur = writeSlot;
    s_volHistoryValid = s_temporalEnabled && (s_volumetricTarget[1].id != 0);
    PASS_MARK("fog_raymarch");

    const bool useFastVolComp = useTemporal && FogShaderValid(s_heightFogCompositeShader);
    AtmosphereAerialParams fusedVolAp;
    const bool fuseVolAerial = useFastVolComp && s_locHfCompAerialEnabled >= 0 &&
                               preCompositeFn == AtmosphereLUT_RenderAerialPerspective &&
                               AtmosphereLUT_GetAerialParams(camera, &fusedVolAp);

    // Run pre-composite (e.g. aerial perspective) before opening the HDR scene target when
    // not fused into the fog composite pass so both still share a single render pass on fb=1.
    if (preCompositeFn && !fuseVolAerial) preCompositeFn(camera);

    // --- PASS 2: Depth-Aware Bilateral Upsample & Composite into Scene Target ---
    SceneTargets_BeginVFXBody();

    rlDrawRenderBatchActive();
    rlViewport(0, 0, SceneTargets_GetWidth(), SceneTargets_GetHeight());
    rlMatrixMode(RL_PROJECTION);
    rlPushMatrix();
    rlLoadIdentity();
    rlOrtho(0, SceneTargets_GetWidth(), SceneTargets_GetHeight(), 0, 0.0f, 1.0f);
    rlMatrixMode(RL_MODELVIEW);
    rlPushMatrix();
    rlLoadIdentity();

    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    // Temporal accumulation already denoises blue-noise jitter across frames, so the
    // 4-tap (2x2) depth-aware bilateral upsample preserves silhouettes at 56% fewer taps.
    Shader volCompSh = useFastVolComp ? s_heightFogCompositeShader : s_compositeShader;
    const int locCompTexel  = useFastVolComp ? s_locHfCompLowTexel       : s_locCompLowTexel;
    const int locCompThresh = useFastVolComp ? s_locHfCompDepthThreshold : s_locCompDepthThreshold;
    const int locCompFar    = useFastVolComp ? s_locHfCompDepthFar       : s_locCompDepthFar;
    const int locCompDepth  = useFastVolComp ? s_locHfCompFullDepth      : s_locCompFullDepth;
    BeginShaderMode(volCompSh);

    Vector2 lowTexel = { 1.0f / (float)s_lowWidth, 1.0f / (float)s_lowHeight };
    float depthThreshold = 2.0f;
    SetShaderValue(volCompSh, locCompTexel, &lowTexel, SHADER_UNIFORM_VEC2);
    SetShaderValue(volCompSh, locCompThresh, &depthThreshold, SHADER_UNIFORM_FLOAT);
    SetShaderValue(volCompSh, locCompFar, &depthFar, SHADER_UNIFORM_FLOAT);

    SetShaderValueTexture(volCompSh, locCompDepth, sceneDepth);
    if (useFastVolComp) FogBindFusedAerialUniforms(volCompSh, fuseVolAerial ? &fusedVolAp : NULL);

    Rectangle volSrcRect = { 0.0f, 0.0f, (float)s_lowWidth, -(float)s_lowHeight };
    /* Match actual SceneTargets dimensions under adaptive render scale. */
    Rectangle fullDstRect = { 0.0f, 0.0f, (float)SceneTargets_GetWidth(), (float)SceneTargets_GetHeight() };
    DrawTexturePro(s_volumetricTarget[s_volCur].texture, volSrcRect, fullDstRect, (Vector2){ 0, 0 }, 0.0f, WHITE);

    EndShaderMode();
    EndBlendMode();

    rlDrawRenderBatchActive();
    rlMatrixMode(RL_PROJECTION);
    rlPopMatrix();
    rlMatrixMode(RL_MODELVIEW);
    rlPopMatrix();
    SceneTargets_EndVFXLayer();
}

void VolumetricFog_Render(Camera3D camera)
{
    VolumetricFog_RenderWithPreComposite(camera, NULL);
}
