// ── WATER SPLASH & WAVE SLASH (THỦY HOA / THỦY TRẢM SÓNG NƯỚC) ────────────────
//
// Standalone, photorealistic, arbitrary-angle 3D sculpted water splash & liquid
// wave-slash VFX built on core/liquid/LiquidMesh Lagrangian ballistic sheets
// (screen-space Jacobian film thickness h=dV/dA, drifting material-coordinate
// rupture holes, Snell refraction, chromatic dispersion, Beer-Lambert absorption,
// GGX sunlit glints) paired with exact parent-sheet rim pinch-off droplets
// (16-frame micro-spray atlas + anti-symmetric daughter beads) and multi-pulse
// Mexican-hat map-water impulses.
//
// 6 general-purpose presets spanning all gameplay cases & 3D orientations:
//   0: Impact Crown      — 4-layer Worthington crown + delayed central rebound jet
//   1: Water Slash       — Twin opposing Lagrangian cutting curtains along straight/curved 3D path
//   2: Directional Surge — Forward-blasting asymmetric wake fans + leaping surge tongues
//   3: Wall Impact       — Arbitrary tilted/vertical surface splash sheets flaring along surfaceNormal
//   4: Geyser Eruption   — Sustained staggered rebound columns + pulsing collar crowns
//   5: Surface Plunge    — Compact entry crown + delayed slender rebound jet + multi-pulse wake
//
#ifndef VC_WATER_SPLASH_INL
#define VC_WATER_SPLASH_INL

#include "core/composition/visual_composer.h"
#include "core/composition/common/vc_params.h"
#include "core/liquid/liquid_mesh.h"
#include "core/liquid/liquid_droplets.h"
#include "core/map_manager.h"
#include "core/scene_targets.h"
#include "core/time_fx.h"
#include "environment/env_shadow.h"
#include "environment/wind/wind_system.h"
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

#define VC_WATER_SPLASH_MAX_INSTANCES 10
#define VC_WATER_SPLASH_MAX_SHEETS    6

typedef struct {
    bool active;
    int id;
    VFX_WaterSplashConfig config;
    float age;
    bool accentFired;
    bool secondRippleSent;
    bool airborneSlash;
    Vector3 basePos;
    Vector3 dirNorm;
    Vector3 normalNorm;
    unsigned int seed;
    LiquidMeshSheetDesc sheets[VC_WATER_SPLASH_MAX_SHEETS];
    int sheetCount;
    int sheetDropDensity[VC_WATER_SPLASH_MAX_SHEETS];
} VC_WaterSplashInstance;

static VC_WaterSplashInstance s_waterSplashInstances[VC_WATER_SPLASH_MAX_INSTANCES];
static int s_waterSplashNextId = 1;
static bool s_waterSplashInit = false;
static VFX_WaterSplashConfig s_liveWaterSplashConfig;
static VFX_WaterSplashPreset s_lastSplashPreset = VFX_WATER_SPLASH_IMPACT_CROWN;

static const char *const s_waterSplashPresetNames[VFX_WATER_SPLASH_PRESET_COUNT] = {
    "Impact Crown",
    "Water Slash",
    "Directional Surge",
    "Wall Impact",
    "Geyser Eruption",
    "Surface Plunge"
};

static inline float WS_Hash01(uint32_t i)
{
    uint32_t h = (i + 657u) * 0x2a7f149bu;
    h = (h ^ (h >> 13)) * 0x45d9f3bu;
    h = (h ^ (h >> 15)) * 0x7feb352du;
    return (float)(h ^ (h >> 16)) * (1.0f / 4294967296.0f);
}

static inline Vector3 WS_SafeNorm(Vector3 v, Vector3 fallback)
{
    float l2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (l2 > 1e-8f) {
        float inv = 1.0f / sqrtf(l2);
        return (Vector3){v.x * inv, v.y * inv, v.z * inv};
    }
    return fallback;
}

static void WS_BuildFrame(Vector3 dir, Vector3 normal, float rollRad,
                          Vector3 *outFwd, Vector3 *outRight, Vector3 *outNormal)
{
    Vector3 n = WS_SafeNorm(normal, (Vector3){0.0f, 1.0f, 0.0f});
    Vector3 f = WS_SafeNorm(dir, (Vector3){1.0f, 0.0f, 0.0f});
    Vector3 fProj = Vector3Subtract(f, Vector3Scale(n, Vector3DotProduct(f, n)));
    if (Vector3LengthSqr(fProj) < 1e-5f) {
        Vector3 alt = (fabsf(n.y) < 0.90f) ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){1.0f, 0.0f, 0.0f};
        fProj = Vector3Subtract(alt, Vector3Scale(n, Vector3DotProduct(alt, n)));
    }
    f = WS_SafeNorm(fProj, (Vector3){1.0f, 0.0f, 0.0f});
    Vector3 r = WS_SafeNorm(Vector3CrossProduct(n, f), (Vector3){0.0f, 0.0f, 1.0f});
    if (fabsf(rollRad) > 1e-4f) {
        float cr = cosf(rollRad), sr = sinf(rollRad);
        Vector3 rNew = Vector3Add(Vector3Scale(r, cr), Vector3Scale(n, sr));
        Vector3 nNew = Vector3Subtract(Vector3Scale(n, cr), Vector3Scale(r, sr));
        r = WS_SafeNorm(rNew, r);
        n = WS_SafeNorm(nNew, n);
    }
    *outFwd = f;
    *outRight = r;
    *outNormal = n;
}

typedef struct {
    Vector3 center;
    Vector3 fwd, right, normal;
    float radius;
    float arcSpan;
    float sweepProg;
    float width;
    float phase;
    float time;
} WS_SlashFilamentCtx;

static LiquidMeshTubeSample WS_EvalSlashFilament(float u, void *userData)
{
    const WS_SlashFilamentCtx *c = (const WS_SlashFilamentCtx *)userData;
    float headT = powf(Clamp(c->sweepProg, 0.0f, 1.0f), 0.68f);
    float tailT = Clamp((c->sweepProg - 0.16f) / 0.84f, 0.0f, 1.0f);
    float arcT = Lerp(tailT, headT, u);
    float ang = (arcT - 0.5f) * c->arcSpan;
    float ca = cosf(ang), sa = sinf(ang);
    Vector3 radDir = Vector3Add(Vector3Scale(c->fwd, ca), Vector3Scale(c->right, sa));

    float peel = 1.0f + (1.0f - u) * 0.24f;
    float r = c->radius * (0.92f + 0.26f * c->sweepProg) * peel
            + 0.07f * sinf(u * 12.0f - c->time * 14.0f + c->phase);
    float lift = sinf(u * PI * 2.0f + c->phase) * 0.10f + (1.0f - u) * 0.14f;
    Vector3 p = Vector3Add(c->center, Vector3Add(Vector3Scale(radDir, r), Vector3Scale(c->normal, lift)));
    float taper = powf(fmaxf(0.0f, sinf(u * PI)), 0.65f);
    float w = fmaxf(c->width * taper, 0.004f);
    return (LiquidMeshTubeSample){
        .pos = p,
        .radiusX = w,
        .radiusY = w * 0.65f,
        .foam = Clamp(0.14f + 0.26f * (1.0f - u), 0.0f, 0.52f),
        .bank = 0.0f
    };
}

