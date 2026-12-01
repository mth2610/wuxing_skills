#include "environment/volumetric/volumetric_fog.h"
#include "environment/volumetric/volumetric_fog_distance.h"
#include "environment/volumetric/volumetric_fog_quality.h"
#include "environment/volumetric/fog_blue_noise.h"
#include "environment/environment_system.h"
#include "environment/env_shadow.h"
#include "post_process/scene_targets.h"
#include "core/gfx_quality.h"
#include "core/tuning.h"
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <stddef.h>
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
static int s_failedWidth, s_failedHeight, s_retryFrames;
static bool s_targetHdrRequested;

static FogRenderMode s_fogRenderMode = FOG_MODE_HEIGHT;

static RenderTexture2D s_volumetricTarget;
static Shader          s_raymarchShader;
static Shader          s_compositeShader;
static Shader          s_heightFogShader;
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
static int s_locHfVolYBounds;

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
static int s_locVolYBounds;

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

static void FogReleaseTarget(void) {
    if (s_volumetricTarget.id != 0) UnloadRenderTexture(s_volumetricTarget);
    s_volumetricTarget = (RenderTexture2D){0};
    s_lowWidth = s_lowHeight = 0;
}

// Allocate only when raymarching is requested, at the actual scene size.
// Failed allocations keep the old target for a future valid size, but render
// through the height shader for this frame.
static bool FogEnsureTarget(int width, int height) {
    if (width <= 0 || height <= 0) return false;
    int w = width/2 + width%2, h = height/2 + height%2;
    if (s_volumetricTarget.id && s_volumetricTarget.texture.id &&
        s_lowWidth == w && s_lowHeight == h && s_targetHdrRequested==SceneTargets_IsHDR()) return true;
    if (w==s_failedWidth && h==s_failedHeight && s_retryFrames>0) { --s_retryFrames; return false; }
    bool preferHDR=SceneTargets_IsHDR();
    RenderTexture2D next = SceneTargets_CreatePostColorTarget(w,h,preferHDR);
    if (!next.id || !next.texture.id) {
        if (next.id) UnloadRenderTexture(next);
        s_failedWidth=w; s_failedHeight=h; s_retryFrames=60;
        return false;
    }
    FogReleaseTarget();
    s_retryFrames=0;
    s_volumetricTarget = next;
    s_targetHdrRequested=preferHDR;
    s_lowWidth=w; s_lowHeight=h;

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

    const char *raymarchFs =
#ifdef __ANDROID__
        "environment/volumetric/shaders/volumetric_fog.fs";
#else
        FileExists("environment/volumetric/shaders/volumetric_fog.fs")
            ? "environment/volumetric/shaders/volumetric_fog.fs" : "core/volumetric/shaders/volumetric_fog.fs";
#endif
    s_raymarchShader = LoadShader(NULL, raymarchFs);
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
    s_locVolColorSoft      = FogShaderLocation(s_raymarchShader, "u_volColorSoft");
    if (s_locVolColorSoft < 0) s_locVolColorSoft = FogShaderLocation(s_raymarchShader, "u_volColorSoft[0]");
    s_locVolYBounds        = FogShaderLocation(s_raymarchShader, "u_volYBounds");

    const char *compositeFs =
#ifdef __ANDROID__
        "environment/volumetric/shaders/volumetric_composite.fs";
#else
        FileExists("environment/volumetric/shaders/volumetric_composite.fs")
            ? "environment/volumetric/shaders/volumetric_composite.fs" : "core/volumetric/shaders/volumetric_composite.fs";
#endif
    s_compositeShader = LoadShader(NULL, compositeFs);
    s_locCompDepthFar=FogShaderLocation(s_compositeShader,"u_depthFar");
    s_locCompFullDepth     = FogShaderLocation(s_compositeShader, "u_fullResDepthTex");
    s_locCompLowTexel      = FogShaderLocation(s_compositeShader, "u_lowResTexel");
    s_locCompDepthThreshold= FogShaderLocation(s_compositeShader, "u_depthThreshold");

    const char *heightFogFs =
#ifdef __ANDROID__
        "environment/volumetric/shaders/height_fog.fs";
#else
        FileExists("environment/volumetric/shaders/height_fog.fs")
            ? "environment/volumetric/shaders/height_fog.fs" : "core/volumetric/shaders/height_fog.fs";
#endif
    s_heightFogShader = LoadShader(NULL, heightFogFs);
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
    s_locHfVolColorSoft       = FogShaderLocation(s_heightFogShader, "u_volColorSoft");
    if (s_locHfVolColorSoft < 0) s_locHfVolColorSoft = FogShaderLocation(s_heightFogShader, "u_volColorSoft[0]");
    s_locHfVolYBounds         = FogShaderLocation(s_heightFogShader, "u_volYBounds");

    s_ready = true;
}

