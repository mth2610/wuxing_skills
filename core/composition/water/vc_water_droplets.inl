// ── WATER DROPLETS (THỦY CHÂU PHI TIỄN / HẠT NƯỚC VĂNG) ───────────────────────
//
// Standalone, high-performance, arbitrary-angle photorealistic water droplets,
// spray mist, foam flecks, and motion-blurred water streaks built directly on
// the compact core/liquid/LiquidDroplets pool (1 batched draw call for up to
// 4096 droplets, frustum-culled, wind-advected, ground-bouncing, water-rippling).
//
// Designed for maximum generality across combat, movement, weather & environment:
//   0: Radial Burst      — 360-deg spherical/hemispherical drop explosion
//   1: Directional Spray — Focused cone spray along any 3D vector
//   2: Slash Whip        — Centrifugal planar droplet/streak arc at any roll angle
//   3: Mist Cascade      — Continuous waterfall / fountain spray & fine mist
//   4: Vortex Sprinkles  — Helical orbiting droplets & foam around any 3D axis
//   5: Rain Curtain      — Falling backlit droplets & eave drips with ground bounce
//   6: Surface Ricochet  — Angled wall/cliff/shield splashback along surfaceNormal
//
#ifndef VC_WATER_DROPLETS_INL
#define VC_WATER_DROPLETS_INL

#include "core/composition/visual_composer.h"
#include "core/composition/common/vc_params.h"
#include "core/liquid/liquid_droplets.h"
#include "core/map_manager.h"
#include "core/scene_targets.h"
#include "raylib.h"
#include "raymath.h"
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

#define VC_WATER_DROPLETS_MAX_INSTANCES 12

typedef struct {
    bool active;
    int id;
    VFX_WaterDropletsConfig config;
    float age;
    float emitAccum;
    bool burstFired;
    Vector3 dirNorm;
    Vector3 normalNorm;
} VC_WaterDropletsInstance;

static VC_WaterDropletsInstance s_wdDropInstances[VC_WATER_DROPLETS_MAX_INSTANCES];
static int s_wdDropNextId = 1;
static bool s_wdDropInit = false;
static VFX_WaterDropletsConfig s_liveWaterDropletsConfig;
static VFX_WaterDropletsPreset s_lastWaterDropletsPreset = VFX_WATER_DROPLETS_RADIAL_BURST;

static const char *const s_waterDropletsPresetNames[VFX_WATER_DROPLETS_PRESET_COUNT] = {
    "Radial Burst",
    "Directional Spray",
    "Slash Whip",
    "Mist Cascade",
    "Vortex Sprinkles",
    "Rain Curtain",
    "Surface Ricochet"
};

static const char *const s_waterDropletsShapeNames[6] = {
    "Point Burst",
    "Cone Spray",
    "Disc Ring",
    "Arc Fan",
    "Line Curtain",
    "Vortex Swirl"
};

static inline Vector3 WD_SafeNorm(Vector3 v, Vector3 fallback)
{
    float l2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (l2 > 1e-8f) {
        float inv = 1.0f / sqrtf(l2);
        return (Vector3){v.x * inv, v.y * inv, v.z * inv};
    }
    return fallback;
}

const char *VFX_WaterDropletsPreset_Name(VFX_WaterDropletsPreset preset)
{
    if ((int)preset < 0 || preset >= VFX_WATER_DROPLETS_PRESET_COUNT) return "Unknown";
    return s_waterDropletsPresetNames[preset];
}

VFX_WaterDropletsConfig VFX_WaterDroplets_DefaultConfig(void)
{
    VFX_WaterDropletsConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.preset = VFX_WATER_DROPLETS_RADIAL_BURST;
    cfg.emissionShape = (int)LIQUID_EMIT_DISC_RING;
    cfg.position = (Vector3){6.0f, 0.25f, 4.4f};
    cfg.direction = (Vector3){1.0f, 0.25f, 0.0f};
    cfg.planeNormal = (Vector3){0.0f, 1.0f, 0.0f};
    cfg.rollDeg = 0.0f;
    cfg.arcSpanDeg = 165.0f;
    cfg.spreadDeg = 62.0f;
    cfg.emitRadius = 0.48f;
    cfg.lineLength = 2.8f;
    cfg.continuous = false;
    cfg.duration = 1.35f;
    cfg.emitRate = 260.0f;
    cfg.beadCount = 380;
    cfg.speedMin = 1.8f;
    cfg.speedMax = 6.8f;
    cfg.liftSpeed = 2.2f;
    cfg.dropletScale = 1.05f;
    cfg.gravity = 10.4f;
    cfg.drag = 0.72f;
    cfg.bounce = 0.28f;
    cfg.windInfluence = 0.35f;
    cfg.includeMist = true;
    cfg.includeFoam = true;
    cfg.includeStreaks = true;
    cfg.rippleOnWater = true;
    return cfg;
}

