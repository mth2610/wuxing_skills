// Fixed plumes and moving wakes share one swept-volume renderer and handle pool.
#include "core/deform/mesh_deform.h"
#include "core/tuning.h"

#define VFX_VOLUME_TRAIL_MAX 48
#define VOLUME_TRAIL_TAG_BASE 0x564C0000
#define VOLUME_TRAIL_SAMPLE_HZ 60.0f
#define VOLUME_TRAIL_MIN_SAMPLE_HZ 20.0f
#define VOLUME_TRAIL_MAX_WAKE_SPAN 3.0f
#define VOLUME_PLUME_RINGS 40

static const char *const k_volumeTrailNames[VFX_VOLUME_TRAIL_PRESET_COUNT] = {
    [VFX_VOLUME_TRAIL_SMOKE_PLUME] = "Smoke Plume",
    [VFX_VOLUME_TRAIL_STEAM_VENT] = "Steam Vent",
    [VFX_VOLUME_TRAIL_FLAME_JET] = "Flame Jet",
    [VFX_VOLUME_TRAIL_SOOT_WAKE] = "Soot Wake",
    [VFX_VOLUME_TRAIL_FROST_WAKE] = "Frost Wake",
    [VFX_VOLUME_TRAIL_ARCANE_WAKE] = "Arcane Wake",
    [VFX_VOLUME_TRAIL_INCENSE_THREAD] = "Incense Thread",
    [VFX_VOLUME_TRAIL_CINDER_COLUMN] = "Cinder Column",
    [VFX_VOLUME_TRAIL_JADE_VORTEX] = "Jade Vortex",
    [VFX_VOLUME_TRAIL_GROUND_FOG] = "Ground Fog",
    [VFX_VOLUME_TRAIL_EMBER_WAKE] = "Ember Wake",
    [VFX_VOLUME_TRAIL_DUST_SKID] = "Dust Skid",
    [VFX_VOLUME_TRAIL_INK_WAKE] = "Ink Wake",
    [VFX_VOLUME_TRAIL_THUNDER_WAKE] = "Thunder Wake",
    [VFX_VOLUME_TRAIL_VENOM_WAKE] = "Venom Wake",
    [VFX_VOLUME_TRAIL_VENOM_COLUMN] = "Venom Column",
    [VFX_VOLUME_TRAIL_SOLAR_METEOR] = "Solar Meteor Wake",
    [VFX_VOLUME_TRAIL_DRAGON_BREATH] = "Dragon Breath",
    [VFX_VOLUME_TRAIL_FIRE_TORNADO] = "Fire Tornado",
    [VFX_VOLUME_TRAIL_WATER_TORRENT] = "Water Torrent",
    [VFX_VOLUME_TRAIL_SAND_DEVIL] = "Sand Devil",
    [VFX_VOLUME_TRAIL_TAIJI_YIN_YANG] = "Taiji Ink-Qi Wake",
    [VFX_VOLUME_TRAIL_SWORD_QI_WAKE] = "Sword Qi Wake",
};

