#include "skills/water/han_bang_chuong_phap/han_bang_chuong_phap.h"
#include "skills/water/han_bang_chuong_phap/hbcp_internal.h"
#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "skills/skill_helper.h"
#include "character/character_model.h"
#include "combat/combat.h"
#include "core/composition/visual_composer.h"
#include "core/granular/granular_sim.h"
#include "core/motion/motion_fields.h"
#include "entities/entities.h"
#include "environment/wind/wind_system.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#define WAVE_LENGTH 7.5f
#define WAVE_HALF_WIDTH 1.05f
#define WAVE_SECONDS .50f
#define SEAL_OPEN .28f
#define SEAL_RADIUS 3.0f
#define GATHER_RADIUS 3.8f
#define THAW_RADIUS 4.5f

/* Contact time lives in the codex. Fallback phases measured on the hand
 * joints of humanoid_anims.glb. The authored clips include their recovery. */
typedef struct {
    const char *clip, *fallback;
    float seconds, fallbackPhase;
    int hands;
} PalmGesture;

static const PalmGesture kGesture[HBCP_COUNT] = {
    [HBCP_DIEM_SUONG] = { "hbcp_diem_suong", "cross_punch", .60f, .57f, 1 },
    [HBCP_PHAT_TUYET] = { "hbcp_phat_tuyet", "hook_punch", .85f, .52f, 1 },
    [HBCP_HAN_LUU_SONG_CHUONG] = { "hbcp_han_luu_song_chuong", "standing_2h_magic_attack_02", 1.10f, .58f, 2 },
    [HBCP_HOI_PHONG_NHIEP_TUYET] = { "hbcp_hoi_phong_nhiep_tuyet", "wide_arm_spell_casting", 1.20f, .71f, 2 },
    [HBCP_BANG_HA_HOP_AN] = { "hbcp_bang_ha_hop_an", "standing_2h_magic_attack_05", 1.50f, .60f, 2 },
    [HBCP_BAO_NGUYET] = { "hbcp_bao_nguyet", "two_hand_spell_casting", .75f, .47f, 2 },
    [HBCP_TUYET_TAN_HOI_XUAN] = { "hbcp_tuyet_tan_hoi_xuan", "standing_2h_cast_spell_01", 1.30f, .685f, 2 }
};

typedef struct {
    bool active, replay, rewarded;
    float age, duration, scale;
    Vector3 origin, forward, side, aim, palm[2];
    MotionFieldHandle wake[2];
    int tell[2];
    unsigned int struck[(MAX_AGENTS + 31) / 32];
} Cast;

typedef struct {
    int index, count;
    const VoHocSkillDef *def;
    Cast casts[MAX_AGENTS];
} MoveState;

static MoveState s_moves[HBCP_COUNT];

bool HBCP_Active(HBCPMove move, int id)
{
    if (id < 0) return s_moves[move].count > 0;
    return id < MAX_AGENTS && s_moves[move].casts[id].active;
}

bool HanBangChuongPhap_IsActive(int id)
{
    if (id < 0 || id >= MAX_AGENTS) return false;
    for (int m = 0; m < HBCP_COUNT; ++m)
        if (HBCP_Active(m, id)) return true;
    return false;
}

static void EndHands(Cast *c)
{
    for (int h = 0; h < 2; ++h) {
        if (c->wake[h] != MOTION_FIELD_INVALID) MotionFields_EndWake(c->wake[h]);
        c->wake[h] = MOTION_FIELD_INVALID;
    }
}

void HBCP_Abort(HBCPMove move, int id)
{
    MoveState *s = &s_moves[move];
    if (id < 0) {
        for (int i = 0; i < MAX_AGENTS && s->count; ++i) HBCP_Abort(move, i);
        return;
    }
    if (!HBCP_Active(move, id)) return;
    Cast *c = &s->casts[id];
    EndHands(c);
    if (move == HBCP_BANG_HA_HOP_AN && c->age < s->def->castSecs)
        for (int i = 0; i < 2; ++i)
            if (c->tell[i] >= 0) VFX_KillSurfaceFreeze(c->tell[i]);
    c->active = false;
    --s->count;
}

