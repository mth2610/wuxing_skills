#ifndef VC_MARTIAL_ENV_BURST_INL
#define VC_MARTIAL_ENV_BURST_INL

/* ============================================================================
 * MARTIAL ENV BURST — Primary Volumetric Fog & MotionField Environment VFX
 *
 * Pure volumetric fog + MotionRecipe_* primitives (ConeBlast, GroundWave,
 * BladeWake, ThermalPlume, ColdDowndraft, FormationRing):
 *   - Organic noise-warped volumetric fog carving (live MotionField carvers)
 *   - Advected / emissive volumetric fog volumes
 *   - Timed SCORCH / FROST / WET surface-state zones on grass
 *   - Zero secondary particles, ribbons, decals, or mesh bursts
 * ============================================================================ */

#include "core/composition/visual_composer.h"
#include "core/motion/motion_env_recipe.h"
#include "environment/environment_system.h"
#include "raymath.h"
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define VC_MARTIAL_ENV_BURST_CAPACITY 8

typedef struct {
    bool active;
    bool loop;
    Vector3 origin;
    Vector3 dir;
    VFX_MartialEnvBurstConfig cfg;
    float age;
    MotionRecipeInstance recipe;
    int ambientMistId;
} VC_MartialEnvBurstInst;

static VC_MartialEnvBurstInst s_martialEnvBursts[VC_MARTIAL_ENV_BURST_CAPACITY];
static VFX_MartialEnvBurstConfig s_liveMartialEnvCfg;
static bool s_liveMartialEnvInit = false;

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

static void VC_MartialEnvBurst_Clear(VC_MartialEnvBurstInst *s)
{
    if (!s) return;
    MotionRecipe_Stop(&s->recipe);
    if (s->ambientMistId > 0) {
        FogVolume_Destroy(s->ambientMistId);
        s->ambientMistId = 0;
    }
}