static const VFX_VolumeTrailConfig k_volumeTrailPresets[VFX_VOLUME_TRAIL_PRESET_COUNT] = {
    // ── Existing 17 Presets (HEAD silky baselines preserved + structural polish) ──
    [VFX_VOLUME_TRAIL_SMOKE_PLUME] = {
        .kind = VFX_VOLUME_SMOKE, .material = VC_MAT_METAL, .fixed = true,
        .tint = {138, 146, 156, 255}, .tailTint = {104, 112, 124, 255},
        .radius = 0.66f, .span = 4.6f, .narrowRadius = 0.17f, .taper = 1.32f,
        .noise = 0.34f, .scroll = 0.48f, .tile = 2.55f, .opacity = 1.38f,
        .churn = 2.8f, .offset = 0.42f, .rise = 1.7f, .sway = 0.90f, .fade = 0.75f,
        .erode = 0.68f, .litStrength = 0.38f, .softFade = 0.35f,
    },
    [VFX_VOLUME_TRAIL_STEAM_VENT] = {
        .kind = VFX_VOLUME_STEAM, .material = VC_MAT_ICE, .fixed = true,
        .tint = {163, 181, 193, 255}, .tailTint = {138, 160, 176, 255},
        .radius = 0.75f, .span = 2.85f, .narrowRadius = 0.43f, .taper = 0.90f,
        .noise = 0.28f, .scroll = 0.72f, .tile = 2.05f, .opacity = 1.12f,
        .churn = 1.75f, .offset = 0.25f, .rise = 3.8f, .sway = 0.55f, .fade = 0.42f,
        .puffs = 0.27f, .puffRate = 0.9f, .tailFade = 0.57f,
        .erode = 0.80f, .litStrength = 0.36f, .softFade = 0.38f,
    },
    [VFX_VOLUME_TRAIL_FLAME_JET] = {
        .kind = VFX_VOLUME_FIRE, .material = VC_MAT_FIRE, .fixed = true,
        .tint = {255, 118, 32, 255}, .tailTint = {184, 34, 12, 255},
        .profileShape = VFX_VOLUME_PROFILE_JET,
        .radius = 0.40f, .span = 3.65f, .narrowRadius = 0.24f, .taper = 1.30f,
        .noise = 0.42f, .scroll = 1.65f, .tile = 1.55f, .opacity = 0.92f, .emission = 0.95f,
        .churn = 2.5f, .offset = 0.30f, .rise = 6.4f, .sway = 0.32f, .fade = 0.23f,
        .headFade = 0.04f, .erode = 0.78f, .softFade = 0.20f, .blackbody = 0.75f,
        .coreWidth = 0.44f, .coreWhiten = 0.46f, .coreAlpha = 0.72f, .coreScroll = 1.55f,
    },
    [VFX_VOLUME_TRAIL_SOOT_WAKE] = {
        .kind = VFX_VOLUME_SMOKE, .material = VC_MAT_VOID,
        .tint = {102, 84, 72, 255}, .tailTint = {68, 56, 52, 255},
        .radius = 0.56f, .span = 0.98f, .narrowRadius = 0.28f, .taper = 1.10f,
        .noise = 0.37f, .scroll = 0.40f, .tile = 2.15f, .opacity = 1.0f,
        .churn = 3.4f, .offset = 0.38f, .rise = 1.1f, .sway = 0.68f, .fade = 0.76f,
        .erode = 0.86f, .litStrength = 0.40f, .softFade = 0.24f,
    },
    [VFX_VOLUME_TRAIL_FROST_WAKE] = {
        .kind = VFX_VOLUME_STEAM, .material = VC_MAT_ICE,
        .tint = {99, 161, 191, 255}, .tailTint = {72, 134, 174, 255},
        .radius = 0.40f, .span = 0.67f, .narrowRadius = 0.19f, .taper = 0.77f,
        .noise = 0.21f, .scroll = 0.62f, .tile = 2.28f, .opacity = 0.95f,
        .churn = 1.75f, .offset = 0.15f, .rise = -0.72f, .sway = 0.23f, .fade = 0.46f,
        .erode = 0.80f, .litStrength = 0.35f, .softFade = 0.22f, .fresnelSpec = 0.35f,
    },
    [VFX_VOLUME_TRAIL_ARCANE_WAKE] = {
        .kind = VFX_VOLUME_ENERGY, .material = VC_MAT_LIGHTNING,
        .tint = {92, 208, 255, 255}, .tailTint = {42, 112, 232, 255},
        .radius = 0.36f, .span = 0.89f, .narrowRadius = 0.10f, .taper = 1.8f,
        .noise = 0.24f, .scroll = 1.12f, .tile = 1.7f, .opacity = 1.0f, .emission = 1.0f,
        .churn = 1.6f, .offset = 0.26f, .sway = 0.30f, .helix = 0.23f, .fade = 0.24f,
        .erode = 0.72f, .softFade = 0.14f, .shimmer = 0.08f,
        .coreWidth = 0.44f, .coreWhiten = 0.55f, .coreAlpha = 0.78f, .coreScroll = 1.50f,
    },
    [VFX_VOLUME_TRAIL_INCENSE_THREAD] = {
        .kind = VFX_VOLUME_SMOKE, .material = VC_MAT_METAL, .fixed = true,
        .tint = {124, 133, 146, 255}, .tailTint = {98, 108, 124, 255},
        .radius = 0.27f, .span = 3.9f, .narrowRadius = 0.19f, .taper = 1.72f,
        .noise = 0.20f, .scroll = 0.24f, .tile = 2.60f, .opacity = 1.82f,
        .churn = 1.50f, .offset = 0.17f, .rise = 0.72f, .sway = 1.40f, .fade = 1.20f,
        .bend = 2.2f, .tailFade = 0.61f,
        .erode = 0.78f, .litStrength = 0.36f, .softFade = 0.20f,
    },
    [VFX_VOLUME_TRAIL_CINDER_COLUMN] = {
        .kind = VFX_VOLUME_FIRE, .material = VC_MAT_FIRE, .fixed = true,
        .tint = {236, 84, 23, 255}, .tailTint = {140, 34, 14, 255},
        .radius = 0.62f, .span = 3.1f, .narrowRadius = 0.39f, .taper = 0.82f,
        .noise = 0.31f, .scroll = 0.88f, .tile = 1.85f, .opacity = 1.30f, .emission = 0.74f,
        .churn = 2.60f, .offset = 0.29f, .rise = 2.55f, .sway = 0.48f, .fade = 0.57f,
        .puffs = 0.65f, .puffRate = 1.35f, .tailFade = 0.58f,
        .erode = 0.86f, .softFade = 0.34f, .blackbody = 0.65f,
        .coreWidth = 0.50f, .coreWhiten = 0.45f, .coreAlpha = 0.68f, .coreScroll = 1.40f,
    },
    [VFX_VOLUME_TRAIL_JADE_VORTEX] = {
        .kind = VFX_VOLUME_ENERGY, .material = VC_MAT_WOOD, .fixed = true,
        .tint = {35, 234, 131, 255}, .tailTint = {16, 152, 92, 255},
        .profileShape = VFX_VOLUME_PROFILE_COLUMN,
        .radius = 0.36f, .span = 4.5f, .narrowRadius = 0.34f, .taper = 1.15f,
        .noise = 0.18f, .scroll = 0.64f, .tile = 2.25f, .opacity = 1.05f, .emission = 1.05f,
        .churn = 1.12f, .offset = 0.15f, .rise = 1.95f, .sway = 1.85f, .helix = 0.12f, .fade = 0.58f,
        .turns = 1.56f, .tailFade = 0.64f,
        .erode = 0.74f, .softFade = 0.32f, .shimmer = 0.06f,
        .twistSpeed = 1.65f, .flutes = 3, .fluteAmp = 0.18f, .fluteTwist = 2.2f,
        .coreWidth = 0.48f, .coreWhiten = 0.52f, .coreAlpha = 0.76f, .coreScroll = 1.45f,
    },
    [VFX_VOLUME_TRAIL_GROUND_FOG] = {
        .kind = VFX_VOLUME_STEAM, .material = VC_MAT_ICE, .fixed = true,
        .tint = {147, 178, 190, 255}, .tailTint = {118, 146, 162, 255},
        .radius = 0.86f, .span = 4.85f, .narrowRadius = 0.48f, .taper = 0.78f,
        .noise = 0.20f, .scroll = 0.32f, .tile = 2.45f, .opacity = 1.15f,
        .churn = 1.37f, .offset = 0.22f, .rise = 0.78f, .sway = 0.35f, .fade = 1.15f,
        .aspect = 0.40f, .bend = 0.68f, .tailFade = 0.45f,
        .erode = 0.82f, .litStrength = 0.40f, .softFade = 0.50f,
    },
    [VFX_VOLUME_TRAIL_EMBER_WAKE] = {
        .kind = VFX_VOLUME_FIRE, .material = VC_MAT_FIRE,
        .tint = {255, 102, 29, 255}, .tailTint = {164, 34, 14, 255},
        .radius = 0.40f, .span = 0.91f, .narrowRadius = 0.28f, .taper = 0.88f,
        .noise = 0.28f, .scroll = 0.94f, .tile = 1.70f, .opacity = 1.18f, .emission = 0.87f,
        .churn = 2.2f, .offset = 0.28f, .rise = 0.95f, .sway = 0.55f, .fade = 0.42f,
        .puffs = 0.63f, .puffRate = 1.8f, .tailFade = 0.55f,
        .erode = 0.84f, .softFade = 0.20f, .blackbody = 0.70f,
        .coreWidth = 0.46f, .coreWhiten = 0.52f, .coreAlpha = 0.72f, .coreScroll = 1.45f,
    },
    [VFX_VOLUME_TRAIL_DUST_SKID] = {
        .kind = VFX_VOLUME_SMOKE, .material = VC_MAT_EARTH,
        .tint = {184, 142, 90, 255}, .tailTint = {134, 100, 62, 255},
        .radius = 0.72f, .span = 0.87f, .narrowRadius = 0.47f, .taper = 0.64f,
        .noise = 0.25f, .scroll = 0.31f, .tile = 2.15f, .opacity = 1.48f,
        .churn = 2.32f, .offset = 0.26f, .rise = -0.38f, .sway = 0.45f, .fade = 0.69f,
        .aspect = 0.53f, .puffs = 0.45f, .puffRate = 0.28f, .tailFade = 0.60f,
        .erode = 0.68f, .litStrength = 0.42f, .softFade = 0.35f,
    },
    [VFX_VOLUME_TRAIL_INK_WAKE] = {
        .kind = VFX_VOLUME_INK, .material = VC_MAT_VOID,
        .tint = {79, 62, 115, 255}, .tailTint = {36, 28, 56, 255},
        .radius = 0.62f, .span = 0.98f, .narrowRadius = 0.36f, .taper = 0.88f,
        .noise = 0.35f, .scroll = 0.23f, .tile = 2.70f, .opacity = 1.53f,
        .churn = 2.8f, .offset = 0.35f, .rise = -1.3f, .sway = 1.10f, .fade = 1.0f,
        .aspect = 1.32f, .puffs = 0.42f, .puffRate = 0.23f, .tailFade = 0.61f,
        .erode = 0.88f, .litStrength = 0.38f, .softFade = 0.24f,
    },
    [VFX_VOLUME_TRAIL_THUNDER_WAKE] = {
        .kind = VFX_VOLUME_ENERGY, .material = VC_MAT_LIGHTNING,
        .tint = {160, 79, 255, 255}, .tailTint = {86, 36, 212, 255},
        .radius = 0.27f, .span = 0.55f, .narrowRadius = 0.32f, .taper = 0.77f,
        .noise = 0.17f, .scroll = 1.80f, .tile = 0.93f, .opacity = 1.3f, .emission = 1.23f,
        .churn = 1.4f, .offset = 0.21f, .rise = 0.22f, .sway = 0.38f, .helix = 0.33f, .fade = 0.18f,
        .aspect = 0.67f, .puffs = 0.65f, .puffRate = 2.1f, .tailFade = 0.49f,
        .erode = 0.68f, .softFade = 0.12f, .shimmer = 0.22f,
        .flutes = 3, .fluteAmp = 0.16f, .fluteTwist = 2.5f,
        .coreWidth = 0.38f, .coreWhiten = 0.72f, .coreAlpha = 0.88f, .coreScroll = 1.70f,
    },
    [VFX_VOLUME_TRAIL_VENOM_WAKE] = {
        .kind = VFX_VOLUME_INK, .material = VC_MAT_POISON,
        .tint = {38, 152, 64, 255}, .tailTint = {16, 68, 30, 255},
        .radius = 0.32f, .span = 0.72f, .narrowRadius = 0.16f, .taper = 0.92f,
        .noise = 0.26f, .scroll = 0.72f, .tile = 2.10f, .opacity = 1.65f, .emission = 0.95f,
        .churn = 2.1f, .offset = 0.22f, .rise = 0.12f, .sway = 0.48f, .helix = 0.18f, .fade = 0.38f,
        .aspect = 0.85f, .puffs = 0.36f, .puffRate = 0.85f, .tailFade = 0.55f,
        .erode = 0.68f, .litStrength = 0.55f, .softFade = 0.20f, .blackbody = 0.85f,
        .rimHalo = 1.65f,
        .coreWidth = 1.18f, .coreWhiten = 0.32f, .coreAlpha = 0.42f, .coreScroll = 1.35f,
    },
    [VFX_VOLUME_TRAIL_VENOM_COLUMN] = {
        .kind = VFX_VOLUME_SMOKE, .material = VC_MAT_POISON, .fixed = true,
        .tint = {24, 108, 44, 255}, .tailTint = {14, 58, 28, 255},
        .radius = 0.72f, .span = 3.80f, .narrowRadius = 0.28f, .taper = 1.18f,
        .noise = 0.34f, .scroll = 0.56f, .tile = 2.35f, .opacity = 1.48f,
        .churn = 2.75f, .offset = 0.36f, .rise = 2.45f, .sway = 0.82f, .fade = 0.68f,
        .puffs = 0.54f, .puffRate = 1.15f, .bend = 0.45f, .turns = 0.68f, .tailFade = 0.58f,
        .erode = 0.88f, .litStrength = 0.42f, .softFade = 0.38f,
    },
    [VFX_VOLUME_TRAIL_SOLAR_METEOR] = {
        .kind = VFX_VOLUME_FIRE, .material = VC_MAT_FIRE,
        .tint = {236, 74, 24, 255}, .tailTint = {138, 26, 12, 255},
        .radius = 0.28f, .span = 0.72f, .narrowRadius = 0.14f, .taper = 0.85f,
        .noise = 0.26f, .scroll = 1.95f, .tile = 1.45f, .opacity = 1.32f, .emission = 1.15f,
        .churn = 2.45f, .offset = 0.22f, .rise = 0.00f, .sway = 0.28f, .helix = 0.22f, .fade = 0.28f,
        .aspect = 0.90f, .puffs = 0.42f, .puffRate = 2.15f, .tailFade = 0.52f,
        .erode = 0.80f, .softFade = 0.18f, .blackbody = 0.85f,
        .coreWidth = 0.44f, .coreWhiten = 0.68f, .coreAlpha = 0.85f, .coreScroll = 1.65f,
    },
    // ── 6 Distinct Signature Archetypes (silhouette + shell + motion + material) ──
    [VFX_VOLUME_TRAIL_DRAGON_BREATH] = {
        // Wide expanding dual-shell roaring cone: golden-white core inside fiery orange-red sheath
        .kind = VFX_VOLUME_FIRE, .material = VC_MAT_FIRE, .fixed = true,
        .tint = {255, 112, 28, 255}, .tailTint = {158, 24, 10, 255},
        .profileShape = VFX_VOLUME_PROFILE_JET,
        .radius = 0.78f, .span = 5.60f, .narrowRadius = 0.16f, .taper = 1.15f,
        .noise = 0.40f, .scroll = 2.10f, .tile = 1.50f, .opacity = 1.02f, .emission = 1.08f,
        .churn = 3.00f, .offset = 0.34f, .rise = 7.60f, .sway = 0.42f, .fade = 0.35f,
        .puffs = 0.46f, .puffRate = 1.95f, .tailFade = 0.56f,
        .headFade = 0.03f, .erode = 0.78f, .softFade = 0.28f, .blackbody = 0.88f,
        .coreWidth = 0.38f, .coreWhiten = 0.52f, .coreAlpha = 0.80f, .coreScroll = 1.75f,
    },
    [VFX_VOLUME_TRAIL_FIRE_TORNADO] = {
        // Upright spinning fluted conical funnel + fast inner flame eye
        .kind = VFX_VOLUME_FIRE, .material = VC_MAT_FIRE, .fixed = true,
        .tint = {255, 108, 26, 255}, .tailTint = {148, 24, 10, 255},
        .profileShape = VFX_VOLUME_PROFILE_COLUMN,
        .radius = 0.74f, .span = 5.20f, .narrowRadius = 0.14f, .taper = 1.42f,
        .noise = 0.28f, .scroll = 1.45f, .tile = 1.85f, .opacity = 1.05f, .emission = 1.02f,
        .churn = 2.20f, .offset = 0.24f, .rise = 4.60f, .sway = 0.40f, .helix = 0.20f, .fade = 0.62f,
        .puffs = 0.28f, .puffRate = 1.50f, .turns = 1.05f, .tailFade = 0.52f,
        .headFade = 0.05f, .erode = 0.78f, .softFade = 0.42f, .blackbody = 0.82f,
        .twistSpeed = 2.35f, .flutes = 4, .fluteAmp = 0.24f, .fluteTwist = 2.8f,
        .coreWidth = 0.42f, .coreWhiten = 0.48f, .coreAlpha = 0.76f, .coreScroll = 1.55f,
    },
    [VFX_VOLUME_TRAIL_WATER_TORRENT] = {
        // Braided specular liquid jet + outer translucent spray/mist sheath
        .kind = VFX_VOLUME_STEAM, .material = VC_MAT_WATER, .fixed = true,
        .tint = {98, 198, 242, 255}, .tailTint = {42, 128, 208, 255},
        .profileShape = VFX_VOLUME_PROFILE_JET,
        .radius = 0.44f, .span = 4.80f, .narrowRadius = 0.22f, .taper = 1.18f,
        .noise = 0.22f, .scroll = 2.25f, .tile = 1.55f, .opacity = 1.42f,
        .churn = 1.95f, .offset = 0.20f, .rise = 7.40f, .sway = 0.28f, .helix = 0.14f, .fade = 0.36f,
        .puffs = 0.26f, .puffRate = 1.85f, .tailFade = 0.62f,
        .headFade = 0.03f, .erode = 0.62f, .litStrength = 0.52f, .softFade = 0.28f,
        .twistSpeed = 1.40f, .flutes = 3, .fluteAmp = 0.22f, .fluteTwist = 3.2f,
        .fresnelSpec = 1.45f,
        .coreWidth = 1.24f, .coreWhiten = 0.52f, .coreAlpha = 0.38f, .coreScroll = 1.35f,
    },
    [VFX_VOLUME_TRAIL_SAND_DEVIL] = {
        // Upright spinning desert cyclone funnel + wide outer swirling dust skirt
        .kind = VFX_VOLUME_SMOKE, .material = VC_MAT_EARTH, .fixed = true,
        .tint = {206, 162, 108, 255}, .tailTint = {148, 112, 74, 255},
        .profileShape = VFX_VOLUME_PROFILE_COLUMN,
        .radius = 0.86f, .span = 4.60f, .narrowRadius = 0.16f, .taper = 1.35f,
        .noise = 0.28f, .scroll = 1.05f, .tile = 2.10f, .opacity = 1.52f,
        .churn = 2.40f, .offset = 0.26f, .rise = 3.20f, .sway = 0.48f, .helix = 0.18f, .fade = 0.75f,
        .puffs = 0.34f, .puffRate = 1.10f, .turns = 0.75f, .tailFade = 0.54f,
        .headFade = 0.05f, .erode = 0.68f, .litStrength = 0.44f, .softFade = 0.45f,
        .twistSpeed = 1.85f, .flutes = 3, .fluteAmp = 0.20f, .fluteTwist = 2.2f,
        .coreWidth = 1.28f, .coreWhiten = 0.14f, .coreAlpha = 0.46f, .coreScroll = 0.72f,
    },
    [VFX_VOLUME_TRAIL_TAIJI_YIN_YANG] = {
        // Inverted Sumi-e dark ink core + luminous pale-gold calligraphic qi rim & outer veil
        .kind = VFX_VOLUME_INK, .material = VC_MAT_TAIJI,
        .tint = {44, 48, 64, 255}, .tailTint = {18, 20, 32, 255},
        .radius = 0.44f, .span = 0.95f, .narrowRadius = 0.18f, .taper = 1.15f,
        .noise = 0.28f, .scroll = 0.62f, .tile = 2.15f, .opacity = 1.62f, .emission = 0.88f,
        .churn = 2.25f, .offset = 0.26f, .rise = 0.18f, .sway = 0.56f, .helix = 0.20f, .fade = 0.48f,
        .aspect = 0.92f, .puffs = 0.34f, .puffRate = 0.85f, .tailFade = 0.56f,
        .headFade = 0.03f, .erode = 0.86f, .litStrength = 0.55f, .softFade = 0.24f,
        .rimHalo = 1.85f,
        .coreWidth = 1.22f, .coreWhiten = 0.74f, .coreAlpha = 0.40f, .coreScroll = 1.35f,
    },
    [VFX_VOLUME_TRAIL_SWORD_QI_WAKE] = {
        // Razor-thin curved crescent blade ribbon + incandescent inner cutting edge
        .kind = VFX_VOLUME_ENERGY, .material = VC_MAT_METAL,
        .tint = {244, 236, 196, 255}, .tailTint = {138, 178, 224, 255},
        .radius = 0.44f, .span = 0.68f, .narrowRadius = 0.08f, .taper = 1.65f,
        .noise = 0.10f, .scroll = 1.85f, .tile = 1.35f, .opacity = 1.28f, .emission = 1.35f,
        .churn = 0.85f, .offset = 0.10f, .rise = 0.0f, .sway = 0.12f, .helix = 0.06f, .fade = 0.20f,
        .aspect = 0.13f, .tailFade = 0.52f,
        .headFade = 0.02f, .erode = 0.42f, .softFade = 0.12f, .shimmer = 0.08f,
        .crescentArch = 0.48f,
        .coreWidth = 0.42f, .coreWhiten = 0.85f, .coreAlpha = 0.90f, .coreScroll = 1.55f,
    },
};

