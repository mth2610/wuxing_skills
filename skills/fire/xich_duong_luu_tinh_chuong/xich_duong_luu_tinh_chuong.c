// =============================================================================
// Xích Dương Lưu Tinh Chưởng v2 (Crimson-Sun Meteor Palm — Fire Martial Art Set)
//
// 100% original Fire combustion & jet-propulsion choreography (zero NDTC overlap):
//   1. Xích Dương Điểm Chưởng   — 1.6m jet-step lunge -> twin-palm VacuumRing clap
//   2. Liệt Hỏa Xung Thiên      — Twin curving boomerang FireRingBlade scissor arcs
//   3. Hỏa Vân Phản Chưởng      — Multi-layered GuidedMotion fire-cloud torrent + 0.9m recoil skid
//   4. Phần Địa Liệt Diễm       — Racing molten basalt fissure (0.66s C9) -> 3 V-geysers
//   5. Lưu Tinh Giáng Thế       — Sky-leap flip -> headfirst 5-palm dive -> lava crater
//   6. Xích Viêm Hộ Tâm         — 3 gyroscopic orbiting SolarOrbitFlares (zero dome)
//   7. Dương Viêm Tụ Khí        — GuidedMotion Solar Qi Convergence Vortex (orbit + converge + embers)
// =============================================================================
#include "skills/fire/xich_duong_luu_tinh_chuong/xich_duong_luu_tinh_chuong.h"
#include "skills/skill_helper.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "character/character_model.h"
#include "combat/combat.h"
#include "core/afterimage.h"
#include "core/camera_context.h"
#include "core/composition/visual_composer.h"
#include "core/motion/motion_recipe.h"
#include "core/status_vfx.h"
#include "core/time_fx.h"
#include "core/vfx_light.h"
#include "entities/entities.h"
#include "maps/map_manager.h"
#include "raymath.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XDLC_LUNGE_DISTANCE   1.60f
#define XDLC_RING_DURATION    0.46f
#define XDLC_RING_RANGE       7.50f
#define XDLC_RING_ARC_LATERAL 1.65f
#define XDLC_RING_RADIUS      0.56f
#define XDLC_JET_ACTIVE_SECS  0.65f
#define XDLC_JET_TICKS        3
#define XDLC_JET_RANGE        5.10f
#define XDLC_JET_HALF_ANGLE   (28.0f * DEG2RAD)
#define XDLC_RECOIL_DISTANCE  0.90f
#define XDLC_GEYSER_COUNT     3
#define XDLC_SHIELD_SECS      3.50f
#define XDLC_DEFLECT_WINDOW   0.45f
#define XDLC_ZONE_PULSES      4
#define XDLC_ZONE_PULSE_SECS  1.00f

/* Move 5: Sky-Leap -> Headfirst Rapid-Palm Dive parameters */
#define XDLC_DIVE_APEX_HEIGHT 5.00f
#define XDLC_DIVE_MIN_DIST    2.20f
#define XDLC_DIVE_MAX_DIST    7.80f
#define XDLC_DIVE_ACTIVE_SECS 0.56f
#define XDLC_DIVE_RECOV_SECS  0.32f
#define XDLC_DIVE_BEATS       5
#define XDLC_DIVE_BEAT_DMG    2.60f
#define XDLC_DIVE_SLAM_DMG    10.0f
#define XDLC_DIVE_HIT_RADIUS  1.85f
#define XDLC_DIVE_PITCH_RAD   (114.0f * DEG2RAD)
#define XDLC_DIVE_PIVOT_Y     0.90f

typedef struct {
    const char *name;
    const char *animation;
    float reach;
    float radius;
    float activeSecs;
    float recoverySecs;
    float burnSecs;
    bool  dualHandWake;
} XdlcMoveSpec;

static const XdlcMoveSpec kXdlcMoves[XDLC_MOVE_COUNT] = {
    [XDLC_DIEM_CHUONG] = { "XDLC_XICH_DUONG_DIEM_CHUONG", "jab_to_elbow_punch",              2.4f, 0.00f, 0.18f, 0.14f, 3.0f, true  },
    [XDLC_XUNG_THIEN]  = { "XDLC_LIET_HOA_XUNG_THIEN",    "standing_2h_magic_attack_04",     7.5f, 0.56f, XDLC_RING_DURATION, 0.20f, 3.0f, true },
    [XDLC_PHAN_CHUONG] = { "XDLC_HOA_VAN_PHAN_CHUONG",    "fireball",                        5.1f, 0.00f, XDLC_JET_ACTIVE_SECS, 0.22f, 3.0f, true },
    [XDLC_LIET_DIEM]   = { "XDLC_PHAN_DIA_LIET_DIEM",     "standing_2h_magic_area_attack_0", 6.2f, 3.10f, 0.42f, 0.28f, 3.0f, true  },
    [XDLC_LUU_TINH]    = { "XDLC_LUU_TINH_GIANG_THE",     "front_twist_flip",                7.8f, 1.85f, XDLC_DIVE_ACTIVE_SECS, XDLC_DIVE_RECOV_SECS, 3.0f, true },
    [XDLC_HO_TAM]      = { "XDLC_XICH_VIEM_HO_TAM",       "standing_2h_cast_spell_01",       0.0f, 0.98f, XDLC_SHIELD_SECS, 0.16f, 0.0f, true  },
    [XDLC_TU_KHI]      = { "XDLC_DUONG_VIEM_TU_KHI",      "two_hand_spell_casting",          0.0f, 3.40f, 4.00f, 0.20f, 3.0f, true  },
};

typedef enum {
    XDLC_PHASE_INACTIVE = 0,
    XDLC_PHASE_WINDUP,
    XDLC_PHASE_ACTIVE,
    XDLC_PHASE_RECOVERY
} XdlcPhase;

typedef struct {
    bool    active;
    Vector3 startPos;
    Vector3 endPos;
    Vector3 dir;
    float   elapsed;
    float   duration;
    bool    mirrorX;
} XdlcDivePalmBolt;

typedef struct {
    XdlcPhase phase;
    float     time;
    float     lungeApplied;
    float     recoilApplied;
    Vector3   origin;
    Vector3   center;
    Vector3   aim;
    float     yaw;
    /* Move 1 clap flare/vacuum state */
    Vector3   clapPos;
    float     clapTimer;
    /* Move 2 twin curving FireRingBlade state */
    bool      ringActive[2];
    Vector3   ringStart[2];
    Vector3   ringCtrl[2];
    Vector3   ringEnd;
    Vector3   ringPos[2];
    Vector3   ringVelDir[2];
    Matrix    ringXf[2];
    int       ringTrail[2];
    /* Move 3 GuidedMotion fire-cloud torrent + boot skid wakes */
    MotionFieldHandle guidedFields[3];
    int       jetTicksFired;
    Matrix    skidXf[2];
    int       skidTrail[2];
    /* Move 4 racing molten fissure + 3 staggered geysers */
    int       crackHandle;
    int       geysersFired;
    int       gasShockHandle;
    /* Move 5 sky-leap & headfirst rapid-palm dive */
    Vector3   apexPos;
    Vector3   landingPos;
    Vector3   diveDir;
    int       diveBeatsFired;
    float     afterimageTimer;
    int       diveConeHandle;
    int       palmQiHandle;
    bool      poseActive;
    XdlcDivePalmBolt diveBolts[XDLC_DIVE_BEATS];
    /* Move 6 orbiting solar flares & Move 7 GuidedMotion Solar Qi Vortex */
    int       orbitHandle;
    int       pulses;
    int       deflectsRemaining;
    /* Shared */
    float     damageScale;
    uint64_t  hits[(MAX_AGENTS + 63) / 64];
    unsigned int seed;
    bool      visualOnly;
    Matrix    handXf[2];
    int       handTrail[2];
} XdlcCast;

static XdlcCast s_casts[XDLC_MOVE_COUNT][MAX_AGENTS];
static const VoHocSkillDef *s_defs[XDLC_MOVE_COUNT];
static int s_skillIds[XDLC_MOVE_COUNT];

static const Color kSolarGlow = { 255, 214, 108, 255 };

