#include "skills/wood/toi_tam_chuong/toi_tam_chuong.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "combat/combat.h"
#include "core/composition/visual_composer.h"
#include "core/decals/decal_system.h"
#include "core/resource_manager.h"
#include "entities/entities.h"
#include "maps/map_manager.h"
#include "raymath.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define TTC_ZONE_PULSES 4
#define TTC_ZONE_PULSE_SECS 1.0f
#define TTC_PROJ_SPEED 16.0f
#define TTC_FAN_HALF_ANGLE (40.0f * DEG2RAD)
#define TTC_CLOSE_HALF_ANGLE (32.0f * DEG2RAD)

typedef struct {
    const char *name;
    const char *animation;
    float reach;
    float radius;
    float activeSecs;
    float recoverySecs;
    float statusSecs;
} MoveTiming;

static const MoveTiming kMoves[TTC_MOVE_COUNT] = {
    [TTC_THON_MACH]   = { "TTC_THON_MACH_CHUONG",    "standing_1h_magic_attack_01", 1.7f, 0.0f, 0.24f, 0.14f, 0.0f },
    [TTC_DAN_CAN]     = { "TTC_DAN_CAN_CHUONG",      "standing_1h_magic_attack_03", 6.6f, 0.38f, 0.0f, 0.26f, 0.0f },
    [TTC_HOANH_MACH]  = { "TTC_HOANH_MACH_CHUONG",   "wide_arm_spell_casting",     4.2f, 0.0f, 0.29f, 0.22f, 2.0f },
    [TTC_BE_CAN]      = { "TTC_BE_CAN_CHUONG",       "standing_2h_magic_area_attack_0", 5.8f, 2.4f, 0.36f, 0.31f, 0.0f },
    [TTC_DOAN_MACH]   = { "TTC_DOAN_MACH_CHUONG",    "standing_2h_magic_attack_02", 1.9f, 0.0f, 0.36f, 0.34f, 2.0f },
    [TTC_HO_TAM]      = { "TTC_THU_MACH_HO_TAM",     "standing_2h_cast_spell_01",   0.0f, 0.5f, 0.26f, 0.16f, 3.0f },
    [TTC_HOI_TUC]     = { "TTC_DUONG_CAN_HOI_TUC",   "standing_2h_cast_spell_01",   0.0f, 2.7f, 4.0f,  0.22f, 0.0f },
};

typedef enum {
    PHASE_INACTIVE,
    PHASE_WINDUP,
    PHASE_ACTIVE,
    PHASE_RECOVERY
} CastPhase;

typedef struct {
    CastPhase phase;
    float time;
    Vector3 origin;
    Vector3 center;
    Vector3 aim;
    Vector3 impact;
    Vector3 head;
    float travel;
    float damageScale;
    int pulses;
    uint64_t hits[(MAX_AGENTS + 63) / 64];
    DecalHandle groundMark;
    unsigned int seed;
    bool visualOnly;
    bool projectileSubmitted;
    bool projectileEnding;
} PalmCast;

static PalmCast s_casts[TTC_MOVE_COUNT][MAX_AGENTS];
static const VoHocSkillDef *s_defs[TTC_MOVE_COUNT];
static int s_skillIds[TTC_MOVE_COUNT];
static Texture2D s_rootTexture;
static Texture2D s_mossTexture;
static float s_setBonusCooldown[MAX_AGENTS];

static float EffectAmount(TtcMove move, VoHocFx type)
{
    const VoHocSkillDef *def = s_defs[move];
    for (int i = 0; i < def->fxCount; i++) {
        if (def->fx[i].fx == type) return def->fx[i].amount;
    }
    return 0.0f;
}

static Vector3 FlatDelta(Vector3 from, Vector3 to)
{
    return (Vector3){ to.x - from.x, 0.0f, to.z - from.z };
}

static Vector3 AtHeight(Vector3 point, float height)
{
    point.y += height;
    return point;
}