typedef struct {
    int handle;
    int trailId;
    bool legacy;
    bool stopping;
    float fadeLeft;
    float emissionScale;
    float seedPhase;
    double elapsed;
    double flowDistance;
    float releaseTravel;
    float puffPhase;
    Vector3 origin;
    Vector3 axis;
    Vector3 side;
    Vector3 cross;
    VFX_VolumeTrailConfig profile;
    TrailLayer layers[2];
    Texture2D sheet;
    PMTubeConfig tube;
    TrailVolumeOptics optics;
    TrailVolumeWake wake;
    MeshDeformField churn;
} VC_VolumeTrail;

static VC_VolumeTrail s_volumeTrails[VFX_VOLUME_TRAIL_MAX];
static unsigned int s_volumeTrailSerial;

static const VFX_SurfaceId k_volumeTrailSurface[VFX_VOLUME_KIND_COUNT] = {
    [VFX_VOLUME_SMOKE]  = VFX_SURFACE_VOLUME_SMOKE,
    [VFX_VOLUME_FIRE]   = VFX_SURFACE_VOLUME_FIRE,
    [VFX_VOLUME_STEAM]  = VFX_SURFACE_VOLUME_STEAM,
    [VFX_VOLUME_ENERGY] = VFX_SURFACE_VOLUME_ENERGY,
    [VFX_VOLUME_INK]    = VFX_SURFACE_VOLUME_INK,
};

