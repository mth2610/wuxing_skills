// Granular Flow — shared ground simulation and wind-carried tracers.
#ifndef VC_GRANULAR_INL
#define VC_GRANULAR_INL

#include "core/composition/visual_composer.h"
#include "core/composition/common/vc_params.h"
#include "core/granular/granular_sim.h"
#include "core/motion/motion_fields.h"
#include "core/map_manager.h"
#include "raylib.h"
#include "raymath.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

#define VC_GRANULAR_MAX_CASTS 32
typedef struct {
    int handle;
    unsigned int generation;
    MotionFieldHandle guide;
    VFX_GranularConfig config;
    float timer;
    float dustAcc;
    bool burstFired;
} VC_GranularInstance;

static VC_GranularInstance s_granularCasts[VC_GRANULAR_MAX_CASTS];
static unsigned int s_granularSerial;
static unsigned int s_granularSeed;
static VFX_GranularConfig s_liveGranularConfig;
static bool s_liveGranularInit;

static const VFX_GranularMotion kGranularMotion[VFX_GRANULAR_PRESET_COUNT] = {
    VFX_GRANULAR_ERUPTION, VFX_GRANULAR_SURGE, VFX_GRANULAR_VORTEX, VFX_GRANULAR_JET,
    VFX_GRANULAR_COLLAPSE, VFX_GRANULAR_PILLAR, VFX_GRANULAR_SWEEP, VFX_GRANULAR_SWEEP,
    VFX_GRANULAR_SWEEP, VFX_GRANULAR_SWEEP, VFX_GRANULAR_CYCLONE, VFX_GRANULAR_CYCLONE,
    VFX_GRANULAR_CYCLONE, VFX_GRANULAR_JET
};

static float Granular_Hash01(unsigned int x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return (float)(x & 0x00ffffffu) / 16777216.0f;
}

VFX_GranularConfig VFX_Granular_DefaultConfig(void)
{
    return VFX_Granular_FromPreset(VFX_GRANULAR_PRESET_WUXIA_LEAF_PALM_STRIKE);
}

VFX_GranularConfig VFX_Granular_FromPreset(VFX_GranularPreset preset)
{
    VFX_GranularConfig cfg = { .target = {7.5f, 0.0f, 2.2f} };
    VFX_Granular_ApplyPreset(&cfg, preset);
    return cfg;
}

VFX_GranularConfig VFX_Granular_Make(VFX_GranularMotion motion, GranularMaterialId material, int count)
{
    static const VFX_GranularPreset defaults[VFX_GRANULAR_MOTION_COUNT] = {
        VFX_GRANULAR_PRESET_SAND_GEYSER, VFX_GRANULAR_PRESET_SAND_GEYSER,
        VFX_GRANULAR_PRESET_DUNE_AVALANCHE, VFX_GRANULAR_PRESET_QUICKSAND_VORTEX,
        VFX_GRANULAR_PRESET_SAND_BLAST_JET, VFX_GRANULAR_PRESET_BOULDER_CRUSH_TALUS,
        VFX_GRANULAR_PRESET_HOURGLASS_PILLAR, VFX_GRANULAR_PRESET_WUXIA_LEAF_PALM_STRIKE,
        VFX_GRANULAR_PRESET_DESERT_SAND_TEMPEST
    };
    if ((unsigned)motion >= VFX_GRANULAR_MOTION_COUNT) return (VFX_GranularConfig){0};
    VFX_GranularConfig cfg = VFX_Granular_FromPreset(defaults[motion]);
    cfg.motion = motion;
    cfg.materialId = material;
    cfg.grainCount = count;
    cfg.secondaryRatio = cfg.tertiaryRatio = cfg.dustIntensity = 0.0f;
    cfg.localOnly = true;
    return cfg;
}

VFX_GranularConfig *VFX_Granular_GetLiveConfig(void)
{
    if (!s_liveGranularInit) {
        s_liveGranularConfig = VFX_Granular_DefaultConfig();
        s_liveGranularInit = true;
    }
    return &s_liveGranularConfig;
}

