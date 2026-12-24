// Generalized close-contact impact dust & wuxia flour-hit composition.
// Multi-layer one-shot event: hero core billow + directional/fan/ring spray
// with asymmetric lobes + velocity-stretched snap streaks + fine airborne grit.
// Snap-to-hang dynamics (high initial burst velocity + heavy exponential drag)
// reproduce the force and physical hang of practical film flour hits.
#include "core/vfx_surface_registry.h"
#include <string.h>

#ifndef PI
#define PI 3.1415926535f
#endif

#define IMPACT_DUST_ANIM_RATES      4
#define IMPACT_DUST_CORE_MAX        6
#define IMPACT_DUST_SPRAY_MAX       13
#define IMPACT_DUST_RING_MAX        11
#define IMPACT_DUST_STREAK_MAX      10
#define IMPACT_DUST_GRIT_MAX        18

typedef struct {
    Color base;
    Color shadow;
    float elemMix;      // [0..1] how strongly VC_MaterialId tints base
    float gritGravity;  // m/s^2 downward pull on fine specks
    float defaultDrag;  // air drag s^-1 for snap-to-hang clouds
    float backlit;      // Mie forward-scattering default
    float crispness;    // shader density/edge sharpness (u_smokeGain)
} ImpactDustMediumSpec;

static const ImpactDustMediumSpec s_impactDustMedia[VFX_IMPACT_DUST_MEDIUM_COUNT] = {
    [VFX_IMPACT_DUST_MEDIUM_AUTO] = {
        .base = {232, 220, 198, 255}, .shadow = {94, 84, 74, 255},
        .elemMix = 0.22f, .gritGravity = 4.6f, .defaultDrag = 6.2f,
        .backlit = 1.05f, .crispness = 1.15f,
    },
    [VFX_IMPACT_DUST_MEDIUM_FLOUR] = {
        .base = {248, 242, 228, 255}, .shadow = {138, 134, 128, 255},
        .elemMix = 0.04f, .gritGravity = 2.4f, .defaultDrag = 7.0f,
        .backlit = 1.35f, .crispness = 1.20f,
    },
    [VFX_IMPACT_DUST_MEDIUM_EARTH] = {
        .base = {216, 180, 134, 255}, .shadow = {86, 62, 42, 255},
        .elemMix = 0.14f, .gritGravity = 7.2f, .defaultDrag = 5.6f,
        .backlit = 0.90f, .crispness = 1.22f,
    },
    [VFX_IMPACT_DUST_MEDIUM_SNOW] = {
        .base = {238, 245, 255, 255}, .shadow = {100, 126, 158, 255},
        .elemMix = 0.06f, .gritGravity = 1.6f, .defaultDrag = 6.8f,
        .backlit = 1.45f, .crispness = 1.12f,
    },
    [VFX_IMPACT_DUST_MEDIUM_ASH] = {
        .base = {96, 90, 86, 255}, .shadow = {26, 23, 22, 255},
        .elemMix = 0.08f, .gritGravity = 2.1f, .defaultDrag = 5.4f,
        .backlit = 0.65f, .crispness = 1.24f,
    },
    [VFX_IMPACT_DUST_MEDIUM_STONE] = {
        .base = {196, 198, 202, 255}, .shadow = {68, 72, 78, 255},
        .elemMix = 0.06f, .gritGravity = 9.4f, .defaultDrag = 5.9f,
        .backlit = 0.85f, .crispness = 1.32f,
    },
    [VFX_IMPACT_DUST_MEDIUM_QI_MIST] = {
        .base = {234, 240, 248, 255}, .shadow = {78, 92, 114, 255},
        .elemMix = 0.68f, .gritGravity = 1.1f, .defaultDrag = 5.8f,
        .backlit = 1.55f, .crispness = 1.00f,
    },
};

static const VFX_SurfaceId s_impactDustSurfaces[VFX_IMPACT_DUST_VARIANT_COUNT] = {
    VFX_SURFACE_SMOKE_PUFF_LIGHT_NIAGARA,
    VFX_SURFACE_SMOKE_PUFF_DARK_NIAGARA,
    VFX_SURFACE_SMOKE_WISPY_NIAGARA,
    VFX_SURFACE_PLASMA_WISPS_NIAGARA,
    VFX_SURFACE_SMOKE_PUFF_LIGHT_NIAGARA, /* Unused by SHADER_DUST (procedural mode 7) */
};

static Texture2D s_impactDustTex[VFX_IMPACT_DUST_VARIANT_COUNT] = {0};
static Texture2D s_impactDustNormalTex[VFX_IMPACT_DUST_VARIANT_COUNT] = {0};
static SpriteAnim s_impactDustAnim[VFX_IMPACT_DUST_VARIANT_COUNT][IMPACT_DUST_ANIM_RATES];
static bool s_impactDustStyleReady[VFX_IMPACT_DUST_VARIANT_COUNT] = {0};

static SkillCurve s_impactDustCoreGrow = {0};
static SkillCurve s_impactDustCoreFade = {0};
static SkillCurve s_impactDustSprayGrow = {0};
static SkillCurve s_impactDustSprayFade = {0};
static SkillCurve s_impactDustStreakGrow = {0};
static SkillCurve s_impactDustStreakFade = {0};
static SkillCurve s_impactDustGritGrow = {0};
static SkillCurve s_impactDustGritFade = {0};
static SkillCurve s_impactDustRingGrow = {0};
static SkillCurve s_impactDustRingFade = {0};
static ForceField s_impactDustGritFields[VFX_IMPACT_DUST_MEDIUM_COUNT];
static ForceField s_impactDustBuoyRise = {0};
static ForceField s_impactDustBuoySettle = {0};
static bool s_impactDustSharedReady = false;

static VFX_ImpactDustConfig s_liveImpactDustCfg;
static bool s_liveImpactDustInit = false;

static int ImpactDust_StyleIndex(VFX_ImpactDustVariant variant)
{
    return (variant >= VFX_IMPACT_DUST_VARIANT_DUST_PUFF &&
            variant < VFX_IMPACT_DUST_VARIANT_COUNT) ? (int)variant : 0;
}

static int ImpactDust_ShapeIndex(VFX_ImpactDustShape shape)
{
    return (shape >= VFX_IMPACT_DUST_SHAPE_BURST &&
            shape < VFX_IMPACT_DUST_SHAPE_COUNT) ? (int)shape : 0;
}

static int ImpactDust_PresetIndex(VFX_ImpactDustPreset preset)
{
    return (preset >= VFX_IMPACT_DUST_PRESET_CUSTOM &&
            preset < VFX_IMPACT_DUST_PRESET_COUNT) ? (int)preset : 0;
}

static int ImpactDust_MediumIndex(VFX_ImpactDustMedium medium)
{
    return (medium >= VFX_IMPACT_DUST_MEDIUM_AUTO &&
            medium < VFX_IMPACT_DUST_MEDIUM_COUNT) ? (int)medium : 0;
}

static Color ImpactDust_MixColor(Color a, Color b, float t)
{
    float k = Clamp(t, 0.0f, 1.0f);
    return (Color){
        (unsigned char)Clamp((float)a.r + ((float)b.r - (float)a.r) * k, 0.0f, 255.0f),
        (unsigned char)Clamp((float)a.g + ((float)b.g - (float)a.g) * k, 0.0f, 255.0f),
        (unsigned char)Clamp((float)a.b + ((float)b.b - (float)a.b) * k, 0.0f, 255.0f),
        255
    };
}

static Color ImpactDust_ScaleColor(Color c, float mul, unsigned char alpha)
{
    return (Color){
        (unsigned char)Clamp((float)c.r * mul, 0.0f, 255.0f),
        (unsigned char)Clamp((float)c.g * mul, 0.0f, 255.0f),
        (unsigned char)Clamp((float)c.b * mul, 0.0f, 255.0f),
        alpha
    };
}

