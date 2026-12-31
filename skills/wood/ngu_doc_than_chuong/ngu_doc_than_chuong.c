// =============================================================================
// Ngũ Độc Thần Chưởng (Five-Venom Divine Palm — Wood Martial Art Set)
//
// First-principles martial choreography anchored to the dual-pass / fluid /
// volumetric Core VFX suite:
//   - Live hand-bone trails (mixamorig:RightHand / LeftHand -> VENOM_WAKE)
//   - 3D cupped martial palm seals (VFX_PalmSeal)
//   - Terrain-conforming C9 telegraph & C11 ground miasma (VFX_VenomMiasma)
//   - Multi-instance toxic mist + bioluminescent spores (VFX_VenomSporeCloud)
//   - Surging dark poison smoke pillars (VFX_VOLUME_TRAIL_VENOM_COLUMN)
//   - Unified Độc Mặc & Bích Cổ palette across all 7 moves
// =============================================================================
#include "skills/wood/ngu_doc_than_chuong/ngu_doc_than_chuong.h"
#include "skills/skill_helper.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "combat/combat.h"
#include "core/camera_context.h"
#include "core/composition/visual_composer.h"
#include "core/liquid/liquid_impact.h"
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

#define NDTC_PROJ_SPEED       16.5f
#define NDTC_PROJ_MAX_RANGE   7.2f
#define NDTC_PROJ_RADIUS      0.45f
#define NDTC_FAN_HALF_ANGLE   (40.0f * DEG2RAD)
#define NDTC_CLOSE_HALF_ANGLE (36.0f * DEG2RAD)
#define NDTC_ZONE_PULSES      4
#define NDTC_ZONE_PULSE_SECS  1.0f
#define NDTC_SHIELD_SECS      3.5f
#define NDTC_DEFLECT_WINDOW   0.48f
#define NDTC_LUNGE_DISTANCE   1.10f

typedef struct {
    const char *name;
    const char *animation;
    float reach;
    float radius;
    float activeSecs;
    float recoverySecs;
    float statusSecs;
    bool dualHandWake;
} NdtcMoveSpec;

static const NdtcMoveSpec kNdtcMoves[NDTC_MOVE_COUNT] = {
    [NDTC_XA_ANH]     = { "NDTC_XA_ANH_DOC_CHUONG",      "cross_punch",                    2.1f, 0.00f, 0.20f, 0.14f, 1.5f, false },
    [NDTC_NGO_CONG]   = { "NDTC_NGO_CONG_LIEN_CHUONG",   "standing_1h_magic_attack_03",    7.2f, 0.45f, 0.00f, 0.22f, 2.0f, true  },
    [NDTC_HAT_VI]     = { "NDTC_HAT_VI_QUET_DOC_CHUONG", "wide_arm_spell_casting",         4.6f, 0.00f, 0.28f, 0.24f, 2.5f, false },
    [NDTC_TRI_CHU]    = { "NDTC_TRI_CHU_DOC_CHUONG",     "standing_2h_magic_area_attack_0",6.0f, 2.80f, 0.38f, 0.30f, 3.0f, true  },
    [NDTC_THIEM_THU]  = { "NDTC_THIEM_THU_PHE_TAM",      "standing_2h_magic_attack_02",    2.3f, 1.50f, 0.34f, 0.34f, 3.0f, true  },
    [NDTC_BICH_DOC]   = { "NDTC_BICH_DOC_HO_THAN",       "standing_2h_cast_spell_01",      0.0f, 2.20f, 3.50f, 0.16f, 3.0f, true  },
    [NDTC_THANH_LINH] = { "NDTC_THANH_LINH_TAN_DOC",     "two_hand_spell_casting",         0.0f, 3.20f, 4.00f, 0.20f, 2.5f, true  },
};

typedef enum {
    NDTC_PHASE_INACTIVE = 0,
    NDTC_PHASE_WINDUP,
    NDTC_PHASE_ACTIVE,
    NDTC_PHASE_RECOVERY
} NdtcPhase;

typedef struct {
    NdtcPhase phase;
    float time;
    float lungeApplied;
    Vector3 origin;
    Vector3 center;
    Vector3 aim;
    Vector3 targetPos;
    Vector3 launchPos;
    Vector3 flightDir;
    Vector3 head;
    Vector3 impact;
    float travel;
    float damageScale;
    int pulses;
    int deflectsRemaining;
    uint64_t hits[(MAX_AGENTS + 63) / 64];
    unsigned int seed;
    bool visualOnly;
    bool projectileSubmitted;
    bool projectileEnding;
    bool columnStopped;
    /* Live VFX handles & static transforms (never dangling) */
    Matrix handXf[2];
    Matrix projXf;
    int handTrail[2];
    int projTrail;
    int columnHandle;
    int miasmaHandle;
    int shieldHandle;
    int palmQiHandle;
    float flashTimer;
    Vector3 flashPos;
} NdtcCast;

static NdtcCast s_casts[NDTC_MOVE_COUNT][MAX_AGENTS];
// Exclusive bound, trimmed lazily so aborts and recasts keep owner order.
static int s_ownerEnd[NDTC_MOVE_COUNT];
static const VoHocSkillDef *s_defs[NDTC_MOVE_COUNT];
static int s_skillIds[NDTC_MOVE_COUNT];
static float s_minorBonusIcd[MAX_AGENTS];
static float s_majorBonusIcd[MAX_AGENTS];

/* Unified Five-Venom palette constants (aligned with calibrated VC_MAT_POISON) */
static const Color kVenomBody   = {  28, 118,  48, 255 };
static const Color kVenomGlow   = { 125, 255,  96, 255 };
static const Color kVenomSoft   = { 152, 232, 132, 255 };
static const Color kVenomShadow = {  10,  34,  24, 255 };
static const Color kVenomApex   = { 224, 255, 210, 255 };

static float Ndtc_EffectAmount(NdtcMove move, VoHocFx fx)
{
    const VoHocSkillDef *def = s_defs[move];
    if (!def) return 0.0f;
    for (int i = 0; i < def->fxCount; i++) {
        if (def->fx[i].fx == fx) return def->fx[i].amount;
    }
    return 0.0f;
}

static Vector3 Ndtc_FlatDelta(Vector3 from, Vector3 to)
{
    return (Vector3){ to.x - from.x, 0.0f, to.z - from.z };
}

static Vector3 Ndtc_AtGround(Vector3 p, float yOffset)
{
    float gY = MapManager_GetGroundHeightAt(p.x, p.z);
    if (gY < -1000.0f) gY = p.y;
    return (Vector3){ p.x, gY + yOffset, p.z };
}

static bool Ndtc_OwnerAlive(const Agent *a)
{
    return a && a->active && a->health > 0.0f && !a->sparDefeated;
}

static bool Ndtc_CanHit(int owner, int target, const Agent *victim)
{
    return Ndtc_OwnerAlive(victim) && victim->dodgeGraceTimer <= 0.0f &&
           Entity_CanDamageTarget(owner, target);
}

static bool Ndtc_InFan(const NdtcCast *cast, const Agent *victim, float reach, float cosHalf)
{
    Vector3 delta = Ndtc_FlatDelta(cast->origin, victim->position);
    float dist = Vector3Length(delta);
    if (dist > reach || fabsf(victim->position.y - cast->origin.y) > 1.35f) return false;
    if (dist < 0.05f) return true;
    return Vector3DotProduct(delta, cast->aim) >= dist * cosHalf;
}

/* Sample live skeletal hand bone position with physically accurate fallback */
static Vector3 Ndtc_SampleHandPos(int owner, const NdtcCast *cast, bool rightHand)
{
    const Agent *agent = Entity_GetAgent(owner);
    const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(owner);
    if (Ndtc_OwnerAlive(agent) && anim) {
        Vector3 bonePos = { 0 };
        const char *bone = rightHand ? "mixamorig:RightHand" : "mixamorig:LeftHand";
        if (SkillHelper_GetBoneWorldPos(anim, agent->position, agent->facingYaw,
                                        bone, (Vector3){ 0.0f, 0.08f, 0.0f }, &bonePos)) {
            return bonePos;
        }
    }
    Vector3 base = Ndtc_OwnerAlive(agent) ? agent->position : cast->origin;
    Vector3 side = { -cast->aim.z, 0.0f, cast->aim.x };
    float sideSign = rightHand ? 0.28f : -0.28f;
    Vector3 p = Vector3Add(base, Vector3Scale(cast->aim, 0.36f));
    p = Vector3Add(p, Vector3Scale(side, sideSign));
    p.y += 1.08f;
    return p;
}

static void Ndtc_StopHandTrails(NdtcCast *cast, bool hardKill)
{
    for (int h = 0; h < 2; h++) {
        if (cast->handTrail[h] >= 0) {
            if (hardKill) VFX_KillVolumeTrail(cast->handTrail[h]);
            else VFX_VolumeTrail_Stop(cast->handTrail[h]);
            cast->handTrail[h] = -1;
        }
    }
}

