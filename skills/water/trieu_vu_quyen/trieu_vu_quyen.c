#include "skills/water/trieu_vu_quyen/trieu_vu_quyen.h"
#include "skills/water/trieu_vu_quyen/trieu_vu_internal.h"
#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "skills/skill_helper.h"
#include "core/composition/visual_composer.h"
#include "core/liquid/liquid_surface.h"
#include "entities/entities.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TVQ_KNOTS 17

typedef struct {
    const char *clip;
    float releasePhase;   /* Fraction of the clip at full extension */
    float reach, travel, recovery;
    float radius;
    int hands;
} Motion;

/* Peak extension measured from humanoid_anims.glb, in normalized clip time.
 * Travel starts at extension. Recovery can outlast the actor's follow-through. */
static const Motion kMotion[TVQ_COUNT] = {
    [TVQ_DAN_LUU]   = { "cross_punch",                 .57f, 2.30f, .11f, .15f, .128f, 1 },
    [TVQ_HOI_LAN]   = { "hook_punch",                  .52f, 3.50f, .21f, .23f, .158f, 1 },
    [TVQ_TAO_TRIEU] = { "leg_sweep",                   .48f, 2.65f, .14f, .24f, .155f, 1 },
    [TVQ_XUYEN_HA]  = { "standing_2h_magic_attack_02", .605f, 5.20f, .35f, .20f, .148f, 2 },
    [TVQ_HAI_TRIEU] = { "standing_2h_magic_attack_03", .73f, 5.60f, .45f, .23f, .222f, 2 },
    [TVQ_HU_THUY]   = { "two_hand_spell_casting",      .47f,  .85f, .11f, .22f, .108f, 2 },
    [TVQ_LOC_VU]    = { "standing_2h_cast_spell_01",   .685f, .90f, .12f, .22f, .096f, 2 }
};

typedef struct {
    bool active, preview, admitted, hit;
    float age, scale;
    Vector3 origin, forward, side;
    Vector3 velocity[2];
    Vector3 water[2][TVQ_KNOTS];
    unsigned int struck[(MAX_AGENTS + 31) / 32];
} Cast;

typedef struct {
    int index, count;
    const VoHocSkillDef *def;
    Cast casts[MAX_AGENTS];
} SchoolMove;

static SchoolMove s_moves[TVQ_COUNT];

void TrieuVuQuyen_ResetState(void) {
    for (int m = 0; m < TVQ_COUNT; ++m) TVQ_Abort(m, -1);
}

bool TrieuVuQuyen_IsActive(int id) {
    if (id < 0 || id >= MAX_AGENTS) return false;
    for (int m = 0; m < TVQ_COUNT; ++m) {
        const SchoolMove *s = &s_moves[m];
        if (s->casts[id].active && s->casts[id].age < s->def->castSecs / kMotion[m].releasePhase)
            return true;
    }
    return false;
}

bool TVQ_Active(TVQMove move, int id) {
    if (id < 0) return s_moves[move].count > 0;
    return id < MAX_AGENTS && s_moves[move].casts[id].active;
}

void TVQ_Abort(TVQMove move, int id) {
    SchoolMove *s = &s_moves[move];
    if (id < 0) {
        memset(s->casts, 0, sizeof(s->casts));
        s->count = 0;
    } else if (TVQ_Active(move, id)) {
        s->casts[id].active = false;
        --s->count;
    }
}

void TVQ_Init(TVQMove move, const char *name, void (*abortFn)(int), bool (*activeFn)(int)) {
    SchoolMove *s = &s_moves[move];
    TVQ_Abort(move, -1);
    s->def = VoHoc_FindByName(name);
    s->index = Skill_GetIndexByName(name);
    if (!s->def || s->index < 0) {
        TraceLog(LOG_ERROR, "Triều Vũ Quyền missing skill %s", name);
        return;
    }
    RegisterSkillManaCost(s->index, s->def->mana);
    RegisterSkillCooldown(s->index, s->def->cooldown);
    RegisterSkillCastAnimSeconds(s->index, s->def->castSecs / kMotion[move].releasePhase);
    RegisterSkillAbort(s->index, abortFn);
    RegisterSkillLifecycleQuery(s->index, activeFn);
    SetSkillOverrides(s->index, CAST_PATH_PROJECTILE, CAST_ANCHOR_CASTER, 1, 1.0f);
}

