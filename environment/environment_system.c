#include "environment_system.h"
#include "environment/weather_system.h"
#include "environment/wind/wind_system.h"
#include "core/resource_manager.h"
#include "core/motion/motion_fields.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <float.h>
#include <limits.h>
#include <string.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h> // getenv, strtod

#ifndef PI
#define PI 3.14159265358979323846f
#endif

static Vector3 s_sunDirection = {-0.54545455f, -0.63636364f, 0.54545455f};
static Color s_sunColor = {255, 245, 230, 255};
static float s_sunIntensity = 1.0f;
static Color s_ambientColor = {50, 50, 70, 255};
static Color s_shadowColor = {8, 8, 12, 180};
static Color s_cachedSkyAmbient = {62, 62, 94, 255};
static Color s_cachedGroundAmbient = {27, 22, 28, 255};
static Vector3 s_groundBounceTint = {0.55f, 0.45f, 0.40f};

static EnvFogConfig s_fogConfig = {
    .color = {30, 30, 40, 255},
    .start = 200.0f,
    .end = 1200.0f,
    .density = 0.001f,
    .enabled = false};

static AtmosphereProfile s_atmosphereProfile = {
    .color = {30, 30, 40, 255},
    .start = 200.0f,
    .end = 1200.0f,
    .enabled = false,
    .optics = {
        .rayleighLMS = {0.0076224f, 0.012935f, 0.024845f},
        .mieScattering = 0.002f,
        .mieAnisotropy = 0.80f,
        .multipleScatteringAmp = 2.16f},
    .density = {.baseDensity = 0.001f, .heightFalloff = 0.05f, .baseAltitude = 0.0f, .enableSigmoidLayer = false, .layerAltitude = 5.0f, .layerThickness = 3.0f, .layerDensity = 0.005f}};

static LocalFogVolume s_fogVolumes[MAX_LOCAL_FOG_VOLUMES] = {0};
static int s_activeFogIndices[MAX_LOCAL_FOG_VOLUMES] = {0};
static int s_activeFogCount = 0;
static int s_nextFogVolumeId = 1;
static unsigned int s_fogFlags[MAX_LOCAL_FOG_VOLUMES] = {0};
static FogVolumeAdvection s_fogAdvect[MAX_LOCAL_FOG_VOLUMES] = {0};
static double s_fogWindX, s_fogWindZ;
static FogVolumeOptics s_fogOptics[MAX_LOCAL_FOG_VOLUMES] = {0};
static bool s_fogOpticsSet[MAX_LOCAL_FOG_VOLUMES] = {0};

typedef struct FogCarverRuntime {
    int id;
    bool active;
    FogCarverShape shape;
    Vector3 start;
    Vector3 end;
    float radius;
    float strength;
    float softness;
    float rimCompression;
    float rimWidth;
    float duration;
    float attackSec;
    float fadeSec;
    float age;
    float waveSpeed;
    float waveStartRadius;
    float waveEndRadius;
    Vector3 pathPoints[FOG_CARVER_MAX_PATH_POINTS];
    int pathPointCount;
} FogCarverRuntime;

static FogCarverRuntime s_fogCarvers[MAX_FOG_CARVERS] = {0};
static int s_activeCarverCount = 0;
static int s_nextFogCarverId = 1;
typedef struct FogMotionState {
    FogMotionResponse response;
    Vector3 inducedVelocity;
    bool enabled;
} FogMotionState;
static FogMotionState s_fogMotion[MAX_LOCAL_FOG_VOLUMES];

static unsigned int s_lightingVersion = 1;

// --- Time-of-Day dynamic lighting cycle state ---
static EnvLightingPreset s_todPresets[MAX_TIME_OF_DAY_PRESETS];
static float s_todTimePoints[MAX_TIME_OF_DAY_PRESETS];
static int s_todCount = 0;
static double s_todCurrentTime = 0.0;
static float s_todSpeed = 0.0f;
// Clock advances every frame; lighting is sampled at a configurable rate.
// Carry the fractional remainder to avoid frame-rate-dependent evaluation rates.
#define ENV_TOD_EVAL_HZ_DEFAULT 20.0
static double s_todEvalInterval = -1.0;
static double s_todEvalAccum = 0.0;
static bool s_todEvalPending = false;

static EnvCloudShadowConfig s_cloudShadow = {
    .enabled = false,
    .strength = 0.22f,
    .worldSize = 96.0f,
    .planeHeight = 80.0f,
    .coverage = 0.48f,
    .softness = 0.16f,
    .windSpeedScale = 0.55f};
static Vector2 s_cloudDriftUV = {0};
static double s_cloudPhaseX = 0.0, s_cloudPhaseY = 0.0;
static unsigned int s_cloudVersion = 1;
static Texture2D s_cloudNoise = {0};
static EnvCloudShadowFrame s_cachedCloudFrame = {0};
static bool s_cloudFrameDirty = true;

// Was 16. With more than 16 distinct cloud-receiving shaders the round-robin
// replacement below evicts entries every frame, and every eviction costs four
// GetShaderLocation() string lookups plus a full uniform re-upload. Keep a modest cache for common material shaders.
#define ENV_CLOUD_SHADER_CACHE_CAPACITY 64
#define ENV_CLOUD_TEXTURE_SLOT 3
typedef struct
{
    unsigned int shaderId;
    const int *shaderLocs;
    int uvLocation, shapeLocation, projectionLocation, noiseLocation;
    bool boundValid;
    Vector4 boundUV, boundShape;
    Vector2 boundProjection;
    unsigned int boundTextureId;
} EnvCloudShaderLocations;
static EnvCloudShaderLocations s_cloudShaderLocations[ENV_CLOUD_SHADER_CACHE_CAPACITY];
static unsigned int s_cloudShaderReplacement = 0;
static EnvCloudShaderLocations *s_lastCloudLocations = NULL; // O(1) hit when the same shader binds repeatedly

static bool s_fogPoolWarned = false;

// Zero is reserved for consumers that have never cached an environment frame.
static inline void EnvBumpVersion(unsigned int *version)
{
    if (++(*version) == 0u) ++(*version);
}

static double EnvWrap01(double value)
{
    double phase = value - floor(value);
    return phase < 1.0 ? phase : 0.0;
}