static float Xdlc_SmoothStep01(float x)
{
    x = Clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

static float Xdlc_EffectAmount(XdlcMove move, VoHocFx fx)
{
    const VoHocSkillDef *def = s_defs[move];
    if (!def) return 0.0f;
    for (int i = 0; i < def->fxCount; i++) {
        if (def->fx[i].fx == fx) return def->fx[i].amount;
    }
    return 0.0f;
}

static Vector3 Xdlc_FlatDelta(Vector3 from, Vector3 to)
{
    return (Vector3){ to.x - from.x, 0.0f, to.z - from.z };
}

static Vector3 Xdlc_AtGround(Vector3 p, float yOffset)
{
    float gY = MapManager_GetGroundHeightAt(p.x, p.z);
    if (gY < -1000.0f) gY = p.y;
    return (Vector3){ p.x, gY + yOffset, p.z };
}

static bool Xdlc_OwnerAlive(const Agent *a)
{
    return a && a->active && a->health > 0.0f && !a->sparDefeated;
}

static bool Xdlc_CanHit(int owner, int target, const Agent *victim)
{
    return Xdlc_OwnerAlive(victim) && victim->dodgeGraceTimer <= 0.0f &&
           Entity_CanDamageTarget(owner, target);
}

static bool Xdlc_InCone(Vector3 origin, Vector3 aim, const Agent *victim, float reach, float cosHalf)
{
    Vector3 delta = Xdlc_FlatDelta(origin, victim->position);
    float dist = Vector3Length(delta);
    if (dist > reach || fabsf(victim->position.y - origin.y) > 1.60f) return false;
    if (dist < 0.05f) return true;
    return Vector3DotProduct(delta, aim) >= dist * cosHalf;
}

static Vector3 Xdlc_QuadBezier(Vector3 p0, Vector3 p1, Vector3 p2, float t)
{
    float u = 1.0f - t;
    Vector3 a = Vector3Scale(p0, u * u);
    Vector3 b = Vector3Scale(p1, 2.0f * u * t);
    Vector3 c = Vector3Scale(p2, t * t);
    return Vector3Add(Vector3Add(a, b), c);
}

static Vector3 Xdlc_SampleHandPos(int owner, const XdlcCast *cast, bool rightHand,
                                  float pitchRad, float pivotY)
{
    const Agent *agent = Entity_GetAgent(owner);
    const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(owner);
    Vector3 basePos = Xdlc_OwnerAlive(agent) ? agent->position : cast->origin;
    float yaw = cast->poseActive ? cast->yaw : (agent ? agent->facingYaw : cast->yaw);
    if (Xdlc_OwnerAlive(agent) && anim) {
        Vector3 bonePos = { 0 };
        const char *bone = rightHand ? "mixamorig:RightHand" : "mixamorig:LeftHand";
        bool ok = (fabsf(pitchRad) > 1e-4f)
            ? SkillHelper_GetBoneWorldPosTilted(anim, basePos, yaw, pitchRad, 0.0f, pivotY,
                                                bone, (Vector3){ 0.0f, 0.08f, 0.0f }, &bonePos)
            : SkillHelper_GetBoneWorldPos(anim, basePos, yaw,
                                          bone, (Vector3){ 0.0f, 0.08f, 0.0f }, &bonePos);
        if (ok) return bonePos;
    }
    Vector3 side = { -cast->aim.z, 0.0f, cast->aim.x };
    float sideSign = rightHand ? 0.28f : -0.28f;
    if (fabsf(pitchRad) > 0.5f) {
        Vector3 p = Vector3Add(basePos, Vector3Scale(cast->diveDir, 0.55f));
        p = Vector3Add(p, Vector3Scale(side, sideSign));
        p.y += 0.65f;
        return p;
    }
    Vector3 p = Vector3Add(basePos, Vector3Scale(cast->aim, 0.36f));
    p = Vector3Add(p, Vector3Scale(side, sideSign));
    p.y += 1.08f;
    return p;
}

static void Xdlc_StopTrails2(int handles[2], bool hardKill)
{
    for (int i = 0; i < 2; i++) {
        if (handles[i] >= 0) {
            if (hardKill) VFX_KillVolumeTrail(handles[i]);
            else VFX_VolumeTrail_Stop(handles[i]);
            handles[i] = -1;
        }
    }
}

static void Xdlc_StopGuidedFields(XdlcCast *cast)
{
    for (int i = 0; i < 3; i++) {
        if (cast->guidedFields[i] != MOTION_FIELD_INVALID) {
            MotionFields_Stop(cast->guidedFields[i]);
            cast->guidedFields[i] = MOTION_FIELD_INVALID;
        }
    }
}

static void Xdlc_ReleaseHandles(XdlcCast *cast, int owner, bool hardKill)
{
    Xdlc_StopTrails2(cast->handTrail, hardKill);
    Xdlc_StopTrails2(cast->ringTrail, hardKill);
    Xdlc_StopTrails2(cast->skidTrail, hardKill);
    Xdlc_StopGuidedFields(cast);
    if (cast->gasShockHandle > 0) {
        VFX_GasShockwave_Stop(cast->gasShockHandle);
        cast->gasShockHandle = 0;
    }
    if (hardKill && cast->crackHandle > 0) {
        VFX_KillEarthCrack(cast->crackHandle);
        cast->crackHandle = 0;
    }
    if (cast->diveConeHandle > 0) {
        if (hardKill) VFX_MeteorDiveCone_Kill(cast->diveConeHandle);
        else VFX_MeteorDiveCone_Stop(cast->diveConeHandle);
        cast->diveConeHandle = 0;
    }
    if (cast->orbitHandle > 0) {
        if (hardKill) VFX_SolarOrbitFlares_Kill(cast->orbitHandle);
        else VFX_SolarOrbitFlares_Stop(cast->orbitHandle);
        cast->orbitHandle = 0;
    }
    if (hardKill && cast->palmQiHandle > 0) {
        VFX_KillPalmQiImpact(cast->palmQiHandle);
        cast->palmQiHandle = 0;
    }
    if (cast->poseActive && owner >= 0) {
        Skill_ClearAgentPoseOverride(owner);
        cast->poseActive = false;
    }
}

static void Xdlc_ResetSlot(XdlcCast *cast)
{
    *cast = (XdlcCast){
        .handTrail = { -1, -1 },
        .ringTrail = { -1, -1 },
        .skidTrail = { -1, -1 },
    };
}

static void Xdlc_ClearCast(XdlcCast *cast, int owner, bool hardKill)
{
    Xdlc_ReleaseHandles(cast, owner, hardKill);
    Xdlc_ResetSlot(cast);
}

static void Xdlc_SpawnGatherRibbons(Vector3 pos, float scale)
{
    VFX_RibbonBurstConfig rb = VFX_RibbonBurst_DefaultConfig();
    rb.variant  = VFX_RIBBON_BURST_VORTEX_CONVERGE;
    rb.material = VC_MAT_FIRE;
    rb.scale    = scale;
    VFX_ComposeRibbonBurstEx(pos, &rb);
}

static void Xdlc_SpawnSolarShockwave(Vector3 pos, Vector3 normal, float radius, float duration,
                                     VFX_ShockwaveShape shape)
{
    VFX_ShockwaveDesc sw = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_SOLAR_INFERNO);
    sw.shape     = shape;
    sw.intensity = 1.18f;
    sw.thickness = 0.92f;
    VFX_SpawnShockwaveEx(pos, normal, VC_MAT_FIRE, radius, duration, &sw);
}

static void Xdlc_ApplyBurn(int owner, int target, float totalBurn, float secs)
{
    if (totalBurn <= 0.0f || secs <= 0.0f) return;
    Entity_ApplyStatus(target, STATUS_BURN, totalBurn / secs, secs, owner);
    StatusVFX_Attach(target, EFFECT_PRESET_FIRE_EXPLOSION, secs);
}

static void Xdlc_SpawnDiveAfterimage(Vector3 pos, float yaw, float pitchRad)
{
    if (!CharacterModel_IsLoaded()) return;
    Model model = CharacterModel_GetModel();
    if (model.meshCount <= 0) return;
    Matrix toPivot   = MatrixTranslate(0.0f, -XDLC_DIVE_PIVOT_Y, 0.0f);
    Matrix rotLocal  = MatrixRotateX(pitchRad);
    Matrix fromPivot = MatrixTranslate(0.0f,  XDLC_DIVE_PIVOT_Y, 0.0f);
    Matrix rot       = MatrixMultiply(MatrixMultiply(MatrixMultiply(toPivot, rotLocal), fromPivot),
                                      MatrixRotateY(yaw));
    Matrix xf        = MatrixMultiply(rot, MatrixTranslate(pos.x, pos.y, pos.z));
    Afterimage_Spawn(model, xf, ColorAlpha(ELEMENT_COLOR_FIRE, 165), 0.24f);
}

/* ── Move 1: Xích Dương Điểm Chưởng — 1.6m Jet-Step -> Twin-Palm Clap Blast ── */
static void Xdlc_ReleaseDiemChuong(XdlcCast *cast, int owner)
{
    Vector3 rHand = Xdlc_SampleHandPos(owner, cast, true, 0.0f, 0.0f);
    Vector3 lHand = Xdlc_SampleHandPos(owner, cast, false, 0.0f, 0.0f);
    Vector3 clapPt = Vector3Add(Vector3Scale(Vector3Add(rHand, lHand), 0.5f), Vector3Scale(cast->aim, 0.45f));
    cast->clapPos   = clapPt;
    cast->clapTimer = 0.18f;

    /* Perpendicular shock-disc bursting outward from the clapping palms (ZERO PalmSeal!) */
    Xdlc_SpawnSolarShockwave(clapPt, cast->aim, 1.35f, 0.22f, VFX_SHOCKWAVE_SHAPE_DISC);
    VFX_MartialShockConeConfig sc;
    VFX_MartialShockCone_ApplyPreset(&sc, VFX_SHOCKCONE_TWIN_PULSE);
    sc.material  = VC_MAT_FIRE;
    sc.length    = 1.85f;
    sc.maxRadius = 0.65f;
    sc.intensity = 1.25f;
    VFX_MartialShockCone_SpawnEx(clapPt, cast->aim, &sc, 0.20f);
    VFX_ComposeEmberBurst(clapPt, cast->aim, VC_MAT_FIRE, 0.85f, 0.90f);
    VFXLight_Spawn(clapPt, kSolarGlow, 2.5f, 0.16f, VFX_PRIORITY_LOW);
    PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);

    if (cast->visualOnly) return;
    const XdlcMoveSpec *sp = &kXdlcMoves[XDLC_DIEM_CHUONG];
    float dmg  = Xdlc_EffectAmount(XDLC_DIEM_CHUONG, VH_FX_DMG);
    float burn = Xdlc_EffectAmount(XDLC_DIEM_CHUONG, VH_FX_BURN);
    float kb   = Xdlc_EffectAmount(XDLC_DIEM_CHUONG, VH_FX_KB);

    int ids[MAX_AGENTS];
    int cnt = Entity_GetNearbyTargets(cast->origin, sp->reach, ids, MAX_AGENTS);
    int bestId = -1;
    float bestD2 = 1e9f;
    for (int i = 0; i < cnt; i++) {
        int tid = ids[i];
        const Agent *v = Entity_GetAgent(tid);
        if (!Xdlc_CanHit(owner, tid, v)) continue;
        if (!Xdlc_InCone(cast->origin, cast->aim, v, sp->reach, cosf(40.0f * DEG2RAD))) continue;
        float d2 = Vector3LengthSqr(Xdlc_FlatDelta(cast->origin, v->position));
        if (d2 < bestD2) { bestD2 = d2; bestId = tid; }
    }
    if (bestId >= 0) {
        const Agent *v = Entity_GetAgent(bestId);
        Vector3 hitPos = { v->position.x, v->position.y + 0.98f, v->position.z };
        Entity_ApplyDamageFrom(bestId, owner, dmg, cast->damageScale, Vector3Scale(cast->aim, kb));
        Xdlc_ApplyBurn(owner, bestId, burn, sp->burnSecs);
        VoHoc_ApplySolarMark(owner, bestId, 1);
        VFX_ComposeEmberBurst(hitPos, Vector3Negate(cast->aim), VC_MAT_FIRE, 0.95f, 0.95f);
    }
}