static void VC_MartialEnvBurst_StartPulse(VC_MartialEnvBurstInst *s)
{
    VC_MartialEnvBurst_Clear(s);
    s->age = 0.0f;

    const float sc = Clamp(s->cfg.scale > 0.1f ? s->cfg.scale : 1.0f, 0.4f, 2.5f);
    const float fg = Clamp(s->cfg.forceGain > 0.1f ? s->cfg.forceGain : 1.0f, 0.25f, 3.0f);
    const float dur = Clamp(s->cfg.loopSeconds > 0.8f ? s->cfg.loopSeconds - 0.35f : 2.4f, 0.9f, 5.5f);
    const Vector3 pos = s->origin;
    const Vector3 dir = s->dir;
    const Vector3 groundPos = { pos.x, VFX_GroundHeightFromMap(pos.x, pos.z, NULL), pos.z };
    const Vector3 emitCenter = { pos.x, groundPos.y + 0.95f * sc, pos.z };

    /* 1. Sculpted low battlefield mist blanket for carving presets (cylinder carpet, not a giant sphere) */
    if (s->cfg.spawnAmbientMist &&
        (s->cfg.preset == VFX_MARTIAL_ENV_CONE_BLAST ||
         s->cfg.preset == VFX_MARTIAL_ENV_GROUND_WAVE ||
         s->cfg.preset == VFX_MARTIAL_ENV_BLADE_WAKE)) {
        bool centered = (s->cfg.preset == VFX_MARTIAL_ENV_GROUND_WAVE ||
                         s->cfg.preset == VFX_MARTIAL_ENV_BLADE_WAKE);
        float mistRad = (s->cfg.preset == VFX_MARTIAL_ENV_GROUND_WAVE) ? (7.4f * sc) : (6.4f * sc);
        float mistH   = (s->cfg.preset == VFX_MARTIAL_ENV_BLADE_WAKE) ? (0.85f * sc) : (1.20f * sc);
        Vector3 mistPos = centered
            ? groundPos
            : Vector3Add(groundPos, Vector3Scale(dir, 1.35f * sc));
        mistPos.y += mistH * 0.52f;

        LocalFogVolume mistVol = {0};
        mistVol.shape = FOG_SHAPE_CYLINDER;
        mistVol.position = mistPos;
        mistVol.extents = (Vector3){ mistRad, mistH, mistRad };
        mistVol.color = (s->cfg.preset == VFX_MARTIAL_ENV_CONE_BLAST)
            ? (Color){ 198, 204, 218, 255 }
            : ((s->cfg.preset == VFX_MARTIAL_ENV_GROUND_WAVE)
                ? (Color){ 182, 198, 214, 255 }
                : (Color){ 170, 212, 238, 255 });
        mistVol.density = 0.58f;
        mistVol.edgeSoftness = 0.46f;
        mistVol.lifetime = dur;
        mistVol.maxLifetime = dur;
        mistVol.active = true;

        int mid = FogVolume_Create(&mistVol);
        if (mid > 0) {
            FogVolume_SetFlags(mid, FOG_VOL_FLAG_IGNORE_FOCUS_CLEARANCE);
            FogVolumeAdvection adv = {
                .mode = FOG_ADVECT_CURL, .speed = 1.6f, .noiseScale = 0.62f,
                .strength = 0.88f, .axis = { 0.0f, 1.0f, 0.0f }
            };
            FogVolume_SetAdvection(mid, &adv);
            Color rimTint = (s->cfg.preset == VFX_MARTIAL_ENV_CONE_BLAST)
                ? (Color){ 255, 206, 130, 255 }
                : ((s->cfg.preset == VFX_MARTIAL_ENV_GROUND_WAVE)
                    ? (Color){ 210, 224, 240, 255 }
                    : (Color){ 155, 230, 255, 255 });
            FogVolumeOptics opt = {
                .scatteringAlbedo = 0.88f,
                .absorptionScale = 0.12f,
                .emissionColor = { rimTint.r / 255.0f, rimTint.g / 255.0f, rimTint.b / 255.0f },
                .emissionIntensity = 0.36f,
                .phaseG = 0.48f,
                .emissionProfile = FOG_EMIT_DENSITY,
                .lifetimeFadeEmission = true
            };
            FogVolume_SetOptics(mid, &opt);
            s->ambientMistId = mid;
        }
    }

    /* 2. Spawn the volumetric fog + MotionField recipe (zero particles/ribbons) */
    switch (s->cfg.preset) {
        case VFX_MARTIAL_ENV_CONE_BLAST: {
            MotionRecipeConeBlastDesc d = MotionRecipe_ConeBlastDefault();
            d.origin = Vector3Subtract(emitCenter, Vector3Scale(dir, 2.2f * sc));
            d.direction = dir;
            d.speedMps = 6.2f * sc;
            d.startRadiusM = 0.85f * sc;
            d.endRadiusM = 3.2f * sc;
            d.peakForceN = 32.0f * fg;
            d.swirlMps = 10.5f * fg;
            d.durationSec = fminf(dur, 1.85f);
            d.carveFog = s->cfg.carveMist;
            s->recipe = MotionRecipe_ConeBlast(&d);
            break;
        }
        case VFX_MARTIAL_ENV_GROUND_WAVE: {
            MotionRecipeGroundWaveDesc d = MotionRecipe_GroundWaveDefault();
            d.origin = groundPos;
            d.speedMps = 4.2f * sc;
            d.halfWidthM = 1.15f * sc;
            d.heightBandM = 2.4f * sc;
            d.peakForceN = 36.0f * fg;
            d.liftRatio = 0.55f;
            d.durationSec = fminf(dur, 1.95f);
            d.terrainFn = VC_MartialEnv_SampleGround;
            d.carveFog = s->cfg.carveMist;
            d.applySurfaceState = s->cfg.applySurfaceZone;
            d.surfaceKind = MOTION_SURFACE_WET;
            d.surfaceDurationSec = dur + 1.2f;
            s->recipe = MotionRecipe_GroundWave(&d);
            break;
        }
        case VFX_MARTIAL_ENV_BLADE_WAKE: {
            Vector3 slashCenter = { pos.x, groundPos.y + 0.55f * sc, pos.z };
            Vector3 pA = Vector3Add(slashCenter, Vector3Scale(dir, -4.4f * sc));
            Vector3 pB = Vector3Add(slashCenter, Vector3Scale(dir, 4.6f * sc));
            MotionRecipeBladeWakeDesc d = MotionRecipe_BladeWakeDefault();
            d.startPos = pA;
            d.endPos = pB;
            d.bladeVelocityMps = Vector3Scale(dir, 22.0f * fg);
            d.radiusM = 1.15f * sc;
            d.tailLifetimeSec = fminf(dur * 0.85f, 2.0f);
            d.emissionDurationSec = dur;
            d.swirlMps = 8.5f * fg;
            d.carveFog = s->cfg.carveMist;
            s->recipe = MotionRecipe_BladeWake(&d);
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
            break;
        }
        case VFX_MARTIAL_ENV_COLD_DOWNDRAFT: {
            MotionRecipeColdDowndraftDesc d = MotionRecipe_ColdDowndraftDefault();
            d.origin = groundPos;
            d.radiusM = 4.6f * sc;
            d.heightM = 1.9f * sc;
            d.downdraftMps = 5.0f * fg;
            d.outwardSpeedMps = 6.2f * fg;
            d.durationSec = dur;
            d.spawnFogVolume = true;
            d.frostGround = s->cfg.applySurfaceZone;
            d.frostDurationSec = dur + 1.5f;
            s->recipe = MotionRecipe_ColdDowndraft(&d);
            break;
        }
        case VFX_MARTIAL_ENV_FORMATION_RING:
        default: {
            MotionRecipeFormationRingDesc d = MotionRecipe_FormationRingDefault();
            d.center = (Vector3){ pos.x, groundPos.y + 0.85f * sc, pos.z };
            d.axis = (Vector3){ 0.0f, 1.0f, 0.0f };
            d.majorRadiusM = 3.5f * sc;
            d.tubeRadiusM = 0.95f * sc;
            d.circulationMps = 4.5f * fg;
            d.swirlMps = 10.5f * fg;
            d.durationSec = dur;
            d.emissionStrength = 2.1f;
            d.spawnFogVolume = true;
            d.carveCenterEye = s->cfg.carveMist;
            s->recipe = MotionRecipe_FormationRing(&d);
            break;
        }
    }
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

    s->active = true;
    s->loop = loop;
    s->origin = origin;
    Vector3 fwd = { dir.x, 0.0f, dir.z };
    float fl = Vector3Length(fwd);
    s->dir = (fl > 1e-4f) ? Vector3Scale(fwd, 1.0f / fl) : (Vector3){ 0.0f, 0.0f, 1.0f };
    s->cfg = cfg ? *cfg : *VFX_MartialEnvBurst_GetLiveConfig();

    VC_MartialEnvBurst_StartPulse(s);
    return slot;
}

int VFX_ComposeMartialEnvBurst(Vector3 origin)
{
    return VFX_ComposeMartialEnvBurstEx(origin, (Vector3){ 0.97f, 0.0f, 0.24f },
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
        }
    }
}

static void VC_MartialEnvBurst_Draw3D(Camera3D cam)
{
    (void)cam;
}

#endif /* VC_MARTIAL_ENV_BURST_INL */
