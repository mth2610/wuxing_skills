#ifndef VC_MARTIAL_ENV_BURST_INL
#define VC_MARTIAL_ENV_BURST_INL

/* ============================================================================
 * MARTIAL ENV BURST — Reusable Martial-Arts MotionField & Environment VFX
 *
 * Couples all 6 P4 MotionRecipe_* primitives (ConeBlast, GroundWave, BladeWake,
 * ThermalPlume, ColdDowndraft, FormationRing) with:
 *   - Organic noise-warped volumetric fog carving (live MotionField carvers)
 *   - HDR emissive advected volumetric mist/smoke
 *   - Timed SCORCH / FROST / WET surface-state zones on grass
 *   - Randomized 3D turbulent motion-coupled wisps, smoke puffs, and fine sparks
 *   - Graceful sweeping TrailRibbon qi streams physically deformed by the field
 *   - Foreground martial impact beat + VFX light
 * ============================================================================ */

#include "core/composition/visual_composer.h"
#include "core/motion/motion_env_recipe.h"
#include "core/particles/particle_manager.h"
#include "core/vfx_light.h"
#include "core/vfx_render.h"
#include "environment/environment_system.h"
#include "raymath.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define VC_MARTIAL_ENV_BURST_CAPACITY 8
#define VC_MARTIAL_ENV_MAX_RIBBONS    3

typedef struct {
    bool active;
    bool loop;
    Vector3 origin;
    Vector3 dir;
    VFX_MartialEnvBurstConfig cfg;
    float age;
    float emitAccum;
    uint32_t rng;
    MotionRecipeInstance recipe;
    int ambientMistId;
    int ribbons[VC_MARTIAL_ENV_MAX_RIBBONS];
    Color wispStart;
    Color wispEnd;
    Color sparkStart;
    Color sparkEnd;
    VC_MaterialId matId;
} VC_MartialEnvBurstInst;

static VC_MartialEnvBurstInst s_martialEnvBursts[VC_MARTIAL_ENV_BURST_CAPACITY];
static VFX_MartialEnvBurstConfig s_liveMartialEnvCfg;
static bool s_liveMartialEnvInit = false;

static const MotionBodyProfile s_martialEnvWispProf = {
    .inverseMassKg = 18.0f,
    .gravityScale = 0.02f,
    .linearDragPerSecond = 0.85f,
    .windCouplingHz = 3.6f,
    .windSusceptibility = 1.0f,
    .terminalSpeedMps = 13.0f
};

static const MotionBodyProfile s_martialEnvSparkProf = {
    .inverseMassKg = 55.0f,
    .gravityScale = 0.08f,
    .linearDragPerSecond = 0.45f,
    .windCouplingHz = 4.2f,
    .windSusceptibility = 1.0f,
    .terminalSpeedMps = 18.0f
};

static const MotionBodyProfile s_martialEnvRibbonProf = {
    .inverseMassKg = 130.0f,
    .gravityScale = 0.02f,
    .linearDragPerSecond = 0.35f,
    .windCouplingHz = 3.2f,
    .windSusceptibility = 1.0f,
    .terminalSpeedMps = 12.0f
};

static inline float VC_MartialEnv_Rand01(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x ? x : 0x6D2B79F5u;
    return (float)(x & 0x00FFFFFFu) * (1.0f / 16777216.0f);
}

static inline float VC_MartialEnv_RandRange(uint32_t *state, float lo, float hi)
{
    return lo + (hi - lo) * VC_MartialEnv_Rand01(state);
}

const char *VFX_MartialEnvBurstPreset_Name(VFX_MartialEnvPreset preset)
{
    switch (preset) {
        case VFX_MARTIAL_ENV_CONE_BLAST:     return "CONE BLAST (GIANG LONG)";
        case VFX_MARTIAL_ENV_GROUND_WAVE:    return "GROUND WAVE (DIA CHAN)";
        case VFX_MARTIAL_ENV_BLADE_WAKE:     return "BLADE WAKE (KIEM KHI)";
        case VFX_MARTIAL_ENV_THERMAL_PLUME:  return "THERMAL PLUME (HOA HE)";
        case VFX_MARTIAL_ENV_COLD_DOWNDRAFT: return "COLD DOWNDRAFT (BANG HE)";
        case VFX_MARTIAL_ENV_FORMATION_RING: return "FORMATION RING (PHAP TRAN)";
        default:                             return "CONE BLAST (GIANG LONG)";
    }
}