typedef struct {
    float noise, scroll, alpha, tile;
} VC_VolumeTrailTuning;

static VC_VolumeTrailTuning s_plumeTuning = {1.0f, 1.0f, 1.0f, 3.0f};
static VC_VolumeTrailTuning s_wakeTuning = {1.0f, 1.0f, 1.0f, 3.0f};
static float s_plumeFreeze, s_plumeRise = 1.85f, s_plumeInstability = 1.0f;
static float s_wakeRadius = 1.0f, s_wakeSwirlAmp = 0.22f, s_wakeSwirlSpeed = 2.5f;
static float s_wakeKind = -1.0f, s_wakeMaterial = -1.0f;

static void VolumeTrail_EnsureTuning(void)
{
    static bool registered;
    if (registered) return;
    registered = true;

    Tuning_RegisterFloat("smokecolumn_noise", &s_plumeTuning.noise, 1.0f);
    Tuning_RegisterFloat("smokecolumn_scroll", &s_plumeTuning.scroll, 1.0f);
    Tuning_RegisterFloat("smokecolumn_alpha", &s_plumeTuning.alpha, 1.0f);
    Tuning_RegisterFloat("smokecolumn_tile", &s_plumeTuning.tile, 3.0f);
    Tuning_RegisterFloat("smokecolumn_freeze", &s_plumeFreeze, 0.0f);
    Tuning_RegisterFloat("smokecolumn_risespeed", &s_plumeRise, 1.85f);
    Tuning_RegisterFloat("smokecolumn_instability", &s_plumeInstability, 1.0f);

    Tuning_RegisterFloat("volumetrail_noise", &s_wakeTuning.noise, 1.0f);
    Tuning_RegisterFloat("volumetrail_scroll", &s_wakeTuning.scroll, 1.0f);
    Tuning_RegisterFloat("volumetrail_alpha", &s_wakeTuning.alpha, 1.0f);
    Tuning_RegisterFloat("volumetrail_tile", &s_wakeTuning.tile, 3.0f);
    Tuning_RegisterFloat("volumetrail_radius", &s_wakeRadius, 1.0f);
    Tuning_RegisterFloat("volumetrail_swirl_amp", &s_wakeSwirlAmp, 0.22f);
    Tuning_RegisterFloat("volumetrail_swirl_speed", &s_wakeSwirlSpeed, 2.5f);
    Tuning_RegisterFloat("volumetrail_kind", &s_wakeKind, -1.0f);
    Tuning_RegisterFloat("volumetrail_mat", &s_wakeMaterial, -1.0f);

    Tuning_RegisterFloat("smoketrail2_noise", &s_wakeTuning.noise, 1.0f);
    Tuning_RegisterFloat("smoketrail2_scroll", &s_wakeTuning.scroll, 1.0f);
    Tuning_RegisterFloat("smoketrail2_alpha", &s_wakeTuning.alpha, 1.0f);
    Tuning_RegisterFloat("smoketrail2_tile", &s_wakeTuning.tile, 3.0f);
    Tuning_RegisterFloat("smoketrail2_radius", &s_wakeRadius, 1.0f);
    Tuning_RegisterFloat("smoketrail2_swirl_amp", &s_wakeSwirlAmp, 0.22f);
    Tuning_RegisterFloat("smoketrail2_swirl_speed", &s_wakeSwirlSpeed, 2.5f);
    Tuning_RegisterFloat("smoketrail2_kind", &s_wakeKind, -1.0f);
    Tuning_RegisterFloat("smoketrail2_mat", &s_wakeMaterial, -1.0f);
}

static VFX_VolumeKind VolumeTrail_SafeKind(VFX_VolumeKind kind)
{
    return (unsigned)kind < VFX_VOLUME_KIND_COUNT ? kind : VFX_VOLUME_SMOKE;
}

static bool VolumeTrail_KindEmits(VFX_VolumeKind kind)
{
    return kind == VFX_VOLUME_FIRE || kind == VFX_VOLUME_ENERGY;
}

static bool VolumeTrail_ProfileEmits(const VFX_VolumeTrailConfig *profile, VFX_VolumeKind kind)
{
    if (VolumeTrail_KindEmits(kind)) return true;
    return profile && profile->emission > 0.01f;
}

static VFX_VolumeKind VolumeTrail_Kind(const VC_VolumeTrail *trail)
{
    if (trail->legacy && !trail->profile.fixed &&
        s_wakeKind >= 0.0f && s_wakeKind < VFX_VOLUME_KIND_COUNT)
        return (VFX_VolumeKind)(int)s_wakeKind;
    return trail->profile.kind;
}

static TrailEntity *VolumeTrail_GetEntity(const VC_VolumeTrail *trail)
{
    if (!trail->handle) return NULL;
    TrailEntity *entity = GetTrail(trail->trailId);
    int owner = VOLUME_TRAIL_TAG_BASE | (trail->handle & 0xFF);
    return entity && entity->active && entity->ownerTag == owner ? entity : NULL;
}

static void VolumeTrail_BuildAxisBasis(VC_VolumeTrail *trail, Vector3 axis)
{
    float axisMax = fmaxf(fabsf(axis.x), fmaxf(fabsf(axis.y), fabsf(axis.z)));
    trail->axis = trail->profile.fixed && axisMax > 1e-8f ?
        Vector3Normalize(Vector3Scale(axis, 1.0f / axisMax)) : (Vector3){0, 1, 0};
    Vector3 basis = fabsf(trail->axis.x) < 0.8f ? (Vector3){1, 0, 0} : (Vector3){0, 0, 1};
    trail->side = Vector3Normalize(Vector3Reject(basis, trail->axis));
    trail->cross = Vector3CrossProduct(trail->side, trail->axis);
}

static void VolumeTrail_ApplySurface(VC_VolumeTrail *trail, TrailEntity *entity)
{
    const VFX_VolumeTrailConfig *profile = &trail->profile;
    VFX_VolumeKind kind = VolumeTrail_Kind(trail);
    bool emits = trail->legacy ? VolumeTrail_KindEmits(kind) : VolumeTrail_ProfileEmits(profile, kind);
    const VC_VolumeTrailTuning *tuning = profile->fixed ? &s_plumeTuning : &s_wakeTuning;
    VFX_SurfaceId surfaceId = k_volumeTrailSurface[kind];
    if (trail->legacy && profile->fixed && kind == VFX_VOLUME_ENERGY)
        surfaceId = VFX_SURFACE_ENERGY_TUBE;
    const VFX_SurfaceProfile *surface = VFX_SurfaceRegistry_Get(surfaceId);
    trail->sheet = surface ? surface->body : (Texture2D){0};

    Color tailTint = {0};
    bool presetPalette = !trail->legacy && profile->material == VC_MAT_COUNT;
    if (presetPalette && profile->tint.a)
    {
        entity->tint = profile->tint;
        tailTint = profile->tailTint;
    }
    else
    {
        int materialId = presetPalette ? k_volumeTrailPresets[profile->preset].material : profile->material;
        const VFX_ElementMaterial *material = VFX_Material((VC_MaterialId)materialId);
        entity->tint = emits && !(trail->legacy && profile->fixed) ? material->glow : material->body;
        tailTint = material->body;
    }

    if (!trail->legacy)
    {
        float emitScale = (trail->emissionScale >= 0.0f) ? trail->emissionScale : 1.0f;
        float effEmission = emits ? (profile->emission * emitScale) : 0.0f;
        float rimScatter = (kind == VFX_VOLUME_STEAM) ? 0.85f
                         : (kind == VFX_VOLUME_SMOKE ? 0.55f : 0.30f);
        float flowRatio2 = (kind == VFX_VOLUME_ENERGY) ? 1.85f
                         : (kind == VFX_VOLUME_FIRE ? 1.48f : 1.63f);
        float depthPow = (kind == VFX_VOLUME_ENERGY) ? 1.85f
                       : (kind == VFX_VOLUME_FIRE ? 1.95f : 2.20f);
        trail->optics = (TrailVolumeOptics){
            .density = profile->opacity,
            .emission = effEmission,
            .blackbody = profile->blackbody,
            .erodeStrength = profile->erode,
            .erodeBand = (kind == VFX_VOLUME_ENERGY) ? 0.34f : 0.42f,
            .depthPow = depthPow,
            .rimScatter = rimScatter,
            .shimmerAmp = profile->shimmer,
            .flowRatio2 = flowRatio2,
            .softFadeDist = profile->softFade,
            .litStrength = profile->litStrength,
            .scrollSpeed = profile->scroll,
            .twistSpeed = profile->twistSpeed,
            .fresnelSpec = profile->fresnelSpec,
            .rimHalo = profile->rimHalo,
            .tailTint = tailTint,
        };
        entity->volumeOptics = &trail->optics;
    }
    entity->blendMode = emits ? BLEND_ALPHA_PREMULTIPLY : BLEND_ALPHA;
    entity->tubeNoiseAmp = profile->noise;
    entity->uvMetresPerTile = profile->tile;
    entity->uvScrollSpeed = profile->scroll;

    float opacity = trail->legacy ? profile->opacity : 1.0f;
    if (trail->legacy)
    {
        static const float noise[] = {0.34f, 0.30f, 0.22f, 0.34f, 0.34f};
        static const float scroll[] = {0.55f, 0.95f, 0.40f, 0.85f, 0.35f};
        float gain = profile->fixed && kind == VFX_VOLUME_ENERGY ? 1.32f : 1.0f;
        entity->tubeNoiseAmp = noise[kind] * tuning->noise * gain;
        entity->uvScrollSpeed = scroll[kind] * tuning->scroll * (gain > 1.0f ? 1.88f : 1.0f);
        entity->uvMetresPerTile = fmaxf(0.05f, tuning->tile);
        opacity *= tuning->alpha;
    }

    if (trail->stopping)
    {
        float remaining = Clamp(trail->fadeLeft / fmaxf(profile->fade, 1e-4f), 0.0f, 1.0f);
        opacity *= remaining * remaining * (3.0f - 2.0f * remaining);
        // Avoid exact 0.0f which TrailRibbon_LayerAlpha maps to default 1.0f.
        if (opacity < 1e-4f) opacity = 1e-4f;
    }

    bool plasmaWake = kind == VFX_VOLUME_ENERGY && !profile->fixed;
    trail->layers[0] = (TrailLayer){
        .alphaMul = opacity * (trail->legacy ? (plasmaWake ? 0.80f : 0.85f) : 1.0f),
        .widthMul = 1.0f, .scrollMul = 1.0f, .texture = &trail->sheet,
    };
    if (trail->legacy)
    {
        trail->layers[1] = (TrailLayer){
            .alphaMul = opacity * (plasmaWake ? 0.35f : 0.55f),
            .widthMul = plasmaWake ? 0.80f : 0.72f, .scrollMul = plasmaWake ? 1.40f : 1.85f,
            .whiten = plasmaWake ? 0.05f : 0.22f, .texture = &trail->sheet,
        };
        entity->layerCount = 2;
    }
    else if (profile->coreWidth > 0.01f)
    {
        float cAlpha = profile->coreAlpha > 0.01f ? profile->coreAlpha : 0.75f;
        float cScroll = profile->coreScroll > 0.01f ? profile->coreScroll : 1.45f;
        trail->layers[1] = (TrailLayer){
            .alphaMul = opacity * cAlpha,
            .widthMul = profile->coreWidth,
            .scrollMul = cScroll,
            .whiten = Clamp(profile->coreWhiten, 0.0f, 1.0f),
            .texture = &trail->sheet,
        };
        entity->layerCount = 2;
    }
    else
    {
        entity->layerCount = 1;
    }
}