static bool ImpactDust_FiniteVec3(Vector3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static Vector3 ImpactDust_UnitDir(Vector3 dir)
{
    if (!ImpactDust_FiniteVec3(dir)) return (Vector3){0.0f, 1.0f, 0.0f};
    float lenSq = Vector3LengthSqr(dir);
    if (lenSq < 1e-6f) return (Vector3){0.0f, 1.0f, 0.0f};
    return Vector3Scale(dir, 1.0f / sqrtf(lenSq));
}

static void ImpactDust_InitShared(void)
{
    if (s_impactDustSharedReady) return;

    // Snap-to-hang curves: explode fast within first 4-10% of life, then hang & fray.
    FloatCurve_AddStop(&s_impactDustCoreGrow, 0.00f, 0.38f);
    FloatCurve_AddStop(&s_impactDustCoreGrow, 0.09f, 1.06f);
    FloatCurve_AddStop(&s_impactDustCoreGrow, 0.30f, 1.38f);
    FloatCurve_AddStop(&s_impactDustCoreGrow, 1.00f, 1.72f);

    FloatCurve_AddStop(&s_impactDustCoreFade, 0.00f, 0.22f);
    FloatCurve_AddStop(&s_impactDustCoreFade, 0.04f, 0.96f);
    FloatCurve_AddStop(&s_impactDustCoreFade, 0.22f, 0.80f);
    FloatCurve_AddStop(&s_impactDustCoreFade, 0.56f, 0.36f);
    FloatCurve_AddStop(&s_impactDustCoreFade, 1.00f, 0.00f);

    FloatCurve_AddStop(&s_impactDustSprayGrow, 0.00f, 0.44f);
    FloatCurve_AddStop(&s_impactDustSprayGrow, 0.12f, 1.12f);
    FloatCurve_AddStop(&s_impactDustSprayGrow, 0.40f, 1.48f);
    FloatCurve_AddStop(&s_impactDustSprayGrow, 1.00f, 1.88f);

    FloatCurve_AddStop(&s_impactDustSprayFade, 0.00f, 0.14f);
    FloatCurve_AddStop(&s_impactDustSprayFade, 0.05f, 0.92f);
    FloatCurve_AddStop(&s_impactDustSprayFade, 0.26f, 0.68f);
    FloatCurve_AddStop(&s_impactDustSprayFade, 0.62f, 0.25f);
    FloatCurve_AddStop(&s_impactDustSprayFade, 1.00f, 0.00f);

    FloatCurve_AddStop(&s_impactDustStreakGrow, 0.00f, 0.48f);
    FloatCurve_AddStop(&s_impactDustStreakGrow, 0.10f, 1.08f);
    FloatCurve_AddStop(&s_impactDustStreakGrow, 0.35f, 1.32f);
    FloatCurve_AddStop(&s_impactDustStreakGrow, 1.00f, 1.62f);

    FloatCurve_AddStop(&s_impactDustStreakFade, 0.00f, 0.10f);
    FloatCurve_AddStop(&s_impactDustStreakFade, 0.04f, 0.98f);
    FloatCurve_AddStop(&s_impactDustStreakFade, 0.26f, 0.56f);
    FloatCurve_AddStop(&s_impactDustStreakFade, 1.00f, 0.00f);

    FloatCurve_AddStop(&s_impactDustGritGrow, 0.00f, 0.85f);
    FloatCurve_AddStop(&s_impactDustGritGrow, 0.18f, 1.08f);
    FloatCurve_AddStop(&s_impactDustGritGrow, 0.72f, 0.84f);
    FloatCurve_AddStop(&s_impactDustGritGrow, 1.00f, 0.24f);

    FloatCurve_AddStop(&s_impactDustGritFade, 0.00f, 0.15f);
    FloatCurve_AddStop(&s_impactDustGritFade, 0.04f, 1.00f);
    FloatCurve_AddStop(&s_impactDustGritFade, 0.56f, 0.84f);
    FloatCurve_AddStop(&s_impactDustGritFade, 1.00f, 0.00f);

    FloatCurve_AddStop(&s_impactDustRingGrow, 0.00f, 0.45f);
    FloatCurve_AddStop(&s_impactDustRingGrow, 0.14f, 1.15f);
    FloatCurve_AddStop(&s_impactDustRingGrow, 0.45f, 1.48f);
    FloatCurve_AddStop(&s_impactDustRingGrow, 1.00f, 1.80f);

    FloatCurve_AddStop(&s_impactDustRingFade, 0.00f, 0.12f);
    FloatCurve_AddStop(&s_impactDustRingFade, 0.06f, 0.88f);
    FloatCurve_AddStop(&s_impactDustRingFade, 0.30f, 0.58f);
    FloatCurve_AddStop(&s_impactDustRingFade, 1.00f, 0.00f);

    // Pre-built static ForceFields (safe pointers for full particle lifetimes).
    for (int m = 0; m < VFX_IMPACT_DUST_MEDIUM_COUNT; ++m) {
        ForceField *f = &s_impactDustGritFields[m];
        ForceField_Clear(f);
        ForceField_AddLayer(f, (ForceLayer){
            .type = FORCE_GRAVITY_DIR,
            .direction = {0.0f, -1.0f, 0.0f},
            .strength = s_impactDustMedia[m].gritGravity,
        });
        ForceField_AddLayer(f, (ForceLayer){
            .type = FORCE_NOISE_CURL,
            .strength = (m == VFX_IMPACT_DUST_MEDIUM_FLOUR || m == VFX_IMPACT_DUST_MEDIUM_SNOW) ? 1.15f : 0.75f,
            .noiseScale = 1.6f,
            .noiseSpeed = 0.95f,
        });
    }

    ForceField_Clear(&s_impactDustBuoyRise);
    ForceField_AddLayer(&s_impactDustBuoyRise, (ForceLayer){
        .type = FORCE_GRAVITY_DIR,
        .direction = {0.0f, 1.0f, 0.0f},
        .strength = 0.65f,
    });
    ForceField_AddLayer(&s_impactDustBuoyRise, (ForceLayer){
        .type = FORCE_NOISE_CURL,
        .strength = 0.55f,
        .noiseScale = 1.25f,
        .noiseSpeed = 0.75f,
    });

    ForceField_Clear(&s_impactDustBuoySettle);
    ForceField_AddLayer(&s_impactDustBuoySettle, (ForceLayer){
        .type = FORCE_GRAVITY_DIR,
        .direction = {0.0f, -1.0f, 0.0f},
        .strength = 0.45f,
    });
    ForceField_AddLayer(&s_impactDustBuoySettle, (ForceLayer){
        .type = FORCE_NOISE_CURL,
        .strength = 0.42f,
        .noiseScale = 1.35f,
        .noiseSpeed = 0.65f,
    });

    s_impactDustSharedReady = true;
}

static void ImpactDust_Init(VFX_ImpactDustVariant variant)
{
    const int style = ImpactDust_StyleIndex(variant);
    ImpactDust_InitShared();
    if (s_impactDustStyleReady[style]) return;
    const VFX_SurfaceProfile *profile = VFX_SurfaceRegistry_Get(s_impactDustSurfaces[style]);
    if (profile != NULL && profile->body.id != 0) {
        static const float rateMul[IMPACT_DUST_ANIM_RATES] = {1.0f, 0.91f, 0.82f, 0.74f};
        s_impactDustTex[style] = profile->body;
        s_impactDustNormalTex[style] = profile->normalMap;
        for (int i = 0; i < IMPACT_DUST_ANIM_RATES; ++i)
            SpriteAnim_Init(&s_impactDustAnim[style][i], profile->flipbookColumns,
                            profile->flipbookRows, profile->flipbookFrames,
                            ((float)profile->flipbookFrames / 0.88f) * rateMul[i], ANIM_ONCE);
    }
    s_impactDustStyleReady[style] = true;
}

const char *VFX_ImpactDustVariant_Name(VFX_ImpactDustVariant variant)
{
    static const char *const names[VFX_IMPACT_DUST_VARIANT_COUNT] = {
        "DUST PUFF", "DARK SMOKE PUFF", "SMOKE WISP", "ENERGY WISP", "SHADER DUST"
    };
    return names[ImpactDust_StyleIndex(variant)];
}

const char *VFX_ImpactDustShape_Name(VFX_ImpactDustShape shape)
{
    static const char *const names[VFX_IMPACT_DUST_SHAPE_COUNT] = {
        "BURST", "DIRECTIONAL", "FAN PLANE", "GROUND RING", "BACK WAKE"
    };
    return names[ImpactDust_ShapeIndex(shape)];
}

const char *VFX_ImpactDustPreset_Name(VFX_ImpactDustPreset preset)
{
    static const char *const names[VFX_IMPACT_DUST_PRESET_COUNT] = {
        "CUSTOM", "PUNCH", "PALM STRIKE", "KICK", "CLASH", "GROUND SLAM", "QI IMPACT", "FOOTSTEP"
    };
    return names[ImpactDust_PresetIndex(preset)];
}

const char *VFX_ImpactDustMedium_Name(VFX_ImpactDustMedium medium)
{
    static const char *const names[VFX_IMPACT_DUST_MEDIUM_COUNT] = {
        "AUTO", "FLOUR", "EARTH", "SNOW", "ASH", "STONE", "QI MIST"
    };
    return names[ImpactDust_MediumIndex(medium)];
}

VFX_ImpactDustConfig VFX_ImpactDust_DefaultConfig(void)
{
    return (VFX_ImpactDustConfig){
        .preset = VFX_IMPACT_DUST_PRESET_PALM_STRIKE,
        .variant = VFX_IMPACT_DUST_VARIANT_SHADER_DUST,
        .shape = VFX_IMPACT_DUST_SHAPE_DIRECTIONAL,
        .medium = VFX_IMPACT_DUST_MEDIUM_FLOUR,
        .material = VC_MAT_EARTH,
        .direction = {0.82f, 0.22f, 0.53f},
        .scale = 1.5f,
        .severity01 = 1.0f,
        .coneAngleDeg = 48.0f,
        .speedMul = 1.0f,
        .hangDrag = 6.6f,
        .opacityMul = 0.96f,
        .lifetimeMul = 0.94f,
        .buoyancy = 0.14f,
        .backlitStrength = 1.30f,
        .recoilRatio = 0.30f,
        .coreRatio = 1.0f,
        .streakRatio = 0.90f,
        .gritRatio = 1.0f,
        .ringRatio = 0.85f,
        .collideGround = false,
        .groundY = 0.0f,
        .useWorldGround = false,
    };
}

void VFX_ImpactDust_ApplyPreset(VFX_ImpactDustConfig *cfg, VFX_ImpactDustPreset preset)
{
    if (!cfg) return;
    const VFX_ImpactDustVariant keepVariant = cfg->variant;
    const VC_MaterialId keepMat = cfg->material;
    const Vector3 keepDir = cfg->direction;
    const float keepScale = cfg->scale > 0.0f ? cfg->scale : 1.0f;
    const float keepSev = Clamp(cfg->severity01, 0.0f, 1.0f);

    VFX_ImpactDustConfig out = VFX_ImpactDust_DefaultConfig();
    out.variant = keepVariant;
    out.material = keepMat;
    out.direction = keepDir;
    out.scale = keepScale;
    out.severity01 = keepSev;
    out.preset = (VFX_ImpactDustPreset)ImpactDust_PresetIndex(preset);

    switch (out.preset) {
    case VFX_IMPACT_DUST_PRESET_PUNCH:
        out.shape = VFX_IMPACT_DUST_SHAPE_DIRECTIONAL;
        out.medium = VFX_IMPACT_DUST_MEDIUM_FLOUR;
        out.coneAngleDeg = 34.0f;
        out.speedMul = 1.08f;
        out.hangDrag = 7.6f;
        out.opacityMul = 0.96f;
        out.lifetimeMul = 0.86f;
        out.buoyancy = 0.08f;
        out.backlitStrength = 1.35f;
        out.recoilRatio = 0.24f;
        out.coreRatio = 0.78f;
        out.streakRatio = 0.84f;
        out.gritRatio = 0.88f;
        out.ringRatio = 0.52f;
        break;
    case VFX_IMPACT_DUST_PRESET_PALM_STRIKE:
        out.shape = VFX_IMPACT_DUST_SHAPE_DIRECTIONAL;
        out.medium = VFX_IMPACT_DUST_MEDIUM_FLOUR;
        out.coneAngleDeg = 52.0f;
        out.speedMul = 1.18f;
        out.hangDrag = 6.2f;
        out.opacityMul = 1.02f;
        out.lifetimeMul = 1.04f;
        out.buoyancy = 0.16f;
        out.backlitStrength = 1.35f;
        out.recoilRatio = 0.32f;
        out.coreRatio = 0.90f;
        out.streakRatio = 0.90f;
        out.gritRatio = 0.92f;
        out.ringRatio = 0.84f;
        break;
    case VFX_IMPACT_DUST_PRESET_KICK:
        out.shape = VFX_IMPACT_DUST_SHAPE_DIRECTIONAL;
        out.medium = VFX_IMPACT_DUST_MEDIUM_FLOUR;
        out.coneAngleDeg = 28.0f;
        out.speedMul = 1.32f;
        out.hangDrag = 6.0f;
        out.opacityMul = 0.94f;
        out.lifetimeMul = 0.90f;
        out.buoyancy = 0.04f;
        out.backlitStrength = 1.25f;
        out.recoilRatio = 0.16f;
        out.coreRatio = 0.66f;
        out.streakRatio = 0.96f;
        out.gritRatio = 0.92f;
        out.ringRatio = 0.54f;
        break;
    case VFX_IMPACT_DUST_PRESET_CLASH:
        out.shape = VFX_IMPACT_DUST_SHAPE_FAN_PLANE;
        out.medium = VFX_IMPACT_DUST_MEDIUM_FLOUR;
        out.coneAngleDeg = 18.0f;
        out.speedMul = 1.36f;
        out.hangDrag = 6.4f;
        out.opacityMul = 1.04f;
        out.lifetimeMul = 0.98f;
        out.buoyancy = 0.10f;
        out.backlitStrength = 1.45f;
        out.recoilRatio = 0.0f;
        out.coreRatio = 0.90f;
        out.streakRatio = 0.98f;
        out.gritRatio = 0.94f;
        out.ringRatio = 0.90f;
        break;
    case VFX_IMPACT_DUST_PRESET_GROUND_SLAM:
        out.shape = VFX_IMPACT_DUST_SHAPE_GROUND_RING;
        out.medium = VFX_IMPACT_DUST_MEDIUM_EARTH;
        out.coneAngleDeg = 68.0f;
        out.speedMul = 1.15f;
        out.hangDrag = 5.1f;
        out.opacityMul = 1.00f;
        out.lifetimeMul = 1.08f;
        out.buoyancy = -0.18f;
        out.backlitStrength = 0.95f;
        out.recoilRatio = 0.0f;
        out.coreRatio = 0.84f;
        out.streakRatio = 0.65f;
        out.gritRatio = 0.90f;
        out.ringRatio = 0.90f;
        out.collideGround = true;
        break;
    case VFX_IMPACT_DUST_PRESET_QI_IMPACT:
        out.shape = VFX_IMPACT_DUST_SHAPE_FAN_PLANE;
        out.medium = VFX_IMPACT_DUST_MEDIUM_QI_MIST;
        out.coneAngleDeg = 42.0f;
        out.speedMul = 1.24f;
        out.hangDrag = 5.6f;
        out.opacityMul = 0.92f;
        out.lifetimeMul = 1.02f;
        out.buoyancy = 0.22f;
        out.backlitStrength = 1.65f;
        out.recoilRatio = 0.22f;
        out.coreRatio = 0.92f;
        out.streakRatio = 0.95f;
        out.gritRatio = 0.85f;
        out.ringRatio = 0.95f;
        break;
    case VFX_IMPACT_DUST_PRESET_FOOTSTEP:
        out.shape = VFX_IMPACT_DUST_SHAPE_GROUND_RING;
        out.medium = VFX_IMPACT_DUST_MEDIUM_EARTH;
        out.coneAngleDeg = 72.0f;
        out.speedMul = 0.58f;
        out.hangDrag = 5.8f;
        out.opacityMul = 0.65f;
        out.lifetimeMul = 0.72f;
        out.buoyancy = -0.05f;
        out.backlitStrength = 0.80f;
        out.recoilRatio = 0.0f;
        out.coreRatio = 0.42f;
        out.streakRatio = 0.0f;
        out.gritRatio = 0.28f;
        out.ringRatio = 0.52f;
        out.collideGround = true;
        break;
    case VFX_IMPACT_DUST_PRESET_CUSTOM:
    default:
        break;
    }
    *cfg = out;
}

VFX_ImpactDustConfig *VFX_ImpactDust_GetLiveConfig(void)
{
    if (!s_liveImpactDustInit) {
        s_liveImpactDustCfg = VFX_ImpactDust_DefaultConfig();
        const char *presetEnv = getenv("WUXING_IMPACT_DUST_PRESET");
        if (presetEnv) {
            static const char *const keys[VFX_IMPACT_DUST_PRESET_COUNT] = {
                "custom", "punch", "palm", "kick", "clash", "slam", "qi", "footstep"
            };
            for (int i = 0; i < VFX_IMPACT_DUST_PRESET_COUNT; ++i) {
                if (strcmp(presetEnv, keys[i]) == 0) {
                    VFX_ImpactDust_ApplyPreset(&s_liveImpactDustCfg, (VFX_ImpactDustPreset)i);
                    break;
                }
            }
        }
        const char *varEnv = getenv("WUXING_IMPACT_DUST_VARIANT");
        if (varEnv) {
            static const char *const vkeys[VFX_IMPACT_DUST_VARIANT_COUNT] = {
                "dust_puff", "dark_smoke", "smoke_wisp", "energy_wisp", "shader_dust"
            };
            for (int i = 0; i < VFX_IMPACT_DUST_VARIANT_COUNT; ++i) {
                if (strcmp(varEnv, vkeys[i]) == 0) {
                    s_liveImpactDustCfg.variant = (VFX_ImpactDustVariant)i;
                    break;
                }
            }
        }
        const char *medEnv = getenv("WUXING_IMPACT_DUST_MEDIUM");
        if (medEnv) {
            static const char *const mkeys[VFX_IMPACT_DUST_MEDIUM_COUNT] = {
                "auto", "flour", "earth", "snow", "ash", "stone", "qi"
            };
            for (int i = 0; i < VFX_IMPACT_DUST_MEDIUM_COUNT; ++i) {
                if (strcmp(medEnv, mkeys[i]) == 0) {
                    s_liveImpactDustCfg.medium = (VFX_ImpactDustMedium)i;
                    break;
                }
            }
        }
        s_liveImpactDustInit = true;
    }
    return &s_liveImpactDustCfg;
}

int VFX_ImpactDust_GetParams(VFX_ImpactDustConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    static const char *const presetNames[VFX_IMPACT_DUST_PRESET_COUNT] = {
        "Custom", "Punch", "Palm Strike", "Kick", "Clash", "Ground Slam", "Qi Impact", "Footstep"
    };
    static const char *const variantNames[VFX_IMPACT_DUST_VARIANT_COUNT] = {
        "Dust Puff", "Dark Smoke", "Smoke Wisp", "Energy Wisp", "Shader Dust"
    };
    static const char *const shapeNames[VFX_IMPACT_DUST_SHAPE_COUNT] = {
        "Burst", "Directional", "Fan Plane", "Ground Ring", "Back Wake"
    };
    static const char *const mediumNames[VFX_IMPACT_DUST_MEDIUM_COUNT] = {
        "Auto", "Flour", "Earth", "Snow", "Ash", "Stone", "Qi Mist"
    };
    static const char *const matNames[VC_MAT_COUNT] = {
        [VC_MAT_FIRE] = "FIRE", [VC_MAT_ICE] = "ICE", [VC_MAT_WATER] = "WATER",
        [VC_MAT_LIGHTNING] = "LIGHTNING", [VC_MAT_EARTH] = "EARTH", [VC_MAT_WOOD] = "WOOD",
        [VC_MAT_METAL] = "METAL", [VC_MAT_TAIJI] = "TAIJI", [VC_MAT_HOLY] = "HOLY",
        [VC_MAT_VOID] = "VOID", [VC_MAT_POISON] = "POISON", [VC_MAT_QI] = "QI"
    };
    const VFX_ParamDef params[] = {
        { "Preset", "Dust", VFX_PARAM_ENUM, &cfg->preset, 0, VFX_IMPACT_DUST_PRESET_COUNT - 1,
          .enumNames = presetNames, .enumCount = VFX_IMPACT_DUST_PRESET_COUNT },
        { "Variant", "Dust", VFX_PARAM_ENUM, &cfg->variant, 0, VFX_IMPACT_DUST_VARIANT_COUNT - 1,
          .enumNames = variantNames, .enumCount = VFX_IMPACT_DUST_VARIANT_COUNT },
        { "Shape", "Dust", VFX_PARAM_ENUM, &cfg->shape, 0, VFX_IMPACT_DUST_SHAPE_COUNT - 1,
          .enumNames = shapeNames, .enumCount = VFX_IMPACT_DUST_SHAPE_COUNT },
        { "Medium", "Style", VFX_PARAM_ENUM, &cfg->medium, 0, VFX_IMPACT_DUST_MEDIUM_COUNT - 1,
          .enumNames = mediumNames, .enumCount = VFX_IMPACT_DUST_MEDIUM_COUNT },
        { "Element", "Style", VFX_PARAM_ENUM, &cfg->material, 0, VC_MAT_COUNT - 1,
          .enumNames = matNames, .enumCount = VC_MAT_COUNT },
        { "Scale", "Shape", VFX_PARAM_FLOAT, &cfg->scale, .minFloat = 0.25f, .maxFloat = 4.0f, .stepFloat = 0.1f },
        { "Severity", "Shape", VFX_PARAM_FLOAT, &cfg->severity01, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Cone Deg", "Shape", VFX_PARAM_FLOAT, &cfg->coneAngleDeg, .minFloat = 12.0f, .maxFloat = 85.0f, .stepFloat = 2.0f },
        { "Speed Mul", "Motion", VFX_PARAM_FLOAT, &cfg->speedMul, .minFloat = 0.2f, .maxFloat = 2.5f, .stepFloat = 0.05f },
        { "Hang Drag", "Motion", VFX_PARAM_FLOAT, &cfg->hangDrag, .minFloat = 0.5f, .maxFloat = 12.0f, .stepFloat = 0.25f },
        { "Buoyancy", "Motion", VFX_PARAM_FLOAT, &cfg->buoyancy, .minFloat = -1.5f, .maxFloat = 1.5f, .stepFloat = 0.05f },
        { "Opacity", "Optics", VFX_PARAM_FLOAT, &cfg->opacityMul, .minFloat = 0.2f, .maxFloat = 2.0f, .stepFloat = 0.05f },
        { "Lifetime", "Optics", VFX_PARAM_FLOAT, &cfg->lifetimeMul, .minFloat = 0.3f, .maxFloat = 2.5f, .stepFloat = 0.05f },
        { "Backlit", "Optics", VFX_PARAM_FLOAT, &cfg->backlitStrength, .minFloat = 0.0f, .maxFloat = 2.5f, .stepFloat = 0.1f },
        { "Recoil", "Layers", VFX_PARAM_FLOAT, &cfg->recoilRatio, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Core", "Layers", VFX_PARAM_FLOAT, &cfg->coreRatio, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Streaks", "Layers", VFX_PARAM_FLOAT, &cfg->streakRatio, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Grit", "Layers", VFX_PARAM_FLOAT, &cfg->gritRatio, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Ring", "Layers", VFX_PARAM_FLOAT, &cfg->ringRatio, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Collide Ground", "Physics", VFX_PARAM_BOOL, &cfg->collideGround },
    };
    const int count = (int)(sizeof(params) / sizeof(params[0]));
    const int written = maxParams < count ? maxParams : count;
    memcpy(outParams, params, (size_t)written * sizeof(params[0]));
    return written;
}

static void ImpactDust_ResolveColors(const VFX_ImpactDustConfig *cfg, bool energy,
                                     Color *outBase, Color *outShadow,
                                     const ImpactDustMediumSpec **outSpec)
{
    const int medIdx = ImpactDust_MediumIndex(cfg->medium);
    const ImpactDustMediumSpec *spec = &s_impactDustMedia[medIdx];
    const VFX_ElementMaterial *mat = VFX_Material(cfg->material);
    Color base = spec->base;
    Color shadow = spec->shadow;

    if (energy) {
        Color glow = mat ? mat->glow : (Color){150, 220, 255, 255};
        base = ImpactDust_MixColor(glow, (Color){245, 250, 255, 255}, 0.30f);
        shadow = mat ? mat->body : glow;
    } else if (mat) {
        Color elemSrc = (medIdx == VFX_IMPACT_DUST_MEDIUM_QI_MIST) ? mat->glow : mat->body;
        base = ImpactDust_MixColor(base, elemSrc, spec->elemMix);
        if (medIdx == VFX_IMPACT_DUST_MEDIUM_QI_MIST)
            shadow = ImpactDust_MixColor(mat->body, (Color){36, 40, 52, 255}, 0.38f);
    }
    if (cfg->tintOverride.a > 0) base = VC_WithAlpha(cfg->tintOverride, 255);
    if (cfg->shadowOverride.a > 0) shadow = VC_WithAlpha(cfg->shadowOverride, 255);

    *outBase = base;
    *outShadow = shadow;
    *outSpec = spec;
}

static void ImpactDust_SetupSurface(ParticleConfig *p, int style, bool shaderDust,
                                    bool energy, bool useShaderGrit, int animIdx,
                                    Color shadowCol, float crispness, float backlit)
{
    if (useShaderGrit || shaderDust) {
        p->render.blendMode = VFX_BLEND_ALPHA;
        p->render.volumeSheet = 7;
        p->render.smokeTint = VC_WithAlpha(shadowCol, 255);
        p->render.smokeGain = crispness;
        p->render.heatGain = backlit;
        p->render.unlit = 0;
        return;
    }
    p->render.texture = s_impactDustTex[style];
    p->render.blendMode = energy ? VFX_BLEND_ADDITIVE : VFX_BLEND_ALPHA;
    p->spriteAnim = &s_impactDustAnim[style][animIdx % IMPACT_DUST_ANIM_RATES];
    // Smoke sheets are packed directional EOO data, never display RGB.
    if (!energy) {
        p->render.smokeSheet = 1;
        p->render.normalTex = s_impactDustNormalTex[style];
        p->render.unlit = 0;
    } else {
        p->render.unlit = 1;
        p->render.emissiveBoost = 1.35f;
    }
}

static float ImpactDust_LobeGain(float angle, int lobeFreq, float lobePhase)
{
    return 0.72f + 0.48f * (0.5f + 0.5f * cosf(angle * (float)lobeFreq + lobePhase));
}

// One bounded multi-layer contact event. Zero heap allocations.
void VFX_ComposeImpactDustEx(Vector3 pos, const VFX_ImpactDustConfig *inCfg)
{
    if (!ImpactDust_FiniteVec3(pos)) return;
    VFX_ImpactDustConfig cfg = inCfg ? *inCfg : VFX_ImpactDust_DefaultConfig();
    if (!(cfg.scale > 0.0f) || !isfinite(cfg.scale)) return;

    const int style = ImpactDust_StyleIndex(cfg.variant);
    const VFX_ImpactDustVariant variant = (VFX_ImpactDustVariant)style;
    const VFX_ImpactDustShape shape = (VFX_ImpactDustShape)ImpactDust_ShapeIndex(cfg.shape);
    const bool energy = (variant == VFX_IMPACT_DUST_VARIANT_ENERGY_WISP);
    const bool shaderDust = (variant == VFX_IMPACT_DUST_VARIANT_SHADER_DUST);
    ImpactDust_Init(variant);
    if (!shaderDust && s_impactDustTex[style].id == 0) return;

    const float scale = cfg.scale;
    const float sev = Clamp(cfg.severity01, 0.0f, 1.0f);
    const float coneRad = Clamp(cfg.coneAngleDeg > 0.0f ? cfg.coneAngleDeg : 48.0f, 12.0f, 85.0f) * DEG2RAD;
    const float speedMul = Clamp(cfg.speedMul > 0.0f ? cfg.speedMul : 1.0f, 0.2f, 2.5f);
    const float opacityMul = Clamp(cfg.opacityMul > 0.0f ? cfg.opacityMul : 1.0f, 0.2f, 2.0f);
    const float lifeMul = Clamp(cfg.lifetimeMul > 0.0f ? cfg.lifetimeMul : 1.0f, 0.3f, 2.5f);
    const float coreRatio = Clamp(cfg.coreRatio, 0.0f, 1.0f);
    const float streakRatio = Clamp(cfg.streakRatio, 0.0f, 1.0f);
    const float gritRatio = Clamp(cfg.gritRatio, 0.0f, 1.0f);
    const float ringRatio = Clamp(cfg.ringRatio, 0.0f, 1.0f);
    const float recoilRatio = Clamp(cfg.recoilRatio, 0.0f, 1.0f);

    Color baseColor, shadowColor;
    const ImpactDustMediumSpec *med;
    ImpactDust_ResolveColors(&cfg, energy, &baseColor, &shadowColor, &med);
    const int medIdx = ImpactDust_MediumIndex(cfg.medium);
    const float drag = Clamp(cfg.hangDrag > 0.0f ? cfg.hangDrag : med->defaultDrag, 0.5f, 12.0f);
    const float backlit = Clamp(cfg.backlitStrength >= 0.0f ? cfg.backlitStrength : med->backlit, 0.0f, 2.5f);
    const float crispness = med->crispness;

    const ForceField *puffField = (cfg.buoyancy > 0.06f) ? &s_impactDustBuoyRise
                                : (cfg.buoyancy < -0.06f) ? &s_impactDustBuoySettle
                                : NULL;
    const ForceField *gritField = &s_impactDustGritFields[medIdx];

    float floorY = cfg.groundY;
    if (cfg.collideGround && cfg.useWorldGround) {
        float h = VFX_GroundHeightFromMap(pos.x, pos.z, NULL);
        if (isfinite(h)) floorY = h;
    }

    // Orthonormal strike frame (dir = strike axis / surface normal).
    Vector3 dir = ImpactDust_UnitDir(cfg.direction);
    Vector3 sideA, sideB;
    VC_PlaneFrame(dir, &sideA, &sideB);
    Vector3 ringAxis = (shape == VFX_IMPACT_DUST_SHAPE_GROUND_RING) ? (Vector3){0.0f, 1.0f, 0.0f} : dir;
    Vector3 ringA, ringB;
    VC_PlaneFrame(ringAxis, &ringA, &ringB);

    const float lobePhase = Random01() * 2.0f * PI;
    const int lobeFreq = (Random01() < 0.5f) ? 2 : 3;
    const float baseAlpha = Clamp((energy ? 0.48f : (shaderDust ? 0.62f : 0.62f))
                                * (0.70f + 0.30f * sev) * opacityMul, 0.08f, 0.84f);
    const unsigned char alphaCore   = (unsigned char)Clamp(baseAlpha * 255.0f, 18.0f, 214.0f);
    const unsigned char alphaSpray  = (unsigned char)Clamp(baseAlpha * 0.84f * 255.0f, 16.0f, 192.0f);
    const unsigned char alphaRing   = (unsigned char)Clamp(baseAlpha * 0.78f * 255.0f, 14.0f, 180.0f);
    const unsigned char alphaStreak = (unsigned char)Clamp(baseAlpha * 0.90f * 255.0f, 18.0f, 206.0f);
    const unsigned char alphaGrit   = (unsigned char)Clamp((energy ? 0.78f : (shaderDust ? 0.76f : 0.66f)) * opacityMul * 255.0f, 22.0f, 224.0f);

    // ── Layer A: Hero Core Billow ───────────────────────────────────────────
    const int coreCount = (int)(coreRatio * (1.0f + 5.0f * sev) + 0.5f);
    for (int i = 0; i < coreCount && i < IMPACT_DUST_CORE_MAX; ++i) {
        const float ang = ((float)i / (float)(coreCount > 0 ? coreCount : 1)) * 2.0f * PI + (Random01() - 0.5f) * 0.55f;
        const float rOff = (i == 0 ? 0.02f : Math_Mix(0.06f, 0.22f, Random01())) * scale;
        const float fwdOff = (shape == VFX_IMPACT_DUST_SHAPE_DIRECTIONAL ? Math_Mix(0.04f, 0.16f, Random01()) : 0.0f) * scale;
        Vector3 spawn = Vector3Add(pos, Vector3Add(Vector3Scale(sideA, cosf(ang) * rOff),
                                                   Vector3Scale(sideB, sinf(ang) * rOff)));
        spawn = Vector3Add(spawn, Vector3Scale(dir, fwdOff));
        if (shape == VFX_IMPACT_DUST_SHAPE_GROUND_RING) spawn.y += 0.14f * scale;

        float speed = (i == 0 ? Math_Mix(0.25f, 0.70f, Random01())
                              : Math_Mix(0.85f, 2.65f, Random01())) * scale * speedMul;
        Vector3 vel = Vector3Add(Vector3Scale(sideA, cosf(ang) * speed * 0.7f),
                                 Vector3Scale(sideB, sinf(ang) * speed * 0.7f));
        if (shape == VFX_IMPACT_DUST_SHAPE_DIRECTIONAL || shape == VFX_IMPACT_DUST_SHAPE_BACK_WAKE)
            vel = Vector3Add(vel, Vector3Scale(dir, speed * 0.85f));
        else
            vel.y += Math_Mix(0.18f, 0.85f, Random01()) * scale * speedMul;

        Color tint = ImpactDust_ScaleColor(baseColor, Math_Mix(0.90f, 1.10f, Random01()), alphaCore);
        ParticleConfig p = {
            .position = spawn,
            .velocity = vel,
            .radius = (i == 0 ? Math_Mix(0.46f, 0.62f, Random01())
                              : Math_Mix(0.32f, 0.56f, Random01())) * scale * (0.80f + 0.25f * sev),
            .lifetime = Math_Mix(0.76f, 1.24f, Random01()) * lifeMul,
            .colorStart = tint,
            .colorEnd = VC_WithAlpha(tint, 0),
            .radiusCurve = &s_impactDustCoreGrow,
            .alphaCurve = &s_impactDustCoreFade,
            .drag = drag * 1.12f,
            .windInfluence = 0.65f,
            .forceField = puffField,
            .rotation = Random01() * 2.0f * PI,
            .angularVelocity = (Random01() - 0.5f) * 0.55f,
            .spriteAnimPhase = (i == 0) ? 0.0f : Random01() * 0.14f,
            .physics = { .receiveMotionFields = true, .spatialMotionOnly = true },
        };
        ImpactDust_SetupSurface(&p, style, shaderDust, energy, false, i, shadowColor,
                                crispness * 1.08f, backlit);
        SpawnParticle(p);
    }

    // ── Layer B: Asymmetric Spray / Directional Cone / Clash Fan ────────────
    const int sprayCount = 5 + (int)(sev * (IMPACT_DUST_SPRAY_MAX - 5) + 0.5f);
    for (int i = 0; i < sprayCount && i < IMPACT_DUST_SPRAY_MAX; ++i) {
        const float u = ((float)i + Random01() * 0.55f) / (float)sprayCount;
        const float ang = u * 2.0f * PI;
        const float lobe = ImpactDust_LobeGain(ang, lobeFreq, lobePhase);
        Vector3 launchDir;
        float speedBase;

        if (shape == VFX_IMPACT_DUST_SHAPE_DIRECTIONAL) {
            bool isRecoil = (recoilRatio > 0.01f && Random01() < recoilRatio);
            if (isRecoil) {
                float tilt = Math_Mix(-0.22f, 0.22f, Random01());
                Vector3 rad = Vector3Add(Vector3Scale(sideA, cosf(ang)), Vector3Scale(sideB, sinf(ang)));
                launchDir = Vector3Normalize(Vector3Add(Vector3Scale(dir, -0.35f + tilt), rad));
                speedBase = Math_Mix(2.4f, 4.8f, Random01()) * lobe;
            } else {
                launchDir = VC_DirConeUniform(dir, coneRad, Random01(), Random01());
                speedBase = Math_Mix(3.0f, 5.8f, Random01()) * (0.76f + 0.28f * lobe);
            }
        } else if (shape == VFX_IMPACT_DUST_SHAPE_FAN_PLANE) {
            float axialSpread = (Random01() - 0.5f) * 0.24f;
            Vector3 rad = Vector3Add(Vector3Scale(sideA, cosf(ang)), Vector3Scale(sideB, sinf(ang)));
            launchDir = Vector3Normalize(Vector3Add(rad, Vector3Scale(dir, axialSpread)));
            speedBase = Math_Mix(4.4f, 8.8f, Random01()) * lobe;
        } else if (shape == VFX_IMPACT_DUST_SHAPE_GROUND_RING) {
            Vector3 rad = Vector3Add(Vector3Scale(ringA, cosf(ang)), Vector3Scale(ringB, sinf(ang)));
            launchDir = Vector3Normalize((Vector3){rad.x, Math_Mix(0.14f, 0.42f, Random01()), rad.z});
            speedBase = Math_Mix(3.4f, 6.8f, Random01()) * lobe;
        } else if (shape == VFX_IMPACT_DUST_SHAPE_BACK_WAKE) {
            bool back = (i % 3 != 0);
            Vector3 axis = back ? Vector3Negate(dir) : dir;
            launchDir = VC_DirConeUniform(axis, coneRad * (back ? 0.85f : 1.15f), Random01(), Random01());
            speedBase = Math_Mix(back ? 4.2f : 2.6f, back ? 8.2f : 4.8f, Random01()) * lobe;
        } else {
            // BURST: 3D asymmetric hemisphere/radial blast with gentle upward lift.
            Vector3 rad = Vector3Add(Vector3Scale(sideA, cosf(ang)), Vector3Scale(sideB, sinf(ang)));
            float lift = Math_Mix(-0.12f, 0.62f, Random01());
            launchDir = Vector3Normalize(Vector3Add(rad, Vector3Scale(dir, lift)));
            speedBase = Math_Mix(2.8f, 6.2f, Random01()) * lobe;
        }

        const float speed = speedBase * scale * speedMul * (0.68f + 0.42f * sev);
        Vector3 spawn = Vector3Add(pos, Vector3Scale(launchDir, Math_Mix(0.06f, 0.24f, Random01()) * scale));
        if (shape == VFX_IMPACT_DUST_SHAPE_GROUND_RING) spawn.y += 0.08f * scale;

        Color tint = ImpactDust_ScaleColor(baseColor, Math_Mix(0.84f, 1.14f, Random01()), alphaSpray);
        ParticleConfig p = {
            .position = spawn,
            .velocity = Vector3Scale(launchDir, speed),
            .radius = Math_Mix(0.24f, 0.50f, Random01()) * scale * (0.76f + 0.30f * sev),
            .lifetime = Math_Mix(0.68f, 1.38f, Random01()) * lifeMul,
            .colorStart = tint,
            .colorEnd = VC_WithAlpha(tint, 0),
            .radiusCurve = &s_impactDustSprayGrow,
            .alphaCurve = &s_impactDustSprayFade,
            .drag = drag * Math_Mix(0.95f, 1.15f, Random01()),
            .windInfluence = 0.85f,
            .forceField = puffField,
            .rotation = Random01() * 2.0f * PI,
            .angularVelocity = (Random01() - 0.5f) * 0.90f,
            .spriteAnimPhase = Random01() * 0.18f,
            .physics = {
                .collisionEnabled = cfg.collideGround,
                .collisionElasticity = 0.06f,
                .collisionFloorY = floorY,
                .receiveMotionFields = true,
                .spatialMotionOnly = true,
            },
        };
        ImpactDust_SetupSurface(&p, style, shaderDust, energy, false, i, shadowColor,
                                crispness * Math_Mix(0.88f, 1.12f, Random01()), backlit);
        SpawnParticle(p);
    }

    // ── Layer C: Low Collar / Equatorial Shock Skirt ────────────────────────
    const int ringCount = (int)(ringRatio * (3.0f + 8.0f * sev) + 0.5f);
    for (int i = 0; i < ringCount && i < IMPACT_DUST_RING_MAX; ++i) {
        const float u = ((float)i + (Random01() - 0.5f) * 0.35f) / (float)(ringCount > 0 ? ringCount : 1);
        const float ang = u * 2.0f * PI;
        const float lobe = ImpactDust_LobeGain(ang, lobeFreq, lobePhase + 0.65f);
        Vector3 rad = Vector3Add(Vector3Scale(ringA, cosf(ang)), Vector3Scale(ringB, sinf(ang)));
        Vector3 launchDir = (shape == VFX_IMPACT_DUST_SHAPE_GROUND_RING)
            ? Vector3Normalize((Vector3){rad.x, Math_Mix(0.04f, 0.18f, Random01()), rad.z})
            : Vector3Normalize(Vector3Add(rad, Vector3Scale(ringAxis, (Random01() - 0.5f) * 0.16f)));
        const float speed = Math_Mix(3.8f, 7.2f, Random01()) * lobe * scale * speedMul * (0.65f + 0.40f * sev);
        Vector3 spawn = Vector3Add(pos, Vector3Scale(rad, Math_Mix(0.10f, 0.28f, Random01()) * scale));
        if (shape == VFX_IMPACT_DUST_SHAPE_GROUND_RING) spawn.y += 0.05f * scale;

        Color tint = ImpactDust_ScaleColor(baseColor, Math_Mix(0.86f, 1.08f, Random01()), alphaRing);
        ParticleConfig p = {
            .position = spawn,
            .velocity = Vector3Scale(launchDir, speed),
            .radius = Math_Mix(0.18f, 0.36f, Random01()) * scale * (0.75f + 0.30f * sev),
            .lifetime = Math_Mix(0.58f, 1.08f, Random01()) * lifeMul,
            .colorStart = tint,
            .colorEnd = VC_WithAlpha(tint, 0),
            .radiusCurve = &s_impactDustRingGrow,
            .alphaCurve = &s_impactDustRingFade,
            .drag = drag * 1.18f,
            .windInfluence = 0.72f,
            .forceField = puffField,
            .rotation = Random01() * 2.0f * PI,
            .angularVelocity = (Random01() - 0.5f) * 0.70f,
            .spriteAnimPhase = Random01() * 0.16f,
            .physics = {
                .collisionEnabled = cfg.collideGround,
                .collisionElasticity = 0.04f,
                .collisionFloorY = floorY,
                .receiveMotionFields = true,
                .spatialMotionOnly = true,
            },
        };
        ImpactDust_SetupSurface(&p, style, shaderDust, energy, false, i, shadowColor,
                                crispness * 0.96f, backlit * 1.08f);
        SpawnParticle(p);
    }

    // ── Layer D: High-Velocity Stretched Snap Streaks (force readability!) ──
    const int streakCount = (int)(streakRatio * (3.0f + 7.0f * sev) + 0.5f);
    for (int i = 0; i < streakCount && i < IMPACT_DUST_STREAK_MAX; ++i) {
        const float ang = ((float)i + Random01() * 0.5f) / (float)(streakCount > 0 ? streakCount : 1) * 2.0f * PI;
        const float lobe = ImpactDust_LobeGain(ang, lobeFreq, lobePhase);
        Vector3 launchDir;
        if (shape == VFX_IMPACT_DUST_SHAPE_DIRECTIONAL) {
            launchDir = VC_DirConeUniform(dir, coneRad * 0.78f, Random01(), Random01());
        } else if (shape == VFX_IMPACT_DUST_SHAPE_BACK_WAKE) {
            launchDir = VC_DirConeUniform(Vector3Negate(dir), coneRad * 0.65f, Random01(), Random01());
        } else if (shape == VFX_IMPACT_DUST_SHAPE_GROUND_RING) {
            Vector3 rad = Vector3Add(Vector3Scale(ringA, cosf(ang)), Vector3Scale(ringB, sinf(ang)));
            launchDir = Vector3Normalize((Vector3){rad.x, Math_Mix(0.10f, 0.34f, Random01()), rad.z});
        } else {
            Vector3 rad = Vector3Add(Vector3Scale(sideA, cosf(ang)), Vector3Scale(sideB, sinf(ang)));
            launchDir = Vector3Normalize(Vector3Add(rad, Vector3Scale(dir, (Random01() - 0.5f) * 0.22f)));
        }

        const float speed = Math_Mix(6.2f, 12.2f, Random01()) * lobe * scale * speedMul * (0.72f + 0.38f * sev);
        Vector3 spawn = Vector3Add(pos, Vector3Scale(launchDir, Math_Mix(0.08f, 0.22f, Random01()) * scale));
        Color tint = ImpactDust_ScaleColor(baseColor, Math_Mix(0.95f, 1.16f, Random01()), alphaStreak);
        ParticleConfig p = {
            .position = spawn,
            .velocity = Vector3Scale(launchDir, speed),
            .radius = Math_Mix(0.09f, 0.17f, Random01()) * scale * (0.80f + 0.28f * sev),
            .lifetime = Math_Mix(0.32f, 0.62f, Random01()) * lifeMul,
            .colorStart = tint,
            .colorEnd = VC_WithAlpha(tint, 0),
            .radiusCurve = &s_impactDustStreakGrow,
            .alphaCurve = &s_impactDustStreakFade,
            .drag = drag * 0.92f,
            .windInfluence = 0.55f,
            .spriteAnimPhase = Random01() * 0.10f,
            .render.facingMode = VFX_FACING_VELOCITY,
            .render.stretchStrength = 0.72f,
            .render.stretchMinSpeed = 0.35f,
        };
        ImpactDust_SetupSurface(&p, style, shaderDust, energy, false, i, shadowColor,
                                crispness * 1.15f, backlit * 1.15f);
        SpawnParticle(p);
    }

    // ── Layer E: Crisp Airborne Flour Grit / Powder Flecks (tactile realism) ─
    const int gritCount = (int)(gritRatio * (5.0f + 13.0f * sev) + 0.5f);
    for (int i = 0; i < gritCount && i < IMPACT_DUST_GRIT_MAX; ++i) {
        const float ang = Random01() * 2.0f * PI;
        Vector3 launchDir;
        if (shape == VFX_IMPACT_DUST_SHAPE_DIRECTIONAL) {
            launchDir = VC_DirConeUniform(dir, coneRad * 1.12f, Random01(), Random01());
        } else if (shape == VFX_IMPACT_DUST_SHAPE_FAN_PLANE) {
            Vector3 rad = Vector3Add(Vector3Scale(sideA, cosf(ang)), Vector3Scale(sideB, sinf(ang)));
            launchDir = Vector3Normalize(Vector3Add(rad, Vector3Scale(dir, (Random01() - 0.5f) * 0.35f)));
        } else if (shape == VFX_IMPACT_DUST_SHAPE_GROUND_RING) {
            Vector3 rad = Vector3Add(Vector3Scale(ringA, cosf(ang)), Vector3Scale(ringB, sinf(ang)));
            launchDir = Vector3Normalize((Vector3){rad.x, Math_Mix(0.28f, 0.85f, Random01()), rad.z});
        } else if (shape == VFX_IMPACT_DUST_SHAPE_BACK_WAKE) {
            launchDir = VC_DirConeUniform(Vector3Negate(dir), coneRad * 0.95f, Random01(), Random01());
        } else {
            Vector3 rad = Vector3Add(Vector3Scale(sideA, cosf(ang)), Vector3Scale(sideB, sinf(ang)));
            launchDir = Vector3Normalize(Vector3Add(rad, Vector3Scale(dir, Math_Mix(-0.30f, 0.85f, Random01()))));
        }

        const float speed = Math_Mix(5.4f, 11.8f, Random01()) * scale * speedMul * (0.68f + 0.42f * sev);
        Vector3 spawn = Vector3Add(pos, Vector3Scale(launchDir, Math_Mix(0.06f, 0.28f, Random01()) * scale));
        Color tint = ImpactDust_ScaleColor(baseColor, Math_Mix(0.88f, 1.18f, Random01()), alphaGrit);
        ParticleConfig p = {
            .position = spawn,
            .velocity = Vector3Scale(launchDir, speed),
            .radius = Math_Mix(0.014f, 0.034f, Random01()) * scale,
            .lifetime = Math_Mix(0.55f, 1.32f, Random01()) * lifeMul,
            .colorStart = tint,
            .colorEnd = VC_WithAlpha(tint, 0),
            .radiusCurve = &s_impactDustGritGrow,
            .alphaCurve = &s_impactDustGritFade,
            .drag = Clamp(drag * 0.54f, 1.8f, 5.2f),
            .windInfluence = 0.90f,
            .forceField = energy ? puffField : gritField,
            .rotation = Random01() * 2.0f * PI,
            .angularVelocity = (Random01() - 0.5f) * 2.8f,
            .physics = {
                .collisionEnabled = cfg.collideGround,
                .collisionElasticity = 0.22f,
                .collisionFloorY = floorY,
            },
        };
        ImpactDust_SetupSurface(&p, style, shaderDust, energy, !energy, i, shadowColor,
                                2.05f, backlit * 1.12f);
        SpawnParticle(p);
    }
}

void VFX_ComposeImpactDustPreset(Vector3 pos, Vector3 direction, VFX_ImpactDustPreset preset,
                                 VC_MaterialId matId, float scale, float severity01)
{
    VFX_ImpactDustConfig cfg = VFX_ImpactDust_DefaultConfig();
    cfg.material = matId;
    cfg.direction = direction;
    cfg.scale = scale;
    cfg.severity01 = severity01;
    VFX_ImpactDust_ApplyPreset(&cfg, preset);
    VFX_ComposeImpactDustEx(pos, &cfg);
}

// One bounded contact burst. severity controls population, never a persistent rate.
void VFX_ComposeImpactDustVariant(Vector3 pos, VC_MaterialId matId, float scale,
                                  float severity01, VFX_ImpactDustVariant variant)
{
    VFX_ImpactDustConfig cfg = VFX_ImpactDust_DefaultConfig();
    cfg.preset = VFX_IMPACT_DUST_PRESET_CUSTOM;
    cfg.variant = variant;
    cfg.shape = VFX_IMPACT_DUST_SHAPE_BURST;
    cfg.medium = (variant == VFX_IMPACT_DUST_VARIANT_DARK_SMOKE_PUFF) ? VFX_IMPACT_DUST_MEDIUM_ASH
               : (variant == VFX_IMPACT_DUST_VARIANT_ENERGY_WISP)     ? VFX_IMPACT_DUST_MEDIUM_QI_MIST
                                                                       : VFX_IMPACT_DUST_MEDIUM_AUTO;
    cfg.material = matId;
    cfg.direction = (Vector3){0.0f, 1.0f, 0.0f};
    cfg.scale = scale;
    cfg.severity01 = severity01;
    cfg.speedMul = 0.92f;
    cfg.hangDrag = (variant == VFX_IMPACT_DUST_VARIANT_SMOKE_WISP) ? 4.4f : 6.2f;
    cfg.buoyancy = (variant == VFX_IMPACT_DUST_VARIANT_DARK_SMOKE_PUFF ||
                    variant == VFX_IMPACT_DUST_VARIANT_SMOKE_WISP) ? 0.35f : 0.12f;
    cfg.coreRatio = 0.85f;
    cfg.streakRatio = (variant == VFX_IMPACT_DUST_VARIANT_SMOKE_WISP) ? 0.35f : 0.78f;
    cfg.gritRatio = (variant == VFX_IMPACT_DUST_VARIANT_SMOKE_WISP) ? 0.30f : 0.85f;
    cfg.ringRatio = 0.75f;
    cfg.recoilRatio = 0.0f;
    VFX_ComposeImpactDustEx(pos, &cfg);
}

// Compatibility: existing contact callers retain the neutral dust vocabulary.
void VFX_ComposeImpactDust(Vector3 pos, VC_MaterialId matId, float scale, float severity01)
{
    VFX_ComposeImpactDustVariant(pos, matId, scale, severity01,
                                 VFX_IMPACT_DUST_VARIANT_DUST_PUFF);
}

void VFX_SurfaceImpact_Emit(const VFX_SurfaceImpactEvent *event)
{
    if (event == NULL || event->scale <= 0.0f) return;
    VFX_ImpactSurface surface = event->surface;
    if (surface < VFX_IMPACT_SURFACE_EARTH || surface >= VFX_IMPACT_SURFACE_COUNT)
        surface = VFX_IMPACT_SURFACE_EARTH;
    float severity = Clamp(event->severity01, 0.0f, 1.0f);
    Vector3 normal = event->normal;
    if (Vector3LengthSqr(normal) < 0.0001f) normal = (Vector3){0.0f, 1.0f, 0.0f};
    else normal = Vector3Normalize(normal);

    switch (surface) {
    case VFX_IMPACT_SURFACE_WATER:
        /* Water surface impact represents ICE/FROST: Liquid water is handled
         * exclusively by the Screen Space Fluid (SSF) simulation module.
         * Here we spawn frost crack decals and cold crystalline vapor wisps. */
        VFX_ComposeDecalVariant(event->position, VC_MAT_ICE, event->scale,
                                severity, 1.0f, VFX_DECAL_VARIANT_FROST);
        VFX_ComposeImpactDustVariant(event->position, VC_MAT_ICE, event->scale,
                                     severity, VFX_IMPACT_DUST_VARIANT_ENERGY_WISP);
        return;

    case VFX_IMPACT_SURFACE_METAL:
        VFX_ComposeRibbonBurst(event->position, event->material, event->scale, severity);
        VFX_ComposeDecalVariant(event->position, event->material, event->scale,
                                severity, 0.65f, VFX_DECAL_VARIANT_IMPACT);
        return;

    case VFX_IMPACT_SURFACE_EARTH:
        /* Earth reads as dry soil expansion paired with surface impact decal. */
        VFX_ComposeGroundDustRing(event->position, VC_MAT_EARTH,
                                  event->scale, severity);
        VFX_ComposeImpactDustVariant(event->position, event->material, event->scale,
                                     severity, VFX_IMPACT_DUST_VARIANT_DUST_PUFF);
        VFX_ComposeDecalVariant(event->position, event->material, event->scale,
                                severity, 1.0f, VFX_DECAL_VARIANT_IMPACT);
        return;

    case VFX_IMPACT_SURFACE_FIRE:
        /* Fire impact: scorching mark + dark smoke puff + ember burst */
        VFX_ComposeDecalVariant(event->position, event->material, event->scale,
                                severity, 1.0f, VFX_DECAL_VARIANT_SCORCH);
        VFX_ComposeImpactDustVariant(event->position, event->material, event->scale,
                                     severity, VFX_IMPACT_DUST_VARIANT_DARK_SMOKE_PUFF);
        if (severity >= 0.35f) {
            VFX_ComposeEmberBurst(event->position, normal, event->material,
                                  event->scale, severity);
        }
        return;

    case VFX_IMPACT_SURFACE_WOOD:
    default:
        VFX_ComposeImpactDustVariant(event->position, event->material, event->scale,
                                     severity, VFX_IMPACT_DUST_VARIANT_DUST_PUFF);
        VFX_ComposeDecalVariant(event->position, event->material, event->scale,
                                severity, 1.0f, VFX_DECAL_VARIANT_IMPACT);
        return;
    }
}