void VolumetricFog_Unload(void) {
    if (!s_ready) return;
    FogReleaseTarget();
    if (FogShaderValid(s_raymarchShader)) UnloadShader(s_raymarchShader);
    if (FogShaderValid(s_compositeShader)) UnloadShader(s_compositeShader);
    if (FogShaderValid(s_heightFogShader)) UnloadShader(s_heightFogShader);
    s_raymarchShader=(Shader){0}; s_compositeShader=(Shader){0}; s_heightFogShader=(Shader){0};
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
    if (mode >= FOG_MODE_VOLUMETRIC && mode <= FOG_MODE_OFF) s_fogRenderMode = mode;
}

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
    s_fogRenderMode = (FogRenderMode)((s_fogRenderMode + 1) % 3);
}

bool VolumetricFog_IsEnabled(void) { return s_enabled && s_tuningEnabled > 0.5f; }
void VolumetricFog_SetEnabled(bool enabled) { s_enabled = enabled; }

void  VolumetricFog_SetGodRayIntensity(float intensity) { s_godRayIntensity = isfinite(intensity) ? fmaxf(0.0f,intensity) : 0.0f; }
float VolumetricFog_GetGodRayIntensity(void) { return s_godRayIntensity; }

void VolumetricFog_SetDistantCoverage(float areaRatio) {
    s_distantCoverage = VolumetricFog_ClampDistantCoverage(areaRatio);
}
float VolumetricFog_GetDistantCoverage(void) { return s_distantCoverage; }

void VolumetricFog_PreFrame(void) {
    if (!s_tuningRegistered) {
        s_tuningRegistered = true;
        Tuning_RegisterFloat("volumetric_fog_enabled", &s_tuningEnabled, 1.0f);
    }
    if (!s_ready || !VolumetricFog_IsEnabled()) return;
    if (FogResolveAvailable(GfxQuality_Get()) == FOG_MODE_OFF) return;
    AtmosphereProfile atmos = Environment_GetAtmosphereProfile();
    if (!atmos.enabled || ((!(atmos.density.baseDensity > 0.0f) || (atmos.start>3.0f && s_distantCoverage<=0.0f)) && FogVolume_GetActiveCount() == 0)) return;
    int w=SceneTargets_GetWidth(), h=SceneTargets_GetHeight();
    if (w>0 && h>0) SceneTargets_RequestSoftDepthRegion((Rectangle){0,0,(float)w,(float)h});
}