static void Ndtc_ReleaseHandles(NdtcCast *cast, bool hardKill)
{
    Ndtc_StopHandTrails(cast, hardKill);
    if (cast->projTrail >= 0) {
        if (hardKill) VFX_KillVolumeTrail(cast->projTrail);
        else VFX_VolumeTrail_Stop(cast->projTrail);
        cast->projTrail = -1;
    }
    if (cast->columnHandle >= 0) {
        if (hardKill) VFX_KillVolumeTrail(cast->columnHandle);
        else VFX_VolumeTrail_Stop(cast->columnHandle);
        cast->columnHandle = -1;
    }
    if (cast->miasmaHandle >= 0) {
        VFX_VenomMiasma_Kill(cast->miasmaHandle);
        cast->miasmaHandle = -1;
    }
    if (cast->shieldHandle >= 0) {
        if (hardKill) VFX_KillShieldShell(cast->shieldHandle);
        else VFX_ShieldShell_Stop(cast->shieldHandle);
        cast->shieldHandle = -1;
    }
    if (hardKill && cast->palmQiHandle > 0) {
        VFX_KillPalmQiImpact(cast->palmQiHandle);
        cast->palmQiHandle = 0;
    }
}

static void Ndtc_ClearCast(NdtcCast *cast, bool hardKill)
{
    Ndtc_ReleaseHandles(cast, hardKill);
    *cast = (NdtcCast){
        .handTrail = { -1, -1 },
        .projTrail = -1,
        .columnHandle = -1,
        .miasmaHandle = -1,
        .shieldHandle = -1,
    };
}

static void Ndtc_ResetSlot(NdtcCast *cast)
{
    *cast = (NdtcCast){
        .handTrail = { -1, -1 },
        .projTrail = -1,
        .columnHandle = -1,
        .miasmaHandle = -1,
        .shieldHandle = -1,
    };
}

static void Ndtc_SpawnVenomSplash(Vector3 pos, Vector3 normal, Vector3 impulseDir,
                                  float force01, float scale)
{
    LiquidImpactEvent ev = {
        .hitPoint = pos,
        .hitNormal = Vector3LengthSqr(normal) > 1e-5f ? Vector3Normalize(normal) : (Vector3){ 0.0f, 1.0f, 0.0f },
        .impulseDirection = impulseDir,
        .force01 = Clamp(force01, 0.15f, 1.0f),
        .scale = scale,
        .bodyColor = kVenomBody,
        .glowColor = kVenomGlow,
        .softColor = kVenomSoft,
        .forceFieldOnly = true,
        .motionProfile = LIQUID_MOTION_POISON,
    };
    LiquidImpact_SpawnWater(&ev);
}

static void Ndtc_SpawnGatherRibbons(Vector3 pos, float radius, bool vortex)
{
    VFX_RibbonBurstConfig rc = VFX_RibbonBurst_DefaultConfig();
    rc.variant = vortex ? VFX_RIBBON_BURST_VORTEX_CONVERGE : VFX_RIBBON_BURST_CONVERGE;
    rc.trailPreset = TRAIL_PRESET_WOOD_SPIRAL;
    rc.material = VC_MAT_POISON;
    rc.count = vortex ? 14 : 9;
    rc.scale = 0.85f;
    rc.gatherRadius = radius;
    rc.widthScale = 0.72f;
    rc.lifetimeScale = 0.65f;
    VFX_ComposeRibbonBurstEx(pos, &rc);
}

static void Ndtc_SpawnMarkDetonationVfx(Vector3 pos, float spreadRadius)
{
    VFX_VenomSporeConfig sc = VFX_VenomSpore_DefaultConfig();
    sc.radius = 1.45f;
    sc.lobeCount = 8;
    sc.sporeCount = 24;
    sc.emissionGain = 2.65f;
    VFX_VenomSporeCloud_SpawnEx(pos, (Vector3){ 0.0f, 1.0f, 0.0f }, &sc, 0.85f);

    VFX_TaijiMotes_Spawn(pos, 1.50f, 0.72f, VFX_TAIJI_MOTES_VENOM_ICHOR);
    if (spreadRadius > 0.1f) {
        VFX_ShockwaveDesc sd = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_BLOOD);
        sd.shape = VFX_SHOCKWAVE_SHAPE_SPHERE;
        sd.intensity = 1.15f;
        sd.thickness = 0.85f;
        VFX_SpawnShockwaveEx(pos, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_POISON,
                             spreadRadius, 0.34f, &sd);
    }
    VFXLight_Spawn(pos, kVenomGlow, 2.2f, 0.24f, VFX_PRIORITY_LOW);
}

/* Cổ Độc Ấn (3 stacks -> 0.50s Silence + Tiểu Thành mana/poison extension) */
static bool Ndtc_ApplyVenomMark(int owner, int target, int stacks)
{
    if (stacks <= 0) return false;
    const Agent *victim = Entity_GetAgent(target);
    if (!Ndtc_CanHit(owner, target, victim)) return false;

    int totalStacks = Entity_AddMark(target, ELEM_WOOD, stacks, NDTC_VENOM_MARK_STACKS, 5.0f);
    if (totalStacks < NDTC_VENOM_MARK_STACKS) return false;

    Entity_ConsumeMarks(target, ELEM_WOOD);
    Entity_SetMarkImmune(target, ELEM_WOOD, 3.0f);
    Entity_ApplySilence(target, NDTC_VENOM_MARK_SILENCE_SECS);

    Vector3 popPos = { victim->position.x, victim->position.y + 1.0f, victim->position.z };
    Ndtc_SpawnMarkDetonationVfx(popPos, 0.0f);

    int tier = VoHoc_GetAgentSetTier(owner, VH_SET_NGU_DOC_THAN_CHUONG);
    if (tier >= VO_HOC_TIER_MINOR_COUNT && s_minorBonusIcd[owner] <= 0.0f) {
        s_minorBonusIcd[owner] = 6.0f;
        if (s_ownerEnd[NDTC_XA_ANH] <= owner) s_ownerEnd[NDTC_XA_ANH] = owner + 1;
        Entity_RestoreMana(owner, 6.0f);
        if (victim->statuses[STATUS_POISON].duration > 0.0f) {
            Entity_ApplyStatus(target, STATUS_POISON,
                               victim->statuses[STATUS_POISON].potency,
                               victim->statuses[STATUS_POISON].duration + 1.0f, owner);
        }
    }
    return true;
}

static void Ndtc_ApplyHitEffects(NdtcMove move, NdtcCast *cast, int owner, int target)
{
    const Agent *victim = Entity_GetAgent(target);
    if (!Ndtc_CanHit(owner, target, victim)) return;

    /* Tương Sinh Thủy -> Mộc: consuming Water mark adds +1 Cổ Độc Ấn & +0.5s Poison */
    bool waterSynergy = (Entity_ConsumeMarks(target, ELEM_WATER) > 0);
    float bonusPoisonSecs = waterSynergy ? 0.50f : 0.0f;

    float root = Ndtc_EffectAmount(move, VH_FX_ROOT);
    if (root > 0.0f) Entity_ApplyRoot(target, root);

    float poisonDmg = Ndtc_EffectAmount(move, VH_FX_POISON_DMG);
    float poisonDur = Ndtc_EffectAmount(move, VH_FX_POISON_ANTIHEAL);
    if (poisonDur <= 0.0f && poisonDmg > 0.0f) poisonDur = kNdtcMoves[move].statusSecs;
    if (poisonDmg > 0.0f && poisonDur > 0.0f) {
        float finalDur = poisonDur + bonusPoisonSecs;
        Entity_ApplyStatus(target, STATUS_POISON, poisonDmg / poisonDur, finalDur, owner);
        StatusVFX_Attach(target, EFFECT_PRESET_WOOD_BLOOM, finalDur);
    }

    float slowVal = Ndtc_EffectAmount(move, VH_FX_SLOW);
    if (slowVal > 0.0f) {
        float slowDur = kNdtcMoves[move].statusSecs > 0.5f ? kNdtcMoves[move].statusSecs : 2.5f;
        float slowFrac = Clamp(slowVal / slowDur, 0.15f, 0.50f);
        Entity_AddModifier(target, 1.0f - slowFrac, slowDur);
    }

    float weakenVal = Ndtc_EffectAmount(move, VH_FX_WEAKEN);
    if (weakenVal > 0.0f) {
        float weakenDur = kNdtcMoves[move].statusSecs > 0.5f ? kNdtcMoves[move].statusSecs : 3.0f;
        Entity_ApplyStatus(target, STATUS_WEAKEN, weakenVal / weakenDur, weakenDur, owner);
    }

    bool hadPoison = Entity_HasStatus(target, STATUS_POISON);
    int markStacks = (Ndtc_EffectAmount(move, VH_FX_VENOM_MARK) > 0.0f ? 1 : 0) + (waterSynergy ? 1 : 0);
    bool procDetonated = (markStacks > 0) && Ndtc_ApplyVenomMark(owner, target, markStacks);

    /* Đại Thành (7/7) — Vạn Cổ Phệ Tâm on Move 5 finisher */
    if (move == NDTC_THIEM_THU && (hadPoison || procDetonated) &&
        VoHoc_GetAgentSetTier(owner, VH_SET_NGU_DOC_THAN_CHUONG) >= VO_HOC_TIER_MAJOR_COUNT &&
        s_majorBonusIcd[owner] <= 0.0f) {
        s_majorBonusIcd[owner] = 10.0f;
        if (s_ownerEnd[NDTC_XA_ANH] <= owner) s_ownerEnd[NDTC_XA_ANH] = owner + 1;
        int sid = s_skillIds[NDTC_THIEM_THU];
        float rem = SkillManager_GetCooldownRemaining(sid, owner);
        SkillManager_TriggerCooldown(sid, owner, rem * 0.65f);
        Entity_RestoreMana(owner, 6.0f);

        Vector3 burstPt = { victim->position.x, victim->position.y + 0.95f, victim->position.z };
        Ndtc_SpawnMarkDetonationVfx(burstPt, 2.4f);

        int nearby[MAX_AGENTS];
        int n = Entity_GetNearbyTargets(victim->position, 2.4f, nearby, MAX_AGENTS);
        for (int i = 0; i < n; i++) {
            if (nearby[i] == target || nearby[i] == owner) continue;
            Ndtc_ApplyVenomMark(owner, nearby[i], 1);
        }
    }

    if (move == NDTC_XA_ANH || move == NDTC_THIEM_THU) {
        cast->flashTimer = (move == NDTC_THIEM_THU) ? 0.14f : 0.09f;
        cast->flashPos = (Vector3){ victim->position.x, victim->position.y + 1.05f, victim->position.z };
    }
}