static Vector3 LocalPoint(const Cast *c, float ahead, float across, float y) {
    Vector3 p = Vector3Add(c->origin, Vector3Add(Vector3Scale(c->forward, ahead),
                                               Vector3Scale(c->side, across)));
    p.y += y;
    return p;
}

static Vector3 Socket(const Cast *c, TVQMove move, int id, int hand, const Agent *a) {
    const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(id);
    bool foot = move == TVQ_TAO_TRIEU;
    const char *bone = foot ? "mixamorig:RightFoot" : hand ? "mixamorig:LeftHand" : "mixamorig:RightHand";
    Vector3 p;
    if (a && anim && SkillHelper_GetBoneWorldPos(anim, a->position, a->facingYaw, bone,
                                                (Vector3){ 0 }, &p)) {
        float d2 = Vector3DistanceSqr(p, a->position);
        if (d2 > .0025f && d2 < 9.0f) return p;
    }
    return LocalPoint(c, .42f, hand ? .28f : -.28f, foot ? .24f : 1.10f);
}

void TVQ_Cast(TVQMove move, int id, Vector3 start, Vector3 target, SkillParams params) {
    SchoolMove *s = &s_moves[move];
    if (id < 0 || id >= MAX_AGENTS || !s->def || s->index < 0) return;
    bool preview = SkillManager_IsFreeCast();
    const Agent *a = Entity_GetAgent(id);
    if (!preview && (!a || !a->active || a->health <= 0)) return;
    Cast *c = &s->casts[id];
    if (!c->active) ++s->count;
    *c = (Cast){ .active = true, .preview = preview, .scale = 1.0f,
                 .origin = a && a->active ? a->position : start };
    if (params.level > 1 && a && a->lastCastSkillIndex == s->index)
        c->scale = fmaxf(1.0f, a->lastCastDamageScale);
    Vector3 dir = Vector3Subtract(target, c->origin);
    dir.y = 0.0f;
    float yaw = a ? a->facingYaw : 0.0f;
    c->forward = Vector3LengthSqr(dir) < .0001f ? (Vector3){ sinf(yaw), 0, cosf(yaw) } : Vector3Normalize(dir);
    c->side = (Vector3){ c->forward.z, 0, -c->forward.x };
    for (int h = 0; h < kMotion[move].hands; ++h) {
        Vector3 p = Socket(c, move, id, h, a);
        for (int i = 0; i < TVQ_KNOTS; ++i) c->water[h][i] = p;
    }
    Skill_RequestAnimExact(id, kMotion[move].clip, s->def->castSecs / kMotion[move].releasePhase);
    PlayCastSound(EFFECT_PRESET_WATER_SPLASH);
}

static float Amount(const VoHocSkillDef *d, VoHocFx fx) {
    for (int i = 0; i < d->fxCount; ++i)
        if (d->fx[i].fx == fx) return d->fx[i].amount;
    return 0.0f;
}

/* Respect the shared Water mark and its immunity window. Metal feeds Water,
 * unspent Water can still be consumed by Wood. */
static void Mark(int id, int target) {
    int amount = 1;
    if (Entity_GetMarkStacks(target, 4) > 0) {
        Entity_ConsumeMarks(target, 4);
        ++amount;
    }
    if (Entity_AddMark(target, 0, amount, TVKP_FROST_MARK_STACKS, TVKP_FROST_MARK_DURATION)
            < TVKP_FROST_MARK_STACKS) return;
    Entity_ConsumeMarks(target, 0);
    Entity_ApplyFreeze(target, TVKP_FROST_MARK_FREEZE_SECS);
    Entity_SetMarkImmune(target, 0, 3.0f);
    int pieces = VoHoc_GetAgentSetTier(id, VH_SET_TRIEU_VU_QUYEN);
    if (pieces >= VO_HOC_TIER_MINOR_COUNT) Entity_RestoreMana(id, 2.0f);
    if (pieces >= VO_HOC_TIER_MAJOR_COUNT) Entity_AddShield(id, 2.5f, 2.0f);
}

