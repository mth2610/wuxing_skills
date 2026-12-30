// ── WATER DRAGON (THỦY LONG TRẢM — SCULPTED LIQUID DRAGON + SPLASH CROWN) ─────
//
// Complete replacement of the legacy 2D-billboard water dragon.
// Built on core/liquid/ (LiquidMesh + LiquidDroplets) + GPU-skinned 3D Dragon
// mesh (assets/vfx/models/dragon_v12_gold.glb rendered in VFX_MODEL_STYLE_LIQUID_WATER):
//
// 1. Charge Surge: 4 helical water currents lifting off the surface toward the launch
//    point, shedding refracting droplets and pushing launch rings across map water.
// 2. Serpentine Liquid Dragon Flight:
//    - GPU-skinned 3D Asian Dragon mesh (dragon_v12_gold.glb) riding a smooth 3D
//      sinusoidal curve with parallel-transport banking, roaring jaw animation, and
//      head-to-tail spine reveal/dissolve, shaded with screen-space scene refraction,
//      dual-layer flowing wave normals, foamy fins/mane/horns, crystalline fangs,
//      and golden incandescent eyes.
//    - Sculpted inner water core wake + 8 peeling spiraling liquid water filaments
//      (LiquidMesh_DrawTube) wrapping the dragon body in rushing water.
//    - Continuous shedding refracting water beads & cooling spray mist (LiquidDroplets).
//    - Live map water interaction: soft moving shadow spot + real directional shadow +
//      Kelvin wake interactor + periodic surface ripples + aquatic glow light.
// 3. Target Impact Crown Explosion:
//    - 32 arching ballistic liquid water jets (LiquidMesh_DrawBallisticJet).
//    - Dual staggered torn radial water crown skirts (LiquidMesh_DrawTornCrown).
//    - Dense refracting water droplet & mist cascade (LiquidDroplets_SpawnCrownSplash).
//    - Multi-ring map water shockwave, radial wind blast, and conformal wet decal.
//
#ifndef VC_WATER_DRAGON_INL
#define VC_WATER_DRAGON_INL

#include "core/composition/visual_composer.h"
#include "core/composition/common/vc_params.h"
#include "core/liquid/liquid_mesh.h"
#include "core/liquid/liquid_droplets.h"
#include "core/vfx_model/vfx_model.h"
#include "core/motion/motion_fields.h"
#include "core/decals/decal_system.h"
#include "core/wind/wind_system.h"
#include "core/map_manager.h"
#include "core/scene_targets.h"
#include "core/time_fx.h"
#include "core/vfx_light.h"
#include "raylib.h"
#include "raymath.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif
#define WD_TAU (6.28318530717958647692f)

#define VC_WATER_DRAGON_MAX_INSTANCES 6
#define VC_WATER_DRAGON_SPINE_BONES   24
#define VC_WATER_DRAGON_BASE_SCALE    0.40f

typedef struct {
    Vector3 source;
    Vector3 target;
    Vector3 fwdNorm;
    Vector3 rightNorm;
    float totalDist;
    float arcHeight;
    float swimAmplitude;
    float swimFrequency;
    float age;
    float travelTime;
} WD_CurveParams;

typedef struct {
    bool active;
    int id;
    VFX_WaterDragonConfig config;
    float age;
    float chargeDuration;
    float flightDuration;
    float impactDuration;

    float flightProgress;
    Vector3 headPos;
    Vector3 prevHeadPos;
    Vector3 headTangent;
    Vector3 impactPos;
    Vector3 impactSurfPos;

    WD_CurveParams curve;

    int modelHandle;
    bool modelSpawned;
    bool impactTriggered;
    bool secondImpactRipple;
    float impactAge;
    float shedTimer;
    float wakeRippleTimer;
    float chargeRippleTimer;
    unsigned int seed;

    MotionFieldHandle motionField;
} VC_WaterDragonInstance;

static VC_WaterDragonInstance s_waterDragonInstances[VC_WATER_DRAGON_MAX_INSTANCES];
static int s_waterDragonNextId = 1;
static bool s_waterDragonInit = false;
static VFX_WaterDragonConfig s_liveWaterDragonConfig;
static VFX_WaterDragonPreset s_lastDragonPreset = VFX_WATER_DRAGON_PRESET_THUY_LONG_TRAM;

static const char *const s_waterDragonPresetNames[VFX_WATER_DRAGON_PRESET_COUNT] = {
    "Thuy Long Tram",
    "Thuy Long Xuat Hai",
    "Bich Hai Du Long"
};

static inline float WD_Clamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static inline float WD_Smoothstep(float a, float b, float x)
{
    float t = WD_Clamp01((x - a) / fmaxf(b - a, 1e-6f));
    return t * t * (3.0f - 2.0f * t);
}

static inline float WD_Hash01(uint32_t i)
{
    uint32_t h = (i + 657u) * 0x2a7f149bu;
    h = (h ^ (h >> 13)) * 0x45d9f3bu;
    h = (h ^ (h >> 15)) * 0x7feb352du;
    return (float)(h ^ (h >> 16)) * (1.0f / 4294967296.0f);
}