const char *VFX_WaterSplashPreset_Name(VFX_WaterSplashPreset preset)
{
    if ((int)preset < 0 || preset >= VFX_WATER_SPLASH_PRESET_COUNT) return "Unknown";
    return s_waterSplashPresetNames[preset];
}

VFX_WaterSplashConfig VFX_WaterSplash_DefaultConfig(void)
{
    VFX_WaterSplashConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.preset = VFX_WATER_SPLASH_IMPACT_CROWN;
    cfg.position = (Vector3){6.0f, 0.0f, 4.4f};
    cfg.direction = (Vector3){1.0f, 0.0f, 0.0f};
    cfg.surfaceNormal = (Vector3){0.0f, 1.0f, 0.0f};
    cfg.rollDeg = 0.0f;
    cfg.arcSpanDeg = 360.0f;
    cfg.radius = 1.25f;
    cfg.intensity = 1.05f;
    cfg.duration = 1.35f;
    cfg.dropletCount = 120;
    cfg.jetCount = 6;
    cfg.dropletScale = 0.92f;
    cfg.crownHeight = 1.05f;
    cfg.sheetThickness = 0.16f;
    cfg.crownLayers = 2;
    cfg.includeMist = true;
    cfg.includeCrown = true;
    cfg.includeSlashWave = false;
    cfg.accentDroplets = true;
    cfg.rippleOnWater = true;
    cfg.deepColor = (Color){16, 46, 58, 255};
    cfg.shallowColor = (Color){92, 148, 162, 255};
    cfg.foamColor = (Color){232, 238, 242, 255};
    return cfg;
}

void VFX_WaterSplash_ApplyPreset(VFX_WaterSplashConfig *cfg, VFX_WaterSplashPreset preset)
{
    if (!cfg) return;
    Vector3 keepPos = cfg->position;
    Vector3 keepDir = cfg->direction;
    Vector3 keepNrm = cfg->surfaceNormal;
    *cfg = VFX_WaterSplash_DefaultConfig();
    if (Vector3LengthSqr(keepPos) > 1e-4f) cfg->position = keepPos;
    if (Vector3LengthSqr(keepDir) > 1e-4f) cfg->direction = keepDir;
    if (Vector3LengthSqr(keepNrm) > 1e-4f) cfg->surfaceNormal = keepNrm;
    cfg->preset = preset;

    switch (preset) {
    case VFX_WATER_SPLASH_ARC_SLASH:
        cfg->surfaceNormal = (Vector3){0.0f, 1.0f, 0.0f};
        cfg->rollDeg = 0.0f;
        cfg->arcSpanDeg = 190.0f;
        cfg->radius = 2.05f;
        cfg->intensity = 1.10f;
        cfg->duration = 1.35f;
        cfg->jetCount = 0;
        cfg->crownHeight = 1.05f;
        cfg->sheetThickness = 0.22f;
        cfg->crownLayers = 2;
        cfg->includeCrown = true;
        cfg->includeSlashWave = true;
        cfg->accentDroplets = true;
        cfg->dropletCount = 135;
        break;
    case VFX_WATER_SPLASH_DIRECTIONAL_SURGE:
        cfg->surfaceNormal = (Vector3){0.0f, 1.0f, 0.0f};
        cfg->rollDeg = 0.0f;
        cfg->arcSpanDeg = 145.0f;
        cfg->radius = 1.35f;
        cfg->intensity = 1.12f;
        cfg->duration = 1.30f;
        cfg->jetCount = 6;
        cfg->crownHeight = 1.15f;
        cfg->sheetThickness = 0.18f;
        cfg->crownLayers = 2;
        cfg->includeCrown = true;
        cfg->includeSlashWave = false;
        cfg->accentDroplets = true;
        cfg->dropletCount = 110;
        break;
    case VFX_WATER_SPLASH_WALL_IMPACT:
        cfg->surfaceNormal = (Vector3){-0.86f, 0.51f, 0.0f};
        cfg->rollDeg = 0.0f;
        cfg->arcSpanDeg = 360.0f;
        cfg->radius = 1.10f;
        cfg->intensity = 1.02f;
        cfg->duration = 1.28f;
        cfg->jetCount = 4;
        cfg->crownHeight = 0.96f;
        cfg->crownLayers = 2;
        cfg->includeCrown = true;
        cfg->includeSlashWave = false;
        cfg->accentDroplets = true;
        cfg->dropletCount = 95;
        break;
    case VFX_WATER_SPLASH_GEYSER:
        cfg->surfaceNormal = (Vector3){0.0f, 1.0f, 0.0f};
        cfg->arcSpanDeg = 360.0f;
        cfg->radius = 0.85f;
        cfg->intensity = 1.18f;
        cfg->duration = 2.15f;
        cfg->jetCount = 8;
        cfg->crownHeight = 1.25f;
        cfg->crownLayers = 2;
        cfg->includeCrown = true;
        cfg->includeSlashWave = false;
        cfg->accentDroplets = true;
        cfg->dropletCount = 140;
        break;
    case VFX_WATER_SPLASH_PLUNGE:
        cfg->surfaceNormal = (Vector3){0.0f, 1.0f, 0.0f};
        cfg->arcSpanDeg = 360.0f;
        cfg->radius = 0.68f;
        cfg->intensity = 0.85f;
        cfg->duration = 1.08f;
        cfg->jetCount = 0;
        cfg->crownHeight = 0.82f;
        cfg->crownLayers = 1;
        cfg->includeCrown = true;
        cfg->includeSlashWave = false;
        cfg->accentDroplets = true;
        cfg->dropletCount = 64;
        break;
    case VFX_WATER_SPLASH_IMPACT_CROWN:
    default:
        break;
    }
    s_lastSplashPreset = preset;
}

VFX_WaterSplashConfig *VFX_WaterSplash_GetLiveConfig(void)
{
    if (!s_waterSplashInit) {
        s_liveWaterSplashConfig = VFX_WaterSplash_DefaultConfig();
        s_waterSplashInit = true;
        const char *envP = getenv("WUXING_WATER_SPLASH_PRESET");
        if (envP && envP[0] != '\0') {
            int p = atoi(envP);
            if (p >= 0 && p < VFX_WATER_SPLASH_PRESET_COUNT) {
                VFX_WaterSplash_ApplyPreset(&s_liveWaterSplashConfig, (VFX_WaterSplashPreset)p);
            }
        }
    }
    return &s_liveWaterSplashConfig;
}