void HanBangChuongPhap_ResetState(void)
{
    for (int m = 0; m < HBCP_COUNT; ++m) HBCP_Abort(m, -1);
}

void HBCP_Init(HBCPMove move, const char *name, void (*abortFn)(int), bool (*activeFn)(int))
{
    HBCP_Abort(move, -1);
    MoveState *s = &s_moves[move];
    s->index = Skill_GetIndexByName(name);
    s->def = VoHoc_FindByName(name);
    if (s->index < 0 || !s->def) {
        TraceLog(LOG_ERROR, "Hàn Băng Chưởng Pháp missing skill %s", name);
        return;
    }
    RegisterSkillManaCost(s->index, s->def->mana);
    RegisterSkillCooldown(s->index, s->def->cooldown);
    RegisterSkillCastAnimSeconds(s->index, kGesture[move].seconds);
    RegisterSkillAbort(s->index, abortFn);
    RegisterSkillLifecycleQuery(s->index, activeFn);
    SetSkillOverrides(s->index, CAST_PATH_PROJECTILE, CAST_ANCHOR_CASTER, 1, 1.0f);
}

static Vector3 Offset(Vector3 p, Vector3 axis, float distance)
{
    return Vector3Add(p, Vector3Scale(axis, distance));
}

static Vector3 Ground(Vector3 p, float lift)
{
    float y = VFX_GroundHeightFromMap(p.x, p.z, NULL);
    if (isfinite(y) && y > -1000) p.y = y;
    p.y += lift;
    return p;
}

static Vector3 Palm(const Cast *c, int id, const Agent *a, int h)
{
    const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(id);
    Vector3 p;
    if (a && a->active && anim &&
        SkillHelper_GetBoneWorldPos(anim, a->position, a->facingYaw,
            h ? "mixamorig:LeftHand" : "mixamorig:RightHand", (Vector3){0, .06f, 0}, &p)) {
        float d2 = Vector3DistanceSqr(p, a->position);
        if (d2 > .01f && d2 < 6.25f) return p;
    }
    p = Offset(Offset(c->origin, c->forward, .48f), c->side, h ? .24f : -.24f);
    p.y += 1.12f;
    return p;
}

void HBCP_Cast(HBCPMove move, int id, Vector3 start, Vector3 target, SkillParams params)
{
    MoveState *s = &s_moves[move];
    if (id < 0 || id >= MAX_AGENTS || !s->def || s->index < 0) return;
    bool replay = SkillManager_IsFreeCast();
    const Agent *a = Entity_GetAgent(id);
    if (!replay && (!a || !a->active || a->health <= 0)) return;
    HBCP_Abort(move, id);
    const PalmGesture *g = &kGesture[move];
    bool custom = CharacterModel_IsLoaded() && CharacterModel_FindAnimIndex(g->clip) >= 0;
    float seconds = custom ? g->seconds : s->def->castSecs / g->fallbackPhase;
    Cast *c = &s->casts[id];
    *c = (Cast){ .active = true, .replay = replay, .duration = seconds, .scale = 1,
                 .origin = a && a->active ? a->position : start, .tell = {-1, -1} };
    ++s->count;
    if (params.level > 1 && a && a->lastCastSkillIndex == s->index)
        c->scale = fmaxf(1, a->lastCastDamageScale);
    Vector3 dir = Vector3Subtract(target, c->origin);
    dir.y = 0;
    float yaw = a ? a->facingYaw : 0;
    float length = Vector3Length(dir);
    c->forward = length > .01f ? Vector3Normalize(dir) : (Vector3){sinf(yaw), 0, cosf(yaw)};
    c->side = (Vector3){c->forward.z, 0, -c->forward.x};
    c->aim = Ground(Offset(c->origin, c->forward, fminf(length, 7)), 0);
    for (int h = 0; h < g->hands; ++h) {
        c->palm[h] = Palm(c, id, a, h);
        MotionWakeDesc wake = {
            .radiusM = move == HBCP_DIEM_SUONG ? .42f : .78f,
            .tailLifetimeSec = .23f, .emissionDurationSec = s->def->castSecs + .08f,
            .velocityScale = .72f, .swirlMps = h ? -1.8f : 1.8f,
            .receiverMask = MOTION_RECEIVER_ALL_ENV, .priority = 12
        };
        c->wake[h] = MotionFields_CreateWake(&wake);
    }
    RegisterSkillCastAnimSeconds(s->index, seconds);
    Skill_RequestAnimExact(id, custom ? g->clip : g->fallback, seconds);
    PlayCastSound(EFFECT_PRESET_ICE_SHATTER);
}