static void Ndtc_StrikeTarget(NdtcMove move, NdtcCast *cast, int owner, int target, Vector3 kbDir)
{
    const Agent *victim = Entity_GetAgent(target);
    if (!Ndtc_CanHit(owner, target, victim)) return;
    Vector3 dir = Vector3LengthSqr(kbDir) > 1e-5f
        ? Vector3Normalize(kbDir)
        : Vector3Normalize(Ndtc_FlatDelta(cast->origin, victim->position));
    Vector3 knockback = Vector3Scale(dir, Ndtc_EffectAmount(move, VH_FX_KB));
    Entity_ApplyDamageFrom(target, owner, s_defs[move]->baseDamage, cast->damageScale, knockback);
    Ndtc_ApplyHitEffects(move, cast, owner, target);
}

/* ── Move 1: Xà Ảnh Độc Chưởng — directional shimmering toxic pollen palm ─── */
static void Ndtc_ReleaseXaAnh(NdtcCast *cast, int owner)
{
    Vector3 hand = Ndtc_SampleHandPos(owner, cast, true);
    Vector3 strikePos = Vector3Add(hand, Vector3Scale(cast->aim, 0.20f));
    cast->impact = Vector3Add(cast->origin, Vector3Scale(cast->aim, kNdtcMoves[NDTC_XA_ANH].reach * 0.78f));
    cast->impact.y = hand.y;

    /* 1. Directional toxic pollen spray (Phấn Độc) shooting forward & shimmering in air */
    VFX_PollenConfig pb = VFX_PollenBurst_DefaultConfig();
    pb.variant = VFX_POLLEN_VENOM;
    pb.mode = VFX_POLLEN_CONE;
    pb.radius = 1.95f;
    pb.clusterCount = 38;
    pb.veilDensity = 0.98f;
    pb.emissionGain = 2.25f;
    pb.driftSpeed = 0.75f;
    pb.seed = (float)(cast->seed % 89u) * 0.41f;
    VFX_PollenBurst_SpawnEx(strikePos, cast->aim, &pb, 0.72f);

    /* 2. Crisp wind-snap palm impulse cone */
    VFX_MartialShockConeConfig sc;
    VFX_MartialShockCone_ApplyPreset(&sc, VFX_SHOCKCONE_NEEDLE_FRONT);
    sc.material = VC_MAT_POISON;
    sc.length = 1.75f;
    sc.maxRadius = 0.30f;
    sc.intensity = 0.95f;
    VFX_MartialShockCone_SpawnEx(hand, cast->aim, &sc, 0.18f);

    if (cast->visualOnly) return;

    float reach = kNdtcMoves[NDTC_XA_ANH].reach;
    int ids[MAX_AGENTS];
    int count = Entity_GetNearbyTargets(cast->origin, reach, ids, MAX_AGENTS);
    int bestId = -1;
    float bestDistSq = reach * reach;
    for (int i = 0; i < count; i++) {
        const Agent *v = Entity_GetAgent(ids[i]);
        if (!Ndtc_CanHit(owner, ids[i], v) ||
            !Ndtc_InFan(cast, v, reach, cosf(NDTC_CLOSE_HALF_ANGLE))) continue;
        float d2 = Vector3LengthSqr(Ndtc_FlatDelta(cast->origin, v->position));
        if (d2 <= bestDistSq) { bestDistSq = d2; bestId = ids[i]; }
    }
    if (bestId >= 0) {
        const Agent *v = Entity_GetAgent(bestId);
        Vector3 hitPt = { v->position.x, v->position.y + 1.02f, v->position.z };
        cast->impact = hitPt;
        Ndtc_StrikeTarget(NDTC_XA_ANH, cast, owner, bestId, cast->aim);

        VFX_PollenConfig hitPb = VFX_PollenBurst_DefaultConfig();
        hitPb.variant = VFX_POLLEN_VENOM;
        hitPb.mode = VFX_POLLEN_CLOUD;
        hitPb.radius = 0.85f;
        hitPb.clusterCount = 18;
        hitPb.veilDensity = 0.92f;
        hitPb.emissionGain = 2.05f;
        hitPb.seed = (float)(cast->seed % 73u) * 0.53f;
        VFX_PollenBurst_SpawnEx(hitPt, Vector3Negate(cast->aim), &hitPb, 0.55f);
        Ndtc_SpawnVenomSplash(hitPt, Vector3Negate(cast->aim), cast->aim, 0.36f, 0.78f);
        VFXLight_Spawn(hitPt, kVenomGlow, 1.5f, 0.16f, VFX_PRIORITY_LOW);
    }
}

/* ── Move 2: Ngô Công Liên Chưởng — true 3D perpendicular palm (+ khinh công) ─ */
static void Ndtc_ReleaseNgoCong(NdtcCast *cast, int owner)
{
    Vector3 hand = Ndtc_SampleHandPos(owner, cast, true);
    cast->launchPos = hand;
    cast->head = hand;
    cast->travel = 0.0f;

    /* Compute true 3D flight direction from live hand (grounded or airborne khinh công) */
    Vector3 aimPt = cast->targetPos;
    float gTgt = MapManager_GetGroundHeightAt(aimPt.x, aimPt.z);
    if (gTgt > -1000.0f && aimPt.y <= gTgt + 0.35f) {
        aimPt.y = gTgt + 0.90f;
    }
    if (Vector3Length(Ndtc_FlatDelta(hand, aimPt)) < 0.25f) {
        aimPt = Vector3Add(hand, Vector3Scale(cast->aim, 2.2f));
        if (gTgt > -1000.0f && hand.y > gTgt + 1.50f) {
            aimPt.y = gTgt + 0.25f;
        }
    }
    Vector3 d3 = Vector3Subtract(aimPt, hand);
    cast->flightDir = (Vector3LengthSqr(d3) > 1e-5f) ? Vector3Normalize(d3) : cast->aim;

    cast->projXf = MatrixTranslate(hand.x, hand.y, hand.z);
    cast->projTrail = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_VENOM_WAKE, hand, cast->flightDir, &cast->projXf, 1.05f);

    VFX_MartialShockConeConfig sc;
    VFX_MartialShockCone_ApplyPreset(&sc, VFX_SHOCKCONE_PRESSURE_FRONT);
    sc.material = VC_MAT_POISON;
    sc.length = 1.45f;
    sc.maxRadius = 0.56f;
    VFX_MartialShockCone_SpawnEx(hand, cast->flightDir, &sc, 0.22f);
}

static void Ndtc_DetonateNgoCong(NdtcCast *cast, Vector3 hitPos, bool groundHit)
{
    if (cast->projTrail >= 0) {
        VFX_VolumeTrail_Stop(cast->projTrail);
        cast->projTrail = -1;
    }
    Vector3 dir3 = (Vector3LengthSqr(cast->flightDir) > 1e-5f) ? cast->flightDir : cast->aim;
    Vector3 norm = groundHit ? (Vector3){ 0.0f, 1.0f, 0.0f } : Vector3Negate(dir3);

    VFX_PalmSealConfig ps = VFX_PalmSeal_DefaultConfig();
    ps.mode = VFX_PALM_SEAL_STAMP;
    ps.material = VC_MAT_POISON;
    ps.radius = groundHit ? 1.15f : 0.96f;
    ps.cupDepth = groundHit ? 0.0f : 0.18f;
    ps.spinSpeed = 0.0f;
    ps.pitchTiltDeg = 0.0f;
    ps.heading = cast->aim;
    ps.emissionGain = 2.30f;
    ps.seed = (float)(cast->seed % 101u) * 0.41f;
    VFX_PalmSeal_SpawnEx(hitPos, groundHit ? (Vector3){ 0.0f, 1.0f, 0.0f } : dir3, &ps, 0.32f);

    VFX_VenomSporeConfig sp = VFX_VenomSpore_DefaultConfig();
    sp.radius = 1.25f;
    sp.lobeCount = 8;
    sp.sporeCount = 20;
    sp.directionalBias = 0.40f;
    VFX_VenomSporeCloud_SpawnEx(hitPos, norm, &sp, 0.78f);

    VFX_InkSpreadConfig ink = VFX_InkSpread_DefaultConfig();
    ink.variant = VFX_INK_VENOM_MIASMA;
    ink.radius = 1.35f;
    ink.emission = 0.95f;
    VFX_InkSpread_SpawnNormalEx(hitPos, norm, &ink, 0.42f);

    VFX_TaijiMotes_Spawn(hitPos, 1.35f, 0.65f, VFX_TAIJI_MOTES_VENOM_ICHOR);
    Ndtc_SpawnVenomSplash(hitPos, norm, dir3, 0.62f, 0.95f);
    VFXLight_Spawn(hitPos, kVenomGlow, 2.2f, 0.24f, VFX_PRIORITY_LOW);

    cast->time = 0.0f;
    cast->phase = NDTC_PHASE_RECOVERY;
}