void VFX_Granular_ApplyPreset(VFX_GranularConfig *cfg, VFX_GranularPreset preset)
{
    if (!cfg) return;
    if ((unsigned)preset >= VFX_GRANULAR_PRESET_COUNT) preset = VFX_GRANULAR_PRESET_SAND_GEYSER;
    *cfg = (VFX_GranularConfig){ .source = cfg->source, .target = cfg->target };
    cfg->preset = preset;
    cfg->motion = kGranularMotion[preset];
    cfg->secondaryRatio = 0.0f;
    cfg->tertiaryRatio = 0.0f;
    cfg->bedRadius = 2.5f;
    cfg->chargeDuration = 0.0f;
    cfg->waveSpeed = 8.0f;
    /* Every preset defaults to the legacy DEM bed unless it opts into free flight below. */
    cfg->airborneFree      = false;
    cfg->ringDistribution  = false;
    cfg->freeWindInfluence = 1.0f;
    switch (preset) {
    case VFX_GRANULAR_PRESET_SAND_GEYSER:
        cfg->materialId    = GRANULAR_MAT_DESERT_SAND;
        cfg->grainCount    = 2560;
        cfg->grainRadius   = 0.018f;
        cfg->spreadRadius  = 0.45f;
        cfg->launchSpeed   = 6.4f;
        cfg->swirlSpeed    = 3.2f;
        cfg->lifetime      = 4.2f;
        cfg->dustIntensity = 1.15f;
        break;
    case VFX_GRANULAR_PRESET_DUNE_AVALANCHE:
        cfg->materialId    = GRANULAR_MAT_DESERT_SAND;
        cfg->grainCount    = 2560;
        cfg->grainRadius   = 0.018f;
        cfg->spreadRadius  = 0.72f;
        cfg->launchSpeed   = 8.5f;
        cfg->swirlSpeed    = 0.8f;
        cfg->lifetime      = 4.4f;
        cfg->dustIntensity = 1.25f;
        break;
    case VFX_GRANULAR_PRESET_QUICKSAND_VORTEX:
        cfg->materialId    = GRANULAR_MAT_LOESS_SOIL;
        cfg->grainCount    = 2048;
        cfg->grainRadius   = 0.020f;
        cfg->spreadRadius  = 1.25f;
        cfg->launchSpeed   = 2.6f;
        cfg->swirlSpeed    = 6.2f;
        cfg->lifetime      = 4.6f;
        cfg->dustIntensity = 1.05f;
        break;
    case VFX_GRANULAR_PRESET_SAND_BLAST_JET:
        cfg->materialId    = GRANULAR_MAT_DESERT_SAND;
        cfg->grainCount    = 2048;
        cfg->grainRadius   = 0.017f;
        cfg->spreadRadius  = 0.38f;
        cfg->launchSpeed   = 12.0f;
        cfg->swirlSpeed    = 1.5f;
        cfg->lifetime      = 3.8f;
        cfg->dustIntensity = 1.10f;
        break;
    case VFX_GRANULAR_PRESET_BOULDER_CRUSH_TALUS:
        cfg->materialId    = GRANULAR_MAT_COARSE_GRAVEL;
        cfg->grainCount    = 1024;
        cfg->grainRadius   = 0.062f;
        cfg->spreadRadius  = 0.95f;
        cfg->launchSpeed   = 5.2f;
        cfg->swirlSpeed    = 0.0f;
        cfg->lifetime      = 4.8f;
        cfg->dustIntensity = 0.90f;
        break;
    case VFX_GRANULAR_PRESET_HOURGLASS_PILLAR:
        cfg->materialId    = GRANULAR_MAT_GOLD_IRON_SAND;
        cfg->grainCount    = 1536;
        cfg->grainRadius   = 0.035f;
        cfg->spreadRadius  = 0.55f;
        cfg->launchSpeed   = 2.6f;
        cfg->swirlSpeed    = 3.4f;
        cfg->lifetime      = 4.8f;
        cfg->dustIntensity = 0.55f;
        break;
    case VFX_GRANULAR_PRESET_WUXIA_LEAF_PALM_STRIKE:
        cfg->materialId          = GRANULAR_MAT_DRY_LEAF;
        cfg->secondaryMaterialId = GRANULAR_MAT_DRY_TWIG;
        cfg->secondaryRatio      = 0.25f;
        cfg->tertiaryMaterialId  = GRANULAR_MAT_FRESH_LEAF;
        cfg->tertiaryRatio       = 0.14f;
        cfg->grainCount          = 2048;
        cfg->grainRadius         = 0.036f;
        cfg->spreadRadius        = 1.25f;
        cfg->bedRadius           = 3.4f;
        cfg->chargeDuration      = 0.75f;
        cfg->waveSpeed           = 9.5f;
        cfg->launchSpeed         = 10.5f;
        cfg->swirlSpeed          = 6.8f;
        cfg->lifetime            = 6.5f;
        cfg->dustIntensity       = 0.45f;
        break;
    case VFX_GRANULAR_PRESET_BLOSSOM_QI_TEMPEST:
        cfg->materialId          = GRANULAR_MAT_FLOWER_PETAL;
        cfg->secondaryMaterialId = GRANULAR_MAT_FRESH_LEAF;
        cfg->secondaryRatio      = 0.30f;
        cfg->grainCount          = 2048;
        cfg->grainRadius         = 0.032f;
        cfg->spreadRadius        = 1.40f;
        cfg->bedRadius           = 3.2f;
        cfg->chargeDuration      = 0.55f;
        cfg->waveSpeed           = 8.5f;
        cfg->launchSpeed         = 8.8f;
        cfg->swirlSpeed          = 8.4f;
        cfg->lifetime            = 6.8f;
        cfg->dustIntensity       = 0.25f;
        break;
    case VFX_GRANULAR_PRESET_FROST_SHARD_BLIZZARD:
        cfg->materialId          = GRANULAR_MAT_SNOW_POWDER;
        cfg->secondaryMaterialId = GRANULAR_MAT_ICE_SHARD;
        cfg->secondaryRatio      = 0.35f;
        cfg->grainCount          = 2560;
        cfg->grainRadius         = 0.026f;
        cfg->spreadRadius        = 1.15f;
        cfg->bedRadius           = 3.0f;
        cfg->chargeDuration      = 0.50f;
        cfg->waveSpeed           = 12.0f;
        cfg->launchSpeed         = 12.5f;
        cfg->swirlSpeed          = 7.2f;
        cfg->lifetime            = 5.8f;
        cfg->dustIntensity       = 0.35f;
        break;
    case VFX_GRANULAR_PRESET_EARTH_SHATTER_WAVE:
        cfg->materialId          = GRANULAR_MAT_COARSE_GRAVEL;
        cfg->secondaryMaterialId = GRANULAR_MAT_LOESS_SOIL;
        cfg->secondaryRatio      = 0.45f;
        cfg->tertiaryMaterialId  = GRANULAR_MAT_DRY_TWIG;
        cfg->tertiaryRatio       = 0.15f;
        cfg->grainCount          = 1536;
        cfg->grainRadius         = 0.044f;
        cfg->spreadRadius        = 1.35f;
        cfg->bedRadius           = 3.2f;
        cfg->chargeDuration      = 0.40f;
        cfg->waveSpeed           = 10.5f;
        cfg->launchSpeed         = 9.2f;
        cfg->swirlSpeed          = 3.5f;
        cfg->lifetime            = 5.5f;
        cfg->dustIntensity       = 1.10f;
        break;
    case VFX_GRANULAR_PRESET_DESERT_SAND_TEMPEST:
        cfg->materialId          = GRANULAR_MAT_DESERT_SAND;
        cfg->secondaryMaterialId = GRANULAR_MAT_LOESS_SOIL;
        cfg->secondaryRatio      = 0.18f;
        cfg->tertiaryMaterialId  = GRANULAR_MAT_COARSE_GRAVEL;
        cfg->tertiaryRatio       = 0.12f;
        cfg->grainCount          = 2800;
        cfg->grainRadius         = 0.024f;
        cfg->spreadRadius        = 1.35f;
        cfg->bedRadius           = 3.0f;
        cfg->launchSpeed         = 3.8f;
        cfg->swirlSpeed          = 9.5f;
        cfg->lifetime            = 6.5f;
        cfg->dustIntensity       = 0.85f;
        break;
    case VFX_GRANULAR_PRESET_AUTUMN_GALE_WHIRLWIND:
        cfg->materialId          = GRANULAR_MAT_DRY_LEAF;
        cfg->secondaryMaterialId = GRANULAR_MAT_DRY_TWIG;
        cfg->secondaryRatio      = 0.22f;
        cfg->tertiaryMaterialId  = GRANULAR_MAT_FRESH_LEAF;
        cfg->tertiaryRatio       = 0.14f;
        cfg->grainCount          = 2048;
        cfg->grainRadius         = 0.036f;
        cfg->spreadRadius        = 1.45f;
        cfg->bedRadius           = 3.2f;
        cfg->launchSpeed         = 3.6f;
        cfg->swirlSpeed          = 8.8f;
        cfg->lifetime            = 6.8f;
        cfg->dustIntensity       = 0.35f;
        break;
    case VFX_GRANULAR_PRESET_CRYSTAL_METAL_STORM:
        cfg->materialId          = GRANULAR_MAT_METAL_SHARD;
        cfg->secondaryMaterialId = GRANULAR_MAT_CRYSTAL_SHARD;
        cfg->secondaryRatio      = 0.35f;
        cfg->tertiaryMaterialId  = GRANULAR_MAT_GOLD_IRON_SAND;
        cfg->tertiaryRatio       = 0.25f;
        cfg->grainCount          = 2048;
        cfg->grainRadius         = 0.032f;
        cfg->spreadRadius        = 1.35f;
        cfg->bedRadius           = 2.8f;
        cfg->launchSpeed         = 4.0f;
        cfg->swirlSpeed          = 10.2f;
        cfg->lifetime            = 6.2f;
        cfg->dustIntensity       = 0.40f;
        break;
    case VFX_GRANULAR_PRESET_FROST_SNOW_FREE_DRIFT:
        /* Free airborne snow: snow/ice grains never form a bed — they are
         * launched along source->target, then advect freely in the Wind
         * field (caller spawns Wind_SpawnGust/Vortex for sword displacement).
         * grainCount stays small: these are CPU tracers on the shared pool. */
        cfg->materialId          = GRANULAR_MAT_SNOW_POWDER;
        cfg->secondaryMaterialId = GRANULAR_MAT_ICE_SHARD;
        cfg->secondaryRatio      = 0.30f;
        cfg->grainCount          = 200;
        cfg->grainRadius         = 0.030f;
        cfg->spreadRadius        = 1.15f;
        cfg->bedRadius           = 0.0f;
        cfg->chargeDuration      = 0.0f;
        cfg->launchSpeed         = 3.0f;
        cfg->swirlSpeed          = 2.0f;
        cfg->lifetime            = 2.2f;
        cfg->dustIntensity       = 0.0f;
        cfg->airborneFree        = true;
        cfg->ringDistribution    = false;
        cfg->freeWindInfluence   = 1.0f;
        break;
    default:
        break;
    }
}

