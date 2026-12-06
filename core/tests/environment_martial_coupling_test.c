#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "raylib.h"

static Vector3 Vector3Add(Vector3 a, Vector3 b) { return (Vector3){a.x+b.x,a.y+b.y,a.z+b.z}; }
static Vector3 Vector3Subtract(Vector3 a, Vector3 b) { return (Vector3){a.x-b.x,a.y-b.y,a.z-b.z}; }
static Vector3 Vector3Scale(Vector3 a, float s) { return (Vector3){a.x*s,a.y*s,a.z*s}; }
static float Vector3DotProduct(Vector3 a, Vector3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static float Vector3LengthSqr(Vector3 a) { return a.x*a.x+a.y*a.y+a.z*a.z; }
static float Vector3Length(Vector3 a) { return sqrtf(Vector3LengthSqr(a)); }
static Vector3 Vector3CrossProduct(Vector3 a, Vector3 b) {
    return (Vector3){a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
static Vector3 Vector3Normalize(Vector3 v) {
    float l = Vector3Length(v); return l > 0.0f ? Vector3Scale(v, 1.0f / l) : (Vector3){0};
}
#define LOG_INFO 3
void TraceLog(int level, const char *text, ...) { (void)level; (void)text; }
void DrawLine3D(Vector3 a, Vector3 b, Color c) { (void)a;(void)b;(void)c; }
void DrawSphereWires(Vector3 p, float r, int rings, int slices, Color c) { (void)p;(void)r;(void)rings;(void)slices;(void)c; }
void DrawCircle3D(Vector3 c, float r, Vector3 a, float ang, Color col) { (void)c;(void)r;(void)a;(void)ang;(void)col; }

#include "core/motion/motion_fields.h"
#include "core/motion/motion_gpu.h"
#include "core/motion/motion_env_recipe.h"
#include "environment/wind/wind_system.h"

#include "core/force_field.c"
#include "environment/wind/wind_system.c"
#include "core/motion/motion_fields.c"
#include "core/motion/motion_env_recipe.c"

static int s_pass = 0;
static int s_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { s_pass++; } \
    else { s_fail++; printf("[FAIL] %s (line %d)\n", msg, __LINE__); } \
} while (0)

/* Mock environment hooks for standalone core/ testing */
static int s_mockFogSpawned = 0;
static int s_mockFogDestroyed = 0;
static int s_mockCarverSpawned = 0;
static int s_mockCarverDestroyed = 0;
static int s_mockSurfaceZones = 0;
static int s_lastSurfaceKind = -1;

static int MockSpawnFogVolume(Vector3 pos, float radius, float height, Color color,
                              float density, float lifetimeSec, Vector3 driftVel,
                              int advectMode, float advectStrength,
                              Color emissionColor, float emissionStrength)
{
    (void)pos; (void)radius; (void)height; (void)color; (void)density;
    (void)lifetimeSec; (void)driftVel; (void)advectMode; (void)advectStrength;
    (void)emissionColor; (void)emissionStrength;
    return ++s_mockFogSpawned;
}

static void MockDestroyFogVolume(int id)
{
    if (id > 0) s_mockFogDestroyed++;
}

static int MockSpawnFogCarver(int shape, Vector3 start, Vector3 end, float radius,
                              float strength, float rimBoost, float durationSec)
{
    (void)shape; (void)start; (void)end; (void)radius;
    (void)strength; (void)rimBoost; (void)durationSec;
    return ++s_mockCarverSpawned;
}

static void MockDestroyFogCarver(int id)
{
    if (id > 0) s_mockCarverDestroyed++;
}

static void MockAddSurfaceStateZone(Vector3 pos, float radius, int kind,
                                    float strength, float durationSec)
{
    (void)pos; (void)radius; (void)strength; (void)durationSec;
    s_mockSurfaceZones++;
    s_lastSurfaceKind = kind;
}

int main(void)
{
    printf("=== RUNNING ENVIRONMENT MARTIAL COUPLING TEST (P4) ===\n");

    /* 1. Receiver mask stability & non-overlap */
    CHECK(MOTION_RECEIVER_PARTICLE == 1, "PARTICLE bit == 1");
    CHECK(MOTION_RECEIVER_FOLIAGE == 2, "FOLIAGE bit == 2");
    CHECK(MOTION_RECEIVER_ALL == 3, "Legacy ALL == 3");
    CHECK(MOTION_RECEIVER_TRAIL == 4, "TRAIL bit == 4");
    CHECK(MOTION_RECEIVER_MESH == 8, "MESH bit == 8");
    CHECK(MOTION_RECEIVER_ALL_COMPONENTS == 15, "Legacy ALL_COMPONENTS == 15");
    CHECK(MOTION_RECEIVER_FOG == 16, "FOG bit == 16");
    CHECK(MOTION_RECEIVER_CLOTH == 32, "CLOTH bit == 32");
    CHECK(MOTION_RECEIVER_WATER == 64, "WATER bit == 64");
    CHECK(MOTION_RECEIVER_GRANULAR == 128, "GRANULAR bit == 128");
    CHECK(MOTION_RECEIVER_ALL_ENV == 255, "ALL_ENV == 255");

    /* 2. ABI v1 layout invariants */
    CHECK(sizeof(MotionGpuField) == 4960, "ABI v1: sizeof(MotionGpuField) == 4960");
    CHECK(sizeof(MotionGpuLaw) == 80, "ABI v1: sizeof(MotionGpuLaw) == 80");
    CHECK(sizeof(MotionGpuBody) == 192, "ABI v1: sizeof(MotionGpuBody) == 192");

    /* 3. Typed-field wind publication */
    Wind_Init();
    MotionFields_Reset();
    CHECK(Wind_GetPublishedMotionAirflowCount() == 0, "Initial published airflow == 0");

    MotionDirectionalWaveDesc dirWave = {
        .origin = {0, 1, 0}, .axis = {0, 0, 1}, .speedMps = 15.0f,
        .halfWidthM = 1.0f, .peakForceN = 20.0f, .decayDistanceM = 15.0f,
        .startRadiusM = 1.0f, .endRadiusM = 3.0f, .durationSec = 1.0f,
        .attackSec = 0.0f, .fadeSec = 0.1f, .receiverMask = MOTION_RECEIVER_ALL_ENV
    };
    MotionFieldHandle hDir = MotionFields_SpawnDirectionalPressureWave(&dirWave);
    CHECK(hDir != MOTION_FIELD_INVALID, "SpawnDirectionalPressureWave valid");
    MotionFields_Update(0.1f);
    CHECK(Wind_GetPublishedMotionAirflowCount() >= 1, "Directional wave publishes wind airflow");
    MotionFogCarverDesc carvers[2];
    CHECK(MotionFields_CollectFogCarvers(carvers, 2) == 1, "Directional wave carves fog by default");
    MotionFields_Stop(hDir);
    dirWave.suppressFogCarver = true;
    hDir = MotionFields_SpawnDirectionalPressureWave(&dirWave);
    MotionFields_Update(0.1f);
    CHECK(hDir != MOTION_FIELD_INVALID && Wind_GetPublishedMotionAirflowCount() >= 1 &&
          MotionFields_CollectFogCarvers(carvers, 2) == 0,
          "Directional fog opt-out preserves airflow");

    MotionFields_Reset();
    CHECK(Wind_GetPublishedMotionAirflowCount() == 0, "MotionFields_Reset clears published airflow");

    /* 4. All 6 MotionRecipe_* primitives + hook teardown */
    MotionRecipeEnvHooks hooks = {
        .spawnFogVolume = MockSpawnFogVolume,
        .destroyFogVolume = MockDestroyFogVolume,
        .spawnFogCarver = MockSpawnFogCarver,
        .destroyFogCarver = MockDestroyFogCarver,
        .addSurfaceStateZone = MockAddSurfaceStateZone
    };
    MotionRecipe_SetEnvHooks(&hooks);

    /* 4a. ConeBlast */
    MotionRecipeConeBlastDesc cb = MotionRecipe_ConeBlastDefault();
    MotionRecipeInstance inst1 = MotionRecipe_ConeBlast(&cb);
    CHECK(inst1.valid && inst1.fieldCount == 2, "ConeBlast spawns wave+torus (live carver via MotionFields)");
    MotionRecipe_Stop(&inst1);
    CHECK(!inst1.valid, "ConeBlast stops cleanly");

    /* 4b. GroundWave */
    MotionRecipeGroundWaveDesc gw = MotionRecipe_GroundWaveDefault();
    gw.applySurfaceState = true;
    gw.surfaceKind = MOTION_SURFACE_WET;
    MotionRecipeInstance inst2 = MotionRecipe_GroundWave(&gw);
    CHECK(inst2.valid && inst2.fieldCount == 1 && s_lastSurfaceKind == MOTION_SURFACE_WET,
          "GroundWave spawns terrain wave+surface zone (live carver via MotionFields)");
    MotionFields_Update(0.1f);
    CHECK(MotionFields_CollectFogCarvers(carvers, 2) == 1, "GroundWave carves fog by default");
    MotionRecipe_Stop(&inst2);
    CHECK(!inst2.valid, "GroundWave stops cleanly");
    gw.applySurfaceState = false;
    gw.carveFog = false;
    inst2 = MotionRecipe_GroundWave(&gw);
    MotionFields_Update(0.1f);
    CHECK(inst2.valid && inst2.fieldCount == 1 && MotionFields_CollectFogCarvers(carvers, 2) == 0,
          "GroundWave fog opt-out preserves the terrain pressure wave");
    MotionRecipe_Stop(&inst2);

    /* 4c. BladeWake */
    MotionRecipeBladeWakeDesc bw = MotionRecipe_BladeWakeDefault();
    MotionRecipeInstance inst3 = MotionRecipe_BladeWake(&bw);
    CHECK(inst3.valid && inst3.fieldCount == 1, "BladeWake spawns wake (live carver via MotionFields)");
    MotionRecipe_Stop(&inst3);
    CHECK(!inst3.valid, "BladeWake stops cleanly");

    /* 4d. ThermalPlume */
    MotionRecipeThermalPlumeDesc tp = MotionRecipe_ThermalPlumeDefault();
    MotionRecipeInstance inst4 = MotionRecipe_ThermalPlume(&tp);
    CHECK(inst4.valid && inst4.fieldCount == 1 && inst4.fogVolumeCount == 1 && s_lastSurfaceKind == MOTION_SURFACE_SCORCH,
          "ThermalPlume spawns plume+emissive fog+scorch zone");
    MotionRecipe_Stop(&inst4);
    CHECK(!inst4.valid && s_mockFogDestroyed == 1, "ThermalPlume stops cleanly");

    /* 4e. ColdDowndraft */
    MotionRecipeColdDowndraftDesc cd = MotionRecipe_ColdDowndraftDefault();
    MotionRecipeInstance inst5 = MotionRecipe_ColdDowndraft(&cd);
    CHECK(inst5.valid && inst5.fieldCount == 1 && inst5.fogVolumeCount == 1 && s_lastSurfaceKind == MOTION_SURFACE_FROST,
          "ColdDowndraft spawns downdraft+cold mist+frost zone");
    MotionRecipe_Stop(&inst5);
    CHECK(!inst5.valid && s_mockFogDestroyed == 2, "ColdDowndraft stops cleanly");

    /* 4f. FormationRing */
    MotionRecipeFormationRingDesc fr = MotionRecipe_FormationRingDefault();
    MotionRecipeInstance inst6 = MotionRecipe_FormationRing(&fr);
    CHECK(inst6.valid && inst6.fieldCount == 1 && inst6.fogVolumeCount == 1 && inst6.fogCarverCount == 1,
          "FormationRing spawns torus+qi mist+center eye carver");
    MotionRecipe_Stop(&inst6);
    CHECK(!inst6.valid && s_mockFogDestroyed == 3, "FormationRing stops cleanly");

    /* 5. Invalid / NaN inputs rejected cleanly */
    MotionRecipeConeBlastDesc bad = MotionRecipe_ConeBlastDefault();
    bad.durationSec = -1.0f;
    MotionRecipeInstance badInst = MotionRecipe_ConeBlast(&bad);
    CHECK(!badInst.valid && badInst.fieldCount == 0, "Negative duration rejected");
    bad.durationSec = 1.0f;
    bad.origin.x = NAN;
    badInst = MotionRecipe_ConeBlast(&bad);
    CHECK(!badInst.valid && badInst.fieldCount == 0, "NaN origin rejected");

    MotionRecipe_SetEnvHooks(NULL);
    MotionFields_Reset();
    Wind_Unload();

    printf("TEST RESULT: %d PASSED, %d FAILED\n", s_pass, s_fail);
    return s_fail == 0 ? 0 : 1;
}