VFX_MartialEnvBurstConfig VFX_MartialEnvBurst_DefaultConfig(void)
{
    VFX_MartialEnvBurstConfig cfg = {
        .preset = VFX_MARTIAL_ENV_CONE_BLAST,
        .scale = 1.0f,
        .forceGain = 1.0f,
        .loopSeconds = 3.2f,
        .carveMist = true,
        .spawnAmbientMist = true,
        .applySurfaceZone = true
    };
    const char *envPreset = getenv("WUXING_MARTIAL_ENV_PRESET");
    if (envPreset && envPreset[0] != '\0') {
        int idx = atoi(envPreset);
        if (idx >= 0 && idx < (int)VFX_MARTIAL_ENV_PRESET_COUNT) {
            cfg.preset = (VFX_MartialEnvPreset)idx;
        }
    }
    return cfg;
}

void VFX_MartialEnvBurst_ApplyPreset(VFX_MartialEnvBurstConfig *cfg, VFX_MartialEnvPreset preset)
{
    if (!cfg) return;
    if ((int)preset < 0 || preset >= VFX_MARTIAL_ENV_PRESET_COUNT)
        preset = VFX_MARTIAL_ENV_CONE_BLAST;
    cfg->preset = preset;
    cfg->carveMist = true;
    cfg->applySurfaceZone = true;
    cfg->spawnAmbientMist = (preset == VFX_MARTIAL_ENV_CONE_BLAST ||
                             preset == VFX_MARTIAL_ENV_GROUND_WAVE ||
                             preset == VFX_MARTIAL_ENV_BLADE_WAKE);
    cfg->loopSeconds = (preset == VFX_MARTIAL_ENV_FORMATION_RING ||
                        preset == VFX_MARTIAL_ENV_THERMAL_PLUME ||
                        preset == VFX_MARTIAL_ENV_COLD_DOWNDRAFT) ? 3.8f : 2.8f;
}

VFX_MartialEnvBurstConfig *VFX_MartialEnvBurst_GetLiveConfig(void)
{
    if (!s_liveMartialEnvInit) {
        s_liveMartialEnvCfg = VFX_MartialEnvBurst_DefaultConfig();
        VFX_MartialEnvBurst_ApplyPreset(&s_liveMartialEnvCfg, s_liveMartialEnvCfg.preset);
        s_liveMartialEnvInit = true;
    }
    return &s_liveMartialEnvCfg;
}

int VFX_MartialEnvBurst_GetParams(VFX_MartialEnvBurstConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    static const char *const kPresetNames[VFX_MARTIAL_ENV_PRESET_COUNT] = {
        "Cone Blast (Giang Long)",
        "Ground Wave (Dia Chan)",
        "Blade Wake (Kiem Khi)",
        "Thermal Plume (Hoa He)",
        "Cold Downdraft (Bang He)",
        "Formation Ring (Phap Tran)"
    };
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Preset", .group = "Recipe", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->preset, .minInt = 0, .maxInt = (int)VFX_MARTIAL_ENV_PRESET_COUNT - 1,
            .enumNames = kPresetNames, .enumCount = (int)VFX_MARTIAL_ENV_PRESET_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Scale", .group = "Motion", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->scale, .minFloat = 0.5f, .maxFloat = 2.2f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Force Gain", .group = "Motion", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->forceGain, .minFloat = 0.4f, .maxFloat = 2.5f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Loop (s)", .group = "Timing", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->loopSeconds, .minFloat = 1.4f, .maxFloat = 6.0f, .stepFloat = 0.2f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Carve Mist", .group = "Environment", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->carveMist
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Ambient Mist", .group = "Environment", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->spawnAmbientMist
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Surface Zone", .group = "Environment", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->applySurfaceZone
        };
    }
    return n;
}

static bool VC_MartialEnv_SampleGround(float x, float z, void *ud, float *outHeight)
{
    (void)ud;
    if (!outHeight) return false;
    *outHeight = VFX_GroundHeightFromMap(x, z, NULL);
    return true;
}

