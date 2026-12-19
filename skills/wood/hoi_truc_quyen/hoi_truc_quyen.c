#include "skills/wood/hoi_truc_quyen/hoi_truc_internal.h"
#include "skills/wood/hoi_truc_quyen/truc_an.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "skills/skill_helper.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Moves can overlap during recovery, so ending one cannot clear another's stance. */
static unsigned char stanceCount[MAX_AGENTS];

bool HoiTrucQuyen_IsActive(int agentId) {
    return agentId >= 0 && agentId < MAX_AGENTS && stanceCount[agentId] > 0;
}

void HTQ_Init(HTQMove *m, const char *name, const char *clip, float reach, float angle, float height,
              float recovery, void (*abortCast)(int), bool (*active)(int)) {
    HTQ_Abort(m, -1);
    memset(m, 0, sizeof(*m));
    int index = Skill_GetIndexByName(name);
    m->def = VoHoc_FindByName(name);
    if (!m->def || index < 0) {
        TraceLog(LOG_ERROR, "Hồi Trúc Quyền missing registry entry %s", name);
        return;
    }
    m->clip = clip;
    m->index = index;
    m->reach = reach;
    m->halfAngle = angle * DEG2RAD;
    m->height = height;
    m->recovery = recovery;
    RegisterSkillManaCost(index, m->def->mana);
    RegisterSkillCooldown(index, m->def->cooldown);
    RegisterSkillCastAnimSeconds(index, m->def->castSecs + recovery);
    RegisterSkillAbort(index, abortCast);
    RegisterSkillLifecycleQuery(index, active);
    SetSkillOverrides(index, CAST_PATH_PROJECTILE, CAST_ANCHOR_CASTER, 1, 1.0f);
}

void HTQ_Abort(HTQMove *m, int id) {
    if (id < 0) {
        for (int i = 0; m->count && i < MAX_AGENTS; i++) HTQ_Abort(m, i);
    } else if (id < MAX_AGENTS && m->casts[id].active) {
        m->casts[id].active = false;
        m->count--;
        stanceCount[id]--;
    }
}

void HTQ_Cast(HTQMove *m, int id, Vector3 start, Vector3 aim, SkillParams params) {
    if (!m->def || id < 0 || id >= MAX_AGENTS) return;
    const Agent *a = Entity_GetAgent(id);
    bool replay = SkillManager_IsFreeCast();
    if (!replay && (!a || !a->active || a->health <= 0)) return;
    Vector3 origin = a ? a->position : start;
    Vector3 dir = Vector3Subtract(aim, origin);
    dir.y = 0;
    float yaw = a ? a->facingYaw : 0;
    if (Vector3LengthSqr(dir) < 0.0001f)
        dir = (Vector3){sinf(yaw), 0, cosf(yaw)};

    float scale = 1;
    if (a && params.level > 1 && a->lastCastSkillIndex == m->index)
        scale = fmaxf(1, a->lastCastDamageScale);
    if (!m->casts[id].active) {
        m->count++;
        stanceCount[id]++;
    }
    m->casts[id] = (HTQCast){0, scale, origin, Vector3Normalize(dir), true, replay};
    Skill_RequestAnim(id, m->clip, m->def->castSecs + m->recovery);
}

static bool Knot(int target) {
    const int wood = 1, water = 0;
    if (Entity_AddMark(target, wood, 1, HTQ_MARK_STACKS, 5.0f) < HTQ_MARK_STACKS) return false;
    Entity_ConsumeMarks(target, wood);
    float soak = Entity_GetMarkStacks(target, water) > 0 ? 0.10f : 0;
    Entity_ApplyRoot(target, HTQ_ROOT_SECS + soak);
    return true;
}

static void Lift(int target, const Agent *a, float seconds) {
    /* Stun owns DR. Match the ballistic flight to the same lockout at g = 5 m/s². */
    int dr = a->ccDrCount;
    if (dr >= 3 || a->isStatic) return;
    float airtime = seconds * (dr == 2 ? 0.25f : dr == 1 ? 0.5f : 1.0f);
    Entity_ApplyStun(target, seconds);
    Entity_ApplyLaunch(target, 2.5f * airtime, (Vector3){0});
}

static float Amount(const VoHocSkillDef *d, VoHocFx fx) {
    for (int i = 0; i < d->fxCount; i++)
        if (d->fx[i].fx == fx) return d->fx[i].amount;
    return 0;
}

static bool Hit(const VoHocSkillDef *d, int id, const HTQCast *c, int target) {
    const Agent *a = Entity_GetAgent(target);
    Vector3 delta = Vector3Subtract(a->position, c->origin);
    delta.y = 0;
    Vector3 out = Vector3Normalize(delta);
    Entity_ApplyDamageFrom(target, id, d->baseDamage, c->scale,
                           Vector3Scale(out, Amount(d, VH_FX_KB)));
    if (!a->active || a->health <= 0) return false;
    float slow = Amount(d, VH_FX_SLOW);
    if (slow > 0) Entity_AddModifier(target, 0.70f, slow / 0.30f);
    float pull = Amount(d, VH_FX_PULL);
    if (pull > 0 && !a->isStatic) {
        float travel = fminf(pull, Vector3Length(delta) - 0.65f);
        if (travel > 0)
            Entity_ApplyPull(target, Vector3Subtract(a->position, Vector3Scale(out, travel)),
                             travel / 0.26f, 0.26f);
    }
    float lift = Amount(d, VH_FX_LAUNCH);
    if (lift > 0) Lift(target, a, lift);
    return Knot(target);
}

