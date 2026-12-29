// vc_cold_airflow.inl — Particle-Driven Cold Airflow / Hàn Khí Primitive
// Included once by core/composition/water/water.inl.
//
// Zero raymarch, zero ribbon polygons, zero heap allocations.
// Driven exclusively by ONE 8x8 dust-puff flipbook (VFX_SURFACE_SMOKE_PUFF_LIGHT_NIAGARA
// = smoke_puff_light_8x8 + BC5 normal map) across all four coupled layers:
//   1. Braided velocity-sheared core filaments (eliminates discrete beads)
//   2. Billowing volumetric mist shoulders (normal-lit white frost volume)
//   3. Katabatic ground-crawling cold fog (heavy downward sink + floor slide)
//   4. Spatially distributed curl-fluttering white snowflakes (zero clumping)

#include "core/vfx_surface_registry.h"
#include <string.h>

#ifndef PI
#define PI 3.1415926535f
#endif

#define VC_COLD_AIRFLOW_MAX         32
#define VC_COLD_AIRFLOW_ANIM_RATES  4
#define VC_COLD_AIRFLOW_MAX_PTS     16

typedef struct {
    bool active;
    bool stopped;
    bool hasSocketPrev;
    bool didInitialBurst;
    unsigned int generation;
    VFX_ColdAirflowConfig cfg;

    float age;
    float emitAccum;
    float snowAccum;
    float katabaticAccum;
    float sweepProgress;

    Vector3 pts[VC_COLD_AIRFLOW_MAX_PTS];
    float   cumLen[VC_COLD_AIRFLOW_MAX_PTS];
    int     ptCount;
    float   totalLen;

    Vector3 fwd;
    Vector3 side;

    Vector3 socketPos;
    Vector3 socketPrev;
    Vector3 socketVel;
    float   socketMistDist;
    float   socketSnowDist;

    unsigned int rng;
} ColdAirflowInst;

static ColdAirflowInst s_coldAirflows[VC_COLD_AIRFLOW_MAX];
static unsigned int s_coldAirflowGen = 1u;
static unsigned int s_coldAirflowAutoSeed = 0x5A3C91E7u;

static bool s_caResourcesReady = false;
static Texture2D s_caPuffTex = { 0 };
static Texture2D s_caPuffNorm = { 0 };
static SpriteAnim s_caPuffAnim[VC_COLD_AIRFLOW_ANIM_RATES];
static SpriteAnim s_caFlakeAnim;

static SkillCurve s_caCoreGrow = { 0 };
static SkillCurve s_caCoreFade = { 0 };
static SkillCurve s_caShoulderGrow = { 0 };
static SkillCurve s_caShoulderFade = { 0 };
static SkillCurve s_caKatabaticGrow = { 0 };
static SkillCurve s_caKatabaticFade = { 0 };
static SkillCurve s_caFlakeGrow = { 0 };
static SkillCurve s_caFlakeFade = { 0 };

static ForceField s_caStreamField = { 0 };
static ForceField s_caKatabaticField = { 0 };
static ForceField s_caSnowField = { 0 };

static VFX_ColdAirflowConfig s_liveColdAirflowCfg;
static bool s_liveColdAirflowInit = false;