static void Ndtc_UpdateNgoCongFlight(NdtcCast *cast, int owner, float dt)
{
    int instId = s_skillIds[NDTC_NGO_CONG] * 1000 + owner;
    if (cast->projectileSubmitted) {
        const ClashEvent *events = NULL;
        int count = Combat_PeekEvents(&events);
        for (int i = 0; i < count; i++) {
            const ClashEvent *ev = &events[i];
            if (ev->skillInstanceId != instId ||
                ev->outcome == CLASH_A_WINS || ev->outcome == CLASH_PASS_THROUGH) continue;
            if (ev->outcome == CLASH_HIT_AGENT) {
                Ndtc_ApplyHitEffects(NDTC_NGO_CONG, cast, owner, ev->otherAgentId);
            }
            cast->head = ev->clashPoint;
            Ndtc_DetonateNgoCong(cast, ev->clashPoint, false);
            return;
        }
    }
    if (cast->projectileEnding) {
        Ndtc_DetonateNgoCong(cast, cast->head, false);
        return;
    }

    float step = fminf(NDTC_PROJ_SPEED * dt, NDTC_PROJ_RADIUS);
    cast->travel = fminf(NDTC_PROJ_MAX_RANGE, cast->travel + step);
    Vector3 dir3 = (Vector3LengthSqr(cast->flightDir) > 1e-5f) ? cast->flightDir : cast->aim;
    Vector3 next = Vector3Add(cast->launchPos, Vector3Scale(dir3, cast->travel));
    float gY = MapManager_GetGroundHeightAt(next.x, next.z);
    if (gY > -1000.0f) {
        if (dir3.y < -0.05f && next.y <= gY + 0.25f) {
            /* Khinh công downward dive impacted the terrain cleanly */
            next.y = gY + 0.12f;
            cast->head = next;
            cast->projXf = MatrixTranslate(next.x, next.y, next.z);
            Ndtc_DetonateNgoCong(cast, next, true);
            return;
        }
        if (fabsf(dir3.y) <= 0.05f && next.y < gY + 0.55f) {
            next.y = gY + 0.55f;
        }
    }
    cast->head = next;
    cast->projXf = MatrixTranslate(next.x, next.y, next.z);

    cast->projectileSubmitted = !cast->visualOnly &&
        Combat_SubmitProjectile(owner, ELEM_WOOD, next, NDTC_PROJ_RADIUS,
                                s_defs[NDTC_NGO_CONG]->baseDamage, 0.0f, instId);
    cast->projectileEnding = (cast->travel >= NDTC_PROJ_MAX_RANGE);
}

/* ── Move 3: Hạt Vĩ Quét Độc Chưởng — 80° poison smoke/mist/bubble sweep + rising skull ─ */
static void Ndtc_ReleaseHatVi(NdtcCast *cast, int owner)
{
    Vector3 sweepPos = { cast->origin.x, cast->origin.y + 0.95f, cast->origin.z };
    Vector3 side = { -cast->aim.z, 0.0f, cast->aim.x };
    float reach = kNdtcMoves[NDTC_HAT_VI].reach;

    /* 1. Forward 80° hitbox arc silhouette: cupped crescent + directional shockwave */
    VFX_SlashConfig sl = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_JADE_WIND);
    sl.shape = VFX_SLASH_SHAPE_CRESCENT_WAVE;
    sl.origin = sweepPos;
    sl.dir = cast->aim;
    sl.planeNormal = (Vector3){ 0.0f, 1.0f, 0.0f };
    sl.radius = 2.05f;
    sl.width = 0.85f;
    sl.arcDeg = 82.0f;
    sl.range = reach;
    sl.tiltDeg = 6.0f;
    sl.twist = 0.24f;
    sl.duration = kNdtcMoves[NDTC_HAT_VI].activeSecs + 0.06f;
    sl.scale = 1.0f;
    sl.coreColor = kVenomGlow;
    sl.midColor  = kVenomBody;
    sl.edgeColor = kVenomShadow;
    VFX_Slash_Spawn(&sl);

    VFX_ShockwaveDesc sw = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_BLOOD);
    sw.shape = VFX_SHOCKWAVE_SHAPE_VOLUMETRIC;
    sw.arcSpan = 82.0f * DEG2RAD;
    sw.arcForward = cast->aim;
    sw.intensity = 1.10f;
    sw.thickness = 0.92f;
    VFX_SpawnShockwaveEx(Ndtc_AtGround(cast->origin, 0.08f), (Vector3){ 0.0f, 1.0f, 0.0f },
                         VC_MAT_POISON, reach, 0.30f, &sw);

    /* 2. Billowing poison smoke (khói độc): 3 fanned spore plumes + surging forward smoke column */
    static const float kFanAngles[3] = { -26.0f, 0.0f, 26.0f };
    for (int i = 0; i < 3; i++) {
        float a = kFanAngles[i] * DEG2RAD;
        Vector3 ray = Vector3Add(Vector3Scale(cast->aim, cosf(a)), Vector3Scale(side, sinf(a)));
        float dist = (i == 1) ? 1.95f : 1.78f;
        Vector3 plumePos = Ndtc_AtGround(Vector3Add(cast->origin, Vector3Scale(ray, dist)), 0.42f);
        VFX_VenomSporeConfig sp = VFX_VenomSpore_DefaultConfig();
        sp.radius = (i == 1) ? 1.28f : 1.04f;
        sp.lobeCount = (i == 1) ? 9 : 7;
        sp.sporeCount = (i == 1) ? 16 : 10;
        sp.density = 1.12f;
        sp.emissionGain = 1.95f;
        sp.directionalBias = 0.65f;
        sp.seed = (float)((cast->seed + (unsigned int)i * 29u) % 97u) * 0.31f;
        VFX_VenomSporeCloud_SpawnEx(plumePos, ray, &sp, 0.85f);
    }

    Vector3 colPos = Ndtc_AtGround(Vector3Add(cast->origin, Vector3Scale(cast->aim, 0.72f)), 0.24f);
    Vector3 colDir = Vector3Normalize((Vector3){ cast->aim.x, 0.28f, cast->aim.z });
    cast->columnHandle = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_VENOM_COLUMN,
                                               colPos, colDir, NULL, 0.62f);
    cast->columnStopped = false;

    /* 3. Low creeping poison mist (sương mù độc), ground ink stain, & popping toxic bubbles */
    VFX_MistVeilConfig mv;
    VFX_MistVeil_ApplyPreset(&mv, VFX_MIST_PRESET_VENOM_SHROUD);
    mv.radius = 3.85f;
    mv.duration = 1.35f;
    mv.density = 1.35f;
    VFX_ComposeMistVeilConfig(Ndtc_AtGround(cast->origin, 0.06f),
                              Ndtc_AtGround(Vector3Add(cast->origin, Vector3Scale(cast->aim, 3.85f)), 0.06f),
                              &mv);

    VFX_InkSpreadConfig ink = VFX_InkSpread_DefaultConfig();
    ink.variant = VFX_INK_VENOM_MIASMA;
    ink.radius = 2.35f;
    ink.emission = 0.85f;
    VFX_InkSpread_SpawnEx(Ndtc_AtGround(Vector3Add(cast->origin, Vector3Scale(cast->aim, 2.05f)), 0.05f),
                          &ink, 0.68f);

    VFX_VenomBubblesConfig bb = VFX_VenomBubbles_DefaultConfig();
    bb.mode = VFX_VENOM_BUBBLES_CONE;
    bb.radius = 3.85f;
    bb.bubbleCount = 22;
    bb.minSize = 0.08f;
    bb.maxSize = 0.22f;
    bb.riseSpeed = 1.30f;
    bb.density = 1.15f;
    bb.emissionGain = 2.15f;
    bb.seed = (float)(cast->seed % 91u) * 0.43f;
    VFX_VenomBubbles_SpawnEx(Ndtc_AtGround(cast->origin, 0.14f), cast->aim, &bb, 0.95f);

    /* 4. Menacing true 3D toxic skull rising & roaring strictly along cast->aim */
    Vector3 skullPos = Ndtc_AtGround(Vector3Add(cast->origin, Vector3Scale(cast->aim, 2.25f)), 0.72f);
    VFX_VenomSkullConfig sk = VFX_VenomSkull_DefaultConfig();
    sk.mode = VFX_VENOM_SKULL_RISING;
    sk.radius = 1.05f;
    sk.travelDist = 0.85f;
    sk.domeDepth = 0.30f;
    sk.density = 1.20f;
    sk.emissionGain = 2.45f;
    sk.smokeSpeed = 1.20f;
    sk.seed = (float)(cast->seed % 103u) * 0.29f;
    VFX_VenomSkull_SpawnEx(skullPos, cast->aim, &sk, 0.78f);

    VFXLight_Spawn(skullPos, kVenomGlow, 2.2f, 0.26f, VFX_PRIORITY_LOW);
    (void)owner;
}

