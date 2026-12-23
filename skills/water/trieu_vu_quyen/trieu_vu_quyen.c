#include "skills/water/trieu_vu_quyen/trieu_vu_quyen.h"
#include "skills/water/trieu_vu_quyen/trieu_vu_internal.h"
#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "skills/skill_helper.h"
#include "core/composition/visual_composer.h"
#include "core/liquid/liquid_surface.h"
#include "core/liquid/liquid_impact.h"
#include "core/map_manager.h"
#include "core/path_spline.h"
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
    Vector3 firstContact;
    float hitDistance;
    int splashes;
    Vector3 origin, forward, side;
    Vector3 velocity[2];
    // One detached droplet per knot. Birth time is tied to the advancing pulse.
    Vector3 shedPosition[2][TVQ_KNOTS], shedVelocity[2][TVQ_KNOTS];
    Vector3 water[2][TVQ_KNOTS];
    unsigned int struck[(MAX_AGENTS + 31) / 32];
} Cast;

typedef struct {
    int index, count;
    const VoHocSkillDef *def;
    Cast casts[MAX_AGENTS];
} SchoolMove;

static SchoolMove s_moves[TVQ_COUNT];

/* A pulse crosses a continuous line of coupled columns. The palms lift
 * the two shoulders of the wave. After release their momentum travels
 * sideways along the lip instead of tracking the character's idle pose. */
#define CREST_COLS 39
typedef struct {
    float elevation[CREST_COLS], velocity[CREST_COLS];
    Vector3 spray[CREST_COLS], launch[CREST_COLS];
    float sprayAge[CREST_COLS];
} Crest;
static Crest s_crest[MAX_AGENTS];

static float Ease(float a, float b, float v) {
    float x = Clamp((v - a) / (b - a), 0, 1);
    return x * x * (3.0f - 2.0f * x);
}

static float WaveHalfWidth(float x) { return .38f + x * .40f; }

static void UpdateCrest(Crest *wave, const Cast *c, float dt, float t) {
    float duration = fminf(dt, .10f);
    int steps = (int)ceilf(duration * 120.0f);
    if (steps < 1) return;
    float step = duration / steps;
    for (int k = 0; k < steps; ++k) {
        float age = t - duration + (k + 1) * step;
        float drive = Ease(-.24f, -.04f, age) * (1 - Ease(.02f, .14f, age));
        for (int i = 0; i < CREST_COLS; ++i) {
            float w = 2.0f * i / (CREST_COLS - 1) - 1.0f;
            float y = wave->elevation[i];
            float lap = wave->elevation[i ? i-1 : i] + wave->elevation[i+1 < CREST_COLS ? i+1 : i] - 2*y;
            Vector3 v = c->velocity[w > 0];
            float hand = .55f * v.y + .45f * Vector3DotProduct(v, c->forward);
            float shoulder = fabsf(w) - .40f;
            float force = drive * (36.0f + 7.0f * hand) * expf(-shoulder * shoulder * 31.0f);
            wave->velocity[i] += (2200.0f * lap - 68.0f * y - 6.5f * wave->velocity[i] + force) * step;
        }
        for (int i = 0; i < CREST_COLS; ++i) wave->elevation[i] += wave->velocity[i] * step;
    }
}


void TrieuVuQuyen_ResetState(void) {
    for (int m = 0; m < TVQ_COUNT; ++m) TVQ_Abort(m, -1);
}