/* Use airborne powder, never the shard mix. The Motion wake drives
 * cloth and foliage. Local Wind vortices advect the free grains. */
static void Snow(Vector3 from, Vector3 to, float radius, float speed, float life, int count, bool rim)
{
    VFX_GranularSandConfig g = VFX_GranularSand_DefaultConfig();
    VFX_GranularSand_ApplyPreset(&g, VFX_GRANULAR_PRESET_FROST_SNOW_FREE_DRIFT);
    g.materialId = GRANULAR_MAT_SNOW_POWDER;
    g.secondaryRatio = g.tertiaryRatio = g.dustIntensity = 0;
    g.chargeDuration = g.bedRadius = 0;
    g.airborneFree = true;
    g.freeWindInfluence = 1;
    g.ringDistribution = rim;
    g.grainCount = count;
    g.grainRadius = count <= 8 ? .016f : rim ? .023f : .020f;
    g.spreadRadius = radius;
    g.launchSpeed = speed;
    g.swirlSpeed = rim ? 1.8f : .55f;
    g.lifetime = life;
    VFX_ComposeGranularSandEx(from, to, &g);
}

static void Powder(Vector3 p, Vector3 axis, VFX_ImpactDustShape shape, float scale)
{
    VFX_ImpactDustConfig dust = VFX_ImpactDust_DefaultConfig();
    VFX_ImpactDust_ApplyPreset(&dust, VFX_IMPACT_DUST_PRESET_PALM_STRIKE);
    dust.medium = VFX_IMPACT_DUST_MEDIUM_SNOW;
    dust.material = VC_MAT_ICE;
    dust.shape = shape;
    dust.direction = axis;
    dust.scale = scale;
    dust.lifetimeMul = .54f;
    dust.opacityMul = .72f;
    dust.buoyancy = -.24f;
    dust.useWorldGround = true;
    dust.collideGround = true;
    VFX_ComposeImpactDustEx(p, &dust);
}

static void Vapor(Vector3 source, Vector3 to, float radius, float life, float speed)
{
    VFX_MistVeilConfig mist = VFX_MistVeil_DefaultConfig();
    VFX_MistVeil_ApplyPreset(&mist, speed > 0 ? VFX_MIST_PRESET_FROST_BREATH : VFX_MIST_PRESET_CRYO_AURA);
    mist.radius = radius;
    mist.duration = life;
    mist.jetSpeed = speed;
    mist.buoyancy = -.36f;
    mist.density = .40f;
    mist.snowDensity = 0;
    mist.volumetricFog = false;
    VFX_ComposeMistVeilConfig(source, to, &mist);
}

static VFX_SurfaceFreezeConfig Ice(VFX_SurfaceFreezePreset preset, Vector3 source,
                                   float spread, float hold, float thaw)
{
    VFX_SurfaceFreezeConfig ice = VFX_SurfaceFreeze_DefaultConfig();
    VFX_SurfaceFreeze_ApplyPreset(&ice, preset);
    // Keep each move's footprint and use the same snow cover on paths and fields.
    VFX_SurfaceFreeze_ApplyStyle(&ice, VFX_SURFACE_FREEZE_STYLE_SNOW_ICE);
    ice.source = source;
    ice.spreadDuration = spread;
    ice.holdDuration = hold;
    ice.thawDuration = thaw;
    ice.linearSpread = true;
    return ice;
}