static void Ndtc_UpdateHatViSweep(NdtcCast *cast, int owner, float prevTime)
{
    if (cast->visualOnly) return;
    const NdtcMoveSpec *sp = &kNdtcMoves[NDTC_HAT_VI];
    float outerR = sp->reach * Clamp(cast->time / sp->activeSecs, 0.0f, 1.0f);
    float innerR = sp->reach * Clamp(prevTime / sp->activeSecs, 0.0f, 1.0f) * 0.75f;

    int ids[MAX_AGENTS];
    int count = Entity_GetNearbyTargets(cast->origin, outerR, ids, MAX_AGENTS);
    for (int i = 0; i < count; i++) {
        int tid = ids[i];
        uint64_t bit = UINT64_C(1) << (tid % 64);
        if (cast->hits[tid / 64] & bit) continue;
        const Agent *v = Entity_GetAgent(tid);
        if (!Ndtc_CanHit(owner, tid, v) ||
            !Ndtc_InFan(cast, v, outerR, cosf(NDTC_FAN_HALF_ANGLE))) continue;
        float distSq = Vector3LengthSqr(Ndtc_FlatDelta(cast->origin, v->position));
        if (distSq < innerR * innerR) continue;

        cast->hits[tid / 64] |= bit;
        Vector3 outDir = Vector3Normalize(Ndtc_FlatDelta(cast->origin, v->position));
        Ndtc_StrikeTarget(NDTC_HAT_VI, cast, owner, tid, outDir);

        Vector3 hitPt = { v->position.x, v->position.y + 0.98f, v->position.z };
        Ndtc_SpawnVenomSplash(hitPt, Vector3Negate(outDir), outDir, 0.48f, 0.88f);
        VFX_VenomBubblesConfig hitBb = VFX_VenomBubbles_DefaultConfig();
        hitBb.mode = VFX_VENOM_BUBBLES_FIELD;
        hitBb.radius = 0.80f;
        hitBb.bubbleCount = 10;
        hitBb.minSize = 0.06f;
        hitBb.maxSize = 0.14f;
        hitBb.riseSpeed = 1.15f;
        hitBb.seed = (float)((cast->seed + (unsigned int)tid * 17u) % 89u) * 0.47f;
        VFX_VenomBubbles_SpawnEx(hitPt, Vector3Negate(outDir), &hitBb, 0.50f);
    }
}

/* ── Move 4: Tri Chu Độc Chướng — C9 telegraph -> Venom Column + C11 Mire ─── */
static void Ndtc_ReleaseTriChu(NdtcCast *cast, int owner)
{
    if (cast->miasmaHandle >= 0) {
        VFX_VenomMiasma_Kill(cast->miasmaHandle);
        cast->miasmaHandle = -1;
    }

    Vector3 groundPt = Ndtc_AtGround(cast->center, 0.04f);
    float radius = kNdtcMoves[NDTC_TRI_CHU].radius;

    /* Towering billowing dark-venom smoke column (peak <= 0.38s per §4.1) */
    cast->columnHandle = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_VENOM_COLUMN, groundPt,
                                               (Vector3){ 0.0f, 1.0f, 0.0f }, NULL, 1.0f);
    cast->columnStopped = false;

    /* Multi-lobe toxic spore eruption + shockwave dome + ink wash + ichor motes */
    VFX_VenomSporeConfig sp = VFX_VenomSpore_DefaultConfig();
    sp.radius = radius * 0.92f;
    sp.lobeCount = 10;
    sp.sporeCount = 28;
    sp.emissionGain = 2.45f;
    VFX_VenomSporeCloud_SpawnEx(groundPt, (Vector3){ 0.0f, 1.0f, 0.0f }, &sp, 0.95f);

    VFX_ShockwaveDesc sw = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_BLOOD);
    sw.shape = VFX_SHOCKWAVE_SHAPE_VOLUMETRIC;
    sw.intensity = 1.25f;
    VFX_SpawnShockwaveEx(groundPt, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_POISON, radius, 0.38f, &sw);

    VFX_InkSpread_Spawn(groundPt, radius, 0.55f, VFX_INK_VENOM_MIASMA);
    VFX_TaijiMotes_Spawn(groundPt, radius * 0.92f, 0.85f, VFX_TAIJI_MOTES_VENOM_ICHOR);
    Ndtc_SpawnVenomSplash(groundPt, (Vector3){ 0.0f, 1.0f, 0.0f }, (Vector3){ 0.0f, 1.0f, 0.0f }, 0.80f, 1.25f);
    VFXLight_Spawn(Vector3Add(groundPt, (Vector3){ 0.0f, 0.8f, 0.0f }), kVenomGlow, 3.2f, 0.34f, VFX_PRIORITY_HIGH_ULTIMATE);

    /* Lingering C11 ground-layer corrosive pool (y <= 0.25m, alpha <= 0.32) */
    VFX_VenomMiasmaConfig pool = VFX_VenomMiasma_DefaultConfig();
    pool.mode = VFX_VENOM_MIASMA_POOL;
    pool.radius = radius;
    pool.maxAlpha = 0.32f;
    pool.boilRate = 1.25f;
    pool.seed = (float)(cast->seed % 97u) * 0.29f;
    VFX_VenomMiasma_SpawnEx(groundPt, &pool, 2.20f);

    if (cast->visualOnly) return;

    int ids[MAX_AGENTS];
    int count = Entity_GetNearbyTargets(cast->center, radius, ids, MAX_AGENTS);
    for (int i = 0; i < count; i++) {
        const Agent *v = Entity_GetAgent(ids[i]);
        if (!v) continue;
        float gH = MapManager_GetGroundHeightAt(v->position.x, v->position.z);
        if (gH > -1000.0f && fabsf(v->position.y - gH) > 0.95f) continue;
        Ndtc_StrikeTarget(NDTC_TRI_CHU, cast, owner, ids[i], Ndtc_FlatDelta(cast->center, v->position));
    }
}

/* ── Move 5: Thiềm Thừ Phệ Tâm — Signature Twin-Palm Toad Slam Finisher ──── */
static void Ndtc_ReleaseThiemThu(NdtcCast *cast, int owner)
{
    Vector3 handL = Ndtc_SampleHandPos(owner, cast, false);
    Vector3 handR = Ndtc_SampleHandPos(owner, cast, true);
    Vector3 palmMid = Vector3Scale(Vector3Add(handL, handR), 0.5f);
    Vector3 impactCenter = Vector3Add(cast->origin, Vector3Scale(cast->aim, kNdtcMoves[NDTC_THIEM_THU].reach * 0.72f));
    Vector3 impactGround = Ndtc_AtGround(impactCenter, 0.05f);
    Vector3 impactChest  = { impactCenter.x, palmMid.y, impactCenter.z };
    cast->impact = impactChest;

    /* 1. Aim-aligned giant ground palm crater (heel toward caster, 5 fingers splayed along cast->aim) */
    VFX_PalmSealConfig ps = VFX_PalmSeal_DefaultConfig();
    ps.mode = VFX_PALM_SEAL_STAMP;
    ps.material = VC_MAT_POISON;
    ps.radius = 1.95f;
    ps.cupDepth = 0.0f;
    ps.spinSpeed = 0.0f;
    ps.heading = cast->aim;
    ps.emissionGain = 1.65f;
    ps.seed = (float)(cast->seed % 89u) * 0.31f;
    VFX_PalmSeal_SpawnEx(impactGround, (Vector3){ 0.0f, 1.0f, 0.0f }, &ps, 0.62f);

    /* 2. True GPU-simulated 3D Volumetric Gas Palm Qi rebound fan */
    cast->palmQiHandle = VFX_ComposePalmQiImpact(impactGround, cast->aim, VC_MAT_POISON, GAS_PRIORITY_ULTIMATE);

    /* 3. Forward-angled billowing dark poison smoke column behind blast */
    Vector3 blastAxis = Vector3Normalize(Vector3Add(cast->aim, (Vector3){ 0.0f, 0.50f, 0.0f }));
    cast->columnHandle = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_VENOM_COLUMN, impactGround, blastAxis, NULL, 0.72f);
    cast->columnStopped = false;

    /* 4. Directional pressure cone + flat shockwave disc + spore burst + ichor splash */
    VFX_MartialShockConeConfig sc;
    VFX_MartialShockCone_ApplyPreset(&sc, VFX_SHOCKCONE_PRESSURE_FRONT);
    sc.material = VC_MAT_POISON;
    sc.length = 2.65f;
    sc.maxRadius = 1.15f;
    sc.intensity = 1.25f;
    VFX_MartialShockCone_SpawnEx(palmMid, cast->aim, &sc, 0.28f);

    VFX_ShockwaveDesc sw = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_BLOOD);
    sw.shape = VFX_SHOCKWAVE_SHAPE_DISC;
    sw.intensity = 1.30f;
    VFX_SpawnShockwaveEx(impactGround, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_POISON, 2.25f, 0.34f, &sw);

    VFX_VenomSporeConfig sp = VFX_VenomSpore_DefaultConfig();
    sp.radius = 1.85f;
    sp.lobeCount = 9;
    sp.sporeCount = 26;
    sp.emissionGain = 1.65f;
    sp.directionalBias = 0.55f;
    VFX_VenomSporeCloud_SpawnEx(impactChest, cast->aim, &sp, 0.90f);

    VFX_TaijiMotes_Spawn(impactGround, 1.75f, 0.72f, VFX_TAIJI_MOTES_VENOM_ICHOR);
    Ndtc_SpawnVenomSplash(impactGround, (Vector3){ 0.0f, 1.0f, 0.0f }, cast->aim, 0.95f, 1.30f);
    VFXLight_Spawn(impactChest, kVenomGlow, 2.2f, 0.28f, VFX_PRIORITY_HIGH_ULTIMATE);

    if (cast->visualOnly) return;

    int ids[MAX_AGENTS];
    int count = Entity_GetNearbyTargets(impactCenter, kNdtcMoves[NDTC_THIEM_THU].radius, ids, MAX_AGENTS);
    bool hitAny = false;
    for (int i = 0; i < count; i++) {
        const Agent *v = Entity_GetAgent(ids[i]);
        if (!Ndtc_CanHit(owner, ids[i], v)) continue;
        Ndtc_StrikeTarget(NDTC_THIEM_THU, cast, owner, ids[i], cast->aim);
        hitAny = true;
    }
    if (hitAny && !TimeFX_IsDeterministic()) {
        TimeFX_Hitstop(0.055f, 0.08f);
    }
}