/* Sample the same advancing front as the guide, sweeping the interval between
 * ticks. A target already struck cannot be hit again when the water retracts. */
static void Contact(TVQMove move, Cast *c, int id, float prev, float front) {
    const VoHocSkillDef *d = s_moves[move].def;
    if (d->role == VH_ROLE_SUPPORT) {
        if (!c->hit) {
            if (move == TVQ_HU_THUY) Entity_AddShield(id, Amount(d, VH_FX_SHIELD) * c->scale, 3.0f);
            else {
                Entity_Cleanse(id);
                Entity_Heal(id, Amount(d, VH_FX_HEAL) * c->scale);
            }
            c->hit = true;
        }
        return;
    }
    if (c->hit && d->shape == VH_SHAPE_SINGLE) return;
    int targets[MAX_AGENTS];
    int count = Entity_GetNearbyTargets(c->origin, front + 1.6f, targets, MAX_AGENTS);
    for (int n = 0; n < count; ++n) {
        int target = targets[n];
        if (target == id || !Entity_CanDamageTarget(id, target)) continue;
        unsigned int bit = 1u << (target & 31);
        if (c->struck[target / 32] & bit) continue;
        const Agent *a = Entity_GetAgent(target);
        if (!a) continue;
        Vector3 delta = Vector3Subtract(a->position, c->origin);
        if (fabsf(delta.y) > (move == TVQ_TAO_TRIEU ? .85f : 1.6f)) continue;
        float x = Vector3DotProduct(delta, c->forward);
        float z = fabsf(Vector3DotProduct(delta, c->side));
        float width = move == TVQ_TAO_TRIEU ? .40f + x * .92f :
                      move == TVQ_HAI_TRIEU ? .38f + x * .40f :
                      move == TVQ_HOI_LAN ? .90f : .57f;
        if (x < prev - .35f || x > front + .25f || z > width) continue;
        c->struck[target / 32] |= bit;
        Entity_ApplyDamageFrom(target, id, d->baseDamage, c->scale,
                               Vector3Scale(c->forward, Amount(d, VH_FX_KB)));
        if (a->active && a->health > 0) {
            float slow = Amount(d, VH_FX_SLOW);
            float pull = Amount(d, VH_FX_PULL);
            if (slow > 0) Entity_AddModifier(target, .80f, slow / .20f);
            if (pull > 0) Entity_ApplyPull(target, c->origin, pull / .28f, .28f);
            if (Amount(d, VH_FX_FROST_MARK) > 0) Mark(id, target);
        }
        if (!c->hit) PlayImpactSound(EFFECT_PRESET_WATER_SPLASH);
        c->hit = true;
        if (d->shape == VH_SHAPE_SINGLE) break;
    }
}

/* The first knot tracks the joint exactly. Gather from below the hand, then
 * unroll outward. Keep the central opening of the two-handed poses clear. */
