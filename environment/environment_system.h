#ifndef ENVIRONMENT_SYSTEM_H
#define ENVIRONMENT_SYSTEM_H

#include "raylib.h"

typedef enum
{
    ENV_SHAPE_SPHERE,
    ENV_SHAPE_CYLINDER,
    ENV_SHAPE_BOX
} EnvShadowShapeType;

typedef struct
{
    Color color;
    float start;
    float end;
    float density;
    bool enabled;
} EnvFogConfig;

// Khởi tạo và cập nhật môi trường
void Environment_Init(void);
void Environment_Update(float dt);

// Legacy compatibility only: fake shadows disabled; all three calls are no-ops.
void Environment_BeginShadowBatch(void);
void Environment_EndShadowBatch(void);
void Environment_DrawSmartShadow(Vector3 pos, EnvShadowShapeType shape, float width, float height);

// Các hàm Getter / Setter cấu hình ánh sáng mặt trời
Vector3 Environment_GetSunDirection(void);
void Environment_SetSunDirection(Vector3 dir);

Color Environment_GetSunColor(void);
void Environment_SetSunColor(Color col);
float Environment_GetSunIntensity(void);
void Environment_SetSunIntensity(float intensity);

Color Environment_GetAmbientColor(void);
void Environment_SetAmbientColor(Color col);

Color Environment_GetSkyAmbient(void);
Color Environment_GetGroundAmbient(void);

// Optional per-map ground-albedo bounce multiplier (default {0.55, 0.45, 0.40} for soil;
// snowfields can set e.g. {0.84, 0.90, 1.02} so undersides receive cool bounced skylight).
void Environment_SetGroundBounceTint(Vector3 rgbMultiplier);
Vector3 Environment_GetGroundBounceTint(void);
void Environment_ResetGroundBounceTint(void);

Color Environment_GetShadowColor(void);
void Environment_SetShadowColor(Color col);

EnvFogConfig Environment_GetFogConfig(void);
void Environment_SetFogConfig(EnvFogConfig config);

// =========================================================================
// Advanced Volumetric Atmosphere & Fog (Ghost of Tsushima & Modern Optics)
// =========================================================================

typedef enum
{
    FOG_SHAPE_SPHERE,
    FOG_SHAPE_BOX,
    FOG_SHAPE_CYLINDER
} FogVolumeShape;

#define MAX_LOCAL_FOG_VOLUMES 32

typedef struct
{
    int id;
    FogVolumeShape shape;
    Vector3 position;
    Vector3 extents;
    Color color;
    float density;
    float edgeSoftness;
    float emissive;
    Vector3 driftVelocity;
    float lifetime;
    float maxLifetime;
    bool active;
} LocalFogVolume;

typedef struct
{
    Vector3 rayleighLMS;
    float mieScattering;
    float mieAnisotropy;
    float multipleScatteringAmp;
} OpticalScatteringCoeffs;

typedef struct
{
    float baseDensity;
    float heightFalloff;
    float baseAltitude;
    bool enableSigmoidLayer;
    float layerAltitude;
    float layerThickness;
    float layerDensity; // Peak extinction in m^-1, added to the height profile.
    float layerVariation; // 0..1 horizontal variation, transported by macro wind.
} AtmosphericDensityProfile;

typedef struct
{
    Color color;
    float start;
    float end;
    bool enabled;
    OpticalScatteringCoeffs optics;
    AtmosphericDensityProfile density;
} AtmosphereProfile;

AtmosphereProfile Environment_GetAtmosphereProfile(void);
void Environment_SetAtmosphereProfile(const AtmosphereProfile *profile);

// Builds a tuned AtmosphereProfile from a legacy EnvFogConfig: color/start/end/
// enabled/baseDensity come from the fog (same merge SetFogConfig performs), and
// the density/optics side receives the tuned low-mist defaults the silent
// engine profile lacks (sigmoid layer at 2.4 m, heightFalloff 0.24, Mie from
// fog density). `direct` is the map's sun-intensity scale, folded into forward
// scattering. A map that only calls SetFogConfig gets the merged fields but
// keeps the untuned density profile; callers wanting the tuned stack set this.
AtmosphereProfile Environment_DeriveAtmosphere(EnvFogConfig fog, float direct);
// Distant aerial haze and a wind-driven low layer above the water datum (m).
AtmosphereProfile Environment_DeriveRiverAtmosphere(EnvFogConfig fog, float direct, float waterAltitude);