/* ── Move 6: Bích Độc Hộ Thân — Ground-Rooted Five-Venom Aegis & Cleanse ── */
static void Ndtc_ReleaseBichDoc(NdtcCast *cast, int owner)
{
    const Agent *agent = Entity_GetAgent(owner);
    Vector3 pos = Ndtc_OwnerAlive(agent) ? agent->position : cast->origin;
    Vector3 groundPos = Ndtc_AtGround(pos, 0.0f);

    if (!cast->visualOnly) {
        Entity_Cleanse(owner);
        Entity_AddShield(owner, cast->damageScale * Ndtc_EffectAmount(NDTC_BICH_DOC, VH_FX_SHIELD),
                         NDTC_SHIELD_SECS);
        Entity_AddModifier(owner, 1.30f, kNdtcMoves[NDTC_BICH_DOC].statusSecs);
    }
    cast->deflectsRemaining = 1;

    /* 1. Ground-rooted grand dark-jade venom shield dome (r=2.25m, apex=3.37m > character!) */
    VFX_ShieldDesc sd = VFX_Shield_DefaultDesc(VFX_SHIELD_PRESET_VENOM_AEGIS);
    sd.groundMode = VFX_SHIELD_GROUND_SUNKEN;
    sd.usePresetColors = true;
    sd.opacity = 0.82f;
    sd.emission = 1.15f;
    cast->shieldHandle = VFX_Shield_SpawnEx(groundPos, VC_MAT_POISON, 2.25f, 1.00f, &sd);

    /* 2. Purified jade ground perimeter seal + orbiting venom silk + rising toxic bubbles */
    VFX_VenomMiasmaConfig ring = VFX_VenomMiasma_DefaultConfig();
    ring.mode = VFX_VENOM_MIASMA_SANCTUARY;
    ring.radius = 2.10f;
    ring.maxAlpha = 0.24f;
    ring.emissionGain = 1.45f;
    ring.seed = (float)(cast->seed % 97u) * 0.29f;
    VFX_VenomMiasma_SpawnEx(Ndtc_AtGround(pos, 0.04f), &ring, 1.45f);

    VFX_QiStrands_Spawn(Ndtc_AtGround(pos, 0.14f), 2.15f, 0.65f, VFX_QI_STRANDS_VENOM_SILK);

    VFX_VenomBubblesConfig bb = VFX_VenomBubbles_DefaultConfig();
    bb.mode = VFX_VENOM_BUBBLES_FIELD;
    bb.radius = 1.95f;
    bb.bubbleCount = 16;
    bb.minSize = 0.06f;
    bb.maxSize = 0.15f;
    bb.riseSpeed = 1.35f;
    bb.density = 1.05f;
    bb.emissionGain = 1.80f;
    bb.seed = (float)(cast->seed % 83u) * 0.37f;
    VFX_VenomBubbles_SpawnEx(Ndtc_AtGround(pos, 0.10f), cast->aim, &bb, 1.10f);

    VFX_ShockwaveDesc sw = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_BLOOD);
    sw.shape = VFX_SHOCKWAVE_SHAPE_VOLUMETRIC;
    sw.intensity = 0.85f;
    sw.thickness = 0.72f;
    VFX_SpawnShockwaveEx(Ndtc_AtGround(pos, 0.08f), (Vector3){ 0.0f, 1.0f, 0.0f },
                         VC_MAT_POISON, 2.25f, 0.28f, &sw);
}

static void Ndtc_UpdateBichDoc(NdtcCast *cast, int owner)
{
    const Agent *agent = Entity_GetAgent(owner);
    Vector3 pos = Ndtc_OwnerAlive(agent) ? agent->position : cast->origin;
    Vector3 groundPos = Ndtc_AtGround(pos, 0.0f);
    Vector3 shieldCenter = Vector3Add(groundPos, (Vector3){ 0.0f, 0.75f, 0.0f });
    if (cast->shieldHandle >= 0) {
        VFX_ShieldShell_SetTransform(cast->shieldHandle, groundPos);
    }
    if (!cast->visualOnly && cast->deflectsRemaining > 0 && cast->time <= NDTC_DEFLECT_WINDOW) {
        CombatDeflectInfo hits[2];
        int deflected = Combat_DeflectProjectilesInRadiusEx(pos, kNdtcMoves[NDTC_BICH_DOC].radius,
                                                            owner, cast->deflectsRemaining, hits, 2);
        for (int i = 0; i < deflected; i++) {
            cast->deflectsRemaining--;
            Vector3 n = Vector3Normalize(Vector3Subtract(hits[i].pos, shieldCenter));
            if (cast->shieldHandle >= 0) VFX_Shield_TriggerImpact(cast->shieldHandle, hits[i].pos);
            VFX_ComposeDeflectFlash(hits[i].pos, n, VC_MAT_POISON, 1.05f);
        }
    }
    if (!cast->visualOnly && cast->time > 0.25f && Entity_GetShield(owner) <= 0.01f) {
        if (cast->shieldHandle >= 0) {
            VFX_ShieldShell_Stop(cast->shieldHandle);
            cast->shieldHandle = -1;
        }
        cast->time = 0.0f;
        cast->phase = NDTC_PHASE_RECOVERY;
    }
}

/* ── Move 7: Thanh Linh Tán Độc Trận — C11 Purified Sanctuary Domain ─────── */
static void Ndtc_ReleaseThanhLinh(NdtcCast *cast, int owner)
{
    (void)owner;
    cast->center = Ndtc_AtGround(cast->origin, 0.04f);
    VFX_VenomMiasmaConfig cfg = VFX_VenomMiasma_DefaultConfig();
    cfg.mode = VFX_VENOM_MIASMA_SANCTUARY;
    cfg.radius = kNdtcMoves[NDTC_THANH_LINH].radius;
    cfg.maxAlpha = 0.26f;
    cfg.emissionGain = 1.65f;
    cfg.seed = (float)(cast->seed % 97u) * 0.23f;
    cast->miasmaHandle = VFX_VenomMiasma_SpawnEx(cast->center, &cfg, kNdtcMoves[NDTC_THANH_LINH].activeSecs);
}

static void Ndtc_PulseThanhLinh(NdtcCast *cast, int owner)
{
    if (cast->miasmaHandle >= 0) VFX_VenomMiasma_SetPulse(cast->miasmaHandle, 1.0f);
    if (cast->visualOnly) return;

    float radius = kNdtcMoves[NDTC_THANH_LINH].radius;
    const Agent *caster = Entity_GetAgent(owner);
    if (Ndtc_OwnerAlive(caster) &&
        Vector3LengthSqr(Ndtc_FlatDelta(cast->center, caster->position)) <= radius * radius) {
        Entity_Heal(owner, cast->damageScale * (Ndtc_EffectAmount(NDTC_THANH_LINH, VH_FX_HEAL) / NDTC_ZONE_PULSES));
    }

    int ids[MAX_AGENTS];
    int count = Entity_GetNearbyTargets(cast->center, radius, ids, MAX_AGENTS);
    float tickPoison = Ndtc_EffectAmount(NDTC_THANH_LINH, VH_FX_POISON_DMG) / NDTC_ZONE_PULSES;
    float poisonDur  = Ndtc_EffectAmount(NDTC_THANH_LINH, VH_FX_POISON_ANTIHEAL);
    for (int i = 0; i < count; i++) {
        int tid = ids[i];
        const Agent *v = Entity_GetAgent(tid);
        if (!Ndtc_CanHit(owner, tid, v)) continue;
        float gH = MapManager_GetGroundHeightAt(v->position.x, v->position.z);
        if (gH > -1000.0f && fabsf(v->position.y - gH) > 0.95f) continue;
        Entity_ApplyStatus(tid, STATUS_POISON, tickPoison / poisonDur, poisonDur, owner);
        Entity_AddModifier(tid, 0.80f, 0.625f);
        StatusVFX_Attach(tid, EFFECT_PRESET_WOOD_BLOOM, poisonDur);
    }
}