static void VolumeTrail_BuildShape(VC_VolumeTrail *trail)
{
    const VFX_VolumeTrailConfig *profile = &trail->profile;
    bool plasma = profile->kind == VFX_VOLUME_ENERGY;
    float swirlSpeed = trail->legacy ? s_wakeSwirlSpeed : 2.5f;
    PMTubeConfig tube = PMTube_DefaultConfig();
    tube.useTransportFrame = true;
    tube.anchorAtTail = !profile->fixed;
    tube.radiusTailFrac = profile->narrowRadius;
    tube.radiusPow = profile->taper;
    tube.sectionAspect = profile->aspect;
    tube.puffAmplitude = profile->puffs;
    tube.puffCycles = profile->fixed ? 2.6f : 3.1f;
    tube.puffPhase = trail->puffPhase;
    tube.fadeInEnd = profile->headFade > 0.0f ? profile->headFade : (profile->fixed ? 0.10f : 0.03f);
    tube.fadeOutStart = profile->tailFade;
    tube.sectionFlutes = profile->flutes;
    tube.fluteAmp = profile->fluteAmp;
    tube.fluteTwist = profile->fluteTwist;
    tube.crescentArch = profile->crescentArch;

    switch ((VFX_VolumeProfile)profile->profileShape)
    {
        case VFX_VOLUME_PROFILE_COMET:
            // Graceful wake taper (no blunt tadpole head)
            tube.radiusPeakT = 0.28f;
            tube.radiusEndFrac = 0.05f;
            tube.pinchEnd = true;
            break;
        case VFX_VOLUME_PROFILE_JET:
            // Natural expanding roaring stream (narrow nozzle -> wide billowing flow, no football pinch)
            tube.radiusPeakT = 0.0f;
            tube.radiusEndFrac = 0.0f;
            tube.pinchEnd = false;
            break;
        case VFX_VOLUME_PROFILE_COLUMN:
            // Conical funnel/column with late soft top-rim close (tEnv > 0.88)
            tube.radiusPeakT = 0.0f;
            tube.radiusEndFrac = 0.14f;
            tube.pinchEnd = true;
            break;
        case VFX_VOLUME_PROFILE_PLUME:
        default:
            tube.radiusPeakT = 0.0f;
            tube.radiusEndFrac = 0.0f;
            tube.pinchEnd = false;
            break;
    }

    tube.centerlineAmp = profile->fixed ? 0.0f : profile->radius * profile->sway;
    tube.noiseWavelength = profile->fixed ? 0.0f : 5.0f;
    tube.noiseOffsetScrollMul = profile->fixed ? 1.0f : 0.0f;
    tube.wobbleAmplitude = trail->legacy && !profile->fixed ? 0.12f : 0.0f;
    tube.wobbleFrequency = plasma ? 1.4f : 1.2f;
    tube.wobbleSpeed = swirlSpeed * (plasma ? 1.0f : 0.7f);
    tube.deform1Amp = profile->helix;
    tube.deform1FreqT = plasma ? 6.0f : 7.0f;
    tube.deform1FreqPhi = 1.0f;
    tube.deform1Speed = swirlSpeed * (plasma ? 1.3f : 1.0f);
    tube.deform2Amp = profile->helix * 0.40f;
    tube.deform2FreqT = plasma ? 12.0f : 14.0f;
    tube.deform2FreqPhi = 2.0f;
    tube.deform2Speed = -1.4f * swirlSpeed;

    MeshDeform_Clear(&trail->churn);
    trail->churn.amplitude = 1.0f;
    trail->churn.timeScale = plasma ? 1.15f : 0.75f;
    trail->churn.latticeAround = 3;
    trail->churn.latticeAlong = 3;
    MeshDeform_AddLayer(&trail->churn, (MeshDeformLayer){
        .kind = MESH_DEFORM_NOISE_CHANNEL, .direction = MESH_DEFORM_DIR_NORMAL_SCALE,
        .tiling = {1.0f, 1.0f}, .amplitude = profile->churn, .speed = 1.0f,
        .timeOffset = trail->seedPhase * 17.3f,
        .latticeMul = 1.0f, .latticeAroundMul = 1.0f, .env = UV_ENV_HEAD_WELD,
        .envStart = 0.0f, .envEnd = 0.22f,
    });
    MeshDeform_AddLayer(&trail->churn, (MeshDeformLayer){
        .kind = MESH_DEFORM_NOISE_CHANNEL, .direction = MESH_DEFORM_DIR_NORMAL_OFFSET,
        .tiling = {1.0f, profile->fixed ? 1.5f : 1.9f},
        .amplitude = profile->offset, .speed = profile->fixed ? 1.4f : 1.7f,
        .timeOffset = 11.0f + trail->seedPhase * 29.1f,
        .latticeMul = profile->fixed ? 2.0f : 3.0f,
        .latticeAroundMul = profile->fixed ? 1.0f : 2.0f,
        .env = UV_ENV_HEAD_WELD_SQ, .envStart = 0.0f, .envEnd = 0.35f,
    });
    tube.noiseField = &trail->churn;
    trail->tube = tube;
}