// Evaluates the sinuous 3D flight curve at normalized u in [-0.25 .. 1.35]
// Modeled directly on Thuy-Long-Tram WebGL2 path(u) with dynamic serpentine swim.
static Vector3 WD_EvalPathU(const WD_CurveParams *c, float u)
{
    float uClamped = (u < -0.35f) ? -0.35f : ((u > 1.35f) ? 1.35f : u);
    float b = sinf(WD_Clamp01(uClamped) * PI);
    float w = uClamped * WD_TAU;
    float timeWave = c->age * (c->swimFrequency * 0.28f);

    float lat = c->swimAmplitude * (0.68f * sinf(w * 1.08f - timeWave * 0.45f) * b +
                                    0.22f * sinf(w * 2.05f - timeWave) * b);
    float vertWave = c->arcHeight * (0.62f * b +
                                     0.34f * sinf(w * 1.14f - 3.15f) * fmaxf(0.0f, b) +
                                     0.16f * b * cosf(w * 0.85f));
    // Smooth dive into target past u = 1.0 so the dragon plunges cleanly into the impact crown
    float plunge = (uClamped > 1.0f) ? (-(uClamped - 1.0f) * 1.35f) : 0.0f;

    Vector3 p = Vector3Lerp(c->source, c->target, uClamped);
    p.x += c->rightNorm.x * lat;
    p.z += c->rightNorm.z * lat;
    p.y += vertWave + plunge;
    return p;
}

// Arc-length callback for VFXModel_SetSpinePathOverride (arcDist in metres)
static Vector3 WD_EvalSpineCurve(float arcDist, void *userData)
{
    const WD_CurveParams *c = (const WD_CurveParams *)userData;
    if (!c) return (Vector3){0.0f, 1.2f, 0.0f};
    float dist = fmaxf(c->totalDist, 1.5f);
    float u = arcDist / dist;
    return WD_EvalPathU(c, u);
}

const char *VFX_WaterDragonPreset_Name(VFX_WaterDragonPreset preset)
{
    if ((int)preset < 0 || preset >= VFX_WATER_DRAGON_PRESET_COUNT) return "Unknown";
    return s_waterDragonPresetNames[preset];
}

// ── Default Configurations & Presets ─────────────────────────────────────────

VFX_WaterDragonConfig VFX_WaterDragon_DefaultConfig(void)
{
    VFX_WaterDragonConfig cfg;
    memset(&cfg, 0, sizeof(VFX_WaterDragonConfig));

    cfg.preset = VFX_WATER_DRAGON_PRESET_THUY_LONG_TRAM;
    cfg.travelSpeed = 8.5f;
    cfg.bodyRadius = 0.36f;
    cfg.arcHeight = 1.65f;
    cfg.swimFrequency = 9.0f;
    cfg.swimAmplitude = 0.62f;
    cfg.headScale = 1.15f;
    cfg.spiralSpeed = 12.0f;
    cfg.spiralRadius = 0.65f;
    cfg.waterBodyColor = (Color){16, 46, 58, 255};
    cfg.waterGlowColor = (Color){92, 148, 162, 255};
    cfg.waterFoamColor = (Color){232, 238, 242, 255};
    cfg.puddleRadius = 3.2f;
    cfg.puddleDuration = 1.70f;
    cfg.impactGeyser = true;
    cfg.impactDecal = false;
    cfg.chargeDuration = 0.38f;
    cfg.useDragonMesh = true;
    cfg.filamentCount = 8;
    cfg.dropletScale = 1.05f;

    return cfg;
}

void VFX_WaterDragon_ApplyPreset(VFX_WaterDragonConfig *cfg, VFX_WaterDragonPreset preset)
{
    if (!cfg) return;
    Vector3 keepSrc = cfg->source;
    Vector3 keepDst = cfg->target;
    *cfg = VFX_WaterDragon_DefaultConfig();
    if (Vector3LengthSqr(keepSrc) > 1e-4f) cfg->source = keepSrc;
    if (Vector3LengthSqr(keepDst) > 1e-4f) cfg->target = keepDst;
    cfg->preset = preset;

    switch (preset) {
    case VFX_WATER_DRAGON_PRESET_XUAT_HAI:
        cfg->travelSpeed = 7.4f;
        cfg->bodyRadius = 0.44f;
        cfg->arcHeight = 2.65f;
        cfg->swimAmplitude = 0.78f;
        cfg->headScale = 1.32f;
        cfg->chargeDuration = 0.48f;
        cfg->puddleRadius = 3.8f;
        cfg->puddleDuration = 1.85f;
        cfg->filamentCount = 10;
        cfg->dropletScale = 1.15f;
        break;
    case VFX_WATER_DRAGON_PRESET_DU_LONG:
        cfg->travelSpeed = 13.5f;
        cfg->bodyRadius = 0.30f;
        cfg->arcHeight = 0.85f;
        cfg->swimAmplitude = 0.52f;
        cfg->headScale = 0.98f;
        cfg->chargeDuration = 0.16f;
        cfg->puddleRadius = 2.8f;
        cfg->puddleDuration = 1.45f;
        cfg->filamentCount = 6;
        cfg->dropletScale = 0.95f;
        break;
    case VFX_WATER_DRAGON_PRESET_THUY_LONG_TRAM:
    default:
        break;
    }
    s_lastDragonPreset = preset;
}

VFX_WaterDragonConfig *VFX_WaterDragon_GetLiveConfig(void)
{
    if (!s_waterDragonInit) {
        s_liveWaterDragonConfig = VFX_WaterDragon_DefaultConfig();
        s_waterDragonInit = true;
    }
    return &s_liveWaterDragonConfig;
}