/* ── Move 2: Liệt Hỏa Xung Thiên — Twin Curving FireRingBlade Scissor Arcs ── */
static void Xdlc_DetonateRing(XdlcCast *cast, int idx, Vector3 pos)
{
    cast->ringActive[idx] = false;
    if (cast->ringTrail[idx] >= 0) {
        VFX_VolumeTrail_Stop(cast->ringTrail[idx]);
        cast->ringTrail[idx] = -1;
    }
    VFX_ComposeEmberBurst(pos, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_FIRE, 0.95f, 0.95f);
    if (!cast->ringActive[0] && !cast->ringActive[1]) {
        /* X-Cross convergence blast at focal point */
        cast->clapPos   = pos;
        cast->clapTimer = 0.16f;
        Xdlc_SpawnSolarShockwave(Xdlc_AtGround(pos, 0.08f), (Vector3){ 0.0f, 1.0f, 0.0f },
                                 1.85f, 0.30f, VFX_SHOCKWAVE_SHAPE_VOLUMETRIC);
        VFXLight_Spawn(pos, kSolarGlow, 3.2f, 0.22f, VFX_PRIORITY_LOW);
        PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);
        cast->phase = XDLC_PHASE_RECOVERY;
        cast->time  = 0.0f;
    }
}

static void Xdlc_ReleaseXungThien(XdlcCast *cast, int owner)
{
    Vector3 side = { -cast->aim.z, 0.0f, cast->aim.x };
    Vector3 focal = Vector3Add(cast->origin, Vector3Scale(cast->aim, XDLC_RING_RANGE));
    focal.y = Xdlc_AtGround(focal, 0.95f).y;
    cast->ringEnd = focal;

    for (int i = 0; i < 2; i++) {
        bool rightHand = (i == 0);
        float latSign  = rightHand ? 1.0f : -1.0f;
        Vector3 startP = Xdlc_SampleHandPos(owner, cast, rightHand, 0.0f, 0.0f);
        Vector3 midPt  = Vector3Add(Vector3Lerp(startP, focal, 0.50f),
                                    Vector3Scale(side, latSign * XDLC_RING_ARC_LATERAL));
        midPt.y = startP.y;

        cast->ringActive[i] = true;
        cast->ringStart[i]  = startP;
        cast->ringCtrl[i]   = midPt;
        cast->ringPos[i]    = startP;
        cast->ringVelDir[i] = cast->aim;
        cast->ringXf[i]     = MatrixTranslate(startP.x, startP.y, startP.z);
        cast->ringTrail[i]  = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_SOLAR_METEOR,
                                                    startP, cast->aim, &cast->ringXf[i], 0.85f);
    }
    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
}

static void Xdlc_UpdateXungThienRings(XdlcCast *cast, int owner)
{
    float u = Clamp(cast->time / XDLC_RING_DURATION, 0.0f, 1.0f);
    float dmg  = Xdlc_EffectAmount(XDLC_XUNG_THIEN, VH_FX_DMG);
    float burn = Xdlc_EffectAmount(XDLC_XUNG_THIEN, VH_FX_BURN);

    for (int i = 0; i < 2; i++) {
        if (!cast->ringActive[i]) continue;
        Vector3 prev = cast->ringPos[i];
        Vector3 next = Xdlc_QuadBezier(cast->ringStart[i], cast->ringCtrl[i], cast->ringEnd, u);
        float gY = MapManager_GetGroundHeightAt(next.x, next.z);
        if (gY > -1000.0f && next.y < gY + 0.72f) next.y = gY + 0.72f;
        Vector3 vel = Vector3Subtract(next, prev);
        if (Vector3LengthSqr(vel) > 1e-6f) cast->ringVelDir[i] = Vector3Normalize(vel);
        cast->ringPos[i] = next;
        cast->ringXf[i]  = MatrixTranslate(next.x, next.y, next.z);

        if (!cast->visualOnly) {
            int instId = (XDLC_XUNG_THIEN << 10) | (owner * 2 + i);
            Combat_SubmitProjectile(owner, ELEM_FIRE, next, XDLC_RING_RADIUS,
                                    s_defs[XDLC_XUNG_THIEN]->baseDamage * 0.5f, 0.0f, instId);

            int ids[MAX_AGENTS];
            int cnt = Entity_GetNearbyTargets(next, XDLC_RING_RADIUS + 0.55f, ids, MAX_AGENTS);
            for (int k = 0; k < cnt; k++) {
                int tid = ids[k];
                uint64_t bit = UINT64_C(1) << (tid % 64);
                if (cast->hits[tid / 64] & bit) continue;
                const Agent *v = Entity_GetAgent(tid);
                if (!Xdlc_CanHit(owner, tid, v)) continue;
                cast->hits[tid / 64] |= bit;

                Entity_ApplyDamageFrom(tid, owner, dmg, cast->damageScale, Vector3Scale(cast->aim, 1.1f));
                Xdlc_ApplyBurn(owner, tid, burn, kXdlcMoves[XDLC_XUNG_THIEN].burnSecs);
                Entity_ApplyStatus(tid, STATUS_VULNERABLE, 0.20f, 3.0f, owner);
                VoHoc_ApplySolarMark(owner, tid, 1);

                Vector3 hitPt = { v->position.x, v->position.y + 0.98f, v->position.z };
                VFX_ComposeEmberBurst(hitPt, Vector3Negate(cast->ringVelDir[i]), VC_MAT_FIRE, 0.95f, 0.95f);
            }
        }
    }

    if (u >= 1.0f) {
        for (int i = 0; i < 2; i++) {
            if (cast->ringActive[i]) Xdlc_DetonateRing(cast, i, cast->ringEnd);
        }
    }
}

/* ── Move 3: Hỏa Vân Phản Chưởng — GuidedMotion Fire-Cloud Torrent + Skid ── */
static bool Xdlc_BuildStraightStreamField(Vector3 origin, Vector3 delta, float radius,
                                          float speed, float swirl, float turb,
                                          float duration, FieldDesc *outField)
{
    Vector3 pts[9];
    for (int i = 0; i < 9; i++) {
        pts[i] = Vector3Scale(delta, (float)i / 8.0f);
    }
    MotionPath path;
    if (!MotionPath_Build(&path, pts, 9)) return false;
    MotionFieldRecipe r = MotionRecipe_PathStream(&path, radius, speed, swirl, duration);
    r.origin = origin;
    r.turbulenceSpeedMps = turb;
    return MotionFieldRecipe_Build(&r, outField);
}

static void Xdlc_ReleasePhanChuong(XdlcCast *cast, int owner)
{
    Vector3 rHand = Xdlc_SampleHandPos(owner, cast, true, 0.0f, 0.0f);
    Vector3 lHand = Xdlc_SampleHandPos(owner, cast, false, 0.0f, 0.0f);
    Vector3 nozzle = Vector3Add(Vector3Scale(Vector3Add(rHand, lHand), 0.5f),
                                Vector3Scale(cast->aim, 0.25f));
    Vector3 jetDelta = Vector3Scale(cast->aim, XDLC_JET_RANGE);
    Vector3 jetEnd   = Vector3Add(nozzle, jetDelta);

    /* Single clean GuidedMotion rolling Flame Puff Shader torrent (zero ribbons, zero gas) */
    FieldDesc puffField;
    if (Xdlc_BuildStraightStreamField(nozzle, jetDelta, 0.85f, 10.5f, 5.5f, 3.2f,
                                      XDLC_JET_ACTIVE_SECS + 0.70f, &puffField)) {
        VFX_GuidedMotionConfig gm = VFX_GuidedMotion_DefaultConfig();
        gm.source           = nozzle;
        gm.target           = jetEnd;
        gm.output           = VFX_GUIDED_PARTICLES;
        gm.motionPattern    = VFX_GUIDED_ROUTE;
        gm.material         = VC_MAT_FIRE;
        gm.particleStyle    = VFX_GUIDED_PARTICLE_FLAME_PUFF_SHADER;
        gm.fieldOverride    = &puffField;
        gm.formationRadius  = 0.24f;
        gm.count            = 110;
        gm.particleRadius   = 0.42f;
        gm.particleLifetime = 0.56f;
        gm.trailCount       = 0;
        gm.emitDuration     = XDLC_JET_ACTIVE_SECS;
        gm.duration         = XDLC_JET_ACTIVE_SECS + 0.70f;
        gm.speed            = 10.5f;
        gm.gravityScale     = 0.0f;
        cast->guidedFields[0] = VFX_ComposeGuidedMotionEx(&gm);
    }
    cast->jetTicksFired = 0;

    /* Twin burning boot-skid wakes trailing the caster's backward jet-slide */
    Vector3 side = { -cast->aim.z, 0.0f, cast->aim.x };
    for (int f = 0; f < 2; f++) {
        float sgn = (f == 0) ? 0.22f : -0.22f;
        Vector3 foot = Xdlc_AtGround(Vector3Add(cast->origin, Vector3Scale(side, sgn)), 0.06f);
        cast->skidXf[f]    = MatrixTranslate(foot.x, foot.y, foot.z);
        cast->skidTrail[f] = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_DUST_SKID, foot,
                                                   Vector3Negate(cast->aim), &cast->skidXf[f], 0.65f);
    }

    VFXLight_Spawn(Vector3Lerp(nozzle, jetEnd, 0.45f), kSolarGlow, 3.6f, 0.60f, VFX_PRIORITY_LOW);
    PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);
}