static unsigned int ColdAirflow_NextU32(unsigned int *state)
{
    unsigned int x = (*state != 0u) ? *state : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static float ColdAirflow_Rand01(unsigned int *state)
{
    return (float)(ColdAirflow_NextU32(state) & 0x00FFFFFFu) / 16777216.0f;
}

static float ColdAirflow_RandRange(unsigned int *state, float lo, float hi)
{
    return lo + (hi - lo) * ColdAirflow_Rand01(state);
}

static bool ColdAirflow_FiniteVec3(Vector3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static Color ColdAirflow_ScaleColor(Color c, float mul, unsigned char alpha)
{
    return (Color){
        (unsigned char)Clamp((float)c.r * mul, 0.0f, 255.0f),
        (unsigned char)Clamp((float)c.g * mul, 0.0f, 255.0f),
        (unsigned char)Clamp((float)c.b * mul, 0.0f, 255.0f),
        alpha
    };
}

static float ColdAirflow_GroundY(float x, float z, float fallbackY)
{
    float y = VFX_GroundHeightFromMap(x, z, NULL);
    return (isfinite(y) && y > -1000.0f) ? y : fallbackY;
}

static void ColdAirflow_EnsureResources(void)
{
    if (s_caResourcesReady) return;

    const VFX_SurfaceProfile *prof = VFX_SurfaceRegistry_Get(VFX_SURFACE_SMOKE_PUFF_LIGHT_NIAGARA);
    if (prof && prof->body.id != 0) {
        static const float kRates[VC_COLD_AIRFLOW_ANIM_RATES] = { 26.0f, 30.0f, 34.0f, 38.0f };
        s_caPuffTex  = prof->body;
        s_caPuffNorm = prof->normalMap;
        for (int i = 0; i < VC_COLD_AIRFLOW_ANIM_RATES; ++i) {
            SpriteAnim_Init(&s_caPuffAnim[i], prof->flipbookColumns, prof->flipbookRows,
                            prof->flipbookFrames, kRates[i], ANIM_ONCE);
        }
        SpriteAnim_Init(&s_caFlakeAnim, prof->flipbookColumns, prof->flipbookRows,
                        prof->flipbookFrames, 3.0f, ANIM_LOOP);
    }

    FloatCurve_AddStop(&s_caCoreGrow, 0.00f, 0.46f);
    FloatCurve_AddStop(&s_caCoreGrow, 0.14f, 1.00f);
    FloatCurve_AddStop(&s_caCoreGrow, 0.56f, 1.34f);
    FloatCurve_AddStop(&s_caCoreGrow, 1.00f, 1.66f);

    FloatCurve_AddStop(&s_caCoreFade, 0.00f, 0.00f);
    FloatCurve_AddStop(&s_caCoreFade, 0.10f, 1.00f);
    FloatCurve_AddStop(&s_caCoreFade, 0.52f, 0.72f);
    FloatCurve_AddStop(&s_caCoreFade, 1.00f, 0.00f);

    FloatCurve_AddStop(&s_caShoulderGrow, 0.00f, 0.42f);
    FloatCurve_AddStop(&s_caShoulderGrow, 0.18f, 1.08f);
    FloatCurve_AddStop(&s_caShoulderGrow, 0.62f, 1.48f);
    FloatCurve_AddStop(&s_caShoulderGrow, 1.00f, 1.86f);

    FloatCurve_AddStop(&s_caShoulderFade, 0.00f, 0.00f);
    FloatCurve_AddStop(&s_caShoulderFade, 0.12f, 0.96f);
    FloatCurve_AddStop(&s_caShoulderFade, 0.54f, 0.66f);
    FloatCurve_AddStop(&s_caShoulderFade, 1.00f, 0.00f);

    FloatCurve_AddStop(&s_caKatabaticGrow, 0.00f, 0.50f);
    FloatCurve_AddStop(&s_caKatabaticGrow, 0.16f, 1.15f);
    FloatCurve_AddStop(&s_caKatabaticGrow, 0.60f, 1.68f);
    FloatCurve_AddStop(&s_caKatabaticGrow, 1.00f, 2.15f);

    FloatCurve_AddStop(&s_caKatabaticFade, 0.00f, 0.00f);
    FloatCurve_AddStop(&s_caKatabaticFade, 0.10f, 0.94f);
    FloatCurve_AddStop(&s_caKatabaticFade, 0.64f, 0.64f);
    FloatCurve_AddStop(&s_caKatabaticFade, 1.00f, 0.00f);

    FloatCurve_AddStop(&s_caFlakeGrow, 0.00f, 0.55f);
    FloatCurve_AddStop(&s_caFlakeGrow, 0.08f, 1.00f);
    FloatCurve_AddStop(&s_caFlakeGrow, 0.78f, 0.92f);
    FloatCurve_AddStop(&s_caFlakeGrow, 1.00f, 0.25f);

    FloatCurve_AddStop(&s_caFlakeFade, 0.00f, 0.00f);
    FloatCurve_AddStop(&s_caFlakeFade, 0.07f, 1.00f);
    FloatCurve_AddStop(&s_caFlakeFade, 0.74f, 0.86f);
    FloatCurve_AddStop(&s_caFlakeFade, 1.00f, 0.00f);

    ForceField_Clear(&s_caStreamField);
    ForceField_AddLayer(&s_caStreamField, (ForceLayer){
        .type = FORCE_GRAVITY_DIR, .direction = { 0.0f, -1.0f, 0.0f }, .strength = 0.58f
    });
    ForceField_AddLayer(&s_caStreamField, (ForceLayer){
        .type = FORCE_NOISE_CURL, .strength = 0.44f, .noiseScale = 0.92f, .noiseSpeed = 1.05f
    });

    ForceField_Clear(&s_caKatabaticField);
    ForceField_AddLayer(&s_caKatabaticField, (ForceLayer){
        .type = FORCE_GRAVITY_DIR, .direction = { 0.0f, -1.0f, 0.0f }, .strength = 1.85f
    });
    ForceField_AddLayer(&s_caKatabaticField, (ForceLayer){
        .type = FORCE_NOISE_CURL, .strength = 0.36f, .noiseScale = 1.15f, .noiseSpeed = 0.72f
    });

    ForceField_Clear(&s_caSnowField);
    ForceField_AddLayer(&s_caSnowField, (ForceLayer){
        .type = FORCE_GRAVITY_DIR, .direction = { 0.0f, -1.0f, 0.0f }, .strength = 0.38f
    });
    ForceField_AddLayer(&s_caSnowField, (ForceLayer){
        .type = FORCE_NOISE_CURL, .strength = 0.55f, .noiseScale = 0.65f, .noiseSpeed = 0.92f
    });

    s_caResourcesReady = true;
}

const char *VFX_ColdAirflowMode_Name(VFX_ColdAirflowMode mode)
{
    static const char *const kNames[VFX_COLD_AIRFLOW_MODE_COUNT] = {
        "PATH STREAM", "ARC SWEEP", "VORTEX CONVERGE",
        "VORTEX ORBIT", "RADIAL BLOOM", "LIMB WAKE"
    };
    return (mode >= 0 && mode < VFX_COLD_AIRFLOW_MODE_COUNT) ? kNames[mode] : kNames[0];
}

const char *VFX_ColdAirflowPreset_Name(VFX_ColdAirflowPreset preset)
{
    static const char *const kNames[VFX_COLD_AIRFLOW_PRESET_COUNT] = {
        "PALM CURRENT", "CRESCENT SWEEP", "FROST CYCLONE",
        "MOON HALO", "EARTH SLAM BLOOM", "LIMB STREAM"
    };
    return (preset >= 0 && preset < VFX_COLD_AIRFLOW_PRESET_COUNT) ? kNames[preset] : kNames[0];
}

VFX_ColdAirflowConfig VFX_ColdAirflow_DefaultConfig(void)
{
    return (VFX_ColdAirflowConfig){
        .preset           = VFX_COLD_AIRFLOW_PRESET_PALM_CURRENT,
        .mode             = VFX_COLD_AIRFLOW_MODE_PATH_STREAM,
        .source           = { 0.0f, 0.85f, 0.0f },
        .target           = { 5.2f, 0.35f, 0.0f },
        .forward          = { 1.0f, 0.0f, 0.0f },
        .pathPointCount   = 0,
        .radius           = 0.72f,
        .strandRadius     = 0.24f,
        .arcSpanDeg       = 135.0f,
        .strandCount      = 2,
        .helixTurns       = 1.65f,
        .emitDuration     = 0.65f,
        .particleLifetime = 0.88f,
        .flowSpeed        = 8.6f,
        .swirlSpeed       = 3.4f,
        .drag             = 2.65f,
        .katabaticSink    = 1.65f,
        .stretchStrength  = 0.0f,
        .curlStrength     = 0.50f,
        .density          = 1.15f,
        .puffRadius       = 0.36f,
        .opacity          = 0.58f,
        .shoulderRatio    = 0.84f,
        .katabaticRatio   = 0.78f,
        .snowRatio        = 0.90f,
        .tintColor        = { 255, 255, 255, 255 },
        .shadowColor      = { 164, 174, 188, 255 },
        .backlitStrength  = 1.48f,
        .collideGround    = true,
        .driveWindField   = false,
        .seed             = 0
    };
}

void VFX_ColdAirflow_ApplyPreset(VFX_ColdAirflowConfig *cfg, VFX_ColdAirflowPreset preset)
{
    if (!cfg) return;
    if (preset < 0 || preset >= VFX_COLD_AIRFLOW_PRESET_COUNT)
        preset = VFX_COLD_AIRFLOW_PRESET_PALM_CURRENT;
    const Vector3 keepSrc = cfg->source;
    const Vector3 keepDst = cfg->target;
    const Vector3 keepFwd = cfg->forward;
    const Color keepTint = cfg->tintColor;
    const Color keepShadow = cfg->shadowColor;

    VFX_ColdAirflowConfig out = VFX_ColdAirflow_DefaultConfig();
    out.preset      = preset;
    out.source      = keepSrc;
    out.target      = keepDst;
    out.forward     = keepFwd;
    if (keepTint.a > 0) out.tintColor = keepTint;
    if (keepShadow.a > 0) out.shadowColor = keepShadow;

    switch (preset) {
    case VFX_COLD_AIRFLOW_PRESET_PALM_CURRENT:
        out.mode = VFX_COLD_AIRFLOW_MODE_PATH_STREAM;
        out.radius = 0.74f;
        out.strandRadius = 0.25f;
        out.strandCount = 2;
        out.helixTurns = 1.65f;
        out.emitDuration = 0.56f;
        out.particleLifetime = 0.82f;
        out.flowSpeed = 9.4f;
        out.swirlSpeed = 3.6f;
        out.drag = 2.6f;
        out.stretchStrength = 0.0f;
        out.density = 1.20f;
        out.puffRadius = 0.36f;
        out.opacity = 0.56f;
        out.shoulderRatio = 0.80f;
        out.katabaticRatio = 0.76f;
        out.snowRatio = 0.85f;
        break;
    case VFX_COLD_AIRFLOW_PRESET_CRESCENT_SWEEP:
        out.mode = VFX_COLD_AIRFLOW_MODE_ARC_SWEEP;
        out.radius = 2.15f;
        out.strandRadius = 0.22f;
        out.arcSpanDeg = 142.0f;
        out.strandCount = 2;
        out.helixTurns = 1.25f;
        out.emitDuration = 0.30f;
        out.particleLifetime = 0.76f;
        out.flowSpeed = 4.6f;
        out.swirlSpeed = 7.4f;
        out.drag = 2.8f;
        out.stretchStrength = 0.0f;
        out.density = 1.20f;
        out.puffRadius = 0.35f;
        out.opacity = 0.56f;
        out.shoulderRatio = 0.82f;
        out.katabaticRatio = 0.68f;
        out.snowRatio = 0.95f;
        break;
    case VFX_COLD_AIRFLOW_PRESET_FROST_CYCLONE:
        out.mode = VFX_COLD_AIRFLOW_MODE_VORTEX_CONVERGE;
        out.radius = 3.15f;
        out.strandRadius = 0.24f;
        out.strandCount = 3;
        out.helixTurns = 1.45f;
        out.emitDuration = 0.66f;
        out.particleLifetime = 0.86f;
        out.flowSpeed = 5.4f;
        out.swirlSpeed = 8.4f;
        out.drag = 2.2f;
        out.stretchStrength = 0.0f;
        out.density = 1.25f;
        out.puffRadius = 0.37f;
        out.opacity = 0.54f;
        out.shoulderRatio = 0.84f;
        out.katabaticRatio = 0.82f;
        out.snowRatio = 1.00f;
        break;
    case VFX_COLD_AIRFLOW_PRESET_MOON_HALO:
        out.mode = VFX_COLD_AIRFLOW_MODE_VORTEX_ORBIT;
        out.radius = 1.18f;
        out.strandRadius = 0.16f;
        out.strandCount = 2;
        out.helixTurns = 1.10f;
        out.emitDuration = 0.62f;
        out.particleLifetime = 0.80f;
        out.flowSpeed = 1.2f;
        out.swirlSpeed = 5.8f;
        out.drag = 2.3f;
        out.stretchStrength = 0.0f;
        out.density = 1.15f;
        out.puffRadius = 0.30f;
        out.opacity = 0.52f;
        out.shoulderRatio = 0.72f;
        out.katabaticRatio = 0.48f;
        out.snowRatio = 0.85f;
        break;
    case VFX_COLD_AIRFLOW_PRESET_EARTH_SLAM_BLOOM:
        out.mode = VFX_COLD_AIRFLOW_MODE_RADIAL_BLOOM;
        out.radius = 2.95f;
        out.strandRadius = 0.22f;
        out.strandCount = 3;
        out.helixTurns = 0.75f;
        out.emitDuration = 0.26f;
        out.particleLifetime = 0.96f;
        out.flowSpeed = 6.8f;
        out.swirlSpeed = 2.6f;
        out.drag = 2.9f;
        out.stretchStrength = 0.0f;
        out.density = 1.20f;
        out.puffRadius = 0.40f;
        out.opacity = 0.60f;
        out.shoulderRatio = 0.88f;
        out.katabaticRatio = 1.00f;
        out.snowRatio = 1.00f;
        break;
    case VFX_COLD_AIRFLOW_PRESET_LIMB_STREAM:
        out.mode = VFX_COLD_AIRFLOW_MODE_LIMB_WAKE;
        out.radius = 0.14f;
        out.strandRadius = 0.06f;
        out.strandCount = 1;
        out.emitDuration = 0.0f;
        out.particleLifetime = 0.58f;
        out.flowSpeed = 1.4f;
        out.swirlSpeed = 1.2f;
        out.drag = 2.4f;
        out.stretchStrength = 0.0f;
        out.density = 1.15f;
        out.puffRadius = 0.25f;
        out.opacity = 0.48f;
        out.shoulderRatio = 0.55f;
        out.katabaticRatio = 0.20f;
        out.snowRatio = 0.72f;
        break;
    default: break;
    }

    *cfg = out;
}

VFX_ColdAirflowConfig *VFX_ColdAirflow_GetLiveConfig(void)
{
    if (!s_liveColdAirflowInit) {
        s_liveColdAirflowCfg = VFX_ColdAirflow_DefaultConfig();
        const char *presetEnv = getenv("WUXING_COLD_AIRFLOW_PRESET");
        if (presetEnv && presetEnv[0]) {
            int p = atoi(presetEnv);
            if (p >= 0 && p < VFX_COLD_AIRFLOW_PRESET_COUNT)
                VFX_ColdAirflow_ApplyPreset(&s_liveColdAirflowCfg, (VFX_ColdAirflowPreset)p);
        }
        s_liveColdAirflowInit = true;
    }
    return &s_liveColdAirflowCfg;
}

int VFX_ColdAirflow_GetParams(VFX_ColdAirflowConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    static const char *const presetNames[VFX_COLD_AIRFLOW_PRESET_COUNT] = {
        "Palm Current", "Crescent Sweep", "Frost Cyclone",
        "Moon Halo", "Earth Slam Bloom", "Limb Stream"
    };
    static const char *const modeNames[VFX_COLD_AIRFLOW_MODE_COUNT] = {
        "Path Stream", "Arc Sweep", "Vortex Converge",
        "Vortex Orbit", "Radial Bloom", "Limb Wake"
    };
    const VFX_ParamDef params[] = {
        { "Preset", "Airflow", VFX_PARAM_ENUM, &cfg->preset, 0, VFX_COLD_AIRFLOW_PRESET_COUNT - 1,
          .enumNames = presetNames, .enumCount = VFX_COLD_AIRFLOW_PRESET_COUNT },
        { "Mode", "Airflow", VFX_PARAM_ENUM, &cfg->mode, 0, VFX_COLD_AIRFLOW_MODE_COUNT - 1,
          .enumNames = modeNames, .enumCount = VFX_COLD_AIRFLOW_MODE_COUNT },
        { "Radius", "Shape", VFX_PARAM_FLOAT, &cfg->radius, .minFloat = 0.2f, .maxFloat = 6.0f, .stepFloat = 0.1f },
        { "Strand R", "Shape", VFX_PARAM_FLOAT, &cfg->strandRadius, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.02f },
        { "Strands", "Shape", VFX_PARAM_INT, &cfg->strandCount, .minInt = 1, .maxInt = 3 },
        { "Helix Turns", "Shape", VFX_PARAM_FLOAT, &cfg->helixTurns, .minFloat = 0.0f, .maxFloat = 4.0f, .stepFloat = 0.1f },
        { "Arc Deg", "Shape", VFX_PARAM_FLOAT, &cfg->arcSpanDeg, .minFloat = 30.0f, .maxFloat = 360.0f, .stepFloat = 5.0f },
        { "Flow Speed", "Motion", VFX_PARAM_FLOAT, &cfg->flowSpeed, .minFloat = 0.5f, .maxFloat = 20.0f, .stepFloat = 0.25f },
        { "Swirl Speed", "Motion", VFX_PARAM_FLOAT, &cfg->swirlSpeed, .minFloat = -16.0f, .maxFloat = 16.0f, .stepFloat = 0.25f },
        { "Drag", "Motion", VFX_PARAM_FLOAT, &cfg->drag, .minFloat = 0.4f, .maxFloat = 8.0f, .stepFloat = 0.1f },
        { "Stretch", "Motion", VFX_PARAM_FLOAT, &cfg->stretchStrength, .minFloat = 0.0f, .maxFloat = 0.85f, .stepFloat = 0.02f },
        { "Density", "Layers", VFX_PARAM_FLOAT, &cfg->density, .minFloat = 0.25f, .maxFloat = 2.5f, .stepFloat = 0.05f },
        { "Puff Radius", "Layers", VFX_PARAM_FLOAT, &cfg->puffRadius, .minFloat = 0.10f, .maxFloat = 0.75f, .stepFloat = 0.02f },
        { "Opacity", "Layers", VFX_PARAM_FLOAT, &cfg->opacity, .minFloat = 0.15f, .maxFloat = 0.85f, .stepFloat = 0.02f },
        { "Shoulders", "Layers", VFX_PARAM_FLOAT, &cfg->shoulderRatio, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Katabatic", "Layers", VFX_PARAM_FLOAT, &cfg->katabaticRatio, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Snowflakes", "Layers", VFX_PARAM_FLOAT, &cfg->snowRatio, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f },
        { "Backlit", "Optics", VFX_PARAM_FLOAT, &cfg->backlitStrength, .minFloat = 0.0f, .maxFloat = 2.2f, .stepFloat = 0.05f },
        { "Collide Ground", "Physics", VFX_PARAM_BOOL, &cfg->collideGround },
    };
    const int count = (int)(sizeof(params) / sizeof(params[0]));
    const int written = maxParams < count ? maxParams : count;
    memcpy(outParams, params, (size_t)written * sizeof(params[0]));
    return written;
}

static void ColdAirflow_ResolvePalette(const VFX_ColdAirflowConfig *cfg, Color *outTint, Color *outShadow)
{
    Color tint = (cfg->tintColor.a > 0) ? VC_WithAlpha(cfg->tintColor, 255) : (Color){ 255, 255, 255, 255 };
    Color shad = (cfg->shadowColor.a > 0) ? VC_WithAlpha(cfg->shadowColor, 255) : (Color){ 164, 174, 188, 255 };
    *outTint = tint;
    *outShadow = shad;
}

/* Exclusively uses the single 8x8 dust-puff flipbook (smoke_puff_light_8x8
 * + BC5 normal map, Mode 3 EOO) with opt-in frost lighting floor & bright-bg
 * cool-silver shadow relief via u_heatGain (> 1.01) + u_smokeTint. */
static void ColdAirflow_ApplyPuffFlipbook(ParticleConfig *p, int animIdx,
                                          Color shadowCol, float backlit, bool unlitFlake)
{
    p->render.texture    = s_caPuffTex;
    p->render.normalTex  = s_caPuffNorm;
    p->render.smokeSheet = 1;
    p->render.blendMode  = VFX_BLEND_ALPHA;
    p->render.smokeTint  = VC_WithAlpha(shadowCol, 255);
    p->render.heatGain   = fmaxf(1.12f, 1.05f + backlit * 0.45f);
    p->render.unlit      = unlitFlake ? 1 : 0;
    p->spriteAnim        = unlitFlake ? &s_caFlakeAnim
                                      : &s_caPuffAnim[animIdx & (VC_COLD_AIRFLOW_ANIM_RATES - 1)];
}

/* Layer 1: Velocity-sheared braided core puff (eliminates round-bead gaps). */
static void ColdAirflow_EmitCorePuff(ColdAirflowInst *inst, Vector3 pos, Vector3 vel,
                                     float radMul, float alphaMul)
{
    const VFX_ColdAirflowConfig *cfg = &inst->cfg;
    Color tint, shadow;
    ColdAirflow_ResolvePalette(cfg, &tint, &shadow);

    float alpha = Clamp(cfg->opacity * alphaMul * ColdAirflow_RandRange(&inst->rng, 0.86f, 1.12f), 0.08f, 0.84f);
    Color cStart = ColdAirflow_ScaleColor(tint, ColdAirflow_RandRange(&inst->rng, 0.96f, 1.04f),
                                          (unsigned char)(alpha * 255.0f));
    float speed = Vector3Length(vel);
    bool stretched = (cfg->stretchStrength > 0.01f && speed > 0.8f);

    ParticleConfig p = {
        .position        = pos,
        .velocity        = vel,
        .radius          = cfg->puffRadius * radMul * ColdAirflow_RandRange(&inst->rng, 0.82f, 1.20f),
        .lifetime        = cfg->particleLifetime * ColdAirflow_RandRange(&inst->rng, 0.78f, 1.16f),
        .colorStart      = cStart,
        .colorEnd        = VC_WithAlpha(tint, 0),
        .radiusCurve     = &s_caCoreGrow,
        .alphaCurve      = &s_caCoreFade,
        .drag            = cfg->drag * ColdAirflow_RandRange(&inst->rng, 0.88f, 1.16f),
        .windInfluence   = 0.95f,
        .forceField      = &s_caStreamField,
        .rotation        = ColdAirflow_RandRange(&inst->rng, 0.0f, 2.0f * PI),
        .angularVelocity = ColdAirflow_RandRange(&inst->rng, -1.1f, 1.1f),
        .spriteAnimPhase = ColdAirflow_RandRange(&inst->rng, 0.0f, 0.45f),
        .spriteAnimRate  = ColdAirflow_RandRange(&inst->rng, 0.85f, 1.22f),
        .spriteFlipX     = (ColdAirflow_NextU32(&inst->rng) & 1u) != 0u,
        .spriteFlipY     = (ColdAirflow_NextU32(&inst->rng) & 1u) != 0u,
        .physics = {
            .receiveMotionFields = true,
            .spatialMotionOnly = true
        },
        .render = {
            .facingMode      = stretched ? VFX_FACING_VELOCITY : VFX_FACING_CAMERA,
            .stretchStrength = stretched ? cfg->stretchStrength : 0.0f,
            .stretchMinSpeed = 0.60f
        }
    };
    ColdAirflow_ApplyPuffFlipbook(&p, (int)ColdAirflow_NextU32(&inst->rng),
                                  shadow, cfg->backlitStrength * 1.08f, false);
    SpawnParticle(p);
}

/* Layer 2: Soft billowing volumetric mist shoulder (single 8x8 puff flipbook). */
static void ColdAirflow_EmitShoulderPuff(ColdAirflowInst *inst, Vector3 pos, Vector3 vel,
                                         float radMul, float alphaMul)
{
    const VFX_ColdAirflowConfig *cfg = &inst->cfg;
    if (cfg->shoulderRatio <= 0.01f) return;
    Color tint, shadow;
    ColdAirflow_ResolvePalette(cfg, &tint, &shadow);

    float alpha = Clamp(cfg->opacity * 0.88f * alphaMul * cfg->shoulderRatio *
                        ColdAirflow_RandRange(&inst->rng, 0.84f, 1.14f), 0.06f, 0.80f);
    Color cStart = ColdAirflow_ScaleColor(tint, ColdAirflow_RandRange(&inst->rng, 0.94f, 1.04f),
                                          (unsigned char)(alpha * 255.0f));
    ParticleConfig p = {
        .position        = pos,
        .velocity        = vel,
        .radius          = cfg->puffRadius * 1.34f * radMul * ColdAirflow_RandRange(&inst->rng, 0.82f, 1.24f),
        .lifetime        = cfg->particleLifetime * 1.14f * ColdAirflow_RandRange(&inst->rng, 0.82f, 1.20f),
        .colorStart      = cStart,
        .colorEnd        = VC_WithAlpha(tint, 0),
        .radiusCurve     = &s_caShoulderGrow,
        .alphaCurve      = &s_caShoulderFade,
        .drag            = cfg->drag * 1.24f * ColdAirflow_RandRange(&inst->rng, 0.88f, 1.15f),
        .windInfluence   = 1.0f,
        .forceField      = &s_caStreamField,
        .rotation        = ColdAirflow_RandRange(&inst->rng, 0.0f, 2.0f * PI),
        .angularVelocity = ColdAirflow_RandRange(&inst->rng, -0.75f, 0.75f),
        .spriteAnimPhase = ColdAirflow_RandRange(&inst->rng, 0.0f, 0.55f),
        .spriteAnimRate  = ColdAirflow_RandRange(&inst->rng, 0.80f, 1.16f),
        .spriteFlipX     = (ColdAirflow_NextU32(&inst->rng) & 1u) != 0u,
        .spriteFlipY     = (ColdAirflow_NextU32(&inst->rng) & 1u) != 0u,
        .physics = {
            .receiveMotionFields = true,
            .spatialMotionOnly = true
        }
    };
    ColdAirflow_ApplyPuffFlipbook(&p, (int)ColdAirflow_NextU32(&inst->rng),
                                  shadow, cfg->backlitStrength * 1.12f, false);
    SpawnParticle(p);
}

/* Layer 3: Heavy katabatic ground-crawling cold fog (sinks & slides on floor). */
static void ColdAirflow_EmitKatabaticPuff(ColdAirflowInst *inst, Vector3 worldPos,
                                          Vector3 slideVel, float radMul)
{
    const VFX_ColdAirflowConfig *cfg = &inst->cfg;
    if (cfg->katabaticRatio <= 0.01f) return;
    Color tint, shadow;
    ColdAirflow_ResolvePalette(cfg, &tint, &shadow);

    float gY = ColdAirflow_GroundY(worldPos.x, worldPos.z, worldPos.y);
    Vector3 spawn = {
        worldPos.x + ColdAirflow_RandRange(&inst->rng, -0.18f, 0.18f),
        fmaxf(gY + ColdAirflow_RandRange(&inst->rng, 0.10f, 0.34f), worldPos.y * 0.35f + gY * 0.65f),
        worldPos.z + ColdAirflow_RandRange(&inst->rng, -0.18f, 0.18f)
    };
    Vector3 vel = {
        slideVel.x + ColdAirflow_RandRange(&inst->rng, -0.65f, 0.65f),
        fminf(slideVel.y, 0.10f) - cfg->katabaticSink * ColdAirflow_RandRange(&inst->rng, 0.18f, 0.40f),
        slideVel.z + ColdAirflow_RandRange(&inst->rng, -0.65f, 0.65f)
    };
    float alpha = Clamp(cfg->opacity * 0.88f * cfg->katabaticRatio *
                        ColdAirflow_RandRange(&inst->rng, 0.84f, 1.14f), 0.08f, 0.80f);
    Color cStart = ColdAirflow_ScaleColor(tint, ColdAirflow_RandRange(&inst->rng, 0.92f, 1.02f),
                                          (unsigned char)(alpha * 255.0f));

    ParticleConfig p = {
        .position        = spawn,
        .velocity        = vel,
        .radius          = cfg->puffRadius * 1.48f * radMul * ColdAirflow_RandRange(&inst->rng, 0.85f, 1.25f),
        .lifetime        = cfg->particleLifetime * 1.38f * ColdAirflow_RandRange(&inst->rng, 0.85f, 1.22f),
        .colorStart      = cStart,
        .colorEnd        = VC_WithAlpha(tint, 0),
        .radiusCurve     = &s_caKatabaticGrow,
        .alphaCurve      = &s_caKatabaticFade,
        .drag            = cfg->drag * 0.92f,
        .windInfluence   = 0.85f,
        .forceField      = &s_caKatabaticField,
        .rotation        = ColdAirflow_RandRange(&inst->rng, 0.0f, 2.0f * PI),
        .angularVelocity = ColdAirflow_RandRange(&inst->rng, -0.55f, 0.55f),
        .spriteAnimPhase = ColdAirflow_RandRange(&inst->rng, 0.0f, 0.50f),
        .spriteAnimRate  = ColdAirflow_RandRange(&inst->rng, 0.72f, 1.05f),
        .spriteFlipX     = (ColdAirflow_NextU32(&inst->rng) & 1u) != 0u,
        .spriteFlipY     = (ColdAirflow_NextU32(&inst->rng) & 1u) != 0u,
        .physics = {
            .collisionEnabled    = cfg->collideGround,
            .collisionElasticity = 0.0f,
            .collisionFloorY     = gY + 0.06f,
            .receiveMotionFields = true,
            .spatialMotionOnly   = true
        }
    };
    ColdAirflow_ApplyPuffFlipbook(&p, (int)ColdAirflow_NextU32(&inst->rng),
                                  shadow, cfg->backlitStrength * 0.96f, false);
    SpawnParticle(p);
}

/* Layer 4: Gracefully curl-fluttering white snowflakes (same single 8x8 puff flipbook). */
static void ColdAirflow_EmitFlake(ColdAirflowInst *inst, Vector3 pos, Vector3 vel,
                                  float lifeMin, float lifeMax)
{
    const VFX_ColdAirflowConfig *cfg = &inst->cfg;
    if (cfg->snowRatio <= 0.01f) return;
    Color tint, shadow;
    ColdAirflow_ResolvePalette(cfg, &tint, &shadow);

    float tier = ColdAirflow_Rand01(&inst->rng);
    float rad = (tier < 0.28f) ? 0.022f : (tier < 0.82f ? 0.036f : 0.052f);

    ParticleConfig p = {
        .position        = pos,
        .velocity        = vel,
        .radius          = rad * ColdAirflow_RandRange(&inst->rng, 0.86f, 1.18f),
        .lifetime        = ColdAirflow_RandRange(&inst->rng, lifeMin, lifeMax),
        .colorStart      = VC_WithAlpha(tint, 246),
        .colorEnd        = VC_WithAlpha(tint, 0),
        .radiusCurve     = &s_caFlakeGrow,
        .alphaCurve      = &s_caFlakeFade,
        .drag            = 1.05f,
        .windInfluence   = 1.0f,
        .forceField      = &s_caSnowField,
        .rotation        = ColdAirflow_RandRange(&inst->rng, 0.0f, 2.0f * PI),
        .angularVelocity = ColdAirflow_RandRange(&inst->rng, -2.8f, 2.8f),
        .spriteAnimPhase = ColdAirflow_RandRange(&inst->rng, 0.0f, 20.0f),
        .spriteAnimRate  = ColdAirflow_RandRange(&inst->rng, 0.06f, 0.14f),
        .spriteFlipX     = (ColdAirflow_NextU32(&inst->rng) & 1u) != 0u,
        .spriteFlipY     = (ColdAirflow_NextU32(&inst->rng) & 1u) != 0u,
        .physics = {
            .receiveMotionFields = true,
            .spatialMotionOnly   = true
        }
    };
    ColdAirflow_ApplyPuffFlipbook(&p, 0, shadow, cfg->backlitStrength * 0.90f, true);
    SpawnParticle(p);
}

static void ColdAirflow_BuildPath(ColdAirflowInst *inst)
{
    const VFX_ColdAirflowConfig *cfg = &inst->cfg;
    if (cfg->pathPointCount >= 2) {
        int n = cfg->pathPointCount > VC_COLD_AIRFLOW_MAX_PTS ? VC_COLD_AIRFLOW_MAX_PTS : cfg->pathPointCount;
        for (int i = 0; i < n; ++i) inst->pts[i] = cfg->pathPoints[i];
        inst->ptCount = n;
    } else {
        Vector3 a = cfg->source;
        Vector3 b = cfg->target;
        Vector3 diff = Vector3Subtract(b, a);
        float len = Vector3Length(diff);
        if (len < 0.05f) {
            Vector3 f = ColdAirflow_FiniteVec3(cfg->forward) && Vector3LengthSqr(cfg->forward) > 1e-4f
                ? Vector3Normalize(cfg->forward) : (Vector3){ 1.0f, 0.0f, 0.0f };
            b = Vector3Add(a, Vector3Scale(f, fmaxf(cfg->radius * 2.5f, 3.0f)));
            diff = Vector3Subtract(b, a);
            len = Vector3Length(diff);
        }
        Vector3 fwd = Vector3Scale(diff, 1.0f / len);
        Vector3 side = (Vector3){ fwd.z, 0.0f, -fwd.x };
        if (Vector3LengthSqr(side) < 1e-4f) side = (Vector3){ 0.0f, 0.0f, 1.0f };
        else side = Vector3Normalize(side);

        inst->ptCount = 5;
        for (int i = 0; i < 5; ++i) {
            float u = (float)i / 4.0f;
            float sway = sinf(u * PI * 2.0f) * fminf(len * 0.06f, 0.30f);
            Vector3 pt = Vector3Lerp(a, b, u);
            pt = Vector3Add(pt, Vector3Scale(side, sway));
            pt.y += sinf(u * PI) * 0.14f;
            inst->pts[i] = pt;
        }
    }

    inst->cumLen[0] = 0.0f;
    for (int i = 1; i < inst->ptCount; ++i) {
        inst->cumLen[i] = inst->cumLen[i - 1] + Vector3Distance(inst->pts[i - 1], inst->pts[i]);
    }
    inst->totalLen = fmaxf(inst->cumLen[inst->ptCount - 1], 0.05f);
}

static void ColdAirflow_SamplePath(const ColdAirflowInst *inst, float u01,
                                   Vector3 *outPos, Vector3 *outTan)
{
    float u = Clamp(u01, 0.0f, 1.0f);
    float dist = u * inst->totalLen;
    int seg = 0;
    while (seg + 1 < inst->ptCount - 1 && inst->cumLen[seg + 1] < dist) ++seg;
    float s0 = inst->cumLen[seg];
    float s1 = inst->cumLen[seg + 1];
    float t = (s1 > s0 + 1e-5f) ? Clamp((dist - s0) / (s1 - s0), 0.0f, 1.0f) : 0.0f;
    *outPos = Vector3Lerp(inst->pts[seg], inst->pts[seg + 1], t);
    Vector3 d = Vector3Subtract(inst->pts[seg + 1], inst->pts[seg]);
    float dl = Vector3Length(d);
    *outTan = (dl > 1e-4f) ? Vector3Scale(d, 1.0f / dl) : inst->fwd;
}

static void ColdAirflow_StepPathStream(ColdAirflowInst *inst, float dt)
{
    const VFX_ColdAirflowConfig *cfg = &inst->cfg;
    const float dur = fmaxf(cfg->emitDuration, 0.12f);
    const int strands = Clamp(cfg->strandCount, 1, 3);
    const float headU = Clamp(inst->age / dur, 0.0f, 1.0f);
    const float rate = Clamp(cfg->density, 0.25f, 2.5f) * 68.0f;

    inst->emitAccum += dt * rate;
    int steps = (int)inst->emitAccum;
    if (steps > 8) steps = 8;
    inst->emitAccum -= (float)steps;

    for (int k = 0; k < steps; ++k) {
        /* Bias emission toward the advancing cold front while feeding trailing strands. */
        float span = fminf(headU, 0.72f);
        float frac = ColdAirflow_Rand01(&inst->rng);
        float u = Clamp(headU - (frac * frac) * span, 0.0f, 1.0f);
        Vector3 spinePos, tan;
        ColdAirflow_SamplePath(inst, u, &spinePos, &tan);
        Vector3 bN, bB;
        VC_PlaneFrame(tan, &bN, &bB);

        float baseAng = u * cfg->helixTurns * 2.0f * PI + inst->age * 5.2f;
        for (int s = 0; s < strands; ++s) {
            float ang = baseAng + (float)s * (2.0f * PI / (float)strands);
            float cA = cosf(ang), sA = sinf(ang);
            float rOff = cfg->strandRadius * (0.68f + 0.52f * u) * ColdAirflow_RandRange(&inst->rng, 0.80f, 1.18f);
            Vector3 radial = Vector3Add(Vector3Scale(bN, cA), Vector3Scale(bB, sA));
            Vector3 swirlT = Vector3Add(Vector3Scale(bN, -sA), Vector3Scale(bB, cA));

            Vector3 spawn = Vector3Add(spinePos, Vector3Scale(radial, rOff));
            Vector3 vel = Vector3Add(Vector3Scale(tan, cfg->flowSpeed * ColdAirflow_RandRange(&inst->rng, 0.78f, 1.16f)),
                                     Vector3Scale(swirlT, cfg->swirlSpeed * ColdAirflow_RandRange(&inst->rng, 0.72f, 1.24f)));
            vel = Vector3Add(vel, Vector3Scale(radial, 0.65f));
            ColdAirflow_EmitCorePuff(inst, spawn, vel, 0.86f + 0.34f * u, 1.0f);

            if ((s == 0) && ColdAirflow_Rand01(&inst->rng) < cfg->shoulderRatio * 0.75f) {
                Vector3 shPos = Vector3Add(spinePos, Vector3Scale(radial, rOff + cfg->radius * 0.34f));
                Vector3 shVel = Vector3Add(Vector3Scale(tan, cfg->flowSpeed * 0.45f),
                                           Vector3Scale(radial, 1.35f));
                shVel.y += ColdAirflow_RandRange(&inst->rng, -0.15f, 0.45f);
                ColdAirflow_EmitShoulderPuff(inst, shPos, shVel, 0.92f + 0.28f * u, 0.92f);
            }
        }
    }

    inst->katabaticAccum += dt * Clamp(cfg->density, 0.25f, 2.5f) * 32.0f * cfg->katabaticRatio;
    int kSteps = (int)inst->katabaticAccum;
    if (kSteps > 4) kSteps = 4;
    inst->katabaticAccum -= (float)kSteps;
    for (int k = 0; k < kSteps; ++k) {
        float u = Clamp(headU * ColdAirflow_RandRange(&inst->rng, 0.15f, 1.0f), 0.0f, 1.0f);
        Vector3 spinePos, tan;
        ColdAirflow_SamplePath(inst, u, &spinePos, &tan);
        Vector3 lat = (Vector3){ tan.z, 0.0f, -tan.x };
        if (Vector3LengthSqr(lat) < 1e-4f) lat = inst->side;
        else lat = Vector3Normalize(lat);
        float sgn = (ColdAirflow_NextU32(&inst->rng) & 1u) ? 1.0f : -1.0f;
        Vector3 floorPos = Vector3Add(spinePos, Vector3Scale(lat, sgn * cfg->radius * 0.38f));
        Vector3 slideVel = Vector3Add(Vector3Scale(tan, cfg->flowSpeed * 0.26f),
                                      Vector3Scale(lat, sgn * ColdAirflow_RandRange(&inst->rng, 1.3f, 2.8f)));
        ColdAirflow_EmitKatabaticPuff(inst, floorPos, slideVel, 0.92f + 0.25f * u);
    }

    inst->snowAccum += dt * Clamp(cfg->density, 0.25f, 2.5f) * 62.0f * cfg->snowRatio;
    int sSteps = (int)inst->snowAccum;
    if (sSteps > 5) sSteps = 5;
    inst->snowAccum -= (float)sSteps;
    for (int k = 0; k < sSteps; ++k) {
        float u = Clamp(headU * ColdAirflow_RandRange(&inst->rng, 0.05f, 1.0f), 0.0f, 1.0f);
        Vector3 spinePos, tan;
        ColdAirflow_SamplePath(inst, u, &spinePos, &tan);
        Vector3 lat = (Vector3){ tan.z, 0.0f, -tan.x };
        if (Vector3LengthSqr(lat) < 1e-4f) lat = inst->side;
        else lat = Vector3Normalize(lat);
        float sgn = (ColdAirflow_NextU32(&inst->rng) & 1u) ? 1.0f : -1.0f;
        Vector3 fPos = Vector3Add(spinePos, Vector3Scale(lat, sgn * ColdAirflow_RandRange(&inst->rng, 0.20f, cfg->radius * 1.1f)));
        fPos.y += ColdAirflow_RandRange(&inst->rng, -0.06f, 0.42f);
        Vector3 fVel = Vector3Add(Vector3Scale(tan, ColdAirflow_RandRange(&inst->rng, 1.2f, 2.8f)),
                                  Vector3Scale(lat, sgn * ColdAirflow_RandRange(&inst->rng, 1.4f, 3.0f)));
        fVel.y += ColdAirflow_RandRange(&inst->rng, 0.55f, 1.45f);
        ColdAirflow_EmitFlake(inst, fPos, fVel, 2.6f, 4.3f);
    }
}

static void ColdAirflow_StepArcSweep(ColdAirflowInst *inst, float dt)
{
    const VFX_ColdAirflowConfig *cfg = &inst->cfg;
    const float dur = fmaxf(cfg->emitDuration, 0.10f);
    const float spanRad = Clamp(cfg->arcSpanDeg, 30.0f, 360.0f) * DEG2RAD;
    const float prevU = Clamp((inst->age - dt) / dur, 0.0f, 1.0f);
    const float curU  = Clamp(inst->age / dur, 0.0f, 1.0f);
    const int strands = Clamp(cfg->strandCount, 1, 3);
    const float baseYaw = atan2f(inst->fwd.z, inst->fwd.x);
    const float swSign = (cfg->swirlSpeed >= 0.0f) ? 1.0f : -1.0f;

    inst->emitAccum += dt * Clamp(cfg->density, 0.25f, 2.5f) * 95.0f;
    int steps = (int)inst->emitAccum;
    if (steps > 10) steps = 10;
    inst->emitAccum -= (float)steps;

    for (int k = 0; k < steps; ++k) {
        float u = Math_Mix(prevU, curU, ((float)k + ColdAirflow_Rand01(&inst->rng)) / (float)(steps > 0 ? steps : 1));
        float ang = baseYaw + swSign * (-0.5f * spanRad + u * spanRad);
        Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
        Vector3 tan = { -swSign * rad.z, 0.0f, swSign * rad.x };
        float r = cfg->radius * (0.76f + 0.42f * u);
        float baseY = ColdAirflow_GroundY(inst->cfg.source.x + rad.x * r,
                                          inst->cfg.source.z + rad.z * r,
                                          inst->cfg.source.y) + (0.82f - 0.36f * u);

        for (int s = 0; s < strands; ++s) {
            float hAng = u * cfg->helixTurns * 2.0f * PI + (float)s * (2.0f * PI / (float)strands);
            float rOff = cosf(hAng) * cfg->strandRadius;
            float yOff = sinf(hAng) * cfg->strandRadius * 0.72f;
            Vector3 pos = {
                inst->cfg.source.x + rad.x * (r + rOff),
                baseY + yOff,
                inst->cfg.source.z + rad.z * (r + rOff)
            };
            Vector3 vel = Vector3Add(Vector3Scale(tan, fabsf(cfg->swirlSpeed) * ColdAirflow_RandRange(&inst->rng, 0.80f, 1.20f)),
                                     Vector3Scale(rad, cfg->flowSpeed * ColdAirflow_RandRange(&inst->rng, 0.70f, 1.24f)));
            vel.y += ColdAirflow_RandRange(&inst->rng, -0.35f, 0.30f);
            ColdAirflow_EmitCorePuff(inst, pos, vel, 0.92f + 0.25f * u, 1.0f);

            if (s == 0 && ColdAirflow_Rand01(&inst->rng) < cfg->shoulderRatio * 0.78f) {
                Vector3 shVel = Vector3Add(Vector3Scale(tan, fabsf(cfg->swirlSpeed) * 0.48f),
                                           Vector3Scale(rad, cfg->flowSpeed * 0.52f));
                shVel.y += ColdAirflow_RandRange(&inst->rng, 0.15f, 0.65f);
                ColdAirflow_EmitShoulderPuff(inst, pos, shVel, 1.02f, 0.94f);
            }
        }
    }

    inst->katabaticAccum += dt * Clamp(cfg->density, 0.25f, 2.5f) * 44.0f * cfg->katabaticRatio;
    int kSteps = (int)inst->katabaticAccum;
    if (kSteps > 5) kSteps = 5;
    inst->katabaticAccum -= (float)kSteps;
    for (int k = 0; k < kSteps; ++k) {
        float u = Math_Mix(prevU, curU, ColdAirflow_Rand01(&inst->rng));
        float ang = baseYaw + swSign * (-0.5f * spanRad + u * spanRad);
        Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
        Vector3 tan = { -swSign * rad.z, 0.0f, swSign * rad.x };
        float r = cfg->radius * (0.72f + 0.44f * u);
        Vector3 pos = { inst->cfg.source.x + rad.x * r, inst->cfg.source.y, inst->cfg.source.z + rad.z * r };
        Vector3 slide = Vector3Add(Vector3Scale(rad, cfg->flowSpeed * 0.55f), Vector3Scale(tan, fabsf(cfg->swirlSpeed) * 0.35f));
        ColdAirflow_EmitKatabaticPuff(inst, pos, slide, 1.0f);
    }

    inst->snowAccum += dt * Clamp(cfg->density, 0.25f, 2.5f) * 68.0f * cfg->snowRatio;
    int sSteps = (int)inst->snowAccum;
    if (sSteps > 6) sSteps = 6;
    inst->snowAccum -= (float)sSteps;
    for (int k = 0; k < sSteps; ++k) {
        float u = ColdAirflow_RandRange(&inst->rng, fmaxf(0.0f, prevU - 0.15f), curU);
        float ang = baseYaw + swSign * (-0.5f * spanRad + u * spanRad) + ColdAirflow_RandRange(&inst->rng, -0.14f, 0.14f);
        Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
        Vector3 tan = { -swSign * rad.z, 0.0f, swSign * rad.x };
        float r = cfg->radius * ColdAirflow_RandRange(&inst->rng, 0.65f, 1.28f);
        float gY = ColdAirflow_GroundY(inst->cfg.source.x + rad.x * r, inst->cfg.source.z + rad.z * r, inst->cfg.source.y);
        Vector3 fPos = {
            inst->cfg.source.x + rad.x * r,
            gY + ColdAirflow_RandRange(&inst->rng, 0.18f, 0.96f),
            inst->cfg.source.z + rad.z * r
        };
        Vector3 fVel = Vector3Add(Vector3Scale(rad, ColdAirflow_RandRange(&inst->rng, 1.6f, 3.4f)),
                                  Vector3Scale(tan, fabsf(cfg->swirlSpeed) * ColdAirflow_RandRange(&inst->rng, 0.36f, 0.62f)));
        fVel.y += ColdAirflow_RandRange(&inst->rng, 0.70f, 1.65f);
        ColdAirflow_EmitFlake(inst, fPos, fVel, 2.8f, 4.5f);
    }
}

static void ColdAirflow_StepVortex(ColdAirflowInst *inst, float dt, bool converge)
{
    const VFX_ColdAirflowConfig *cfg = &inst->cfg;
    const int strands = Clamp(cfg->strandCount, 1, 3);
    const float R = fmaxf(cfg->radius, 0.35f);
    const float omega = (cfg->swirlSpeed / R) * 1.15f;
    const float swSign = (cfg->swirlSpeed >= 0.0f) ? 1.0f : -1.0f;

    inst->emitAccum += dt * Clamp(cfg->density, 0.25f, 2.5f) * 62.0f;
    int steps = (int)inst->emitAccum;
    if (steps > 8) steps = 8;
    inst->emitAccum -= (float)steps;

    for (int k = 0; k < steps; ++k) {
        float subT = inst->age - dt + dt * ((float)k / (float)(steps > 0 ? steps : 1));
        float baseAng = subT * omega + ColdAirflow_RandRange(&inst->rng, -0.06f, 0.06f);
        for (int s = 0; s < strands; ++s) {
            float ang = baseAng + (float)s * (2.0f * PI / (float)strands);
            Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
            Vector3 tan = { -swSign * rad.z, 0.0f, swSign * rad.x };
            float rJit = R * ColdAirflow_RandRange(&inst->rng, 0.84f, 1.12f);
            float yBob = sinf(ang * 2.0f + subT * 3.5f) * cfg->strandRadius * 0.85f;
            float baseY = converge
                ? ColdAirflow_GroundY(cfg->source.x + rad.x * rJit, cfg->source.z + rad.z * rJit, cfg->source.y) + 0.36f
                : cfg->source.y;
            Vector3 pos = {
                cfg->source.x + rad.x * rJit,
                baseY + yBob + ColdAirflow_RandRange(&inst->rng, -0.08f, 0.18f),
                cfg->source.z + rad.z * rJit
            };
            float radialSpeed = converge ? -cfg->flowSpeed : (cfg->flowSpeed * 0.22f);
            Vector3 vel = Vector3Add(Vector3Scale(tan, fabsf(cfg->swirlSpeed) * ColdAirflow_RandRange(&inst->rng, 0.84f, 1.18f)),
                                     Vector3Scale(rad, radialSpeed * ColdAirflow_RandRange(&inst->rng, 0.78f, 1.22f)));
            vel.y += converge ? ColdAirflow_RandRange(&inst->rng, 0.10f, 0.55f)
                              : ColdAirflow_RandRange(&inst->rng, -0.15f, 0.25f);
            ColdAirflow_EmitCorePuff(inst, pos, vel, 0.94f, 0.96f);

            if (s == 0 && ColdAirflow_Rand01(&inst->rng) < cfg->shoulderRatio * 0.72f) {
                Vector3 shPos = {
                    cfg->source.x + rad.x * (rJit * (converge ? 0.90f : 1.06f)),
                    pos.y + 0.12f,
                    cfg->source.z + rad.z * (rJit * (converge ? 0.90f : 1.06f))
                };
                Vector3 shVel = Vector3Scale(vel, 0.55f);
                ColdAirflow_EmitShoulderPuff(inst, shPos, shVel, 1.02f, 0.88f);
            }
        }
    }

    inst->katabaticAccum += dt * Clamp(cfg->density, 0.25f, 2.5f) * 34.0f * cfg->katabaticRatio;
    int kSteps = (int)inst->katabaticAccum;
    if (kSteps > 4) kSteps = 4;
    inst->katabaticAccum -= (float)kSteps;
    for (int k = 0; k < kSteps; ++k) {
        float ang = ColdAirflow_RandRange(&inst->rng, 0.0f, 2.0f * PI);
        Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
        Vector3 tan = { -swSign * rad.z, 0.0f, swSign * rad.x };
        float r = R * ColdAirflow_RandRange(&inst->rng, 0.58f, 1.08f);
        Vector3 pos = { cfg->source.x + rad.x * r, cfg->source.y, cfg->source.z + rad.z * r };
        Vector3 slide = Vector3Add(Vector3Scale(tan, fabsf(cfg->swirlSpeed) * 0.42f),
                                   Vector3Scale(rad, converge ? -cfg->flowSpeed * 0.48f : 1.15f));
        ColdAirflow_EmitKatabaticPuff(inst, pos, slide, 1.05f);
    }

    inst->snowAccum += dt * Clamp(cfg->density, 0.25f, 2.5f) * 52.0f * cfg->snowRatio;
    int sSteps = (int)inst->snowAccum;
    if (sSteps > 5) sSteps = 5;
    inst->snowAccum -= (float)sSteps;
    for (int k = 0; k < sSteps; ++k) {
        float ang = ColdAirflow_RandRange(&inst->rng, 0.0f, 2.0f * PI);
        Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
        Vector3 tan = { -swSign * rad.z, 0.0f, swSign * rad.x };
        float r = R * ColdAirflow_RandRange(&inst->rng, 0.55f, 1.18f);
        float gY = ColdAirflow_GroundY(cfg->source.x + rad.x * r, cfg->source.z + rad.z * r, cfg->source.y);
        Vector3 fPos = {
            cfg->source.x + rad.x * r,
            (converge ? gY + ColdAirflow_RandRange(&inst->rng, 0.16f, 1.05f)
                      : cfg->source.y + ColdAirflow_RandRange(&inst->rng, -0.35f, 0.55f)),
            cfg->source.z + rad.z * r
        };
        Vector3 fVel = Vector3Add(Vector3Scale(tan, fabsf(cfg->swirlSpeed) * ColdAirflow_RandRange(&inst->rng, 0.45f, 0.72f)),
                                  Vector3Scale(rad, converge ? ColdAirflow_RandRange(&inst->rng, -2.0f, 1.2f)
                                                             : ColdAirflow_RandRange(&inst->rng, 0.6f, 1.8f)));
        fVel.y += ColdAirflow_RandRange(&inst->rng, 0.65f, 1.65f);
        ColdAirflow_EmitFlake(inst, fPos, fVel, 2.8f, 4.6f);
    }
}

static void ColdAirflow_StepRadialBloom(ColdAirflowInst *inst, float dt)
{
    const VFX_ColdAirflowConfig *cfg = &inst->cfg;
    const float R = fmaxf(cfg->radius, 0.6f);
    const float dens = Clamp(cfg->density, 0.25f, 2.5f);
    const float gY = ColdAirflow_GroundY(cfg->source.x, cfg->source.z, cfg->source.y);

    if (!inst->didInitialBurst) {
        inst->didInitialBurst = true;
        const float lobePhase = ColdAirflow_RandRange(&inst->rng, 0.0f, 2.0f * PI);
        const int coreCount = (int)Clamp(26.0f * dens, 12.0f, 52.0f);
        for (int i = 0; i < coreCount; ++i) {
            float ang = ((float)i + ColdAirflow_RandRange(&inst->rng, -0.3f, 0.3f)) / (float)coreCount * 2.0f * PI;
            float lobe = 0.76f + 0.38f * (0.5f + 0.5f * cosf(ang * 3.0f + lobePhase));
            Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
            Vector3 tan = { -rad.z, 0.0f, rad.x };
            Vector3 pos = {
                cfg->source.x + rad.x * R * ColdAirflow_RandRange(&inst->rng, 0.14f, 0.36f),
                gY + ColdAirflow_RandRange(&inst->rng, 0.16f, 0.42f),
                cfg->source.z + rad.z * R * ColdAirflow_RandRange(&inst->rng, 0.14f, 0.36f)
            };
            Vector3 vel = Vector3Add(Vector3Scale(rad, cfg->flowSpeed * lobe * ColdAirflow_RandRange(&inst->rng, 0.78f, 1.24f)),
                                     Vector3Scale(tan, cfg->swirlSpeed * ColdAirflow_RandRange(&inst->rng, 0.65f, 1.25f)));
            vel.y += ColdAirflow_RandRange(&inst->rng, 0.25f, 0.95f);
            ColdAirflow_EmitCorePuff(inst, pos, vel, 1.04f, 1.05f);
        }

        const int kataCount = (int)Clamp(24.0f * dens * cfg->katabaticRatio, 0.0f, 44.0f);
        for (int i = 0; i < kataCount; ++i) {
            float ang = ((float)i + ColdAirflow_RandRange(&inst->rng, -0.35f, 0.35f)) / (float)(kataCount > 0 ? kataCount : 1) * 2.0f * PI;
            float lobe = 0.78f + 0.34f * (0.5f + 0.5f * cosf(ang * 3.0f + lobePhase + 0.4f));
            Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
            Vector3 tan = { -rad.z, 0.0f, rad.x };
            Vector3 pos = {
                cfg->source.x + rad.x * R * ColdAirflow_RandRange(&inst->rng, 0.18f, 0.55f),
                gY + 0.12f,
                cfg->source.z + rad.z * R * ColdAirflow_RandRange(&inst->rng, 0.18f, 0.55f)
            };
            Vector3 slide = Vector3Add(Vector3Scale(rad, cfg->flowSpeed * 0.74f * lobe),
                                       Vector3Scale(tan, cfg->swirlSpeed * 0.45f));
            ColdAirflow_EmitKatabaticPuff(inst, pos, slide, 1.15f);
        }

        const int flakeCount = (int)Clamp(38.0f * dens * cfg->snowRatio, 0.0f, 64.0f);
        for (int i = 0; i < flakeCount; ++i) {
            float ang = ((float)i + ColdAirflow_RandRange(&inst->rng, -0.3f, 0.3f)) / (float)(flakeCount > 0 ? flakeCount : 1) * 2.0f * PI;
            Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
            Vector3 tan = { -rad.z, 0.0f, rad.x };
            float r = R * ColdAirflow_RandRange(&inst->rng, 0.24f, 0.78f);
            Vector3 fPos = {
                cfg->source.x + rad.x * r,
                gY + ColdAirflow_RandRange(&inst->rng, 0.16f, 0.72f),
                cfg->source.z + rad.z * r
            };
            Vector3 fVel = Vector3Add(Vector3Scale(rad, ColdAirflow_RandRange(&inst->rng, 2.0f, 4.4f)),
                                      Vector3Scale(tan, cfg->swirlSpeed * ColdAirflow_RandRange(&inst->rng, 0.65f, 1.25f)));
            fVel.y += ColdAirflow_RandRange(&inst->rng, 1.1f, 2.4f);
            ColdAirflow_EmitFlake(inst, fPos, fVel, 3.0f, 4.8f);
        }
    }

    /* Follow-through shoulder mist & creeping rim fog during emitDuration. */
    const float dur = fmaxf(cfg->emitDuration, 0.12f);
    const float u = Clamp(inst->age / dur, 0.0f, 1.0f);
    inst->emitAccum += dt * dens * 48.0f;
    int steps = (int)inst->emitAccum;
    if (steps > 6) steps = 6;
    inst->emitAccum -= (float)steps;
    for (int k = 0; k < steps; ++k) {
        float ang = ColdAirflow_RandRange(&inst->rng, 0.0f, 2.0f * PI);
        Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
        Vector3 tan = { -rad.z, 0.0f, rad.x };
        float r = R * (0.28f + 0.70f * u);
        Vector3 pos = { cfg->source.x + rad.x * r, gY + 0.22f, cfg->source.z + rad.z * r };
        Vector3 vel = Vector3Add(Vector3Scale(rad, cfg->flowSpeed * 0.42f * (1.0f - 0.5f * u)),
                                 Vector3Scale(tan, cfg->swirlSpeed * 0.42f));
        vel.y += ColdAirflow_RandRange(&inst->rng, 0.12f, 0.48f);
        ColdAirflow_EmitShoulderPuff(inst, pos, vel, 1.08f, 0.92f);
    }
}

static void ColdAirflow_EmitSocketSegment(ColdAirflowInst *inst, Vector3 from, Vector3 to, Vector3 vel)
{
    const VFX_ColdAirflowConfig *cfg = &inst->cfg;
    Vector3 delta = Vector3Subtract(to, from);
    float dist = Vector3Length(delta);
    float speed = Vector3Length(vel);
    if (dist < 1e-4f || dist > 3.5f) return;

    Vector3 dir = Vector3Scale(delta, 1.0f / dist);
    Vector3 refUp = (fabsf(dir.y) < 0.90f) ? (Vector3){ 0.0f, 1.0f, 0.0f } : (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 perp = Vector3Normalize(Vector3CrossProduct(dir, refUp));
    Vector3 bitan = Vector3CrossProduct(dir, perp);

    const float mistStep = 0.11f / Clamp(cfg->density, 0.45f, 2.2f);
    float startA = inst->socketMistDist;
    inst->socketMistDist += dist;
    int mEmitted = 0;
    while (inst->socketMistDist >= mistStep && mEmitted < 7) {
        float need = mistStep - startA;
        float frac = Clamp(need / dist, 0.0f, 1.0f);
        startA -= mistStep;
        inst->socketMistDist -= mistStep;
        mEmitted++;

        Vector3 base = Vector3Lerp(from, to, frac);
        float ang = (inst->age * 11.0f) + (float)mEmitted * 1.9f;
        Vector3 off = Vector3Add(Vector3Scale(perp, cosf(ang) * cfg->strandRadius),
                                 Vector3Scale(bitan, sinf(ang) * cfg->strandRadius));
        Vector3 pPos = Vector3Add(base, off);
        Vector3 pVel = Vector3Scale(vel, 0.30f);
        float pvl = Vector3Length(pVel);
        if (pvl > 5.2f) pVel = Vector3Scale(pVel, 5.2f / pvl);
        pVel = Vector3Add(pVel, Vector3Scale(perp, ColdAirflow_RandRange(&inst->rng, -0.55f, 0.55f)));
        pVel.y += ColdAirflow_RandRange(&inst->rng, -0.22f, 0.24f);

        float rMul = (speed > 4.2f) ? 1.12f : 0.90f;
        ColdAirflow_EmitCorePuff(inst, pPos, pVel, rMul, 0.94f);
        if ((mEmitted & 1) == 0 && ColdAirflow_Rand01(&inst->rng) < cfg->shoulderRatio * 0.60f) {
            ColdAirflow_EmitShoulderPuff(inst, pPos, Vector3Scale(pVel, 0.58f), rMul * 0.92f, 0.78f);
        }
    }
    if (inst->socketMistDist >= mistStep) inst->socketMistDist = fmodf(inst->socketMistDist, mistStep);

    const float snowStep = 0.22f / Clamp(cfg->density, 0.5f, 2.0f);
    float sStart = inst->socketSnowDist;
    inst->socketSnowDist += dist;
    int sEmitted = 0;
    while (inst->socketSnowDist >= snowStep && sEmitted < 4) {
        float need = snowStep - sStart;
        float frac = Clamp(need / dist, 0.0f, 1.0f);
        sStart -= snowStep;
        inst->socketSnowDist -= snowStep;
        sEmitted++;

        Vector3 fPos = Vector3Lerp(from, to, frac);
        fPos = Vector3Add(fPos, Vector3Scale(perp, ColdAirflow_RandRange(&inst->rng, -0.14f, 0.14f)));
        Vector3 fVel = Vector3Scale(vel, 0.24f);
        float vl = Vector3Length(fVel);
        if (vl > 3.8f) fVel = Vector3Scale(fVel, 3.8f / vl);
        fVel.y += ColdAirflow_RandRange(&inst->rng, 0.25f, 0.78f);
        fVel = Vector3Add(fVel, Vector3Scale(perp, ColdAirflow_RandRange(&inst->rng, -0.72f, 0.72f)));
        ColdAirflow_EmitFlake(inst, fPos, fVel, 2.6f, 4.2f);
    }
    if (inst->socketSnowDist >= snowStep) inst->socketSnowDist = fmodf(inst->socketSnowDist, snowStep);
}

static int ColdAirflow_MakeHandle(int slot, unsigned int gen)
{
    return (int)((gen << 8) | (unsigned int)(slot & 0xFF));
}

static ColdAirflowInst *ColdAirflow_Resolve(int handle)
{
    if (handle <= 0) return NULL;
    int slot = handle & 0xFF;
    unsigned int gen = (unsigned int)(handle >> 8);
    if (slot < 0 || slot >= VC_COLD_AIRFLOW_MAX) return NULL;
    ColdAirflowInst *inst = &s_coldAirflows[slot];
    if (!inst->active || inst->generation != gen) return NULL;
    return inst;
}

int VFX_ComposeColdAirflow(const VFX_ColdAirflowConfig *inCfg)
{
    ColdAirflow_EnsureResources();
    VFX_ColdAirflowConfig cfg = inCfg ? *inCfg : VFX_ColdAirflow_DefaultConfig();
    if (!ColdAirflow_FiniteVec3(cfg.source)) return -1;

    int slot = -1;
    float oldestAge = -1.0f;
    int oldestSlot = 0;
    for (int i = 0; i < VC_COLD_AIRFLOW_MAX; ++i) {
        if (!s_coldAirflows[i].active) { slot = i; break; }
        if (s_coldAirflows[i].age > oldestAge) { oldestAge = s_coldAirflows[i].age; oldestSlot = i; }
    }
    if (slot < 0) slot = oldestSlot;

    ColdAirflowInst *inst = &s_coldAirflows[slot];
    memset(inst, 0, sizeof(*inst));
    inst->active = true;
    inst->generation = (++s_coldAirflowGen & 0x007FFFFFu);
    if (inst->generation == 0u) inst->generation = 1u;
    inst->cfg = cfg;
    inst->rng = (cfg.seed != 0) ? (unsigned int)cfg.seed : (++s_coldAirflowAutoSeed * 1664525u + 1013904223u);

    Vector3 fwd = cfg.forward;
    if (!ColdAirflow_FiniteVec3(fwd) || Vector3LengthSqr(fwd) < 1e-4f) {
        fwd = Vector3Subtract(cfg.target, cfg.source);
        fwd.y = 0.0f;
    }
    if (Vector3LengthSqr(fwd) < 1e-4f) fwd = (Vector3){ 1.0f, 0.0f, 0.0f };
    else fwd = Vector3Normalize(fwd);
    inst->fwd = fwd;
    inst->side = (Vector3){ fwd.z, 0.0f, -fwd.x };
    if (Vector3LengthSqr(inst->side) < 1e-4f) inst->side = (Vector3){ 0.0f, 0.0f, 1.0f };
    else inst->side = Vector3Normalize(inst->side);

    if (cfg.mode == VFX_COLD_AIRFLOW_MODE_PATH_STREAM) {
        ColdAirflow_BuildPath(inst);
    } else if (cfg.mode == VFX_COLD_AIRFLOW_MODE_LIMB_WAKE) {
        inst->socketPos = cfg.source;
        inst->socketPrev = cfg.source;
        inst->hasSocketPrev = true;
    }

    if (cfg.driveWindField) {
        const Vector3 up = { 0.0f, 1.0f, 0.0f };
        float dur = fmaxf(cfg.emitDuration, 0.35f);
        if (cfg.mode == VFX_COLD_AIRFLOW_MODE_VORTEX_CONVERGE || cfg.mode == VFX_COLD_AIRFLOW_MODE_VORTEX_ORBIT) {
            Wind_SpawnVortex(cfg.source, up, fmaxf(cfg.radius * 1.35f, 2.0f),
                             fabsf(cfg.swirlSpeed), cfg.mode == VFX_COLD_AIRFLOW_MODE_VORTEX_CONVERGE ? 6.5f : 1.5f, dur);
        } else if (cfg.mode == VFX_COLD_AIRFLOW_MODE_RADIAL_BLOOM) {
            Wind_SpawnRadialBlast(cfg.source, fmaxf(cfg.radius * 1.4f, 2.5f), fmaxf(cfg.flowSpeed, 6.0f), dur);
        } else if (cfg.mode == VFX_COLD_AIRFLOW_MODE_PATH_STREAM || cfg.mode == VFX_COLD_AIRFLOW_MODE_ARC_SWEEP) {
            Wind_SpawnGust(cfg.source, inst->fwd, fmaxf(cfg.radius * 2.0f, 2.2f), fmaxf(cfg.flowSpeed, 6.5f), dur);
        }
    }

    if (cfg.mode == VFX_COLD_AIRFLOW_MODE_RADIAL_BLOOM) {
        ColdAirflow_StepRadialBloom(inst, 0.016f);
    }
    return ColdAirflow_MakeHandle(slot, inst->generation);
}

void VFX_ColdAirflow_UpdateSocket(int handle, Vector3 pos, Vector3 vel)
{
    ColdAirflowInst *inst = ColdAirflow_Resolve(handle);
    if (!inst || inst->stopped || inst->cfg.mode != VFX_COLD_AIRFLOW_MODE_LIMB_WAKE) return;
    if (!ColdAirflow_FiniteVec3(pos)) return;
    if (!inst->hasSocketPrev) {
        inst->socketPrev = pos;
        inst->socketPos = pos;
        inst->hasSocketPrev = true;
        return;
    }
    inst->socketPos = pos;
    inst->socketVel = ColdAirflow_FiniteVec3(vel) ? vel : (Vector3){ 0 };
    ColdAirflow_EmitSocketSegment(inst, inst->socketPrev, pos, inst->socketVel);
    inst->socketPrev = pos;
}

void VFX_ColdAirflow_Stop(int handle)
{
    ColdAirflowInst *inst = ColdAirflow_Resolve(handle);
    if (!inst) return;
    inst->stopped = true;
    inst->active = false;
}

void VFX_KillColdAirflow(int handle)
{
    VFX_ColdAirflow_Stop(handle);
}

void VFX_ColdAirflow_KillAll(void)
{
    for (int i = 0; i < VC_COLD_AIRFLOW_MAX; ++i) s_coldAirflows[i].active = false;
}

int VC_ColdAirflow_GetActiveCount(void)
{
    int n = 0;
    for (int i = 0; i < VC_COLD_AIRFLOW_MAX; ++i)
        if (s_coldAirflows[i].active) ++n;
    return n;
}

void VC_ColdAirflow_Update(float dt)
{
    if (dt <= 0.0f) return;
    const float clampedDt = fminf(dt, 0.05f);
    for (int i = 0; i < VC_COLD_AIRFLOW_MAX; ++i) {
        ColdAirflowInst *inst = &s_coldAirflows[i];
        if (!inst->active) continue;
        inst->age += clampedDt;

        if (inst->cfg.mode == VFX_COLD_AIRFLOW_MODE_LIMB_WAKE) {
            if (inst->stopped || (inst->cfg.emitDuration > 0.0f && inst->age >= inst->cfg.emitDuration))
                inst->active = false;
            continue;
        }

        const float emitDur = fmaxf(inst->cfg.emitDuration, 0.08f);
        if (!inst->stopped && inst->age <= emitDur + 0.001f) {
            switch (inst->cfg.mode) {
            case VFX_COLD_AIRFLOW_MODE_PATH_STREAM:
                ColdAirflow_StepPathStream(inst, clampedDt);
                break;
            case VFX_COLD_AIRFLOW_MODE_ARC_SWEEP:
                ColdAirflow_StepArcSweep(inst, clampedDt);
                break;
            case VFX_COLD_AIRFLOW_MODE_VORTEX_CONVERGE:
                ColdAirflow_StepVortex(inst, clampedDt, true);
                break;
            case VFX_COLD_AIRFLOW_MODE_VORTEX_ORBIT:
                ColdAirflow_StepVortex(inst, clampedDt, false);
                break;
            case VFX_COLD_AIRFLOW_MODE_RADIAL_BLOOM:
                ColdAirflow_StepRadialBloom(inst, clampedDt);
                break;
            default: break;
            }
        }

        if (inst->stopped || inst->age >= emitDur) {
            inst->active = false;
        }
    }
}