static void Push(const Cast *c, float reach, float width, float seconds)
{
    MotionDirectionalWaveDesc wave = {
        .origin = Ground(c->origin, .48f), .axis = c->forward,
        .speedMps = reach / seconds, .halfWidthM = .58f,
        .peakForceN = 16, .decayDistanceM = reach,
        .startRadiusM = .55f, .endRadiusM = width,
        .durationSec = seconds, .attackSec = .025f, .fadeSec = .08f,
        .receiverMask = MOTION_RECEIVER_ALL_ENV
    };
    MotionFields_SpawnDirectionalPressureWave(&wave);
}

/* Twin fingertips touch down, part, then meet at the committed aim point.
 * Freeze the target only on the second beat. The gap is a dodge window. */
static void OpenSeal(Cast *c, float windup)
{
    for (int h = 0; h < 2; ++h) {
        float sign = h ? 1 : -1;
        Vector3 foot = Ground(c->palm[h], 0);
        Powder(foot, c->forward, VFX_IMPACT_DUST_SHAPE_DIRECTIONAL, .58f);
        VFX_SurfaceFreezeConfig path = Ice(VFX_SURFACE_FREEZE_PRESET_PATH_HOARFROST,
                                          foot, windup - SEAL_OPEN, .15f, .38f);
        path.target = c->aim;
        path.pathWidth = .37f;
        path.pathPointCount = 5;
        path.pathPoints[0] = foot;
        path.pathPoints[1] = Ground(Offset(Vector3Lerp(foot, c->aim, .35f), c->side, sign * .78f), 0);
        path.pathPoints[2] = Ground(Offset(Vector3Lerp(foot, c->aim, .66f), c->side, sign * 1.24f), 0);
        path.pathPoints[3] = Ground(Offset(Vector3Lerp(foot, c->aim, .93f), c->side, sign * .83f), 0);
        path.pathPoints[4] = c->aim;
        c->tell[h] = VFX_ComposeSurfaceFreeze(&path);
    }
}

/* Interpolate between sampled poses at 30 Hz. Break the trail when the
 * model teleports or a socket first becomes available. */
static void TracePalm(Vector3 from, Vector3 to, float prev, float dt, float contact)
{
    float stop = fminf(prev + dt, contact);
    float start = fmaxf(prev, contact * .16f);
    Vector3 delta = Vector3Subtract(to, from);
    float speed = Vector3Length(delta) / dt;
    if (speed > 40 || speed < .04f) return;
    Vector3 dir = Vector3Normalize(delta);
    for (int i = (int)floorf(start * 30) + 1; i <= (int)floorf(stop * 30); ++i) {
        Vector3 p = Vector3Lerp(from, to, (i / 30.0f - prev) / dt);
        Snow(p, Offset(p, dir, .12f), .095f, fminf(speed * .35f, 2.8f),
             .29f, speed < 2 ? 3 : 7, false);
    }
}

static void Gather(Cast *c, HBCPMove move)
{
    Vector3 up = {0, 1, 0};
    if (move == HBCP_HOI_PHONG_NHIEP_TUYET) {
        Vector3 center = Ground(c->origin, .42f);
        // Unequal arcs leave gaps where the palms will close.
        for (int i = 0; i < 9; ++i) {
            float angle = i * 2.40f;
            Vector3 out = {cosf(angle), 0, sinf(angle)};
            Vector3 tangent = Vector3CrossProduct(up, out);
            Vector3 p = Ground(Offset(center, out, 1.65f + .39f * (i % 4)), .22f + .18f * (i % 3));
            Vector3 tip = Offset(Offset(p, tangent, .93f), out, -.84f);
            Snow(p, tip, .38f + .11f * (i % 3), 3.9f, .86f, 24 + i, false);
        }
        Wind_SpawnVortex(center, up, 4.7f, 10, 6, .68f);
        MotionFields_SpawnStaticVortex(center, up, GATHER_RADIUS, 5.8f, 7, .68f, .11f, .19f);
    } else if (move == HBCP_TUYET_TAN_HOI_XUAN) {
        Vector3 low = Ground(c->origin, .08f);
        Vapor(low, Offset(low, up, .12f), 1.1f, .48f, 0);
        Snow(low, Offset(low, up, .86f), .78f, 1.9f, .72f, 95, false);
        Wind_SpawnGust(low, up, 1.65f, 3.8f, .34f);
    }
}