int VFX_WaterSplash_GetParams(VFX_WaterSplashConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;

    if (n < max) out[n++] = (VFX_ParamDef){ "Preset", "Splash", VFX_PARAM_ENUM, &cfg->preset, 0, VFX_WATER_SPLASH_PRESET_COUNT - 1, 0, 0, 0, s_waterSplashPresetNames, VFX_WATER_SPLASH_PRESET_COUNT };
    if (n < max) out[n++] = (VFX_ParamDef){ "Radius m", "Shape", VFX_PARAM_FLOAT, &cfg->radius, 0, 0, 0.25f, 3.5f, 0.1f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Intensity", "Shape", VFX_PARAM_FLOAT, &cfg->intensity, 0, 0, 0.35f, 2.2f, 0.05f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Crown Height m", "Shape", VFX_PARAM_FLOAT, &cfg->crownHeight, 0, 0, 0.2f, 2.6f, 0.1f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Wave Thick m", "Shape", VFX_PARAM_FLOAT, &cfg->sheetThickness, 0, 0, 0.05f, 0.55f, 0.02f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Roll Angle deg", "Orientation", VFX_PARAM_FLOAT, &cfg->rollDeg, 0, 0, -180.0f, 180.0f, 5.0f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Arc Span deg", "Orientation", VFX_PARAM_FLOAT, &cfg->arcSpanDeg, 0, 0, 35.0f, 360.0f, 10.0f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Duration s", "Timing", VFX_PARAM_FLOAT, &cfg->duration, 0, 0, 0.4f, 4.0f, 0.1f, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Jet Count", "Liquids", VFX_PARAM_INT, &cfg->jetCount, 0, 36, 0, 0, 0, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Crown Layers", "Liquids", VFX_PARAM_INT, &cfg->crownLayers, 1, 2, 0, 0, 0, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Splash Crown", "Layers", VFX_PARAM_BOOL, &cfg->includeCrown, 0, 1, 0, 0, 0, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "3D Slash Wave", "Layers", VFX_PARAM_BOOL, &cfg->includeSlashWave, 0, 1, 0, 0, 0, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Accent Spray", "Layers", VFX_PARAM_BOOL, &cfg->accentDroplets, 0, 1, 0, 0, 0, NULL, 0 };
    if (n < max) out[n++] = (VFX_ParamDef){ "Water Ripples", "Layers", VFX_PARAM_BOOL, &cfg->rippleOnWater, 0, 1, 0, 0, 0, NULL, 0 };

    return n;
}

static void WS_PushSheet(VC_WaterSplashInstance *inst, LiquidMeshSheetMode mode,
                         Vector3 origin, Vector3 forward, Vector3 surfaceNormal, float rollRad,
                         float radiusOrLen, float spreadSpeed, float upSpeed,
                         float arcSpanRad, float driftOrDur, float bornTime,
                         int dropDensity, int seedOffset)
{
    if (!inst || inst->sheetCount >= VC_WATER_SPLASH_MAX_SHEETS) return;
    int idx = inst->sheetCount++;
    inst->sheets[idx] = (LiquidMeshSheetDesc){
        .mode = mode,
        .origin = origin,
        .forward = forward,
        .surfaceNormal = surfaceNormal,
        .rollRad = rollRad,
        .radiusOrLen = radiusOrLen,
        .spreadSpeed = spreadSpeed,
        .upSpeed = upSpeed,
        .arcSpanRad = arcSpanRad,
        .driftOrDur = driftOrDur,
        .gravity = 9.81f,
        .bornTime = bornTime,
        .profileRow = (int)((inst->seed + (unsigned int)(seedOffset * 13)) & 63u)
    };
    inst->sheetDropDensity[idx] = dropDensity;
}

static Vector3 WS_RotateInPlane(Vector3 fwd, Vector3 right, float angleRad)
{
    return Vector3Add(Vector3Scale(fwd, cosf(angleRad)), Vector3Scale(right, sinf(angleRad)));
}