bool TrieuVuQuyen_IsActive(int id) {
    if (id < 0 || id >= MAX_AGENTS) return false;
    for (int m = 0; m < TVQ_COUNT; ++m) {
        const SchoolMove *s = &s_moves[m];
        if (s->casts[id].active)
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
    if (move == TVQ_HAI_TRIEU) s_crest[id] = (Crest){0};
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

// A moving character scatters the advancing front. Only the later landing
// has a fixed receiver where a pool or expanding ring can remain.
static void StrikeWater(TVQMove move, Cast *c, int id, Vector3 target, float x) {
    const Motion *m = &kMotion[move];
    float speed = m->reach / m->travel;
    float force = move == TVQ_HAI_TRIEU ? 1.0f : move == TVQ_DAN_LUU ? .58f : .77f;
    Vector3 normal = Vector3Negate(c->forward);
    Vector3 contact = Vector3Add(target, Vector3Scale(normal, .24f));
    contact.y += move == TVQ_TAO_TRIEU ? .27f : .82f;
    if (!c->hit) {
        c->firstContact = contact;
        c->hitDistance = Clamp(x, 0, m->reach);
    }
    if (move == TVQ_HAI_TRIEU) {
        float lane = Vector3DotProduct(Vector3Subtract(target, c->origin), c->side) / WaveHalfWidth(x);
        // Punch a trough at the target and redirect the displaced crest upward
        // on either side. Its neighbours continue down the damage cone.
        for (int i = 0; i < CREST_COLS; ++i) {
            float offset = (2.0f * i / (CREST_COLS - 1) - 1 - lane) * WaveHalfWidth(x);
            float d = fabsf(offset) - .43f;
            float impulse = 4.5f * expf(-d*d*18) - 8 * expf(-offset*offset*13);
            float *v = &s_crest[id].velocity[i];
            *v = Clamp(*v + impulse, -9, 9);
        }
    }
    // Bound the spray budget on crowds without changing damage or CC.
    if (c->splashes >= 3) return;
    ++c->splashes;
    Vector3 incoming = Vector3Scale(c->forward, speed * .56f);
    incoming.y = move == TVQ_TAO_TRIEU ? 1.8f : .85f;
    LiquidImpact_SpawnWater(&(LiquidImpactEvent){
        .hitPoint = contact, .hitNormal = normal, .initialVelocity = incoming,
        .scale = .60f + .65f * force, .force01 = force, .transientReceiver = true
    });
}

static bool Receiver(Vector3 *point, Vector3 *normal) {
    float x = point->x, z = point->z;
    *normal = (Vector3){0,1,0};
    if (!MapManager_SampleGroundSurfaceAt(x, z, point, normal) &&
        !MapManager_SampleHeightfieldAt(x, z, .08f, true, point, normal))
        *point = (Vector3){x, MapManager_GetGroundHeightAt(x, z), z};
    float surfaceY, depth;
    if (MapManager_GetWaterInfoAt(x, z, &surfaceY, &depth) && depth > .01f && surfaceY >= point->y) {
        *point = (Vector3){x, surfaceY, z};
        *normal = (Vector3){0,1,0};
        return true;
    }
    return false;
}

static void LandWater(TVQMove move, const Cast *c) {
    const Motion *m = &kMotion[move];
    bool support = s_moves[move].def->role == VH_ROLE_SUPPORT;
    bool wave = move == TVQ_HAI_TRIEU;
    bool sweep = move == TVQ_TAO_TRIEU;
    float force = wave ? 1 : support ? .24f : sweep ? .62f : .73f;
    // Wide waves break in the middle and along the two flanks. Use the
    // actual receiver at each point, even when the caster stands uphill.
    int sides = wave ? 1 : 0;
    for (int i = -sides; i <= sides; ++i) {
        Vector3 p = support ? c->origin : c->water[0][TVQ_KNOTS-1];
        if (wave) p = LocalPoint(c, m->reach - .24f - .35f * abs(i), 1.52f * i, 0);
        if (sweep) p = LocalPoint(c, m->reach * .94f, 0, 0);
        if (move == TVQ_DAN_LUU && c->hit) p = c->firstContact;
        if (move == TVQ_XUYEN_HA) p = Vector3Lerp(p, c->water[1][TVQ_KNOTS-1], .5f);
        Vector3 normal;
        bool lake = Receiver(&p, &normal);
        float power = force * (i == 0 ? 1 : .72f);
        float scale = .48f + .89f * power;
        Vector3 incoming = Vector3Scale(c->forward, support ? 0 : move == TVQ_HOI_LAN ? -1.3f : 2.2f);
        incoming = Vector3Add(incoming, Vector3Scale(c->side, i * 1.5f));
        incoming.y = -2.0f - 4.6f * power;
        LiquidImpact_SpawnWater(&(LiquidImpactEvent){
            .hitPoint = p, .hitNormal = normal, .initialVelocity = incoming,
            .force01 = power, .scale = scale
        });
        if (lake) MapManager_AddWaterRipple(p, scale * 1.45f, power);
        else if (i == 0) SpawnGroundDecalEx(DECAL_PRESET_WATER_SPLASH, p,
                    .28f * scale, (wave ? 1.8f : 1.25f) * scale, .95f, 0, .025f);
    }
    if (!support && !c->hit) PlayImpactSound(EFFECT_PRESET_WATER_SPLASH);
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
                      move == TVQ_HAI_TRIEU ? WaveHalfWidth(x) :
                      move == TVQ_HOI_LAN ? .90f : .57f;
        if (x < prev - .35f || x > front + .25f || z > width) continue;
        c->struck[target / 32] |= bit;
        StrikeWater(move, c, id, a->position, x);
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
    float arch = sinf(PI * u);
    bool sweepLow = move == TVQ_TAO_TRIEU;
    float turn = move == TVQ_HOI_LAN ? 5.8f : move == TVQ_HU_THUY ? 3.0f : 4.6f;
    float theta = u * turn - wind * 2.4f + .35f * h;
    if (move == TVQ_XUYEN_HA) theta += PI * h;
    if (move == TVQ_LOC_VU) theta += wind * 3.7f;
    float reach = .32f + .46f * wind;
    if (move == TVQ_HAI_TRIEU || sweepLow) reach *= 1.42f;
    Vector3 coil = LocalPoint(c, .18f + reach * cosf(theta),
                              side * (.46f + reach * sinf(theta)),
                              .10f + (sweepLow ? .19f : .92f) * (1.0f - u) + .28f * arch);
    // Pull a trailing curl off the ground. The leading section follows the
    // animated limb, with the distal section lagging behind sudden reversals.
    if (move == TVQ_HU_THUY) coil.y += .85f * u;
    if (move == TVQ_LOC_VU) coil.y += .60f * wind * (1.0f - u);
    if (move == TVQ_HAI_TRIEU) {
        float sweep = (wind - .5f) * side;
        coil = LocalPoint(c, .34f + .80f * u + sweep * arch,
                         side * (.24f + 1.15f * arch) - .30f * u,
                         .19f + (.42f + .36f * h) * arch * wind);
    }
    float weight = sinf(.5f * PI * u) * wind;
    Vector3 gather = Vector3Lerp(socket, coil, weight);
    gather = Vector3Subtract(gather, Vector3Scale(c->velocity[h], .065f * weight));
    gather.y += arch * wind * (sweepLow ? .06f : .24f);
    float x = kMotion[move].reach * release;
    float width = 0, height = 1.08f;
    float along = u;
    switch (move) {
        case TVQ_DAN_LUU:
            if (c->hit) x = fminf(c->hitDistance, x);
            width = -.12f * arch;
            height += .19f * arch;
            break;
        case TVQ_HOI_LAN:
            width = .92f * sinf(1.7f * PI * u) * u;
            height += .42f * sinf(PI * 1.5f * u);
            along = sinf(1.95f * u) * (1.0f - fall * .76f);
            break;
        case TVQ_TAO_TRIEU: {
            /* The ankle sweeps the leading crescent across the low guard. */
            float arc = (u - .63f) * 3.7f;
            width = x * .88f * sinf(arc);
            height = .13f + .24f * u + .12f * arch;
            along = 1.0f - .48f * (1.0f - cosf(arc));
            break;
        }
        case TVQ_XUYEN_HA: {
            float twist = PI * (u * 2.4f - release);
            width = side * cosf(twist) * .39f * arch;
            height += side * sinf(twist) * .42f * arch;
            break;
        }
        case TVQ_HAI_TRIEU: {
            // Each wrist feeds the underside of one shoulder of the breaker.
            along = .87f * u;
            width = side * (.44f * arch + .48f * WaveHalfWidth(x) * u);
            height = .75f - .54f * arch + .14f * u;
            break;
        }
        case TVQ_HU_THUY:
            x = .69f;
            along = .82f + .30f * sinf(PI * u);
            width = side * .78f * sinf(PI * u);
            height = 1.04f + .65f * cosf(PI * u);
            break;
        case TVQ_LOC_VU:
            along = .55f * cosf(4.4f * u);
            width = side * .73f * sinf(4.4f * u);
            height = 1.85f - u * 1.76f;
            break;
        default: break;
    }
    float rise = Clamp(release * (move == TVQ_HAI_TRIEU ? 4.8f : 2.6f), 0, 1);
    rise = rise * rise * (3.0f - 2.0f * rise);
    Vector3 point = LocalPoint(c, x * along, width, height);
    // Ease the tangent out of the wrist, keeping the head on the hit front.
    float blend = 1.0f - powf(1.0f - u, 3.0f);
    point = Vector3Lerp(socket, point, blend);
    point.y += .12f * arch * cosf(8.0f * u - 5.0f * release);
    Vector3 result = Vector3Lerp(gather, point, rise);
    if (move == TVQ_DAN_LUU && c->hit)
        result = Vector3Lerp(result, c->firstContact, Ease(.55f, 1, u));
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
                Vector3 prev = water[i];
                water[i] = Vector3Lerp(prev, guide, 1.0f - expf(-rate * dt));
                float birth = m->travel * (.18f + .82f * u);
                if (before < birth && t >= birth) {
                    Vector3 vel = Vector3Scale(Vector3Subtract(water[i], prev), 1.0f / dt);
                    vel = Vector3Scale(vel, fminf(.28f, 4.5f / fmaxf(.01f, Vector3Length(vel))));
                    vel = Vector3Add(vel, Vector3Scale(c->side, 1.6f * sinf(i * 2.4f + h)));
                    vel.y += .9f + 1.35f * cosf(i * 4.7f);
                    Vector3 outward = Vector3Scale(c->side, sinf(2.4f * i));
                    outward.y = cosf(2.4f * i);
                    vel = Vector3Add(vel, Vector3Scale(outward, 1.4f));
                    c->shedVelocity[h][i] = vel;
                    Vector3 source = Vector3Lerp(prev, water[i], (birth - before) / dt);
                    c->shedPosition[h][i] = Vector3Add(source, Vector3Scale(outward, m->radius * .9f));
                }
            }
        }
        // Test the time interval, so a slow frame crossing both the impact
        // and the end of recovery still transfers momentum exactly once.
        float landing = m->travel + m->recovery * (move == TVQ_HAI_TRIEU ? .38f : .25f);
        if (before < landing && t >= landing) LandWater(move, c);
        if (fall >= 1) {
            TVQ_Abort(move, id);
            continue;
        }
        if (move == TVQ_HAI_TRIEU) {
            Crest *wave = &s_crest[id];
            UpdateCrest(wave, c, dt, t);
            for (int i = 0; i < CREST_COLS; ++i) {
                float w = 2.0f * i / (CREST_COLS - 1) - 1;
                float start = m->travel * (.54f + .28f * sinf(i * 12.9898f) + .15f * w);
                wave->sprayAge[i] = t - start;
                if (before >= start || t < start) continue;
                float front = m->reach * start / m->travel;
                float height = (1.95f + .51f * w + wave->elevation[i]) * (1 - .57f * w*w);
                wave->spray[i] = LocalPoint(c, front - .38f - .56f * w*w,
                                            .91f * w * WaveHalfWidth(front), height);
                wave->launch[i] = Vector3Add(Vector3Scale(c->forward, 6.2f + 2.3f * cosf(i * 4.19f)),
                                             Vector3Scale(c->side, 4.1f * w + sinf(i * 2.4f)));
                wave->launch[i].y = 2.6f + 1.6f * cosf(i * 8.3f) + .45f * wave->velocity[i];
            }
        }
    }
}