static const char *const kGranularNames[VFX_GRANULAR_PRESET_COUNT] = {
    "Sand Geyser", "Dune Avalanche", "Quicksand Vortex", "Sand Blast Jet",
    "Boulder Crush Talus", "Hourglass Pillar", "Wuxia Leaf Palm Strike",
    "Blossom Qi Tempest", "Frost Shard Blizzard", "Earth Shatter Wave",
    "Desert Sand Tempest", "Autumn Gale Whirlwind", "Crystal Metal Storm",
    "Frost Snow Free Drift"
};

const char *VFX_GranularPreset_Name(VFX_GranularPreset preset)
{
    return (unsigned)preset < VFX_GRANULAR_PRESET_COUNT ? kGranularNames[preset] : "Unknown";
}

int VFX_Granular_GetParams(VFX_GranularConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;
    static const char *const motionNames[] = {
        "Preset", "Eruption", "Surge", "Vortex", "Jet", "Collapse", "Pillar", "Sweep", "Cyclone"
    };
    static const char *const matNames[] = {
        "Desert Sand", "Coarse Gravel", "Loess Soil", "Gold Iron Sand", "Volcanic Ash",
        "Dry Leaf", "Fresh Leaf", "Dry Twig", "Flower Petal", "Ice Shard", "Snow Powder",
        "Crystal Shard", "Metal Shard", "Shale Shard"
    };

    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Preset", .group = "Preset", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->preset, .minInt = 0, .maxInt = VFX_GRANULAR_PRESET_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = kGranularNames, .enumCount = VFX_GRANULAR_PRESET_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Motion", .group = "Motion", .type = VFX_PARAM_ENUM, .valPtr = &cfg->motion,
        .maxInt = VFX_GRANULAR_MOTION_COUNT - 1, .stepFloat = 1.0f,
        .enumNames = motionNames, .enumCount = VFX_GRANULAR_MOTION_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Free drift", .group = "Motion", .type = VFX_PARAM_BOOL, .valPtr = &cfg->airborneFree
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Ring", .group = "Free drift", .type = VFX_PARAM_BOOL, .valPtr = &cfg->ringDistribution
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Wind", .group = "Free drift", .type = VFX_PARAM_FLOAT, .valPtr = &cfg->freeWindInfluence,
        .minFloat = 0.05f, .maxFloat = 1.0f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Local only", .group = "Motion", .type = VFX_PARAM_BOOL, .valPtr = &cfg->localOnly
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Lifetime s", .group = "Motion", .type = VFX_PARAM_FLOAT, .valPtr = &cfg->lifetime,
        .minFloat = 0.1f, .maxFloat = 12.0f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Bed radius m", .group = "Sweep", .type = VFX_PARAM_FLOAT, .valPtr = &cfg->bedRadius,
        .minFloat = 0.1f, .maxFloat = 8.0f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Charge s", .group = "Sweep", .type = VFX_PARAM_FLOAT, .valPtr = &cfg->chargeDuration,
        .minFloat = 0.0f, .maxFloat = 3.0f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Wave speed", .group = "Sweep", .type = VFX_PARAM_FLOAT, .valPtr = &cfg->waveSpeed,
        .minFloat = 1.0f, .maxFloat = 24.0f, .stepFloat = 0.5f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Material", .group = "Material", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->materialId, .minInt = 0, .maxInt = GRANULAR_MAT_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = matNames, .enumCount = GRANULAR_MAT_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Secondary Mat", .group = "Material", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->secondaryMaterialId, .minInt = 0, .maxInt = GRANULAR_MAT_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = matNames, .enumCount = GRANULAR_MAT_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Secondary Ratio", .group = "Material", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->secondaryRatio, .minFloat = 0.0f, .maxFloat = 0.5f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Tertiary Mat", .group = "Material", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->tertiaryMaterialId, .minInt = 0, .maxInt = GRANULAR_MAT_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = matNames, .enumCount = GRANULAR_MAT_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Tertiary Ratio", .group = "Material", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->tertiaryRatio, .minFloat = 0.0f, .maxFloat = 0.35f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Grain count", .group = "DEM", .type = VFX_PARAM_INT,
        .valPtr = &cfg->grainCount, .minInt = 1, .maxInt = GRANULAR_GPU_MAX_GRAINS, .stepFloat = 16.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Grain radius m", .group = "DEM", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->grainRadius, .minFloat = 0.005f, .maxFloat = 0.09f, .stepFloat = 0.001f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Spread radius m", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->spreadRadius, .minFloat = 0.2f, .maxFloat = 2.5f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Launch speed", .group = "Motion", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->launchSpeed, .minFloat = 1.0f, .maxFloat = 18.0f, .stepFloat = 0.5f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Swirl rad/s", .group = "Motion", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->swirlSpeed, .minFloat = 0.0f, .maxFloat = 16.0f, .stepFloat = 0.25f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Dust coupling", .group = "Optics", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->dustIntensity, .minFloat = 0.0f, .maxFloat = 1.5f, .stepFloat = 0.05f
    };
    return n;
}