static float GroundHeight(float x, float z, void *unused)
{
    (void)unused;
    return MapManager_GetGroundHeightAt(x, z);
}

static Vector3 AtGround(Vector3 point, float offset)
{
    point.y = GroundHeight(point.x, point.z, NULL) + offset;
    return point;
}

static DecalHandle PaintRoots(const PalmCast *cast, float radius, float lifetime, bool warning)
{
    const float opacity = warning ? 0.34f : 0.28f;
    DecalMaterialParams material = {
        .baseTint = warning ? ELEMENT_COLOR_WOOD : ColorLerp(ELEMENT_COLOR_WOOD, BLACK, 0.46f),
        .bodyOpacity = opacity,
        .priority = warning ? 190 : 95,
    };
    return DecalSystem_AddConformalMaterialEx(cast->center, (float)(cast->seed % 360u), 0.0f,
        radius, radius, warning ? s_rootTexture : s_mossTexture, lifetime, WHITE, BLEND_ALPHA, 0.035f,
        GroundHeight, NULL, NULL, (float)(cast->seed % 31u), 0.035f,
        warning ? 0.10f : 0.28f, 0.0f, &material);
}

static void ClearGroundMark(PalmCast *cast)
{
    if (cast->groundMark != DECAL_HANDLE_INVALID) {
        DecalSystem_Destroy(cast->groundMark);
        cast->groundMark = DECAL_HANDLE_INVALID;
    }
}

static void ClearCast(PalmCast *cast)
{
    ClearGroundMark(cast);
    *cast = (PalmCast){ 0 };
}

static bool OwnerAlive(const Agent *agent)
{
    return agent && agent->health > 0.0f && !agent->sparDefeated;
}

static bool CanHit(int owner, int target, const Agent *agent)
{
    return OwnerAlive(agent) && agent->dodgeGraceTimer <= 0.0f &&
           Entity_CanDamageTarget(owner, target);
}

static void ApplySapMark(TtcMove move, int owner, int target)
{
    if (Entity_AddMark(target, ELEM_WOOD, 1, TTC_SAP_MARK_STACKS, 5.0f) < TTC_SAP_MARK_STACKS) {
        return;
    }
    Entity_ConsumeMarks(target, ELEM_WOOD);
    Entity_SetMarkImmune(target, ELEM_WOOD, 3.0f);
    Entity_ApplyRoot(target, TTC_SAP_MARK_ROOT_SECS);

    int tier = VoHoc_GetAgentSetTier(owner, VH_SET_TOI_TAM_CHUONG);
    if (tier < VO_HOC_TIER_MINOR_COUNT || s_setBonusCooldown[owner] > 0.0f) return;
    s_setBonusCooldown[owner] = 6.0f;
    Entity_RestoreMana(owner, 4.0f);
    if (tier >= VO_HOC_TIER_MAJOR_COUNT) {
        int skillId = s_skillIds[move];
        float remaining = SkillManager_GetCooldownRemaining(skillId, owner);
        SkillManager_TriggerCooldown(skillId, owner, fmaxf(0.0f, remaining - 1.0f));
    }
}