static void VC_MartialEnvBurst_SpawnCloudBatch(VC_MartialEnvBurstInst *s, int wispCount, int sparkCount)
{
    (void)wispCount;
    const float sc = Clamp(s->cfg.scale > 0.1f ? s->cfg.scale : 1.0f, 0.4f, 2.5f);
    const Vector3 dir = s->dir;
    const Vector3 right = (Vector3){ -dir.z, 0.0f, dir.x };
    const float gy = VFX_GroundHeightFromMap(s->origin.x, s->origin.z, NULL);

    /* Spawn only fine, crisp sparks/embers/frost motes (no large untextured round dots). */
    for (int i = 0; i < sparkCount; i++) {
        float ang = VC_MartialEnv_RandRange(&s->rng, 0.0f, 2.0f * PI);
        float rad = sqrtf(VC_MartialEnv_Rand01(&s->rng)) * 2.2f * sc;
        float fwdBias = (s->cfg.preset == VFX_MARTIAL_ENV_CONE_BLAST || s->cfg.preset == VFX_MARTIAL_ENV_BLADE_WAKE)
                        ? VC_MartialEnv_RandRange(&s->rng, -0.2f, 3.2f) * sc
                        : 0.0f;
        float h = VC_MartialEnv_RandRange(&s->rng, 0.25f, 1.75f) * sc;

        ParticleConfig p = {0};
        p.position = (Vector3){
            s->origin.x + right.x * (cosf(ang) * rad) + dir.x * (sinf(ang) * rad * 0.5f + fwdBias),
            gy + h,
            s->origin.z + right.z * (cosf(ang) * rad) + dir.z * (sinf(ang) * rad * 0.5f + fwdBias)
        };
        p.velocity = (Vector3){
            VC_MartialEnv_RandRange(&s->rng, -1.6f, 1.6f) + dir.x * 2.2f,
            VC_MartialEnv_RandRange(&s->rng, 0.35f, 2.0f),
            VC_MartialEnv_RandRange(&s->rng, -1.6f, 1.6f) + dir.z * 2.2f
        };
        p.radius = VC_MartialEnv_RandRange(&s->rng, 0.014f, 0.032f) * sc;
        p.lifetime = VC_MartialEnv_RandRange(&s->rng, 0.55f, 1.35f);
        p.colorStart = s->sparkStart;
        p.colorEnd = s->sparkEnd;
        p.physics.dynamics = &s_martialEnvSparkProf;
        p.physics.spatialMotionOnly = true;
        p.physics.receiveMotionFields = true;
        p.render.appearance = VFX_APPEARANCE_INHERIT;
        p.render.blendMode = VFX_BLEND_ALPHA;
        ParticleManager_SpawnCompatibility(p);
    }
}

static void VC_MartialEnvBurst_Clear(VC_MartialEnvBurstInst *s)
{
    if (!s) return;
    MotionRecipe_Stop(&s->recipe);
    if (s->ambientMistId > 0) {
        FogVolume_Destroy(s->ambientMistId);
        s->ambientMistId = 0;
    }
    for (int i = 0; i < VC_MARTIAL_ENV_MAX_RIBBONS; i++) {
        if (s->ribbons[i] >= 0) {
            KillTrail(s->ribbons[i]);
            s->ribbons[i] = -1;
        }
    }
}