/* A shallow skirt feeds an overturning lip. Every cross section shares
 * the same advancing hit plane. The sides lag and drain before the centre. */
static void SubmitCrest(const Cast *c, const Crest *wave, float t, float fall) {
    if (t <= 0) return;
    const Motion *m = &kMotion[TVQ_HAI_TRIEU];
    float release = Clamp(t / m->travel, 0, 1);
    float front = m->reach * release;
    float spread = WaveHalfWidth(front);
    float swell = Ease(.01f, .36f, release);
    float drain = Ease(0, 1, fall);
    float roll = Ease(.10f, .96f, release);
    float fade = Ease(.03f, .18f, release) * (1 - Ease(.46f, 1, fall));
    if (fade < .05f) return;

    for (int i = 0; i < CREST_COLS; ++i) {
        float age = wave->sprayAge[i];
        if (age <= 0 || age >= .31f) continue;
        Vector3 drop = Vector3Add(wave->spray[i], Vector3Scale(wave->launch[i], age));
        drop.y -= 4.905f * age * age;
        float r = (.052f + .027f * sinf(i * 5.7f)) * (1 - Ease(.09f, .31f, age)) * fade;
        if (r > .009f) LiquidSurface_RegisterParticle(drop, r);
    }
    // Stratify the whole surface, including diagonals. Fixed IDs avoid
    // popping when the wave expands and the projected particle size changes.
    const int half = CREST_COLS / 2;
    const int rows = 28;
    for (int i = -half; i <= half; ++i) {
        float lane = (float)i / half;
        for (int j = 0; j <= rows; ++j) {
            unsigned int seed = (unsigned int)((i + half) * (rows + 1) + j);
            float dx = (float)((seed * 2654435761u) >> 16) / 65536.0f - .5f;
            float dy = (float)((seed * 1597334677u + (unsigned int)(i+half) * 2246822519u) >> 16) / 65536.0f - .5f;
            float w = Clamp(lane + .90f * dx / half, -1, 1);
            float u = Clamp((j + .95f * dy) / rows, 0, 1);
            float s = (w + 1) * half;
            int lo = (int)fminf(floorf(s), CREST_COLS - 2);
            float lift = Lerp(wave->elevation[lo], wave->elevation[lo+1], s-lo);
            float edge = w * w;
            float phase = w * 7.5f - t * 15.0f;
            float chop = .13f * sinf(phase) + .08f * cosf(phase * 1.65f + 3.0f * w)
                       + .035f * sinf(29.0f * w + 21.0f * t);
            float height = (.46f + swell * (1.46f + .56f * w + chop) + swell * lift)
                         * (1.0f - .57f * edge) * (1 - .94f * drain);
            float nose = front - swell * (.56f * edge - .13f * cosf(phase * .71f));
            float foot = .14f + .48f * (1 - swell);
            float lip = Ease(.62f, 1, u);
            float swirl = phase + u * 6.2f;
            float braid = sinf(1.65f * phase + 8.5f * u + sinf(swirl));
            float rise = sinf(u * (1.54f + .97f * roll + .41f * drain));
            float width = spread * w * (.80f + .17f * rise) + .09f * sinf(swirl) * swell;
            float x = nose - swell * (1.68f * (1-u) * (1-u) + .45f * sinf(PI*u) + .30f * roll * lip)
                    + (.13f * sinf(swirl * .85f) + .06f * braid) * swell;
            float y = foot + height * rise + .064f * sinf(swirl * 1.65f) * swell;
            // Fast tongues lift out of the crest, then fold down into the splash.
            float jet = fmaxf(0, sinf(w * 15.0f + t * 11.0f + sinf(phase)));
            float liftOff = jet * jet * swell * (1 - drain) * Ease(.36f, .72f, u);
            width += .19f * w * liftOff;
            y += .32f * liftOff;
            float r = (.168f + .035f * lip + .021f * cosf(swirl)) * (1 - .18f * edge) * fade;
            if (r > .014f) LiquidSurface_RegisterParticle(LocalPoint(c, x, width, y), r);
            if (j == 18 && liftOff > .22f && r > .06f) {
                for (int n = 1; n <= 5; ++n) {
                    float v = n * .20f;
                    Vector3 tip = LocalPoint(c, x + .42f * v*v * liftOff,
                        width + (.32f * w + .18f * braid) * v * liftOff, y + .56f * v * liftOff);
                    LiquidSurface_RegisterParticle(tip, r * (.78f - .51f * v));
                }
            }
        }
    }
}