static void Release(Cast *c, HBCPMove move)
{
    const Vector3 up = {0,1,0};
    Vector3 p = c->palm[0], mid = Vector3Lerp(p, c->palm[1], .5f);
    Vector3 low = Ground(c->origin, .08f);
    switch (move) {
    case HBCP_DIEM_SUONG:
        Powder(p, c->forward, VFX_IMPACT_DUST_SHAPE_DIRECTIONAL, .68f);
        Snow(p, Offset(p, c->forward, .88f), .24f, 4.8f, .30f, 48, false);
        Wind_SpawnGust(p, c->forward, 1.45f, 7.5f, .18f);
        Push(c, 2.1f, .62f, .17f);
        break;
    case HBCP_PHAT_TUYET: {
        // A low hooked brushstroke opens across the front foot.
        VFX_SurfaceFreezeConfig arc = Ice(VFX_SURFACE_FREEZE_PRESET_PATH_HOARFROST,
                                          Ground(p, 0), .18f, .14f, .43f);
        arc.pathWidth = .46f;
        arc.pathPointCount = 5;
        for (int i = 0; i < 5; ++i) {
            float angle = (i - 2) * .48f;
            Vector3 radial = Vector3Add(Vector3Scale(c->forward, cosf(angle)),
                                         Vector3Scale(c->side, sinf(angle)));
            arc.pathPoints[i] = Ground(Offset(c->origin, radial, 1.4f + .36f * i), 0);
        }
        arc.source = arc.pathPoints[0];
        arc.target = arc.pathPoints[4];
        VFX_ComposeSurfaceFreeze(&arc);
        for (int i = 0; i < 4; ++i) {
            Vector3 edge = arc.pathPoints[i];
            edge.y += .14f;
            Vector3 tip = arc.pathPoints[i + 1];
            tip.y += .34f;
            Snow(edge, tip, .24f, 3.7f, .55f, 32, false);
        }
        Wind_SpawnGust(p, c->side, 3.1f, 7.5f, .28f);
        Powder(p, Vector3Normalize(Vector3Add(c->forward, c->side)), VFX_IMPACT_DUST_SHAPE_DIRECTIONAL, .93f);
        Push(c, 3.4f, 2.8f, .23f);
        break;
    }
    case HBCP_HAN_LUU_SONG_CHUONG: {
        Vector3 end = Ground(Offset(c->origin, c->forward, WAVE_LENGTH), 0);
        VFX_SurfaceFreezeConfig path = Ice(VFX_SURFACE_FREEZE_PRESET_PATH_FROST_TRAIL,
                                          Ground(c->origin, 0), WAVE_SECONDS, .23f, .52f);
        path.target = end;
        path.pathWidth = WAVE_HALF_WIDTH;
        VFX_ComposeSurfaceFreeze(&path);
        Vapor(mid, Ground(Offset(c->origin, c->forward, 3), .24f), .58f, .38f, 6);
        Wind_SpawnGust(mid, c->forward, 3.2f, 9, .34f);
        Push(c, WAVE_LENGTH, WAVE_HALF_WIDTH, WAVE_SECONDS);
        break;
    }
    case HBCP_HOI_PHONG_NHIEP_TUYET:
        Wind_SpawnVortex(low, up, 4.5f, 4.8f, 10.5f, .32f);
        MotionFields_SpawnStaticAttractor(mid, GATHER_RADIUS, 12, .32f, .02f, .12f);
        Powder(mid, up, VFX_IMPACT_DUST_SHAPE_FAN_PLANE, .86f);
        Vapor(low, mid, 1.48f, .48f, 0);
        break;
    case HBCP_BANG_HA_HOP_AN: {
        VFX_SurfaceFreezeConfig field = Ice(VFX_SURFACE_FREEZE_PRESET_PERMAFROST_FIELD,
                                           c->aim, .15f, .71f, .52f);
        field.radius = SEAL_RADIUS;
        field.crackDensity = 1.28f;
        VFX_ComposeSurfaceFreeze(&field);
        Vector3 ground = Ground(c->aim, .14f);
        MotionFields_SpawnRadialBurst(ground, SEAL_RADIUS, 17, 4, .55f, .31f, .03f, .14f);
        Wind_SpawnRadialBlast(ground, 4.2f, 9.5f, .39f);
        Snow(ground, Offset(ground, up, .55f), 1.72f, 2.2f, .95f, 275, false);
        Powder(ground, up, VFX_IMPACT_DUST_SHAPE_GROUND_RING, 1.55f);
        Vapor(ground, Offset(ground, up, .2f), 2.2f, .82f, 0);
        break;
    }
    case HBCP_BAO_NGUYET:
        MotionFields_SpawnStaticVortex(mid, c->forward, .86f, 3.1f, 1.2f, .31f, .05f, .12f);
        Wind_SpawnVortex(mid, c->forward, 1.12f, 4.6f, 1.3f, .33f);
        Snow(mid, Offset(mid, c->forward, .22f), .56f, .82f, .34f, 110, true);
        Powder(mid, c->forward, VFX_IMPACT_DUST_SHAPE_FAN_PLANE, .58f);
        break;
    case HBCP_TUYET_TAN_HOI_XUAN:
        MotionFields_SpawnPressureWave(low, 10, .64f, 7, THAW_RADIUS, .48f, .03f, .18f,
                                       MOTION_RECEIVER_ALL_ENV);
        Wind_SpawnRadialBlast(low, 4.8f, 7.6f, .55f);
        Snow(low, Offset(low, up, .33f), 1.54f, .88f, .62f, 175, false);
        Vapor(low, mid, 1.88f, .55f, 0);
        break;
    default: break;
    }
}