void VolumetricFog_Render(Camera3D camera) {
    if (!s_ready || !VolumetricFog_IsEnabled()) return;
    if (s_fogRenderMode == FOG_MODE_OFF) return;

    GfxQuality tier = GfxQuality_Get();
    FogRenderMode renderMode = FogResolveAvailable(tier);
    if (renderMode == FOG_MODE_OFF) return;

    AtmosphereProfile atmos = Environment_GetAtmosphereProfile();
    if (!atmos.enabled || ((!(atmos.density.baseDensity > 0.0f) || (atmos.start>3.0f && s_distantCoverage<=0.0f)) && FogVolume_GetActiveCount() == 0)) return;

    if (!SceneTargets_CanRunPostPass()) return;
    Texture2D sceneDepth = SceneTargets_GetCurrentDepthTexture();
    SceneDepthCamera depthCamera;
    bool exactCamera=SceneTargets_GetCurrentDepthCamera(&depthCamera);
    if (exactCamera) camera=depthCamera.camera;
    float depthFar=exactCamera?depthCamera.farPlane:0.0f;
    int sceneWidth=SceneTargets_GetWidth(), sceneHeight=SceneTargets_GetHeight();
    if (!sceneDepth.id || sceneDepth.width<=0 || sceneDepth.height<=0 || sceneWidth<=0 || sceneHeight<=0) return;
    if (renderMode == FOG_MODE_VOLUMETRIC && !FogEnsureTarget(sceneWidth,sceneHeight)) {
        if (!FogShaderValid(s_heightFogShader)) return;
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
    if (!FogFiniteVector(camera.position) || !FogFiniteVector(camera.target) || !FogFiniteVector(camera.up)) return;
    Vector3 cameraDelta=Vector3Subtract(camera.target,camera.position);
    Vector3 cameraCross={cameraDelta.y*camera.up.z-cameraDelta.z*camera.up.y,
                         cameraDelta.z*camera.up.x-cameraDelta.x*camera.up.z,
                         cameraDelta.x*camera.up.y-cameraDelta.y*camera.up.x};
    if (!FogFiniteVector(cameraCross) || !(Vector3LengthSqr(cameraCross)>1e-12f)) return;
    // Compute camera inverse View-Projection matrix matching main.c MyBeginMode3D
    Matrix invViewProj;
    float aspect = (float)sceneWidth / (float)sceneHeight;
    float orthographic = camera.projection == CAMERA_ORTHOGRAPHIC ? 1.0f : 0.0f;
    if (!isfinite(camera.fovy) || camera.fovy <= 0.0f || (orthographic < 0.5f && camera.fovy >= 179.0f)) return;
    if (exactCamera) invViewProj=depthCamera.inverseViewProjection;
    else {
    Matrix matView = MatrixLookAt(camera.position, camera.target, camera.up);
    Matrix matProj;
    if (camera.projection == CAMERA_ORTHOGRAPHIC) {
        double top = camera.fovy * 0.5;
        double right = top * aspect;
        matProj = MatrixOrtho(-right, right, -top, top, 0.0001, 150.0);
    } else {
        double top = tan(camera.fovy * 0.5 * DEG2RAD);
        double right = top * aspect;
        matProj = MatrixFrustum(-right, right, -top, top, 1.0, 1000.0);
    }
    Matrix matViewProj = MatrixMultiply(matView, matProj);
    invViewProj = MatrixInvert(matViewProj);
    }

    Vector3 sunDir   = Environment_GetSunDirection();
    Vector3 sunColor = Vector3Scale(ColorToV3(Environment_GetSunColor()),
                                   Environment_GetSunIntensity());
    Vector3 fogColor = ColorToV3(atmos.color);

    int stepCount = (tier >= GFX_ULTRA) ? 18 : ((tier >= GFX_HIGH) ? 8 : 6);
    float maxDist = (isfinite(atmos.end) && atmos.end > 0.0f) ? atmos.end : 120.0f;
    float fogStart = VolumetricFog_EffectiveStart(
        atmos.start, Vector3Distance(camera.position, camera.target));
    Vector3 viewForward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    if (!FogFiniteVector(viewForward) || Vector3LengthSqr(viewForward)<0.5f) return;
    Vector3 fogForward = Vector3Normalize((Vector3){viewForward.x, 0.0f, viewForward.z});
    float halfViewHeight = camera.projection == CAMERA_ORTHOGRAPHIC ? camera.fovy * 0.5f
        : Vector3Distance(camera.position, camera.target) * tanf(camera.fovy * DEG2RAD * 0.5f);
    float fogSpan = atmos.start > 3.0f
        ? VolumetricFog_GroundSpan(halfViewHeight, viewForward.y) : 0.0f;
    Vector2 screenRes = { (float)s_lowWidth, (float)s_lowHeight };
    float godRay = s_godRayIntensity;

    float heightFalloff  = atmos.density.heightFalloff;
    float baseAltitude   = atmos.density.baseAltitude;
    float sigmoidEnabled = atmos.density.enableSigmoidLayer ? 1.0f : 0.0f;
    Vector3 sigmoidParams= { atmos.density.layerAltitude, atmos.density.layerThickness, atmos.density.layerDensity };
    float mieAniso       = atmos.optics.mieAnisotropy;
    float density        = isfinite(atmos.density.baseDensity) ? fmaxf(0.0f,atmos.density.baseDensity) : 0.0f;

    // Truy xuất tối đa 8 khối sương mù cục bộ (hồ nước, hoa, rừng, skill VFX)
    // Ưu tiên các khối sương mù nhất thời (transient VFX) để chiêu thức luôn hiển thị
    Vector4 volPosShape[8] = {0};
    Vector4 volExtentsDense[8] = {0};
    Vector4 volColorSoft[8] = {0};
    int volCount = 0;
    int totalActive = FogVolume_GetActiveCount();

    // Keep stable transient-first priority, but do not waste a slot on a
    // volume with no extinction or wholly beyond the raymarch distance.
    for (int pass=0;pass<2 && volCount<8;++pass) {
        for (int i=0;i<totalActive && volCount<8;++i) {
            const LocalFogVolume *v=FogVolume_GetByIndex(i);
            if (!v || (v->maxLifetime>0.0f)!=(pass==0)) continue;
            if (!VolumetricFog_PackVolume(v,camera.position,viewForward,maxDist,orthographic>0.5f,
                    &volPosShape[volCount],&volExtentsDense[volCount],&volColorSoft[volCount])) continue;
            ++volCount;
        }
    }
    if ((density<=0.0f || (fogSpan>0.0f && s_distantCoverage<=0.0f)) && volCount==0) return;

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
        if (volCount > 0 && s_locHfVolPosShape >= 0) SetShaderValueV(s_heightFogShader, s_locHfVolPosShape, volPosShape, SHADER_UNIFORM_VEC4, 8);
        if (volCount > 0 && s_locHfVolExtentsDense >= 0) SetShaderValueV(s_heightFogShader, s_locHfVolExtentsDense, volExtentsDense, SHADER_UNIFORM_VEC4, 8);
        if (volCount > 0 && s_locHfVolColorSoft >= 0) SetShaderValueV(s_heightFogShader, s_locHfVolColorSoft, volColorSoft, SHADER_UNIFORM_VEC4, 8);
        if (s_locHfVolYBounds >= 0) SetShaderValue(s_heightFogShader, s_locHfVolYBounds, &volYBounds, SHADER_UNIFORM_VEC2);

        Rectangle srcRect = { 0.0f, 0.0f, (float)sceneDepth.width, -(float)sceneDepth.height };
        Rectangle dstRect = { 0.0f, 0.0f, (float)SceneTargets_GetWidth(), (float)SceneTargets_GetHeight() };
        DrawTexturePro(sceneDepth, srcRect, dstRect, (Vector2){ 0, 0 }, 0.0f, WHITE);

        EndShaderMode();
        EndBlendMode();

        rlDrawRenderBatchActive();
        rlMatrixMode(RL_PROJECTION);
        rlPopMatrix();
        rlMatrixMode(RL_MODELVIEW);
        rlPopMatrix();
        SceneTargets_EndVFXLayer();
        PASS_MARK("fog_height");
        return;
    }

    // --- PASS 1: Low-Res Volumetric Raymarch ---
    BeginTextureMode(s_volumetricTarget);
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
    if (volCount > 0 && s_locVolPosShape >= 0) SetShaderValueV(s_raymarchShader, s_locVolPosShape, volPosShape, SHADER_UNIFORM_VEC4, 8);
    if (volCount > 0 && s_locVolExtentsDense >= 0) SetShaderValueV(s_raymarchShader, s_locVolExtentsDense, volExtentsDense, SHADER_UNIFORM_VEC4, 8);
    if (volCount > 0 && s_locVolColorSoft >= 0) SetShaderValueV(s_raymarchShader, s_locVolColorSoft, volColorSoft, SHADER_UNIFORM_VEC4, 8);
    if (s_locVolYBounds >= 0) SetShaderValue(s_raymarchShader, s_locVolYBounds, &volYBounds, SHADER_UNIFORM_VEC2);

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
    PASS_MARK("fog_raymarch");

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
    BeginShaderMode(s_compositeShader);

    Vector2 lowTexel = { 1.0f / (float)s_lowWidth, 1.0f / (float)s_lowHeight };
    float depthThreshold = 2.0f;
    SetShaderValue(s_compositeShader, s_locCompLowTexel, &lowTexel, SHADER_UNIFORM_VEC2);
    SetShaderValue(s_compositeShader, s_locCompDepthThreshold, &depthThreshold, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_compositeShader,s_locCompDepthFar,&depthFar,SHADER_UNIFORM_FLOAT);

    SetShaderValueTexture(s_compositeShader, s_locCompFullDepth, sceneDepth);

    Rectangle volSrcRect = { 0.0f, 0.0f, (float)s_lowWidth, -(float)s_lowHeight };
    /* Match actual SceneTargets dimensions under adaptive render scale. */
    Rectangle fullDstRect = { 0.0f, 0.0f, (float)SceneTargets_GetWidth(), (float)SceneTargets_GetHeight() };
    DrawTexturePro(s_volumetricTarget.texture, volSrcRect, fullDstRect, (Vector2){ 0, 0 }, 0.0f, WHITE);

    EndShaderMode();
    EndBlendMode();

    rlDrawRenderBatchActive();
    rlMatrixMode(RL_PROJECTION);
    rlPopMatrix();
    rlMatrixMode(RL_MODELVIEW);
    rlPopMatrix();
    SceneTargets_EndVFXLayer();
}
