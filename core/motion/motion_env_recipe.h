#ifndef CORE_MOTION_ENV_RECIPE_H
#define CORE_MOTION_ENV_RECIPE_H

#include "core/motion/motion_fields.h"
#include "raylib.h"
#include <stdbool.h>

/* ============================================================================
 * Composable Martial-Arts Environment & Motion Authoring Primitives (P4.3)
 *
 * Skills compose these reusable recipes without hardcoding skill names into
 * Environment or Motion core. Optional environment hooks (fog volumes, fog
 * carvers, timed surface-state zones) are registered by main.c at startup so
 * core/ maintains zero circular dependencies on environment/ or maps/.
 * ============================================================================ */

#define MOTION_RECIPE_MAX_FIELDS 4
#define MOTION_RECIPE_MAX_FOG_VOLUMES 2
#define MOTION_RECIPE_MAX_FOG_CARVERS 2

/* Mirrors MapSurfaceStateKind without creating a core -> maps include cycle. */
typedef enum {
    MOTION_SURFACE_SCORCH = 0,
    MOTION_SURFACE_FROST  = 1,
    MOTION_SURFACE_WET    = 2
} MotionRecipeSurfaceKind;

typedef struct MotionRecipeEnvHooks {
    int  (*spawnFogVolume)(Vector3 pos, float radius, float height, Color color,
                           float density, float lifetimeSec, Vector3 driftVel,
                           int advectMode, float advectStrength,
                           Color emissionColor, float emissionStrength);
    void (*destroyFogVolume)(int id);
    int  (*spawnFogCarver)(int shape, Vector3 start, Vector3 end, float radius,
                           float strength, float rimBoost, float durationSec);
    void (*destroyFogCarver)(int id);
    void (*addSurfaceStateZone)(Vector3 pos, float radius, int kind,
                                float strength, float durationSec);
} MotionRecipeEnvHooks;

void MotionRecipe_SetEnvHooks(const MotionRecipeEnvHooks *hooks);

typedef struct MotionRecipeInstance {
    MotionFieldHandle fields[MOTION_RECIPE_MAX_FIELDS];
    int fieldCount;
    int fogVolumeIds[MOTION_RECIPE_MAX_FOG_VOLUMES];
    int fogVolumeCount;
    int fogCarverIds[MOTION_RECIPE_MAX_FOG_CARVERS];
    int fogCarverCount;
    bool valid;
} MotionRecipeInstance;

void MotionRecipe_Stop(MotionRecipeInstance *inst);

typedef struct MotionRecipeConeBlastDesc {
    Vector3 origin;
    Vector3 direction;
    float speedMps;
    float startRadiusM;
    float endRadiusM;
    float peakForceN;
    float swirlMps;
    float durationSec;
    unsigned int receiverMask;
    bool carveFog;
} MotionRecipeConeBlastDesc;

MotionRecipeConeBlastDesc MotionRecipe_ConeBlastDefault(void);
MotionRecipeInstance MotionRecipe_ConeBlast(const MotionRecipeConeBlastDesc *desc);

typedef struct MotionRecipeGroundWaveDesc {
    Vector3 origin;
    float speedMps;
    float halfWidthM;
    float heightBandM;
    float peakForceN;
    float liftRatio;
    float durationSec;
    unsigned int receiverMask;
    MotionTerrainHeightFn terrainFn;
    void *terrainUserData;
    bool carveFog;
    bool applySurfaceState;
    MotionRecipeSurfaceKind surfaceKind;
    float surfaceDurationSec;
} MotionRecipeGroundWaveDesc;

MotionRecipeGroundWaveDesc MotionRecipe_GroundWaveDefault(void);
MotionRecipeInstance MotionRecipe_GroundWave(const MotionRecipeGroundWaveDesc *desc);

typedef struct MotionRecipeBladeWakeDesc {
    Vector3 startPos;
    Vector3 endPos;
    Vector3 bladeVelocityMps;
    float radiusM;
    float tailLifetimeSec;
    float emissionDurationSec;
    float velocityScale;
    float swirlMps;
    unsigned int receiverMask;
    bool carveFog;
} MotionRecipeBladeWakeDesc;

MotionRecipeBladeWakeDesc MotionRecipe_BladeWakeDefault(void);
MotionRecipeInstance MotionRecipe_BladeWake(const MotionRecipeBladeWakeDesc *desc);

typedef struct MotionRecipeThermalPlumeDesc {
    Vector3 origin;
    float heightM;
    float baseRadiusM;
    float topRadiusM;
    float updraftMps;
    float entrainmentMps;
    float swirlMps;
    float durationSec;
    Color smokeColor;
    Color emissionColor;
    float emissionStrength;
    unsigned int receiverMask;
    bool spawnFogVolume;
    bool scorchGround;
    float scorchDurationSec;
} MotionRecipeThermalPlumeDesc;

MotionRecipeThermalPlumeDesc MotionRecipe_ThermalPlumeDefault(void);
MotionRecipeInstance MotionRecipe_ThermalPlume(const MotionRecipeThermalPlumeDesc *desc);

typedef struct MotionRecipeColdDowndraftDesc {
    Vector3 origin;
    float radiusM;
    float heightM;
    float downdraftMps;
    float outwardSpeedMps;
    float durationSec;
    Color mistColor;
    unsigned int receiverMask;
    bool spawnFogVolume;
    bool frostGround;
    float frostDurationSec;
} MotionRecipeColdDowndraftDesc;

MotionRecipeColdDowndraftDesc MotionRecipe_ColdDowndraftDefault(void);
MotionRecipeInstance MotionRecipe_ColdDowndraft(const MotionRecipeColdDowndraftDesc *desc);

typedef struct MotionRecipeFormationRingDesc {
    Vector3 center;
    Vector3 axis;
    float majorRadiusM;
    float tubeRadiusM;
    float circulationMps;
    float swirlMps;
    float durationSec;
    Color qiColor;
    float emissionStrength;
    unsigned int receiverMask;
    bool spawnFogVolume;
    bool carveCenterEye;
} MotionRecipeFormationRingDesc;

MotionRecipeFormationRingDesc MotionRecipe_FormationRingDefault(void);
MotionRecipeInstance MotionRecipe_FormationRing(const MotionRecipeFormationRingDesc *desc);

#endif /* CORE_MOTION_ENV_RECIPE_H */