static float Amount(const VoHocSkillDef *d, VoHocFx fx)
{
    for (int i = 0; i < d->fxCount; ++i)
        if (d->fx[i].fx == fx) return d->fx[i].amount;
    return 0;
}

/* Shared Water stacks with a school-specific payoff once per cast. */
static void FrostMark(Cast *c, int owner, int target)
{
    int stacks = 1;
    if (Entity_GetMarkStacks(target, ELEM_METAL) > 0) {
        Entity_ConsumeMarks(target, ELEM_METAL);
        ++stacks;
    }
    if (Entity_AddMark(target, ELEM_WATER, stacks, TVKP_FROST_MARK_STACKS,
                       TVKP_FROST_MARK_DURATION) < TVKP_FROST_MARK_STACKS) return;
    Entity_ConsumeMarks(target, ELEM_WATER);
    Entity_SetMarkImmune(target, ELEM_WATER, 3);
    Entity_ApplyFreeze(target, TVKP_FROST_MARK_FREEZE_SECS);
    if (c->rewarded) return;
    c->rewarded = true;
    int tier = VoHoc_GetAgentSetTier(owner, VH_SET_HAN_BANG_CHUONG_PHAP);
    if (tier >= VO_HOC_TIER_MINOR_COUNT) Entity_RestoreMana(owner, 2);
    if (tier >= VO_HOC_TIER_MAJOR_COUNT) Entity_AddShield(owner, 2.5f, 2);
}