int VFX_ComposeWaterSplashOriented(Vector3 position, Vector3 direction, Vector3 surfaceNormal,
                                   const VFX_WaterSplashConfig *cfg)
{
    if (!s_waterSplashInit) VFX_WaterSplash_GetLiveConfig();

    VC_WaterSplashInstance *inst = NULL;
    for (int i = 0; i < VC_WATER_SPLASH_MAX_INSTANCES; i++) {
        if (!s_waterSplashInstances[i].active) {
            inst = &s_waterSplashInstances[i];
            break;
        }
    }
    if (!inst) inst = &s_waterSplashInstances[0];

    memset(inst, 0, sizeof(*inst));
    inst->active = true;
    inst->id = s_waterSplashNextId++;
    if (s_waterSplashNextId <= 0) s_waterSplashNextId = 1;

    inst->config = cfg ? *cfg : *VFX_WaterSplash_GetLiveConfig();
    if (inst->config.duration <= 0.1f) inst->config.duration = 1.35f;
    if (inst->config.intensity <= 0.05f) inst->config.intensity = 1.0f;
    if (inst->config.radius <= 0.05f) inst->config.radius = 1.0f;
    if (inst->config.sheetThickness <= 0.01f) inst->config.sheetThickness = 0.18f;
    if (inst->config.crownLayers < 1) inst->config.crownLayers = 1;

    float groundY = MapManager_GetGroundHeightAt(position.x, position.z);
    float waterY = groundY;
    float waterDepth = 0.0f;
    bool onWater = MapManager_GetWaterInfoAt(position.x, position.z, &waterY, &waterDepth) && waterDepth > 0.01f;
    float surfY = (onWater && waterY > groundY) ? waterY : groundY;

    /* Preserve explicit airborne position for slashes/walls; anchor surface slashes cleanly onto pond/ground. */
    if (inst->config.preset == VFX_WATER_SPLASH_WALL_IMPACT) {
        if (position.y < surfY + 0.15f) position.y = surfY + 0.90f;
        inst->basePos = position;
    } else if (inst->config.preset == VFX_WATER_SPLASH_ARC_SLASH) {
        if (position.y > surfY + 0.35f) {
            inst->airborneSlash = true;
            inst->basePos = position;
        } else {
            inst->airborneSlash = false;
            position.y = surfY;
            inst->basePos = (Vector3){position.x, surfY, position.z};
        }
    } else {
        if (position.y < surfY) position.y = surfY;
        inst->basePos = (Vector3){position.x, surfY, position.z};
    }
    inst->config.position = position;

    inst->dirNorm = (Vector3LengthSqr(direction) > 1e-4f)
                        ? WS_SafeNorm(direction, (Vector3){1.0f, 0.0f, 0.0f})
                        : WS_SafeNorm(inst->config.direction, (Vector3){1.0f, 0.0f, 0.0f});
    inst->normalNorm = (Vector3LengthSqr(surfaceNormal) > 1e-4f)
                           ? WS_SafeNorm(surfaceNormal, (Vector3){0.0f, 1.0f, 0.0f})
                           : WS_SafeNorm(inst->config.surfaceNormal, (Vector3){0.0f, 1.0f, 0.0f});
    inst->config.direction = inst->dirNorm;
    inst->config.surfaceNormal = inst->normalNorm;
    inst->seed = (unsigned int)(inst->id * 7919 + (int)(position.x * 13.0f) * 31 + (int)(position.z * 17.0f) * 17);

    /* Build deterministic Thuy-Anh Lagrangian ballistic water sheets for this preset */
    Vector3 fwd, right, normal;
    float rollRad = inst->config.rollDeg * DEG2RAD;
    WS_BuildFrame(inst->dirNorm, inst->normalNorm, rollRad, &fwd, &right, &normal);

    const float k = sqrtf(Clamp(inst->config.intensity, 0.25f, 2.2f));
    const float radGain = Clamp(inst->config.radius / 1.25f, 0.35f, 2.6f);
    const float upGain = sqrtf(Clamp(inst->config.crownHeight / 1.05f, 0.25f, 2.5f)) * k;
    const float arcSpanRad = Clamp(inst->config.arcSpanDeg, 35.0f, 360.0f) * DEG2RAD;

    switch (inst->config.preset) {
    case VFX_WATER_SPLASH_ARC_SLASH: {
        /* Exact Thuy-Anh twin opposing cutting curtains (SLASH_LEFT + SLASH_RIGHT) */
        float cutLen = Clamp(inst->config.radius * 1.80f, 0.65f, 6.2f);
        float sweepDur = Clamp(inst->config.duration * 0.24f, 0.14f, 0.60f);
        float cutK = sqrtf(Clamp(inst->config.intensity, 0.20f, 1.90f) *
                           Clamp((cutLen / sweepDur) / 13.8f, 0.55f, 1.32f));
        float motion = 2.31f * cutK * 1.145f * (2.0f * 4.58f * cutK * 0.992f / 9.81f);
        float limit = fminf(1.55f, 0.84f * cutLen / (motion + 0.026f));
        float rawTurn = Clamp((inst->config.arcSpanDeg - 35.0f) * (1.15f / 260.0f), 0.0f, 1.45f);
        float turn = Clamp(rawTurn, -limit, limit);
        if (fabsf(turn) < 0.002f) turn = 0.0f;

        /* Position cut start so inst->basePos is the exact midpoint of the straight/curved cut */
        float halfQ = 0.25f * turn;
        float q2 = halfQ * halfQ;
        float sinc = 1.0f + q2 * (-1.0f / 6.0f + q2 * (1.0f / 120.0f - q2 / 5040.0f));
        float mid = -0.25f * turn;
        Vector3 midOff = Vector3Add(Vector3Scale(fwd, cosf(mid) * (cutLen * 0.5f * sinc)),
                                    Vector3Scale(right, sinf(mid) * (cutLen * 0.5f * sinc)));
        Vector3 startPos = Vector3Subtract(inst->basePos, midOff);

        int density = Clamp((int)(22.0f * cutLen + 14.0f), 28, 96);
        WS_PushSheet(inst, LIQUID_SHEET_SLASH_LEFT, startPos, fwd, normal, 0.0f,
                     cutLen, 2.04f * cutK, 4.62f * upGain, turn, sweepDur, 0.0f, density, 1);
        WS_PushSheet(inst, LIQUID_SHEET_SLASH_RIGHT, startPos, fwd, normal, 0.0f,
                     cutLen, 2.31f * cutK, 3.12f * upGain, turn, sweepDur, 0.0f, density, 2);

        if (inst->config.rippleOnWater) {
            MapManager_AddWaterSlashWake(startPos, fwd, cutLen, turn, sweepDur, inst->config.intensity);
        }
        break;
    }
    case VFX_WATER_SPLASH_DIRECTIONAL_SURGE: {
        float fanSpan = fminf(arcSpanRad, 2.95f);
        WS_PushSheet(inst, LIQUID_SHEET_WAKE_FAN, inst->basePos, fwd, normal, 0.0f,
                     0.30f * radGain, 3.45f * radGain * k, 4.35f * upGain, fanSpan, 0.65f * k, 0.0f, 52, 1);
        WS_PushSheet(inst, LIQUID_SHEET_WAKE_FAN, inst->basePos, WS_RotateInPlane(fwd, right, 0.14f), normal, 0.0f,
                     0.20f * radGain, 2.35f * radGain * k, 4.85f * upGain, fanSpan * 0.78f, 0.45f * k, 0.048f, 36, 2);
        if (inst->config.rippleOnWater) {
            MapManager_AddWaterImpact(inst->basePos, 0.36f * radGain, inst->config.intensity);
        }
        break;
    }
    case VFX_WATER_SPLASH_WALL_IMPACT: {
        WS_PushSheet(inst, LIQUID_SHEET_RADIAL_CROWN, inst->basePos, fwd, normal, 0.0f,
                     0.28f * radGain, 2.15f * radGain * k, 4.25f * upGain, 2.0f * PI, 0.0f, 0.0f, 48, 1);
        WS_PushSheet(inst, LIQUID_SHEET_OUTER_SPLASH, inst->basePos, WS_RotateInPlane(fwd, right, 0.58f), normal, 0.0f,
                     0.34f * radGain, 3.25f * radGain * k, 2.65f * upGain, 2.0f * PI, 0.0f, 0.024f, 38, 2);
        WS_PushSheet(inst, LIQUID_SHEET_REBOUND_JET, inst->basePos, WS_RotateInPlane(fwd, right, 0.32f), normal, 0.0f,
                     0.12f * radGain, 0.62f * radGain * k, 4.40f * upGain, 2.0f * PI, 0.0f, 0.135f, 20, 3);
        break;
    }
    case VFX_WATER_SPLASH_GEYSER: {
        WS_PushSheet(inst, LIQUID_SHEET_REBOUND_JET, inst->basePos, fwd, normal, 0.0f,
                     0.16f * radGain, 0.72f * radGain * k, 5.45f * upGain, 2.0f * PI, 0.0f, 0.00f, 34, 1);
        WS_PushSheet(inst, LIQUID_SHEET_RADIAL_CROWN, inst->basePos, WS_RotateInPlane(fwd, right, 0.40f), normal, 0.0f,
                     0.32f * radGain, 1.95f * radGain * k, 3.85f * upGain, 2.0f * PI, 0.0f, 0.03f, 40, 2);
        WS_PushSheet(inst, LIQUID_SHEET_REBOUND_JET, inst->basePos, WS_RotateInPlane(fwd, right, 1.10f), normal, 0.0f,
                     0.14f * radGain, 0.85f * radGain * k, 5.75f * upGain, 2.0f * PI, 0.0f, 0.36f, 32, 3);
        WS_PushSheet(inst, LIQUID_SHEET_RADIAL_CROWN, inst->basePos, WS_RotateInPlane(fwd, right, 2.20f), normal, 0.0f,
                     0.28f * radGain, 2.15f * radGain * k, 3.65f * upGain, 2.0f * PI, 0.0f, 0.44f, 34, 4);
        WS_PushSheet(inst, LIQUID_SHEET_REBOUND_JET, inst->basePos, WS_RotateInPlane(fwd, right, 3.10f), normal, 0.0f,
                     0.15f * radGain, 0.78f * radGain * k, 5.20f * upGain, 2.0f * PI, 0.0f, 0.74f, 28, 5);
        if (inst->config.rippleOnWater) {
            MapManager_AddWaterImpact(inst->basePos, 0.36f * radGain, inst->config.intensity);
        }
        break;
    }
    case VFX_WATER_SPLASH_PLUNGE: {
        /* Thuy-Anh compact entry splash (step) */
        WS_PushSheet(inst, LIQUID_SHEET_RADIAL_CROWN, inst->basePos, fwd, normal, 0.0f,
                     0.18f * radGain, 1.92f * radGain * k, 4.15f * upGain, 2.0f * PI, 0.14f, 0.00f, 26, 1);
        WS_PushSheet(inst, LIQUID_SHEET_REBOUND_JET, inst->basePos, WS_RotateInPlane(fwd, right, 0.35f), normal, 0.0f,
                     0.08f * radGain, 0.54f * radGain * k, 4.35f * upGain, 2.0f * PI, 0.06f, 0.14f, 12, 2);
        if (inst->config.rippleOnWater) {
            MapManager_AddWaterImpact(inst->basePos, 0.24f * radGain, inst->config.intensity * 0.85f);
        }
        break;
    }
    case VFX_WATER_SPLASH_IMPACT_CROWN:
    default: {
        /* Exact Thuy-Anh 4-layer Worthington impact sequence + delayed central rebound jet */
        WS_PushSheet(inst, LIQUID_SHEET_RADIAL_CROWN, inst->basePos, fwd, normal, 0.0f,
                     0.34f * radGain, 2.08f * radGain * k, 4.68f * upGain, 2.0f * PI, 0.0f, 0.000f, 56, 1);
        WS_PushSheet(inst, LIQUID_SHEET_OUTER_SPLASH, inst->basePos, WS_RotateInPlane(fwd, right, 0.61f), normal, 0.0f,
                     0.40f * radGain, 3.35f * radGain * k, 2.95f * upGain, 2.0f * PI, 0.0f, 0.021f, 44, 2);
        if (inst->config.crownLayers >= 2) {
            WS_PushSheet(inst, LIQUID_SHEET_RADIAL_CROWN, inst->basePos, WS_RotateInPlane(fwd, right, 0.44f), normal, 0.0f,
                         0.25f * radGain, 1.45f * radGain * k, 4.22f * upGain, 2.0f * PI, 0.0f, 0.041f, 28, 3);
        }
        WS_PushSheet(inst, LIQUID_SHEET_REBOUND_JET, inst->basePos, WS_RotateInPlane(fwd, right, 0.33f), normal, 0.0f,
                     0.14f * radGain, 0.58f * radGain * k, 5.10f * upGain, 2.0f * PI, 0.0f, 0.145f * k, 22, 4);

        if (inst->config.rippleOnWater) {
            MapManager_AddWaterImpact(inst->basePos, 0.38f * radGain, inst->config.intensity);
        }
        break;
    }
    }

    Wind_SpawnRadialBlast(inst->basePos, inst->config.radius * 2.0f, 7.5f * inst->config.intensity, 0.22f);
    return inst->id;
}