static void Xdlc_UpdatePhanChuongJet(XdlcCast *cast, int owner)
{
    const XdlcMoveSpec *sp = &kXdlcMoves[XDLC_PHAN_CHUONG];
    const Agent *agent = Entity_GetAgent(owner);

    /* Smooth 0.90m backward jet-reaction slide across ground with burning foot wakes */
    if (!cast->visualOnly && Xdlc_OwnerAlive(agent) && cast->recoilApplied < XDLC_RECOIL_DISTANCE) {
        float frac = Clamp(cast->time / sp->activeSecs, 0.0f, 1.0f);
        float want = XDLC_RECOIL_DISTANCE * Xdlc_SmoothStep01(frac);
        float step = want - cast->recoilApplied;
        if (step > 0.0f) {
            Vector3 np = Vector3Subtract(agent->position, Vector3Scale(cast->aim, step));
            float gY = MapManager_GetGroundHeightAt(np.x, np.z);
            if (gY > -1000.0f) np.y = gY;
            Entity_SetPosition(owner, np);
            cast->recoilApplied = want;
        }
    }

    Vector3 curPos = Xdlc_OwnerAlive(agent) ? agent->position : cast->origin;
    Vector3 side = { -cast->aim.z, 0.0f, cast->aim.x };
    for (int f = 0; f < 2; f++) {
        float sgn = (f == 0) ? 0.22f : -0.22f;
        Vector3 foot = Xdlc_AtGround(Vector3Add(curPos, Vector3Scale(side, sgn)), 0.06f);
        cast->skidXf[f] = MatrixTranslate(foot.x, foot.y, foot.z);
    }

    /* 3 rapid jet ticks across the 0.65s fire-puff torrent */
    static const float kJetTickTimes[XDLC_JET_TICKS] = { 0.08f, 0.30f, 0.52f };
    while (cast->jetTicksFired < XDLC_JET_TICKS && cast->time >= kJetTickTimes[cast->jetTicksFired]) {
        cast->jetTicksFired++;

        if (cast->visualOnly) continue;
        float tickDmg  = Xdlc_EffectAmount(XDLC_PHAN_CHUONG, VH_FX_DMG) / (float)XDLC_JET_TICKS;
        float tickBurn = Xdlc_EffectAmount(XDLC_PHAN_CHUONG, VH_FX_BURN) / (float)XDLC_JET_TICKS;
        float tickKb   = Xdlc_EffectAmount(XDLC_PHAN_CHUONG, VH_FX_KB) / (float)XDLC_JET_TICKS;

        int ids[MAX_AGENTS];
        int cnt = Entity_GetNearbyTargets(curPos, XDLC_JET_RANGE, ids, MAX_AGENTS);
        for (int i = 0; i < cnt; i++) {
            int tid = ids[i];
            const Agent *v = Entity_GetAgent(tid);
            if (!Xdlc_CanHit(owner, tid, v) ||
                !Xdlc_InCone(curPos, cast->aim, v, XDLC_JET_RANGE, cosf(XDLC_JET_HALF_ANGLE))) continue;
            Entity_ApplyDamageFrom(tid, owner, tickDmg, cast->damageScale, Vector3Scale(cast->aim, tickKb));
            Xdlc_ApplyBurn(owner, tid, tickBurn, sp->burnSecs);
            Entity_AddModifier(tid, 0.75f, 1.2f);
        }
    }
}

/* ── Move 4: Phần Địa Liệt Diễm — Molten Basalt Fissure -> 3 Staggered Geysers ─ */
static void Xdlc_FireSingleGeyser(XdlcCast *cast, int geyserIdx)
{
    Vector3 side = { -cast->aim.z, 0.0f, cast->aim.x };
    Vector3 pt = cast->center;
    if (geyserIdx == 1) pt = Vector3Add(pt, Vector3Add(Vector3Scale(cast->aim, 0.85f), Vector3Scale(side,  1.05f)));
    if (geyserIdx == 2) pt = Vector3Add(pt, Vector3Add(Vector3Scale(cast->aim, 0.85f), Vector3Scale(side, -1.05f)));
    pt = Xdlc_AtGround(pt, 0.08f);

    /* Procedural Bezier fire eruption + fireball burst + ember column */
    VFX_FireConfig fc = VFX_Fire_DefaultConfig();
    VFX_Fire_ApplyPreset(&fc, VFX_FIRE_PRESET_FIREBALL);
    fc.particleRadius *= (geyserIdx == 0) ? 1.15f : 0.88f;
    fc.sourceRadius   *= (geyserIdx == 0) ? 1.10f : 0.85f;
    fc.emitDuration    = 0.28f;
    fc.intensity       = 1.25f;
    VFX_ComposeFireEx(pt, &fc);
    VFX_ComposeFireballBurst(Vector3Add(pt, (Vector3){ 0.0f, 0.25f, 0.0f }), VC_MAT_FIRE,
                             (geyserIdx == 0) ? 0.95f : 0.72f, 0.95f);
    VFX_ComposeEmberBurst(Vector3Add(pt, (Vector3){ 0.0f, 0.20f, 0.0f }),
                          (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_FIRE, 1.15f, 1.0f);
    VFX_ComposeDecalVariant(pt, VC_MAT_FIRE, 1.45f, 0.85f, 1.10f, VFX_DECAL_VARIANT_SCORCH);
}

static void Xdlc_ReleaseLietDiem(XdlcCast *cast, int owner)
{
    cast->geysersFired = 1;
    Xdlc_FireSingleGeyser(cast, 0);

    /* Volumetric GasShockwave thermal bloom + Solar Inferno shockwave */
    VFX_GasShockwaveConfig gsc = VFX_GasShockwave_DefaultConfig();
    VFX_GasShockwave_ApplyPreset(&gsc, VFX_GAS_SHOCKWAVE_PRESET_THERMAL_BLOOM);
    gsc.priority = GAS_PRIORITY_CAST;
    gsc.radius   = kXdlcMoves[XDLC_LIET_DIEM].radius * 0.95f;
    cast->gasShockHandle = VFX_GasShockwave_Spawn(cast->center, VC_MAT_FIRE, &gsc);

    Xdlc_SpawnSolarShockwave(Vector3Add(cast->center, (Vector3){ 0.0f, 0.08f, 0.0f }),
                             (Vector3){ 0.0f, 1.0f, 0.0f },
                             kXdlcMoves[XDLC_LIET_DIEM].radius, 0.38f, VFX_SHOCKWAVE_SHAPE_VOLUMETRIC);
    VFXLight_Spawn(Vector3Add(cast->center, (Vector3){ 0.0f, 1.2f, 0.0f }),
                   kSolarGlow, 4.4f, 0.34f, VFX_PRIORITY_HIGH_ULTIMATE);
    PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);

    if (cast->visualOnly) return;
    float dmg        = Xdlc_EffectAmount(XDLC_LIET_DIEM, VH_FX_DMG);
    float burn       = Xdlc_EffectAmount(XDLC_LIET_DIEM, VH_FX_BURN);
    float launchSecs = Xdlc_EffectAmount(XDLC_LIET_DIEM, VH_FX_LAUNCH);
    float launchVy   = fmaxf(2.5f * launchSecs * 2.0f, 3.8f);

    int ids[MAX_AGENTS];
    int cnt = Entity_GetNearbyTargets(cast->center, kXdlcMoves[XDLC_LIET_DIEM].radius, ids, MAX_AGENTS);
    bool hitAny = false;
    for (int i = 0; i < cnt; i++) {
        int tid = ids[i];
        const Agent *v = Entity_GetAgent(tid);
        if (!Xdlc_CanHit(owner, tid, v)) continue;
        Entity_ApplyDamageFrom(tid, owner, dmg, cast->damageScale, (Vector3){ 0.0f, 0.0f, 0.0f });
        Xdlc_ApplyBurn(owner, tid, burn, kXdlcMoves[XDLC_LIET_DIEM].burnSecs);
        Entity_ApplyLaunch(tid, launchVy, (Vector3){ 0.0f, 0.0f, 0.0f });
        VoHoc_ApplySolarMark(owner, tid, 1);
        hitAny = true;
    }
    if (hitAny) TimeFX_Hitstop(0.045f, 0.12f);
}

/* ── Move 5: Lưu Tinh Giáng Thế Chưởng — Sky-Leap -> Headfirst 5-Palm Dive ─── */
static void Xdlc_FireDivePalmBeat(XdlcCast *cast, int owner, int beatIndex)
{
    bool rightHand = (beatIndex % 2 == 0);
    Vector3 handPos = Xdlc_SampleHandPos(owner, cast, rightHand, XDLC_DIVE_PITCH_RAD, XDLC_DIVE_PIVOT_Y);

    Vector3 side = { -cast->aim.z, 0.0f, cast->aim.x };
    float spread = ((beatIndex % 2 == 0) ? 1.0f : -1.0f) * (0.30f - 0.04f * (float)beatIndex);
    Vector3 strikePt = Vector3Add(cast->landingPos, Vector3Scale(side, spread));
    strikePt.y += 0.40f;

    Vector3 boltDir = Vector3Subtract(strikePt, handPos);
    if (Vector3LengthSqr(boltDir) < 1e-4f) boltDir = cast->diveDir;
    else boltDir = Vector3Normalize(boltDir);

    if (beatIndex >= 0 && beatIndex < XDLC_DIVE_BEATS) {
        cast->diveBolts[beatIndex] = (XdlcDivePalmBolt){
            .active   = true,
            .startPos = handPos,
            .endPos   = strikePt,
            .dir      = boltDir,
            .elapsed  = 0.0f,
            .duration = 0.115f,
            .mirrorX  = !rightHand,
        };
    }

    /* Directional fire shock-cone + mini ground impact ring on every rapid palm beat! */
    VFX_MartialShockConeConfig sc;
    VFX_MartialShockCone_ApplyPreset(&sc, VFX_SHOCKCONE_NEEDLE_FRONT);
    sc.material  = VC_MAT_FIRE;
    sc.length    = 1.75f;
    sc.maxRadius = 0.48f;
    sc.intensity = 1.28f;
    VFX_MartialShockCone_SpawnEx(handPos, boltDir, &sc, 0.14f);

    if (cast->diveConeHandle > 0) VFX_MeteorDiveCone_Pulse(cast->diveConeHandle, 0.90f);

    Xdlc_SpawnSolarShockwave(Xdlc_AtGround(strikePt, 0.06f), (Vector3){ 0.0f, 1.0f, 0.0f },
                             1.15f, 0.18f, VFX_SHOCKWAVE_SHAPE_DISC);
    VFX_ComposeEmberBurst(strikePt, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_FIRE, 0.78f, 0.88f);
    VFXLight_Spawn(strikePt, kSolarGlow, 2.5f, 0.10f, VFX_PRIORITY_LOW);
    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);

    if (cast->visualOnly) return;
    int ids[MAX_AGENTS];
    int cnt = Entity_GetNearbyTargets(cast->landingPos, XDLC_DIVE_HIT_RADIUS, ids, MAX_AGENTS);
    for (int i = 0; i < cnt; i++) {
        int tid = ids[i];
        const Agent *v = Entity_GetAgent(tid);
        if (!Xdlc_CanHit(owner, tid, v)) continue;
        Entity_ApplyDamageFrom(tid, owner, XDLC_DIVE_BEAT_DMG, cast->damageScale, (Vector3){ 0.0f, 0.0f, 0.0f });
        Xdlc_ApplyBurn(owner, tid, 2.0f, kXdlcMoves[XDLC_LUU_TINH].burnSecs);
    }
}