void VFX_WaterDroplets_ApplyPreset(VFX_WaterDropletsConfig *cfg, VFX_WaterDropletsPreset preset)
{
    if (!cfg) return;
    Vector3 keepPos = cfg->position;
    Vector3 keepDir = cfg->direction;
    Vector3 keepNrm = cfg->planeNormal;
    *cfg = VFX_WaterDroplets_DefaultConfig();
    if (Vector3LengthSqr(keepPos) > 1e-4f) cfg->position = keepPos;
    if (Vector3LengthSqr(keepDir) > 1e-4f) cfg->direction = keepDir;
    if (Vector3LengthSqr(keepNrm) > 1e-4f) cfg->planeNormal = keepNrm;
    cfg->preset = preset;

    switch (preset) {
    case VFX_WATER_DROPLETS_DIRECTIONAL_SPRAY:
        cfg->emissionShape = (int)LIQUID_EMIT_CONE_SPRAY;
        cfg->direction = (Vector3){1.0f, 0.35f, 0.15f};
        cfg->spreadDeg = 28.0f;
        cfg->emitRadius = 0.16f;
        cfg->continuous = false;
        cfg->duration = 1.15f;
        cfg->beadCount = 340;
        cfg->speedMin = 3.2f;
        cfg->speedMax = 8.8f;
        cfg->liftSpeed = 0.4f;
        cfg->dropletScale = 0.96f;
        cfg->bounce = 0.22f;
        cfg->includeStreaks = true;
        break;
    case VFX_WATER_DROPLETS_SLASH_WHIP:
        cfg->emissionShape = (int)LIQUID_EMIT_ARC_FAN;
        cfg->direction = (Vector3){1.0f, 0.0f, 0.0f};
        cfg->planeNormal = (Vector3){0.0f, 1.0f, 0.0f};
        cfg->rollDeg = 24.0f;
        cfg->arcSpanDeg = 185.0f;
        cfg->spreadDeg = 18.0f;
        cfg->emitRadius = 1.35f;
        cfg->continuous = false;
        cfg->duration = 1.05f;
        cfg->beadCount = 360;
        cfg->speedMin = 3.4f;
        cfg->speedMax = 9.4f;
        cfg->liftSpeed = 0.75f;
        cfg->dropletScale = 1.10f;
        cfg->gravity = 9.6f;
        cfg->bounce = 0.18f;
        cfg->includeMist = true;
        cfg->includeFoam = true;
        cfg->includeStreaks = true;
        break;
    case VFX_WATER_DROPLETS_MIST_CASCADE:
        cfg->emissionShape = (int)LIQUID_EMIT_LINE_CURTAIN;
        cfg->direction = (Vector3){0.35f, 0.90f, 0.0f};
        cfg->planeNormal = (Vector3){0.0f, 1.0f, 0.0f};
        cfg->spreadDeg = 34.0f;
        cfg->emitRadius = 0.35f;
        cfg->lineLength = 2.4f;
        cfg->continuous = true;
        cfg->duration = 2.60f;
        cfg->emitRate = 320.0f;
        cfg->beadCount = 90;
        cfg->speedMin = 1.2f;
        cfg->speedMax = 3.8f;
        cfg->liftSpeed = 1.2f;
        cfg->dropletScale = 1.05f;
        cfg->gravity = 7.8f;
        cfg->drag = 0.95f;
        cfg->bounce = 0.15f;
        cfg->windInfluence = 0.72f;
        cfg->includeMist = true;
        cfg->includeFoam = true;
        cfg->includeStreaks = false;
        break;
    case VFX_WATER_DROPLETS_VORTEX_SWIRL:
        cfg->emissionShape = (int)LIQUID_EMIT_VORTEX_SWIRL;
        cfg->planeNormal = (Vector3){0.0f, 1.0f, 0.0f};
        cfg->spreadDeg = 36.0f;
        cfg->emitRadius = 0.95f;
        cfg->continuous = true;
        cfg->duration = 2.20f;
        cfg->emitRate = 340.0f;
        cfg->beadCount = 120;
        cfg->speedMin = 2.6f;
        cfg->speedMax = 6.2f;
        cfg->liftSpeed = 1.4f;
        cfg->dropletScale = 0.92f;
        cfg->gravity = 6.4f;
        cfg->drag = 0.55f;
        cfg->bounce = 0.0f;
        cfg->windInfluence = 0.25f;
        cfg->includeStreaks = true;
        break;
    case VFX_WATER_DROPLETS_RAIN_CURTAIN:
        cfg->emissionShape = (int)LIQUID_EMIT_LINE_CURTAIN;
        cfg->direction = (Vector3){0.12f, -1.0f, 0.05f};
        cfg->planeNormal = (Vector3){0.0f, 1.0f, 0.0f};
        cfg->spreadDeg = 8.0f;
        cfg->emitRadius = 1.6f;
        cfg->lineLength = 4.2f;
        cfg->continuous = true;
        cfg->duration = 2.60f;
        cfg->emitRate = 380.0f;
        cfg->beadCount = 110;
        cfg->speedMin = 5.5f;
        cfg->speedMax = 8.8f;
        cfg->liftSpeed = 0.0f;
        cfg->dropletScale = 0.85f;
        cfg->gravity = 9.81f;
        cfg->drag = 0.25f;
        cfg->bounce = 0.36f;
        cfg->windInfluence = 0.58f;
        cfg->includeMist = false;
        cfg->includeFoam = false;
        cfg->includeStreaks = true;
        break;
    case VFX_WATER_DROPLETS_RICOCHET:
        cfg->emissionShape = (int)LIQUID_EMIT_DISC_RING;
        cfg->direction = (Vector3){0.0f, 1.0f, 0.0f};
        cfg->planeNormal = (Vector3){-0.82f, 0.57f, 0.0f};
        cfg->spreadDeg = 46.0f;
        cfg->emitRadius = 0.22f;
        cfg->continuous = false;
        cfg->duration = 1.25f;
        cfg->beadCount = 340;
        cfg->speedMin = 2.2f;
        cfg->speedMax = 7.2f;
        cfg->liftSpeed = 1.8f;
        cfg->dropletScale = 0.98f;
        cfg->gravity = 10.6f;
        cfg->bounce = 0.32f;
        cfg->includeStreaks = true;
        break;
    case VFX_WATER_DROPLETS_RADIAL_BURST:
    default:
        break;
    }
    s_lastWaterDropletsPreset = preset;
}