int VFX_WaterDragon_GetParams(VFX_WaterDragonConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;

    if (n < max) {
        out[n++] = (VFX_ParamDef){
            .name = "Preset", .group = "Dragon", .type = VFX_PARAM_ENUM,
            .valPtr = (void *)&cfg->preset,
            .minInt = 0, .maxInt = VFX_WATER_DRAGON_PRESET_COUNT - 1,
            .enumNames = s_waterDragonPresetNames,
            .enumCount = VFX_WATER_DRAGON_PRESET_COUNT
        };
    }

#define DRAGON_PARAM_FLOAT(pname, pgroup, val, vmin, vmax, vstep) \
    do { if (n < max) out[n++] = (VFX_ParamDef){ \
        .name = pname, .group = pgroup, .type = VFX_PARAM_FLOAT, \
        .valPtr = (void*)&(val), .minFloat = vmin, .maxFloat = vmax, \
        .stepFloat = vstep \
    }; } while(0)

#define DRAGON_PARAM_INT(pname, pgroup, val, vmin, vmax) \
    do { if (n < max) out[n++] = (VFX_ParamDef){ \
        .name = pname, .group = pgroup, .type = VFX_PARAM_INT, \
        .valPtr = (void*)&(val), .minInt = vmin, .maxInt = vmax \
    }; } while(0)

#define DRAGON_PARAM_BOOL(pname, pgroup, val) \
    do { if (n < max) out[n++] = (VFX_ParamDef){ \
        .name = pname, .group = pgroup, .type = VFX_PARAM_BOOL, \
        .valPtr = (void*)&(val) \
    }; } while(0)

    DRAGON_PARAM_FLOAT("Travel Speed m/s", "Trajectory", cfg->travelSpeed, 4.0f, 24.0f, 0.5f);
    DRAGON_PARAM_FLOAT("Charge Time s", "Trajectory", cfg->chargeDuration, 0.0f, 1.0f, 0.05f);
    DRAGON_PARAM_FLOAT("Arc Height m", "Trajectory", cfg->arcHeight, 0.3f, 5.0f, 0.15f);
    DRAGON_PARAM_FLOAT("Swim Amplitude m", "Swimming", cfg->swimAmplitude, 0.1f, 1.5f, 0.05f);
    DRAGON_PARAM_FLOAT("Swim Frequency", "Swimming", cfg->swimFrequency, 3.0f, 20.0f, 0.5f);
    DRAGON_PARAM_FLOAT("Dragon Scale", "Body", cfg->headScale, 0.5f, 2.2f, 0.05f);
    DRAGON_PARAM_FLOAT("Water Body Radius", "Body", cfg->bodyRadius, 0.18f, 0.85f, 0.03f);
    DRAGON_PARAM_INT("Water Filaments", "Body", cfg->filamentCount, 0, 12);
    DRAGON_PARAM_FLOAT("Droplet Scale", "Splash", cfg->dropletScale, 0.4f, 2.0f, 0.1f);
    DRAGON_PARAM_FLOAT("Impact Radius m", "Splash", cfg->puddleRadius, 1.2f, 6.0f, 0.2f);
    DRAGON_PARAM_FLOAT("Splash Duration s", "Splash", cfg->puddleDuration, 0.6f, 3.2f, 0.1f);
    DRAGON_PARAM_BOOL("3D Dragon Mesh", "Body", cfg->useDragonMesh);
    DRAGON_PARAM_BOOL("Crown & Jets", "Splash", cfg->impactGeyser);
    DRAGON_PARAM_BOOL("Wet Ground Decal", "Splash", cfg->impactDecal);

#undef DRAGON_PARAM_FLOAT
#undef DRAGON_PARAM_INT
#undef DRAGON_PARAM_BOOL

    return n;
}

static void WD_CleanupInstance(VC_WaterDragonInstance *inst)
{
    if (!inst) return;
    if (inst->modelHandle >= 0 && inst->modelSpawned) {
        VFXModel_Kill(inst->modelHandle);
        inst->modelHandle = -1;
        inst->modelSpawned = false;
    }
    if (inst->motionField != MOTION_FIELD_INVALID) {
        MotionFields_Stop(inst->motionField);
        inst->motionField = MOTION_FIELD_INVALID;
    }
    inst->active = false;
}

// ── Public Composition Entry Points ──────────────────────────────────────────