static Vector3 Guide(const Cast *c, TVQMove move, Vector3 socket, int h, float u,
                     float wind, float release, float fall) {
    float side = h ? 1.0f : -1.0f;
    float lift = move == TVQ_TAO_TRIEU ? .12f : .66f;
    float theta = u * 3.8f + wind * 2.6f;
    Vector3 coil = LocalPoint(c, .40f + .31f * cosf(theta),
                              side * (.53f + .32f * sinf(theta)),
                              .16f + lift * wind + .25f * cosf(theta));
    Vector3 gather = Vector3Lerp(socket, coil, u * wind);
    /* A quick reversal drags the tail behind the elbow or heel. */
    gather = Vector3Subtract(gather, Vector3Scale(c->velocity[h], .050f * u * wind));
    float arch = sinf(PI * u);
    float x = kMotion[move].reach * release;
    float width = 0, height = 1.08f;
    float along = u;
    switch (move) {
        case TVQ_DAN_LUU:
            width = -.20f * arch;
            height += .19f * arch;
            break;
        case TVQ_HOI_LAN:
            width = .92f * sinf(1.7f * PI * u) * u;
            height += .42f * sinf(PI * 1.5f * u);
            along = sinf(1.95f * u) * (1.0f - fall * .76f);
            break;
        case TVQ_TAO_TRIEU: {
            /* The ankle sweeps the leading crescent across the low guard. */
            float sweep = Clamp((u - .32f) / .68f, 0, 1);
            width = x * .91f * (2.0f * sweep - 1.0f);
            height = .20f + .32f * sweep;
            along = fminf(1, u / .32f) - .15f * powf(2.0f * sweep - 1.0f, 2);
            break;
        }
        case TVQ_XUYEN_HA: {
            float twist = PI * (u * 2.4f - release);
            width = side * cosf(twist) * .39f * arch;
            height += side * sinf(twist) * .42f * arch;
            break;
        }
        case TVQ_HAI_TRIEU: {
            /* Each palm carries one half of a rolling lip, curling back over
             * itself. The crests meet at the centre of the damage front. */
            float edge = Clamp((u - .46f) / .54f, 0, 1);
            along = fminf(1, u / .46f) - .08f * cosf(2 * PI * edge);
            width = side * .40f * x * (1 - edge);
            height = .44f + 1.26f * sinf(PI * edge) + .34f * u;
            break;
        }
        case TVQ_HU_THUY:
            x = .69f;
            along = 1.0f;
            width = side * .69f * sinf(PI * u);
            height = 1.04f + .65f * cosf(PI * u);
            break;
        case TVQ_LOC_VU:
            along = .55f * cosf(4.4f * u);
            width = side * .73f * sinf(4.4f * u);
            height = 1.85f - u * 1.76f;
            break;
        default: break;
    }
    float rise = Clamp(release * 3.0f, 0, 1);
    Vector3 point = LocalPoint(c, x * along, width, height);
    /* Blend away the origin offset near the moving wrist. */
    point = Vector3Lerp(socket, point, Clamp(5.0f * u, 0, 1));
    Vector3 result = Vector3Lerp(gather, point, rise);
    result.y -= fall * fall * u * .90f;
    result.y = fmaxf(result.y, c->origin.y + .09f);
    return result;
}

void TVQ_Update(TVQMove move, float dt) {
    SchoolMove *s = &s_moves[move];
    if (s->count == 0 || dt <= 0) return;
    const Motion *m = &kMotion[move];
    float windup = s->def->castSecs;
    for (int id = 0; id < MAX_AGENTS; ++id) {
        Cast *c = &s->casts[id];
        if (!c->active) continue;
        const Agent *a = Entity_GetAgent(id);
        float before = c->age - windup;
        if (!c->preview && (!a || !a->active || a->health <= 0 ||
            (before < 0 && (Entity_IsStunned(id) || Entity_IsFrozen(id))))) {
            TVQ_Abort(move, id);
            continue;
        }
        if (a && a->active && (before < 0 || s->def->role == VH_ROLE_SUPPORT)) c->origin = a->position;
        c->age += dt;
        float t = c->age - windup;
        float wind = Clamp(c->age / windup, 0, 1);
        float release = Clamp(t / m->travel, 0, 1);
        float fall = Clamp((t - m->travel) / m->recovery, 0, 1);
        if (!c->preview && t >= 0 && before < m->travel)
            Contact(move, c, id, m->reach * fmaxf(0, before / m->travel), m->reach * release);
        if (fall >= 1) {
            TVQ_Abort(move, id);
            continue;
        }
        for (int h = 0; h < m->hands; ++h) {
            Vector3 socket = Socket(c, move, id, h, a);
            Vector3 *water = c->water[h];
            Vector3 v = Vector3Scale(Vector3Subtract(socket, water[0]), 1.0f / dt);
            float speed = Vector3Length(v);
            if (speed > 8.0f) v = Vector3Scale(v, 8.0f / speed);
            c->velocity[h] = Vector3Lerp(c->velocity[h], v, 1.0f - expf(-26.0f * dt));
            water[0] = socket;
            for (int i = 1; i < TVQ_KNOTS; ++i) {
                float u = (float)i / (TVQ_KNOTS - 1);
                Vector3 guide = Guide(c, move, socket, h, u, wind, release, fall);
                /* Exponential response in seconds. More inertia near the tip
                 * on gather, tighter coupling when the arm drives forward. */
                float rate = t < 0 ? 43.0f - 29.0f * u : 64.0f;
                water[i] = Vector3Lerp(water[i], guide, 1.0f - expf(-rate * dt));
            }
        }
    }
}