/* ── Free airborne tracers (airborneFree) ────────────────────────────────────
 * Snow/petal/ash-class matter must never enter the DEM bed solver: no resting
 * grains, no contact pile, no ground jet wave. Grains are CPU particles whose
 * only authored motion is the launch along source->target; afterwards the
 * shared field below (slow settle + curl flutter + drag) and the Wind system
 * (windInfluence coupling to macro wind + caller-spawned vorticles) carry
 * them freely. Colour/drag/flutter come from the material profile, so this
 * branch is material-generic: SNOW_POWDER flakes read pale with a shadow
 * tint (visible on bright snow), ICE_SHARD grains read as deeper streaks. */
static ForceField s_granularFreeField;
static bool s_granularFreeFieldReady = false;

static int Granular_PickMaterial(const VFX_GranularConfig *cfg, float roll)
{
    if (roll < cfg->secondaryRatio) return cfg->secondaryMaterialId;
    if (roll < cfg->secondaryRatio + cfg->tertiaryRatio) return cfg->tertiaryMaterialId;
    return cfg->materialId;
}

static void GranularFree_EnsureField(void)
{
    if (s_granularFreeFieldReady) return;
    ForceField_Clear(&s_granularFreeField);
    /* Drag-dominated settle (~1.35 m/s^2 effective), NOT ballistic 9.81:
     * snow/petals fall at terminal velocity set by airDrag + wind coupling. */
    ForceField_AddLayer(&s_granularFreeField, (ForceLayer){
        .type = FORCE_GRAVITY_DIR, .direction = {0.0f, -1.0f, 0.0f}, .strength = 1.35f });
    ForceField_AddLayer(&s_granularFreeField, (ForceLayer){
        .type = FORCE_NOISE_CURL, .strength = 0.55f, .noiseScale = 0.45f, .noiseSpeed = 0.55f });
    ForceField_AddLayer(&s_granularFreeField, (ForceLayer){
        .type = FORCE_DRAG, .strength = 0.5f });
    s_granularFreeFieldReady = true;
}

static const GranularMaterialProfile *GranularFree_Profile(int materialId)
{
    if (materialId < 0 || materialId >= GRANULAR_MAT_COUNT) materialId = GRANULAR_MAT_SNOW_POWDER;
    return GranularSim_GetMaterialProfile((GranularMaterialId)materialId);
}

static int Granular_SpawnFree(Vector3 source, Vector3 target, const VFX_GranularConfig *cfg)
{
    GranularFree_EnsureField();
    Texture2D sprite = ParticleSystem_ElementSparkSprite();

    int count = cfg->grainCount;
    if (count < 1) count = 1;
    if (count > 512) count = 512; /* CPU tracer pool is shared; DEM's 4096 cap does not apply here */

    Vector3 axis = Vector3Subtract(target, source);
    float axisLen = Vector3Length(axis);
    Vector3 dir = (axisLen > 0.05f) ? Vector3Scale(axis, 1.0f / axisLen) : (Vector3){0.0f, 1.0f, 0.0f};
    Vector3 upRef = (fabsf(dir.y) > 0.9f) ? (Vector3){1.0f, 0.0f, 0.0f} : (Vector3){0.0f, 1.0f, 0.0f};
    Vector3 rightV = Vector3Normalize(Vector3CrossProduct(dir, upRef));
    Vector3 tanV   = Vector3Normalize(Vector3CrossProduct(dir, rightV));

    float spread    = cfg->spreadRadius > 0.01f ? cfg->spreadRadius : 0.5f;
    float windInf   = (cfg->freeWindInfluence > 0.0f) ? Clamp(cfg->freeWindInfluence, 0.0f, 1.0f) : 1.0f;
    /* Tracer sprites are far sparser than DEM instanced grains (<=512 vs 4096),
     * so scale the physical grain radius up to keep coverage readable at camera distance. */
    float baseRad   = fmaxf(cfg->grainRadius * 1.9f, 0.03f);
    const GranularMaterialProfile *profPrimary = GranularFree_Profile(cfg->materialId);

    for (int i = 0; i < count; i++)
    {
        unsigned int seedBase = (unsigned int)i * 747796405u + 2891336453u + cfg->seed;
        float u0 = Granular_Hash01(seedBase + 11u);
        float u1 = Granular_Hash01(seedBase + 12u);
        float u2 = Granular_Hash01(seedBase + 13u);
        float u3 = Granular_Hash01(seedBase + 14u);
        float u4 = Granular_Hash01(seedBase + 15u);
        float u5 = Granular_Hash01(seedBase + 16u);
        float u6 = Granular_Hash01(seedBase + 17u);

        float ang = u0 * 2.0f * PI;
        Vector3 radialDir = Vector3Add(Vector3Scale(rightV, cosf(ang)), Vector3Scale(tanV, sinf(ang)));

        Vector3 pos;
        Vector3 radialOff;
        float radialLen;
        if (cfg->ringDistribution) {
            /* Curtain on the axis at spreadRadius: telegraph rings, ward halos, vortex walls. */
            radialLen = spread * (0.90f + 0.20f * u1);
            radialOff = Vector3Scale(radialDir, radialLen);
            pos = Vector3Add(Vector3Add(source, radialOff), Vector3Scale(dir, axisLen * u2));
        } else {
            /* Volumetric cluster biased toward source along the segment (jet origin),
             * so speed — not pre-spread placement — carries grains to target.
             * Vertical axes use a UNIFORM column distribution: pow-biased clustering
             * at the source would lay a flat slab on the ground for ground sources. */
            radialLen = spread * sqrtf(u1);
            radialOff = Vector3Scale(radialDir, radialLen);
            float alongFrac = (fabsf(dir.y) > 0.7f) ? u2 : powf(u2, 1.6f) * 0.45f;
            pos = Vector3Add(Vector3Add(source, radialOff), Vector3Scale(dir, axisLen * alongFrac));
            /* World-Y thickness so the spawn is a volume, never a 2D disc/carpet. */
            float thick = fminf(spread, axisLen > 0.01f ? axisLen : spread);
            pos.y += (u6 - 0.5f) * thick * 0.35f;
        }
        /* Never spawn at/below terrain: lift stragglers into the volume above ground. */
        {
            float gy = MapManager_GetGroundHeightAt(pos.x, pos.z);
            if (pos.y < gy + 0.05f) pos.y = gy + 0.05f + u6 * spread * 0.30f;
        }

        /* Initial velocity: authored launch + lateral spray + tangential swirl
         * around the source->target axis (helical jet / orbiting curtain). */
        Vector3 vel = Vector3Scale(dir, cfg->launchSpeed * (0.45f + 0.55f * u3));
        vel = Vector3Add(vel, Vector3Scale(rightV, (u4 - 0.5f) * cfg->launchSpeed * 0.55f));
        vel = Vector3Add(vel, Vector3Scale(tanV,   (u5 - 0.5f) * cfg->launchSpeed * 0.55f));
        if (radialLen > 0.01f && cfg->swirlSpeed > 0.0f) {
            Vector3 tangent = Vector3CrossProduct(dir, radialDir);
            float swirlAmt = cfg->swirlSpeed * (0.40f + 0.60f * u1);
            if (!cfg->ringDistribution) swirlAmt *= Clamp(radialLen / spread, 0.0f, 1.0f);
            vel = Vector3Add(vel, Vector3Scale(tangent, swirlAmt));
        }
        if (cfg->ringDistribution && radialLen > 0.01f) {
            vel = Vector3Add(vel, Vector3Scale(radialDir, -0.30f)); /* gentle inward breath */
        }

        int matId = Granular_PickMaterial(cfg, Granular_Hash01(seedBase + 18u));
        const GranularMaterialProfile *prof = GranularFree_Profile(matId);
        if (!prof) prof = profPrimary;
        bool isShard = (prof && prof->morphology == GRANULAR_MORPH_CRYSTAL_SHARD);

        Color baseCol = prof ? prof->baseColor : (Color){238, 246, 255, 255};
        Color deepCol = prof ? prof->shadowColor : baseCol;
        if (deepCol.a == 0) deepCol = baseCol;
        Color colStart = ColorLerp(baseCol, deepCol, u5 * 0.35f);
        colStart.a = 215;
        Color colEnd = colStart;
        colEnd.a = 0;

        float drag = prof ? Clamp(prof->airDrag, 0.4f, 3.0f) : 1.2f;
        float flutter = prof ? prof->flutterFreqHz : 0.0f;
        float angVel = (flutter > 0.0f) ? (u4 - 0.5f) * 2.0f * flutter * 2.0f * PI : (u4 - 0.5f) * 4.0f;

        ParticleConfig pc = (ParticleConfig){
            .position   = pos,
            .velocity   = Vector3Add(vel, cfg->inheritedVelocity),
            .colorStart = colStart,
            .colorEnd   = colEnd,
            .radius     = baseRad * (0.75f + 0.6f * u3),
            .lifetime   = cfg->lifetime * (0.70f + 0.60f * u2),
            .rotation   = u0 * 2.0f * PI,
            .angularVelocity = angVel,
            .forceField = &s_granularFreeField,
            .windInfluence = windInf,
            .drag       = drag,
            /* Free flight: never collide, never settle — lifetime is the only death.
             * Snow/ice must stay COLD: the round tracer sprite is a neutral
             * grey gradient tinted by colorStart. SparkCapsuleSprite has a
             * fire-orange gradient baked into its texels, so using it here
             * sprinkled ember-coloured grains through a frost skill. */
            .physics.collisionEnabled = false,
            .render.texture = sprite,
            .render.blendMode = isShard ? VFX_BLEND_PREMULTIPLIED : VFX_BLEND_ALPHA,
            .render.unlit = 1,
            .render.emissiveBoost = isShard ? 1.6f : 1.0f,
            .render.facingMode = isShard ? VFX_FACING_VELOCITY : VFX_FACING_CAMERA,
            .render.stretchStrength = isShard ? 0.45f : 0.0f,
            .render.stretchMinSpeed = 2.0f,
            .render.trailLength = 0,
        };
        SpawnParticle(pc);
    }
    return count;
}