int VFX_ComposeWaterDragonEx(Vector3 source, Vector3 target, const VFX_WaterDragonConfig *cfg)
{
    if (!s_waterDragonInit) {
        VFX_WaterDragon_GetLiveConfig();
    }

    VC_WaterDragonInstance *inst = NULL;
    for (int i = 0; i < VC_WATER_DRAGON_MAX_INSTANCES; i++) {
        if (!s_waterDragonInstances[i].active) {
            inst = &s_waterDragonInstances[i];
            break;
        }
    }
    if (!inst) {
        inst = &s_waterDragonInstances[0];
        WD_CleanupInstance(inst);
    }

    memset(inst, 0, sizeof(VC_WaterDragonInstance));
    inst->active = true;
    inst->modelHandle = -1;
    inst->motionField = MOTION_FIELD_INVALID;
    inst->id = s_waterDragonNextId++;
    if (s_waterDragonNextId <= 0) s_waterDragonNextId = 1;

    inst->config = cfg ? *cfg : *VFX_WaterDragon_GetLiveConfig();
    // Preserve sane defaults if caller zero-initialized newer append-only fields
    if (inst->config.waterBodyColor.a == 0) inst->config.waterBodyColor = (Color){16, 46, 58, 255};
    if (inst->config.waterGlowColor.a == 0) inst->config.waterGlowColor = (Color){92, 148, 162, 255};
    if (inst->config.waterFoamColor.a == 0) inst->config.waterFoamColor = (Color){232, 238, 242, 255};
    if (inst->config.dropletScale <= 0.01f) inst->config.dropletScale = 1.0f;
    if (inst->config.puddleDuration <= 0.2f) inst->config.puddleDuration = 1.65f;
    if (inst->config.bodyRadius <= 0.05f) inst->config.bodyRadius = 0.36f;
    if (inst->config.headScale <= 0.05f) inst->config.headScale = 1.15f;

    inst->config.source = source;
    inst->config.target = target;
    inst->impactPos = target;

    float targetGroundY = MapManager_GetGroundHeightAt(target.x, target.z);
    float targetWaterY = targetGroundY;
    float targetWaterDepth = 0.0f;
    bool targetOnWater = MapManager_GetWaterInfoAt(target.x, target.z, &targetWaterY, &targetWaterDepth) && targetWaterDepth > 0.01f;
    float surfY = (targetOnWater && targetWaterY > targetGroundY) ? targetWaterY : targetGroundY;
    inst->impactSurfPos = (Vector3){target.x, surfY, target.z};

    // Aim target slightly above the surface for clean head-first strike
    Vector3 strikeTarget = {target.x, fmaxf(target.y, surfY + 0.85f), target.z};
    Vector3 delta = Vector3Subtract(strikeTarget, source);
    float dist = Vector3Length(delta);
    if (dist < 1.2f) {
        strikeTarget = Vector3Add(source, (Vector3){6.5f, 0.2f, 0.0f});
        delta = Vector3Subtract(strikeTarget, source);
        dist = Vector3Length(delta);
    }

    Vector3 fwdXZ = {delta.x, 0.0f, delta.z};
    float xzLen = Vector3Length(fwdXZ);
    Vector3 fwdNorm = (xzLen > 1e-4f) ? Vector3Scale(fwdXZ, 1.0f / xzLen) : (Vector3){0.0f, 0.0f, 1.0f};
    Vector3 rightNorm = {-fwdNorm.z, 0.0f, fwdNorm.x};

    float speed = fmaxf(3.5f, inst->config.travelSpeed);
    inst->chargeDuration = Clamp(inst->config.chargeDuration, 0.0f, 1.2f);
    inst->flightDuration = Clamp(dist / speed, 0.42f, 2.4f);
    inst->impactDuration = Clamp(inst->config.puddleDuration, 0.75f, 3.5f);

    inst->curve.source = source;
    inst->curve.target = strikeTarget;
    inst->curve.fwdNorm = fwdNorm;
    inst->curve.rightNorm = rightNorm;
    inst->curve.totalDist = dist;
    inst->curve.arcHeight = inst->config.arcHeight;
    inst->curve.swimAmplitude = inst->config.swimAmplitude;
    inst->curve.swimFrequency = inst->config.swimFrequency;
    inst->curve.age = 0.0f;
    inst->curve.travelTime = inst->flightDuration;

    inst->headPos = source;
    inst->prevHeadPos = source;
    inst->headTangent = Vector3Scale(delta, 1.0f / dist);
    inst->seed = (unsigned int)(inst->id * 104729 + 31337);

    // Launch map-water ripple if casting over/near water
    float srcGroundY = MapManager_GetGroundHeightAt(source.x, source.z);
    float srcWaterY = srcGroundY;
    float srcWaterDepth = 0.0f;
    if (MapManager_GetWaterInfoAt(source.x, source.z, &srcWaterY, &srcWaterDepth) && srcWaterDepth > 0.01f) {
        MapManager_AddWaterRipple((Vector3){source.x, srcWaterY, source.z}, 3.6f, 0.85f);
    }

    // Motion field wakes surrounding grass, trees, and water surfaces
    MotionFieldRecipe r = {
        .kind = MOTION_RECIPE_MOVING_GUIDE,
        .origin = source,
        .axis = delta,
        .radiusM = inst->config.bodyRadius * 4.2f,
        .speedMps = speed,
        .swirlSpeedMps = inst->config.spiralSpeed,
        .turbulenceSpeedMps = 3.2f,
        .durationSec = inst->chargeDuration + inst->flightDuration + inst->impactDuration,
        .attackSec = 0.05f,
        .fadeSec = 0.28f,
        .guidance = GUIDE_BALANCED,
        .receiverMask = MOTION_RECEIVER_ALL_COMPONENTS
    };
    FieldDesc fieldDesc;
    if (MotionFieldRecipe_Build(&r, &fieldDesc)) {
        inst->motionField = MotionFields_CreateField(&fieldDesc);
    }

    return inst->id;
}

int VFX_ComposeWaterDragon(const VFX_WaterDragonConfig *cfg)
{
    const VFX_WaterDragonConfig *c = cfg ? cfg : VFX_WaterDragon_GetLiveConfig();
    return VFX_ComposeWaterDragonEx(c->source, c->target, c);
}

void VFX_KillWaterDragon(int handle)
{
    for (int i = 0; i < VC_WATER_DRAGON_MAX_INSTANCES; i++) {
        if (s_waterDragonInstances[i].active && s_waterDragonInstances[i].id == handle) {
            WD_CleanupInstance(&s_waterDragonInstances[i]);
            break;
        }
    }
}

bool VFX_WaterDragon_IsAnyActive(void)
{
    for (int i = 0; i < VC_WATER_DRAGON_MAX_INSTANCES; i++) {
        if (s_waterDragonInstances[i].active) return true;
    }
    return false;
}

// ── Physical Simulation & State Update ───────────────────────────────────────