/* Adaptive spacing joins fast-moving bends without a row of visible beads.
 * Radius modulation travels along the stream with the pressure pulse. */
static void Submit(const Vector3 *p, const Motion *m, const Cast *c, int h,
                   float radius, float t, float fall) {
    float release = Clamp(t / m->travel, 0, 1);
    for (int i = 1; i < TVQ_KNOTS; ++i) {
        float length = Vector3Distance(p[i - 1], p[i]);
        int steps = (int)Clamp(ceilf(length / (.27f * radius)), 1, 40);
        PathSplineSpan span = PathSpline_PrepareCentripetal(p[i > 1 ? i - 2 : 0], p[i - 1],
                                                          p[i], p[i + 1 < TVQ_KNOTS ? i + 1 : i]);
        for (int j = i == 1 ? 0 : 1; j <= steps; ++j) {
            float f = (float)j / steps;
            float u = (i - 1 + f) / (TVQ_KNOTS - 1);
            float wave = u - .18f - release * .74f;
            float phase = 17.0f * u - 13.0f * c->age + 1.9f * h;
            float pulse = .56f + .60f * expf(-wave * wave * 19.0f)
                        + .12f * sinf(10.0f * u - c->age * 17.0f + h);
            float r = radius * pulse * Clamp(1.0f + .52f * u - 1.52f * fall, 0, 1);
            if (m == &kMotion[TVQ_HAI_TRIEU]) {
                // The tail peels off the palms before the recovery pose.
                r *= 1 - Ease(.24f + .39f * u, .59f + .32f * u, release);
            }
            if (r < .012f) continue;
            Vector3 position = PathSpline_Evaluate(&span, f);
            float roll = sinf(PI * u) * (1.0f - fall);
            float fold = phase + .72f * sinf(phase * .44f);
            Vector3 across = Vector3Scale(c->side, sinf(fold));
            across.y = cosf(fold);
            position = Vector3Add(position, Vector3Scale(across, radius * roll * .38f));
            // A flattened ribbon at the crest rounds into a compact leading lip.
            float flat = .38f * sinf(PI * u) * release;
            LiquidSurface_RegisterEllipsoid(position, (Vector3){r, r * (1.0f - flat), r});
            // A moving fold peels away and rejoins the same liquid body.
            // Its endpoints have zero offset from the main stream.
            float lip = roll * (.52f + .48f * sinf(phase * .55f + .7f));
            float lipRadius = r * (.27f + .18f * lip);
            if (lip > .15f && lipRadius > .014f) {
                Vector3 edge = Vector3Add(position, Vector3Scale(across, r * (1.0f + .86f * lip)));
                LiquidSurface_RegisterParticle(edge, lipRadius);
            }
        }
        float age = t - m->travel * (.18f + .82f * i / (TVQ_KNOTS - 1));
        if (age <= 0.0f || age >= .27f) continue;
        Vector3 drop = Vector3Add(c->shedPosition[h][i], Vector3Scale(c->shedVelocity[h][i], age));
        drop.y -= 4.905f * age * age;
        float r = radius * (.28f + .12f * sinf(i * 3.7f)) * (1.0f - age / .27f) * (1.0f - fall);
        if (drop.y > c->origin.y + r && r > .008f) LiquidSurface_RegisterParticle(drop, r);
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
            if (move == TVQ_HAI_TRIEU) SubmitCrest(c, &s_crest[id], t, fall);
            for (int h = 0; h < m->hands; ++h) Submit(path[h], m, c, h, radius, t, fall);
        } else {
            VFX_BeginWaterStreams(c->age);
            for (int h = 0; h < m->hands; ++h)
                VFX_DrawWaterStreamOnPath(path[h], TVQ_KNOTS, radius * (1 - fall),
                                          1.0f, 1.0f, c->age, h * PI);
            VFX_EndWaterStreams();
        }
    }
}