int VFX_ComposeWaterSplashEx(Vector3 position, Vector3 direction, const VFX_WaterSplashConfig *cfg)
{
    Vector3 nrm = cfg ? cfg->surfaceNormal : (Vector3){0.0f, 1.0f, 0.0f};
    return VFX_ComposeWaterSplashOriented(position, direction, nrm, cfg);
}

int VFX_ComposeWaterSplash(const VFX_WaterSplashConfig *cfg)
{
    const VFX_WaterSplashConfig *c = cfg ? cfg : VFX_WaterSplash_GetLiveConfig();
    return VFX_ComposeWaterSplashOriented(c->position, c->direction, c->surfaceNormal, c);
}

void VFX_KillWaterSplash(int handle)
{
    for (int i = 0; i < VC_WATER_SPLASH_MAX_INSTANCES; i++) {
        if (s_waterSplashInstances[i].active && s_waterSplashInstances[i].id == handle) {
            s_waterSplashInstances[i].active = false;
            break;
        }
    }
}

bool VFX_WaterSplash_IsAnyActive(void)
{
    for (int i = 0; i < VC_WATER_SPLASH_MAX_INSTANCES; i++) {
        if (s_waterSplashInstances[i].active) return true;
    }
    return false;
}

void VC_WaterSplash_Update(float dt)
{
    if (dt <= 0.0f) return;
    if (dt > 0.05f) dt = 0.05f;

    if (s_waterSplashInit && s_liveWaterSplashConfig.preset != s_lastSplashPreset) {
        VFX_WaterSplash_ApplyPreset(&s_liveWaterSplashConfig, s_liveWaterSplashConfig.preset);
    }

    for (int i = 0; i < VC_WATER_SPLASH_MAX_INSTANCES; i++) {
        VC_WaterSplashInstance *inst = &s_waterSplashInstances[i];
        if (!inst->active) continue;

        const VFX_WaterSplashConfig *cfg = &inst->config;
        inst->age += dt;

        /* Soft contact shadow spot on map water under active splash/slash */
        float wy = 0.0f, wd = 0.0f;
        if (MapManager_GetWaterInfoAt(inst->basePos.x, inst->basePos.z, &wy, &wd) && wd > 0.01f) {
            float fade = 1.0f - Clamp(inst->age / fmaxf(cfg->duration, 0.2f), 0.0f, 1.0f);
            MapManager_SetWaterShadowSpot(3, inst->basePos, cfg->radius * 1.15f, 0.34f * fade);
        }

        /* Exact parent-sheet rim pinch-off droplets (Thuy-Anh _emit(): delayed to exact finger pinch-off) */
        if (!inst->accentFired && cfg->accentDroplets) {
            inst->accentFired = true;
            float amountScale = Clamp((float)(cfg->dropletCount > 0 ? cfg->dropletCount : 110) / 110.0f, 0.35f, 1.65f);
            for (int s = 0; s < inst->sheetCount; s++) {
                if (inst->sheetDropDensity[s] > 0) {
                    LiquidDroplets_SpawnFromSheet(&inst->sheets[s], inst->age,
                                                  inst->sheetDropDensity[s], amountScale,
                                                  cfg->includeMist, cfg->rippleOnWater);
                }
            }
        }

        if (!inst->secondRippleSent && cfg->rippleOnWater && inst->age >= 0.42f &&
            cfg->preset == VFX_WATER_SPLASH_GEYSER) {
            inst->secondRippleSent = true;
            MapManager_AddWaterImpact(inst->basePos, 0.32f * cfg->radius, cfg->intensity * 0.85f);
        }

        if (inst->age >= cfg->duration) {
            inst->active = false;
        }
    }
}