static void ApplyHitEffects(TtcMove move, const PalmCast *cast, int owner, int target)
{
    const Agent *victim = Entity_GetAgent(target);
    if (!CanHit(owner, target, victim)) return;

    float root = EffectAmount(move, VH_FX_ROOT);
    if (move == TTC_DAN_CAN) {
        if (Entity_ConsumeMarks(target, ELEM_WATER) > 0) root += 0.25f;
        const float pullSecs = 0.36f;
        Vector3 delta = FlatDelta(victim->position, cast->origin);
        float distance = Vector3Length(delta);
        float pull = fminf(EffectAmount(move, VH_FX_PULL), distance - 0.7f);
        if (pull > 0.0f) {
            Vector3 stop = Vector3Add(victim->position, Vector3Scale(delta, pull / distance));
            Entity_ApplyPull(target, stop, pull / pullSecs, pullSecs);
        }
    }
    if (root > 0.0f) Entity_ApplyRoot(target, root);

    float poisonDuration = EffectAmount(move, VH_FX_POISON_ANTIHEAL);
    if (poisonDuration > 0.0f) {
        Entity_ApplyStatus(target, STATUS_POISON,
                           EffectAmount(move, VH_FX_POISON_DMG) / poisonDuration,
                           poisonDuration, owner);
    }
    float bleed = EffectAmount(move, VH_FX_BLEED);
    float weaken = EffectAmount(move, VH_FX_WEAKEN);
    if (bleed > 0.0f) {
        Entity_ApplyStatus(target, STATUS_BLEED, bleed / kMoves[move].statusSecs,
                           kMoves[move].statusSecs, owner);
    }
    if (weaken > 0.0f) {
        Entity_ApplyStatus(target, STATUS_WEAKEN, weaken / kMoves[move].statusSecs,
                           kMoves[move].statusSecs, owner);
    }
    if (EffectAmount(move, VH_FX_SAP_MARK) > 0.0f) ApplySapMark(move, owner, target);
}

static void Strike(TtcMove move, PalmCast *cast, int owner, int target)
{
    const Agent *victim = Entity_GetAgent(target);
    if (!CanHit(owner, target, victim)) return;
    Vector3 dir = Vector3Normalize(FlatDelta(cast->origin, victim->position));
    Vector3 knockback = Vector3Scale(dir, EffectAmount(move, VH_FX_KB));
    Entity_ApplyDamageFrom(target, owner, s_defs[move]->baseDamage, cast->damageScale, knockback);
    ApplyHitEffects(move, cast, owner, target);
}

static bool InFan(const PalmCast *cast, const Agent *agent, float reach, float cosine)
{
    Vector3 delta = FlatDelta(cast->origin, agent->position);
    float distance = Vector3Length(delta);
    return distance <= reach && fabsf(agent->position.y - cast->origin.y) <= 1.25f &&
           Vector3DotProduct(delta, cast->aim) >= distance * cosine;
}

static void ClosePalm(TtcMove move, PalmCast *cast, int owner)
{
    float reach = kMoves[move].reach;
    cast->impact = AtHeight(Vector3Add(cast->origin, Vector3Scale(cast->aim, reach)), 0.92f);
    if (cast->visualOnly) return;

    int ids[MAX_AGENTS];
    int count = Entity_GetNearbyTargets(cast->origin, reach, ids, MAX_AGENTS);
    int closest = -1;
    float best = reach * reach;
    for (int i = 0; i < count; i++) {
        int target = ids[i];
        const Agent *agent = Entity_GetAgent(target);
        if (!CanHit(owner, target, agent) || !InFan(cast, agent, reach, cosf(TTC_CLOSE_HALF_ANGLE))) continue;
        float dist = Vector3LengthSqr(FlatDelta(cast->origin, agent->position));
        if (dist <= best) {
            closest = target;
            best = dist;
        }
    }
    if (closest >= 0) {
        cast->impact = AtHeight(Entity_GetAgent(closest)->position, 0.92f);
        Strike(move, cast, owner, closest);
    }
}

static void Sweep(PalmCast *cast, int owner, float previousTime)
{
    if (cast->visualOnly) return;
    const MoveTiming *timing = &kMoves[TTC_HOANH_MACH];
    float range = timing->reach * Clamp(cast->time / timing->activeSecs, 0.0f, 1.0f);
    float inner = timing->reach * Clamp(previousTime / timing->activeSecs, 0.0f, 1.0f);
    int ids[MAX_AGENTS];
    int count = Entity_GetNearbyTargets(cast->origin, range, ids, MAX_AGENTS);
    for (int i = 0; i < count; i++) {
        int target = ids[i];
        uint64_t bit = UINT64_C(1) << (target % 64);
        const Agent *agent = Entity_GetAgent(target);
        if ((cast->hits[target / 64] & bit) || !CanHit(owner, target, agent) ||
            !InFan(cast, agent, range, cosf(TTC_FAN_HALF_ANGLE)) ||
            Vector3LengthSqr(FlatDelta(cast->origin, agent->position)) < inner * inner) continue;
        cast->hits[target / 64] |= bit;
        Strike(TTC_HOANH_MACH, cast, owner, target);
    }
}