/* Adaptive spacing joins fast-moving bends without a row of visible beads.
 * Radius modulation travels along the stream with the pressure pulse. */
static void Submit(const Vector3 *p, float radius, float time, float fall) {
    for (int i = 1; i < TVQ_KNOTS; ++i) {
        float length = Vector3Distance(p[i - 1], p[i]);
        int steps = (int)Clamp(ceilf(length / (.63f * radius)), 1, 14);
        for (int j = 1; j <= steps; ++j) {
            float f = (float)j / steps;
            float u = (i - 1 + f) / (TVQ_KNOTS - 1);
            float pulse = .80f + .32f * u + .09f * sinf(13.0f * u - time * 19.0f);
            float r = radius * pulse * Clamp(1.0f + .32f * u - 1.32f * fall, 0, 1);
            if (r < .012f) continue;
            LiquidSurface_RegisterParticle(Vector3Lerp(p[i - 1], p[i], f), r);
        }
    }
}

void TVQ_Draw(TVQMove move) {
    SchoolMove *s = &s_moves[move];
    if (s->count == 0) return;
    const Motion *m = &kMotion[move];
    LiquidSurfacePriority priority = move == TVQ_HAI_TRIEU ? LIQUID_PRIORITY_ULTIMATE : LIQUID_PRIORITY_CAST;
    LiquidDesc water = LiquidSurface_ProfileDesc(LIQUID_MOTION_WATER);
    for (int id = 0; id < MAX_AGENTS; ++id) {
        Cast *c = &s->casts[id];
        if (!c->active || c->age <= 0.0f) continue;
        float t = c->age - s->def->castSecs;
        float fall = Clamp((t - m->travel) / m->recovery, 0, 1);
        float radius = m->radius * Clamp(.28f + 4.2f * c->age, .28f, 1.0f);
        float extent = m->reach * Clamp(t / m->travel, 0, 1);
        Vector3 center = LocalPoint(c, .5f * extent, 0, .95f);
        float bounds = 1.2f + .60f * extent;
        /* Animation can step after the skill update. Correct just the anchor
         * and nearby knots to the rendered pose without advancing simulation. */
        Vector3 path[2][TVQ_KNOTS];
        const Agent *a = Entity_GetAgent(id);
        for (int h = 0; h < m->hands; ++h) {
            Vector3 socket = Socket(c, move, id, h, a);
            Vector3 delta = Vector3Subtract(socket, c->water[h][0]);
            for (int i = 0; i < TVQ_KNOTS; ++i)
                path[h][i] = Vector3Add(c->water[h][i], Vector3Scale(delta, fmaxf(0, 1.0f - .25f * i)));
        }
        if (LiquidSurface_RequestBody(priority, center, bounds, c->admitted)) {
            c->admitted = true;
            LiquidSurface_BindMaterial(&water);
            LiquidSurface_SetReconstructionRadiusFor(priority, radius);
            LiquidSurface_HintBody(center, bounds);
            for (int h = 0; h < m->hands; ++h) Submit(path[h], radius, c->age, fall);
        } else {
            VFX_BeginWaterStreams(c->age);
            for (int h = 0; h < m->hands; ++h)
                VFX_DrawWaterStreamOnPath(path[h], TVQ_KNOTS, radius * (1 - fall),
                                          1.0f, 1.0f, c->age, h * PI);
            VFX_EndWaterStreams();
        }
    }
}