static void Ndtc_Release(NdtcMove move, NdtcCast *cast, int owner)
{
    cast->phase = NDTC_PHASE_ACTIVE;
    Ndtc_StopHandTrails(cast, false);

    switch (move) {
        case NDTC_XA_ANH:     Ndtc_ReleaseXaAnh(cast, owner);     break;
        case NDTC_NGO_CONG:   Ndtc_ReleaseNgoCong(cast, owner);   break;
        case NDTC_HAT_VI:     Ndtc_ReleaseHatVi(cast, owner);     break;
        case NDTC_TRI_CHU:    Ndtc_ReleaseTriChu(cast, owner);    break;
        case NDTC_THIEM_THU:  Ndtc_ReleaseThiemThu(cast, owner);  break;
        case NDTC_BICH_DOC:   Ndtc_ReleaseBichDoc(cast, owner);   break;
        case NDTC_THANH_LINH: Ndtc_ReleaseThanhLinh(cast, owner); break;
        default: break;
    }
}

static void Ndtc_AbortWindup(NdtcMove move, int owner)
{
    if (owner < 0 || owner >= MAX_AGENTS) return;
    NdtcCast *cast = &s_casts[move][owner];
    if (cast->phase == NDTC_PHASE_WINDUP) Ndtc_ClearCast(cast, false);
}

static bool Ndtc_HasActive(NdtcMove move, int owner)
{
    return owner >= 0 && owner < MAX_AGENTS && s_casts[move][owner].phase != NDTC_PHASE_INACTIVE;
}

#define NDTC_LIFECYCLE_HOOKS(name, move) \
    static void Abort##name(int owner) { Ndtc_AbortWindup(move, owner); } \
    static bool Active##name(int owner) { return Ndtc_HasActive(move, owner); }
NDTC_LIFECYCLE_HOOKS(XaAnh, NDTC_XA_ANH)
NDTC_LIFECYCLE_HOOKS(NgoCong, NDTC_NGO_CONG)
NDTC_LIFECYCLE_HOOKS(HatVi, NDTC_HAT_VI)
NDTC_LIFECYCLE_HOOKS(TriChu, NDTC_TRI_CHU)
NDTC_LIFECYCLE_HOOKS(ThiemThu, NDTC_THIEM_THU)
NDTC_LIFECYCLE_HOOKS(BichDoc, NDTC_BICH_DOC)
NDTC_LIFECYCLE_HOOKS(ThanhLinh, NDTC_THANH_LINH)
#undef NDTC_LIFECYCLE_HOOKS

void Ndtc_Init(NdtcMove move)
{
    static void (*const abortFns[NDTC_MOVE_COUNT])(int) = {
        AbortXaAnh, AbortNgoCong, AbortHatVi, AbortTriChu, AbortThiemThu, AbortBichDoc, AbortThanhLinh,
    };
    static bool (*const activeFns[NDTC_MOVE_COUNT])(int) = {
        ActiveXaAnh, ActiveNgoCong, ActiveHatVi, ActiveTriChu, ActiveThiemThu, ActiveBichDoc, ActiveThanhLinh,
    };
    for (int i = 0; i < MAX_AGENTS; i++) Ndtc_ResetSlot(&s_casts[move][i]);

    const NdtcMoveSpec *sp = &kNdtcMoves[move];
    s_defs[move] = VoHoc_FindByName(sp->name);
    s_skillIds[move] = Skill_GetIndexByName(sp->name);
    const VoHocSkillDef *def = s_defs[move];
    int id = s_skillIds[move];
    if (!def || id < 0) return;

    RegisterSkillManaCost(id, def->mana);
    RegisterSkillCooldown(id, def->cooldown);
    float animActive = (move == NDTC_NGO_CONG) ? 0.14f :
                       (move == NDTC_BICH_DOC) ? 0.24f :
                       (move == NDTC_THANH_LINH) ? 0.20f : sp->activeSecs;
    RegisterSkillCastAnimSeconds(id, def->castSecs + animActive + sp->recoverySecs);
    RegisterSkillAbort(id, abortFns[move]);
    RegisterSkillLifecycleQuery(id, activeFns[move]);

    if (move == NDTC_XA_ANH) Ndtc_RegisterSelfTest();
}

void Ndtc_Cast(NdtcMove move, int owner, Vector3 start, Vector3 target)
{
    if (owner < 0 || owner >= MAX_AGENTS || !s_defs[move]) return;
    NdtcCast *cast = &s_casts[move][owner];
    if (cast->phase != NDTC_PHASE_INACTIVE && cast->phase != NDTC_PHASE_RECOVERY) return;
    Ndtc_ReleaseHandles(cast, false);

    const Agent *agent = Entity_GetAgent(owner);
    bool visualOnly = SkillManager_IsFreeCast() || !Ndtc_OwnerAlive(agent);
    Vector3 origin = Ndtc_OwnerAlive(agent) ? agent->position : Ndtc_AtGround(start, 0.0f);
    Vector3 delta = Ndtc_FlatDelta(origin, target);
    float dist = Vector3Length(delta);
    float yaw = agent ? agent->facingYaw : 0.0f;
    Vector3 aim = dist > 0.01f ? Vector3Scale(delta, 1.0f / dist)
                               : (Vector3){ sinf(yaw), 0.0f, cosf(yaw) };

    Ndtc_ResetSlot(cast);
    cast->phase = NDTC_PHASE_WINDUP;
    if (s_ownerEnd[move] <= owner) s_ownerEnd[move] = owner + 1;
    cast->origin = origin;
    cast->aim = aim;
    cast->targetPos = target;
    cast->flightDir = aim;
    cast->damageScale = 1.0f;
    cast->visualOnly = visualOnly;
    cast->seed = (unsigned int)GetRandomValue(1, 65535);

    /* Attach live hand-bone Venom Wake trails during Khởi thế */
    Vector3 rHand = Ndtc_SampleHandPos(owner, cast, true);
    cast->handXf[0] = MatrixTranslate(rHand.x, rHand.y, rHand.z);
    cast->handTrail[0] = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_VENOM_WAKE, rHand, aim, &cast->handXf[0], 0.72f);
    if (kNdtcMoves[move].dualHandWake) {
        Vector3 lHand = Ndtc_SampleHandPos(owner, cast, false);
        cast->handXf[1] = MatrixTranslate(lHand.x, lHand.y, lHand.z);
        cast->handTrail[1] = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_VENOM_WAKE, lHand, aim, &cast->handXf[1], 0.72f);
    }

    /* Move-specific Khởi thế anticipation VFX */
    if (move == NDTC_NGO_CONG || move == NDTC_BICH_DOC) {
        Ndtc_SpawnGatherRibbons(rHand, 1.15f, false);
    } else if (move == NDTC_HAT_VI) {
        VFX_InkSpreadConfig ink = VFX_InkSpread_DefaultConfig();
        ink.variant = VFX_INK_VENOM_MIASMA;
        ink.radius = 1.70f;
        ink.inward = true;
        ink.emission = 0.55f;
        VFX_InkSpread_SpawnEx(Ndtc_AtGround(origin, 0.04f), &ink, s_defs[move]->castSecs);
    } else if (move == NDTC_TRI_CHU) {
        /* C9 Physical Telegraph (0.68s creeping spider-web venom fissures + boiling rim) */
        float reach = fminf(dist, kNdtcMoves[NDTC_TRI_CHU].reach);
        cast->center = Ndtc_AtGround(Vector3Add(origin, Vector3Scale(aim, reach)), 0.04f);
        VFX_VenomMiasmaConfig tel = VFX_VenomMiasma_DefaultConfig();
        tel.mode = VFX_VENOM_MIASMA_TELEGRAPH;
        tel.radius = kNdtcMoves[NDTC_TRI_CHU].radius;
        tel.maxAlpha = 0.56f;
        tel.boilRate = 1.45f;
        tel.seed = (float)(cast->seed % 97u) * 0.33f;
        cast->miasmaHandle = VFX_VenomMiasma_SpawnEx(cast->center, &tel, s_defs[move]->castSecs + 0.06f);
        Ndtc_SpawnGatherRibbons(rHand, 1.35f, true);
    } else if (move == NDTC_THIEM_THU) {
        Vector3 lHand = Ndtc_SampleHandPos(owner, cast, false);
        Vector3 mid = Vector3Scale(Vector3Add(lHand, rHand), 0.5f);
        Ndtc_SpawnGatherRibbons(mid, 1.55f, true);
    } else if (move == NDTC_THANH_LINH) {
        VFX_InkSpreadConfig ink = VFX_InkSpread_DefaultConfig();
        ink.variant = VFX_INK_VENOM_MIASMA;
        ink.radius = 2.00f;
        ink.inward = true;
        ink.emission = 0.35f;
        VFX_InkSpread_SpawnEx(Ndtc_AtGround(origin, 0.04f), &ink, s_defs[move]->castSecs);
    }

    Skill_RequestAnim(owner, kNdtcMoves[move].animation, Skill_GetCastAnimSeconds(s_skillIds[move]));
}