// Local Fog Volumes (props, map points, skill VFX). Main/render thread only.
// Create/Spawn return 0 on invalid input or full pool. Transient duration must be > 0.
// Persistent volumes require maxLifetime <= 0 and explicit Destroy/ClearAll.
// Returned pointers are borrowed; do not retain across Destroy/ClearAll/slot reuse.
int FogVolume_Create(const LocalFogVolume *volume);
void FogVolume_Update(int id, const LocalFogVolume *volume);
void FogVolume_Destroy(int id);
void FogVolume_ClearAll(void);
int FogVolume_SpawnTransient(Vector3 pos, float radius, Color color, float density, float duration);
// Opt-in artistic bulk advection; existing LocalFogVolume layout is unchanged.
// Call UpdateMotion ONCE after MotionFields_Update(dt), independently of render.
// Environment_Update retains authored drift/lifetime; this adds induced motion.
typedef struct FogMotionResponse {
    unsigned int receiverMask;       // use MOTION_RECEIVER_PARTICLE, etc.
    float flowCouplingPerSecond;     // approach field medium velocity
    float forceToAcceleration;       // effective inverse mass (1/kg); 0 disables force/acceleration
    float relaxationPerSecond;       // decay when outside field
    float maxSpeedMps;                // cap induced velocity (positive)
} FogMotionResponse;
bool FogVolume_SetMotionResponse(int id, const FogMotionResponse *response);
void FogVolume_UpdateMotion(float dt);
int FogVolume_GetActiveCount(void);
const LocalFogVolume *FogVolume_GetByIndex(int index);
const LocalFogVolume *FogVolume_GetById(int id);

/* --- P2 Volumetric Fog Extensions (backward-compatible sidecars) --- */
#define FOG_VOL_FLAG_IGNORE_FOCUS_CLEARANCE (1u << 0)

bool FogVolume_SetFlags(int id, unsigned int flags);
unsigned int FogVolume_GetFlags(int id);

typedef enum {
    FOG_ADVECT_NONE = 0,
    FOG_ADVECT_CURL = 1,
    FOG_ADVECT_VORTEX = 2,
    FOG_ADVECT_TOROIDAL = 3,
    FOG_ADVECT_THERMAL_PLUME = 4,
    FOG_ADVECT_SHEAR_WAKE = 5,
    FOG_ADVECT_WIND = 6 // Anchored mist, speed is a fraction of macro wind.
} FogAdvectionMode;

typedef struct FogVolumeAdvection {
    FogAdvectionMode mode;
    float speed;        /* m/s or rad/s */
    float noiseScale;   /* spatial frequency (default 0.35) */
    float strength;     /* [0..1] density modulation amplitude */
    Vector3 axis;       /* flow/vortex axis */
} FogVolumeAdvection;

bool FogVolume_SetAdvection(int id, const FogVolumeAdvection *adv);
bool FogVolume_GetAdvection(int id, FogVolumeAdvection *out);
// Integrated XZ travel in metres for wind-driven fog. Shared by overlapping volumes.
Vector2 FogVolume_GetWindTravel(void);

typedef enum {
    FOG_EMIT_UNIFORM = 0,
    FOG_EMIT_RADIAL = 1,
    FOG_EMIT_DENSITY = 2,
    FOG_EMIT_NOISE = 3,
    FOG_EMIT_TEMPERATURE = 4
} FogEmissionProfile;

typedef struct FogVolumeOptics {
    float scatteringAlbedo;    /* sigma_s / sigma_t in [0..1], default 1.0 */
    float absorptionScale;     /* extra absorption multiplier >= 0, default 0.0 */
    Vector3 emissionColor;     /* linear RGB radiance (HDR > 1 allowed for bloom) */
    float emissionIntensity;   /* scalar radiance multiplier >= 0 */
    float phaseG;              /* Henyey-Greenstein g in [-0.8..0.85] */
    FogEmissionProfile emissionProfile;
    bool lifetimeFadeEmission; /* scale emission by lifetime envelope */
} FogVolumeOptics;

bool FogVolume_SetOptics(int id, const FogVolumeOptics *optics);
bool FogVolume_GetOptics(int id, FogVolumeOptics *out);

#define MAX_FOG_CARVERS 32
#define FOG_CARVER_MAX_PATH_POINTS 16