static void Xdlc_StartLuuTinhDive(XdlcCast *cast, int owner)
{
    Skill_RequestAnim(owner, "punch_combo", XDLC_DIVE_ACTIVE_SECS);
    cast->diveBeatsFired  = 0;
    cast->afterimageTimer = 0.0f;

    VFX_MeteorDiveConeConfig mc = VFX_MeteorDiveCone_DefaultConfig();
    mc.material     = VC_MAT_FIRE;
    mc.length       = 2.40f;
    mc.radius       = 0.92f;
    mc.density      = 1.24f;
    mc.emissionGain = 2.80f;
    mc.swirlSpeed   = 2.65f;
    mc.seed         = (float)(cast->seed % 97u) * 0.23f;
    Vector3 tipPos  = Vector3Add(cast->apexPos, Vector3Scale(cast->diveDir, 0.55f));
    cast->diveConeHandle = VFX_MeteorDiveCone_SpawnEx(tipPos, cast->diveDir, &mc, XDLC_DIVE_ACTIVE_SECS + 0.10f);
}

static void Xdlc_TouchdownLuuTinh(XdlcCast *cast, int owner)
{
    Xdlc_StopTrails2(cast->handTrail, false);
    if (cast->diveConeHandle > 0) {
        VFX_MeteorDiveCone_Stop(cast->diveConeHandle);
        cast->diveConeHandle = 0;
    }

    Vector3 slamPt = Xdlc_AtGround(cast->landingPos, 0.06f);
    Skill_RequestAnim(owner, "falling_to_landing", XDLC_DIVE_RECOV_SECS);

    /* Radial molten basalt lava crater + Fireball burst + Solar Inferno shockwave */
    VFX_EarthCrackConfig cr = VFX_EarthCrack_DefaultConfig();
    VFX_EarthCrack_ApplyPreset(&cr, VFX_EARTH_CRACK_PRESET_MOLTEN_VEINS);
    VFX_EarthCrack_ApplyStyle(&cr, VFX_EARTH_CRACK_STYLE_MOLTEN_BASALT);
    cr.radialBranchCount = 7;
    cr.spreadDuration    = 0.18f;
    cr.holdDuration      = 1.15f;
    cr.fadeDuration      = 0.65f;
    cr.seed              = (int)(cast->seed % 997u);
    cast->crackHandle    = VFX_ComposeEarthCrackRadial(slamPt, 2.55f, &cr);

    Xdlc_SpawnSolarShockwave(Vector3Add(slamPt, (Vector3){ 0.0f, 0.04f, 0.0f }),
                             (Vector3){ 0.0f, 1.0f, 0.0f }, 2.75f, 0.36f, VFX_SHOCKWAVE_SHAPE_VOLUMETRIC);
    VFX_ComposeFireballBurst(Vector3Add(slamPt, (Vector3){ 0.0f, 0.24f, 0.0f }), VC_MAT_FIRE, 0.92f, 0.98f);
    cast->palmQiHandle = VFX_ComposePalmQiImpact(slamPt, cast->aim, VC_MAT_FIRE, GAS_PRIORITY_CAST);
    VFX_ComposeEmberBurst(Vector3Add(slamPt, (Vector3){ 0.0f, 0.22f, 0.0f }),
                          (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_FIRE, 1.40f, 1.0f);
    VFXLight_Spawn(Vector3Add(slamPt, (Vector3){ 0.0f, 0.85f, 0.0f }),
                   kSolarGlow, 4.8f, 0.32f, VFX_PRIORITY_HIGH_ULTIMATE);
    PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);

    if (cast->visualOnly) return;
    float stunSecs = Xdlc_EffectAmount(XDLC_LUU_TINH, VH_FX_STUN);
    float kb       = Xdlc_EffectAmount(XDLC_LUU_TINH, VH_FX_KB);
    float burnFull = Xdlc_EffectAmount(XDLC_LUU_TINH, VH_FX_BURN);

    int ids[MAX_AGENTS];
    int cnt = Entity_GetNearbyTargets(cast->landingPos, XDLC_DIVE_HIT_RADIUS, ids, MAX_AGENTS);
    bool hitAny = false;
    bool consumedMajor = false;
    for (int i = 0; i < cnt; i++) {
        int tid = ids[i];
        const Agent *v = Entity_GetAgent(tid);
        if (!Xdlc_CanHit(owner, tid, v)) continue;
        float mult = 1.0f;
        if (!consumedMajor) {
            consumedMajor = VoHoc_OnLuuTinhConsume(owner, tid, s_skillIds[XDLC_LUU_TINH],
                                                   s_skillIds[XDLC_DIEM_CHUONG], &mult);
        }
        Vector3 outDir = Vector3Normalize(Xdlc_FlatDelta(cast->landingPos, v->position));
        if (Vector3LengthSqr(outDir) < 1e-4f) outDir = cast->aim;
        Entity_ApplyDamageFrom(tid, owner, XDLC_DIVE_SLAM_DMG * mult, cast->damageScale,
                               Vector3Scale(outDir, kb));
        Xdlc_ApplyBurn(owner, tid, burnFull, kXdlcMoves[XDLC_LUU_TINH].burnSecs);
        Entity_ApplyStun(tid, stunSecs);
        hitAny = true;
    }
    if (hitAny) TimeFX_Hitstop(0.055f, 0.12f);
}

/* ── Move 6: Xích Viêm Hộ Tâm — 3 Orbiting Solar-Flare Satellites (Zero Dome!) ─ */
static void Xdlc_ReleaseHoTam(XdlcCast *cast, int owner)
{
    const Agent *agent = Entity_GetAgent(owner);
    Vector3 pos = Xdlc_OwnerAlive(agent) ? agent->position : cast->origin;
    Vector3 ctr = { pos.x, pos.y + 1.02f, pos.z };

    VFX_SolarOrbitFlaresConfig oc = VFX_SolarOrbitFlares_DefaultConfig();
    oc.radius      = 0.98f;
    oc.ribbonWidth = 0.24f;
    oc.orbitSpeed  = 5.8f;
    oc.seed        = (float)(cast->seed % 97u) * 0.19f;
    cast->orbitHandle       = VFX_SolarOrbitFlares_SpawnEx(ctr, &oc, XDLC_SHIELD_SECS);
    cast->deflectsRemaining = 1;
    VFXLight_Spawn(ctr, kSolarGlow, 2.2f, 0.22f, VFX_PRIORITY_LOW);
    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);

    if (cast->visualOnly) return;
    Entity_AddShield(owner, Xdlc_EffectAmount(XDLC_HO_TAM, VH_FX_SHIELD), XDLC_SHIELD_SECS);
    Entity_Cleanse(owner);
    Entity_AddModifier(owner, 1.35f, 4.0f);
}