static bool VolumeTrail_FiniteVector(Vector3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static float VolumeTrail_WakeSampleHz(float memory)
{
    float span = Clamp(memory, 0.05f, VOLUME_TRAIL_MAX_WAKE_SPAN);
    if (span <= 1.0f) return VOLUME_TRAIL_SAMPLE_HZ;
    return Clamp((float)(TRAIL_HISTORY_COUNT - 1) / span,
                 VOLUME_TRAIL_MIN_SAMPLE_HZ, VOLUME_TRAIL_SAMPLE_HZ);
}

static int VolumeTrail_WakeNodes(float memory)
{
    float span = Clamp(memory, 0.05f, VOLUME_TRAIL_MAX_WAKE_SPAN);
    float hz = VolumeTrail_WakeSampleHz(span);
    float nodes = floorf(span * hz) + 1.0f;
    return (int)Clamp(nodes, 4.0f, (float)TRAIL_HISTORY_COUNT);
}

static void VolumeTrail_ApplyWakeMotion(VC_VolumeTrail *trail)
{
    const VFX_VolumeTrailConfig *profile = &trail->profile;
    trail->wake.memory = Clamp(profile->span, 0.05f, VOLUME_TRAIL_MAX_WAKE_SPAN);
    trail->wake.lift = profile->rise;
    if (trail->legacy)
    {
        VFX_VolumeKind kind = VolumeTrail_Kind(trail);
        trail->wake.lift = kind == VFX_VOLUME_ENERGY ? 0.0f : (kind == VFX_VOLUME_FIRE ? 1.4f : 0.75f);
        trail->wake.hasCustomDrift = false;
    }
    else if (Vector3LengthSqr(profile->drift) > 1e-8f)
    {
        trail->wake.drift = profile->drift;
        trail->wake.hasCustomDrift = true;
    }
    else if (!trail->wake.hasCustomDrift)
    {
        trail->wake.drift = (Vector3){0.0f, profile->rise, 0.0f};
    }
}

static float VolumeTrail_HashSeed(unsigned int seed)
{
    unsigned int h = seed * 2654435761u;
    h ^= h >> 16;
    h *= 2246822519u;
    h ^= h >> 13;
    return (float)(h & 0xFFFFu) / 65536.0f;
}

static int VolumeTrail_Spawn(VFX_VolumeTrailConfig profile, Vector3 origin, Vector3 axis,
                             const Matrix *followTransform, bool legacy)
{
    if (!isfinite(profile.radius) || profile.radius < 1e-4f ||
        !isfinite(profile.span) || profile.span < 1e-4f)
        return -1;
    if (profile.fixed)
    {
        if (!VolumeTrail_FiniteVector(origin) || !VolumeTrail_FiniteVector(axis)) return -1;
    }
    else
    {
        if (!followTransform) return -1;
        origin = (Vector3){followTransform->m12, followTransform->m13, followTransform->m14};
        if (!VolumeTrail_FiniteVector(origin)) return -1;
    }

    int slot = 0;
    while (slot < VFX_VOLUME_TRAIL_MAX && VolumeTrail_GetEntity(&s_volumeTrails[slot])) slot++;
    if (slot == VFX_VOLUME_TRAIL_MAX) return -1;

    s_volumeTrailSerial = s_volumeTrailSerial % 0x7FFFFFu + 1u;
    unsigned int seed = profile.seed ? profile.seed : (s_volumeTrailSerial * 1103515245u + (unsigned)slot);
    float seedPhase = VolumeTrail_HashSeed(seed);

    VC_VolumeTrail *trail = &s_volumeTrails[slot];
    *trail = (VC_VolumeTrail){
        .legacy = legacy,
        .profile = profile,
        .origin = origin,
        .emissionScale = 1.0f,
        .seedPhase = seedPhase,
        .puffPhase = seedPhase,
    };
    VolumeTrail_BuildAxisBasis(trail, axis);
    VolumeTrail_BuildShape(trail);

    TrailConfig config = {0};
    config.type = TRAIL_TYPE_FOLLOWER;
    config.pos = origin;
    config.life = 1.0e6f;
    config.thick = profile.radius;
    config.tint = WHITE;
    config.widthEnvelope = TRAIL_WIDTH_ENVELOPE_UNIFORM;
    config.shape = TRAIL_SHAPE_TUBE;
    config.tubeShapeConfig = &trail->tube;
    config.tubeRadialSegs = 16;
    config.tubeMaxRings = profile.fixed ? VOLUME_PLUME_RINGS : VolumeTrail_WakeNodes(profile.span);
    config.tubeGeomSegs = profile.fixed ? (legacy ? VOLUME_PLUME_RINGS : 32) : 24;
    config.tubeVolumeShading = true;
    config.layers = trail->layers;
    config.layerCount = (legacy || profile.coreWidth > 0.01f) ? 2 : 1;
    config.useCustomBlendMode = true;
    config.minVertexDistance = profile.fixed ? 0.0f : 0.005f;
    config.sampleHz = profile.fixed ? VOLUME_TRAIL_SAMPLE_HZ : VolumeTrail_WakeSampleHz(profile.span);
    config.idleSpeed = profile.fixed ? 0.0f : 0.10f;
    config.teleportSpeed = profile.fixed ? 0.0f : 45.0f;
    config.trailLength = (float)config.tubeMaxRings;
    config.disableInnerCore = true;
    config.ownerTag = VOLUME_TRAIL_TAG_BASE | slot;
    config.priority = profile.priority;

    trail->trailId = SpawnTrailEntity(config);
    if (trail->trailId < 0) return -1;
    trail->handle = (int)((s_volumeTrailSerial << 8) | (unsigned)slot);

    TrailEntity *entity = GetTrail(trail->trailId);
    VolumeTrail_ApplySurface(trail, entity);
    if (profile.fixed)
    {
        Vector3 tip = Vector3Add(origin, Vector3Scale(trail->axis, profile.span));
        Trail_SetStaticPath(trail->trailId, origin, tip, config.tubeMaxRings);
    }
    else
    {
        Trail_AttachToTransform(trail->trailId, followTransform, (Vector3){0});
        VolumeTrail_ApplyWakeMotion(trail);
        entity->volumeWake = &trail->wake;
        entity->prevAttachPos = origin;
        entity->hasPrevAttach = true;
    }
    return trail->handle;
}

const char *VFX_VolumeTrailPreset_Name(VFX_VolumeTrailPreset preset)
{
    return (unsigned)preset < VFX_VOLUME_TRAIL_PRESET_COUNT ?
        k_volumeTrailNames[preset] : "Unknown";
}

void VFX_VolumeTrail_ApplyPreset(VFX_VolumeTrailConfig *cfg, VFX_VolumeTrailPreset preset)
{
    if (!cfg || (unsigned)preset >= VFX_VOLUME_TRAIL_PRESET_COUNT) return;
    *cfg = k_volumeTrailPresets[preset];
    cfg->preset = (int)preset;
    cfg->material = VC_MAT_COUNT;
    if (cfg->aspect == 0.0f) cfg->aspect = 1.0f;
    if (cfg->emission == 0.0f && VolumeTrail_KindEmits(cfg->kind)) cfg->emission = 1.0f;
    if (cfg->tailFade == 0.0f) cfg->tailFade = 0.72f;
    if (cfg->headFade == 0.0f) cfg->headFade = cfg->fixed ? 0.08f : 0.03f;
    if (cfg->erode == 0.0f) cfg->erode = 0.80f;
}

VFX_VolumeTrailConfig VFX_VolumeTrail_DefaultConfig(void)
{
    VFX_VolumeTrailConfig config;
    VFX_VolumeTrail_ApplyPreset(&config, VFX_VOLUME_TRAIL_SMOKE_PLUME);
    return config;
}

int VFX_VolumeTrail_GetParams(VFX_VolumeTrailConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    static const char *const palettes[] = {
        [VC_MAT_FIRE] = "Fire", [VC_MAT_ICE] = "Ice", [VC_MAT_WATER] = "Water",
        [VC_MAT_LIGHTNING] = "Lightning", [VC_MAT_EARTH] = "Earth", [VC_MAT_WOOD] = "Wood",
        [VC_MAT_METAL] = "Metal", [VC_MAT_TAIJI] = "Taiji", [VC_MAT_HOLY] = "Holy",
        [VC_MAT_VOID] = "Void", [VC_MAT_POISON] = "Poison", [VC_MAT_QI] = "Qi",
        [VC_MAT_COUNT] = "Preset Tint",
    };
    static const char *const profiles[] = {
        [VFX_VOLUME_PROFILE_PLUME] = "Plume",
        [VFX_VOLUME_PROFILE_COMET] = "Comet",
        [VFX_VOLUME_PROFILE_JET] = "Jet",
        [VFX_VOLUME_PROFILE_COLUMN] = "Column",
    };
    int count = 0;
#define VOLUME_ENUM(label, groupName, field, names, length)                       \
    do { if (count < max) out[count++] = (VFX_ParamDef){                          \
        .name = label, .group = groupName, .type = VFX_PARAM_ENUM,                \
        .valPtr = &cfg->field, .maxInt = (length) - 1, .enumNames = names,         \
        .enumCount = length}; } while (0)
#define VOLUME_FLOAT(label, groupName, field, lo, hi, step)                       \
    do { if (count < max) out[count++] = (VFX_ParamDef){                          \
        .name = label, .group = groupName, .type = VFX_PARAM_FLOAT,               \
        .valPtr = &cfg->field, .minFloat = lo, .maxFloat = hi,                     \
        .stepFloat = step}; } while (0)

    VOLUME_ENUM("Preset", "Volume Trail", preset, k_volumeTrailNames, VFX_VOLUME_TRAIL_PRESET_COUNT);
    VOLUME_ENUM("Profile", "Shape", profileShape, profiles, VFX_VOLUME_PROFILE_COUNT);
    VOLUME_FLOAT("Radius (m)", "Shape", radius, 0.05f, 2.0f, 0.01f);
    if (cfg->fixed)
        VOLUME_FLOAT("Reach (m)", "Shape", span, 0.5f, 9.0f, 0.05f);
    else
        VOLUME_FLOAT("Wake Memory (s)", "Shape", span, 0.12f, VOLUME_TRAIL_MAX_WAKE_SPAN, 0.02f);
    VOLUME_FLOAT("Density", "Optics", opacity, 0.0f, 2.5f, 0.02f);
    VOLUME_ENUM("Palette", "Optics", material, palettes, VC_MAT_COUNT + 1);
    VOLUME_FLOAT("Emission", "Optics", emission, 0.0f, 2.5f, 0.025f);
    VOLUME_FLOAT("Lighting", "Optics", litStrength, 0.0f, 1.0f, 0.02f);
    VOLUME_FLOAT("Blackbody", "Optics", blackbody, 0.0f, 1.0f, 0.02f);
    VOLUME_FLOAT("Edge Erosion", "Optics", erode, 0.0f, 1.0f, 0.02f);
    VOLUME_FLOAT("Soft Depth (m)", "Optics", softFade, 0.0f, 1.2f, 0.02f);
    VOLUME_FLOAT("Shimmer", "Optics", shimmer, 0.0f, 0.30f, 0.01f);
    VOLUME_FLOAT("Source Width", "Shape", narrowRadius, 0.06f, 1.0f, 0.01f);
    VOLUME_FLOAT("Taper", "Shape", taper, 0.45f, 2.6f, 0.025f);
    VOLUME_FLOAT("Section Aspect", "Shape", aspect, 0.32f, 1.6f, 0.02f);
    VOLUME_FLOAT("Sway", "Motion", sway, 0.0f, 2.4f, 0.025f);
    if (cfg->fixed)
    {
        VOLUME_FLOAT("Flow Speed (m/s)", "Motion", rise, 0.15f, 10.0f, 0.05f);
        VOLUME_FLOAT("Bend", "Motion", bend, -3.0f, 3.0f, 0.05f);
        VOLUME_FLOAT("Vortex Turns", "Motion", turns, 0.0f, 2.5f, 0.025f);
    }
    else
        VOLUME_FLOAT("Lift (m/s)", "Motion", rise, -2.5f, 2.5f, 0.025f);
    VOLUME_FLOAT("Surface Noise", "Flow", noise, 0.0f, 0.65f, 0.01f);
    VOLUME_FLOAT("Flow Scroll", "Flow", scroll, -1.0f, 2.5f, 0.025f);
    VOLUME_FLOAT("Tile Size (m)", "Flow", tile, 0.45f, 5.0f, 0.05f);
    VOLUME_FLOAT("Churn", "Flow", churn, 0.0f, 4.5f, 0.025f);
    VOLUME_FLOAT("Edge Offset (m)", "Flow", offset, 0.0f, 0.65f, 0.01f);
    VOLUME_FLOAT("Surface Twist", "Flow", helix, 0.0f, 0.38f, 0.01f);
    VOLUME_FLOAT("Puff Size", "Flow", puffs, 0.0f, 0.85f, 0.025f);
    VOLUME_FLOAT("Puff Rate (Hz)", "Flow", puffRate, 0.0f, 2.75f, 0.025f);
    VOLUME_FLOAT("Head Fade", "Lifetime", headFade, 0.01f, 0.35f, 0.01f);
    VOLUME_FLOAT("Tail Fade Start", "Lifetime", tailFade, 0.30f, 0.94f, 0.01f);
    VOLUME_FLOAT("Release (s)", "Lifetime", fade, 0.08f, 1.6f, 0.01f);

#undef VOLUME_ENUM
#undef VOLUME_FLOAT
    return count;
}

static bool VolumeTrail_Validate(VFX_VolumeTrailConfig *cfg)
{
    if ((unsigned)cfg->kind >= VFX_VOLUME_KIND_COUNT) return false;
    if ((unsigned)cfg->profileShape >= VFX_VOLUME_PROFILE_COUNT) return false;
    VFX_ParamDef params[48];
    int count = VFX_VolumeTrail_GetParams(cfg, params, 48);
    for (int i = 0; i < count; i++)
    {
        if (params[i].type == VFX_PARAM_FLOAT)
        {
            float *value = params[i].valPtr;
            if (!isfinite(*value)) return false;
            *value = Clamp(*value, params[i].minFloat, params[i].maxFloat);
        }
        else
        {
            int *value = params[i].valPtr;
            if (*value < params[i].minInt || *value > params[i].maxInt) return false;
        }
    }
    if (!VolumeTrail_FiniteVector(cfg->drift)) return false;
    return true;
}

int VFX_VolumeTrail_SpawnEx(const VFX_VolumeTrailConfig *config, Vector3 origin,
                           Vector3 axis, const Matrix *followTransform)
{
    if (!config) return -1;
    VFX_VolumeTrailConfig profile = *config;
    if (!VolumeTrail_Validate(&profile)) return -1;
    return VolumeTrail_Spawn(profile, origin, axis, followTransform, false);
}

int VFX_VolumeTrail_Spawn(VFX_VolumeTrailPreset preset, Vector3 origin,
                         Vector3 axis, const Matrix *followTransform, float scale)
{
    if ((unsigned)preset >= VFX_VOLUME_TRAIL_PRESET_COUNT || !isfinite(scale) || scale <= 0.0f)
        return -1;
    VFX_VolumeTrailConfig profile;
    VFX_VolumeTrail_ApplyPreset(&profile, preset);
    profile.radius *= scale;
    profile.offset *= scale;
    if (profile.softFade > 0.0f) profile.softFade *= scale;
    if (profile.fixed)
    {
        profile.span *= scale;
        profile.rise *= Clamp(scale, 0.5f, 2.0f);
    }
    if (!isfinite(profile.span) || !isfinite(profile.radius) || !isfinite(profile.offset))
        return -1;
    return VolumeTrail_Spawn(profile, origin, axis, followTransform, false);
}

int VFX_ComposeVolumeTrail(const Matrix *followTransform, VC_MaterialId mat,
                           float radius, float lifetime, VFX_VolumeKind kind, bool funnel)
{
    VolumeTrail_EnsureTuning();
    VFX_VolumeKind requestedKind = VolumeTrail_SafeKind(kind);
    VC_MaterialId requestedMat = mat;
    kind = requestedKind;
    if (s_wakeKind >= 0.0f && s_wakeKind < VFX_VOLUME_KIND_COUNT)
    {
        VFX_VolumeKind forced = (VFX_VolumeKind)(int)s_wakeKind;
        if (forced != requestedKind)
            TraceLog(LOG_WARNING,
                     "VOLUME TRAIL: tuning.cfg volumetrail_kind overrides requested kind %d -> %d",
                     (int)requestedKind, (int)forced);
        kind = forced;
    }
    if (s_wakeMaterial >= 0.0f && s_wakeMaterial < VC_MAT_COUNT)
    {
        VC_MaterialId forcedMat = (VC_MaterialId)(int)s_wakeMaterial;
        if (forcedMat != requestedMat)
            TraceLog(LOG_WARNING,
                     "VOLUME TRAIL: tuning.cfg volumetrail_mat overrides requested mat %d -> %d",
                     (int)requestedMat, (int)forcedMat);
        mat = forcedMat;
    }
    bool plasma = kind == VFX_VOLUME_ENERGY;
    VFX_VolumeTrailConfig profile = {
        .kind = kind, .material = mat, .opacity = 1.0f,
        .radius = (radius > 0.01f ? radius : 0.22f) * s_wakeRadius,
        .span = lifetime > 0.05f ? lifetime : 0.50f,
        .narrowRadius = plasma ? (funnel ? 0.14f : 0.40f) : (funnel ? 0.22f : 0.70f),
        .taper = plasma ? (funnel ? 1.65f : 1.25f) : (funnel ? 1.40f : 1.15f),
        .churn = plasma ? 1.8f : 4.2f, .offset = plasma ? 0.70f : 1.30f,
        .sway = plasma ? 0.85f : 1.6f, .helix = s_wakeSwirlAmp * (plasma ? 1.10f : 1.0f),
        .fade = 0.35f,
    };
    return VolumeTrail_Spawn(profile, (Vector3){0}, (Vector3){0}, followTransform, true);
}

int VFX_ComposeVolumeTrailEx(const Matrix *followTransform, VC_MaterialId mat,
                            float radius, float lifetime, VFX_VolumeKind kind,
                            const VFX_TrailSurface *surface)
{
    (void)surface;
    return VFX_ComposeVolumeTrail(followTransform, mat, radius, lifetime, kind, true);
}

int VFX_ComposeSmokeColumn(Vector3 pos, VC_MaterialId mat, float radius,
                           float height, VFX_ColumnKind kind, bool funnel)
{
    VolumeTrail_EnsureTuning();
    VFX_VolumeTrailConfig profile = {
        .kind = VolumeTrail_SafeKind((VFX_VolumeKind)kind), .material = mat,
        .fixed = true, .radius = radius > 0.01f ? radius : 0.35f,
        .span = height > 0.5f ? height : 5.0f, .opacity = 1.0f,
        .narrowRadius = funnel ? 0.20f : 0.55f, .taper = funnel ? 1.35f : 1.4f,
        .churn = 2.8f, .offset = 0.38f, .sway = 0.65f, .fade = 0.6f,
    };
    return VolumeTrail_Spawn(profile, pos, (Vector3){0, 1, 0}, NULL, true);
}

int VFX_ComposeSmokeTrail(const Matrix *followTransform, VC_MaterialId mat,
                          float radius, float lifetime, VFX_ColumnKind kind, bool funnel)
{
    return VFX_ComposeVolumeTrail(followTransform, mat, radius, lifetime, (VFX_VolumeKind)kind, funnel);
}

static VC_VolumeTrail *VolumeTrail_Find(int handle)
{
    int slot = handle & 0xFF;
    if (handle <= 0 || slot >= VFX_VOLUME_TRAIL_MAX) return NULL;
    VC_VolumeTrail *trail = &s_volumeTrails[slot];
    return trail->handle == handle ? trail : NULL;
}

bool VFX_VolumeTrail_IsActive(int handle)
{
    const VC_VolumeTrail *trail = VolumeTrail_Find(handle);
    return trail && VolumeTrail_GetEntity(trail) != NULL;
}

bool VFX_VolumeTrail_UpdateConfig(int handle, const VFX_VolumeTrailConfig *config)
{
    VC_VolumeTrail *trail = VolumeTrail_Find(handle);
    if (!trail || !config || trail->legacy || trail->stopping || config->fixed != trail->profile.fixed)
        return false;
    TrailEntity *entity = VolumeTrail_GetEntity(trail);
    if (!entity) return false;
    VFX_VolumeTrailConfig profile = *config;
    if (!VolumeTrail_Validate(&profile)) return false;

    trail->profile = profile;
    VolumeTrail_BuildShape(trail);
    VolumeTrail_ApplySurface(trail, entity);
    entity->thickness = profile.radius;
    if (!profile.fixed)
    {
        VolumeTrail_ApplyWakeMotion(trail);
        int maxNodes = VolumeTrail_WakeNodes(profile.span);
        entity->sampleHz = VolumeTrail_WakeSampleHz(profile.span);
        entity->tubeMaxRings = maxNodes;
        entity->trailLength = (float)maxNodes;
        if (entity->historyCount > maxNodes) entity->historyCount = maxNodes;
    }
    return true;
}

void VFX_VolumeTrail_SetOriginAxis(int handle, Vector3 origin, Vector3 axis)
{
    VC_VolumeTrail *trail = VolumeTrail_Find(handle);
    if (!trail || !trail->profile.fixed || trail->stopping) return;
    if (!VolumeTrail_FiniteVector(origin) || !VolumeTrail_FiniteVector(axis)) return;
    if (!VolumeTrail_GetEntity(trail)) return;
    trail->origin = origin;
    VolumeTrail_BuildAxisBasis(trail, axis);
}

void VFX_VolumeTrail_SetDrift(int handle, Vector3 worldDrift)
{
    VC_VolumeTrail *trail = VolumeTrail_Find(handle);
    if (!trail || trail->profile.fixed || !VolumeTrail_FiniteVector(worldDrift)) return;
    if (!VolumeTrail_GetEntity(trail)) return;
    trail->profile.drift = worldDrift;
    trail->wake.drift = worldDrift;
    trail->wake.lift = worldDrift.y;
    trail->wake.hasCustomDrift = true;
}

void VFX_VolumeTrail_SetEmissionScale(int handle, float scale)
{
    VC_VolumeTrail *trail = VolumeTrail_Find(handle);
    if (!trail || !isfinite(scale)) return;
    TrailEntity *entity = VolumeTrail_GetEntity(trail);
    if (!entity) return;
    trail->emissionScale = Clamp(scale, 0.0f, 4.0f);
    VolumeTrail_ApplySurface(trail, entity);
}

void VFX_VolumeTrail_Stop(int handle)
{
    VC_VolumeTrail *trail = VolumeTrail_Find(handle);
    if (!trail || trail->stopping) return;
    TrailEntity *entity = VolumeTrail_GetEntity(trail);
    if (!entity) return;
    entity->attachedTransform = NULL;
    entity->frozen = true;
    trail->stopping = true;
    trail->fadeLeft = trail->profile.fade;
}

void VFX_KillVolumeTrail(int handle)
{
    VC_VolumeTrail *trail = VolumeTrail_Find(handle);
    if (!trail) return;
    if (VolumeTrail_GetEntity(trail)) KillTrail(trail->trailId);
    trail->handle = 0;
}

void VFX_SmokeColumn_Stop(int handle)
{
    VFX_VolumeTrail_Stop(handle);
}

void VFX_SmokeTrail_Stop(int handle)
{
    VFX_VolumeTrail_Stop(handle);
}

static float VolumeTrail_Smooth(float start, float end, float x)
{
    float u = Clamp((x - start) / (end - start), 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

static void VolumeTrail_UpdatePlume(const VC_VolumeTrail *trail, TrailEntity *entity)
{
    const VFX_VolumeTrailConfig *profile = &trail->profile;
    float sway = profile->radius * profile->sway * (trail->legacy ? s_plumeInstability : 1.0f);
    float travel = trail->releaseTravel;
    double phaseOffset = trail->flowDistance / profile->span;
    float primaryPhase = (float)remainder(phaseOffset / 0.90 + trail->seedPhase, 4.0);
    float plumePhase = (float)remainder(phaseOffset / 0.55 + trail->seedPhase * 0.7, 1.0);
    float orbitPhase = (float)remainder(phaseOffset * profile->turns + trail->seedPhase, 1.0);
    float draft = 0.55f + 0.15f * sinf((float)remainder(trail->elapsed * 0.30 + trail->seedPhase * 6.2831853, 2.0 * PI));
    Vector3 alongDraft = Vector3Add(Vector3Scale(trail->side, cosf(draft)),
                                    Vector3Scale(trail->cross, sinf(draft)));
    Vector3 acrossDraft = Vector3Add(Vector3Scale(trail->side, -sinf(draft)),
                                     Vector3Scale(trail->cross, cosf(draft)));

    float distance = 0.0f;
    Vector3 prev = trail->origin;
    for (int i = 0; i < entity->historyCount; i++)
    {
        float u = (float)i / (float)(entity->historyCount - 1);
        float convected = u + travel / profile->span;
        float envelope = VolumeTrail_Smooth(0.18f, 0.65f, convected);
        float phase = (convected / 0.90f - primaryPhase) * (2.0f * PI);
        float along = sway * envelope * (sinf(phase) + 0.22f * sinf(2.0f * phase + 0.4f));
        float across = sway * (0.28f * envelope * sinf(0.75f * phase + 1.2f) +
                               0.54f * VolumeTrail_Smooth(0.65f, 0.96f, convected) *
                                   sinf((convected / 0.55f - plumePhase) * 2.0f * PI));
        along += profile->radius * profile->bend * convected * convected;
        if (profile->turns > 0.0f)
        {
            float angle = (convected * profile->turns - orbitPhase) * 2.0f * PI;
            float orbit = sway * VolumeTrail_Smooth(0.06f, 0.48f, convected);
            along = orbit * cosf(angle) + 0.18f * along;
            across = orbit * sinf(angle) + 0.18f * across;
        }
        Vector3 node = Vector3Add(trail->origin, Vector3Scale(trail->axis, u * profile->span + travel));
        node = Vector3Add(node, Vector3Add(Vector3Scale(alongDraft, along),
                                           Vector3Scale(acrossDraft, across)));
        if (i > 0) distance += Vector3Distance(node, prev);
        entity->history[i] = node;
        entity->nodeHome[i] = node;
        entity->nodeUV[i] = distance;
        prev = node;
    }
    entity->laidDist = distance;
    entity->position = prev;
}

static void VC_VolumeTrail_Update(float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    for (int i = 0; i < VFX_VOLUME_TRAIL_MAX; i++)
    {
        VC_VolumeTrail *trail = &s_volumeTrails[i];
        TrailEntity *entity = VolumeTrail_GetEntity(trail);
        if (!entity)
        {
            trail->handle = 0;
            continue;
        }
        if (trail->stopping)
        {
            trail->fadeLeft -= dt;
            if (trail->fadeLeft <= 0.0f)
            {
                VFX_KillVolumeTrail(trail->handle);
                continue;
            }
        }

        trail->elapsed += dt;
        if (trail->profile.puffs > 0.0f)
        {
            trail->puffPhase = fmodf(trail->puffPhase + dt * trail->profile.puffRate, 1.0f);
            trail->tube.puffPhase = trail->puffPhase;
        }
        if (trail->legacy || trail->stopping) VolumeTrail_ApplySurface(trail, entity);
        if (trail->profile.fixed)
        {
            entity->tubeDeformFrozen = trail->legacy && s_plumeFreeze > 0.5f;
            if (!entity->tubeDeformFrozen)
            {
                float rise = trail->legacy ? s_plumeRise : trail->profile.rise;
                trail->flowDistance += (double)rise * dt;
                if (trail->stopping) trail->releaseTravel += rise * dt;
                VolumeTrail_UpdatePlume(trail, entity);
            }
        }
        else if (trail->legacy)
            VolumeTrail_ApplyWakeMotion(trail);
    }
}

// TrailSystem draws both source modes. This hook marks the managed composition.
static void VC_VolumeTrail_Draw3D(Camera3D cam)
{
    (void)cam;
}