static bool Granular_Prepare(VFX_GranularConfig *c)
{
    if ((unsigned)c->motion >= VFX_GRANULAR_MOTION_COUNT ||
        (unsigned)c->preset >= VFX_GRANULAR_PRESET_COUNT ||
        (unsigned)c->materialId >= GRANULAR_MAT_COUNT || c->grainCount <= 0 ||
        !Granular_IsFiniteVec(c->inheritedVelocity) ||
        !isfinite(c->grainRadius) || c->grainRadius <= 0 ||
        !isfinite(c->lifetime) || c->lifetime <= 0 ||
        !isfinite(c->spreadRadius) || c->spreadRadius < 0 ||
        !isfinite(c->launchSpeed) || !isfinite(c->swirlSpeed) ||
        !isfinite(c->freeWindInfluence) || !isfinite(c->dustIntensity) ||
        !isfinite(c->bedRadius) || !isfinite(c->chargeDuration) ||
        !isfinite(c->waveSpeed) || !isfinite(c->secondaryRatio) ||
        !isfinite(c->tertiaryRatio)) return false;
    if (c->motion == VFX_GRANULAR_MOTION_PRESET) c->motion = kGranularMotion[c->preset];
    c->secondaryRatio = Clamp(c->secondaryRatio, 0, 1);
    c->tertiaryRatio = Clamp(c->tertiaryRatio, 0, 1 - c->secondaryRatio);
    c->dustIntensity = Clamp(c->dustIntensity, 0, 1.5f);
    if (c->secondaryRatio > 0 && (unsigned)c->secondaryMaterialId >= GRANULAR_MAT_COUNT) return false;
    if (c->tertiaryRatio > 0 && (unsigned)c->tertiaryMaterialId >= GRANULAR_MAT_COUNT) return false;
    if (!c->seed) c->seed = (s_granularSeed += 7919u);
    return true;
}

static void Granular_Dust(const VFX_GranularConfig *cfg, float scale, float intensity)
{
    VC_MaterialId tint = VC_MAT_EARTH;
    switch (cfg->materialId) {
        case GRANULAR_MAT_SNOW_POWDER: case GRANULAR_MAT_ICE_SHARD: tint = VC_MAT_ICE; break;
        case GRANULAR_MAT_FLOWER_PETAL: case GRANULAR_MAT_DRY_LEAF:
        case GRANULAR_MAT_FRESH_LEAF: case GRANULAR_MAT_DRY_TWIG: tint = VC_MAT_WOOD; break;
        case GRANULAR_MAT_METAL_SHARD: case GRANULAR_MAT_CRYSTAL_SHARD:
        case GRANULAR_MAT_GOLD_IRON_SAND: tint = VC_MAT_METAL; break;
        default: break;
    }
    VFX_ComposeImpactDustVariant(cfg->source, tint, scale, intensity, VFX_IMPACT_DUST_VARIANT_DUST_PUFF);
}