void VC_WaterDragon_Update(float dt)
{
    if (dt <= 0.0f) return;
    if (dt > 0.05f) dt = 0.05f;

    if (s_waterDragonInit && s_liveWaterDragonConfig.preset != s_lastDragonPreset) {
        VFX_WaterDragon_ApplyPreset(&s_liveWaterDragonConfig, s_liveWaterDragonConfig.preset);
    }

    for (int instIdx = 0; instIdx < VC_WATER_DRAGON_MAX_INSTANCES; instIdx++) {
        VC_WaterDragonInstance *inst = &s_waterDragonInstances[instIdx];
        if (!inst->active) continue;

        const VFX_WaterDragonConfig *cfg = &inst->config;
        inst->age += dt;
        inst->curve.age = inst->age;

        float flightT = inst->age - inst->chargeDuration;

        // ── Phase 1: Gathering Water Swirl ──
        if (flightT < 0.0f) {
            inst->flightProgress = 0.0f;
            inst->headPos = cfg->source;
            inst->chargeRippleTimer += dt;
            if (inst->chargeRippleTimer >= 0.14f) {
                inst->chargeRippleTimer = 0.0f;
                float wy = 0.0f, wd = 0.0f;
                if (MapManager_GetWaterInfoAt(cfg->source.x, cfg->source.z, &wy, &wd) && wd > 0.01f) {
                    MapManager_AddWaterRipple((Vector3){cfg->source.x, wy, cfg->source.z}, 3.4f, 0.72f);
                }
            }
            inst->shedTimer += dt;
            if (inst->shedTimer >= 0.025f) {
                inst->shedTimer = 0.0f;
                LiquidDroplets_SpawnStreamShed(cfg->source, (Vector3){0.0f, 2.2f, 0.0f},
                                               0.65f, 6, cfg->dropletScale * 0.80f);
            }
            VFXLight_Spawn(cfg->source, cfg->waterGlowColor, 2.8f, 0.06f, VFX_PRIORITY_LOW);
            continue;
        }

        // ── Phase 2: Serpentine Flight (Spawn GPU-skinned Liquid Dragon on launch) ──
        if (!inst->modelSpawned && cfg->useDragonMesh) {
            int asset = VFX_DragonQi_GetAsset();
            if (asset >= 0) {
                VFXModelSpawnParams mp = {0};
                mp.position = cfg->source;
                mp.scale = VC_WATER_DRAGON_BASE_SCALE * cfg->headScale;
                mp.clipName = "swim_s";
                mp.loop = true;
                mp.animSpeed = 1.2f;
                mp.lifetime = inst->flightDuration + 0.78f;
                mp.fadeInTime = 0.10f;
                mp.fadeOutTime = 0.28f;
                mp.style = VFX_MODEL_STYLE_LIQUID_WATER;
                mp.tint = WHITE;
                mp.glowColor = cfg->waterGlowColor;
                mp.glowIntensity = 1.35f;
                mp.opacity = 0.94f;
                inst->modelHandle = VFXModel_Spawn(asset, &mp);
                if (inst->modelHandle >= 0) {
                    VFXModel_SetSpineReveal(inst->modelHandle, 0.0f, 0.14f);
                }
            }
            inst->modelSpawned = true;
        }

        float p = flightT / fmaxf(inst->flightDuration, 0.1f);
        inst->flightProgress = WD_Clamp01(p);

        inst->prevHeadPos = inst->headPos;
        float headU = (p <= 1.0f) ? p : (1.0f + (p - 1.0f) * 0.85f);
        inst->headPos = WD_EvalPathU(&inst->curve, headU);

        Vector3 headDelta = Vector3Subtract(inst->headPos, inst->prevHeadPos);
        float deltaLen = Vector3Length(headDelta);
        Vector3 headVel = (dt > 1e-4f) ? Vector3Scale(headDelta, 1.0f / dt) : Vector3Zero();
        if (deltaLen > 0.001f) {
            inst->headTangent = Vector3Scale(headDelta, 1.0f / deltaLen);
        }

        // Drive GPU-skinned Dragon V12 spine along the flight path
        if (inst->modelHandle >= 0 && VFXModel_IsAlive(inst->modelHandle)) {
            float impactElapsed = inst->impactTriggered ? inst->impactAge : 0.0f;
            float headArc = headU * inst->curve.totalDist;
            float bodyScale = VC_WATER_DRAGON_BASE_SCALE * cfg->headScale;
            float jawOpen = 0.24f + 0.14f * sinf(inst->age * 9.5f) + 0.10f * sinf(p * 6.0f);
            if (inst->impactTriggered) jawOpen = 0.62f;

            float revEnd = WD_Clamp01(0.14f + 0.86f * WD_Smoothstep(0.0f, 0.34f, p));
            float revStart = inst->impactTriggered
                ? WD_Clamp01(WD_Smoothstep(0.0f, 0.56f, impactElapsed))
                : 0.0f;

            VFXModel_SetSpineReveal(inst->modelHandle, revStart, revEnd);
            VFXModel_SetSpinePathOverride(inst->modelHandle, VC_WATER_DRAGON_SPINE_BONES,
                                          headArc, bodyScale, 1.35f, jawOpen,
                                          WD_EvalSpineCurve, &inst->curve);
        }

        // Update MotionField + Wind wake
        if (inst->motionField != MOTION_FIELD_INVALID) {
            FieldTransform xf = {
                .position = inst->headPos,
                .axisX = {1.0f, 0.0f, 0.0f},
                .axisY = {0.0f, 1.0f, 0.0f},
                .axisZ = {0.0f, 0.0f, 1.0f}
            };
            MotionFields_SetTransform(inst->motionField, &xf);
        }

        if (!inst->impactTriggered || inst->impactAge < 0.45f) {
            Wind_SpawnGust(inst->headPos, inst->headTangent,
                           cfg->bodyRadius * 4.5f, fminf(cfg->travelSpeed * 0.75f, 14.0f), 0.18f);

            // Live map water interaction: wake ripples + soft water shadow spot + dynamic glow
            int shadowSlot = instIdx % 4;
            float headStrength = 1.0f - WD_Smoothstep(0.0f, 0.45f, inst->impactTriggered ? inst->impactAge : 0.0f);
            MapManager_SetWaterShadowSpot(shadowSlot, inst->headPos,
                                          fmaxf(0.85f, cfg->bodyRadius * 2.8f), 0.52f * headStrength);

            float wy = 0.0f, wd = 0.0f;
            if (MapManager_GetWaterInfoAt(inst->headPos.x, inst->headPos.z, &wy, &wd) && wd > 0.01f) {
                float hAbove = inst->headPos.y - wy;
                if (hAbove < 3.5f) {
                    MapManager_SetWaterInteractor((Vector3){inst->headPos.x, wy, inst->headPos.z},
                                                  headVel, cfg->bodyRadius * 2.4f);
                    inst->wakeRippleTimer += dt;
                    if (inst->wakeRippleTimer >= 0.11f) {
                        inst->wakeRippleTimer = 0.0f;
                        float amp = Clamp(1.0f - hAbove * 0.22f, 0.35f, 0.95f);
                        MapManager_AddWaterRipple((Vector3){inst->headPos.x, wy, inst->headPos.z}, 3.2f, amp);
                    }
                }
            }

            // Continuous shedding water droplets along the surging body (WebGL2 Droplets j==1)
            inst->shedTimer += dt;
            while (inst->shedTimer >= 0.016f) {
                inst->shedTimer -= 0.016f;
                float uSample = WD_Clamp01(p - WD_Hash01(inst->seed + (uint32_t)(inst->age * 1000.0f)) * 0.58f);
                Vector3 sp = WD_EvalPathU(&inst->curve, uSample);
                LiquidDroplets_SpawnStreamShed(sp, headVel, cfg->bodyRadius * 1.55f,
                                               9, cfg->dropletScale * (0.68f + 0.45f * WD_Smoothstep(0.0f, 0.24f, p)));
            }

            VFXLight_Spawn(inst->headPos, cfg->waterGlowColor, cfg->bodyRadius * 9.5f, 0.05f, VFX_PRIORITY_LOW);
        }

        // ── Phase 3: Target Impact Crown Explosion ──
        if (p >= 1.0f && !inst->impactTriggered) {
            inst->impactTriggered = true;
            inst->impactAge = 0.0f;

            // Dense refracting droplet + mist explosion (WebGL2 Droplets j==2)
            LiquidDroplets_SpawnCrownSplash(inst->impactSurfPos, cfg->puddleRadius * 0.38f,
                                            520, Clamp(0.85f + cfg->bodyRadius * 0.65f, 0.85f, 1.45f));

            // Multi-ring map-water impact shockwave + wind blast + wet ground decal + impact flash
            MapManager_AddWaterRipple(inst->impactSurfPos, cfg->puddleRadius * 1.95f, 1.40f);
            Wind_SpawnRadialBlast(inst->impactSurfPos, cfg->puddleRadius * 1.85f, 16.5f, 0.40f);
            if (cfg->impactDecal) {
                VFX_ComposeDecal(inst->impactSurfPos, VC_MAT_WATER, cfg->puddleRadius, 0.82f, 1.0f);
            }
            VFXLight_Spawn((Vector3){inst->impactSurfPos.x, inst->impactSurfPos.y + 1.1f, inst->impactSurfPos.z},
                           (Color){110, 232, 255, 255}, cfg->puddleRadius * 2.2f, 0.38f, VFX_PRIORITY_HIGH_ULTIMATE);
        }

        if (inst->impactTriggered) {
            inst->impactAge += dt;
            if (!inst->secondImpactRipple && inst->impactAge >= 0.17f) {
                inst->secondImpactRipple = true;
                MapManager_AddWaterRipple(inst->impactSurfPos, cfg->puddleRadius * 1.65f, 0.98f);
            }
            if (inst->impactAge >= inst->impactDuration) {
                WD_CleanupInstance(inst);
            }
        }
    }
}