VFX_WaterDropletsConfig *VFX_WaterDroplets_GetLiveConfig(void)
{
    if (!s_wdDropInit) {
        s_liveWaterDropletsConfig = VFX_WaterDroplets_DefaultConfig();
        s_wdDropInit = true;
        const char *envP = getenv("WUXING_WATER_DROPLETS_PRESET");
        if (envP && envP[0] != '\0') {
            int p = atoi(envP);
            if (p >= 0 && p < VFX_WATER_DROPLETS_PRESET_COUNT) {
                VFX_WaterDroplets_ApplyPreset(&s_liveWaterDropletsConfig, (VFX_WaterDropletsPreset)p);
            }
        }
    }
    return &s_liveWaterDropletsConfig;
}

int VFX_WaterDroplets_GetParams(VFX_WaterDropletsConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;

    if (n < max) out[n++] = (VFX_ParamDef){ "Preset", "Droplets", VFX_PARAM_ENUM, &cfg->preset, 0, VFX_WATER_DROPLETS_PRESET_COUNT - 1, 0, 0, 0, s_waterDropletsPresetNames, VFX_WATER_DROPLETS_PRESET_COUNT };
    if (n < max) out[n++] = (VFX_ParamDef){ "Emit Shape", "Droplets", VFX_PARAM_ENUM, &cfg->emissionShape, 0, 5, 0, 0, 0, s_waterDropletsShapeNames, 6 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Continuous", "Timing", VFX_PARAM_BOOL, &cfg->continuous, 0, 1, 0, 0, 0, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Duration s", "Timing", VFX_PARAM_FLOAT, &cfg->duration, 0, 0, 0.35f, 5.0f, 0.1f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Bead Count", "Emission", VFX_PARAM_INT, &cfg->beadCount, 24, 900, 0, 0, 0, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Emit Rate /s", "Emission", VFX_PARAM_FLOAT, &cfg->emitRate, 0, 0, 30.0f, 700.0f, 20.0f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Emit Radius m", "Orientation", VFX_PARAM_FLOAT, &cfg->emitRadius, 0, 0, 0.05f, 3.5f, 0.05f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Roll Angle deg", "Orientation", VFX_PARAM_FLOAT, &cfg->rollDeg, 0, 0, -180.0f, 180.0f, 5.0f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Arc Span deg", "Orientation", VFX_PARAM_FLOAT, &cfg->arcSpanDeg, 0, 0, 20.0f, 360.0f, 10.0f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Spread deg", "Orientation", VFX_PARAM_FLOAT, &cfg->spreadDeg, 0, 0, 4.0f, 90.0f, 2.5f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Speed Max m/s", "Physics", VFX_PARAM_FLOAT, &cfg->speedMax, 0, 0, 1.0f, 18.0f, 0.5f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Droplet Scale", "Physics", VFX_PARAM_FLOAT, &cfg->dropletScale, 0, 0, 0.4f, 2.2f, 0.08f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Gravity m/s2", "Physics", VFX_PARAM_FLOAT, &cfg->gravity, 0, 0, 0.0f, 20.0f, 0.5f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Ground Bounce", "Physics", VFX_PARAM_FLOAT, &cfg->bounce, 0, 0, 0.0f, 0.65f, 0.05f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Wind Drift", "Physics", VFX_PARAM_FLOAT, &cfg->windInfluence, 0, 0, 0.0f, 1.0f, 0.05f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Spray Mist", "Layers", VFX_PARAM_BOOL, &cfg->includeMist, 0, 1, 0, 0, 0, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Foam Flecks", "Layers", VFX_PARAM_BOOL, &cfg->includeFoam, 0, 1, 0, 0, 0, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Motion Streaks", "Layers", VFX_PARAM_BOOL, &cfg->includeStreaks, 0, 1, 0, 0, 0, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Water Ripples", "Layers", VFX_PARAM_BOOL, &cfg->rippleOnWater, 0, 1, 0, 0, 0, NULL, 0 };

    return n;
}

static void WD_BuildEmitParams(const VC_WaterDropletsInstance *inst, int count, LiquidDropletEmitParams *out)
{
    const VFX_WaterDropletsConfig *c = &inst->config;
    memset(out, 0, sizeof(*out));
    out->shape = (LiquidDropletEmitShape)Clamp((float)c->emissionShape, 0.0f, 5.0f);
    out->origin = c->position;
    if (c->preset == VFX_WATER_DROPLETS_RAIN_CURTAIN) {
        out->origin.y += 3.2f;
    }
    out->direction = inst->dirNorm;
    out->planeNormal = inst->normalNorm;
    out->rollRad = c->rollDeg * DEG2RAD;
    out->arcSpanRad = Clamp(c->arcSpanDeg, 15.0f, 360.0f) * DEG2RAD;
    out->spreadRad = Clamp(c->spreadDeg, 2.0f, 90.0f) * DEG2RAD;
    out->emitRadius = fmaxf(0.02f, c->emitRadius);
    out->lineLength = fmaxf(0.2f, c->lineLength);
    out->count = count;
    out->speedMin = fmaxf(0.2f, c->speedMin);
    out->speedMax = fmaxf(out->speedMin, c->speedMax);
    out->liftSpeed = c->liftSpeed;
    out->sizeScale = (c->dropletScale > 0.05f) ? c->dropletScale : 1.0f;
    out->lifetimeMin = 0.40f;
    out->lifetimeMax = fmaxf(0.55f, fminf(1.65f, c->duration * 0.85f));
    out->gravity = fmaxf(0.0f, c->gravity);
    out->drag = fmaxf(0.0f, c->drag);
    out->bounce = Clamp(c->bounce, 0.0f, 0.65f);
    out->windInfluence = Clamp(c->windInfluence, 0.0f, 1.0f);
    out->includeMist = c->includeMist;
    out->includeFoam = c->includeFoam;
    out->includeStreaks = c->includeStreaks;
    out->rippleOnWater = c->rippleOnWater;
}

int VFX_ComposeWaterDropletsEx(Vector3 position, Vector3 direction, Vector3 planeNormal,
                               const VFX_WaterDropletsConfig *cfg)
{
    if (!s_wdDropInit) VFX_WaterDroplets_GetLiveConfig();

    VC_WaterDropletsInstance *inst = NULL;
    for (int i = 0; i < VC_WATER_DROPLETS_MAX_INSTANCES; i++) {
        if (!s_wdDropInstances[i].active) {
            inst = &s_wdDropInstances[i];
            break;
        }
    }
    if (!inst) inst = &s_wdDropInstances[0];

    memset(inst, 0, sizeof(*inst));
    inst->active = true;
    inst->id = s_wdDropNextId++;
    if (s_wdDropNextId <= 0) s_wdDropNextId = 1;

    inst->config = cfg ? *cfg : *VFX_WaterDroplets_GetLiveConfig();
    if (inst->config.duration <= 0.1f) inst->config.duration = 1.2f;
    if (inst->config.dropletScale <= 0.05f) inst->config.dropletScale = 1.0f;

    inst->config.position = position;
    inst->dirNorm = (Vector3LengthSqr(direction) > 1e-4f)
                        ? WD_SafeNorm(direction, (Vector3){1.0f, 0.2f, 0.0f})
                        : WD_SafeNorm(inst->config.direction, (Vector3){1.0f, 0.2f, 0.0f});
    inst->normalNorm = (Vector3LengthSqr(planeNormal) > 1e-4f)
                           ? WD_SafeNorm(planeNormal, (Vector3){0.0f, 1.0f, 0.0f})
                           : WD_SafeNorm(inst->config.planeNormal, (Vector3){0.0f, 1.0f, 0.0f});
    inst->config.direction = inst->dirNorm;
    inst->config.planeNormal = inst->normalNorm;

    if (inst->config.rippleOnWater) {
        float wy = 0.0f, wd = 0.0f;
        if (MapManager_GetWaterInfoAt(position.x, position.z, &wy, &wd) && wd > 0.01f &&
            fabsf(position.y - wy) < 1.2f) {
            MapManager_AddWaterImpulse((Vector3){position.x, wy, position.z},
                                       fmaxf(0.18f, inst->config.emitRadius * 0.65f), 0.0f,
                                       -1.15f, -0.042f, 0.55f, 0.0f);
        }
    }

    return inst->id;
}

int VFX_ComposeWaterDroplets(const VFX_WaterDropletsConfig *cfg)
{
    const VFX_WaterDropletsConfig *c = cfg ? cfg : VFX_WaterDroplets_GetLiveConfig();
    return VFX_ComposeWaterDropletsEx(c->position, c->direction, c->planeNormal, c);
}

void VFX_KillWaterDroplets(int handle)
{
    for (int i = 0; i < VC_WATER_DROPLETS_MAX_INSTANCES; i++) {
        if (s_wdDropInstances[i].active && s_wdDropInstances[i].id == handle) {
            s_wdDropInstances[i].active = false;
            break;
        }
    }
}

bool VFX_WaterDroplets_IsAnyActive(void)
{
    for (int i = 0; i < VC_WATER_DROPLETS_MAX_INSTANCES; i++) {
        if (s_wdDropInstances[i].active) return true;
    }
    return false;
}

void VC_WaterDroplets_Update(float dt)
{
    if (dt <= 0.0f) return;
    if (dt > 0.05f) dt = 0.05f;

    if (s_wdDropInit && s_liveWaterDropletsConfig.preset != s_lastWaterDropletsPreset) {
        VFX_WaterDroplets_ApplyPreset(&s_liveWaterDropletsConfig, s_liveWaterDropletsConfig.preset);
    }

    for (int i = 0; i < VC_WATER_DROPLETS_MAX_INSTANCES; i++) {
        VC_WaterDropletsInstance *inst = &s_wdDropInstances[i];
        if (!inst->active) continue;

        const VFX_WaterDropletsConfig *cfg = &inst->config;
        inst->age += dt;

        if (!inst->burstFired) {
            inst->burstFired = true;
            if (cfg->beadCount > 0) {
                LiquidDropletEmitParams p;
                WD_BuildEmitParams(inst, cfg->beadCount, &p);
                LiquidDroplets_SpawnOriented(&p);
            }
        }

        if (cfg->continuous && inst->age < cfg->duration * 0.78f && cfg->emitRate > 1.0f) {
            inst->emitAccum += cfg->emitRate * dt;
            int batch = (int)inst->emitAccum;
            if (batch >= 6) {
                inst->emitAccum -= (float)batch;
                if (batch > 96) batch = 96;
                LiquidDropletEmitParams p;
                WD_BuildEmitParams(inst, batch, &p);
                LiquidDroplets_SpawnOriented(&p);
            }
        }

        if (inst->age >= cfg->duration) {
            inst->active = false;
        }
    }
}

void VC_WaterDroplets_Draw3D(Camera3D cam)
{
    (void)cam;
    if (VFX_WaterDroplets_IsAnyActive() || LiquidDroplets_HasActive()) {
        SceneTargets_RequestSceneSnapshot();
    }
}

#endif // VC_WATER_DROPLETS_INL