static void Release(const HTQMove *m, int id, const HTQCast *c) {
    const VoHocSkillDef *d = m->def;
    if (d->role == VH_ROLE_SUPPORT) {
        if (Amount(d, VH_FX_CLEANSE) > 0) Entity_Cleanse(id);
        float heal = Amount(d, VH_FX_HEAL);
        float shield = Amount(d, VH_FX_SHIELD);
        if (heal > 0) Entity_Heal(id, heal * c->scale);
        if (shield > 0) Entity_AddShield(id, shield * c->scale, 1.5f);
        return;
    }

    /* Aim is locked at windup. Re-query live positions once, at contact. */
    int ids[MAX_AGENTS], nearest = -1;
    float best = m->reach * m->reach, limit = cosf(m->halfAngle);
    int count = Entity_GetNearbyTargets(c->origin, sqrtf(best + m->height * m->height), ids, MAX_AGENTS);
    bool bound = false;
    for (int i = 0; i < count; i++) {
        int target = ids[i];
        if (target == id || !Entity_CanDamageTarget(id, target)) continue;
        const Agent *a = Entity_GetAgent(target);
        Vector3 delta = Vector3Subtract(a->position, c->origin);
        if (fabsf(delta.y) > m->height) continue;
        delta.y = 0;
        float dist = Vector3LengthSqr(delta);
        if (dist > best || Vector3DotProduct(delta, c->forward) < sqrtf(dist) * limit) continue;
        if (d->shape == VH_SHAPE_SINGLE) {
            nearest = target;
            best = dist;
        } else if (Hit(d, id, c, target)) bound = true;
    }
    if (nearest >= 0) bound = Hit(d, id, c, nearest);
    if (bound) {
        /* One refund per release, even when the sweep binds several opponents. */
        int tier = VoHoc_GetAgentSetTier(id, d->setId);
        if (tier >= VO_HOC_TIER_MINOR_COUNT) Entity_RestoreMana(id, 1.0f);
        if (tier >= VO_HOC_TIER_MAJOR_COUNT) Entity_AddModifier(id, 1.20f, 0.5f);
    }
}

void HTQ_Update(HTQMove *m, float dt) {
    if (!m->count || dt <= 0) return;
    for (int id = 0; id < MAX_AGENTS; id++) {
        HTQCast *c = &m->casts[id];
        if (!c->active) continue;
        const Agent *a = Entity_GetAgent(id);
        float windup = m->def->castSecs;
        if (!c->replay && (!a || !a->active || a->health <= 0 || a->vState == AGENT_RING_OUT_FALLING ||
            (c->age < windup && (Entity_IsStunned(id) || Entity_IsFrozen(id))))) {
            HTQ_Abort(m, id);
            continue;
        }
        if (a && a->active) c->origin = a->position;
        float prev = c->age;
        c->age += dt;
        if (!c->replay && prev < windup && c->age >= windup) Release(m, id, c);
        if (c->age >= windup + m->recovery) HTQ_Abort(m, id);
    }
}

Vector3 HTQ_Offset(const HTQPose *p, float forward, float side, float height) {
    Vector3 v = Vector3Add(Vector3Scale(p->forward, forward), Vector3Scale(p->right, side));
    v.y = height;
    return v;
}

Vector3 HTQ_Point(const HTQPose *p, float forward, float side, float height) {
    return Vector3Add(p->origin, HTQ_Offset(p, forward, side, height));
}

Vector3 HTQ_Joint(const HTQPose *p, const char *bone, Vector3 fallback) {
    const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(p->caster);
    Vector3 world;
    if (anim && SkillHelper_GetBoneWorldPos(anim, p->origin, p->yaw, bone, (Vector3){0}, &world)
        && Vector3DistanceSqr(world, p->origin) > 0.0025f) return world;
    return fallback;
}

static float Ease(float t) {
    t = Clamp(t, 0, 1);
    return t * t * (3 - 2 * t);
}

void HTQ_Draw(const HTQMove *m, void (*draw)(const HTQPose *)) {
    if (!m->count) return;
    for (int id = 0; id < MAX_AGENTS; id++) {
        const HTQCast *c = &m->casts[id];
        if (!c->active) continue;
        float t = c->age / m->def->castSecs;
        HTQPose p = {
            .origin = c->origin, .forward = c->forward,
            /* The rig faces +Z at zero yaw. Its anatomical right is -X. */
            .right = {-c->forward.z, 0, c->forward.x},
            .load = Ease(t / 0.70f), .snap = Ease((t - 0.65f) / 0.35f),
            .recoil = Ease((c->age - m->def->castSecs) / m->recovery),
            .reach = m->reach, .yaw = atan2f(c->forward.x, c->forward.z), .caster = id,
            .stem = VFX_WoodVine_DefaultConfig()
        };
        p.stem.variant = WOOD_VINE_VARIANT_BAMBOO;
        p.stem.combo = WOOD_VINE_COMBO_BARE_STEM;
        p.stem.style = WOOD_VINE_STYLE_JADE_EMERALD;
        p.stem.targetRadius = 0;
        p.stem.growth = Ease(t / 0.45f) * (1 - p.recoil);
        p.stem.sapPhase = c->age * 6;
        p.stem.seed = 3817u + (unsigned)id * 43u;
        if (p.stem.growth > 0.01f) draw(&p);
    }
}