static void EruptRoots(PalmCast *cast, int owner)
{
    if (cast->visualOnly) return;
    int ids[MAX_AGENTS];
    int count = Entity_GetNearbyTargets(cast->center, kMoves[TTC_BE_CAN].radius, ids, MAX_AGENTS);
    for (int i = 0; i < count; i++) {
        const Agent *agent = Entity_GetAgent(ids[i]);
        if (!agent || fabsf(agent->position.y - GroundHeight(agent->position.x, agent->position.z, NULL)) > 0.85f) {
            continue;
        }
        Strike(TTC_BE_CAN, cast, owner, ids[i]);
    }
}

static void EndActive(PalmCast *cast)
{
    cast->time = 0.0f;
    cast->phase = PHASE_RECOVERY;
}

static void Fly(PalmCast *cast, int owner, float dt)
{
    if (cast->projectileSubmitted) {
        const ClashEvent *events;
        int count = Combat_PeekEvents(&events);
        for (int i = 0; i < count; i++) {
            const ClashEvent *event = &events[i];
            if (event->skillInstanceId != s_skillIds[TTC_DAN_CAN] * 1000 + owner ||
                event->outcome == CLASH_A_WINS || event->outcome == CLASH_PASS_THROUGH) continue;
            if (event->outcome == CLASH_HIT_AGENT) {
                ApplyHitEffects(TTC_DAN_CAN, cast, owner, event->otherAgentId);
            }
            cast->head = event->clashPoint;
            EndActive(cast);
            return;
        }
    }
    if (cast->projectileEnding) {
        EndActive(cast);
        return;
    }

    const MoveTiming *timing = &kMoves[TTC_DAN_CAN];
    /* The clash registry samples one collider per frame. Keep successive
     * samples overlapping even when a slow frame spans several body radii. */
    cast->travel = fminf(timing->reach, cast->travel + fminf(TTC_PROJ_SPEED * dt, timing->radius));
    Vector3 head = AtHeight(Vector3Add(cast->origin, Vector3Scale(cast->aim, cast->travel)), 0.56f);
    if (head.y < GroundHeight(head.x, head.z, NULL) + 0.13f) {
        EndActive(cast);
        return;
    }
    cast->head = head;
    cast->projectileSubmitted = !cast->visualOnly &&
        Combat_SubmitProjectile(owner, ELEM_WOOD, head, timing->radius, s_defs[TTC_DAN_CAN]->baseDamage,
                                0.0f, s_skillIds[TTC_DAN_CAN] * 1000 + owner);
    cast->projectileEnding = cast->travel >= timing->reach;
}

static void RefreshAlly(int agentId, float scale)
{
    Entity_Heal(agentId, scale * EffectAmount(TTC_HOI_TUC, VH_FX_HEAL) / TTC_ZONE_PULSES);
    Entity_RestoreMana(agentId, EffectAmount(TTC_HOI_TUC, VH_FX_MANA) / TTC_ZONE_PULSES);
}

static void Pulse(PalmCast *cast, int owner, const Agent *caster)
{
    int ids[MAX_AGENTS];
    float radius = kMoves[TTC_HOI_TUC].radius;
    int count = Entity_GetNearbyTargetsTeam(cast->center, radius, caster->team, ids, MAX_AGENTS);
    int partner = -1;
    float best = radius * radius;
    for (int i = 0; i < count; i++) {
        const Agent *ally = Entity_GetAgent(ids[i]);
        if (!OwnerAlive(ally) || ally->isStatic || ally->archetype != ARCH_HERO ||
            fabsf(ally->position.y - GroundHeight(ally->position.x, ally->position.z, NULL)) > 0.85f) continue;
        if (ids[i] == owner) {
            RefreshAlly(owner, cast->damageScale);
        } else if (caster->team != TEAM_NEUTRAL) {
            float dist = Vector3LengthSqr(FlatDelta(cast->center, ally->position));
            if (dist <= best) {
                best = dist;
                partner = ids[i];
            }
        }
    }
    if (partner >= 0) RefreshAlly(partner, cast->damageScale);
}