static void VC_MartialEnvBurst_StartPulse(VC_MartialEnvBurstInst *s)
{
    VC_MartialEnvBurst_Clear(s);
    s->age = 0.0f;
    s->emitAccum = 0.0f;

    const float sc = Clamp(s->cfg.scale > 0.1f ? s->cfg.scale : 1.0f, 0.4f, 2.5f);
    const float fg = Clamp(s->cfg.forceGain > 0.1f ? s->cfg.forceGain : 1.0f, 0.25f, 3.0f);
    const float dur = Clamp(s->cfg.loopSeconds > 0.8f ? s->cfg.loopSeconds - 0.35f : 2.4f, 0.9f, 5.5f);
    const Vector3 pos = s->origin;
    const Vector3 dir = s->dir;
    const Vector3 right = (Vector3){ -dir.z, 0.0f, dir.x };
    const Vector3 groundPos = { pos.x, VFX_GroundHeightFromMap(pos.x, pos.z, NULL), pos.z };
    const Vector3 emitCenter = { pos.x, groundPos.y + 0.95f * sc, pos.z };

    TrailPresetId ribbonPreset = TRAIL_PRESET_DRAGON;
    s->wispStart  = (Color){ 48, 36, 22, 165 };
    s->wispEnd    = (Color){ 24, 18, 12, 0 };
    s->sparkStart = (Color){ 255, 224, 128, 255 };
    s->sparkEnd   = (Color){ 225, 108, 28, 0 };
    s->matId      = VC_MAT_HOLY;

    /* 1. Soft, wide wispy battlefield mist bank for carving presets (never a tight spotlight ball) */
    if (s->cfg.spawnAmbientMist &&
        (s->cfg.preset == VFX_MARTIAL_ENV_CONE_BLAST ||
         s->cfg.preset == VFX_MARTIAL_ENV_GROUND_WAVE ||
         s->cfg.preset == VFX_MARTIAL_ENV_BLADE_WAKE)) {
        Vector3 mistPos = Vector3Add(groundPos, Vector3Scale(dir, 2.6f * sc));
        mistPos.y += 0.65f * sc;
        int mid = FogVolume_SpawnTransient(mistPos, 6.2f * sc, (Color){ 155, 178, 205, 255 }, 0.28f, dur);
        if (mid > 0) {
            FogVolume_SetFlags(mid, FOG_VOL_FLAG_IGNORE_FOCUS_CLEARANCE);
            FogVolumeAdvection adv = {
                .mode = FOG_ADVECT_CURL, .speed = 1.6f, .noiseScale = 0.48f,
                .strength = 0.85f, .axis = { 0.0f, 1.0f, 0.0f }
            };
            FogVolume_SetAdvection(mid, &adv);
            s->ambientMistId = mid;
        }
    }

    /* 2. Spawn the real P4 MotionRecipe + organic foreground martial beat */
    switch (s->cfg.preset) {
        case VFX_MARTIAL_ENV_CONE_BLAST: {
            MotionRecipeConeBlastDesc d = MotionRecipe_ConeBlastDefault();
            d.origin = emitCenter;
            d.direction = dir;
            d.speedMps = 13.5f * sc;
            d.startRadiusM = 0.9f * sc;
            d.endRadiusM = 3.8f * sc;
            d.peakForceN = 32.0f * fg;
            d.swirlMps = 10.5f * fg;
            d.durationSec = fminf(dur, 1.6f);
            d.carveFog = s->cfg.carveMist;
            s->recipe = MotionRecipe_ConeBlast(&d);

            s->wispStart  = (Color){ 64, 44, 20, 155 };
            s->wispEnd    = (Color){ 28, 18, 10, 0 };
            s->sparkStart = (Color){ 255, 232, 138, 255 };
            s->sparkEnd   = (Color){ 235, 118, 28, 0 };
            s->matId      = VC_MAT_HOLY;
            ribbonPreset  = TRAIL_PRESET_DRAGON;
            VFX_MartialShockCone_Spawn(emitCenter, dir, VC_MAT_HOLY, 4.6f * sc, 1.65f * sc, 0.48f);
            VFX_ComposePalmPrint(emitCenter, dir, 1.30f * sc, 0.36f);
            VFX_ComposeSmokePuff(Vector3Add(emitCenter, Vector3Scale(dir, 1.4f * sc)), VC_MAT_FIRE, 1.25f * sc, 0.65f);
            VFXLight_Spawn(emitCenter, (Color){ 255, 214, 112, 255 }, 3.8f * sc, 0.55f, VFX_PRIORITY_LOW);
            break;
        }
        case VFX_MARTIAL_ENV_GROUND_WAVE: {
            MotionRecipeGroundWaveDesc d = MotionRecipe_GroundWaveDefault();
            d.origin = groundPos;
            d.speedMps = 11.5f * sc;
            d.halfWidthM = 1.35f * sc;
            d.heightBandM = 2.8f * sc;
            d.peakForceN = 36.0f * fg;
            d.liftRatio = 0.55f;
            d.durationSec = fminf(dur, 1.5f);
            d.terrainFn = VC_MartialEnv_SampleGround;
            d.carveFog = s->cfg.carveMist;
            d.applySurfaceState = s->cfg.applySurfaceZone;
            d.surfaceKind = MOTION_SURFACE_WET;
            d.surfaceDurationSec = dur + 1.2f;
            s->recipe = MotionRecipe_GroundWave(&d);

            s->wispStart  = (Color){ 68, 54, 38, 175 };
            s->wispEnd    = (Color){ 36, 28, 20, 0 };
            s->sparkStart = (Color){ 224, 182, 108, 255 };
            s->sparkEnd   = (Color){ 112, 82, 48, 0 };
            s->matId      = VC_MAT_EARTH;
            ribbonPreset  = TRAIL_PRESET_SMOKE;
            VFX_ComposeGroundDustRing(groundPos, VC_MAT_EARTH, 1.65f * sc, 0.90f);
            VFX_ComposeImpactDust(groundPos, VC_MAT_EARTH, 1.45f * sc, 0.85f);
            VFX_ComposeDebrisShards(groundPos, (Vector3){ dir.x * 2.5f, 3.6f, dir.z * 2.5f }, VC_MAT_EARTH, 0.055f * sc, 12);
            VFXLight_Spawn(emitCenter, (Color){ 224, 168, 86, 255 }, 3.2f * sc, 0.45f, VFX_PRIORITY_LOW);
            break;
        }
        case VFX_MARTIAL_ENV_BLADE_WAKE: {
            Vector3 pA = Vector3Add(emitCenter, Vector3Scale(dir, -1.2f * sc));
            Vector3 pB = Vector3Add(emitCenter, Vector3Scale(dir, 5.4f * sc));
            MotionRecipeBladeWakeDesc d = MotionRecipe_BladeWakeDefault();
            d.startPos = pA;
            d.endPos = pB;
            d.bladeVelocityMps = Vector3Scale(dir, 22.0f * fg);
            d.radiusM = 1.05f * sc;
            d.tailLifetimeSec = fminf(dur * 0.65f, 1.4f);
            d.emissionDurationSec = 0.55f;
            d.swirlMps = 6.5f * fg;
            d.carveFog = s->cfg.carveMist;
            s->recipe = MotionRecipe_BladeWake(&d);

            s->wispStart  = (Color){ 28, 48, 68, 155 };
            s->wispEnd    = (Color){ 14, 24, 38, 0 };
            s->sparkStart = (Color){ 188, 244, 255, 255 };
            s->sparkEnd   = (Color){ 72, 165, 235, 0 };
            s->matId      = VC_MAT_METAL;
            ribbonPreset  = TRAIL_PRESET_BLADE;
            VFX_MetalSeverLine_Spawn(pA, pB, 0.65f, sc * 1.25f);
            VFX_MartialShockCone_Spawn(pA, dir, VC_MAT_METAL, 4.0f * sc, 1.20f * sc, 0.36f);
            VFXLight_Spawn(emitCenter, (Color){ 156, 228, 255, 255 }, 3.4f * sc, 0.40f, VFX_PRIORITY_LOW);
            break;
        }
        case VFX_MARTIAL_ENV_THERMAL_PLUME: {
            MotionRecipeThermalPlumeDesc d = MotionRecipe_ThermalPlumeDefault();
            d.origin = groundPos;
            d.heightM = 5.6f * sc;
            d.baseRadiusM = 1.55f * sc;
            d.topRadiusM = 3.2f * sc;
            d.updraftMps = 8.5f * fg;
            d.entrainmentMps = 3.6f * fg;
            d.swirlMps = 4.5f * fg;
            d.durationSec = dur;
            d.emissionStrength = 2.4f;
            d.spawnFogVolume = true;
            d.scorchGround = s->cfg.applySurfaceZone;
            d.scorchDurationSec = dur + 1.5f;
            s->recipe = MotionRecipe_ThermalPlume(&d);

            s->wispStart  = (Color){ 42, 26, 20, 185 };
            s->wispEnd    = (Color){ 20, 16, 14, 0 };
            s->sparkStart = (Color){ 255, 178, 58, 255 };
            s->sparkEnd   = (Color){ 215, 42, 12, 0 };
            s->matId      = VC_MAT_FIRE;
            ribbonPreset  = TRAIL_PRESET_FIRE_JET;
            VFX_ComposeEmberBurst(groundPos, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_FIRE, 1.2f * sc, 0.85f);
            VFX_ComposeSmokePuff(emitCenter, VC_MAT_FIRE, 1.4f * sc, 0.75f);
            VFXLight_Spawn(emitCenter, (Color){ 255, 124, 34, 255 }, 4.2f * sc, dur * 0.7f, VFX_PRIORITY_LOW);
            break;
        }
        case VFX_MARTIAL_ENV_COLD_DOWNDRAFT: {
            MotionRecipeColdDowndraftDesc d = MotionRecipe_ColdDowndraftDefault();
            d.origin = groundPos;
            d.radiusM = 4.2f * sc;
            d.heightM = 2.4f * sc;
            d.downdraftMps = 5.0f * fg;
            d.outwardSpeedMps = 6.2f * fg;
            d.durationSec = dur;
            d.spawnFogVolume = true;
            d.frostGround = s->cfg.applySurfaceZone;
            d.frostDurationSec = dur + 1.5f;
            s->recipe = MotionRecipe_ColdDowndraft(&d);

            s->wispStart  = (Color){ 42, 74, 108, 155 };
            s->wispEnd    = (Color){ 24, 48, 72, 0 };
            s->sparkStart = (Color){ 212, 248, 255, 255 };
            s->sparkEnd   = (Color){ 96, 186, 245, 0 };
            s->matId      = VC_MAT_WATER;
            ribbonPreset  = TRAIL_PRESET_ICE_SHARD;
            VFX_ComposeMistVeil(groundPos, 2.8f * sc, 0.95f);
            VFXLight_Spawn(emitCenter, (Color){ 142, 218, 255, 255 }, 3.8f * sc, dur * 0.7f, VFX_PRIORITY_LOW);
            break;
        }
        case VFX_MARTIAL_ENV_FORMATION_RING:
        default: {
            MotionRecipeFormationRingDesc d = MotionRecipe_FormationRingDefault();
            d.center = emitCenter;
            d.axis = (Vector3){ 0.0f, 1.0f, 0.0f };
            d.majorRadiusM = 3.2f * sc;
            d.tubeRadiusM = 1.05f * sc;
            d.circulationMps = 4.5f * fg;
            d.swirlMps = 10.5f * fg;
            d.durationSec = dur;
            d.emissionStrength = 2.0f;
            d.spawnFogVolume = true;
            d.carveCenterEye = s->cfg.carveMist;
            s->recipe = MotionRecipe_FormationRing(&d);

            s->wispStart  = (Color){ 22, 62, 58, 165 };
            s->wispEnd    = (Color){ 12, 34, 38, 0 };
            s->sparkStart = (Color){ 148, 255, 228, 255 };
            s->sparkEnd   = (Color){ 46, 182, 168, 0 };
            s->matId      = VC_MAT_WOOD;
            ribbonPreset  = TRAIL_PRESET_WOOD_SPIRAL;
            VFX_SpawnShockRing(groundPos, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_WOOD, 3.2f * sc, 0.85f);
            VFXLight_Spawn(emitCenter, (Color){ 108, 245, 214, 255 }, 4.2f * sc, dur * 0.75f, VFX_PRIORITY_LOW);
            break;
        }
    }

    /* 3. Graceful sweeping TrailRibbon qi streams anchored in the flow */
    for (int i = 0; i < VC_MARTIAL_ENV_MAX_RIBBONS; i++) {
        float ang = (float)i * (2.0f * PI / (float)VC_MARTIAL_ENV_MAX_RIBBONS);
        float rad = (s->cfg.preset == VFX_MARTIAL_ENV_FORMATION_RING) ? (2.2f * sc) : (0.65f * sc);
        Vector3 head = {
            emitCenter.x + (right.x * cosf(ang) + dir.x * sinf(ang)) * rad,
            emitCenter.y + (-0.15f + 0.28f * (float)i) * sc,
            emitCenter.z + (right.z * cosf(ang) + dir.z * sinf(ang)) * rad
        };
        TrailRibbonConfig rc = TrailRibbon_Default();
        rc.nodeCount = 36;
        rc.lengthM = 3.6f * sc;
        rc.widthM = 0.24f * sc;
        rc.lifetimeSec = fminf(dur, 2.2f);
        rc.material.body = s_martialEnvRibbonProf;
        rc.material.bendCompliance = 0.06f;
        rc.initialVelocity = (s->cfg.preset == VFX_MARTIAL_ENV_FORMATION_RING)
            ? (Vector3){ -sinf(ang) * 5.2f, 0.45f, cosf(ang) * 5.2f }
            : (Vector3){ dir.x * 6.5f + right.x * (cosf(ang) * 2.2f), 0.75f + 0.3f * sinf(ang), dir.z * 6.5f + right.z * (cosf(ang) * 2.2f) };
        rc.tailDirection = (Vector3){ -dir.x, -0.15f, -dir.z };
        rc.mode = TRAIL_RIBBON_FREE;
        rc.attachment = 0;
        rc.headPosition = head;
        VFX_TrailRibbonApplyPreset(&rc, ribbonPreset, s->matId);
        s->ribbons[i] = TrailRibbon_Spawn(&rc);
    }

    /* 4. Initial randomized volumetric burst of wisps + fine sparks */
    VC_MartialEnvBurst_SpawnCloudBatch(s, 28, 36);
}

