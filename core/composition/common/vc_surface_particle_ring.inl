// Generalized 3D Particle Ring (upgraded from ground-only SurfaceParticleRing).
// Supports 15 distinct texture/shader vocabularies, arbitrary 3D orientations
// (ground, elevated horizontal, vertical perpendicular to ground, tilted 45 deg,
// twin cross planes, custom normal/pitch/yaw), partial arcs, conical flare,
// tangential swirl, organic lobe breakup, and secondary grit/spark accents.
// Legacy VFX_ComposeSurfaceParticleRing / VFX_ComposeGroundDustRing remain intact.
#include "core/vfx_surface_registry.h"
#include <stdlib.h>
#include <string.h>

#ifndef PI
#define PI 3.1415926535f
#endif

// Reused from fire/flame_volume.inl (included later in visual_composer.c).
static Texture2D FVol_RampLUT(VC_MaterialId matId);
static Texture2D FVol_GetProceduralNoise(void);

#define PARTICLE_RING_MIN_PARTICLES 22
#define PARTICLE_RING_MAX_PARTICLES 40
#define PARTICLE_RING_ACCENT_MAX    24
#define PARTICLE_RING_ANIM_RATES    4

typedef enum {
    RING_KIND_SMOKE_EOO = 0, // Mode 3: Niagara EOO smoke + normal map (ALPHA)
    RING_KIND_PLASMA,        // Mode 0: pre-lit plasma flipbook (PREMULTIPLIED + unlit)
    RING_KIND_FIRE_EOO,      // Mode 4: Niagara EOO fire + normal + rampLUT (PREMULTIPLIED)
    RING_KIND_FIRE_VOLUME,   // Mode 1: packed ray-marched Taichi volume + motion + rampLUT
    RING_KIND_SHADER_DUST,   // Mode 7: procedural zero-texture organic powder cloud (ALPHA)
    RING_KIND_SHADER_FIRE,   // Mode 5/6: procedural flame tongue/puff + noise + rampLUT
    RING_KIND_SPARK          // ElementSparkSprite velocity-stretched streaks (PREMULTIPLIED)
} ParticleRingKind;

typedef struct {
    const char      *name;
    VFX_SurfaceId    surfaceId;
    ParticleRingKind kind;
    Color            baseTint;
    Color            shadowTint;
    float            elemMix;
    float            defaultAlpha01;
    float            radiusScale;
    float            lifeMin;
    float            lifeMax;
    float            heatGain;
    float            smokeGain;
    float            emissiveBoost;
    float            facingAspect;
    bool             autoVelAlign;
    bool             isDirectional;
} ParticleRingVariantSpec;

static const ParticleRingVariantSpec s_particleRingSpecs[VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT] = {
    [VFX_SURFACE_PARTICLE_RING_VARIANT_DUST] = {
        .name = "DUST PUFF", .surfaceId = VFX_SURFACE_SMOKE_PUFF_LIGHT_NIAGARA,
        .kind = RING_KIND_SMOKE_EOO,
        .baseTint = {232, 222, 204, 255}, .shadowTint = {92, 82, 72, 255},
        .elemMix = 0.18f, .defaultAlpha01 = 0.60f, .radiusScale = 1.00f,
        .lifeMin = 0.72f, .lifeMax = 1.08f, .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_PUFF_DARK] = {
        .name = "DARK SMOKE PUFF", .surfaceId = VFX_SURFACE_SMOKE_PUFF_DARK_NIAGARA,
        .kind = RING_KIND_SMOKE_EOO,
        .baseTint = {104, 98, 94, 255}, .shadowTint = {28, 25, 24, 255},
        .elemMix = 0.10f, .defaultAlpha01 = 0.66f, .radiusScale = 1.06f,
        .lifeMin = 0.78f, .lifeMax = 1.18f, .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_WISP] = {
        .name = "SMOKE WISP", .surfaceId = VFX_SURFACE_SMOKE_WISPY_NIAGARA,
        .kind = RING_KIND_SMOKE_EOO,
        .baseTint = {222, 226, 234, 255}, .shadowTint = {96, 104, 118, 255},
        .elemMix = 0.22f, .defaultAlpha01 = 0.56f, .radiusScale = 1.18f,
        .lifeMin = 0.74f, .lifeMax = 1.16f, .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_ENERGY_WISP] = {
        .name = "ENERGY WISP", .surfaceId = VFX_SURFACE_PLASMA_WISPS_NIAGARA,
        .kind = RING_KIND_PLASMA,
        .baseTint = {180, 224, 255, 255}, .shadowTint = {42, 96, 196, 255},
        .elemMix = 0.80f, .defaultAlpha01 = 0.90f, .radiusScale = 1.00f,
        .lifeMin = 0.52f, .lifeMax = 0.85f, .emissiveBoost = 1.75f, .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_PUFF_DENSE] = {
        .name = "DENSE SMOKE PUFF", .surfaceId = VFX_SURFACE_SMOKE_PUFF_DENSE,
        .kind = RING_KIND_SMOKE_EOO,
        .baseTint = {184, 176, 166, 255}, .shadowTint = {56, 52, 48, 255},
        .elemMix = 0.14f, .defaultAlpha01 = 0.68f, .radiusScale = 1.08f,
        .lifeMin = 0.82f, .lifeMax = 1.24f, .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_PLASMA_VORTEX] = {
        .name = "PLASMA VORTEX", .surfaceId = VFX_SURFACE_PLASMA_WISPS_VORTEX,
        .kind = RING_KIND_PLASMA,
        .baseTint = {172, 220, 255, 255}, .shadowTint = {36, 86, 190, 255},
        .elemMix = 0.84f, .defaultAlpha01 = 0.94f, .radiusScale = 1.06f,
        .lifeMin = 0.56f, .lifeMax = 0.90f, .emissiveBoost = 1.80f, .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_ROIL] = {
        .name = "SMOKE ROIL", .surfaceId = VFX_SURFACE_SMOKE_ROIL_NIAGARA,
        .kind = RING_KIND_SMOKE_EOO,
        .baseTint = {218, 220, 226, 255}, .shadowTint = {72, 74, 82, 255},
        .elemMix = 0.18f, .defaultAlpha01 = 0.66f, .radiusScale = 1.12f,
        .lifeMin = 0.84f, .lifeMax = 1.28f, .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_ROIL] = {
        .name = "FIRE ROIL", .surfaceId = VFX_SURFACE_FIRE_ROIL_NIAGARA,
        .kind = RING_KIND_FIRE_EOO,
        .baseTint = {255, 255, 255, 255}, .shadowTint = {46, 28, 22, 255},
        .elemMix = 0.0f, .defaultAlpha01 = 0.92f, .radiusScale = 1.06f,
        .lifeMin = 0.58f, .lifeMax = 0.92f, .heatGain = 1.55f, .emissiveBoost = 1.65f,
        .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_FIREBALL] = {
        .name = "FIREBALL", .surfaceId = VFX_SURFACE_FIREBALL_NIAGARA,
        .kind = RING_KIND_FIRE_EOO,
        .baseTint = {255, 255, 255, 255}, .shadowTint = {42, 24, 20, 255},
        .elemMix = 0.0f, .defaultAlpha01 = 0.94f, .radiusScale = 1.10f,
        .lifeMin = 0.56f, .lifeMax = 0.90f, .heatGain = 1.65f, .emissiveBoost = 1.80f,
        .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_TONGUE] = {
        .name = "FIRE TONGUE", .surfaceId = VFX_SURFACE_FIRE_TONGUE_01,
        .kind = RING_KIND_FIRE_EOO,
        .baseTint = {255, 255, 255, 255}, .shadowTint = {44, 26, 20, 255},
        .elemMix = 0.0f, .defaultAlpha01 = 0.92f, .radiusScale = 0.62f,
        .lifeMin = 0.50f, .lifeMax = 0.84f, .heatGain = 1.35f, .emissiveBoost = 1.45f,
        .facingAspect = 1.25f, .autoVelAlign = true, .isDirectional = true,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_VOLUME] = {
        .name = "FLAME VOLUME", .surfaceId = VFX_SURFACE_FIRE_VOLUME,
        .kind = RING_KIND_FIRE_VOLUME,
        .baseTint = {255, 255, 255, 255}, .shadowTint = {42, 30, 26, 255},
        .elemMix = 0.0f, .defaultAlpha01 = 0.90f, .radiusScale = 0.92f,
        .lifeMin = 0.62f, .lifeMax = 0.98f, .heatGain = 0.88f, .smokeGain = 0.95f,
        .emissiveBoost = 1.12f, .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_DUST] = {
        .name = "SHADER DUST", .surfaceId = 0,
        .kind = RING_KIND_SHADER_DUST,
        .baseTint = {238, 228, 210, 255}, .shadowTint = {92, 82, 74, 255},
        .elemMix = 0.24f, .defaultAlpha01 = 0.68f, .radiusScale = 1.14f,
        .lifeMin = 0.72f, .lifeMax = 1.14f, .heatGain = 1.25f, .smokeGain = 1.15f,
        .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_FIRE_PUFF] = {
        .name = "SHADER FIRE PUFF", .surfaceId = 0,
        .kind = RING_KIND_SHADER_FIRE,
        .baseTint = {225, 0, 128, 255}, .shadowTint = {48, 24, 18, 255},
        .elemMix = 0.0f, .defaultAlpha01 = 0.92f, .radiusScale = 0.78f,
        .lifeMin = 0.56f, .lifeMax = 0.90f, .heatGain = 1.35f, .smokeGain = 0.52f,
        .emissiveBoost = 1.45f, .facingAspect = 1.0f,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_FIRE_TONGUE] = {
        .name = "SHADER FIRE TONGUE", .surfaceId = 0,
        .kind = RING_KIND_SHADER_FIRE,
        .baseTint = {225, 0, 128, 255}, .shadowTint = {48, 24, 18, 255},
        .elemMix = 0.0f, .defaultAlpha01 = 0.92f, .radiusScale = 0.48f,
        .lifeMin = 0.48f, .lifeMax = 0.80f, .heatGain = 1.45f, .smokeGain = 0.46f,
        .emissiveBoost = 1.50f, .facingAspect = 1.35f, .autoVelAlign = true, .isDirectional = true,
    },
    [VFX_SURFACE_PARTICLE_RING_VARIANT_SPARK_RING] = {
        .name = "SPARK RING", .surfaceId = 0,
        .kind = RING_KIND_SPARK,
        .baseTint = {255, 244, 214, 255}, .shadowTint = {120, 80, 40, 255},
        .elemMix = 0.88f, .defaultAlpha01 = 0.96f, .radiusScale = 0.088f,
        .lifeMin = 0.42f, .lifeMax = 0.72f, .emissiveBoost = 2.65f,
        .facingAspect = 1.0f, .autoVelAlign = true,
    },
};

