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
    float layerDensity;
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
void Environment_ApplyMoonlightNight(void);

#endif // ENVIRONMENT_SYSTEM_H