/* ── Move 7: Dương Viêm Tụ Khí — Single-Field GuidedMotion Solar Qi Vortex ── */
static void Xdlc_PulseTuKhi(XdlcCast *cast, int owner)
{
    float rad = kXdlcMoves[XDLC_TU_KHI].radius;

    /* Collapsing inward Solar Inferno disc + compact center ember lift (zero extra MotionField!) */
    VFX_ShockwaveDesc sw = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_SOLAR_INFERNO);
    sw.shape     = VFX_SHOCKWAVE_SHAPE_DISC;
    sw.inward    = true;
    sw.intensity = 1.05f;
    sw.thickness = 0.72f;
    VFX_SpawnShockwaveEx(Vector3Add(cast->center, (Vector3){ 0.0f, 0.08f, 0.0f }),
                         (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_FIRE, rad, 0.52f, &sw);

    VFX_ComposeEmberBurst(Vector3Add(cast->center, (Vector3){ 0.0f, 0.22f, 0.0f }),
                          (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_FIRE, 0.68f, 0.60f);
    VFXLight_Spawn(Vector3Add(cast->center, (Vector3){ 0.0f, 0.85f, 0.0f }),
                   kSolarGlow, 3.2f, 0.35f, VFX_PRIORITY_LOW);
    if (cast->visualOnly) return;

    const Agent *caster = Entity_GetAgent(owner);
    if (!Xdlc_OwnerAlive(caster)) return;
    float manaPerPulse = Xdlc_EffectAmount(XDLC_TU_KHI, VH_FX_MANA) / (float)XDLC_ZONE_PULSES;
    float cdrPerPulse  = Xdlc_EffectAmount(XDLC_TU_KHI, VH_FX_CDR)  / (float)XDLC_ZONE_PULSES;
    float burnPerPulse = Xdlc_EffectAmount(XDLC_TU_KHI, VH_FX_BURN) / (float)XDLC_ZONE_PULSES;

    int ids[MAX_AGENTS];
    int cnt = Entity_GetNearbyTargets(cast->center, rad, ids, MAX_AGENTS);
    for (int i = 0; i < cnt; i++) {
        int tid = ids[i];
        const Agent *a = Entity_GetAgent(tid);
        if (!Xdlc_OwnerAlive(a)) continue;
        if (tid == owner || (caster->team != TEAM_NEUTRAL && a->team == caster->team)) {
            Entity_RestoreMana(tid, manaPerPulse);
            Entity_AddModifier(tid, 1.25f, 1.25f);
            SkillManager_ReduceAgentCooldowns(tid, cdrPerPulse);
        } else if (Entity_CanDamageTarget(owner, tid)) {
            Xdlc_ApplyBurn(owner, tid, burnPerPulse, 2.0f);
        }
    }
}

static void Xdlc_ReleaseTuKhi(XdlcCast *cast, int owner)
{
    cast->center = Xdlc_AtGround(cast->origin, 0.04f);
    float rad = kXdlcMoves[XDLC_TU_KHI].radius;
    float emitSecs = kXdlcMoves[XDLC_TU_KHI].activeSecs - 0.35f;
    Vector3 ringCtr = Vector3Add(cast->center, (Vector3){ 0.0f, 0.26f, 0.0f });

    /* Swirling inward ground solar-ember cauldron */
    VFX_InkSpreadConfig ink = VFX_InkSpread_DefaultConfig();
    ink.variant  = VFX_INK_SOLAR_EMBER;
    ink.radius   = rad * 0.96f;
    ink.density  = 0.62f;
    ink.emission = 1.25f;
    ink.inward   = true;
    ink.seed     = (float)(cast->seed % 97u) * 0.29f;
    VFX_InkSpread_SpawnEx(cast->center, &ink, kXdlcMoves[XDLC_TU_KHI].activeSecs);

    /* ONE single coherent inward-spiraling CONVERGE field (zero conflicting fields!) */
    {
        VFX_GuidedMotionConfig gm = VFX_GuidedMotion_DefaultConfig();
        gm.source           = ringCtr;
        gm.target           = Vector3Add(ringCtr, (Vector3){ 0.0f, 1.0f, 0.0f });
        gm.output           = VFX_GUIDED_BOTH;
        gm.motionPattern    = VFX_GUIDED_CONVERGE;
        gm.guidancePreset   = GUIDE_TIGHT;
        gm.emissionShape    = VFX_GUIDED_SOURCE_RING;
        gm.despawnAtCenter  = true;
        gm.material         = VC_MAT_FIRE;
        gm.particleStyle    = VFX_GUIDED_PARTICLE_FLAME_PUFF_SHADER;
        gm.trailStyle       = VFX_GUIDED_TRAIL_DRAGON;
        gm.trailAlign       = VFX_GUIDED_TRAIL_ALIGN_RADIAL;
        gm.formationRadius  = rad * 0.78f;
        gm.guideRadius      = rad + 0.60f;
        gm.count            = 200;
        gm.particleRadius   = 0.30f;
        gm.particleLifetime = 0.95f;
        gm.trailCount       = 24;
        gm.trailLength      = 1.05f;
        gm.trailWidth       = 0.10f;
        gm.trailNodes       = 20;
        gm.emitDuration     = emitSecs;
        gm.duration         = kXdlcMoves[XDLC_TU_KHI].activeSecs;
        gm.speed            = 3.4f;
        gm.swirlSpeed       = 3.2f;
        gm.turbulenceSpeed  = 0.25f;
        gm.gravityScale     = 0.0f;
        cast->guidedFields[0] = VFX_ComposeGuidedMotionEx(&gm);
    }

    cast->pulses = 1;
    Xdlc_PulseTuKhi(cast, owner);
    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
}

/* ── Abort & Lifecycle Hooks ─────────────────────────────────────────────── */
static void Xdlc_AbortWindup(XdlcMove move, int owner)
{
    if (owner < 0 || owner >= MAX_AGENTS) return;
    XdlcCast *cast = &s_casts[move][owner];
    if (cast->phase == XDLC_PHASE_WINDUP || (move == XDLC_LUU_TINH && cast->phase == XDLC_PHASE_ACTIVE)) {
        Xdlc_ClearCast(cast, owner, false);
    }
}

static bool Xdlc_HasActive(XdlcMove move, int owner)
{
    return owner >= 0 && owner < MAX_AGENTS && s_casts[move][owner].phase != XDLC_PHASE_INACTIVE;
}

#define XDLC_LIFECYCLE_HOOKS(name, move) \
    static void Abort##name(int owner) { Xdlc_AbortWindup(move, owner); } \
    static bool Active##name(int owner) { return Xdlc_HasActive(move, owner); }
XDLC_LIFECYCLE_HOOKS(DiemChuong, XDLC_DIEM_CHUONG)
XDLC_LIFECYCLE_HOOKS(XungThien,  XDLC_XUNG_THIEN)
XDLC_LIFECYCLE_HOOKS(PhanChuong, XDLC_PHAN_CHUONG)
XDLC_LIFECYCLE_HOOKS(LietDiem,   XDLC_LIET_DIEM)
XDLC_LIFECYCLE_HOOKS(LuuTinh,    XDLC_LUU_TINH)
XDLC_LIFECYCLE_HOOKS(HoTam,      XDLC_HO_TAM)
XDLC_LIFECYCLE_HOOKS(TuKhi,      XDLC_TU_KHI)
#undef XDLC_LIFECYCLE_HOOKS

void Xdlc_Init(XdlcMove move)
{
    static void (*const abortFns[XDLC_MOVE_COUNT])(int) = {
        AbortDiemChuong, AbortXungThien, AbortPhanChuong, AbortLietDiem,
        AbortLuuTinh, AbortHoTam, AbortTuKhi,
    };
    static bool (*const activeFns[XDLC_MOVE_COUNT])(int) = {
        ActiveDiemChuong, ActiveXungThien, ActivePhanChuong, ActiveLietDiem,
        ActiveLuuTinh, ActiveHoTam, ActiveTuKhi,
    };
    VFX_Fire_Warmup();
    for (int i = 0; i < MAX_AGENTS; i++) Xdlc_ResetSlot(&s_casts[move][i]);

    const XdlcMoveSpec *sp = &kXdlcMoves[move];
    s_defs[move]     = VoHoc_FindByName(sp->name);
    s_skillIds[move] = Skill_GetIndexByName(sp->name);
    const VoHocSkillDef *def = s_defs[move];
    int id = s_skillIds[move];
    if (!def || id < 0) return;

    RegisterSkillManaCost(id, def->mana);
    RegisterSkillCooldown(id, def->cooldown);
    float animActive = (move == XDLC_XUNG_THIEN) ? 0.22f :
                       (move == XDLC_HO_TAM)     ? 0.24f :
                       (move == XDLC_TU_KHI)     ? 0.22f :
                       (move == XDLC_LUU_TINH)   ? 0.02f : sp->activeSecs;
    RegisterSkillCastAnimSeconds(id, def->castSecs + animActive + ((move == XDLC_LUU_TINH) ? 0.0f : sp->recoverySecs));
    RegisterSkillAbort(id, abortFns[move]);
    RegisterSkillLifecycleQuery(id, activeFns[move]);
}

void Xdlc_Cast(XdlcMove move, int owner, Vector3 start, Vector3 target)
{
    if (owner < 0 || owner >= MAX_AGENTS || !s_defs[move]) return;
    XdlcCast *cast = &s_casts[move][owner];
    if (cast->phase != XDLC_PHASE_INACTIVE && cast->phase != XDLC_PHASE_RECOVERY) return;
    Xdlc_ReleaseHandles(cast, owner, false);

    const Agent *agent = Entity_GetAgent(owner);
    bool visualOnly = SkillManager_IsFreeCast() || !Xdlc_OwnerAlive(agent);
    Vector3 origin  = Xdlc_OwnerAlive(agent) ? agent->position : Xdlc_AtGround(start, 0.0f);
    Vector3 delta   = Xdlc_FlatDelta(origin, target);
    float dist      = Vector3Length(delta);
    float yaw       = agent ? agent->facingYaw : 0.0f;
    Vector3 aim     = dist > 0.01f ? Vector3Scale(delta, 1.0f / dist)
                                   : (Vector3){ sinf(yaw), 0.0f, cosf(yaw) };
    float aimYaw    = atan2f(aim.x, aim.z);

    Xdlc_ResetSlot(cast);
    cast->phase       = XDLC_PHASE_WINDUP;
    cast->origin      = origin;
    cast->aim         = aim;
    cast->yaw         = aimYaw;
    cast->damageScale = 1.0f;
    cast->visualOnly  = visualOnly;
    cast->seed        = (unsigned int)GetRandomValue(1, 65535);

    VFX_VolumeTrailPreset wakePreset = (move == XDLC_LUU_TINH)
        ? VFX_VOLUME_TRAIL_SOLAR_METEOR
        : VFX_VOLUME_TRAIL_EMBER_WAKE;
    float wakeScale = (move == XDLC_LUU_TINH) ? 0.92f : 0.62f;
    Vector3 rHand = Xdlc_SampleHandPos(owner, cast, true, 0.0f, 0.0f);
    cast->handXf[0]    = MatrixTranslate(rHand.x, rHand.y, rHand.z);
    cast->handTrail[0] = VFX_VolumeTrail_Spawn(wakePreset, rHand, aim, &cast->handXf[0], wakeScale);
    if (kXdlcMoves[move].dualHandWake) {
        Vector3 lHand = Xdlc_SampleHandPos(owner, cast, false, 0.0f, 0.0f);
        cast->handXf[1]    = MatrixTranslate(lHand.x, lHand.y, lHand.z);
        cast->handTrail[1] = VFX_VolumeTrail_Spawn(wakePreset, lHand, aim, &cast->handXf[1], wakeScale);
    }

    if (move == XDLC_DIEM_CHUONG) {
        /* Backward foot jet sparks initiating the 1.6m rocket-step lunge */
        VFX_ComposeEmberBurst(Xdlc_AtGround(origin, 0.14f), Vector3Negate(aim), VC_MAT_FIRE, 0.85f, 0.88f);
    } else if (move == XDLC_XUNG_THIEN || move == XDLC_PHAN_CHUONG || move == XDLC_HO_TAM) {
        Xdlc_SpawnGatherRibbons(rHand, 1.10f);
    } else if (move == XDLC_LIET_DIEM) {
        /* C9 Physical Telegraph: glowing molten basalt fissure racing from caster's feet to target over 0.66s! */
        float reach  = Clamp(dist, 2.2f, kXdlcMoves[XDLC_LIET_DIEM].reach);
        cast->center = Xdlc_AtGround(Vector3Add(origin, Vector3Scale(aim, reach)), 0.04f);
        VFX_EarthCrackConfig cr = VFX_EarthCrack_DefaultConfig();
        VFX_EarthCrack_ApplyPreset(&cr, VFX_EARTH_CRACK_PRESET_MOLTEN_VEINS);
        VFX_EarthCrack_ApplyStyle(&cr, VFX_EARTH_CRACK_STYLE_MOLTEN_BASALT);
        cr.spreadDuration = s_defs[move]->castSecs;
        cr.holdDuration   = 0.85f;
        cr.fadeDuration   = 0.65f;
        cr.seed           = (int)(cast->seed % 997u);
        cast->crackHandle = VFX_ComposeEarthCrackAB(Xdlc_AtGround(origin, 0.04f), cast->center, 0.55f, &cr);
        PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
    } else if (move == XDLC_LUU_TINH) {
        float clampedDist = Clamp(dist, XDLC_DIVE_MIN_DIST, XDLC_DIVE_MAX_DIST);
        Vector3 landXZ = Vector3Add(origin, Vector3Scale(aim, clampedDist));
        cast->landingPos = Xdlc_AtGround(landXZ, 0.0f);

        float apexHoriz = fmaxf(clampedDist - 1.75f, 0.45f);
        Vector3 apexXZ  = Vector3Add(origin, Vector3Scale(aim, apexHoriz));
        float apexBaseY = fmaxf(origin.y, cast->landingPos.y);
        cast->apexPos   = (Vector3){ apexXZ.x, apexBaseY + XDLC_DIVE_APEX_HEIGHT, apexXZ.z };
        cast->diveDir   = Vector3Normalize(Vector3Subtract(
            Vector3Add(cast->landingPos, (Vector3){ 0.0f, 0.55f, 0.0f }), cast->apexPos));
        cast->poseActive = true;

        /* Takeoff jet-thrust sparks + crisp downward launch plume */
        VFX_InkSpreadConfig takeoff = VFX_InkSpread_DefaultConfig();
        takeoff.variant  = VFX_INK_SOLAR_EMBER;
        takeoff.radius   = 1.55f;
        takeoff.emission = 0.95f;
        VFX_InkSpread_SpawnEx(Xdlc_AtGround(origin, 0.05f), &takeoff, 0.32f);
        VFX_ComposeEmberBurst(Xdlc_AtGround(origin, 0.14f), (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_FIRE, 1.20f, 0.95f);
        PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
    }

    float animDur = (move == XDLC_LUU_TINH)
        ? (s_defs[move]->castSecs + 0.02f)
        : Skill_GetCastAnimSeconds(s_skillIds[move]);
    Skill_RequestAnim(owner, kXdlcMoves[move].animation, animDur);
}

void Xdlc_Update(XdlcMove move, float dt)
{
    const XdlcMoveSpec *sp = &kXdlcMoves[move];
    if (!s_defs[move] || !(dt > 0.0f)) return;

    for (int owner = 0; owner < MAX_AGENTS; owner++) {
        XdlcCast *cast = &s_casts[move][owner];
        if (cast->clapTimer > 0.0f) cast->clapTimer = fmaxf(0.0f, cast->clapTimer - dt);
        if (cast->phase == XDLC_PHASE_INACTIVE) continue;

        if (move == XDLC_LUU_TINH) {
            for (int b = 0; b < XDLC_DIVE_BEATS; b++) {
                if (!cast->diveBolts[b].active) continue;
                cast->diveBolts[b].elapsed += dt;
                if (cast->diveBolts[b].elapsed >= cast->diveBolts[b].duration) {
                    cast->diveBolts[b].active = false;
                }
            }
        }

        const Agent *agent = Entity_GetAgent(owner);
        if (!cast->visualOnly && !Xdlc_OwnerAlive(agent)) {
            Xdlc_ClearCast(cast, owner, false);
            continue;
        }

        cast->time += dt;

        /* ── PHASE 1: WINDUP (Khởi thế) ── */
        if (cast->phase == XDLC_PHASE_WINDUP) {
            if (!cast->visualOnly && (Entity_IsStunned(owner) || Entity_IsFrozen(owner) ||
                                      Entity_IsSilenced(owner) || agent->dashTimer > 0.0f)) {
                Xdlc_ClearCast(cast, owner, false);
                continue;
            }
            if (!cast->visualOnly && agent->lastCastSkillIndex == s_skillIds[move] &&
                agent->lastCastDamageScale > 0.0f) {
                cast->damageScale = agent->lastCastDamageScale;
            }

            /* Move 1: 1.6m forward rocket-step lunge during windup */
            if (move == XDLC_DIEM_CHUONG && !cast->visualOnly && Xdlc_OwnerAlive(agent) &&
                cast->lungeApplied < XDLC_LUNGE_DISTANCE) {
                float frac = Clamp(cast->time / s_defs[move]->castSecs, 0.0f, 1.0f);
                float want = XDLC_LUNGE_DISTANCE * Xdlc_SmoothStep01(frac);
                float step = want - cast->lungeApplied;
                if (step > 0.0f) {
                    Vector3 np = Vector3Add(agent->position, Vector3Scale(cast->aim, step));
                    float gY = MapManager_GetGroundHeightAt(np.x, np.z);
                    if (gY > -1000.0f) np.y = gY;
                    Entity_SetPosition(owner, np);
                    cast->lungeApplied = want;
                }
            }

            float curPitch = 0.0f;
            if (move == XDLC_LUU_TINH) {
                float u = Clamp(cast->time / s_defs[move]->castSecs, 0.0f, 1.0f);
                float horizU = Xdlc_SmoothStep01(u);
                float vertU  = 1.0f - (1.0f - u) * (1.0f - u);
                Vector3 pos = {
                    Lerp(cast->origin.x, cast->apexPos.x, horizU),
                    Lerp(cast->origin.y, cast->apexPos.y, vertU),
                    Lerp(cast->origin.z, cast->apexPos.z, horizU),
                };
                float flipU = Clamp((u - 0.72f) / 0.28f, 0.0f, 1.0f);
                curPitch = Lerp(-18.0f * DEG2RAD, XDLC_DIVE_PITCH_RAD, Xdlc_SmoothStep01(flipU));

                SkillAgentPoseOverride pose = {
                    .active       = true,
                    .overridePos  = true,
                    .position     = pos,
                    .yawRadians   = cast->yaw,
                    .pitchRadians = curPitch,
                    .rollRadians  = 0.0f,
                    .pivotY       = XDLC_DIVE_PIVOT_Y,
                };
                Skill_SetAgentPoseOverride(owner, &pose);
                Entity_SetPosition(owner, pos);
                Entity_SetFacingYaw(owner, cast->yaw);
            }

            Vector3 rHand = Xdlc_SampleHandPos(owner, cast, true, curPitch, XDLC_DIVE_PIVOT_Y);
            cast->handXf[0] = MatrixTranslate(rHand.x, rHand.y, rHand.z);
            if (sp->dualHandWake) {
                Vector3 lHand = Xdlc_SampleHandPos(owner, cast, false, curPitch, XDLC_DIVE_PIVOT_Y);
                cast->handXf[1] = MatrixTranslate(lHand.x, lHand.y, lHand.z);
            }

            if (cast->time < s_defs[move]->castSecs) continue;

            cast->phase = XDLC_PHASE_ACTIVE;
            cast->time  = 0.0f;
            if (Xdlc_OwnerAlive(agent) && move != XDLC_LUU_TINH) {
                cast->origin = agent->position;
            }
            if (move != XDLC_LUU_TINH) Xdlc_StopTrails2(cast->handTrail, false);

            switch (move) {
                case XDLC_DIEM_CHUONG: Xdlc_ReleaseDiemChuong(cast, owner); break;
                case XDLC_XUNG_THIEN:  Xdlc_ReleaseXungThien(cast, owner);  break;
                case XDLC_PHAN_CHUONG: Xdlc_ReleasePhanChuong(cast, owner); break;
                case XDLC_LIET_DIEM:   Xdlc_ReleaseLietDiem(cast, owner);   break;
                case XDLC_LUU_TINH:    Xdlc_StartLuuTinhDive(cast, owner);  break;
                case XDLC_HO_TAM:      Xdlc_ReleaseHoTam(cast, owner);      break;
                case XDLC_TU_KHI:      Xdlc_ReleaseTuKhi(cast, owner);      break;
                default: break;
            }
            continue;
        }

        /* ── PHASE 2: ACTIVE (Phát kình) ── */
        if (cast->phase == XDLC_PHASE_ACTIVE) {
            if (move == XDLC_XUNG_THIEN) {
                Xdlc_UpdateXungThienRings(cast, owner);
                continue;
            }
            if (move == XDLC_PHAN_CHUONG) {
                Xdlc_UpdatePhanChuongJet(cast, owner);
            } else if (move == XDLC_LIET_DIEM) {
                static const float kGeyserTimes[XDLC_GEYSER_COUNT] = { 0.00f, 0.09f, 0.18f };
                while (cast->geysersFired < XDLC_GEYSER_COUNT &&
                       cast->time >= kGeyserTimes[cast->geysersFired]) {
                    Xdlc_FireSingleGeyser(cast, cast->geysersFired);
                    cast->geysersFired++;
                }
            } else if (move == XDLC_LUU_TINH) {
                float r = Clamp(cast->time / XDLC_DIVE_ACTIVE_SECS, 0.0f, 1.0f);
                float u = 0.32f * r + 0.68f * r * r;
                Vector3 endHover = Vector3Add(cast->landingPos, (Vector3){ 0.0f, 0.75f, 0.0f });
                Vector3 pos = Vector3Lerp(cast->apexPos, endHover, u);

                SkillAgentPoseOverride pose = {
                    .active       = true,
                    .overridePos  = true,
                    .position     = pos,
                    .yawRadians   = cast->yaw,
                    .pitchRadians = XDLC_DIVE_PITCH_RAD,
                    .rollRadians  = 0.0f,
                    .pivotY       = XDLC_DIVE_PIVOT_Y,
                };
                Skill_SetAgentPoseOverride(owner, &pose);
                Entity_SetPosition(owner, pos);
                Entity_SetFacingYaw(owner, cast->yaw);

                if (cast->diveConeHandle > 0) {
                    Vector3 tipPos = Vector3Add(pos, Vector3Scale(cast->diveDir, 0.62f));
                    VFX_MeteorDiveCone_UpdateTransform(cast->diveConeHandle, tipPos, cast->diveDir);
                }
                Vector3 rHand = Xdlc_SampleHandPos(owner, cast, true, XDLC_DIVE_PITCH_RAD, XDLC_DIVE_PIVOT_Y);
                Vector3 lHand = Xdlc_SampleHandPos(owner, cast, false, XDLC_DIVE_PITCH_RAD, XDLC_DIVE_PIVOT_Y);
                cast->handXf[0] = MatrixTranslate(rHand.x, rHand.y, rHand.z);
                cast->handXf[1] = MatrixTranslate(lHand.x, lHand.y, lHand.z);

                cast->afterimageTimer += dt;
                if (cast->afterimageTimer >= 0.045f) {
                    cast->afterimageTimer = 0.0f;
                    Xdlc_SpawnDiveAfterimage(pos, cast->yaw, XDLC_DIVE_PITCH_RAD);
                }

                static const float kBeatTimes[XDLC_DIVE_BEATS] = { 0.04f, 0.14f, 0.24f, 0.34f, 0.44f };
                while (cast->diveBeatsFired < XDLC_DIVE_BEATS &&
                       cast->time >= kBeatTimes[cast->diveBeatsFired]) {
                    Xdlc_FireDivePalmBeat(cast, owner, cast->diveBeatsFired);
                    cast->diveBeatsFired++;
                }

                if (cast->time >= XDLC_DIVE_ACTIVE_SECS) {
                    cast->phase = XDLC_PHASE_RECOVERY;
                    cast->time  = 0.0f;
                    Xdlc_TouchdownLuuTinh(cast, owner);
                }
                continue;
            } else if (move == XDLC_HO_TAM) {
                Vector3 pos = Xdlc_OwnerAlive(agent) ? agent->position : cast->origin;
                Vector3 ctr = { pos.x, pos.y + 1.02f, pos.z };
                if (cast->orbitHandle > 0) VFX_SolarOrbitFlares_SetCenter(cast->orbitHandle, ctr);

                if (!cast->visualOnly && cast->deflectsRemaining > 0 && cast->time <= XDLC_DEFLECT_WINDOW) {
                    int blocked = Combat_DeflectProjectilesInRadius(ctr, 1.85f, owner);
                    if (blocked > 0) {
                        cast->deflectsRemaining--;
                        if (cast->orbitHandle > 0) VFX_SolarOrbitFlares_TriggerIntercept(cast->orbitHandle, ctr);
                        cast->clapPos   = ctr;
                        cast->clapTimer = 0.16f;
                        PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);
                    }
                }
            } else if (move == XDLC_TU_KHI) {
                int wantPulses = 1 + (int)(cast->time / XDLC_ZONE_PULSE_SECS);
                if (wantPulses > XDLC_ZONE_PULSES) wantPulses = XDLC_ZONE_PULSES;
                while (cast->pulses < wantPulses) {
                    cast->pulses++;
                    Xdlc_PulseTuKhi(cast, owner);
                }
            }

            if (cast->time >= sp->activeSecs) {
                Xdlc_StopTrails2(cast->skidTrail, false);
                Xdlc_StopGuidedFields(cast);
                if (cast->orbitHandle > 0) {
                    VFX_SolarOrbitFlares_Stop(cast->orbitHandle);
                    cast->orbitHandle = 0;
                }
                cast->phase = XDLC_PHASE_RECOVERY;
                cast->time  = 0.0f;
            }
            continue;
        }

        /* ── PHASE 3: RECOVERY (Thu thế) ── */
        if (move == XDLC_LUU_TINH && cast->poseActive) {
            float recT = Clamp(cast->time / 0.11f, 0.0f, 1.0f);
            float ease = Xdlc_SmoothStep01(recT);
            float curPitch = Lerp(XDLC_DIVE_PITCH_RAD, 0.0f, ease);
            Vector3 landGround = Xdlc_AtGround(cast->landingPos, 0.0f);
            Vector3 pos = {
                landGround.x,
                Lerp(landGround.y + 0.55f, landGround.y, ease),
                landGround.z
            };
            Entity_SetPosition(owner, pos);
            if (recT < 1.0f) {
                SkillAgentPoseOverride pose = {
                    .active       = true,
                    .overridePos  = true,
                    .position     = pos,
                    .yawRadians   = cast->yaw,
                    .pitchRadians = curPitch,
                    .rollRadians  = 0.0f,
                    .pivotY       = XDLC_DIVE_PIVOT_Y,
                };
                Skill_SetAgentPoseOverride(owner, &pose);
            } else {
                Skill_ClearAgentPoseOverride(owner);
                cast->poseActive = false;
            }
        }

        if (cast->time >= sp->recoverySecs) {
            Xdlc_ClearCast(cast, owner, false);
        }
    }
}

void Xdlc_Draw(XdlcMove move)
{
    Camera3D cam = camera;

    if (move == XDLC_DIEM_CHUONG || move == XDLC_XUNG_THIEN || move == XDLC_HO_TAM) {
        for (int owner = 0; owner < MAX_AGENTS; owner++) {
            const XdlcCast *cast = &s_casts[move][owner];
            if (cast->clapTimer > 0.0f) {
                float p = 1.0f - Clamp(cast->clapTimer / 0.18f, 0.0f, 1.0f);
                VFX_ComposeOpticalFlare(cast->clapPos, 0.45f, 1.85f, 1.15f * (1.0f - p), cam);
                if (move == XDLC_DIEM_CHUONG) {
                    VFX_ComposeVacuumRing(Xdlc_AtGround(cast->clapPos, 0.04f), 1.95f, p);
                }
            }
        }
    }

    if (move == XDLC_XUNG_THIEN) {
        /* Draw twin mirrored spinning FireRingBlade chakrams curving along Bézier scissor arcs */
        for (int owner = 0; owner < MAX_AGENTS; owner++) {
            const XdlcCast *cast = &s_casts[XDLC_XUNG_THIEN][owner];
            if (cast->phase != XDLC_PHASE_ACTIVE) continue;
            float t01 = Clamp(cast->time / XDLC_RING_DURATION, 0.0f, 1.0f);
            for (int i = 0; i < 2; i++) {
                if (!cast->ringActive[i]) continue;
                VFX_FireRingBladeConfig rc = VFX_FireRingBlade_DefaultConfig();
                rc.radius       = 0.86f;
                rc.innerRatio   = 0.36f;
                rc.tiltDeg      = (i == 0) ? 18.0f : -18.0f;
                rc.spinSpeed    = 14.5f;
                rc.spinSign     = (i == 0) ? 1.0f : -1.0f;
                rc.bladeTeeth   = 5.0f;
                rc.density      = 1.24f;
                rc.emissionGain = 2.85f;
                rc.seed         = (float)((cast->seed + (unsigned int)i * 31u) % 97u) * 0.19f;
                VFX_ComposeFireRingBladeEx(cast->ringPos[i], cast->ringVelDir[i], 0.10f + 0.78f * t01, &rc);
            }
        }
    } else if (move == XDLC_LUU_TINH) {
        /* Move 5 EXCLUSIVE: streaking rapid-fire plunging 3D Fire Palm Seals + subtle landing ring */
        for (int owner = 0; owner < MAX_AGENTS; owner++) {
            const XdlcCast *cast = &s_casts[XDLC_LUU_TINH][owner];
            if (cast->phase == XDLC_PHASE_INACTIVE) continue;
            if (cast->phase == XDLC_PHASE_WINDUP) {
                float p = Clamp(cast->time / s_defs[XDLC_LUU_TINH]->castSecs, 0.0f, 1.0f);
                VFX_ComposeVacuumRing(Xdlc_AtGround(cast->landingPos, 0.04f), XDLC_DIVE_HIT_RADIUS + 0.2f, 1.0f - p);
            }
            for (int b = 0; b < XDLC_DIVE_BEATS; b++) {
                const XdlcDivePalmBolt *bolt = &cast->diveBolts[b];
                if (!bolt->active || bolt->duration <= 0.0f) continue;
                float u = Clamp(bolt->elapsed / bolt->duration, 0.0f, 1.0f);
                Vector3 p = Vector3Lerp(bolt->startPos, bolt->endPos, u);
                VFX_PalmSealConfig ps = VFX_PalmSeal_DefaultConfig();
                ps.mode         = VFX_PALM_SEAL_PROJECTILE;
                ps.material     = VC_MAT_FIRE;
                ps.radius       = 0.74f + 0.24f * u;
                ps.cupDepth     = 0.28f;
                ps.density      = 1.25f;
                ps.emissionGain = 2.95f;
                ps.rimWeight    = 1.12f;
                ps.heading      = cast->aim;
                ps.mirrorX      = bolt->mirrorX;
                ps.seed         = (float)((cast->seed + (unsigned int)b * 17u) % 97u) * 0.21f;
                VFX_ComposePalmSealEx(p, bolt->dir, 0.18f + 0.65f * u, &ps);
            }
        }
    }
}

void Xdlc_Unload(XdlcMove move)
{
    for (int owner = 0; owner < MAX_AGENTS; owner++) {
        Xdlc_ClearCast(&s_casts[move][owner], owner, true);
    }
}

bool Xdlc_IsProjectileCoiling(void)
{
    for (int owner = 0; owner < MAX_AGENTS; owner++) {
        const XdlcCast *cast = &s_casts[XDLC_XUNG_THIEN][owner];
        if (cast->phase == XDLC_PHASE_ACTIVE && (cast->ringActive[0] || cast->ringActive[1])) return true;
    }
    return false;
}

int Xdlc_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles)
{
    if (!outProjectiles || maxProjectiles <= 0) return 0;
    int n = 0;
    for (int owner = 0; owner < MAX_AGENTS && n < maxProjectiles; owner++) {
        const XdlcCast *cast = &s_casts[XDLC_XUNG_THIEN][owner];
        if (cast->phase != XDLC_PHASE_ACTIVE) continue;
        for (int i = 0; i < 2 && n < maxProjectiles; i++) {
            if (!cast->ringActive[i]) continue;
            outProjectiles[n++] = (SkillProjectile){
                .position = cast->ringPos[i],
                .radius   = XDLC_RING_RADIUS,
                .active   = true,
            };
        }
    }
    return n;
}

void Xdlc_DeactivateProjectile(int index)
{
    int seen = 0;
    for (int owner = 0; owner < MAX_AGENTS; owner++) {
        XdlcCast *cast = &s_casts[XDLC_XUNG_THIEN][owner];
        if (cast->phase != XDLC_PHASE_ACTIVE) continue;
        for (int i = 0; i < 2; i++) {
            if (!cast->ringActive[i]) continue;
            if (seen == index) {
                Xdlc_DetonateRing(cast, i, cast->ringPos[i]);
                return;
            }
            seen++;
        }
    }
}