static void Release(TtcMove move, PalmCast *cast, int owner)
{
    cast->phase = PHASE_ACTIVE;
    cast->head = AtHeight(cast->origin, 0.56f);
    switch (move) {
        case TTC_THON_MACH:
        case TTC_DOAN_MACH:
            ClosePalm(move, cast, owner);
            break;
        case TTC_BE_CAN:
            ClearGroundMark(cast);
            EruptRoots(cast, owner);
            break;
        case TTC_HO_TAM:
            if (!cast->visualOnly) {
                Entity_Cleanse(owner);
                Entity_AddShield(owner, cast->damageScale * EffectAmount(move, VH_FX_SHIELD),
                                 kMoves[move].statusSecs);
            }
            break;
        case TTC_HOI_TUC:
            cast->center = AtGround(cast->origin, 0.0f);
            cast->groundMark = PaintRoots(cast, kMoves[move].radius, kMoves[move].activeSecs, false);
            break;
        default:
            break;
    }
}

static void AbortWindup(TtcMove move, int owner)
{
    if (owner < 0 || owner >= MAX_AGENTS) return;
    PalmCast *cast = &s_casts[move][owner];
    if (cast->phase == PHASE_WINDUP) ClearCast(cast);
}

static bool HasActive(TtcMove move, int owner)
{
    return owner >= 0 && owner < MAX_AGENTS && s_casts[move][owner].phase != PHASE_INACTIVE;
}

#define TTC_LIFECYCLE_HOOKS(name, move) \
    static void Abort##name(int owner) { AbortWindup(move, owner); } \
    static bool Active##name(int owner) { return HasActive(move, owner); }
TTC_LIFECYCLE_HOOKS(ThonMach, TTC_THON_MACH)
TTC_LIFECYCLE_HOOKS(DanCan, TTC_DAN_CAN)
TTC_LIFECYCLE_HOOKS(HoanhMach, TTC_HOANH_MACH)
TTC_LIFECYCLE_HOOKS(BeCan, TTC_BE_CAN)
TTC_LIFECYCLE_HOOKS(DoanMach, TTC_DOAN_MACH)
TTC_LIFECYCLE_HOOKS(HoTam, TTC_HO_TAM)
TTC_LIFECYCLE_HOOKS(HoiTuc, TTC_HOI_TUC)
#undef TTC_LIFECYCLE_HOOKS

void Ttc_Init(TtcMove move)
{
    static void (*const abort[TTC_MOVE_COUNT])(int) = {
        AbortThonMach, AbortDanCan, AbortHoanhMach, AbortBeCan, AbortDoanMach, AbortHoTam, AbortHoiTuc,
    };
    static bool (*const active[TTC_MOVE_COUNT])(int) = {
        ActiveThonMach, ActiveDanCan, ActiveHoanhMach, ActiveBeCan, ActiveDoanMach, ActiveHoTam, ActiveHoiTuc,
    };
    const MoveTiming *timing = &kMoves[move];
    s_defs[move] = VoHoc_FindByName(timing->name);
    s_skillIds[move] = Skill_GetIndexByName(timing->name);
    const VoHocSkillDef *def = s_defs[move];
    int id = s_skillIds[move];
    if (!def || id < 0) return;
    RegisterSkillManaCost(id, def->mana);
    RegisterSkillCooldown(id, def->cooldown);
    float animationActive = move == TTC_DAN_CAN ? 0.10f :
                            move == TTC_HOI_TUC ? 0.16f : timing->activeSecs;
    RegisterSkillCastAnimSeconds(id, def->castSecs + animationActive + timing->recoverySecs);
    RegisterSkillAbort(id, abort[move]);
    RegisterSkillLifecycleQuery(id, active[move]);
    if (move == TTC_THON_MACH) Ttc_RegisterSelfTest();
    if (move == TTC_BE_CAN) {
        s_rootTexture = ResourceManager_LoadTexture("assets/textures/decals/decal_root_mark.png");
    }
    if (move == TTC_HOI_TUC) {
        s_mossTexture = ResourceManager_LoadTexture("assets/textures/decals/decal_moss_stain.png");
    }
}