typedef enum {
    FOG_CARVER_SPHERE = 0,
    FOG_CARVER_CAPSULE = 1,
    FOG_CARVER_BOX = 2,
    FOG_CARVER_DIRECTIONAL_WAVE = 3,
    FOG_CARVER_PATH_TUBE = 4
} FogCarverShape;

typedef struct FogCarverDesc {
    FogCarverShape shape;
    Vector3 start;            /* center for sphere/box/dir_wave, start for capsule */
    Vector3 end;              /* end for capsule, halfExtents for box, axis for dir_wave */
    float radius;             /* radius for sphere/capsule/path_tube, halfWidth for dir_wave */
    float strength;           /* [0..1] density reduction */
    float softness;           /* [0.05..1.0] boundary softness */
    float rimCompression;     /* [0..2.0] rim density compression (only where baseDensity > 0) */
    float rimWidth;           /* meters (default 0.5) */
    float duration;           /* <=0 persistent, >0 transient */
    float attackSec;          /* attack envelope */
    float fadeSec;            /* recovery / fade envelope */
    float waveSpeed;          /* directional wave speed m/s */
    float waveStartRadius;    /* directional wave start radius */
    float waveEndRadius;      /* directional wave end radius */
    const Vector3 *pathPoints;/* path tube points (CPU-tessellated into capsules) */
    int pathPointCount;
} FogCarverDesc;

int  FogCarver_Create(const FogCarverDesc *desc);
void FogCarver_Update(int id, const FogCarverDesc *desc);
void FogCarver_Destroy(int id);
void FogCarver_ClearAll(void);
int  FogCarver_GetActiveCount(void);
/* Packs up to maxCount visible carvers (explicit pool + MotionFields carvers)
 * into 4 vec4 arrays for volumetric_fog.fs and height_fog.fs. */
int  FogCarver_CollectGpu(Vector3 camPos, Vector3 camFwd, float maxDist,
                          Vector4 *outA, Vector4 *outB, Vector4 *outC, Vector4 *outD,
                          int maxCount);

#define MAX_TIME_OF_DAY_PRESETS 8

typedef struct
{
    Color ambientColor;
    Color sunColor;
    Vector3 sunDirection;
    Color shadowColor;
    EnvFogConfig fog;
    AtmosphereProfile atmosphere;
} EnvLightingPreset;

typedef struct
{
    Vector3 sunDirection;
    Color sunColor;
    Color skyAmbient;
    Color groundBounce;
    Color shadowColor;
    EnvFogConfig fog;
    AtmosphereProfile atmosphere;
    unsigned int version;
    float sunIntensity;
} EnvFrameLighting;

EnvFrameLighting Environment_GetFrameLighting(void);

typedef struct
{
    bool enabled;
    float strength;
    float worldSize;
    float planeHeight;
    float coverage;
    float softness;
    float windSpeedScale;
    float detailStrength; // 0..1 multi-scale cloud breakup. Zero keeps the single field.
} EnvCloudShadowConfig;

typedef struct
{
    Texture2D noiseTexture;
    Vector4 uvTransform;
    Vector4 shape;
    Vector2 projection;
    unsigned int version;
} EnvCloudShadowFrame;

EnvCloudShadowConfig Environment_GetCloudShadowConfig(void);
void Environment_SetCloudShadowConfig(const EnvCloudShadowConfig *config);
EnvCloudShadowFrame Environment_GetCloudShadowFrame(void);
void Environment_BindCloudShadowShader(Shader shader);
// Call after shader reload/relink or a backend uniform-state reset.
void Environment_InvalidateCloudShaderCache(void);

void Environment_ApplyProfile(const EnvLightingPreset *profile);

// Time points wrap into [0,1), are sorted, and duplicates use the last preset.
// Registration immediately evaluates the current time, even when paused.
void Environment_SetTimeOfDayPresets(const EnvLightingPreset *presets, const float *timePoints, int count);
void Environment_SetTimeOfDaySpeed(float cyclesPerSecond);
void Environment_SetTimeOfDay(float t);
float Environment_GetTimeOfDay(void);

void Environment_SetNightMode(bool enabled);
bool Environment_IsNightMode(void);
/* Continuous [0..1] night factor driven by explicit night mode or sun elevation (ToD). */
float Environment_GetNightFactor(void);
void Environment_ApplyMoonlightNight(void);

#endif // ENVIRONMENT_SYSTEM_H