// ── Sculpted Liquid Mesh Evaluation Callbacks ────────────────────────────────

typedef struct {
    const VC_WaterDragonInstance *inst;
    float tailU;
    float headU;
    float power;
    float impactAge;
    float time;
    int filamentIdx;
    float phase;
    float spin;
    float width;
} WD_TubeEvalCtx;

static float WD_BodyRadiusAt(const WD_TubeEvalCtx *ctx, float u)
{
    const float baseR = ctx->inst->config.bodyRadius;
    float rWave = (baseR + 0.055f * sinf(10.0f * u - ctx->time * 5.0f) +
                   0.032f * cosf(27.0f * u + ctx->time * 2.0f));
    float tailTaper = WD_Smoothstep(ctx->tailU - 0.01f, ctx->tailU + 0.38f, u);
    float headSwell = 0.62f + 0.38f * WD_Smoothstep(ctx->tailU, ctx->headU, u);
    float tipTaper = 1.0f - 0.72f * WD_Smoothstep(0.985f, 1.03f, u + fmaxf(ctx->impactAge, 0.0f) * 0.6f);
    return fmaxf(0.002f, rWave * tailTaper * headSwell * ctx->power * tipTaper);
}

static LiquidMeshTubeSample WD_EvalCoreBody(float f, void *userData)
{
    const WD_TubeEvalCtx *ctx = (const WD_TubeEvalCtx *)userData;
    float u = ctx->tailU + (ctx->headU - ctx->tailU) * f;
    // When the 3D dragon mesh is active, keep the sculpted inner water mantle slightly
    // slimmer at the head and fuller at the trailing wake tail so both merge seamlessly.
    float meshBlend = ctx->inst->config.useDragonMesh
        ? (0.58f + 0.42f * (1.0f - WD_Smoothstep(0.45f, 0.92f, f)))
        : 1.0f;
    float r = WD_BodyRadiusAt(ctx, u) * meshBlend;
    LiquidMeshTubeSample s = {0};
    s.pos = WD_EvalPathU(&ctx->inst->curve, u);
    s.radiusX = r;
    s.radiusY = r * 1.12f;
    s.foam = 0.045f + 0.22f * (1.0f - f);
    s.bank = u * 5.0f;
    return s;
}