void VC_WaterSplash_Draw3D(Camera3D cam)
{
    (void)cam;
    if (VFX_WaterSplash_IsAnyActive()) {
        SceneTargets_RequestSceneSnapshot();
    }
}

void VC_WaterSplash_DrawRefraction(Camera3D cam)
{
    if (!VFX_WaterSplash_IsAnyActive()) return;
    float time = TimeFX_Elapsed();

    for (int i = 0; i < VC_WATER_SPLASH_MAX_INSTANCES; i++) {
        const VC_WaterSplashInstance *inst = &s_waterSplashInstances[i];
        if (!inst->active) continue;

        const VFX_WaterSplashConfig *cfg = &inst->config;
        float fade = 1.0f - Clamp((inst->age - cfg->duration * 0.68f) / fmaxf(cfg->duration * 0.32f, 0.08f), 0.0f, 1.0f);
        if (fade <= 0.01f) continue;

        if (!LiquidMesh_Begin(cam, time, cfg->deepColor, cfg->shallowColor, cfg->foamColor))
            continue;

        Vector3 fwd, right, normal;
        WS_BuildFrame(inst->dirNorm, inst->normalNorm, cfg->rollDeg * DEG2RAD, &fwd, &right, &normal);
        float arcSpanRad = Clamp(cfg->arcSpanDeg, 35.0f, 360.0f) * DEG2RAD;

        // 1. Primary Lagrangian ballistic water sheets (Thuy-Anh Jacobian thickness & rupture holes)
        if (cfg->includeCrown || cfg->preset == VFX_WATER_SPLASH_ARC_SLASH) {
            for (int s = 0; s < inst->sheetCount; s++) {
                const LiquidMeshSheetDesc *sd = &inst->sheets[s];
                if (inst->age < sd->bornTime) continue;
                int cols = (sd->mode == LIQUID_SHEET_WAKE_FAN) ? 40
                         : (sd->mode == LIQUID_SHEET_REBOUND_JET ? 48 : 88);
                int rows = (sd->mode == LIQUID_SHEET_WAKE_FAN) ? 8 : 11;
                LiquidMesh_DrawLagrangianSheet(sd, inst->age, cols, rows, fade);
            }
        }

        // 1b. Optional sculptural 3D blade core ONLY for airborne mid-air slashes (never obscures pond twin curtains)
        if (cfg->includeSlashWave && inst->airborneSlash) {
            float sweepDur = fmaxf(cfg->duration * 0.55f, 0.32f);
            float sweepProg = Clamp(inst->age / sweepDur, 0.0f, 1.0f);
            if (sweepProg > 0.01f && sweepProg < 0.995f) {
                float bladeW = fmaxf(cfg->radius * 0.42f, 0.36f);
                float thick = fmaxf(cfg->sheetThickness * 0.75f, 0.05f);
                float curl = bladeW * 0.24f;
                LiquidMesh_DrawSlashArc(inst->basePos, fwd, normal,
                                        cfg->radius, arcSpanRad, bladeW, thick,
                                        sweepProg, curl, 40, 8, time, fade * 0.85f);
                WS_SlashFilamentCtx fCtx = {
                    .center = inst->basePos,
                    .fwd = fwd, .right = right, .normal = normal,
                    .radius = cfg->radius * 1.02f,
                    .arcSpan = arcSpanRad,
                    .sweepProg = sweepProg,
                    .width = Clamp(cfg->sheetThickness * 0.22f, 0.018f, 0.048f),
                    .phase = 1.2f,
                    .time = time
                };
                LiquidMesh_DrawTube(28, 7, WS_EvalSlashFilament, &fCtx,
                                    LIQUID_MESH_KIND_FOAMY_CREST, 0.42f, normal, time, fade * 0.78f);
            }
        }

        // 2. Optional accent ballistic liquid tongues (kept light so Lagrangian sheets stay crisp)
        int jets = Clamp(cfg->jetCount, 0, 24);
        for (int j = 0; j < jets; j++) {
            uint32_t k = inst->seed + (uint32_t)(j * 17);
            float delay = 0.14f * WS_Hash01(k + 9u);
            if (cfg->preset == VFX_WATER_SPLASH_GEYSER) {
                delay = (float)(j % 6) * 0.18f + 0.06f * WS_Hash01(k + 9u);
            } else if (cfg->preset == VFX_WATER_SPLASH_ARC_SLASH) {
                delay = ((float)j / fmaxf((float)jets, 1.0f)) * (cfg->duration * 0.28f);
            }

            float jetAge = inst->age - delay;
            if (jetAge <= 0.0f) continue;
            float life = (0.44f + 0.44f * WS_Hash01(k + 2u))
                       * (cfg->preset == VFX_WATER_SPLASH_ARC_SLASH ? 0.72f
                        : (cfg->preset == VFX_WATER_SPLASH_PLUNGE ? 0.78f : 1.0f));
            if (jetAge >= life) continue;

            Vector3 origin = inst->basePos;
            Vector3 vel;
            if (cfg->preset == VFX_WATER_SPLASH_ARC_SLASH) {
                float frac = (float)j / fmaxf((float)(jets - 1), 1.0f);
                float ang = (frac - 0.5f) * arcSpanRad;
                float ca = cosf(ang), sa = sinf(ang);
                Vector3 radDir = Vector3Add(Vector3Scale(fwd, ca), Vector3Scale(right, sa));
                Vector3 tanDir = Vector3Subtract(Vector3Scale(right, ca), Vector3Scale(fwd, sa));
                origin = Vector3Add(inst->basePos, Vector3Scale(radDir, cfg->radius * (0.85f + 0.18f * WS_Hash01(k + 5u))));
                float spd = (2.8f + 3.4f * WS_Hash01(k + 7u)) * cfg->intensity;
                Vector3 fling = WS_SafeNorm(Vector3Add(Vector3Scale(radDir, 0.72f),
                                                       Vector3Add(Vector3Scale(tanDir, 0.65f),
                                                                  Vector3Scale(normal, 0.25f + 0.35f * WS_Hash01(k + 48u)))),
                                            radDir);
                vel = Vector3Scale(fling, spd);
            } else if (cfg->preset == VFX_WATER_SPLASH_DIRECTIONAL_SURGE) {
                float frac = ((float)j + WS_Hash01(k + 1u) * 0.5f) / fmaxf((float)jets, 1.0f);
                float ang = (frac - 0.5f) * arcSpanRad;
                float ca = cosf(ang), sa = sinf(ang);
                Vector3 radDir = Vector3Add(Vector3Scale(fwd, ca), Vector3Scale(right, sa));
                float vH = (2.2f + 3.4f * WS_Hash01(k + 7u)) * cfg->intensity;
                float vN = (2.0f + 4.1f * WS_Hash01(k + 48u)) * cfg->intensity;
                origin = Vector3Add(inst->basePos, Vector3Scale(radDir, 0.22f * cfg->radius));
                vel = Vector3Add(Vector3Scale(radDir, vH), Vector3Scale(normal, vN));
            } else if (cfg->preset == VFX_WATER_SPLASH_GEYSER) {
                float ang = (float)j * 2.39996f + time * 0.35f;
                Vector3 radDir = Vector3Add(Vector3Scale(fwd, cosf(ang)), Vector3Scale(right, sinf(ang)));
                float vH = (0.55f + 1.45f * WS_Hash01(k + 7u)) * cfg->intensity;
                float vN = (4.2f + 4.4f * WS_Hash01(k + 48u)) * cfg->intensity;
                origin = Vector3Add(inst->basePos, Vector3Scale(normal, 0.06f));
                vel = Vector3Add(Vector3Scale(radDir, vH), Vector3Scale(normal, vN));
            } else {
                float ang = (float)j * 2.39996f + WS_Hash01(k + 1u) * 0.35f;
                Vector3 radDir = Vector3Add(Vector3Scale(fwd, cosf(ang)), Vector3Scale(right, sinf(ang)));
                float vH = (1.35f + 2.45f * WS_Hash01(k + 7u)) * cfg->intensity * (cfg->radius * 0.72f);
                float vN = (2.00f + 4.20f * WS_Hash01(k + 48u)) * cfg->intensity;
                origin = Vector3Add(inst->basePos, Vector3Scale(normal, 0.08f));
                vel = Vector3Add(Vector3Scale(radDir, vH), Vector3Scale(normal, vN));
            }

            float w0 = (0.026f + 0.068f * WS_Hash01(k + 3u)) * (0.75f + 0.25f * cfg->intensity);
            LiquidMeshKind kind = (j % 4 == 0) ? LIQUID_MESH_KIND_FOAMY_CREST : LIQUID_MESH_KIND_WATER_BODY;
            LiquidMesh_DrawBallisticJet(origin, vel, 12.8f, jetAge, life, w0,
                                        (j & 1) ? 0.95f : 1.65f, 14, 7, kind, (float)j, time, fade);
        }

        LiquidMesh_End();
    }
}