static Texture2D s_surfaceParticleRingTex[VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT] = {0};
static Texture2D s_surfaceParticleRingNormalTex[VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT] = {0};
static Texture2D s_surfaceParticleRingMotionTex[VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT] = {0};
static SpriteAnim s_surfaceParticleRingAnim[VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT][PARTICLE_RING_ANIM_RATES];
static bool s_surfaceParticleRingReady[VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT] = {0};

static SkillCurve s_surfaceParticleRingGrow = {0};
static SkillCurve s_surfaceParticleRingFade = {0};
static SkillCurve s_surfaceParticleRingFireGrow = {0};
static SkillCurve s_surfaceParticleRingFireFade = {0};
static SkillCurve s_surfaceParticleRingFireCool = {0};
static SkillCurve s_surfaceParticleRingSparkFade = {0};
static SkillCurve s_surfaceParticleRingGritGrow = {0};
static SkillCurve s_surfaceParticleRingGritFade = {0};
static bool s_surfaceParticleRingCurvesReady = false;

static const ParticleDynamicsProfile s_surfaceParticleRingDynamics = {
    // A blast front must preserve enough lateral velocity to travel R1 -> R2.
    // The old dust drag (7/s) stopped the impulse almost at the contact point.
    .inverseMassKg = 1.0f, .gravityScale = 0.05f, .linearDragPerSecond = 1.8f,
    .terminalSpeedMps = 12.0f, .windCouplingHz = 1.4f, .windSusceptibility = 0.65f,
};

static VFX_ParticleRingConfig s_liveParticleRingCfg;
static bool s_liveParticleRingInit = false;

static int SurfaceParticleRing_Index(VFX_SurfaceParticleRingVariant variant)
{
    return (variant >= VFX_SURFACE_PARTICLE_RING_VARIANT_DUST &&
            variant < VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT) ? (int)variant : 0;
}

static int ParticleRing_OrientIndex(VFX_ParticleRingOrientation orientation)
{
    return (orientation >= VFX_PARTICLE_RING_ORIENT_GROUND &&
            orientation < VFX_PARTICLE_RING_ORIENT_COUNT) ? (int)orientation : 0;
}

static int ParticleRing_PresetIndex(VFX_ParticleRingPreset preset)
{
    return (preset >= VFX_PARTICLE_RING_PRESET_CUSTOM &&
            preset < VFX_PARTICLE_RING_PRESET_COUNT) ? (int)preset : 0;
}