void Ttc_Cast(TtcMove move, int owner, Vector3 start, Vector3 target)
{
    if (owner < 0 || owner >= MAX_AGENTS || !s_defs[move]) return;
    PalmCast *cast = &s_casts[move][owner];
    if (cast->phase != PHASE_INACTIVE && cast->phase != PHASE_RECOVERY) return;

    const Agent *agent = Entity_GetAgent(owner);
    bool visualOnly = SkillManager_IsFreeCast() || !OwnerAlive(agent);
    Vector3 origin = OwnerAlive(agent) ? agent->position : AtGround(start, 0.0f);
    Vector3 delta = FlatDelta(origin, target);
    float distance = Vector3Length(delta);
    float yaw = agent ? agent->facingYaw : 0.0f;
    Vector3 aim = distance > 0.01f ? Vector3Scale(delta, 1.0f / distance) :
                                     (Vector3){ sinf(yaw), 0.0f, cosf(yaw) };
    *cast = (PalmCast) {
        .phase = PHASE_WINDUP,
        .origin = origin,
        .aim = aim,
        .damageScale = 1.0f,
        .visualOnly = visualOnly,
        .seed = (unsigned int)GetRandomValue(1, 65535),
    };
    if (move == TTC_BE_CAN) {
        float reach = fminf(distance, kMoves[move].reach);
        cast->center = AtGround(Vector3Add(origin, Vector3Scale(aim, reach)), 0.0f);
        cast->groundMark = PaintRoots(cast, kMoves[move].radius, s_defs[move]->castSecs + 0.07f, true);
    }
    Skill_RequestAnim(owner, kMoves[move].animation, Skill_GetCastAnimSeconds(s_skillIds[move]));
}

void Ttc_Update(TtcMove move, float dt)
{
    const MoveTiming *timing = &kMoves[move];
    if (!s_defs[move] || !(dt > 0.0f)) return;
    for (int owner = 0; owner < MAX_AGENTS; owner++) {
        if (move == TTC_THON_MACH && s_setBonusCooldown[owner] > 0.0f) {
            s_setBonusCooldown[owner] = fmaxf(0.0f, s_setBonusCooldown[owner] - dt);
        }

        PalmCast *cast = &s_casts[move][owner];
        if (cast->phase == PHASE_INACTIVE) continue;
        const Agent *agent = Entity_GetAgent(owner);
        if (!cast->visualOnly && !OwnerAlive(agent)) {
            ClearCast(cast);
            continue;
        }

        float previousTime = cast->time;
        cast->time += dt;
        if (cast->phase == PHASE_WINDUP) {
            if (move == TTC_BE_CAN && !DecalSystem_IsAlive(cast->groundMark)) {
                ClearCast(cast);
                continue;
            }
            if (!cast->visualOnly && (Entity_IsStunned(owner) || Entity_IsFrozen(owner) ||
                                      Entity_IsSilenced(owner) || agent->dashTimer > 0.0f)) {
                ClearCast(cast);
                continue;
            }
            if (!cast->visualOnly && agent->lastCastSkillIndex == s_skillIds[move] &&
                agent->lastCastDamageScale > 0.0f) {
                cast->damageScale = agent->lastCastDamageScale;
            }
            if (cast->time < s_defs[move]->castSecs) continue;
            cast->time -= s_defs[move]->castSecs;
            previousTime = 0.0f;
            if (OwnerAlive(agent)) cast->origin = agent->position;
            Release(move, cast, owner);
        }

        if (cast->phase == PHASE_ACTIVE) {
            if (move == TTC_DAN_CAN) {
                Fly(cast, owner, cast->time - previousTime);
                continue;
            }
            if (move == TTC_HOANH_MACH) Sweep(cast, owner, previousTime);
            if (move == TTC_HOI_TUC) {
                while (cast->pulses < TTC_ZONE_PULSES &&
                       cast->time + 0.00001f >= (float)(cast->pulses + 1) * TTC_ZONE_PULSE_SECS) {
                    if (!cast->visualOnly) Pulse(cast, owner, agent);
                    cast->pulses++;
                }
            }
            if (cast->time >= timing->activeSecs) {
                ClearGroundMark(cast);
                EndActive(cast);
            }
        } else if (cast->phase == PHASE_RECOVERY && cast->time >= timing->recoverySecs) {
            ClearCast(cast);
        }
    }
}