void VC_WaterSplash_DrawShadowPass(void)
{
    if (!VFX_WaterSplash_IsAnyActive()) return;
    Shader depthShader = EnvShadow_GetDepthShader();
    if (depthShader.id == 0) return;

    static Mesh s_wsShadowSphere = {0};
    static Material s_wsShadowMat = {0};
    static bool s_wsShadowReady = false;
    if (!s_wsShadowReady) {
        s_wsShadowSphere = GenMeshSphere(1.0f, 8, 6);
        s_wsShadowMat = LoadMaterialDefault();
        s_wsShadowReady = true;
    }
    s_wsShadowMat.shader = depthShader;

    for (int i = 0; i < VC_WATER_SPLASH_MAX_INSTANCES; i++) {
        const VC_WaterSplashInstance *inst = &s_waterSplashInstances[i];
        if (!inst->active) continue;
        const VFX_WaterSplashConfig *cfg = &inst->config;
        float frac = Clamp(inst->age / fmaxf(cfg->duration, 0.2f), 0.0f, 1.0f);
        float env = sinf(frac * PI);
        if (env <= 0.08f) continue;

        Vector3 fwd, right, normal;
        WS_BuildFrame(inst->dirNorm, inst->normalNorm, cfg->rollDeg * DEG2RAD, &fwd, &right, &normal);

        for (int s = 0; s < inst->sheetCount; s++) {
            const LiquidMeshSheetDesc *sd = &inst->sheets[s];
            if (inst->age < sd->bornTime) continue;
            bool isSlash = (sd->mode == LIQUID_SHEET_SLASH_LEFT || sd->mode == LIQUID_SHEET_SLASH_RIGHT);
            int nodes = isSlash ? 10 : (sd->mode == LIQUID_SHEET_REBOUND_JET ? 4 : 8);
            for (int n = 0; n < nodes; n++) {
                float u = (float)n / (float)(nodes > 1 ? (nodes - 1) : 1);
                LiquidMeshSheetSample smp = LiquidMesh_EvalSheetPoint(sd, u, 0.52f, inst->age);
                if (!smp.live) continue;
                float r = (isSlash ? 0.34f : (sd->mode == LIQUID_SHEET_REBOUND_JET ? 0.24f : 0.38f)) * env;
                Matrix xf = MatrixIdentity();
                xf.m0 = r; xf.m5 = r * 0.45f; xf.m10 = r;
                xf.m12 = smp.pos.x; xf.m13 = smp.pos.y; xf.m14 = smp.pos.z;
                DrawMesh(s_wsShadowSphere, s_wsShadowMat, xf);
            }
        }
        (void)fwd; (void)right; (void)normal;
    }
}

// ── Universal Character Water Contact & Splash Interaction (All Maps / Modes) ─

#define VC_WATER_CONTACT_SLOTS 8

typedef struct {
    bool ready;
    bool armed;
    float travel;
    float idleTimer;
    unsigned int stepParity;
    Vector3 prevPos;
} VC_WaterContactSlot;

static VC_WaterContactSlot s_waterContacts[VC_WATER_CONTACT_SLOTS];

void VFX_WaterContact_Reset(void)
{
    memset(s_waterContacts, 0, sizeof(s_waterContacts));
}