static void Granular_Release(VC_GranularInstance *inst, unsigned int generation)
{
    if (inst->guide) MotionFields_Stop(inst->guide);
    if (inst->generation == generation) GranularSim_RemoveOwner(inst->handle);
    inst->handle = 0;
}

int VFX_ComposeGranularEx(Vector3 source, Vector3 target, const VFX_GranularConfig *input)
{
    VFX_GranularConfig params = input ? *input : VFX_Granular_DefaultConfig();
    if (!Granular_IsFiniteVec(source) || !Granular_IsFiniteVec(target) ||
        !isfinite(Vector3Length(Vector3Subtract(target, source))) || !Granular_Prepare(&params)) return 0;
    const VFX_GranularConfig *cfg = &params;
    if (cfg->airborneFree) return Granular_SpawnFree(source, target, cfg) > 0 ? -1 : 0;

    if (!GranularSim_Init()) return 0;
    int count = GranularSim_GetAvailableCount();
    if (count <= 0) return 0;
    if (count > cfg->grainCount) count = cfg->grainCount;
    if (count > GRANULAR_GPU_MAX_GRAINS) count = GRANULAR_GPU_MAX_GRAINS;
    unsigned int generation = GranularSim_GetGeneration();
    VC_GranularInstance *inst = NULL;
    for (int i = 0; i < VC_GRANULAR_MAX_CASTS; ++i) {
        VC_GranularInstance *slot = &s_granularCasts[i];
        if (slot->handle && slot->generation != generation) Granular_Release(slot, generation);
        if (!slot->handle && !inst) inst = slot;
    }
    if (!inst) return 0;
    if (++s_granularSerial > 0x7fffffffu) s_granularSerial = 1;
    int handle = (int)s_granularSerial;
    static GranularGrainState s_spawnBuf[GRANULAR_GPU_MAX_GRAINS];

    Vector3 dir = Vector3Subtract(target, source);
    dir.y = 0.0f;
    float distXZ = Vector3Length(dir);
    Vector3 fwd = distXZ > 0.05f ? Vector3Scale(dir, 1.0f / distXZ) : (Vector3){1.0f, 0.0f, 0.0f};
    Vector3 right = {-fwd.z, 0.0f, fwd.x};

    Vector3 groundPoint = source;
    Vector3 groundNormal = {0.0f, 1.0f, 0.0f};
    Vector3 surfPos = {0}, surfNorm = {0};
    if (MapManager_SampleGroundSurfaceAt(source.x, source.z, &surfPos, &surfNorm)) {
        groundPoint = surfPos;
        groundNormal = surfNorm;
    } else {
        groundPoint.y = MapManager_GetGroundHeightAt(source.x, source.z);
    }

    bool sweep = cfg->motion == VFX_GRANULAR_SWEEP;
    bool cyclone = cfg->motion == VFX_GRANULAR_CYCLONE;
    float bedR = cfg->bedRadius > 0.0f ? cfg->bedRadius : 3.2f;
    // A dense random cylinder starts with coincident grains. The DEM spring
    // then overwhelms launch velocity. Rotate successive sunflower discs and
    // size their envelope to fit the accepted count at the authored radius.
    bool jet = cfg->motion == VFX_GRANULAR_JET;
    bool nozzle = jet || cfg->motion == VFX_GRANULAR_ERUPTION;
    Vector3 aim = {0, 1, 0};
    Vector3 origin = groundPoint;
    if (jet) {
        aim = Vector3Subtract(target, source);
        aim = Vector3Length(aim) > 0.05f ? Vector3Normalize(aim) : fwd;
        origin.y = fmaxf(source.y, groundPoint.y + 0.45f);
    }
    Vector3 lateral = Vector3Normalize(Vector3CrossProduct(right, aim));
    float pitch = cfg->grainRadius * 2.55f;
    float length = jet ? 0.82f : 1.05f;
    int layers = (int)Clamp(floorf(length / fmaxf(pitch, 0.001f)), 1, (float)count);
    int perLayer = (count + layers - 1) / layers;
    float nozzleRadius = fmaxf(cfg->spreadRadius * 0.7f, pitch * sqrtf(perLayer / PI));
    float rotation = Granular_Hash01(cfg->seed) * (2.0f * PI);
    Vector3 bias = Vector3Add(Vector3Scale(right, cosf(rotation)), Vector3Scale(lateral, sinf(rotation)));

    for (int i = 0; i < count; i++) {
        unsigned int seedBase = (unsigned int)i * 747796405u + 2891336453u + cfg->seed;
        float u0 = Granular_Hash01(seedBase + 1u);
        float u1 = Granular_Hash01(seedBase + 2u);
        float u2 = Granular_Hash01(seedBase + 3u);
        float u3 = Granular_Hash01(seedBase + 4u);

        float angle = u0 * 2.0f * PI;
        float radial = sqrtf(u1) * cfg->spreadRadius;
        Vector3 pos = groundPoint;
        Vector3 vel = {0.0f, 0.0f, 0.0f};
        int grainMat = Granular_PickMaterial(cfg, Granular_Hash01(seedBase + 5u));
        uint32_t grainFlags = 0u;

        if (nozzle) {
            int layer = i % layers;
            int diskIndex = i / layers;
            float along = (layer + 0.45f + 0.10f * u2) / layers;
            float fraction = sqrtf((diskIndex + 0.5f) / perLayer);
            float phase = Granular_Hash01(cfg->seed + (unsigned int)layer * 4051u);
            float theta = rotation + 2.39996323f * diskIndex + phase * (2.0f * PI);
            Vector3 outward = Vector3Add(Vector3Scale(right, cosf(theta)), Vector3Scale(lateral, sinf(theta)));
            Vector3 tangent = Vector3CrossProduct(aim, outward);
            pos = Vector3Add(origin, Vector3Scale(aim, along * length));
            pos = Vector3Add(pos, Vector3Scale(outward, fraction * nozzleRadius));
            // The head leaves faster than the tail. Outer grains peel away
            // while the compact core carries the motion along the cast axis.
            float edge = fraction * fraction;
            float side = cosf(theta - rotation);
            float lobe = side * (4.0f * side * side - 3.0f);
            float speed = jet ? 0.26f + 0.97f * along : 0.28f + 1.16f * along;
            speed *= 1.0f - edge * (0.32f + 0.09f * lobe);
            speed += (u3 - 0.5f) * 0.13f;
            float flare = jet ? 1.6f * (1.0f - along) : 2.75f * along;
            flare *= fraction * (0.65f + 0.67f * u1 + 0.28f * lobe);
            vel = Vector3Scale(aim, cfg->launchSpeed * speed);
            vel = Vector3Add(vel, Vector3Scale(outward, flare));
            vel = Vector3Add(vel, Vector3Scale(tangent, cfg->swirlSpeed * fraction * (0.14f + 0.36f * along)));
            vel = Vector3Add(vel, Vector3Scale(bias, (jet ? 0.38f : 0.85f) * along * along));
            if (jet) vel.y += 1.0f + u0 * 0.8f;
        } else if (sweep) {
            // Scatter a natural multi-material bed from around caster along the strike corridor
            float alongT = u2;
            float corridorLen = fmaxf(distXZ, 5.5f);
            float lat = (u1 - 0.5f) * 2.0f * bedR * (0.65f + 0.55f * alongT);
            float forwardDist = -1.2f + alongT * (corridorLen + 1.8f);
            pos.x = groundPoint.x + fwd.x * forwardDist + right.x * lat;
            pos.z = groundPoint.z + fwd.z * forwardDist + right.z * lat;
            pos.y = MapManager_GetGroundHeightAt(pos.x, pos.z) + cfg->grainRadius * (1.0f + 0.3f * u3);
            grainFlags = 1u; // Resting ground bed ready for Shields entrainment

        } else if (cyclone) {
            float baseR = 0.28f;
            float topR = cfg->spreadRadius > 0.5f ? cfg->spreadRadius : 1.40f;
            float height = 3.55f;
            float hn = u1 * u1;
            float coneR = baseR + (topR - baseR) * powf(hn, 1.35f);
            float r = coneR * (0.20f + 0.82f * u2);
            pos.x += cosf(angle) * r;
            pos.z += sinf(angle) * r;
            pos.y += 0.05f + hn * height;
            vel.x = -sinf(angle) * cfg->swirlSpeed * 0.72f;
            vel.z =  cosf(angle) * cfg->swirlSpeed * 0.72f;
            vel.y = cfg->launchSpeed * (0.65f + 0.55f * u3);

        } else {
            switch (cfg->motion) {
            case VFX_GRANULAR_SURGE:
                pos.x += fwd.x * (u2 * 0.8f - 0.3f) + right.x * ((u0 - 0.5f) * cfg->spreadRadius * 2.0f);
                pos.z += fwd.z * (u2 * 0.8f - 0.3f) + right.z * ((u0 - 0.5f) * cfg->spreadRadius * 2.0f);
                pos.y += 0.12f + u1 * 0.95f;
                vel = Vector3Add(Vector3Scale(fwd, cfg->launchSpeed * (0.70f + 0.45f * u3)),
                                 (Vector3){0.0f, 2.2f + 1.8f * u2, 0.0f});
                break;

            case VFX_GRANULAR_VORTEX:
                pos.x += cosf(angle) * (0.35f + radial);
                pos.z += sinf(angle) * (0.35f + radial);
                pos.y += 0.08f + u2 * 0.65f;
                vel.x = -sinf(angle) * cfg->swirlSpeed * 0.8f - cosf(angle) * 0.9f;
                vel.z =  cosf(angle) * cfg->swirlSpeed * 0.8f - sinf(angle) * 0.9f;
                vel.y = cfg->launchSpeed * (0.35f + 0.5f * u3);
                break;

            case VFX_GRANULAR_COLLAPSE:
                pos.x += cosf(angle) * radial * 0.75f;
                pos.z += sinf(angle) * radial * 0.75f;
                pos.y += 1.4f + u2 * 1.6f;
                vel.x = cosf(angle) * cfg->launchSpeed * 0.45f * u1;
                vel.z = sinf(angle) * cfg->launchSpeed * 0.45f * u1;
                vel.y = -2.0f - 2.5f * u3;
                break;

            case VFX_GRANULAR_PILLAR:
                pos.x += cosf(angle) * radial * 0.55f;
                pos.z += sinf(angle) * radial * 0.55f;
                pos.y += 0.35f + u2 * 2.4f;
                vel.x = -sinf(angle) * cfg->swirlSpeed * 0.45f;
                vel.z =  cosf(angle) * cfg->swirlSpeed * 0.45f;
                vel.y = cfg->launchSpeed * (0.25f + 0.35f * u3);
                break;

            default:
                break;
            }
        }

        s_spawnBuf[i] = (GranularGrainState){
            .position   = pos,
            .velocity   = Vector3Add(vel, cfg->inheritedVelocity),
            .radius     = cfg->grainRadius * (0.78f + 0.44f * u3),
            .lifetime   = cfg->lifetime * (0.85f + 0.30f * u2),
            .seed       = u0,
            .contactAO  = sweep ? 0.25f : 0.0f,
            .materialId = grainMat,
            .flags      = grainFlags,
            .owner      = handle
        };
    }

    int spawned = GranularSim_AppendCluster(s_spawnBuf, count, groundPoint, groundNormal);
    if (!spawned) return 0;
    *inst = (VC_GranularInstance){ .handle = handle, .generation = generation, .config = *cfg };
    inst->config.source = groundPoint;
    inst->config.target = target;
    inst->config.grainCount = spawned;
    cfg = &inst->config;

    if (sweep && cfg->chargeDuration > 0.0f) {
        GranularWaveDesc chargeWave = {
            .owner        = handle,
            .kind         = GRANULAR_WAVE_SPIRAL_CONVERGE,
            .origin       = Vector3Add(groundPoint, (Vector3){0.0f, 0.25f, 0.0f}),
            .direction    = {0.0f, 1.0f, 0.0f},
            .radius       = bedR,
            .swirlSpeed   = cfg->swirlSpeed,
            .inwardPull   = 5.2f,
            .liftAccel    = 4.8f,
            .analyticLock = 0.78f,
            .duration     = cfg->chargeDuration + 0.15f,
            .attackTime   = 0.12f,
            .fadeTime     = 0.15f
        };
        if (GranularSim_SpawnWave(&chargeWave) < 0) goto reject;
    } else if (cyclone) {
        GranularWaveDesc funnel = {
            .owner      = handle,
            .kind       = GRANULAR_WAVE_CONICAL_FUNNEL,
            .origin     = groundPoint,
            .direction  = {0.0f, 1.0f, 0.0f},
            .radius     = 0.28f,
            .topRadius  = cfg->spreadRadius > 0.5f ? cfg->spreadRadius : 1.40f,
            .length     = 3.55f,
            .axialSpeed = cfg->launchSpeed,
            .swirlSpeed = cfg->swirlSpeed,
            .duration   = fmaxf(cfg->lifetime - 1.2f, 2.5f),
            .attackTime = 0.15f,
            .fadeTime   = 0.65f,
            .loopTop    = true
        };
        if (GranularSim_SpawnWave(&funnel) < 0) goto reject;
    } else if (cfg->motion == VFX_GRANULAR_VORTEX || cfg->motion == VFX_GRANULAR_PILLAR) {
        bool pillar = cfg->motion == VFX_GRANULAR_PILLAR;
        GranularWaveDesc lift = {
            .owner = handle, .kind = GRANULAR_WAVE_RADIAL_IMPULSE,
            .origin = groundPoint, .radius = cfg->spreadRadius * (pillar ? 2.2f : 1.6f),
            .liftAccel = pillar ? 9.5f : 2.5f, .swirlSpeed = cfg->swirlSpeed,
            .duration = pillar ? 0.75f : 1.8f, .fadeTime = 0.15f
        };
        if (pillar) lift.origin.y += 1.2f;
        if (GranularSim_SpawnWave(&lift) < 0) goto reject;
        if (!pillar && !cfg->localOnly) inst->guide = MotionFields_SpawnStaticVortex(groundPoint, (Vector3){0.0f, 1.0f, 0.0f},
                                       cfg->spreadRadius * 1.6f, cfg->swirlSpeed,
                                       2.5f, 1.8f, 0.1f, 0.4f);
    } else if (!cfg->localOnly && cfg->motion == VFX_GRANULAR_SURGE) {
        Vector3 pts[5];
        for (int k = 0; k < 5; k++) {
            float t = (float)k / 4.0f;
            pts[k] = Vector3Lerp(groundPoint, target, t);
            pts[k].y = MapManager_GetGroundHeightAt(pts[k].x, pts[k].z) + 0.45f * sinf(t * PI);
        }
        MotionPath mp;
        if (MotionPath_Build(&mp, pts, 5)) {
            inst->guide = MotionFields_SpawnMovingGuide(&mp, fmaxf(cfg->launchSpeed, 4.0f),
                                          1.6f, 2.2f, 2.0f, 1.5f, 1.6f);
        }
    }

    if (cfg->dustIntensity > 0.05f && !sweep) {
        Granular_Dust(cfg, fmaxf(1.0f, cfg->spreadRadius * 1.4f), Clamp(cfg->dustIntensity, 0.1f, 1.0f));
    }
    return handle;

reject:
    Granular_Release(inst, generation);
    return 0;
}