static void DrawVine(Vector3 from, Vector3 to, VFX_WoodVineVariant variant, float radius,
                     float grow, float wither, unsigned int seed)
{
    float length = Vector3Distance(from, to);
    if (length < 0.02f || grow <= 0.0f || wither >= 1.0f) return;
    VFX_WoodVineConfig config = VFX_WoodVine_DefaultConfig();
    config.startPos = from;
    config.targetPos = to;
    config.length = length;
    config.baseRadius = radius * (0.90f + 0.02f * (float)(seed % 11u));
    config.variant = variant;
    config.style = WOOD_VINE_STYLE_JADE_EMERALD;
    config.combo = WOOD_VINE_COMBO_BARE_STEM;
    config.enableLeaves = false;
    config.enableFlowers = false;
    config.enableThorns = false;
    config.enableTwin = false;
    config.castShadow = false;
    config.growth = grow;
    config.wither = wither;
    config.seed = seed;
    config.swayAmp = 0.025f;
    config.coilRadius = 0.0f;
    VFX_ComposeWoodVine(&config);
}

static void DrawGuard(const PalmCast *cast, const Agent *agent, float grow, float wither)
{
    Vector3 origin = OwnerAlive(agent) ? agent->position : cast->origin;
    VFX_WoodVineConfig config = VFX_WoodVine_DefaultConfig();
    config.startPos = AtHeight(origin, 0.33f);
    config.targetPos = origin;
    config.targetRadius = kMoves[TTC_HO_TAM].radius;
    config.targetHeight = 1.02f;
    config.length = 1.12f;
    config.baseRadius = 0.055f;
    config.variant = WOOD_VINE_VARIANT_ENTANGLE;
    config.style = WOOD_VINE_STYLE_JADE_EMERALD;
    config.combo = WOOD_VINE_COMBO_BARE_STEM;
    config.enableLeaves = false;
    config.enableFlowers = false;
    config.enableThorns = false;
    config.enableTwin = false;
    config.castShadow = false;
    config.growth = grow;
    config.wither = wither;
    config.seed = cast->seed;
    config.coilRadius = 0.06f;
    config.coilTurns = 1.2f;
    VFX_ComposeWoodVine(&config);
}

static Vector3 FanDir(Vector3 aim, float angle)
{
    return (Vector3){ aim.x * cosf(angle) + aim.z * sinf(angle), 0.0f,
                      aim.z * cosf(angle) - aim.x * sinf(angle) };
}