void VFX_WaterContact_Update(int slot, Vector3 pos, Vector3 vel, float radius,
                             bool jumpedFromWater, bool dashing, float dt)
{
    if (slot < 0 || slot >= VC_WATER_CONTACT_SLOTS) return;
    if (!isfinite(pos.x) || !isfinite(pos.y) || !isfinite(pos.z)) return;

    float waterY = 0.0f;
    float waterDepth = 0.0f;
    bool inWater = MapManager_GetWaterInfoAt(pos.x, pos.z, &waterY, &waterDepth) && (waterDepth > 0.02f);
    float rad = fmaxf(0.25f, radius);

    VC_WaterContactSlot *st = &s_waterContacts[slot];
    if (!st->ready || dt <= 0.0f || dt > 0.25f || Vector3DistanceSqr(st->prevPos, pos) > 25.0f) {
        st->ready = true;
        st->armed = (!inWater || pos.y > waterY + 0.02f);
        st->travel = 0.0f;
        st->idleTimer = 0.0f;
        st->prevPos = pos;
        if (slot == 0) {
            MapManager_SetWaterInteractor(pos, vel, rad);
        }
        return;
    }

    Vector3 a = st->prevPos;
    Vector3 b = pos;
    st->prevPos = b;

    float dx = b.x - a.x;
    float dy = b.y - a.y;
    float dz = b.z - a.z;
    float measVx = dx / dt;
    float measVy = dy / dt;
    float measVz = dz / dt;
    /* Blend actual position delta with reported velocity so both manual movement & auto-nav wake cleanly */
    Vector3 effVel = {
        (fabsf(measVx) > 0.05f) ? measVx : vel.x,
        (fabsf(measVy) > 0.05f) ? measVy : vel.y,
        (fabsf(measVz) > 0.05f) ? measVz : vel.z
    };

    if (slot == 0) {
        MapManager_SetWaterInteractor(pos, effVel, rad);
        if (inWater && pos.y <= waterY + 2.4f) {
            MapManager_SetWaterShadowSpot(0, (Vector3){pos.x, fmaxf(pos.y, waterY), pos.z},
                                          rad * 1.18f, 0.36f);
        }
    }

    if (!inWater) {
        st->armed = true;
        st->travel = 0.0f;
        st->idleTimer = 0.0f;
        return;
    }

    const float ay = a.y - waterY;
    const float by = b.y - waterY;
    const float vy = effVel.y;
    const float segLen = hypotf(dx, dz);
    const float hSpd = segLen / dt;
    const bool isPlayer = (slot == 0);
    const float dropScaleMul = isPlayer ? 1.0f : 0.65f;

    /* 1. Takeoff jump out of water: cavity impulse + upward trailing spray burst */
    if (jumpedFromWater && by >= -1.65f && by <= 0.32f) {
        Vector3 surfPt = {b.x, waterY, b.z};
        MapManager_AddWaterImpact(surfPt, 0.30f, 0.88f);
        LiquidDroplets_SpawnBurst((Vector3){b.x, waterY + 0.06f, b.z},
                                  (Vector3){effVel.x * 0.22f, 1.0f, effVel.z * 0.22f},
                                  isPlayer ? 36 : 18, 1.6f, 4.6f, 0.72f, 0.86f * dropScaleMul, true);
    }

    /* 2. Swept-segment plunge / landing crossing (exact Thuy-Anh WaterContact) */
    if (st->armed && ay > 0.0f && by <= 0.0f && vy < -0.35f) {
        st->armed = false;
        float u = ay / fmaxf(ay - by, 1e-5f);
        Vector3 hit = {a.x + dx * u, waterY, a.z + dz * u};
        float power = Clamp(fabsf(vy) * 0.16f, 0.50f, 1.35f);
        MapManager_AddWaterImpact(hit, 0.36f, power);

        VFX_WaterSplashConfig pCfg = VFX_WaterSplash_DefaultConfig();
        VFX_WaterSplash_ApplyPreset(&pCfg, VFX_WATER_SPLASH_PLUNGE);
        pCfg.intensity = power;
        pCfg.rippleOnWater = false; /* Already triggered exact 5-pulse MapManager_AddWaterImpact */
        pCfg.dropletCount = isPlayer ? 72 : 36;
        VFX_ComposeWaterSplashOriented(hit, (Vector3){dx, 0.0f, dz}, (Vector3){0.0f, 1.0f, 0.0f}, &pCfg);
    }
    if (by > 0.024f) {
        st->armed = true;
    }

    /* 3. Spatially-spaced wading / running / swimming / dashing V-wake + footstep/stroke spray */
    const float bandLo = -fmaxf(1.85f, waterDepth + 0.35f); /* Covers shallow wading, deep swimming & riverbed */
    const float bandHi = dashing ? 0.48f : 0.24f;
    const float spacing = dashing ? 0.22f : 0.26f;
    if (hSpd > 0.28f && fmaxf(ay, by) >= bandLo && fminf(ay, by) <= bandHi) {
        st->idleTimer = 0.0f;
        int steps = (int)floorf((st->travel + segLen) / spacing);
        if (steps > 4) steps = 4;

        Vector3 wakeVel = {effVel.x, 0.0f, effVel.z};
        float invHSpd = (hSpd > 1e-4f) ? (1.0f / hSpd) : 0.0f;
        float fwdX = (dx / dt) * invHSpd;
        float fwdZ = (dz / dt) * invHSpd;
        float rightX = -fwdZ;
        float rightZ =  fwdX;

        bool fastSkim = dashing || (hSpd > 5.2f);
        bool swimming = (waterDepth >= 1.05f && by < -0.55f);
        float wakePower = Clamp(hSpd * 0.22f, 0.48f, 1.25f) * (fastSkim ? 1.35f : 1.0f);

        for (int j = 0; j < steps; j++) {
            float tSeg = ((float)(j + 1) * spacing - st->travel) / fmaxf(segLen, 1e-5f);
            tSeg = Clamp(tSeg, 0.0f, 1.0f);
            Vector3 wp = {a.x + dx * tSeg, waterY, a.z + dz * tSeg};
            MapManager_AddWaterWake(wp, wakeVel, wakePower);

            /* Kick realistic sparkling water droplets off alternating boots / swimming arms */
            if (fastSkim || swimming || ((st->stepParity & 1u) == 0u)) {
                float side = (st->stepParity & 2u) ? 1.0f : -1.0f;
                float latOff = rad * (swimming ? 0.62f : 0.38f) * side;
                Vector3 footPos = {
                    wp.x + rightX * latOff,
                    waterY + 0.06f,
                    wp.z + rightZ * latOff
                };
                Vector3 sprayDir = {
                    -fwdX * (fastSkim ? 0.55f : 0.32f) + rightX * ((swimming ? 0.65f : 0.48f) * side),
                    fastSkim ? 0.85f : (swimming ? 0.92f : 1.10f),
                    -fwdZ * (fastSkim ? 0.55f : 0.32f) + rightZ * ((swimming ? 0.65f : 0.48f) * side)
                };
                int dropCnt = fastSkim ? (isPlayer ? 24 : 12)
                                       : ((hSpd > 2.6f) ? (isPlayer ? 16 : 8) : (isPlayer ? 10 : 5));
                float spdMin = fastSkim ? 1.6f : (0.95f + hSpd * 0.16f);
                float spdMax = fastSkim ? 4.5f : (2.15f + hSpd * 0.36f);
                LiquidDroplets_SpawnBurst(footPos, sprayDir, dropCnt, spdMin, spdMax,
                                          fastSkim ? 0.68f : 0.85f,
                                          (fastSkim ? 0.88f : 0.78f) * dropScaleMul,
                                          fastSkim || swimming);
            }
            st->stepParity++;
        }
        st->travel = fmodf(st->travel + segLen, spacing);
    } else {
        st->travel = 0.0f;
        /* 4. Gentle idle treading-water ripples when standing/floating in water */
        if (waterDepth >= 0.25f && by >= bandLo && by <= 0.10f) {
            st->idleTimer += dt;
            if (st->idleTimer >= 0.68f) {
                st->idleTimer = 0.0f;
                MapManager_AddWaterRipple((Vector3){b.x, waterY, b.z}, 1.65f, 0.36f);
            }
        } else {
            st->idleTimer = 0.0f;
        }
    }
}

#endif // VC_WATER_SPLASH_INL