static void Hit(Cast *c, const VoHocSkillDef *d, int owner, int target)
{
    const Agent *a = Entity_GetAgent(target);
    Vector3 pos = a->position;
    Entity_ApplyDamageFrom(target, owner, d->baseDamage, c->scale, (Vector3){0});
    if (!a->active || a->health <= 0) return;
    float slow = Amount(d, VH_FX_SLOW);
    float pull = Amount(d, VH_FX_PULL);
    float freeze = Amount(d, VH_FX_FREEZE);
    if (slow > 0) Entity_AddModifier(target, .70f, slow / .30f);
    if (pull > 0) Entity_ApplyPull(target, c->origin, pull / .36f, .36f);
    if (freeze > 0) Entity_ApplyFreeze(target, freeze);
    if (Amount(d, VH_FX_FROST_MARK) > 0) FrostMark(c, owner, target);
    if (d->shape == VH_SHAPE_SINGLE) {
        pos.y += 1.08f;
        Powder(pos, c->forward, VFX_IMPACT_DUST_SHAPE_FAN_PLANE, .50f);
    }
}

static void Strike(Cast *c, HBCPMove move, int id, float prev, float front)
{
    const VoHocSkillDef *d = s_moves[move].def;
    Vector3 center = move == HBCP_BANG_HA_HOP_AN ? c->aim : c->origin;
    float radius = move == HBCP_DIEM_SUONG ? 2.1f :
                   move == HBCP_PHAT_TUYET ? 3.4f :
                   move == HBCP_HOI_PHONG_NHIEP_TUYET ? GATHER_RADIUS :
                   move == HBCP_BANG_HA_HOP_AN ? SEAL_RADIUS : WAVE_LENGTH;
    int ids[MAX_AGENTS], nearest = -1;
    float best = radius * radius;
    int count = Entity_GetNearbyTargets(center, radius + 1.6f, ids, MAX_AGENTS);
    for (int i = 0; i < count; ++i) {
        int target = ids[i];
        if (target == id || !Entity_CanDamageTarget(id, target)) continue;
        const Agent *a = Entity_GetAgent(target);
        if (!a || !a->active || a->health <= 0) continue;
        Vector3 delta = Vector3Subtract(a->position, center);
        float x = Vector3DotProduct(delta, c->forward);
        float z = fabsf(Vector3DotProduct(delta, c->side));
        float dist2 = x * x + z * z;
        if (move == HBCP_HAN_LUU_SONG_CHUONG || move == HBCP_BANG_HA_HOP_AN) {
            if (fabsf(a->position.y - Ground(a->position, 0).y) > .85f) continue;
        } else if (fabsf(delta.y) > 1.5f) continue;
        if (move == HBCP_HAN_LUU_SONG_CHUONG) {
            unsigned int bit = 1u << (target & 31);
            if (x < prev || x > front || z > WAVE_HALF_WIDTH || (c->struck[target / 32] & bit)) continue;
            c->struck[target / 32] |= bit;
        } else if (dist2 > radius * radius) continue;
        if (move == HBCP_DIEM_SUONG) {
            if (x > 0 && z <= .60f && dist2 <= best) {
                nearest = target;
                best = dist2;
            }
            continue;
        }
        if (move == HBCP_PHAT_TUYET && (x <= 0 || z > x * 1.42f)) continue;
        Hit(c, d, id, target);
    }
    if (nearest >= 0) Hit(c, d, id, nearest);
}

static void Support(Cast *c, HBCPMove move, int id, const Agent *owner)
{
    const VoHocSkillDef *d = s_moves[move].def;
    if (move == HBCP_BAO_NGUYET) {
        Entity_Cleanse(id);
        Entity_AddShield(id, Amount(d, VH_FX_SHIELD) * c->scale, 3);
        return;
    }
    int ids[MAX_AGENTS];
    int count = Entity_GetNearbyTargetsTeam(c->origin, THAW_RADIUS, owner->team, ids, MAX_AGENTS);
    for (int i = 0; i < count; ++i) {
        int ally = ids[i];
        const Agent *a = Entity_GetAgent(ally);
        if (!a || !a->active || a->health <= 0 || Entity_CanDamageTarget(id, ally)) continue;
        Entity_Heal(ally, Amount(d, VH_FX_HEAL) * c->scale);
        Entity_RestoreMana(ally, Amount(d, VH_FX_MANA));
        Entity_AddModifier(ally, 1 + Amount(d, VH_FX_SPEED) / 3, 3);
        if (ally != id) Powder(Ground(a->position, .08f), (Vector3){0,1,0},
                               VFX_IMPACT_DUST_SHAPE_GROUND_RING, .44f);
    }
}