int VFX_ComposeMartialEnvBurstEx(Vector3 origin, Vector3 dir, const VFX_MartialEnvBurstConfig *cfg, bool loop)
{
    int slot = -1;
    for (int i = 0; i < VC_MARTIAL_ENV_BURST_CAPACITY; i++) {
        if (!s_martialEnvBursts[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        VC_MartialEnvBurst_Clear(&s_martialEnvBursts[0]);
    }
    VC_MartialEnvBurstInst *s = &s_martialEnvBursts[slot];
    memset(s, 0, sizeof(*s));
    for (int r = 0; r < VC_MARTIAL_ENV_MAX_RIBBONS; r++) s->ribbons[r] = -1;

    s->active = true;
    s->loop = loop;
    s->origin = origin;
    Vector3 fwd = { dir.x, 0.0f, dir.z };
    float fl = Vector3Length(fwd);
    s->dir = (fl > 1e-4f) ? Vector3Scale(fwd, 1.0f / fl) : (Vector3){ 0.0f, 0.0f, 1.0f };
    s->cfg = cfg ? *cfg : *VFX_MartialEnvBurst_GetLiveConfig();
    s->rng = 0x9E3779B9u ^ (uint32_t)(slot * 2654435761u) ^ (uint32_t)((int)(origin.x * 37.0f + origin.z * 73.0f));
    if (s->rng == 0u) s->rng = 0x12345678u;

    VC_MartialEnvBurst_StartPulse(s);
    return slot;
}

int VFX_ComposeMartialEnvBurst(Vector3 origin)
{
    return VFX_ComposeMartialEnvBurstEx(origin, (Vector3){ 0.0f, 0.0f, 1.0f },
                                        VFX_MartialEnvBurst_GetLiveConfig(), true);
}

void VFX_KillMartialEnvBurst(int handle)
{
    if (handle < 0 || handle >= VC_MARTIAL_ENV_BURST_CAPACITY || !s_martialEnvBursts[handle].active)
        return;
    VC_MartialEnvBurst_Clear(&s_martialEnvBursts[handle]);
    s_martialEnvBursts[handle].active = false;
}

static void VC_MartialEnvBurst_Update(float dt)
{
    if (!(dt > 0.0f) || !isfinite(dt)) return;
    for (int i = 0; i < VC_MARTIAL_ENV_BURST_CAPACITY; i++) {
        VC_MartialEnvBurstInst *s = &s_martialEnvBursts[i];
        if (!s->active) continue;
        s->age += dt;
        const float cycle = fmaxf(1.2f, s->cfg.loopSeconds);
        if (s->age >= cycle) {
            if (s->loop) {
                s->cfg = *VFX_MartialEnvBurst_GetLiveConfig();
                VC_MartialEnvBurst_StartPulse(s);
            } else {
                VC_MartialEnvBurst_Clear(s);
                s->active = false;
            }
            continue;
        }
        /* Organic turbulent trickle during the active phase (randomized 3D volume, never a circle) */
        if (s->age < cycle * 0.55f) {
            s->emitAccum += dt;
            if (s->emitAccum >= 0.06f) {
                s->emitAccum -= 0.06f;
                VC_MartialEnvBurst_SpawnCloudBatch(s, 4, 6);
            }
        }
    }
}

static void VC_MartialEnvBurst_Draw3D(Camera3D cam)
{
    (void)cam;
}

#endif /* VC_MARTIAL_ENV_BURST_INL */