int VFX_ComposeGranular(Vector3 pos, VFX_GranularPreset preset)
{
    VFX_GranularConfig cfg = VFX_Granular_FromPreset(preset);
    return VFX_ComposeGranularEx(pos, Vector3Add(pos, cfg.target), &cfg);
}

void VFX_KillGranular(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_GRANULAR_MAX_CASTS; ++i) {
        if (s_granularCasts[i].handle == handle) {
            Granular_Release(&s_granularCasts[i], GranularSim_GetGeneration());
            return;
        }
    }
}

static void VC_Granular_Update(float dt)
{
    dt = Granular_StepTime(dt);
    unsigned int generation = GranularSim_GetGeneration();
    for (int i = 0; i < VC_GRANULAR_MAX_CASTS; ++i) {
        VC_GranularInstance *inst = &s_granularCasts[i];
        if (!inst->handle) continue;
        const VFX_GranularConfig *cfg = &inst->config;
        inst->timer += dt;
        if (inst->generation != generation || inst->timer >= cfg->lifetime * 1.15f) {
            Granular_Release(inst, generation);
            continue;
        }
        bool sweep = cfg->motion == VFX_GRANULAR_SWEEP;
        if (sweep && !inst->burstFired && inst->timer >= cfg->chargeDuration) {
            Vector3 dir = Vector3Subtract(cfg->target, cfg->source);
            dir.y = 0.0f;
            float distXZ = Vector3Length(dir);
            Vector3 fwd = distXZ > 0.05f ? Vector3Scale(dir, 1.0f / distXZ) : (Vector3){1.0f, 0.0f, 0.0f};
            float jetLen = fmaxf(distXZ + 2.5f, 8.5f);

            // Phase 2 (Burst / Chuong Luc): travelling shockfront + helical vortex jet
            GranularWaveDesc jetWave = {
                .owner        = inst->handle,
                .kind         = GRANULAR_WAVE_TRAVELLING_JET,
                .origin       = Vector3Add(cfg->source, (Vector3){0.0f, 0.55f, 0.0f}),
                .direction    = fwd,
                .radius       = cfg->spreadRadius > 0.3f ? cfg->spreadRadius : 1.25f,
                .topRadius    = (cfg->spreadRadius > 0.3f ? cfg->spreadRadius : 1.25f) * 2.1f,
                .length       = jetLen,
                .axialSpeed   = cfg->launchSpeed,
                .waveSpeed    = cfg->waveSpeed > 1.0f ? cfg->waveSpeed : 9.5f,
                .swirlSpeed   = cfg->swirlSpeed,
                .liftAccel    = 9.5f,
                .analyticLock = 0.85f,
                .duration     = 1.65f,
                .attackTime   = 0.06f,
                .fadeTime     = 0.45f
            };
            // Retry if a previous charge is still occupying the last wave slot.
            if (GranularSim_SpawnWave(&jetWave) < 0) continue;
            inst->burstFired = true;

            if (!cfg->localOnly) {
                // Coupled spatial MotionFields MovingGuide along the strike path
                Vector3 pts[5];
                for (int k = 0; k < 5; k++) {
                    float t = (float)k / 4.0f;
                    pts[k] = Vector3Lerp(cfg->source, cfg->target, t);
                    pts[k].y = MapManager_GetGroundHeightAt(pts[k].x, pts[k].z) + 0.65f + 0.55f * sinf(t * PI);
                }
                MotionPath mp;
                if (MotionPath_Build(&mp, pts, 5)) {
                    inst->guide = MotionFields_SpawnMovingGuide(&mp, fmaxf(cfg->launchSpeed, 6.0f),
                                                  2.0f, 2.8f, cfg->swirlSpeed, 2.2f, 1.6f);
                }

            }
            if (cfg->dustIntensity > 0.05f) {
                Granular_Dust(cfg, fmaxf(1.2f, cfg->spreadRadius * 1.3f),
                              Clamp(cfg->dustIntensity, 0.1f, 1.0f));
            }
        }

        if (!sweep && cfg->dustIntensity > 0.05f && inst->timer > 0.15f && inst->timer < 1.85f) {
            inst->dustAcc += dt * 2.4f * cfg->dustIntensity;
            if (inst->dustAcc >= 1.0f) {
                inst->dustAcc -= 1.0f;
                Granular_Dust(cfg, cfg->spreadRadius * 1.1f, Clamp(cfg->dustIntensity * 0.55f, 0.15f, 0.85f));
            }
        }
    }
}

#endif // VC_GRANULAR_INL