static LiquidMeshTubeSample WD_EvalPeelingFilament(float f, void *userData)
{
    const WD_TubeEvalCtx *ctx = (const WD_TubeEvalCtx *)userData;
    int j = ctx->filamentIdx;
    float u = ctx->tailU + (ctx->headU - ctx->tailU) * f;
    float a = ctx->phase + ctx->spin * u + ctx->time * ((j & 1) ? 2.1f : -1.65f) +
              0.58f * sinf(10.0f * u + (float)(j * 3) + ctx->time);
    float r = WD_BodyRadiusAt(ctx, u);
    float d = r * (1.08f + 0.46f * sinf(u * 13.0f + (float)j - ctx->time * 4.0f)) +
              0.068f * powf(fmaxf(0.0f, sinf(f * PI)), 0.55f);

    Vector3 center = WD_EvalPathU(&ctx->inst->curve, u);
    Vector3 right = ctx->inst->curve.rightNorm;
    Vector3 pos = {
        center.x + right.x * (cosf(a) * d),
        center.y + sinf(a) * d * 1.18f,
        center.z + right.z * (cosf(a) * d) + 0.032f * sinf(u * 14.0f)
    };
    float headClear = ctx->inst->config.useDragonMesh ? (1.0f - 0.82f * WD_Smoothstep(0.76f, 0.96f, f)) : 1.0f;
    float w = 0.002f + ctx->width * powf(fmaxf(0.0f, sinf(PI * f)), 0.45f) * headClear *
              (0.73f + 0.27f * cosf(35.0f * u + ctx->time * 9.0f + (float)j)) * ctx->power;

    LiquidMeshTubeSample s = {0};
    s.pos = pos;
    s.radiusX = w;
    s.radiusY = w * ((j & 1) ? 1.0f : 1.55f);
    s.foam = 0.16f + 0.14f * sinf(13.0f * u + ctx->phase) + ((j % 4 == 2) ? 0.22f : 0.0f);
    s.bank = a;
    return s;
}

typedef struct {
    Vector3 origin;
    Vector3 tip;
    float time;
    float power;
    float chargeFrac;
    int strandIdx;
} WD_ChargeCtx;

static LiquidMeshTubeSample WD_EvalChargeStrand(float u, void *userData)
{
    const WD_ChargeCtx *c = (const WD_ChargeCtx *)userData;
    int k = c->strandIdx;
    float phase = (float)k * (PI * 0.5f) + 5.45f * c->time;
    float a = phase - u * 4.84f;
    float r = (0.62f + u * 0.78f + 0.12f * sinf(9.0f * u + c->time * 8.0f)) *
              (1.0f - 0.50f * WD_Smoothstep(0.50f, 1.0f, c->chargeFrac));
    float yOff = (1.0f - u) * (0.55f + c->chargeFrac * 0.75f) + 0.13f * sinf(a * 2.0f + c->time * 7.0f);
    Vector3 p = {
        c->origin.x + r * sinf(a),
        c->origin.y - 0.80f + yOff,
        c->origin.z + r * cosf(a)
    };
    float pull = WD_Smoothstep(0.52f, 1.0f, 1.0f - u) * 0.85f;
    p = Vector3Lerp(p, c->tip, pull);

    float w = 0.002f + (0.068f + 0.036f * sinf(u * 22.0f + phase)) * c->power * sinf(u * PI);
    LiquidMeshTubeSample s = {0};
    s.pos = p;
    s.radiusX = w;
    s.radiusY = w * ((k & 1) ? 1.0f : 1.95f);
    s.foam = 0.24f + 0.20f * cosf(u * 7.0f + phase);
    s.bank = a;
    return s;
}

// ── 3D Draw Hooks (Snapshot Request + World Refraction Pass) ─────────────────

void VC_WaterDragon_Draw3D(Camera3D cam)
{
    (void)cam;
    if (VFX_WaterDragon_IsAnyActive()) {
        SceneTargets_RequestSceneSnapshot();
    }
}