static bool EnvFiniteVec3(Vector3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static inline unsigned char EnvClampByteF(float v)
{
    if (v < 0.0f)
        return 0;
    if (v > 255.0f)
        return 255;
    return (unsigned char)v;
}

static inline void EnvRefreshHemisphericAmbient(void)
{
    s_cachedSkyAmbient = (Color){
        EnvClampByteF(s_ambientColor.r * 1.25f),
        EnvClampByteF(s_ambientColor.g * 1.25f),
        EnvClampByteF(s_ambientColor.b * 1.35f),
        255};
    s_cachedGroundAmbient = (Color){
        EnvClampByteF(s_ambientColor.r * s_groundBounceTint.x),
        EnvClampByteF(s_ambientColor.g * s_groundBounceTint.y),
        EnvClampByteF(s_ambientColor.b * s_groundBounceTint.z),
        255};
}

static void FogVolume_RebuildActiveList(void)
{
    int count = 0;
    for (int i = 0; i < MAX_LOCAL_FOG_VOLUMES; i++)
    {
        if (s_fogVolumes[i].active)
        {
            s_activeFogIndices[count++] = i;
        }
    }
    s_activeFogCount = count;
}

static float EnvCloudClamp(float value, float minimum, float maximum, float fallback)
{
    if (!isfinite(value))
        return fallback;
    return fminf(fmaxf(value, minimum), maximum);
}

static inline bool EnvColorEq(Color a, Color b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static inline bool EnvVec3Eq(Vector3 a, Vector3 b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

void Environment_SetGroundBounceTint(Vector3 rgbMultiplier)
{
    Vector3 next = {
        EnvCloudClamp(rgbMultiplier.x, 0.0f, 1.5f, 0.55f),
        EnvCloudClamp(rgbMultiplier.y, 0.0f, 1.5f, 0.45f),
        EnvCloudClamp(rgbMultiplier.z, 0.0f, 1.5f, 0.40f)
    };
    if (EnvVec3Eq(s_groundBounceTint, next))
        return;
    s_groundBounceTint = next;
    EnvRefreshHemisphericAmbient();
    EnvBumpVersion(&s_lightingVersion);
}

Vector3 Environment_GetGroundBounceTint(void)
{
    return s_groundBounceTint;
}

void Environment_ResetGroundBounceTint(void)
{
    Environment_SetGroundBounceTint((Vector3){0.55f, 0.45f, 0.40f});
}

static inline Vector3 EnvNormalizeSunOrDefault(Vector3 dir, Vector3 fallback)
{
    if (!EnvFiniteVec3(dir)) return fallback;
    float scale = fmaxf(fabsf(dir.x), fmaxf(fabsf(dir.y), fabsf(dir.z)));
    if (scale <= 1e-20f) return fallback;
    if (scale >= 0.5f && scale <= 1.0f)
    {
        float lengthSq = Vector3DotProduct(dir,dir);
        if (fabsf(lengthSq - 1.0f) <= 1e-6f) return dir;
    }
    // Divide component-wise before computing length to avoid overflow/underflow.
    Vector3 unit = {dir.x / scale, dir.y / scale, dir.z / scale};
    float lenSq = Vector3DotProduct(unit, unit);
    return Vector3Scale(unit, 1.0f / sqrtf(lenSq));
}

static void EnvCloudDirty(void)
{
    EnvBumpVersion(&s_cloudVersion);
    s_cloudFrameDirty = true;
}

static inline void EnvSunDirectionChanged(void)
{
    EnvBumpVersion(&s_lightingVersion);
    EnvCloudDirty();
}

static void EnvResetCloudDrift(void)
{
    s_cloudPhaseX = s_cloudPhaseY = 0.0;
    s_cloudDriftUV = (Vector2){0};
}

static void EnvUpdateCloudShadow(float dt)
{
    if (!s_cloudShadow.enabled || s_cloudShadow.windSpeedScale == 0.0f) return;
    WindMacroConfig wind = Wind_GetMacro();
    double scale = (double)s_cloudShadow.windSpeedScale / s_cloudShadow.worldSize * dt;
    // Preserve sub-float increments; UVs remain periodic even after long sessions.
    if (isfinite(wind.baseDirection.x) && wind.baseDirection.x != 0.0f)
        s_cloudPhaseX = EnvWrap01(s_cloudPhaseX + fmod(wind.baseDirection.x * scale, 1.0));
    if (isfinite(wind.baseDirection.z) && wind.baseDirection.z != 0.0f)
        s_cloudPhaseY = EnvWrap01(s_cloudPhaseY + fmod(wind.baseDirection.z * scale, 1.0));
    s_cloudDriftUV = (Vector2){(float)s_cloudPhaseX, (float)s_cloudPhaseY};
    s_cachedCloudFrame.uvTransform.y = s_cloudDriftUV.x;
    s_cachedCloudFrame.uvTransform.z = s_cloudDriftUV.y;
}

void Environment_InvalidateCloudShaderCache(void)
{
    memset(s_cloudShaderLocations, 0, sizeof(s_cloudShaderLocations));
    s_cloudShaderReplacement = 0;
    s_lastCloudLocations = NULL;
}

void Environment_Init(void)
{
    s_sunDirection = EnvNormalizeSunOrDefault(s_sunDirection, (Vector3){0,-1,0});
    s_sunIntensity = 1.0f;
    EnvRefreshHemisphericAmbient();
    EnvBumpVersion(&s_lightingVersion);
    s_cloudShadow.enabled = false;
    s_fogWindX = s_fogWindZ = 0.0;
    EnvResetCloudDrift();
    EnvCloudDirty();
    // ResourceManager owns the texture. Do not unload a shared handle here.
    s_cloudNoise = (Texture2D){0};
    Environment_InvalidateCloudShaderCache();
    FogVolume_RebuildActiveList();
    Weather_Init();
}

static inline unsigned char EnvLerpByte(unsigned char a, unsigned char b, float t)
{
    float v = (float)a + ((float)b - (float)a) * t + 0.5f;
    if (v < 0.0f)
        v = 0.0f;
    if (v > 255.0f)
        v = 255.0f;
    return (unsigned char)v;
}

static inline Color EnvLerpColor(Color a, Color b, float t)
{
    Color out;
    out.r = EnvLerpByte(a.r, b.r, t);
    out.g = EnvLerpByte(a.g, b.g, t);
    out.b = EnvLerpByte(a.b, b.b, t);
    out.a = EnvLerpByte(a.a, b.a, t);
    return out;
}

static Vector3 EnvSlerpDirection(Vector3 a, Vector3 b, float t)
{
    if (t <= 0.0f || EnvVec3Eq(a, b)) return a;
    if (t >= 1.0f) return b;
    float d = fminf(1.0f, fmaxf(-1.0f, Vector3DotProduct(a, b)));
    if (d > 0.9995f)
        return EnvNormalizeSunOrDefault(Vector3Lerp(a, b, t), a);
    // Use an orthogonal tangent instead of nlerp near 180 degrees.
    Vector3 tangent = {b.x - d*a.x, b.y - d*a.y, b.z - d*a.z};
    float length = sqrtf(Vector3DotProduct(tangent, tangent));
    if (length < 1e-6f)
    {
        Vector3 axis = fabsf(a.y) < 0.9f ? (Vector3){0,1,0} : (Vector3){1,0,0};
        tangent = EnvNormalizeSunOrDefault(Vector3CrossProduct(axis, a), (Vector3){0,0,1});
        length = 0.0f;
    }
    else tangent = Vector3Scale(tangent, 1.0f / length);
    float angle = atan2f(length, d) * t;
    float c = cosf(angle), sn = sinf(angle);
    return EnvNormalizeSunOrDefault((Vector3){a.x*c+tangent.x*sn, a.y*c+tangent.y*sn, a.z*c+tangent.z*sn}, a);
}

static float EnvLerpFloat(float a, float b, float t)
{
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    return (float)((double)a + ((double)b - a)*t);
}

// Keep the legacy fog and atmosphere fields synchronized. Fog is authoritative
// in a lighting preset; the full atmosphere is authoritative in its own setter.
static AtmosphereProfile EnvSanitizeAtmosphere(AtmosphereProfile p)
{
    p.start = EnvCloudClamp(p.start, 0.0f, 1e9f, 0.0f);
    p.end = EnvCloudClamp(p.end, 0.0f, 1e9f, 1200.0f);
    if (p.end <= p.start) p.end = fmaxf(p.start + 0.01f, nextafterf(p.start, INFINITY));
    OpticalScatteringCoeffs *o = &p.optics;
    o->rayleighLMS.x = EnvCloudClamp(o->rayleighLMS.x, 0.0f, FLT_MAX, 0.0076224f);
    o->rayleighLMS.y = EnvCloudClamp(o->rayleighLMS.y, 0.0f, FLT_MAX, 0.012935f);
    o->rayleighLMS.z = EnvCloudClamp(o->rayleighLMS.z, 0.0f, FLT_MAX, 0.024845f);
    o->mieScattering = EnvCloudClamp(o->mieScattering, 0.0f, FLT_MAX, 0.002f);
    o->mieAnisotropy = EnvCloudClamp(o->mieAnisotropy, -0.999f, 0.999f, 0.8f);
    o->multipleScatteringAmp = EnvCloudClamp(o->multipleScatteringAmp, 0.0f, FLT_MAX, 2.16f);
    AtmosphericDensityProfile *d = &p.density;
    d->baseDensity = EnvCloudClamp(d->baseDensity, 0.0f, FLT_MAX, 0.001f);
    d->heightFalloff = EnvCloudClamp(d->heightFalloff, 0.0f, FLT_MAX, 0.05f);
    d->baseAltitude = EnvCloudClamp(d->baseAltitude, -1e9f, 1e9f, 0.0f);
    d->layerAltitude = EnvCloudClamp(d->layerAltitude, -1e9f, 1e9f, 5.0f);
    d->layerThickness = EnvCloudClamp(d->layerThickness, d->enableSigmoidLayer ? 0.001f : 0.0f, 1e9f, 3.0f);
    d->layerDensity = EnvCloudClamp(d->layerDensity, 0.0f, FLT_MAX, 0.0f);
    d->layerVariation = EnvCloudClamp(d->layerVariation, 0.0f, 1.0f, 0.0f);
    return p;
}

static AtmosphereProfile EnvWithFog(AtmosphereProfile p, EnvFogConfig f)
{
    p.color = f.color; p.start = f.start; p.end = f.end;
    p.enabled = f.enabled; p.density.baseDensity = f.density;
    return EnvSanitizeAtmosphere(p);
}

static EnvFogConfig EnvFogFromAtmosphere(AtmosphereProfile p)
{
    return (EnvFogConfig){p.color, p.start, p.end, p.density.baseDensity, p.enabled};
}

static bool EnvAtmosphereEq(const AtmosphereProfile *a, const AtmosphereProfile *b)
{
    const OpticalScatteringCoeffs *x = &a->optics, *y = &b->optics;
    const AtmosphericDensityProfile *d = &a->density, *e = &b->density;
    return EnvColorEq(a->color,b->color) && a->start==b->start && a->end==b->end && a->enabled==b->enabled &&
           EnvVec3Eq(x->rayleighLMS,y->rayleighLMS) && x->mieScattering==y->mieScattering &&
           x->mieAnisotropy==y->mieAnisotropy && x->multipleScatteringAmp==y->multipleScatteringAmp &&
           d->baseDensity==e->baseDensity && d->heightFalloff==e->heightFalloff && d->baseAltitude==e->baseAltitude &&
           d->enableSigmoidLayer==e->enableSigmoidLayer && d->layerAltitude==e->layerAltitude &&
           d->layerThickness==e->layerThickness && d->layerDensity==e->layerDensity &&
           d->layerVariation==e->layerVariation;
}

static void EnvCommitProfile(Color ambient, Color sun, Color shadow, Vector3 direction, AtmosphereProfile atmosphere)
{
    bool ambientChanged = !EnvColorEq(ambient,s_ambientColor);
    bool directionChanged = !EnvVec3Eq(direction,s_sunDirection);
    if (!ambientChanged && !directionChanged && EnvColorEq(sun,s_sunColor) &&
        EnvColorEq(shadow,s_shadowColor) && EnvAtmosphereEq(&atmosphere,&s_atmosphereProfile)) return;
    s_ambientColor = ambient;
    if (ambientChanged) EnvRefreshHemisphericAmbient();
    s_sunColor = sun; s_shadowColor = shadow; s_sunDirection = direction;
    s_atmosphereProfile = atmosphere;
    s_fogConfig = EnvFogFromAtmosphere(atmosphere);
    EnvBumpVersion(&s_lightingVersion);
    if (directionChanged) EnvCloudDirty();
}

static void EnvApplyBlendedPreset(const EnvLightingPreset *a, const EnvLightingPreset *b, float t)
{
    if (t <= 0.0f || a == b)
    {
        EnvCommitProfile(a->ambientColor,a->sunColor,a->shadowColor,a->sunDirection,a->atmosphere);
        return;
    }
    if (t >= 1.0f)
    {
        EnvCommitProfile(b->ambientColor,b->sunColor,b->shadowColor,b->sunDirection,b->atmosphere);
        return;
    }
    const AtmosphereProfile *x = &a->atmosphere, *y = &b->atmosphere;
    AtmosphereProfile p = *x;
    p.color = EnvLerpColor(x->color,y->color,t);
    p.start = EnvLerpFloat(x->start,y->start,t);
    p.end = EnvLerpFloat(x->end,y->end,t);
    p.enabled = x->enabled || y->enabled;
    // Fade density to zero at disabled endpoints rather than toggling at a keyframe.
    p.density.baseDensity = EnvLerpFloat(x->enabled ? x->density.baseDensity : 0.0f,
                                        y->enabled ? y->density.baseDensity : 0.0f,t);
    p.optics.rayleighLMS = (Vector3){EnvLerpFloat(x->optics.rayleighLMS.x,y->optics.rayleighLMS.x,t),
        EnvLerpFloat(x->optics.rayleighLMS.y,y->optics.rayleighLMS.y,t),
        EnvLerpFloat(x->optics.rayleighLMS.z,y->optics.rayleighLMS.z,t)};
    p.optics.mieScattering = EnvLerpFloat(x->optics.mieScattering,y->optics.mieScattering,t);
    p.optics.mieAnisotropy = EnvLerpFloat(x->optics.mieAnisotropy,y->optics.mieAnisotropy,t);
    p.optics.multipleScatteringAmp = EnvLerpFloat(x->optics.multipleScatteringAmp,y->optics.multipleScatteringAmp,t);
    p.density.heightFalloff = EnvLerpFloat(x->density.heightFalloff,y->density.heightFalloff,t);
    p.density.baseAltitude = EnvLerpFloat(x->density.baseAltitude,y->density.baseAltitude,t);
    bool layerX = x->enabled && x->density.enableSigmoidLayer;
    bool layerY = y->enabled && y->density.enableSigmoidLayer;
    p.density.enableSigmoidLayer = layerX || layerY;
    p.density.layerAltitude = EnvLerpFloat(x->density.layerAltitude,y->density.layerAltitude,t);
    p.density.layerThickness = EnvLerpFloat(x->density.layerThickness,y->density.layerThickness,t);
    if (p.density.enableSigmoidLayer) p.density.layerThickness = fmaxf(p.density.layerThickness,0.001f);
    p.density.layerDensity = EnvLerpFloat(layerX ? x->density.layerDensity : 0.0f,layerY ? y->density.layerDensity : 0.0f,t);
    p.density.layerVariation = EnvLerpFloat(x->density.layerVariation,y->density.layerVariation,t);
    if (p.end <= p.start) p.end = fmaxf(p.start + 0.01f, nextafterf(p.start, INFINITY));
    EnvCommitProfile(EnvLerpColor(a->ambientColor,b->ambientColor,t),EnvLerpColor(a->sunColor,b->sunColor,t),
        EnvLerpColor(a->shadowColor,b->shadowColor,t),EnvSlerpDirection(a->sunDirection,b->sunDirection,t),p);
}

static void EnvEvaluateTimeOfDay(void)
{
    if (s_todCount <= 0)
        return;
    if (s_todCount == 1)
    {
        EnvApplyBlendedPreset(&s_todPresets[0], &s_todPresets[0], 0.0f);
        return;
    }

    double t = s_todCurrentTime;
    if (t < s_todTimePoints[0] || t >= s_todTimePoints[s_todCount - 1])
    {
        double segStart = s_todTimePoints[s_todCount - 1];
        double segEnd = (double)s_todTimePoints[0] + 1.0;
        double tt = (t < s_todTimePoints[0]) ? (t + 1.0f) : t;
        double span = segEnd - segStart;
        float f = (span > 0.0) ? (tt - segStart) / span : 0.0f;
        EnvApplyBlendedPreset(&s_todPresets[s_todCount - 1], &s_todPresets[0], f);
        return;
    }

    for (int i = 0; i < s_todCount - 1; i++)
    {
        if (t >= s_todTimePoints[i] && t < s_todTimePoints[i + 1])
        {
            double span = s_todTimePoints[i + 1] - s_todTimePoints[i];
            float f = (span > 0.0) ? (t - s_todTimePoints[i]) / span : 0.0f;
            EnvApplyBlendedPreset(&s_todPresets[i], &s_todPresets[i + 1], f);
            return;
        }
    }
}

static double EnvTodEvalInterval(void)
{
    if (s_todEvalInterval < 0.0)
    {
        double hz = ENV_TOD_EVAL_HZ_DEFAULT;
        const char *e = getenv("WUXING_TOD_HZ");
        if (e)
        {
            char *end;
            double v = strtod(e, &end);
            if (end != e && *end == '\0' && isfinite(v) && v >= 0.0)
                hz = v == 0.0 ? 0.0 : fmin(fmax(v,0.001),1000.0);
        }
        s_todEvalInterval = hz > 0.0 ? 1.0 / hz : 0.0;
    }
    return s_todEvalInterval;
}

// Opt-in diagnostics (WUXING_ENV_DEBUG=1): every 5 s log the number of active
// local fog volumes and how many lighting-version bumps happened. A fog count
// that keeps climbing while the player stands still is a leak; ~60 bumps/s
// means something is re-evaluating lighting every frame.
static void EnvDebugTick(float dt)
{
    static int enabled = -1;
    static double accum = 0.0;
    static unsigned int lastVersion = 0;
    if (enabled < 0)
    {
        const char *value = getenv("WUXING_ENV_DEBUG");
        enabled = value && value[0] == '1';
        lastVersion = s_lightingVersion;
    }
    if (!enabled)
        return;
    accum += dt;
    if (accum < 5.0f)
        return;
    TraceLog(LOG_INFO, "ENV_DEBUG: fogVolumes=%d/%d lightingVersion=+%u in %.1fs todSpeed=%.6f",
             s_activeFogCount, MAX_LOCAL_FOG_VOLUMES, s_lightingVersion - lastVersion, accum, s_todSpeed);
    accum = 0.0f;
    lastVersion = s_lightingVersion;
}

Vector2 FogVolume_GetWindTravel(void)
{
    return (Vector2){(float)s_fogWindX, (float)s_fogWindZ};
}

static bool EnvHasWindLayer(void)
{
    const AtmosphericDensityProfile *d = &s_atmosphereProfile.density;
    return s_atmosphereProfile.enabled && d->enableSigmoidLayer && d->baseDensity > 0.0f &&
           d->layerDensity > 0.0f && d->layerVariation > 0.0f;
}

void Environment_Update(float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    EnvDebugTick(dt);
    EnvUpdateCloudShadow(dt);
    Weather_Update(dt);

    // Compact the sorted active list only when volumes expire; no pool rescan.
    int write = 0;
    bool windMist = EnvHasWindLayer();
    for (int i = 0; i < s_activeFogCount; ++i)
    {
        int slot = s_activeFogIndices[i];
        LocalFogVolume *v = &s_fogVolumes[slot];
        if (v->maxLifetime > 0.0f)
        {
            v->lifetime -= dt;
            if (v->lifetime <= 0.0f)
            {
                v->active = false; v->id = 0;
                s_fogMotion[slot] = (FogMotionState){0};
                s_fogFlags[slot] = 0;
                s_fogAdvect[slot] = (FogVolumeAdvection){0};
                s_fogOptics[slot] = (FogVolumeOptics){0};
                s_fogOpticsSet[slot] = false;
                continue;
            }
        }
        // Preserve legacy semantics: only transient fog drifts automatically.
        if (v->maxLifetime > 0.0f && (v->driftVelocity.x || v->driftVelocity.y || v->driftVelocity.z))
        {
            double x = (double)v->position.x + (double)v->driftVelocity.x*dt;
            double y = (double)v->position.y + (double)v->driftVelocity.y*dt;
            double z = (double)v->position.z + (double)v->driftVelocity.z*dt;
            if (fabs(x)<=FLT_MAX && fabs(y)<=FLT_MAX && fabs(z)<=FLT_MAX)
                v->position = (Vector3){(float)x,(float)y,(float)z};
        }
        if (s_fogAdvect[slot].mode == FOG_ADVECT_WIND) windMist = true;
        if (write != i) s_activeFogIndices[write] = slot;
        ++write;
    }
    if (write != s_activeFogCount) s_fogPoolWarned = false;
    s_activeFogCount = write;
    // Integrate velocity once per simulation step. Multiplying the current
    // wind by elapsed time would jump the whole field on a direction change.
    if (windMist) {
        const Vector3 wind = Wind_GetMacro().baseDirection;
        const double x = s_fogWindX + (double)wind.x * dt;
        const double z = s_fogWindZ + (double)wind.z * dt;
        if (fabs(x) < FLT_MAX && fabs(z) < FLT_MAX) {
            s_fogWindX = x;
            s_fogWindZ = z;
        }
    } else s_fogWindX = s_fogWindZ = 0.0;

    /* Tick transient fog carvers. */
    if (s_activeCarverCount > 0) {
        int live = 0;
        for (int i = 0; i < MAX_FOG_CARVERS; ++i) {
            if (!s_fogCarvers[i].active) continue;
            s_fogCarvers[i].age += dt;
            if (s_fogCarvers[i].duration > 0.0f && s_fogCarvers[i].age >= s_fogCarvers[i].duration) {
                s_fogCarvers[i].active = false;
                s_fogCarvers[i].id = 0;
            } else {
                ++live;
            }
        }
        s_activeCarverCount = live;
    }

    if (s_todSpeed == 0.0f || s_todCount <= 0) return;
    s_todCurrentTime = EnvWrap01(s_todCurrentTime + fmod((double)s_todSpeed * dt, 1.0));
    double interval = EnvTodEvalInterval();
    s_todEvalAccum += dt;
    if (interval <= 0.0 || s_todEvalAccum >= interval)
    {
        s_todEvalAccum = interval > 0.0 ? fmod(s_todEvalAccum, interval) : 0.0;
        s_todEvalPending = false;
        EnvEvaluateTimeOfDay();
    }
    else s_todEvalPending = true;
}

// Legacy fake decals are disabled. Keep these ABI-compatible no-ops together.
// In particular, never flush or mutate depth/culling for an empty render pass.
void Environment_BeginShadowBatch(void) {}
void Environment_EndShadowBatch(void) {}
void Environment_DrawSmartShadow(Vector3 pos, EnvShadowShapeType shape, float width, float height)
{
    (void)pos; (void)shape; (void)width; (void)height;
}

Vector3 Environment_GetSunDirection(void) { return s_sunDirection; }
void Environment_SetSunDirection(Vector3 dir)
{
    Vector3 n = EnvNormalizeSunOrDefault(dir, s_sunDirection);
    if (EnvVec3Eq(n, s_sunDirection))
        return;
    s_sunDirection = n;
    EnvSunDirectionChanged();
}

Color Environment_GetSunColor(void) { return s_sunColor; }
void Environment_SetSunColor(Color col)
{
    if (EnvColorEq(col, s_sunColor))
        return;
    s_sunColor = col;
    EnvBumpVersion(&s_lightingVersion);
}

float Environment_GetSunIntensity(void) { return s_sunIntensity; }
void Environment_SetSunIntensity(float intensity)
{
    float resolved = isfinite(intensity) ? fminf(fmaxf(intensity, 0.0f), 64.0f) : 1.0f;
    if (resolved != s_sunIntensity)
    {
        s_sunIntensity = resolved;
        EnvBumpVersion(&s_lightingVersion);
    }
}

Color Environment_GetAmbientColor(void) { return s_ambientColor; }
void Environment_SetAmbientColor(Color col)
{
    if (EnvColorEq(col, s_ambientColor))
        return;
    s_ambientColor = col;
    EnvRefreshHemisphericAmbient();
    EnvBumpVersion(&s_lightingVersion);
}

Color Environment_GetSkyAmbient(void) { return s_cachedSkyAmbient; }
Color Environment_GetGroundAmbient(void) { return s_cachedGroundAmbient; }

Color Environment_GetShadowColor(void) { return s_shadowColor; }
void Environment_SetShadowColor(Color col)
{
    if (EnvColorEq(col, s_shadowColor))
        return;
    s_shadowColor = col;
    EnvBumpVersion(&s_lightingVersion);
}

EnvFogConfig Environment_GetFogConfig(void) { return s_fogConfig; }
void Environment_SetFogConfig(EnvFogConfig config)
{
    AtmosphereProfile p = EnvWithFog(s_atmosphereProfile, config);
    EnvCommitProfile(s_ambientColor,s_sunColor,s_shadowColor,s_sunDirection,p);
}

AtmosphereProfile Environment_DeriveAtmosphere(EnvFogConfig fog, float direct)
{
    AtmosphereProfile p = EnvWithFog(s_atmosphereProfile, fog);
    const float density = isfinite(fog.density) && fog.density > 0.0f ? fog.density : 0.0f;
    const float scale = isfinite(direct) ? EnvCloudClamp(direct, 0.0f, 4.0f, 1.0f) : 1.0f;
    p.optics.mieScattering = EnvCloudClamp(density * 0.45f * (0.8f + 0.2f * scale), 0.0015f, 0.008f, 0.002f);
    p.optics.mieAnisotropy = 0.80f;
    p.density.heightFalloff = 0.24f;
    p.density.baseAltitude = -1.5f;
    p.density.enableSigmoidLayer = p.enabled;
    p.density.layerAltitude = 2.4f;
    p.density.layerThickness = 3.4f;
    p.density.layerDensity = density * 0.5f;
    p.density.layerVariation = 0.0f;
    return EnvSanitizeAtmosphere(p);
}

AtmosphereProfile Environment_DeriveRiverAtmosphere(EnvFogConfig fog, float direct, float waterAltitude)
{
    AtmosphereProfile p = Environment_DeriveAtmosphere(fog, direct);
    // A broad background scale height separates distant roofs even above
    // the dense, shallow inversion. Both elevations follow the same datum.
    float water = EnvCloudClamp(waterAltitude, -1e9f, 1e9f, 0.0f);
    p.density.baseAltitude = water;
    p.density.heightFalloff = 0.038f;
    p.density.layerAltitude = water + 0.95f;
    p.density.layerThickness = 1.65f;
    p.density.layerDensity = fminf(p.density.baseDensity * 1.45f, 0.018f);
    p.density.layerVariation = 0.82f;
    // Broader forward lobe gives a softer glow at grazing sun angles.
    p.optics.mieAnisotropy = 0.68f;
    p.optics.mieScattering = fminf(p.optics.mieScattering * 1.55f, 0.008f);
    return EnvSanitizeAtmosphere(p);
}

AtmosphereProfile Environment_GetAtmosphereProfile(void) { return s_atmosphereProfile; }
void Environment_SetAtmosphereProfile(const AtmosphereProfile *profile)
{
    if (!profile) return;
    EnvCommitProfile(s_ambientColor,s_sunColor,s_shadowColor,s_sunDirection,EnvSanitizeAtmosphere(*profile));
}

// Local fog: stable slot order, no heap, no signed-ID overflow.
static bool FogVolume_Validate(LocalFogVolume *v)
{
    if (v->shape != FOG_SHAPE_SPHERE && v->shape != FOG_SHAPE_BOX && v->shape != FOG_SHAPE_CYLINDER) return false;
    if (!EnvFiniteVec3(v->position) || !EnvFiniteVec3(v->extents) ||
        !isfinite(v->density) || !isfinite(v->maxLifetime) || !isfinite(v->lifetime)) return false;
    // Shape-specific extents: sphere uses x; cylinder uses x/y (z may be unused).
    if (v->extents.x <= 0 || v->extents.y < 0 || v->extents.z < 0 ||
        (v->shape != FOG_SHAPE_SPHERE && v->extents.y <= 0) ||
        (v->shape == FOG_SHAPE_BOX && v->extents.z <= 0)) return false;
    if (v->maxLifetime > 0.0f && v->lifetime <= 0.0f) return false;
    if (v->maxLifetime > 0.0f) v->lifetime = fminf(v->lifetime,v->maxLifetime);
    v->density = fmaxf(v->density,0.0f);
    v->edgeSoftness = EnvCloudClamp(v->edgeSoftness,0.0f,FLT_MAX,0.8f);
    v->emissive = EnvCloudClamp(v->emissive,0.0f,FLT_MAX,0.0f);
    if (!EnvFiniteVec3(v->driftVelocity)) v->driftVelocity = (Vector3){0};
    return true;
}

static int FogVolume_FindActiveIndex(int id)
{
    if (id <= 0) return -1;
    for (int i=0;i<s_activeFogCount;++i)
        if (s_fogVolumes[s_activeFogIndices[i]].id == id) return i;
    return -1;
}

static int FogVolume_NextId(void)
{
    int id;
    do {
        id = s_nextFogVolumeId;
        s_nextFogVolumeId = id == INT_MAX ? 1 : id + 1;
    } while (FogVolume_FindActiveIndex(id) >= 0);
    return id;
}

int FogVolume_Create(const LocalFogVolume *volume)
{
    if (!volume) return 0;
    LocalFogVolume v = *volume;
    if (!FogVolume_Validate(&v)) return 0;
    if (s_activeFogCount == MAX_LOCAL_FOG_VOLUMES)
    {
        if (!s_fogPoolWarned)
        {
            s_fogPoolWarned = true;
            TraceLog(LOG_WARNING,"ENV: local fog volume pool full (%d)",MAX_LOCAL_FOG_VOLUMES);
        }
        return 0;
    }
    int slot = 0;
    while (s_fogVolumes[slot].active) ++slot;
    v.id = FogVolume_NextId(); v.active = true;
    s_fogVolumes[slot] = v;
    s_fogMotion[slot] = (FogMotionState){0};
    s_fogFlags[slot] = 0;
    s_fogAdvect[slot] = (FogVolumeAdvection){0};
    s_fogOptics[slot] = (FogVolumeOptics){0};
    s_fogOpticsSet[slot] = false;
    int i = s_activeFogCount++;
    while (i > 0 && s_activeFogIndices[i-1] > slot)
    {
        s_activeFogIndices[i] = s_activeFogIndices[i-1]; --i;
    }
    s_activeFogIndices[i] = slot;
    return v.id;
}

void FogVolume_Update(int id, const LocalFogVolume *volume)
{
    if (!volume) return;
    int i = FogVolume_FindActiveIndex(id);
    if (i < 0) return;
    LocalFogVolume v = *volume;
    if (!FogVolume_Validate(&v)) return;
    v.id = id; v.active = true;
    s_fogVolumes[s_activeFogIndices[i]] = v;
}

void FogVolume_Destroy(int id)
{
    int i = FogVolume_FindActiveIndex(id);
    if (i < 0) return;
    int slot = s_activeFogIndices[i];
    LocalFogVolume *v = &s_fogVolumes[slot];
    v->active = false; v->id = 0;
    s_fogMotion[slot] = (FogMotionState){0};
    s_fogFlags[slot] = 0;
    s_fogAdvect[slot] = (FogVolumeAdvection){0};
    s_fogOptics[slot] = (FogVolumeOptics){0};
    s_fogOpticsSet[slot] = false;
    --s_activeFogCount;
    if (!s_activeFogCount && !EnvHasWindLayer()) s_fogWindX = s_fogWindZ = 0.0;
    for (;i<s_activeFogCount;++i) s_activeFogIndices[i] = s_activeFogIndices[i+1];
    s_fogPoolWarned = false;
}

void FogVolume_ClearAll(void)
{
    if (!EnvHasWindLayer()) s_fogWindX = s_fogWindZ = 0.0;
    memset(s_fogVolumes,0,sizeof(s_fogVolumes));
    memset(s_fogMotion,0,sizeof(s_fogMotion));
    memset(s_fogFlags,0,sizeof(s_fogFlags));
    memset(s_fogAdvect,0,sizeof(s_fogAdvect));
    memset(s_fogOptics,0,sizeof(s_fogOptics));
    memset(s_fogOpticsSet,0,sizeof(s_fogOpticsSet));
    s_activeFogCount = 0;
    s_fogPoolWarned = false;
    FogCarver_ClearAll();
    // Do not reset the ID counter: stale handles must not alias fresh volumes.
}

int FogVolume_SpawnTransient(Vector3 pos, float radius, Color color, float density, float duration)
{
    if (!isfinite(duration) || duration <= 0.0f || !isfinite(radius) || radius <= 0.0f) return 0;
    LocalFogVolume v = {0};
    v.shape = FOG_SHAPE_SPHERE; v.position = pos;
    v.extents = (Vector3){radius,radius,radius};
    v.color = color; v.density = density; v.edgeSoftness = 0.8f;
    v.lifetime = v.maxLifetime = duration;
    int id = FogVolume_Create(&v);
    if (id > 0) FogVolume_SetFlags(id, FOG_VOL_FLAG_IGNORE_FOCUS_CLEARANCE);
    return id;
}

bool FogVolume_SetMotionResponse(int id, const FogMotionResponse *response)
{
    int i=FogVolume_FindActiveIndex(id);
    if (i<0) return false;
    FogMotionState *state=&s_fogMotion[s_activeFogIndices[i]];
    if (!response || response->receiverMask==0) {
        *state=(FogMotionState){0}; return true;
    }
    if (!isfinite(response->flowCouplingPerSecond) || response->flowCouplingPerSecond<0 ||
        !isfinite(response->forceToAcceleration) || response->forceToAcceleration<0 ||
        !isfinite(response->relaxationPerSecond) || response->relaxationPerSecond<0 ||
        !isfinite(response->maxSpeedMps) || response->maxSpeedMps<=0) return false;
    // Retain the induced velocity when editing the response of a live volume.
    state->response=*response; state->enabled=true; return true;
}

void FogVolume_UpdateMotion(float dt)
{
    if (!(dt>0.0f) || !isfinite(dt)) return;
    // Bound long-frame motion; this is a bulk VFX approximation, not CFD.
    dt=fminf(dt,0.1f);
    static float s_fogWindClock = 0.0f;
    s_fogWindClock += dt;
    const ReceiverConstraints constraints={.mode=RECEIVER_FREE,.permittedAxes={1,1,1}};
    const BodyPhysicalProperties body={.massKg=1.0f,.immersionFraction=1.0f};
    for (int i=0;i<s_activeFogCount;++i) {
        int slot=s_activeFogIndices[i];
        FogMotionState *state=&s_fogMotion[slot];
        if (!state->enabled) continue;
        LocalFogVolume *v=&s_fogVolumes[slot];
        const FogMotionResponse *cfg=&state->response;
        Vector3 base=v->maxLifetime>0.0f?v->driftVelocity:(Vector3){0};
        Vector3 current=Vector3Add(base,state->inducedVelocity);
        MediumProperties medium={.densityKgM3=1.225f,.velocityMps=base};
        FieldSample sample={0};
        unsigned int queryMask = cfg->receiverMask ? (cfg->receiverMask | MOTION_RECEIVER_FOG) : MOTION_RECEIVER_FOG;
        MotionFields_SampleSpatialBodyAtOffset(v->position,current,&body,&medium,&constraints,
            dt,-dt,queryMask,NULL,&sample);
        bool hasFlow=sample.mediumWeight>0.0f && EnvFiniteVec3(sample.mediumVelocityMps);
        Vector3 target=hasFlow?sample.mediumVelocityMps:(Vector3){0};
        bool usedBgWind = false;
        if (!hasFlow && v->maxLifetime > 0.0f) {
            Vector3 bgWind = Wind_EvaluateBackgroundVelocity(v->position, s_fogWindClock);
            if (EnvFiniteVec3(bgWind) && (bgWind.x * bgWind.x + bgWind.y * bgWind.y + bgWind.z * bgWind.z) > 1e-4f) {
                target = (Vector3){ bgWind.x * 0.35f, bgWind.y * 0.20f, bgWind.z * 0.35f };
                hasFlow = true;
                usedBgWind = true;
            }
        }
        float rate=hasFlow?(usedBgWind ? fminf(cfg->flowCouplingPerSecond, 1.5f) : cfg->flowCouplingPerSecond):cfg->relaxationPerSecond;
        double alpha=-expm1(-(double)rate*dt);
        double vel[3]={state->inducedVelocity.x,state->inducedVelocity.y,state->inducedVelocity.z};
        double goal[3]={target.x,target.y,target.z};
        if (hasFlow && sample.mediumIsAbsolute) { goal[0]-=base.x; goal[1]-=base.y; goal[2]-=base.z; }
        double a[3]={sample.accelerationMps2.x,sample.accelerationMps2.y,sample.accelerationMps2.z};
        // Medium relaxation is the artistic drag law; do not also integrate
        // sampled physical drag force against the same medium.
        double f[3]={(double)sample.forceNewtons.x-sample.dragForceNewtons.x,
                     (double)sample.forceNewtons.y-sample.dragForceNewtons.y,
                     (double)sample.forceNewtons.z-sample.dragForceNewtons.z};
        for(int axis=0;axis<3;++axis) {
            vel[axis]+=(goal[axis]-vel[axis])*alpha;
            if (cfg->forceToAcceleration>0.0f && isfinite(a[axis]) && isfinite(f[axis]))
                vel[axis]+=(a[axis]+f[axis]*cfg->forceToAcceleration)*dt;
        }
        double speed=hypot(hypot(vel[0],vel[1]),vel[2]);
        if (!isfinite(speed)) { state->inducedVelocity=(Vector3){0}; continue; }
        double scale=speed>cfg->maxSpeedMps?cfg->maxSpeedMps/speed:1.0;
        for(int axis=0;axis<3;++axis) vel[axis]*=scale;
        double x=(double)v->position.x+vel[0]*dt, y=(double)v->position.y+vel[1]*dt, z=(double)v->position.z+vel[2]*dt;
        if (fabs(x)<=FLT_MAX && fabs(y)<=FLT_MAX && fabs(z)<=FLT_MAX) {
            state->inducedVelocity=(Vector3){(float)vel[0],(float)vel[1],(float)vel[2]};
            v->position=(Vector3){(float)x,(float)y,(float)z};
        } else state->inducedVelocity=(Vector3){0};
    }
}

int FogVolume_GetActiveCount(void) { return s_activeFogCount; }
const LocalFogVolume *FogVolume_GetByIndex(int index)
{
    return index >= 0 && index < s_activeFogCount ? &s_fogVolumes[s_activeFogIndices[index]] : NULL;
}
const LocalFogVolume *FogVolume_GetById(int id)
{
    return FogVolume_GetByIndex(FogVolume_FindActiveIndex(id));
}

bool FogVolume_SetFlags(int id, unsigned int flags)
{
    int i = FogVolume_FindActiveIndex(id);
    if (i < 0) return false;
    s_fogFlags[s_activeFogIndices[i]] = flags;
    return true;
}

unsigned int FogVolume_GetFlags(int id)
{
    int i = FogVolume_FindActiveIndex(id);
    return i >= 0 ? s_fogFlags[s_activeFogIndices[i]] : 0u;
}

bool FogVolume_SetAdvection(int id, const FogVolumeAdvection *adv)
{
    int i = FogVolume_FindActiveIndex(id);
    if (i < 0) return false;
    int slot = s_activeFogIndices[i];
    if (!adv || adv->mode == FOG_ADVECT_NONE) {
        s_fogAdvect[slot] = (FogVolumeAdvection){0};
        return true;
    }
    FogVolumeAdvection cfg = *adv;
    if (!isfinite(cfg.speed)) cfg.speed = 1.0f;
    if (!isfinite(cfg.noiseScale) || cfg.noiseScale <= 0.0f) cfg.noiseScale = 0.35f;
    if (!isfinite(cfg.strength)) cfg.strength = 0.5f;
    cfg.strength = fminf(1.0f, fmaxf(0.0f, cfg.strength));
    float axLen = Vector3Length(cfg.axis);
    cfg.axis = (isfinite(axLen) && axLen > 1e-5f) ? Vector3Scale(cfg.axis, 1.0f / axLen) : (Vector3){0.0f, 1.0f, 0.0f};
    s_fogAdvect[slot] = cfg;
    return true;
}

bool FogVolume_GetAdvection(int id, FogVolumeAdvection *out)
{
    int i = FogVolume_FindActiveIndex(id);
    if (i < 0 || !out) return false;
    *out = s_fogAdvect[s_activeFogIndices[i]];
    return true;
}

bool FogVolume_SetOptics(int id, const FogVolumeOptics *optics)
{
    int i = FogVolume_FindActiveIndex(id);
    if (i < 0) return false;
    int slot = s_activeFogIndices[i];
    if (!optics) {
        s_fogOptics[slot] = (FogVolumeOptics){0};
        s_fogOpticsSet[slot] = false;
        return true;
    }
    FogVolumeOptics cfg = *optics;
    cfg.scatteringAlbedo = isfinite(cfg.scatteringAlbedo) ? fminf(1.0f, fmaxf(0.0f, cfg.scatteringAlbedo)) : 1.0f;
    cfg.absorptionScale  = isfinite(cfg.absorptionScale) ? fmaxf(0.0f, cfg.absorptionScale) : 0.0f;
    cfg.emissionIntensity = isfinite(cfg.emissionIntensity) ? fmaxf(0.0f, cfg.emissionIntensity) : 0.0f;
    cfg.phaseG = isfinite(cfg.phaseG) ? fminf(0.85f, fmaxf(-0.8f, cfg.phaseG)) : 0.65f;
    if (!EnvFiniteVec3(cfg.emissionColor)) cfg.emissionColor = (Vector3){0.0f, 0.0f, 0.0f};
    cfg.emissionColor.x = fmaxf(0.0f, cfg.emissionColor.x);
    cfg.emissionColor.y = fmaxf(0.0f, cfg.emissionColor.y);
    cfg.emissionColor.z = fmaxf(0.0f, cfg.emissionColor.z);
    s_fogOptics[slot] = cfg;
    s_fogOpticsSet[slot] = true;
    return true;
}

bool FogVolume_GetOptics(int id, FogVolumeOptics *out)
{
    int i = FogVolume_FindActiveIndex(id);
    if (i < 0 || !out) return false;
    int slot = s_activeFogIndices[i];
    if (!s_fogOpticsSet[slot]) return false;
    *out = s_fogOptics[slot];
    return true;
}

static bool FogCarver_ValidateDesc(const FogCarverDesc *d, FogCarverRuntime *dst)
{
    if (!d || !EnvFiniteVec3(d->start)) return false;
    if (!isfinite(d->strength) || d->strength <= 0.0f) return false;
    dst->shape = d->shape;
    dst->start = d->start;
    dst->end = EnvFiniteVec3(d->end) ? d->end : (Vector3){0.0f, 1.0f, 0.0f};
    dst->radius = (isfinite(d->radius) && d->radius > 0.01f) ? d->radius : 1.0f;
    dst->strength = fminf(1.0f, fmaxf(0.0f, d->strength));
    dst->softness = isfinite(d->softness) ? fminf(1.0f, fmaxf(0.05f, d->softness)) : 0.35f;
    dst->rimCompression = isfinite(d->rimCompression) ? fminf(2.0f, fmaxf(0.0f, d->rimCompression)) : 0.0f;
    dst->rimWidth = (isfinite(d->rimWidth) && d->rimWidth > 0.05f) ? d->rimWidth : 0.5f;
    dst->duration = (isfinite(d->duration) && d->duration > 0.0f) ? d->duration : 0.0f;
    dst->attackSec = (isfinite(d->attackSec) && d->attackSec > 0.0f) ? d->attackSec : 0.0f;
    dst->fadeSec = (isfinite(d->fadeSec) && d->fadeSec > 0.0f) ? d->fadeSec : 0.0f;
    dst->waveSpeed = (isfinite(d->waveSpeed) && d->waveSpeed > 0.0f) ? d->waveSpeed : 12.0f;
    dst->waveStartRadius = (isfinite(d->waveStartRadius) && d->waveStartRadius > 0.05f) ? d->waveStartRadius : 1.0f;
    dst->waveEndRadius = (isfinite(d->waveEndRadius) && d->waveEndRadius > 0.05f) ? d->waveEndRadius : 3.0f;
    dst->pathPointCount = 0;
    if (d->shape == FOG_CARVER_DIRECTIONAL_WAVE) {
        float len = Vector3Length(dst->end);
        if (!(len > 1e-5f)) return false;
        dst->end = Vector3Scale(dst->end, 1.0f / len);
    } else if (d->shape == FOG_CARVER_BOX) {
        dst->end.x = fmaxf(0.05f, fabsf(dst->end.x));
        dst->end.y = fmaxf(0.05f, fabsf(dst->end.y));
        dst->end.z = fmaxf(0.05f, fabsf(dst->end.z));
    } else if (d->shape == FOG_CARVER_PATH_TUBE) {
        if (!d->pathPoints || d->pathPointCount < 2) return false;
        int n = d->pathPointCount > FOG_CARVER_MAX_PATH_POINTS ? FOG_CARVER_MAX_PATH_POINTS : d->pathPointCount;
        for (int i = 0; i < n; ++i) {
            if (!EnvFiniteVec3(d->pathPoints[i])) return false;
            dst->pathPoints[i] = d->pathPoints[i];
        }
        dst->pathPointCount = n;
    }
    return true;
}

static float FogCarver_Envelope(const FogCarverRuntime *c)
{
    if (c->duration <= 0.0f) return 1.0f;
    if (c->age < 0.0f || c->age >= c->duration) return 0.0f;
    float w = 1.0f;
    if (c->attackSec > 0.0f && c->age < c->attackSec) {
        float u = c->age / c->attackSec;
        w *= u * u * (3.0f - 2.0f * u);
    }
    if (c->fadeSec > 0.0f && (c->duration - c->age) < c->fadeSec) {
        float u = (c->duration - c->age) / c->fadeSec;
        w *= u * u * (3.0f - 2.0f * u);
    }
    return fminf(1.0f, fmaxf(0.0f, w));
}

int FogCarver_Create(const FogCarverDesc *desc)
{
    FogCarverRuntime tmp = {0};
    if (!FogCarver_ValidateDesc(desc, &tmp)) return 0;
    for (int i = 0; i < MAX_FOG_CARVERS; ++i) {
        if (!s_fogCarvers[i].active) {
            if (s_nextFogCarverId <= 0 || s_nextFogCarverId >= INT_MAX - 1) s_nextFogCarverId = 1;
            tmp.id = s_nextFogCarverId++;
            tmp.active = true;
            tmp.age = 0.0f;
            s_fogCarvers[i] = tmp;
            ++s_activeCarverCount;
            return tmp.id;
        }
    }
    return 0;
}

void FogCarver_Update(int id, const FogCarverDesc *desc)
{
    if (id <= 0 || !desc) return;
    for (int i = 0; i < MAX_FOG_CARVERS; ++i) {
        if (s_fogCarvers[i].active && s_fogCarvers[i].id == id) {
            float prevAge = s_fogCarvers[i].age;
            FogCarverRuntime tmp = {0};
            if (!FogCarver_ValidateDesc(desc, &tmp)) return;
            tmp.id = id;
            tmp.active = true;
            tmp.age = prevAge;
            s_fogCarvers[i] = tmp;
            return;
        }
    }
}

void FogCarver_Destroy(int id)
{
    if (id <= 0) return;
    for (int i = 0; i < MAX_FOG_CARVERS; ++i) {
        if (s_fogCarvers[i].active && s_fogCarvers[i].id == id) {
            s_fogCarvers[i].active = false;
            s_fogCarvers[i].id = 0;
            if (s_activeCarverCount > 0) --s_activeCarverCount;
            return;
        }
    }
}

void FogCarver_ClearAll(void)
{
    memset(s_fogCarvers, 0, sizeof(s_fogCarvers));
    s_activeCarverCount = 0;
}

int FogCarver_GetActiveCount(void)
{
    return s_activeCarverCount;
}

int FogCarver_CollectGpu(Vector3 camPos, Vector3 camFwd, float maxDist,
                         Vector4 *outA, Vector4 *outB, Vector4 *outC, Vector4 *outD,
                         int maxCount)
{
    (void)camFwd;
    if (!outA || !outB || !outC || !outD || maxCount <= 0) return 0;
    int count = 0;
    float maxDistSq = (maxDist > 1.0f ? maxDist + 30.0f : 180.0f);
    maxDistSq *= maxDistSq;

    /* 1. Explicit FogCarver pool entries (path tubes CPU-tessellated into capsule segments). */
    for (int i = 0; i < MAX_FOG_CARVERS && count < maxCount; ++i) {
        const FogCarverRuntime *c = &s_fogCarvers[i];
        if (!c->active) continue;
        float env = FogCarver_Envelope(c);
        if (!(env > 0.005f)) continue;
        if (c->shape == FOG_CARVER_PATH_TUBE) {
            int segs = c->pathPointCount - 1;
            int stride = (segs > (maxCount - count)) ? ((segs + (maxCount - count) - 1) / (maxCount - count)) : 1;
            for (int s = 0; s < segs && count < maxCount; s += stride) {
                int sEnd = (s + stride < c->pathPointCount) ? (s + stride) : (c->pathPointCount - 1);
                Vector3 a = c->pathPoints[s];
                Vector3 b = c->pathPoints[sEnd];
                Vector3 mid = Vector3Scale(Vector3Add(a, b), 0.5f);
                if (Vector3DistanceSqr(mid, camPos) > maxDistSq) continue;
                outA[count] = (Vector4){a.x, a.y, a.z, 1.0f}; /* capsule */
                outB[count] = (Vector4){b.x, b.y, b.z, c->radius};
                outC[count] = (Vector4){c->strength * env, c->softness, c->rimCompression * env, 0.0f};
                outD[count] = (Vector4){0.0f, 0.0f, c->rimWidth, 0.0f};
                ++count;
            }
            continue;
        }
        if (Vector3DistanceSqr(c->start, camPos) > maxDistSq) continue;
        float frontDist = (c->shape == FOG_CARVER_DIRECTIONAL_WAVE) ? (c->waveSpeed * c->age) : 0.0f;
        float u = (c->duration > 1e-4f) ? fminf(1.0f, fmaxf(0.0f, c->age / c->duration)) : 0.0f;
        float coneR = c->waveStartRadius + (c->waveEndRadius - c->waveStartRadius) * u;
        outA[count] = (Vector4){c->start.x, c->start.y, c->start.z, (float)c->shape};
        outB[count] = (Vector4){c->end.x, c->end.y, c->end.z, c->radius};
        outC[count] = (Vector4){c->strength * env, c->softness, c->rimCompression * env, frontDist};
        outD[count] = (Vector4){c->waveStartRadius, coneR, c->rimWidth, 0.0f};
        ++count;
    }

    /* 2. Transient carvers emitted by active MotionFields (waves, wakes, vortex eyes). */
    if (count < maxCount) {
        MotionFogCarverDesc motionCarvers[8];
        int remaining = maxCount - count;
        if (remaining > 8) remaining = 8;
        int mc = MotionFields_CollectFogCarvers(motionCarvers, remaining);
        for (int i = 0; i < mc && count < maxCount; ++i) {
            const MotionFogCarverDesc *m = &motionCarvers[i];
            if (Vector3DistanceSqr(m->start, camPos) > maxDistSq) continue;
            outA[count] = (Vector4){m->start.x, m->start.y, m->start.z, (float)m->shape};
            outB[count] = (Vector4){m->end.x, m->end.y, m->end.z, m->radius};
            outC[count] = (Vector4){m->strength, m->softness, m->rimCompression, m->waveFrontDist};
            outD[count] = (Vector4){m->waveStartRadius, m->waveEndRadius, m->rimWidth, 0.0f};
            ++count;
        }
    }
    return count;
}

EnvFrameLighting Environment_GetFrameLighting(void)
{
    EnvFrameLighting frame;
    frame.sunDirection = s_sunDirection;
    frame.sunColor = s_sunColor;
    frame.skyAmbient = s_cachedSkyAmbient;
    frame.groundBounce = s_cachedGroundAmbient;
    frame.shadowColor = s_shadowColor;
    frame.fog = s_fogConfig;
    frame.atmosphere = s_atmosphereProfile;
    frame.version = s_lightingVersion;
    frame.sunIntensity = s_sunIntensity;
    return frame;
}

EnvCloudShadowConfig Environment_GetCloudShadowConfig(void)
{
    return s_cloudShadow;
}

void Environment_SetCloudShadowConfig(const EnvCloudShadowConfig *config)
{
    EnvCloudShadowConfig next = s_cloudShadow;
    bool driftReset = false;
    if (!config)
    {
        next.enabled = false;
        next.detailStrength = 0.0f;
        driftReset = s_cloudPhaseX != 0.0 || s_cloudPhaseY != 0.0;
        EnvResetCloudDrift();
    }
    else
    {
        next.enabled = config->enabled;
        next.strength = EnvCloudClamp(config->strength,0.0f,1.0f,0.22f);
        next.worldSize = EnvCloudClamp(config->worldSize,8.0f,4096.0f,96.0f);
        next.planeHeight = EnvCloudClamp(config->planeHeight,1.0f,10000.0f,80.0f);
        next.coverage = EnvCloudClamp(config->coverage,0.0f,1.0f,0.48f);
        next.softness = EnvCloudClamp(config->softness,0.01f,0.5f,0.16f);
        next.windSpeedScale = EnvCloudClamp(config->windSpeedScale,0.0f,4.0f,0.55f);
        next.detailStrength = EnvCloudClamp(config->detailStrength,0.0f,1.0f,0.0f);
    }
    bool changed = next.enabled != s_cloudShadow.enabled || next.strength != s_cloudShadow.strength ||
        next.worldSize != s_cloudShadow.worldSize || next.planeHeight != s_cloudShadow.planeHeight ||
        next.coverage != s_cloudShadow.coverage || next.softness != s_cloudShadow.softness ||
        next.windSpeedScale != s_cloudShadow.windSpeedScale ||
        next.detailStrength != s_cloudShadow.detailStrength;
    s_cloudShadow = next;
    if (next.enabled && !s_cloudNoise.id)
    {
        s_cloudNoise = ResourceManager_LoadTexture("environment/textures/cloud_noise.png");
        if (s_cloudNoise.id)
        {
            SetTextureFilter(s_cloudNoise,TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(s_cloudNoise,TEXTURE_WRAP_REPEAT);
            changed = true;
        }
    }
    if (changed || driftReset) EnvCloudDirty();
}

EnvCloudShadowFrame Environment_GetCloudShadowFrame(void)
{
    if (s_cloudFrameDirty)
    {
        float sunElevation = fmaxf(-s_sunDirection.y, 0.15f);
        float daylight = EnvCloudClamp((-s_sunDirection.y - 0.02f) * (1.0f / 0.13f), 0.0f, 1.0f, 0.0f);
        daylight = daylight * daylight * (3.0f - 2.0f * daylight);
        daylight *= (1.0f - Environment_GetNightFactor());
        s_cachedCloudFrame.noiseTexture = s_cloudNoise;
        s_cachedCloudFrame.uvTransform = (Vector4){
            1.0f / s_cloudShadow.worldSize, s_cloudDriftUV.x, s_cloudDriftUV.y,
            (s_cloudShadow.enabled && s_cloudNoise.id) ? (s_cloudShadow.strength * daylight) : 0.0f};
        s_cachedCloudFrame.shape = (Vector4){
            s_cloudShadow.coverage, s_cloudShadow.softness, s_cloudShadow.planeHeight, s_cloudShadow.detailStrength};
        s_cachedCloudFrame.projection = (Vector2){
            s_sunDirection.x / sunElevation, s_sunDirection.z / sunElevation};
        s_cachedCloudFrame.version = s_cloudVersion;
        s_cloudFrameDirty = false;
    }
    return s_cachedCloudFrame;
}

void Environment_BindCloudShadowShader(Shader shader)
{
    if (!shader.id)
        return;
    EnvCloudShaderLocations *locations = NULL;
    if (s_lastCloudLocations != NULL && s_lastCloudLocations->shaderId == shader.id && s_lastCloudLocations->shaderLocs == shader.locs)
    {
        locations = s_lastCloudLocations;
    }
    else
    {
        for (int i = 0; i < ENV_CLOUD_SHADER_CACHE_CAPACITY; i++)
        {
            if (s_cloudShaderLocations[i].shaderId == shader.id && s_cloudShaderLocations[i].shaderLocs == shader.locs)
            {
                locations = &s_cloudShaderLocations[i];
                break;
            }
        }
    }
    if (!locations)
    {
        for (int i = 0; i < ENV_CLOUD_SHADER_CACHE_CAPACITY; i++)
        {
            if (!s_cloudShaderLocations[i].shaderId)
            {
                locations = &s_cloudShaderLocations[i];
                break;
            }
        }
        if (!locations)
        {
            static bool warned = false;
            if (!warned)
            {
                warned = true;
                TraceLog(LOG_WARNING, "ENV: cloud-shadow shader cache full (%d entries); "
                                      "evicting -> uniform locations re-queried every frame. "
                                      "Raise ENV_CLOUD_SHADER_CACHE_CAPACITY.",
                         ENV_CLOUD_SHADER_CACHE_CAPACITY);
            }
            locations = &s_cloudShaderLocations[s_cloudShaderReplacement++ % ENV_CLOUD_SHADER_CACHE_CAPACITY];
        }
        *locations = (EnvCloudShaderLocations){
            .shaderId = shader.id,
            .shaderLocs = shader.locs,
            .uvLocation = GetShaderLocation(shader, "u_cloudUV"),
            .shapeLocation = GetShaderLocation(shader, "u_cloudShape"),
            .projectionLocation = GetShaderLocation(shader, "u_cloudProjection"),
            .noiseLocation = GetShaderLocation(shader, "u_cloudNoise"),
            .boundValid = false,
            .boundTextureId = 0};
    }

    s_lastCloudLocations = locations;

    if (locations->uvLocation < 0 && locations->shapeLocation < 0 &&
        locations->projectionLocation < 0 && locations->noiseLocation < 0) return;
    EnvCloudShadowFrame frame = Environment_GetCloudShadowFrame();
    Vector4 u = frame.uvTransform, sh = frame.shape;
    Vector2 pr = frame.projection;
    bool first = !locations->boundValid;
    Vector4 oldU = locations->boundUV, oldSh = locations->boundShape;
    Vector2 oldPr = locations->boundProjection;
    if (locations->uvLocation >= 0 && (first || u.x!=oldU.x || u.y!=oldU.y || u.z!=oldU.z || u.w!=oldU.w))
        SetShaderValue(shader,locations->uvLocation,&u,SHADER_UNIFORM_VEC4);
    if (locations->shapeLocation >= 0 && (first || sh.x!=oldSh.x || sh.y!=oldSh.y || sh.z!=oldSh.z || sh.w!=oldSh.w))
        SetShaderValue(shader,locations->shapeLocation,&sh,SHADER_UNIFORM_VEC4);
    if (locations->projectionLocation >= 0 && (first || pr.x!=oldPr.x || pr.y!=oldPr.y))
        SetShaderValue(shader,locations->projectionLocation,&pr,SHADER_UNIFORM_VEC2);
    if (locations->noiseLocation >= 0 && frame.noiseTexture.id)
    {
        if (first || locations->boundTextureId != frame.noiseTexture.id)
        {
            int slot = ENV_CLOUD_TEXTURE_SLOT;
            SetShaderValue(shader,locations->noiseLocation,&slot,SHADER_UNIFORM_INT);
            locations->boundTextureId = frame.noiseTexture.id;
        }
        // Texture units may be overwritten by other render passes. Rebind each draw.
        rlActiveTextureSlot(ENV_CLOUD_TEXTURE_SLOT);
        rlEnableTexture(frame.noiseTexture.id);
        rlActiveTextureSlot(0);
    }
    locations->boundValid = true;
    locations->boundUV = u; locations->boundShape = sh; locations->boundProjection = pr;
}

void Environment_ApplyProfile(const EnvLightingPreset *profile)
{
    if (!profile) return;
    EnvCommitProfile(profile->ambientColor,profile->sunColor,profile->shadowColor,
        EnvNormalizeSunOrDefault(profile->sunDirection,s_sunDirection),EnvWithFog(profile->atmosphere,profile->fog));
}

void Environment_SetTimeOfDayPresets(const EnvLightingPreset *presets, const float *timePoints, int count)
{
    s_todCount = 0;
    s_todEvalPending = false;
    s_todEvalAccum = 0.0;
    if (!presets || !timePoints || count <= 0) return;
    if (count > MAX_TIME_OF_DAY_PRESETS) count = MAX_TIME_OF_DAY_PRESETS;
    // Normalize, sort and deduplicate. 1.0 aliases midnight (0.0); last wins.
    for (int i=0;i<count;++i)
    {
        if (!isfinite(timePoints[i])) continue;
        float time = (float)EnvWrap01(timePoints[i]);
        if (time >= 1.0f) time = 0.0f;
        EnvLightingPreset preset = presets[i];
        preset.sunDirection = EnvNormalizeSunOrDefault(preset.sunDirection,s_sunDirection);
        preset.atmosphere = EnvWithFog(preset.atmosphere,preset.fog);
        preset.fog = EnvFogFromAtmosphere(preset.atmosphere);
        int j = 0;
        while (j < s_todCount && s_todTimePoints[j] < time) ++j;
        if (j == s_todCount || s_todTimePoints[j] != time)
        {
            for (int k=s_todCount;k>j;--k)
            {
                s_todTimePoints[k] = s_todTimePoints[k-1];
                s_todPresets[k] = s_todPresets[k-1];
            }
            ++s_todCount;
        }
        s_todTimePoints[j] = time; s_todPresets[j] = preset;
    }
    // Also apply a newly registered cycle while paused.
    EnvEvaluateTimeOfDay();
}

void Environment_SetTimeOfDaySpeed(float cyclesPerSecond)
{
    s_todSpeed = isfinite(cyclesPerSecond) ? cyclesPerSecond : 0.0f;
    // Update() stops evaluating once the speed is 0, so flush a pending step.
    if (s_todSpeed == 0.0f && s_todEvalPending)
    {
        s_todEvalPending = false;
        s_todEvalAccum = 0.0f;
        EnvEvaluateTimeOfDay();
    }
}

void Environment_SetTimeOfDay(float t)
{
    if (!isfinite(t))
        return;
    s_todCurrentTime = EnvWrap01(t);
    s_todEvalAccum = 0.0f;
    s_todEvalPending = false;
    EnvEvaluateTimeOfDay();
}

float Environment_GetTimeOfDay(void)
{
    float t = (float)s_todCurrentTime;
    return t < 1.0f ? t : nextafterf(1.0f,0.0f);
}

static bool s_nightMode = false;
static bool s_nightModeResolved = false;

void Environment_SetNightMode(bool enabled)
{
    s_nightMode = enabled;
    s_nightModeResolved = true;
    s_cloudFrameDirty = true;
}

bool Environment_IsNightMode(void)
{
    if (!s_nightModeResolved)
    {
        const char *env = getenv("WUXING_NIGHT");
        s_nightMode = env && env[0] == '1';
        s_nightModeResolved = true;
    }
    return s_nightMode;
}

float Environment_GetNightFactor(void)
{
    if (Environment_IsNightMode()) return 1.0f;
    float sunElev = -s_sunDirection.y;
    float u = (0.08f - sunElev) / 0.20f;
    if (u <= 0.0f) return 0.0f;
    if (u >= 1.0f) return 1.0f;
    return u * u * (3.0f - 2.0f * u);
}

void Environment_ApplyMoonlightNight(void)
{
    Environment_SetNightMode(true);
    if (s_todCount > 0)
    {
        Environment_SetTimeOfDay(0.92f);
        Environment_SetSunIntensity(1.12f);
    }
    else
    {
        Environment_SetAmbientColor((Color){20, 30, 62, 255});
        Environment_SetSunColor((Color){168, 198, 252, 255});
        Environment_SetSunDirection(Vector3Normalize((Vector3){0.48f, -0.46f, -0.74f}));
        Environment_SetSunIntensity(1.12f);
        Environment_SetShadowColor((Color){4, 7, 18, 215});
        AtmosphereProfile atmos = {
            .color = {12, 18, 42, 255},
            .start = 16.0f,
            .end = 155.0f,
            .enabled = true,
            .optics = {.rayleighLMS = {0.0045f, 0.0085f, 0.0220f}, .mieScattering = 0.0048f, .mieAnisotropy = 0.82f, .multipleScatteringAmp = 1.85f},
            .density = {.baseDensity = 0.0135f, .heightFalloff = 0.28f, .baseAltitude = -1.5f, .enableSigmoidLayer = false}};
        Environment_SetAtmosphereProfile(&atmos);
    }
}