void Ndtc_Update(NdtcMove move, float dt)
{
    const NdtcMoveSpec *sp = &kNdtcMoves[move];
    if (!s_defs[move] || !(dt > 0.0f)) return;

    // Any move can start a set cooldown, but only Xa Anh advances it.
    while (s_ownerEnd[move] > 0) {
        int last = s_ownerEnd[move] - 1;
        if (s_casts[move][last].phase != NDTC_PHASE_INACTIVE) break;
        if (move == NDTC_XA_ANH && (s_minorBonusIcd[last] > 0.0f || s_majorBonusIcd[last] > 0.0f)) break;
        s_ownerEnd[move]--;
    }
    for (int owner = 0; owner < s_ownerEnd[move]; owner++) {
        if (move == NDTC_XA_ANH) {
            if (s_minorBonusIcd[owner] > 0.0f) s_minorBonusIcd[owner] = fmaxf(0.0f, s_minorBonusIcd[owner] - dt);
            if (s_majorBonusIcd[owner] > 0.0f) s_majorBonusIcd[owner] = fmaxf(0.0f, s_majorBonusIcd[owner] - dt);
        }

        NdtcCast *cast = &s_casts[move][owner];
        if (cast->flashTimer > 0.0f) cast->flashTimer = fmaxf(0.0f, cast->flashTimer - dt);
        if (cast->phase == NDTC_PHASE_INACTIVE) continue;

        const Agent *agent = Entity_GetAgent(owner);
        if (!cast->visualOnly && !Ndtc_OwnerAlive(agent)) {
            Ndtc_ClearCast(cast, false);
            continue;
        }

        float prevTime = cast->time;
        cast->time += dt;

        if (cast->phase == NDTC_PHASE_WINDUP) {
            if (!cast->visualOnly && (Entity_IsStunned(owner) || Entity_IsFrozen(owner) ||
                                      Entity_IsSilenced(owner) || agent->dashTimer > 0.0f)) {
                Ndtc_ClearCast(cast, false);
                continue;
            }
            if (!cast->visualOnly && agent->lastCastSkillIndex == s_skillIds[move] &&
                agent->lastCastDamageScale > 0.0f) {
                cast->damageScale = agent->lastCastDamageScale;
            }

            /* Keep hand-bone trails locked to live skeletal hands */
            Vector3 rHand = Ndtc_SampleHandPos(owner, cast, true);
            cast->handXf[0] = MatrixTranslate(rHand.x, rHand.y, rHand.z);
            if (sp->dualHandWake) {
                Vector3 lHand = Ndtc_SampleHandPos(owner, cast, false);
                cast->handXf[1] = MatrixTranslate(lHand.x, lHand.y, lHand.z);
            }

            /* Move 5 forward toad-lunge during late wind-up (0.16s..0.38s) */
            if (move == NDTC_THIEM_THU && !cast->visualOnly && Ndtc_OwnerAlive(agent) &&
                cast->time >= 0.16f && cast->lungeApplied < NDTC_LUNGE_DISTANCE) {
                float frac = Clamp((cast->time - 0.16f) / (s_defs[move]->castSecs - 0.16f), 0.0f, 1.0f);
                float targetLunge = NDTC_LUNGE_DISTANCE * frac;
                float step = targetLunge - cast->lungeApplied;
                if (step > 0.0f) {
                    Vector3 np = Vector3Add(agent->position, Vector3Scale(cast->aim, step));
                    float gY = MapManager_GetGroundHeightAt(np.x, np.z);
                    if (gY > -1000.0f) np.y = gY;
                    Entity_SetPosition(owner, np);
                    cast->lungeApplied = targetLunge;
                }
            }

            if (cast->time < s_defs[move]->castSecs) continue;
            cast->time -= s_defs[move]->castSecs;
            prevTime = 0.0f;
            if (Ndtc_OwnerAlive(agent)) cast->origin = agent->position;
            Ndtc_Release(move, cast, owner);
        }

        if (cast->phase == NDTC_PHASE_ACTIVE) {
            if (move == NDTC_NGO_CONG) {
                Ndtc_UpdateNgoCongFlight(cast, owner, cast->time - prevTime);
                continue;
            }
            if (move == NDTC_HAT_VI) {
                Ndtc_UpdateHatViSweep(cast, owner, prevTime);
            }
            if ((move == NDTC_HAT_VI && cast->time >= 0.24f) ||
                (move == NDTC_TRI_CHU && cast->time >= 0.36f) ||
                (move == NDTC_THIEM_THU && cast->time >= 0.28f)) {
                if (cast->columnHandle >= 0 && !cast->columnStopped) {
                    VFX_VolumeTrail_Stop(cast->columnHandle);
                    cast->columnHandle = -1;
                    cast->columnStopped = true;
                }
            }
            if (move == NDTC_BICH_DOC) {
                Ndtc_UpdateBichDoc(cast, owner);
                if (cast->phase != NDTC_PHASE_ACTIVE) continue;
            }
            if (move == NDTC_THANH_LINH) {
                while (cast->pulses < NDTC_ZONE_PULSES &&
                       cast->time + 0.00001f >= (float)(cast->pulses + 1) * NDTC_ZONE_PULSE_SECS) {
                    Ndtc_PulseThanhLinh(cast, owner);
                    cast->pulses++;
                }
            }
            if (cast->time >= sp->activeSecs) {
                if (cast->columnHandle >= 0) {
                    VFX_VolumeTrail_Stop(cast->columnHandle);
                    cast->columnHandle = -1;
                }
                if (cast->shieldHandle >= 0) {
                    VFX_ShieldShell_Stop(cast->shieldHandle);
                    cast->shieldHandle = -1;
                }
                cast->miasmaHandle = -1; /* lets pooled miasma fade out naturally */
                cast->time = 0.0f;
                cast->phase = NDTC_PHASE_RECOVERY;
            }
        } else if (cast->phase == NDTC_PHASE_RECOVERY && cast->time >= sp->recoverySecs) {
            Ndtc_ClearCast(cast, false);
        }
    }
}

void Ndtc_Draw(NdtcMove move)
{
    for (int owner = 0; owner < s_ownerEnd[move]; owner++) {
        const NdtcCast *cast = &s_casts[move][owner];

        /* Flying 3D Venom Palm Seal projectile for Move 2 (strictly perpendicular to 3D flightDir) */
        if (move == NDTC_NGO_CONG && cast->phase == NDTC_PHASE_ACTIVE) {
            float t01 = Clamp(cast->travel / NDTC_PROJ_MAX_RANGE, 0.08f, 0.72f);
            Vector3 dir3 = (Vector3LengthSqr(cast->flightDir) > 1e-5f) ? cast->flightDir : cast->aim;
            VFX_PalmSealConfig ps = VFX_PalmSeal_DefaultConfig();
            ps.mode = VFX_PALM_SEAL_PROJECTILE;
            ps.material = VC_MAT_POISON;
            ps.radius = 0.90f;
            ps.cupDepth = 0.26f;
            ps.spinSpeed = 0.0f;
            ps.pitchTiltDeg = 0.0f;
            ps.heading = cast->aim;
            ps.emissionGain = 2.55f;
            ps.seed = (float)(cast->seed % 97u) * 0.27f;
            VFX_ComposePalmSealEx(cast->head, dir3, t01, &ps);
        }

        /* Brief anamorphic emerald-white apex flash on Move 1 / Move 5 confirmed hit */
        if (cast->flashTimer > 0.0f) {
            float maxT = (move == NDTC_THIEM_THU) ? 0.14f : 0.09f;
            float intensity = Clamp(cast->flashTimer / maxT, 0.0f, 1.0f);
            float starR = (move == NDTC_THIEM_THU) ? 0.95f : 0.55f;
            float streakL = (move == NDTC_THIEM_THU) ? 2.60f : 1.40f;
            VFX_DrawOpticalStarburstStreak(cast->flashPos, kVenomApex, kVenomGlow,
                                           starR, streakL, 0.12f, intensity * 1.4f, camera);
        }
    }
}

void Ndtc_Unload(NdtcMove move)
{
    for (int owner = 0; owner < MAX_AGENTS; owner++) {
        Ndtc_ClearCast(&s_casts[move][owner], true);
        if (move == NDTC_XA_ANH) {
            s_minorBonusIcd[owner] = 0.0f;
            s_majorBonusIcd[owner] = 0.0f;
        }
    }
    s_ownerEnd[move] = 0;
}

bool Ndtc_IsProjectileCoiling(void)
{
    for (int owner = 0; owner < s_ownerEnd[NDTC_NGO_CONG]; owner++) {
        if (s_casts[NDTC_NGO_CONG][owner].phase == NDTC_PHASE_WINDUP) return true;
    }
    return false;
}

int Ndtc_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles)
{
    if (!outProjectiles || maxProjectiles <= 0) return 0;
    int count = 0;
    for (int owner = 0; owner < s_ownerEnd[NDTC_NGO_CONG] && count < maxProjectiles; owner++) {
        const NdtcCast *c = &s_casts[NDTC_NGO_CONG][owner];
        if (c->phase != NDTC_PHASE_ACTIVE) continue;
        outProjectiles[count++] = (SkillProjectile){
            .position = c->head,
            .radius = NDTC_PROJ_RADIUS,
            .active = true,
        };
    }
    return count;
}

void Ndtc_DeactivateProjectile(int index)
{
    int seen = 0;
    for (int owner = 0; owner < s_ownerEnd[NDTC_NGO_CONG]; owner++) {
        NdtcCast *c = &s_casts[NDTC_NGO_CONG][owner];
        if (c->phase != NDTC_PHASE_ACTIVE) continue;
        if (seen == index) {
            Ndtc_DetonateNgoCong(c, c->head, false);
            return;
        }
        seen++;
    }
}