void VC_WaterDragon_DrawRefraction(Camera3D cam)
{
    if (!VFX_WaterDragon_IsAnyActive()) return;
    float time = TimeFX_Elapsed();

    for (int instIdx = 0; instIdx < VC_WATER_DRAGON_MAX_INSTANCES; instIdx++) {
        const VC_WaterDragonInstance *inst = &s_waterDragonInstances[instIdx];
        if (!inst->active) continue;

        const VFX_WaterDragonConfig *cfg = &inst->config;
        if (!LiquidMesh_Begin(cam, time, cfg->waterBodyColor, cfg->waterGlowColor, cfg->waterFoamColor))
            continue;

        // 1. Charge Vortex Streams lifting off surface into the launch point (WebGL2 charge())
        float chargeEnd = inst->chargeDuration + 0.45f;
        if (inst->chargeDuration > 0.02f && inst->age > 0.0f && inst->age < chargeEnd) {
            float cPower = WD_Smoothstep(0.0f, fmaxf(0.12f, inst->chargeDuration * 0.45f), inst->age) *
                           (1.0f - WD_Smoothstep(inst->chargeDuration * 0.85f, chargeEnd, inst->age));
            if (cPower > 0.01f) {
                WD_ChargeCtx cc = {
                    .origin = cfg->source,
                    .tip = Vector3Add(cfg->source, Vector3Scale(inst->headTangent, 0.45f)),
                    .time = inst->age,
                    .power = cPower,
                    .chargeFrac = WD_Clamp01(inst->age / fmaxf(inst->chargeDuration, 0.1f)),
                    .strandIdx = 0
                };
                for (int k = 0; k < 4; k++) {
                    cc.strandIdx = k;
                    LiquidMeshKind kind = (k % 3 == 0) ? LIQUID_MESH_KIND_FOAMY_CREST : LIQUID_MESH_KIND_WATER_BODY;
                    LiquidMesh_DrawTube(42, 7, WD_EvalChargeStrand, &cc, kind, 0.28f,
                                        (Vector3){0.0f, 1.0f, 0.0f}, time, cPower);
                }
            }
        }

        // 2. Sculpted Liquid Water Mantle + Peeling Spiraling Filaments along the dragon body
        float flightT = inst->age - inst->chargeDuration;
        if (flightT > 0.0f && (!inst->impactTriggered || inst->impactAge < 0.68f)) {
            float p = flightT / fmaxf(inst->flightDuration, 0.1f);
            float iAge = inst->impactTriggered ? inst->impactAge : 0.0f;
            float headU = fminf(1.02f, p + 0.02f);
            float tailU = fmaxf(-0.14f, fminf(1.0f, p) - 0.92f);
            if (inst->impactTriggered) {
                float retractU = -0.14f + 1.14f * WD_Smoothstep(0.0f, 0.68f, iAge);
                if (retractU > tailU) tailU = retractU;
            }
            float bodyPower = WD_Smoothstep(0.0f, 0.16f, p) * (1.0f - WD_Smoothstep(0.0f, 0.66f, iAge));
            if (tailU < headU - 0.02f && bodyPower > 0.01f) {
                WD_TubeEvalCtx ctx = {
                    .inst = inst,
                    .tailU = tailU,
                    .headU = headU,
                    .power = bodyPower,
                    .impactAge = iAge,
                    .time = time,
                    .filamentIdx = 0,
                    .phase = 0.0f,
                    .spin = 0.0f,
                    .width = 0.0f
                };

                // Core rushing water body / wake stream
                LiquidMesh_DrawTube(cfg->useDragonMesh ? 64 : 92, cfg->useDragonMesh ? 12 : 16,
                                    WD_EvalCoreBody, &ctx, LIQUID_MESH_KIND_WATER_BODY,
                                    0.23f, (Vector3){0.0f, 1.0f, 0.0f}, time, bodyPower);

                // Peeling spiraling liquid filaments & spray ribbons (WebGL2 flight() L608-617)
                int nFilaments = Clamp(cfg->filamentCount, 0, 12);
                for (int j = 0; j < nFilaments; j++) {
                    ctx.filamentIdx = j;
                    ctx.phase = WD_TAU * (float)j / 8.0f;
                    ctx.spin = ((j % 3 == 0) ? -1.0f : 1.0f) * (6.0f + 6.0f * WD_Hash01(inst->seed + (uint32_t)(3 * j)));
                    ctx.width = (j < 6)
                        ? (0.056f + 0.052f * WD_Hash01(inst->seed + (uint32_t)(j + 41)))
                        : (0.016f + 0.026f * WD_Hash01(inst->seed + (uint32_t)(j + 42)));
                    LiquidMeshKind fKind = (j % 4 == 1) ? LIQUID_MESH_KIND_FOAMY_CREST : LIQUID_MESH_KIND_WATER_BODY;
                    LiquidMesh_DrawTube(48, 6, WD_EvalPeelingFilament, &ctx, fKind, 0.30f,
                                        (Vector3){0.0f, 1.0f, 0.0f}, time, bodyPower);
                }
            }
        }

        // 3. Target Impact: Ballistic Water Jets + Dual Torn Radial Water Crowns (WebGL2 impact())
        if (inst->impactTriggered && cfg->impactGeyser && inst->impactAge < inst->impactDuration) {
            float dtImp = inst->impactAge;
            float impFade = 1.0f - WD_Smoothstep(inst->impactDuration * 0.68f, inst->impactDuration, dtImp);

            if (impFade > 0.01f) {
                int jetCount = 32;
                for (int j = 0; j < jetCount; j++) {
                    uint32_t k = inst->seed + (uint32_t)(j * 19);
                    float a = (float)j * 2.4f;
                    float v = 1.65f + 3.05f * WD_Hash01(k + 7u);
                    float vY = 1.60f + 5.05f * WD_Hash01(k + 48u);
                    bool fromLake = (j % 3 == 1);
                    float jAge = dtImp - 0.18f * WD_Hash01(k + 9u) - (fromLake ? 0.12f : 0.0f);
                    if (jAge <= 0.0f) continue;
                    float life = 0.51f + 0.54f * WD_Hash01(k + 2u);
                    if (jAge >= life) continue;

                    float w0 = 0.044f + 0.145f * WD_Hash01(k + 3u);
                    Vector3 jOrig = {
                        inst->impactSurfPos.x,
                        inst->impactSurfPos.y + (fromLake ? 0.04f : 0.88f),
                        inst->impactSurfPos.z
                    };
                    Vector3 jVel = {
                        cosf(a) * v + inst->curve.fwdNorm.x * 0.65f,
                        vY,
                        sinf(a) * v + inst->curve.fwdNorm.z * 0.65f
                    };
                    LiquidMeshKind jKind = (j % 5 == 0) ? LIQUID_MESH_KIND_FOAMY_CREST : LIQUID_MESH_KIND_WATER_BODY;
                    LiquidMesh_DrawBallisticJet(jOrig, jVel, 14.3f, jAge, life, w0,
                                                (j & 1) ? 1.0f : 2.05f, 18, 7, jKind, (float)j, time, impFade);
                }

                // Dual staggered torn radial water crown skirts
                if (dtImp < 1.24f) {
                    for (int k = 0; k < 2; k++) {
                        float cAge = dtImp - 0.18f * (float)k;
                        if (cAge <= 0.0f) continue;
                        LiquidMesh_DrawTornCrown(inst->impactSurfPos, cAge, 1.04f,
                                                 0.18f, 2.55f, k ? 0.62f : 1.12f,
                                                 116, 10, (float)k * 1.3f, time, impFade);
                    }
                }
            }
        }

        LiquidMesh_End();
    }
}

#endif // VC_WATER_DRAGON_INL