static void AdvanceWave(Cast *c, int id, float before, float after)
{
    float prev = Clamp(before / WAVE_SECONDS, 0, 1);
    float front = Clamp(after / WAVE_SECONDS, 0, 1);
    if (!c->replay) Strike(c, HBCP_HAN_LUU_SONG_CHUONG, id, prev * WAVE_LENGTH, front * WAVE_LENGTH);
    // Evenly spaced snow crests advance with the ice, including on long frames.
    for (int i = 1; i <= 12; ++i) {
        float u = i / 12.0f;
        if (prev >= u || front < u) continue;
        Vector3 p = Ground(Offset(c->origin, c->forward, u * WAVE_LENGTH), .17f);
        Vector3 tip = Offset(p, c->forward, .52f);
        tip.y += .22f;
        Snow(p, tip, .73f, 3.8f, .39f, 35, false);
        if (i == 12) Powder(p, c->forward, VFX_IMPACT_DUST_SHAPE_DIRECTIONAL, .94f);
    }
}

void HBCP_Update(HBCPMove move, float dt)
{
    MoveState *s = &s_moves[move];
    if (!s->count || dt <= 0) return;
    float contact = s->def->castSecs;
    for (int id = 0; id < MAX_AGENTS; ++id) {
        Cast *c = &s->casts[id];
        if (!c->active) continue;
        const Agent *a = Entity_GetAgent(id);
        float prev = c->age;
        if (!c->replay && (!a || !a->active || a->health <= 0 ||
            (prev < contact && (Entity_IsFrozen(id) || Entity_IsStunned(id))))) {
            HBCP_Abort(move, id);
            continue;
        }
        c->age += dt;
        if (prev < contact) {
            if (a && a->active) c->origin = a->position;
            for (int h = 0; h < kGesture[move].hands; ++h) {
                Vector3 p = Palm(c, id, a, h);
                Vector3 v = Vector3Scale(Vector3Subtract(p, c->palm[h]), 1 / dt);
                float speed = Vector3Length(v);
                if (speed > 14) v = Vector3Scale(v, 14 / speed);
                if (c->wake[h] != MOTION_FIELD_INVALID)
                    MotionFields_RecordWake(c->wake[h], p, v, speed > 40);
                TracePalm(c->palm[h], p, prev, dt, contact);
                c->palm[h] = p;
            }
            float gather = contact * .40f;
            if (prev < gather && c->age >= gather) Gather(c, move);
            if (move == HBCP_BANG_HA_HOP_AN && prev < SEAL_OPEN && c->age >= SEAL_OPEN)
                OpenSeal(c, contact);
            if (c->age >= contact) {
                EndHands(c);
                Release(c, move);
                if (!c->replay && move != HBCP_HAN_LUU_SONG_CHUONG) {
                    if (s->def->role == VH_ROLE_SUPPORT) Support(c, move, id, a);
                    else Strike(c, move, id, 0, 0);
                }
                if (s->def->role == VH_ROLE_STRIKE) PlayImpactSound(EFFECT_PRESET_ICE_SHATTER);
            }
        }
        float end = c->duration;
        if (move == HBCP_HAN_LUU_SONG_CHUONG) {
            if (c->age >= contact && prev < contact + WAVE_SECONDS)
                AdvanceWave(c, id, prev - contact, c->age - contact);
            end = fmaxf(end, contact + WAVE_SECONDS);
        }
        if (c->age >= end) HBCP_Abort(move, id);
    }
}