static float SmoothPhase(float start, float end, float progress)
{
    float t = Clamp((progress - start) / (end - start), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static void DrawSweep(const PalmCast *cast, float range, float fade)
{
    /* One advancing vine front, subdivided into short root spans on terrain. */
    Vector3 previous = { 0 };
    for (int i = 0; i <= 6; i++) {
        float angle = TTC_FAN_HALF_ANGLE * ((float)i / 3.0f - 1.0f);
        Vector3 point = AtGround(Vector3Add(cast->origin, Vector3Scale(FanDir(cast->aim, angle), range)),
                                 0.46f);
        if (i > 0) {
            DrawVine(previous, point, WOOD_VINE_VARIANT_SERPENTINE, 0.061f, 1.0f, fade,
                     cast->seed + (unsigned int)i);
        }
        previous = point;
    }
}

void Ttc_Draw(TtcMove move)
{
    const MoveTiming *timing = &kMoves[move];
    for (int owner = 0; owner < MAX_AGENTS; owner++) {
        const PalmCast *cast = &s_casts[move][owner];
        bool released = cast->phase == PHASE_ACTIVE;
        if (!released && !(move == TTC_DAN_CAN && cast->phase == PHASE_RECOVERY)) continue;

        float progress = timing->activeSecs > 0.0f ? Clamp(cast->time / timing->activeSecs, 0.0f, 1.0f) : 0.0f;
        float grow = SmoothPhase(0.0f, 0.30f, progress);
        float wither = SmoothPhase(0.55f, 1.0f, progress);
        Vector3 palm = AtHeight(Vector3Add(cast->origin, Vector3Scale(cast->aim, 0.28f)), 0.86f);
        switch (move) {
            case TTC_THON_MACH:
                DrawVine(palm, cast->impact, WOOD_VINE_VARIANT_SERPENTINE, 0.057f,
                         grow, wither, cast->seed);
                break;
            case TTC_DAN_CAN: {
                Vector3 tail = Vector3Subtract(cast->head, Vector3Scale(cast->aim, fminf(cast->travel, 0.9f)));
                float fade = released ? 0.0f : Clamp(cast->time / timing->recoverySecs, 0.0f, 1.0f);
                DrawVine(tail, cast->head, WOOD_VINE_VARIANT_SPIKE_SPEAR, timing->radius * 0.36f,
                         1.0f, fade, cast->seed);
                break;
            }
            case TTC_HOANH_MACH:
                DrawSweep(cast, timing->reach * progress, wither);
                break;
            case TTC_BE_CAN:
                for (int i = 0; i < 5; i++) {
                    float angle = (float)i * (2.0f * PI / 5.0f) + (float)(cast->seed % 11u) * 0.15f;
                    Vector3 dir = { cosf(angle), 0.0f, sinf(angle) };
                    Vector3 foot = AtGround(Vector3Add(cast->center, Vector3Scale(dir, timing->radius * 0.84f)), 0.04f);
                    Vector3 tip = AtGround(Vector3Add(cast->center, Vector3Scale(dir, 0.65f)), 1.45f);
                    DrawVine(foot, tip, WOOD_VINE_VARIANT_SERPENTINE, 0.11f, grow, wither,
                             cast->seed + (unsigned int)i);
                }
                break;
            case TTC_DOAN_MACH:
                for (int i = -1; i <= 1; i++) {
                    Vector3 side = { cast->aim.z, 0.0f, -cast->aim.x };
                    Vector3 shoulder = Vector3Add(palm, Vector3Scale(side, 0.48f * (float)i));
                    shoulder.y += 0.16f * (float)(i * i);
                    DrawVine(shoulder, cast->impact, WOOD_VINE_VARIANT_SPIKE_SPEAR,
                             i == 0 ? 0.16f : 0.095f, grow, wither,
                             cast->seed + (unsigned int)(i + 1));
                }
                break;
            case TTC_HO_TAM:
                if (grow > 0.0f) DrawGuard(cast, Entity_GetAgent(owner), grow, wither);
                break;
            case TTC_HOI_TUC:
            default:
                break;
        }
    }
}

void Ttc_Unload(TtcMove move)
{
    for (int owner = 0; owner < MAX_AGENTS; owner++) {
        ClearCast(&s_casts[move][owner]);
        if (move == TTC_THON_MACH) s_setBonusCooldown[owner] = 0.0f;
    }
}