static bool ParticleRing_FiniteVec3(Vector3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static Color ParticleRing_MixColor(Color a, Color b, float t)
{
    float k = Clamp(t, 0.0f, 1.0f);
    return (Color){
        (unsigned char)Clamp((float)a.r + ((float)b.r - (float)a.r) * k, 0.0f, 255.0f),
        (unsigned char)Clamp((float)a.g + ((float)b.g - (float)a.g) * k, 0.0f, 255.0f),
        (unsigned char)Clamp((float)a.b + ((float)b.b - (float)a.b) * k, 0.0f, 255.0f),
        255
    };
}

static void SurfaceParticleRing_Init(VFX_SurfaceParticleRingVariant variant)
{
    const int index = SurfaceParticleRing_Index(variant);
    if (!s_surfaceParticleRingCurvesReady) {
        FloatCurve_AddStop(&s_surfaceParticleRingGrow, 0.00f, 0.62f);
        FloatCurve_AddStop(&s_surfaceParticleRingGrow, 0.28f, 1.12f);
        FloatCurve_AddStop(&s_surfaceParticleRingGrow, 1.00f, 1.44f);

        FloatCurve_AddStop(&s_surfaceParticleRingFade, 0.00f, 0.00f);
        FloatCurve_AddStop(&s_surfaceParticleRingFade, 0.08f, 0.92f);
        FloatCurve_AddStop(&s_surfaceParticleRingFade, 0.45f, 0.66f);
        FloatCurve_AddStop(&s_surfaceParticleRingFade, 1.00f, 0.00f);

        FloatCurve_AddStop(&s_surfaceParticleRingFireGrow, 0.00f, 0.56f);
        FloatCurve_AddStop(&s_surfaceParticleRingFireGrow, 0.20f, 1.12f);
        FloatCurve_AddStop(&s_surfaceParticleRingFireGrow, 0.72f, 1.34f);
        FloatCurve_AddStop(&s_surfaceParticleRingFireGrow, 1.00f, 0.92f);

        FloatCurve_AddStop(&s_surfaceParticleRingFireFade, 0.00f, 0.00f);
        FloatCurve_AddStop(&s_surfaceParticleRingFireFade, 0.08f, 1.00f);
        FloatCurve_AddStop(&s_surfaceParticleRingFireFade, 0.52f, 0.88f);
        FloatCurve_AddStop(&s_surfaceParticleRingFireFade, 1.00f, 0.00f);

        FloatCurve_AddStop(&s_surfaceParticleRingFireCool, 0.00f, 1.00f);
        FloatCurve_AddStop(&s_surfaceParticleRingFireCool, 0.30f, 0.94f);
        FloatCurve_AddStop(&s_surfaceParticleRingFireCool, 0.72f, 0.54f);
        FloatCurve_AddStop(&s_surfaceParticleRingFireCool, 1.00f, 0.16f);

        FloatCurve_AddStop(&s_surfaceParticleRingSparkFade, 0.00f, 0.25f);
        FloatCurve_AddStop(&s_surfaceParticleRingSparkFade, 0.08f, 1.00f);
        FloatCurve_AddStop(&s_surfaceParticleRingSparkFade, 0.62f, 0.80f);
        FloatCurve_AddStop(&s_surfaceParticleRingSparkFade, 1.00f, 0.00f);

        FloatCurve_AddStop(&s_surfaceParticleRingGritGrow, 0.00f, 0.85f);
        FloatCurve_AddStop(&s_surfaceParticleRingGritGrow, 0.22f, 1.08f);
        FloatCurve_AddStop(&s_surfaceParticleRingGritGrow, 0.74f, 0.84f);
        FloatCurve_AddStop(&s_surfaceParticleRingGritGrow, 1.00f, 0.24f);

        FloatCurve_AddStop(&s_surfaceParticleRingGritFade, 0.00f, 0.20f);
        FloatCurve_AddStop(&s_surfaceParticleRingGritFade, 0.06f, 1.00f);
        FloatCurve_AddStop(&s_surfaceParticleRingGritFade, 0.58f, 0.82f);
        FloatCurve_AddStop(&s_surfaceParticleRingGritFade, 1.00f, 0.00f);

        s_surfaceParticleRingCurvesReady = true;
    }
    if (s_surfaceParticleRingReady[index]) return;
    const ParticleRingVariantSpec *spec = &s_particleRingSpecs[index];
    if (spec->surfaceId != 0) {
        const VFX_SurfaceProfile *profile = VFX_SurfaceRegistry_Get(spec->surfaceId);
        if (profile != NULL && profile->body.id != 0) {
            static const float rateMul[PARTICLE_RING_ANIM_RATES] = {1.0f, 0.91f, 0.82f, 0.74f};
            s_surfaceParticleRingTex[index] = profile->body;
            s_surfaceParticleRingNormalTex[index] = profile->normalMap;
            s_surfaceParticleRingMotionTex[index] = profile->flowMap;
            int cols = profile->flipbookColumns > 0 ? profile->flipbookColumns : 8;
            int rows = profile->flipbookRows > 0 ? profile->flipbookRows : 8;
            int frames = profile->flipbookFrames > 0 ? profile->flipbookFrames : (cols * rows);
            float baseDur = (spec->kind == RING_KIND_FIRE_VOLUME || spec->kind == RING_KIND_FIRE_EOO) ? 0.86f : 0.98f;
            for (int i = 0; i < PARTICLE_RING_ANIM_RATES; ++i)
                SpriteAnim_Init(&s_surfaceParticleRingAnim[index][i], cols, rows, frames,
                                ((float)frames / baseDur) * rateMul[i], ANIM_ONCE);
        }
    }
    s_surfaceParticleRingReady[index] = true;
}

const char *VFX_SurfaceParticleRingVariant_Name(VFX_SurfaceParticleRingVariant variant)
{
    return s_particleRingSpecs[SurfaceParticleRing_Index(variant)].name;
}

const char *VFX_ParticleRingVariant_Name(VFX_ParticleRingVariant variant)
{
    return VFX_SurfaceParticleRingVariant_Name(variant);
}

const char *VFX_ParticleRingOrientation_Name(VFX_ParticleRingOrientation orientation)
{
    static const char *const names[VFX_PARTICLE_RING_ORIENT_COUNT] = {
        "GROUND", "AIR HORIZONTAL", "VERTICAL", "TILTED 45", "CROSS PLANES", "CUSTOM"
    };
    return names[ParticleRing_OrientIndex(orientation)];
}

const char *VFX_ParticleRingPreset_Name(VFX_ParticleRingPreset preset)
{
    static const char *const names[VFX_PARTICLE_RING_PRESET_COUNT] = {
        "CUSTOM", "GROUND DUST", "AIR SHOCK RING", "FIRE HALO",
        "FIRE BLAST WALL", "PLASMA GATE", "SMOKE COLLAR", "QI SPARK RING", "CROSS CLASH"
    };
    return names[ParticleRing_PresetIndex(preset)];
}

VFX_ParticleRingConfig VFX_ParticleRing_DefaultConfig(void)
{
    return (VFX_ParticleRingConfig){
        .preset = VFX_PARTICLE_RING_PRESET_GROUND_DUST,
        .variant = VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_DUST,
        .orientation = VFX_PARTICLE_RING_ORIENT_GROUND,
        .material = VC_MAT_EARTH,
        .normal = {0.0f, 0.0f, 0.0f},
        .pitchDeg = 0.0f,
        .yawDeg = 35.0f,
        .elevation = 0.08f,
        .scale = 1.5f,
        .severity01 = 1.0f,
        .innerRadius = 0.25f,
        .arcSpanDeg = 360.0f,
        .tiltOutDeg = 8.0f,
        .speedMul = 1.0f,
        .drag = 1.8f,
        .gravityScale = 0.05f,
        .swirlSpin = 0.0f,
        .opacityMul = 1.0f,
        .lifetimeMul = 1.0f,
        .particleSizeMul = 1.0f,
        .accentRatio = 0.55f,
        .lobeStrength = 0.25f,
        .velocityAlign = false,
        .tintOverride = {0, 0, 0, 0},
    };
}

void VFX_ParticleRing_ApplyPreset(VFX_ParticleRingConfig *cfg, VFX_ParticleRingPreset preset)
{
    if (!cfg) return;
    const float keepScale = cfg->scale > 0.0f ? cfg->scale : 1.5f;
    const float keepSev = Clamp(cfg->severity01, 0.0f, 1.0f);
    VFX_ParticleRingConfig out = VFX_ParticleRing_DefaultConfig();
    out.scale = keepScale;
    out.severity01 = keepSev;
    out.preset = (VFX_ParticleRingPreset)ParticleRing_PresetIndex(preset);

    switch (out.preset) {
    case VFX_PARTICLE_RING_PRESET_GROUND_DUST:
        out.variant = VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_DUST;
        out.orientation = VFX_PARTICLE_RING_ORIENT_GROUND;
        out.material = VC_MAT_EARTH;
        out.pitchDeg = 0.0f;
        out.elevation = 0.08f;
        out.innerRadius = 0.30f;
        out.tiltOutDeg = 10.0f;
        out.drag = 1.8f;
        out.gravityScale = 0.06f;
        out.accentRatio = 0.65f;
        out.lobeStrength = 0.20f;
        break;
    case VFX_PARTICLE_RING_PRESET_AIR_SHOCK_RING:
        out.variant = VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_DUST;
        out.orientation = VFX_PARTICLE_RING_ORIENT_VERTICAL;
        out.material = VC_MAT_QI;
        out.pitchDeg = 90.0f;
        out.yawDeg = 35.0f;
        out.elevation = 1.55f;
        out.innerRadius = 0.28f;
        out.tiltOutDeg = 12.0f;
        out.speedMul = 1.08f;
        out.drag = 2.0f;
        out.gravityScale = 0.0f;
        out.particleSizeMul = 0.82f;
        out.accentRatio = 0.60f;
        out.lobeStrength = 0.12f;
        break;
    case VFX_PARTICLE_RING_PRESET_FIRE_HALO:
        out.variant = VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_VOLUME;
        out.orientation = VFX_PARTICLE_RING_ORIENT_TILTED_45;
        out.material = VC_MAT_FIRE;
        out.pitchDeg = 45.0f;
        out.yawDeg = 35.0f;
        out.elevation = 1.45f;
        out.innerRadius = 0.34f;
        out.tiltOutDeg = 8.0f;
        out.speedMul = 0.96f;
        out.drag = 1.9f;
        out.gravityScale = -0.06f;
        out.swirlSpin = 1.15f;
        out.accentRatio = 0.72f;
        out.lobeStrength = 0.14f;
        break;
    case VFX_PARTICLE_RING_PRESET_FIRE_BLAST_WALL:
        out.variant = VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_ROIL;
        out.orientation = VFX_PARTICLE_RING_ORIENT_VERTICAL;
        out.material = VC_MAT_FIRE;
        out.pitchDeg = 90.0f;
        out.yawDeg = 35.0f;
        out.elevation = 1.60f;
        out.innerRadius = 0.34f;
        out.tiltOutDeg = 14.0f;
        out.speedMul = 1.05f;
        out.drag = 2.1f;
        out.gravityScale = -0.04f;
        out.particleSizeMul = 0.90f;
        out.accentRatio = 0.72f;
        out.lobeStrength = 0.14f;
        break;
    case VFX_PARTICLE_RING_PRESET_PLASMA_GATE:
        out.variant = VFX_SURFACE_PARTICLE_RING_VARIANT_PLASMA_VORTEX;
        out.orientation = VFX_PARTICLE_RING_ORIENT_VERTICAL;
        out.material = VC_MAT_LIGHTNING;
        out.pitchDeg = 90.0f;
        out.yawDeg = 35.0f;
        out.elevation = 1.55f;
        out.innerRadius = 0.42f;
        out.tiltOutDeg = 0.0f;
        out.speedMul = 0.78f;
        out.drag = 1.6f;
        out.gravityScale = 0.0f;
        out.swirlSpin = 2.40f;
        out.accentRatio = 0.85f;
        out.lobeStrength = 0.12f;
        break;
    case VFX_PARTICLE_RING_PRESET_SMOKE_COLLAR:
        out.variant = VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_ROIL;
        out.orientation = VFX_PARTICLE_RING_ORIENT_AIR_HORIZONTAL;
        out.material = VC_MAT_TAIJI;
        out.pitchDeg = 0.0f;
        out.elevation = 1.45f;
        out.innerRadius = 0.32f;
        out.tiltOutDeg = 4.0f;
        out.speedMul = 0.92f;
        out.drag = 1.7f;
        out.gravityScale = -0.03f;
        out.swirlSpin = 0.65f;
        out.particleSizeMul = 1.04f;
        out.accentRatio = 0.45f;
        out.lobeStrength = 0.20f;
        break;
    case VFX_PARTICLE_RING_PRESET_QI_SPARK_RING:
        out.variant = VFX_SURFACE_PARTICLE_RING_VARIANT_SPARK_RING;
        out.orientation = VFX_PARTICLE_RING_ORIENT_VERTICAL;
        out.material = VC_MAT_HOLY;
        out.pitchDeg = 90.0f;
        out.yawDeg = 35.0f;
        out.elevation = 1.55f;
        out.innerRadius = 0.28f;
        out.tiltOutDeg = 10.0f;
        out.speedMul = 1.35f;
        out.drag = 1.6f;
        out.gravityScale = 0.0f;
        out.swirlSpin = 0.90f;
        out.particleSizeMul = 1.05f;
        out.accentRatio = 0.85f;
        out.velocityAlign = true;
        break;
    case VFX_PARTICLE_RING_PRESET_CROSS_CLASH:
        out.variant = VFX_SURFACE_PARTICLE_RING_VARIANT_ENERGY_WISP;
        out.orientation = VFX_PARTICLE_RING_ORIENT_CROSS_PLANES;
        out.material = VC_MAT_LIGHTNING;
        out.pitchDeg = 45.0f;
        out.yawDeg = 35.0f;
        out.elevation = 1.55f;
        out.innerRadius = 0.40f;
        out.tiltOutDeg = 0.0f;
        out.speedMul = 1.06f;
        out.drag = 1.9f;
        out.gravityScale = 0.0f;
        out.swirlSpin = 0.80f;
        out.particleSizeMul = 0.72f;
        out.accentRatio = 0.78f;
        out.lobeStrength = 0.12f;
        break;
    case VFX_PARTICLE_RING_PRESET_CUSTOM:
    default:
        break;
    }
    *cfg = out;
}

VFX_ParticleRingConfig *VFX_ParticleRing_GetLiveConfig(void)
{
    if (!s_liveParticleRingInit) {
        s_liveParticleRingCfg = VFX_ParticleRing_DefaultConfig();
        const char *presetEnv = getenv("WUXING_PARTICLE_RING_PRESET");
        if (presetEnv) {
            static const char *const pkeys[VFX_PARTICLE_RING_PRESET_COUNT] = {
                "custom", "ground_dust", "air_shock", "fire_halo",
                "fire_wall", "plasma_gate", "smoke_collar", "qi_spark", "cross_clash"
            };
            for (int i = 0; i < VFX_PARTICLE_RING_PRESET_COUNT; ++i) {
                if (strcmp(presetEnv, pkeys[i]) == 0) {
                    VFX_ParticleRing_ApplyPreset(&s_liveParticleRingCfg, (VFX_ParticleRingPreset)i);
                    break;
                }
            }
        }
        const char *varEnv = getenv("WUXING_PARTICLE_RING_VARIANT");
        if (varEnv) {
            static const char *const vkeys[VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT] = {
                "dust", "dark_smoke", "smoke_wisp", "energy_wisp", "dense_smoke",
                "plasma_vortex", "smoke_roil", "fire_roil", "fireball", "fire_tongue",
                "fire_volume", "shader_dust", "shader_fire_puff", "shader_fire_tongue", "spark_ring"
            };
            for (int i = 0; i < VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT; ++i) {
                if (strcmp(varEnv, vkeys[i]) == 0) {
                    s_liveParticleRingCfg.variant = (VFX_ParticleRingVariant)i;
                    break;
                }
            }
        }
        const char *orientEnv = getenv("WUXING_PARTICLE_RING_ORIENT");
        if (orientEnv) {
            static const char *const okeys[VFX_PARTICLE_RING_ORIENT_COUNT] = {
                "ground", "air_horizontal", "vertical", "tilted", "cross", "custom"
            };
            for (int i = 0; i < VFX_PARTICLE_RING_ORIENT_COUNT; ++i) {
                if (strcmp(orientEnv, okeys[i]) == 0) {
                    s_liveParticleRingCfg.orientation = (VFX_ParticleRingOrientation)i;
                    if (i == VFX_PARTICLE_RING_ORIENT_AIR_HORIZONTAL) {
                        s_liveParticleRingCfg.elevation = 1.45f;
                        s_liveParticleRingCfg.gravityScale = 0.0f;
                    } else if (i == VFX_PARTICLE_RING_ORIENT_VERTICAL) {
                        s_liveParticleRingCfg.pitchDeg = 90.0f;
                        s_liveParticleRingCfg.elevation = 1.55f;
                        s_liveParticleRingCfg.gravityScale = 0.0f;
                    } else if (i == VFX_PARTICLE_RING_ORIENT_TILTED_45 ||
                               i == VFX_PARTICLE_RING_ORIENT_CROSS_PLANES) {
                        s_liveParticleRingCfg.pitchDeg = 45.0f;
                        s_liveParticleRingCfg.elevation = 1.50f;
                        s_liveParticleRingCfg.gravityScale = 0.0f;
                    }
                    break;
                }
            }
        }
        const char *matEnv = getenv("WUXING_PARTICLE_RING_MAT");
        if (matEnv) {
            static const char *const mkeys[VC_MAT_COUNT] = {
                [VC_MAT_FIRE] = "fire", [VC_MAT_ICE] = "ice", [VC_MAT_WATER] = "water",
                [VC_MAT_LIGHTNING] = "lightning", [VC_MAT_EARTH] = "earth", [VC_MAT_WOOD] = "wood",
                [VC_MAT_METAL] = "metal", [VC_MAT_TAIJI] = "taiji", [VC_MAT_HOLY] = "holy",
                [VC_MAT_VOID] = "void", [VC_MAT_POISON] = "poison", [VC_MAT_QI] = "qi"
            };
            for (int i = 0; i < VC_MAT_COUNT; ++i) {
                if (mkeys[i] && strcmp(matEnv, mkeys[i]) == 0) {
                    s_liveParticleRingCfg.material = (VC_MaterialId)i;
                    break;
                }
            }
        }
        const char *s;
        if ((s = getenv("WUXING_PARTICLE_RING_PITCH"))) s_liveParticleRingCfg.pitchDeg = (float)atof(s);
        if ((s = getenv("WUXING_PARTICLE_RING_YAW")))   s_liveParticleRingCfg.yawDeg = (float)atof(s);
        if ((s = getenv("WUXING_PARTICLE_RING_ELEV")))  s_liveParticleRingCfg.elevation = (float)atof(s);
        if ((s = getenv("WUXING_PARTICLE_RING_ARC")))   s_liveParticleRingCfg.arcSpanDeg = (float)atof(s);
        if ((s = getenv("WUXING_PARTICLE_RING_TILT")))  s_liveParticleRingCfg.tiltOutDeg = (float)atof(s);
        if ((s = getenv("WUXING_PARTICLE_RING_SWIRL"))) s_liveParticleRingCfg.swirlSpin = (float)atof(s);
        s_liveParticleRingInit = true;
    }
    return &s_liveParticleRingCfg;
}

int VFX_ParticleRing_GetParams(VFX_ParticleRingConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    static const char *const presetNames[VFX_PARTICLE_RING_PRESET_COUNT] = {
        "Custom", "Ground Dust", "Air Shock Ring", "Fire Halo",
        "Fire Blast Wall", "Plasma Gate", "Smoke Collar", "Qi Spark Ring", "Cross Clash"
    };
    static const char *const variantNames[VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT] = {
        "Dust Puff", "Dark Smoke", "Smoke Wisp", "Energy Wisp", "Dense Smoke",
        "Plasma Vortex", "Smoke Roil", "Fire Roil", "Fireball", "Fire Tongue",
        "Flame Volume", "Shader Dust", "Shader Fire Puff", "Shader Fire Tongue", "Spark Ring"
    };
    static const char *const orientNames[VFX_PARTICLE_RING_ORIENT_COUNT] = {
        "Ground", "Air Horizontal", "Vertical", "Tilted 45", "Cross Planes", "Custom"
    };
    static const char *const matNames[VC_MAT_COUNT] = {
        [VC_MAT_FIRE] = "FIRE", [VC_MAT_ICE] = "ICE", [VC_MAT_WATER] = "WATER",
        [VC_MAT_LIGHTNING] = "LIGHTNING", [VC_MAT_EARTH] = "EARTH", [VC_MAT_WOOD] = "WOOD",
        [VC_MAT_METAL] = "METAL", [VC_MAT_TAIJI] = "TAIJI", [VC_MAT_HOLY] = "HOLY",
        [VC_MAT_VOID] = "VOID", [VC_MAT_POISON] = "POISON", [VC_MAT_QI] = "QI"
    };
    const VFX_ParamDef params[] = {
        { "Preset", "Ring", VFX_PARAM_ENUM, &cfg->preset, 0, VFX_PARTICLE_RING_PRESET_COUNT - 1,
          .enumNames = presetNames, .enumCount = VFX_PARTICLE_RING_PRESET_COUNT },
        { "Texture", "Ring", VFX_PARAM_ENUM, &cfg->variant, 0, VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT - 1,
          .enumNames = variantNames, .enumCount = VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT },
        { "Angle Mode", "Angle", VFX_PARAM_ENUM, &cfg->orientation, 0, VFX_PARTICLE_RING_ORIENT_COUNT - 1,
          .enumNames = orientNames, .enumCount = VFX_PARTICLE_RING_ORIENT_COUNT },
        { "Element", "Style", VFX_PARAM_ENUM, &cfg->material, 0, VC_MAT_COUNT - 1,
          .enumNames = matNames, .enumCount = VC_MAT_COUNT },
        { "Pitch Deg", "Angle", VFX_PARAM_FLOAT, &cfg->pitchDeg, .minFloat = -90.0f, .maxFloat = 90.0f, .stepFloat = 5.0f },
        { "Yaw Deg", "Angle", VFX_PARAM_FLOAT, &cfg->yawDeg, .minFloat = -180.0f, .maxFloat = 180.0f, .stepFloat = 10.0f },
        { "Elevation", "Angle", VFX_PARAM_FLOAT, &cfg->elevation, .minFloat = 0.0f, .maxFloat = 4.0f, .stepFloat = 0.1f },
        { "Arc Deg", "Shape", VFX_PARAM_FLOAT, &cfg->arcSpanDeg, .minFloat = 60.0f, .maxFloat = 360.0f, .stepFloat = 15.0f },
        { "Flare Deg", "Shape", VFX_PARAM_FLOAT, &cfg->tiltOutDeg, .minFloat = -45.0f, .maxFloat = 45.0f, .stepFloat = 5.0f },
        { "Scale", "Shape", VFX_PARAM_FLOAT, &cfg->scale, .minFloat = 0.25f, .maxFloat = 4.0f, .stepFloat = 0.1f },
        { "Inner R", "Shape", VFX_PARAM_FLOAT, &cfg->innerRadius, .minFloat = 0.05f, .maxFloat = 2.0f, .stepFloat = 0.05f },
        { "Severity", "Shape", VFX_PARAM_FLOAT, &cfg->severity01, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Speed Mul", "Motion", VFX_PARAM_FLOAT, &cfg->speedMul, .minFloat = 0.2f, .maxFloat = 2.5f, .stepFloat = 0.05f },
        { "Swirl", "Motion", VFX_PARAM_FLOAT, &cfg->swirlSpin, .minFloat = -6.0f, .maxFloat = 6.0f, .stepFloat = 0.25f },
        { "Drag", "Motion", VFX_PARAM_FLOAT, &cfg->drag, .minFloat = 0.3f, .maxFloat = 8.0f, .stepFloat = 0.1f },
        { "Gravity", "Motion", VFX_PARAM_FLOAT, &cfg->gravityScale, .minFloat = -0.5f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Size Mul", "Optics", VFX_PARAM_FLOAT, &cfg->particleSizeMul, .minFloat = 0.3f, .maxFloat = 2.2f, .stepFloat = 0.05f },
        { "Opacity", "Optics", VFX_PARAM_FLOAT, &cfg->opacityMul, .minFloat = 0.2f, .maxFloat = 2.0f, .stepFloat = 0.05f },
        { "Lifetime", "Optics", VFX_PARAM_FLOAT, &cfg->lifetimeMul, .minFloat = 0.3f, .maxFloat = 2.5f, .stepFloat = 0.05f },
        { "Accent", "Layers", VFX_PARAM_FLOAT, &cfg->accentRatio, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Lobe Mix", "Layers", VFX_PARAM_FLOAT, &cfg->lobeStrength, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Vel Align", "Optics", VFX_PARAM_BOOL, &cfg->velocityAlign },
    };
    const int count = (int)(sizeof(params) / sizeof(params[0]));
    const int written = maxParams < count ? maxParams : count;
    memcpy(outParams, params, (size_t)written * sizeof(params[0]));
    return written;
}

static Vector3 ParticleRing_NormalFromAngles(float pitchDeg, float yawDeg)
{
    float pRad = Clamp(pitchDeg, -90.0f, 90.0f) * DEG2RAD;
    float yRad = yawDeg * DEG2RAD;
    return Vector3Normalize((Vector3){
        sinf(pRad) * sinf(yRad),
        cosf(pRad),
        sinf(pRad) * cosf(yRad)
    });
}

static int ParticleRing_ResolvePlanes(const VFX_ParticleRingConfig *cfg, Vector3 outNormals[2])
{
    const VFX_ParticleRingOrientation orient = (VFX_ParticleRingOrientation)ParticleRing_OrientIndex(cfg->orientation);
    switch (orient) {
    case VFX_PARTICLE_RING_ORIENT_GROUND:
    case VFX_PARTICLE_RING_ORIENT_AIR_HORIZONTAL:
        outNormals[0] = (Vector3){0.0f, 1.0f, 0.0f};
        return 1;
    case VFX_PARTICLE_RING_ORIENT_VERTICAL:
        outNormals[0] = ParticleRing_NormalFromAngles(90.0f, cfg->yawDeg);
        return 1;
    case VFX_PARTICLE_RING_ORIENT_TILTED_45:
        outNormals[0] = ParticleRing_NormalFromAngles(45.0f, cfg->yawDeg);
        return 1;
    case VFX_PARTICLE_RING_ORIENT_CROSS_PLANES:
        outNormals[0] = ParticleRing_NormalFromAngles(90.0f, cfg->yawDeg - 40.0f);
        outNormals[1] = ParticleRing_NormalFromAngles(28.0f, cfg->yawDeg + 50.0f);
        return 2;
    case VFX_PARTICLE_RING_ORIENT_CUSTOM:
    default:
        if (ParticleRing_FiniteVec3(cfg->normal) && Vector3LengthSqr(cfg->normal) > 1e-6f) {
            outNormals[0] = Vector3Normalize(cfg->normal);
        } else {
            outNormals[0] = ParticleRing_NormalFromAngles(cfg->pitchDeg, cfg->yawDeg);
        }
        return 1;
    }
}

static void ParticleRing_SpawnSinglePlane(Vector3 center, Vector3 unitNormal,
                                          const VFX_ParticleRingConfig *cfg,
                                          int countScaleNum, int countScaleDen)
{
    const int style = SurfaceParticleRing_Index(cfg->variant);
    const ParticleRingVariantSpec *spec = &s_particleRingSpecs[style];
    const VFX_ElementMaterial *mat = VFX_Material(cfg->material);

    if (spec->surfaceId != 0 && s_surfaceParticleRingTex[style].id == 0) return;

    const float scale = cfg->scale;
    const float sev = Clamp(cfg->severity01, 0.0f, 1.0f);
    const float speedMul = Clamp(cfg->speedMul > 0.0f ? cfg->speedMul : 1.0f, 0.2f, 2.5f);
    const float drag = Clamp(cfg->drag > 0.0f ? cfg->drag : 1.8f, 0.3f, 8.0f);
    const float lifeMul = Clamp(cfg->lifetimeMul > 0.0f ? cfg->lifetimeMul : 1.0f, 0.3f, 2.5f);
    const float sizeMul = Clamp(cfg->particleSizeMul > 0.0f ? cfg->particleSizeMul : 1.0f, 0.3f, 2.2f);
    const float opacityMul = Clamp(cfg->opacityMul > 0.0f ? cfg->opacityMul : 1.0f, 0.2f, 2.0f);
    const float arcRad = Clamp(cfg->arcSpanDeg > 0.0f ? cfg->arcSpanDeg : 360.0f, 60.0f, 360.0f) * DEG2RAD;
    const bool closedRing = (arcRad >= (359.0f * DEG2RAD));
    const float flareRad = Clamp(cfg->tiltOutDeg, -45.0f, 45.0f) * DEG2RAD;
    const float cosFlare = cosf(flareRad);
    const float sinFlare = sinf(flareRad);
    const float lobeStrength = Clamp(cfg->lobeStrength, 0.0f, 1.0f);
    const float accentRatio = Clamp(cfg->accentRatio, 0.0f, 1.0f);
    const float swirlSpin = Clamp(cfg->swirlSpin, -6.0f, 6.0f);
    const bool velAlign = cfg->velocityAlign || spec->autoVelAlign;

    // R1 starts close to the anchor (or caller's innerRadius); R2 is authored by
    // the outward physical impulse below so the ring reads as an expanding blast.
    const float initialRingRadius = (cfg->innerRadius > 0.0f ? cfg->innerRadius
                                     : Math_Mix(0.10f, 0.38f, sev)) * scale;

    Vector3 axisU, axisV;
    VC_PlaneFrame(unitNormal, &axisU, &axisV);

    const bool isFire = (spec->kind == RING_KIND_FIRE_EOO ||
                         spec->kind == RING_KIND_FIRE_VOLUME ||
                         spec->kind == RING_KIND_SHADER_FIRE);
    const bool isEnergy = (spec->kind == RING_KIND_PLASMA || spec->kind == RING_KIND_SPARK);
    const bool isShaderDust = (spec->kind == RING_KIND_SHADER_DUST);
    const bool isSmokeEOO = (spec->kind == RING_KIND_SMOKE_EOO);

    Texture2D noiseTex = {0};
    Texture2D rampTex = {0};
    if (spec->kind == RING_KIND_SHADER_FIRE) noiseTex = FVol_GetProceduralNoise();
    if (isFire) rampTex = FVol_RampLUT(cfg->material);
    if (spec->kind == RING_KIND_SHADER_FIRE && noiseTex.id == 0) return;

    Color baseRgb = spec->baseTint;
    Color shadowRgb = spec->shadowTint;
    if (cfg->tintOverride.a > 0) {
        baseRgb = VC_WithAlpha(cfg->tintOverride, 255);
        shadowRgb = ParticleRing_MixColor(baseRgb, (Color){24, 22, 22, 255}, 0.62f);
    } else if (mat && spec->elemMix > 0.0f) {
        Color src = isEnergy ? mat->glow : mat->body;
        baseRgb = ParticleRing_MixColor(baseRgb, src, spec->elemMix);
        if (isEnergy)
            shadowRgb = mat->body;
        else if (isShaderDust)
            shadowRgb = ParticleRing_MixColor(shadowRgb, mat->body, spec->elemMix * 0.45f);
    }
    const unsigned char alphaByte = (unsigned char)Clamp(spec->defaultAlpha01 * opacityMul * 255.0f, 24.0f, 244.0f);

    const ParticleDynamicsProfile dyn = {
        .inverseMassKg = 1.0f,
        .gravityScale = cfg->gravityScale,
        .linearDragPerSecond = drag,
        .terminalSpeedMps = 18.0f,
        .windCouplingHz = 1.4f,
        .windSusceptibility = 0.65f,
    };

    const int rawCount = PARTICLE_RING_MIN_PARTICLES +
        (int)(sev * (PARTICLE_RING_MAX_PARTICLES - PARTICLE_RING_MIN_PARTICLES));
    const int count = (rawCount * countScaleNum + countScaleDen - 1) / countScaleDen;
    const float lobePhase = Random01() * 2.0f * PI;
    const int lobeFreq = (Random01() < 0.5f) ? 2 : 3;

    for (int i = 0; i < count; ++i) {
        const float u = closedRing
            ? ((float)i + Random01() * 0.45f) / (float)count
            : ((count > 1) ? ((float)i / (float)(count - 1)) : 0.5f);
        const float theta = closedRing
            ? (u * arcRad)
            : ((u - 0.5f) * arcRad);
        const float c = cosf(theta);
        const float s = sinf(theta);
        const float radialJitter = Math_Mix(0.84f, 1.08f, Random01());
        const float lobe = 1.0f + lobeStrength * 0.34f * cosf(theta * (float)lobeFreq + lobePhase);

        // Ring radial and tangent unit vectors in the tilted plane.
        Vector3 radial = Vector3Add(Vector3Scale(axisU, c), Vector3Scale(axisV, s));
        Vector3 tangent = Vector3Add(Vector3Scale(axisU, -s), Vector3Scale(axisV, c));
        Vector3 launchDir = Vector3Add(Vector3Scale(radial, cosFlare), Vector3Scale(unitNormal, sinFlare));
        const float outSpeed = Math_Mix(3.4f, 5.8f, Random01()) * scale * speedMul * lobe;
        Vector3 impulse = Vector3Add(Vector3Scale(launchDir, outSpeed),
                                     Vector3Scale(tangent, swirlSpin * scale * lobe));
        // Tiny normal flutter breaks flat coin perfection while keeping the plane crisp.
        impulse = Vector3Add(impulse, Vector3Scale(unitNormal, Math_Mix(-0.08f, 0.08f, Random01()) * scale));

        Vector3 spawnPos = Vector3Add(center, Vector3Scale(radial, initialRingRadius * radialJitter));
        Color tint = VC_WithAlpha(baseRgb, alphaByte);

        ParticleConfig p = {
            .position = spawnPos,
            .velocity = (Vector3){0},
            .radius = Math_Mix(0.30f, 0.54f, Random01()) * scale * spec->radiusScale * sizeMul,
            .lifetime = Math_Mix(spec->lifeMin, spec->lifeMax, Random01()) * lifeMul,
            .colorStart = tint,
            .colorEnd = VC_WithAlpha(tint, 0),
            .radiusCurve = (isFire || isEnergy) ? &s_surfaceParticleRingFireGrow : &s_surfaceParticleRingGrow,
            .alphaCurve = isFire ? &s_surfaceParticleRingFireFade
                        : (spec->kind == RING_KIND_SPARK) ? &s_surfaceParticleRingSparkFade
                        : &s_surfaceParticleRingFade,
            .emissiveCurve = isFire ? &s_surfaceParticleRingFireCool : NULL,
            .physics.dynamics = &dyn,
            .physics.initialImpulseNs = impulse,
            .spriteAnimPhase = Random01() * 0.24f,
            .spriteFlipX = (!spec->isDirectional) && (Random01() < 0.5f),
            .spriteFlipY = (!spec->isDirectional) && (Random01() < 0.5f),
            .rotation = spec->isDirectional ? 0.0f : (Random01() * 2.0f * PI),
            .angularVelocity = spec->isDirectional ? 0.0f : ((Random01() - 0.5f) * 0.45f),
            .render.facingMode = velAlign ? VFX_FACING_VELOCITY : VFX_FACING_CAMERA,
            .render.facingAspect = spec->facingAspect > 0.0f ? spec->facingAspect : 1.0f,
        };
        if (velAlign) {
            p.render.stretchStrength = (spec->kind == RING_KIND_SPARK) ? 1.15f
                                     : spec->isDirectional ? 0.22f : 0.45f;
            p.render.stretchMinSpeed = 0.25f;
        }

        switch (spec->kind) {
        case RING_KIND_SMOKE_EOO:
            p.render.texture = s_surfaceParticleRingTex[style];
            p.render.normalTex = s_surfaceParticleRingNormalTex[style];
            p.render.smokeSheet = 1;
            p.render.blendMode = VFX_BLEND_ALPHA;
            p.render.unlit = 0;
            p.spriteAnim = &s_surfaceParticleRingAnim[style][i % PARTICLE_RING_ANIM_RATES];
            break;
        case RING_KIND_PLASMA:
            p.render.texture = s_surfaceParticleRingTex[style];
            p.render.blendMode = VFX_BLEND_PREMULTIPLIED;
            p.render.unlit = 1;
            p.render.emissiveBoost = spec->emissiveBoost;
            p.spriteAnim = &s_surfaceParticleRingAnim[style][i % PARTICLE_RING_ANIM_RATES];
            break;
        case RING_KIND_FIRE_EOO:
            p.colorStart = (Color){255, 255, 255, alphaByte};
            p.colorEnd = (Color){180, 180, 180, 0};
            p.render.texture = s_surfaceParticleRingTex[style];
            p.render.normalTex = s_surfaceParticleRingNormalTex[style];
            p.render.rampLUT = rampTex;
            p.render.volumeSheet = 4;
            p.render.heatGain = spec->heatGain;
            p.render.smokeTint = shadowRgb;
            p.render.emissiveBoost = spec->emissiveBoost;
            p.render.blendMode = VFX_BLEND_PREMULTIPLIED;
            p.render.unlit = 0;
            p.spriteAnim = &s_surfaceParticleRingAnim[style][i % PARTICLE_RING_ANIM_RATES];
            break;
        case RING_KIND_FIRE_VOLUME:
            p.colorStart = (Color){255, 255, 255, alphaByte};
            p.colorEnd = (Color){180, 180, 180, 0};
            p.render.texture = s_surfaceParticleRingTex[style];
            p.render.motionTex = s_surfaceParticleRingMotionTex[style];
            p.render.motionWarpScale = 0.85f;
            p.render.rampLUT = rampTex;
            p.render.volumeSheet = 1;
            p.render.heatGain = spec->heatGain;
            p.render.smokeGain = spec->smokeGain;
            p.render.smokeTint = shadowRgb;
            p.render.emissiveBoost = spec->emissiveBoost;
            p.render.blendMode = VFX_BLEND_PREMULTIPLIED;
            p.render.unlit = 0;
            p.spriteAnim = &s_surfaceParticleRingAnim[style][i % PARTICLE_RING_ANIM_RATES];
            break;
        case RING_KIND_SHADER_DUST:
            p.render.volumeSheet = 7;
            p.render.smokeTint = shadowRgb;
            p.render.smokeGain = spec->smokeGain * Math_Mix(0.90f, 1.12f, Random01());
            p.render.heatGain = spec->heatGain;
            p.render.blendMode = VFX_BLEND_ALPHA;
            p.render.unlit = 0;
            break;
        case RING_KIND_SHADER_FIRE: {
            unsigned char seedByte = (unsigned char)((i * 53 + (int)(Random01() * 97.0f)) & 255);
            p.colorStart = (Color){230, 0, seedByte, alphaByte};
            p.colorEnd = (Color){100, 0, seedByte, 0};
            p.render.texture = noiseTex;
            p.render.rampLUT = rampTex;
            p.render.volumeSheet = (style == VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_FIRE_TONGUE) ? 5 : 6;
            p.render.heatGain = spec->heatGain;
            p.render.smokeGain = spec->smokeGain;
            p.render.motionWarpScale = 0.42f;
            p.render.emissiveBoost = spec->emissiveBoost;
            p.render.blendMode = VFX_BLEND_PREMULTIPLIED;
            p.render.unlit = 0;
            break;
        }
        case RING_KIND_SPARK:
            p.render.texture = ParticleSystem_ElementSparkSprite();
            p.render.blendMode = VFX_BLEND_PREMULTIPLIED;
            p.render.unlit = 1;
            p.render.emissiveBoost = spec->emissiveBoost;
            p.render.facingMode = VFX_FACING_VELOCITY;
            p.render.stretchStrength = 0.90f;
            p.render.stretchMinSpeed = 0.25f;
            break;
        }
        SpawnParticle(p);
    }

    // Secondary tactile accent layer: crisp powder grit for dust/smoke rings,
    // high-velocity elemental embers/sparks for fire/plasma/spark rings.
    const int rawAccent = (int)(accentRatio * (8.0f + 16.0f * sev) + 0.5f);
    const int accentCount = (rawAccent * countScaleNum + countScaleDen - 1) / countScaleDen;
    const bool useSparks = (isFire || isEnergy);
    Color sparkCol = mat ? ParticleRing_MixColor(mat->glow, (Color){255, 250, 232, 255}, 0.35f)
                         : (Color){255, 224, 150, 255};
    for (int i = 0; i < accentCount && i < PARTICLE_RING_ACCENT_MAX; ++i) {
        const float u = closedRing ? Random01() : ((Random01() - 0.5f));
        const float theta = u * arcRad;
        Vector3 radial = Vector3Add(Vector3Scale(axisU, cosf(theta)), Vector3Scale(axisV, sinf(theta)));
        Vector3 tangent = Vector3Add(Vector3Scale(axisU, -sinf(theta)), Vector3Scale(axisV, cosf(theta)));
        Vector3 launchDir = Vector3Add(Vector3Scale(radial, cosFlare), Vector3Scale(unitNormal, sinFlare));
        const float speed = Math_Mix(useSparks ? 4.8f : 4.2f, useSparks ? 8.8f : 7.4f, Random01()) * scale * speedMul;
        Vector3 impulse = Vector3Add(Vector3Scale(launchDir, speed),
                                     Vector3Scale(tangent, swirlSpin * 1.15f * scale));
        impulse = Vector3Add(impulse, Vector3Scale(unitNormal, Math_Mix(-0.28f, 0.28f, Random01()) * scale));
        Vector3 spawnPos = Vector3Add(center, Vector3Scale(radial, initialRingRadius * Math_Mix(0.80f, 1.15f, Random01())));

        if (useSparks) {
            Color sc = VC_WithAlpha(sparkCol, 240);
            ParticleConfig sp = {
                .position = spawnPos,
                .velocity = (Vector3){0},
                .radius = Math_Mix(0.018f, 0.038f, Random01()) * scale * sizeMul,
                .lifetime = Math_Mix(0.32f, 0.62f, Random01()) * lifeMul,
                .colorStart = sc,
                .colorEnd = VC_WithAlpha(mat ? mat->body : sparkCol, 0),
                .alphaCurve = &s_surfaceParticleRingSparkFade,
                .physics.dynamics = &dyn,
                .physics.initialImpulseNs = impulse,
                .render.texture = ParticleSystem_ElementSparkSprite(),
                .render.blendMode = VFX_BLEND_ADDITIVE,
                .render.unlit = 1,
                .render.emissiveBoost = 2.6f,
                .render.facingMode = VFX_FACING_VELOCITY,
                .render.stretchStrength = 1.05f,
                .render.stretchMinSpeed = 0.25f,
            };
            SpawnParticle(sp);
        } else {
            Color gc = VC_WithAlpha(baseRgb, (unsigned char)Clamp(alphaByte * 1.12f, 40.0f, 224.0f));
            ParticleConfig gp = {
                .position = spawnPos,
                .velocity = (Vector3){0},
                .radius = Math_Mix(0.014f, 0.030f, Random01()) * scale * sizeMul,
                .lifetime = Math_Mix(0.55f, 1.12f, Random01()) * lifeMul,
                .colorStart = gc,
                .colorEnd = VC_WithAlpha(gc, 0),
                .radiusCurve = &s_surfaceParticleRingGritGrow,
                .alphaCurve = &s_surfaceParticleRingGritFade,
                .physics.dynamics = &dyn,
                .physics.initialImpulseNs = impulse,
                .render.volumeSheet = 7,
                .render.smokeTint = shadowRgb,
                .render.smokeGain = 2.05f,
                .render.heatGain = 1.15f,
                .render.blendMode = VFX_BLEND_ALPHA,
                .render.unlit = 0,
            };
            SpawnParticle(gp);
        }
    }
}

void VFX_ComposeParticleRingEx(Vector3 pos, const VFX_ParticleRingConfig *inCfg)
{
    if (!ParticleRing_FiniteVec3(pos)) return;
    VFX_ParticleRingConfig cfg = inCfg ? *inCfg : VFX_ParticleRing_DefaultConfig();
    if (!(cfg.scale > 0.0f) || !isfinite(cfg.scale)) return;

    SurfaceParticleRing_Init(cfg.variant);
    Vector3 normals[2];
    const int planeCount = ParticleRing_ResolvePlanes(&cfg, normals);
    const Vector3 center = { pos.x, pos.y + cfg.elevation, pos.z };
    const int countNum = (planeCount == 2) ? 3 : 1;
    const int countDen = (planeCount == 2) ? 4 : 1;
    for (int i = 0; i < planeCount; ++i)
        ParticleRing_SpawnSinglePlane(center, normals[i], &cfg, countNum, countDen);
}

void VFX_ComposeParticleRingPreset(Vector3 pos, Vector3 normal, VFX_ParticleRingPreset preset,
                                   VC_MaterialId matId, float scale, float severity01)
{
    VFX_ParticleRingConfig cfg = VFX_ParticleRing_DefaultConfig();
    cfg.scale = scale;
    cfg.severity01 = severity01;
    VFX_ParticleRing_ApplyPreset(&cfg, preset);
    cfg.material = matId;
    if (ParticleRing_FiniteVec3(normal) && Vector3LengthSqr(normal) > 1e-6f) {
        cfg.orientation = VFX_PARTICLE_RING_ORIENT_CUSTOM;
        cfg.normal = Vector3Normalize(normal);
        cfg.elevation = 0.0f;
    }
    VFX_ComposeParticleRingEx(pos, &cfg);
}

void VFX_ComposeSurfaceParticleRing(Vector3 pos, VC_MaterialId matId, float scale,
                                    float severity01, VFX_SurfaceParticleRingVariant variant)
{
    VFX_ParticleRingConfig cfg = VFX_ParticleRing_DefaultConfig();
    cfg.preset = VFX_PARTICLE_RING_PRESET_CUSTOM;
    cfg.variant = variant;
    cfg.orientation = VFX_PARTICLE_RING_ORIENT_GROUND;
    cfg.material = matId;
    cfg.elevation = 0.08f * scale;
    cfg.scale = scale;
    cfg.severity01 = severity01;
    cfg.innerRadius = Math_Mix(0.10f, 0.38f, Clamp(severity01, 0.0f, 1.0f));
    cfg.tiltOutDeg = 1.0f;
    cfg.drag = s_surfaceParticleRingDynamics.linearDragPerSecond;
    cfg.gravityScale = s_surfaceParticleRingDynamics.gravityScale;
    cfg.accentRatio = 0.50f;
    cfg.lobeStrength = 0.22f;
    VFX_ComposeParticleRingEx(pos, &cfg);
}

// Compatibility wrapper while gameplay migrations still refer to the old
// gameplay-oriented name. New callers should use VFX_ComposeParticleRingEx.
void VFX_ComposeGroundDustRing(Vector3 pos, VC_MaterialId matId, float scale, float severity01)
{
    VFX_ComposeSurfaceParticleRing(pos, matId, scale, severity01,
                                   VFX_SURFACE_PARTICLE_RING_VARIANT_DUST);
}
