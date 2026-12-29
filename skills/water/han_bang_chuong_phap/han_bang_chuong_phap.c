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
#define HBCP_MAX_LIMBS 4
#define HBCP_MAX_AIRFLOW 12

/* Contact time lives in the codex. Active martial clip phases are measured
 * directly on the hand/foot joints of humanoid_anims.glb. */
typedef struct {
    const char *clip, *fallback;
    float seconds, fallbackPhase;
    int hands;
    bool trackFeet;
    float streamStopU; /* Normalized clip time when live limb airflow detaches */
} PalmGesture;

static const PalmGesture kGesture[HBCP_COUNT] = {
    [HBCP_DIEM_SUONG]            = { "hbcp_diem_suong",            "cross_punch",              .60f, .570f, 1, false, .82f },
    [HBCP_PHAT_TUYET]            = { "hbcp_phat_tuyet",            "hk_hkmala_000117_02",      .85f, .315f, 2, false, .68f },
    [HBCP_HAN_LUU_SONG_CHUONG]   = { "hbcp_han_luu_song_chuong",   "kf_tai_g_482_2",          1.10f, .460f, 2, false, .94f },
    [HBCP_HOI_PHONG_NHIEP_TUYET] = { "hbcp_hoi_phong_nhiep_tuyet", "sweep_kick_a_to_b",       1.20f, .225f, 2, true,  .78f },
    [HBCP_BANG_HA_HOP_AN]        = { "hbcp_bang_ha_hop_an",        "nghich_long_tran_dia",    1.50f, .570f, 2, true,  .68f },
    [HBCP_BAO_NGUYET]            = { "hbcp_bao_nguyet",            "two_hand_spell_casting",   .75f, .470f, 2, false, .82f },
    [HBCP_TUYET_TAN_HOI_XUAN]    = { "hbcp_tuyet_tan_hoi_xuan",    "standing_2h_cast_spell_01",1.30f,.685f, 2, false, .88f }
};

typedef struct {
    bool active, replay, rewarded, streamsStopped;
    float age, duration, scale;
    Vector3 origin, forward, side, aim;
    Vector3 limbPos[HBCP_MAX_LIMBS];
    MotionFieldHandle wake[HBCP_MAX_LIMBS];
    int limbAirflow[HBCP_MAX_LIMBS];
    int castAirflow[HBCP_MAX_AIRFLOW];
    int castAirflowCount;
    int tell[2];
    unsigned int beatFlags;
    unsigned int struck[(MAX_AGENTS + 31) / 32];
} Cast;

typedef struct {
    int index, count;
    const VoHocSkillDef *def;
    Cast casts[MAX_AGENTS];
} MoveState;

static MoveState s_moves[HBCP_COUNT];

static int LimbCount(HBCPMove move)
{
    return kGesture[move].trackFeet ? 4 : kGesture[move].hands;
}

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

static void ResetCastHandles(Cast *c)
{
    for (int i = 0; i < HBCP_MAX_LIMBS; ++i) {
        c->wake[i] = MOTION_FIELD_INVALID;
        c->limbAirflow[i] = -1;
    }
    for (int i = 0; i < HBCP_MAX_AIRFLOW; ++i)
        c->castAirflow[i] = -1;
    c->castAirflowCount = 0;
    c->tell[0] = c->tell[1] = -1;
}

static void TrackAirflow(Cast *c, int handle)
{
    if (handle <= 0) return;
    if (c->castAirflowCount < HBCP_MAX_AIRFLOW)
        c->castAirflow[c->castAirflowCount++] = handle;
}

static void EndWakes(Cast *c)
{
    for (int i = 0; i < HBCP_MAX_LIMBS; ++i) {
        if (c->wake[i] != MOTION_FIELD_INVALID) MotionFields_EndWake(c->wake[i]);
        c->wake[i] = MOTION_FIELD_INVALID;
    }
}

static void StopLimbAirflows(Cast *c)
{
    c->streamsStopped = true;
    for (int i = 0; i < HBCP_MAX_LIMBS; ++i) {
        if (c->limbAirflow[i] > 0) VFX_ColdAirflow_Stop(c->limbAirflow[i]);
        c->limbAirflow[i] = -1;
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
    bool beforeContact = s->def && c->age < s->def->castSecs;
    EndWakes(c);
    StopLimbAirflows(c);
    for (int i = 0; i < c->castAirflowCount; ++i) {
        if (c->castAirflow[i] > 0) {
            VFX_KillColdAirflow(c->castAirflow[i]);
            c->castAirflow[i] = -1;
        }
    }
    c->castAirflowCount = 0;
    if (move == HBCP_BANG_HA_HOP_AN && beforeContact) {
        for (int i = 0; i < 2; ++i) {
            if (c->tell[i] >= 0) VFX_KillSurfaceFreeze(c->tell[i]);
            c->tell[i] = -1;
        }
    }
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
    if (isfinite(y) && y > -1000.0f) p.y = y;
    p.y += lift;
    return p;
}

static Vector3 LimbPos(const Cast *c, int id, const Agent *a, int limb)
{
    static const char *const kBone[HBCP_MAX_LIMBS] = {
        "mixamorig:RightHand", "mixamorig:LeftHand",
        "mixamorig:RightFoot", "mixamorig:LeftFoot"
    };
    static const Vector3 kBoneOff[HBCP_MAX_LIMBS] = {
        { 0.0f, 0.06f, 0.0f }, { 0.0f, 0.06f, 0.0f },
        { 0.0f, 0.04f, 0.06f }, { 0.0f, 0.04f, 0.06f }
    };
    const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(id);
    Vector3 p;
    if (a && a->active && anim &&
        SkillHelper_GetBoneWorldPos(anim, a->position, a->facingYaw,
                                    kBone[limb], kBoneOff[limb], &p)) {
        /* Aerial flip feet reach Y=3.01m -> 16m^2 (4m) bound keeps all valid poses. */
        float d2 = Vector3DistanceSqr(p, a->position);
        if (d2 > .005f && d2 < 16.0f) return p;
    }
    if (limb >= 2) {
        p = Offset(Offset(c->origin, c->forward, .24f), c->side, limb == 3 ? .22f : -.22f);
        p.y += .14f;
        return p;
    }
    p = Offset(Offset(c->origin, c->forward, .48f), c->side, limb ? .24f : -.24f);
    p.y += 1.12f;
    return p;
}

/* Pure-white ColdAirflow config builder (single dust-puff flipbook, zero trails/raymarch). */
static VFX_ColdAirflowConfig ColdAir(VFX_ColdAirflowPreset preset, Vector3 source, Vector3 target)
{
    VFX_ColdAirflowConfig cfg = VFX_ColdAirflow_DefaultConfig();
    VFX_ColdAirflow_ApplyPreset(&cfg, preset);
    cfg.source      = source;
    cfg.target      = target;
    cfg.tintColor   = WHITE;
    cfg.shadowColor = ColorLerp(WHITE, BLACK, 0.32f);
    cfg.stretchStrength = 0.0f;
    return cfg;
}

/* Wide-curtain airborne granular white snow sparkle (airborneFree=true ONLY,
 * never cohesive DEM clods, wide ring spread so grains never bunch up). */
static void GranularSnowCurtain(Vector3 center, Vector3 to, float radius,
                                float speed, float swirl, float life, int count)
{
    VFX_GranularSandConfig g = VFX_GranularSand_DefaultConfig();
    VFX_GranularSand_ApplyPreset(&g, VFX_GRANULAR_PRESET_FROST_SNOW_FREE_DRIFT);
    g.materialId = GRANULAR_MAT_SNOW_POWDER;
    g.secondaryMaterialId = GRANULAR_MAT_SNOW_POWDER;
    g.secondaryRatio = 0.0f;
    g.tertiaryRatio = 0.0f;
    g.dustIntensity = 0.0f;
    g.chargeDuration = 0.0f;
    g.bedRadius = 0.0f;
    g.airborneFree = true;
    g.freeWindInfluence = 1.0f;
    g.ringDistribution = true;
    g.grainCount = count;
    g.grainRadius = 0.017f;
    g.spreadRadius = radius;
    g.launchSpeed = speed;
    g.swirlSpeed = swirl;
    g.lifetime = life;
    VFX_ComposeGranularSandEx(center, to, &g);
}

static void Powder(Vector3 p, Vector3 axis, VFX_ImpactDustShape shape, float scale)
{
    VFX_ImpactDustConfig dust = VFX_ImpactDust_DefaultConfig();
    VFX_ImpactDust_ApplyPreset(&dust, VFX_IMPACT_DUST_PRESET_PALM_STRIKE);
    dust.variant = VFX_IMPACT_DUST_VARIANT_DUST_PUFF;
    dust.medium = VFX_IMPACT_DUST_MEDIUM_SNOW;
    dust.material = VC_MAT_TAIJI;
    dust.tintOverride = WHITE;
    dust.shadowOverride = ColorLerp(WHITE, BLACK, 0.16f);
    dust.shape = shape;
    dust.direction = axis;
    dust.scale = scale;
    dust.severity01 = .92f;
    dust.lifetimeMul = .72f;
    dust.opacityMul = .80f;
    dust.buoyancy = -.26f;
    dust.useWorldGround = true;
    dust.collideGround = true;
    VFX_ComposeImpactDustEx(p, &dust);
}

static VFX_SurfaceFreezeConfig Ice(VFX_SurfaceFreezePreset preset, Vector3 source,
                                   float spread, float hold, float thaw)
{
    VFX_SurfaceFreezeConfig ice = VFX_SurfaceFreeze_DefaultConfig();
    VFX_SurfaceFreeze_ApplyPreset(&ice, preset);
    VFX_SurfaceFreeze_ApplyStyle(&ice, VFX_SURFACE_FREEZE_STYLE_SNOW_ICE);
    ice.source = source;
    ice.spreadDuration = spread;
    ice.holdDuration = hold;
    ice.thawDuration = thaw;
    ice.linearSpread = true;
    /* Pure white snow-ice tone (zero blue/cyan tint) */
    ice.rimeFrostColor = WHITE;
    ice.glazeTintColor = ColorLerp(WHITE, BLACK, 0.08f);
    ice.deepIceColor   = ColorLerp(WHITE, BLACK, 0.28f);
    ice.frostDensity   = fmaxf(ice.frostDensity, 1.00f);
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
    *c = (Cast){ .active = true, .replay = replay, .duration = seconds, .scale = 1.0f,
                 .origin = a && a->active ? a->position : start };
    ResetCastHandles(c);
    ++s->count;
    if (params.level > 1 && a && a->lastCastSkillIndex == s->index)
        c->scale = fmaxf(1.0f, a->lastCastDamageScale);
    Vector3 dir = Vector3Subtract(target, c->origin);
    dir.y = 0.0f;
    float yaw = a ? a->facingYaw : 0.0f;
    float length = Vector3Length(dir);
    c->forward = length > .01f ? Vector3Normalize(dir) : (Vector3){sinf(yaw), 0.0f, cosf(yaw)};
    c->side = (Vector3){c->forward.z, 0.0f, -c->forward.x};
    c->aim = Ground(Offset(c->origin, c->forward, fminf(length, 7.0f)), 0.0f);

    const int limbs = LimbCount(move);
    float wakeDur = (move == HBCP_HOI_PHONG_NHIEP_TUYET) ? seconds * g->streamStopU
                                                        : s->def->castSecs + .18f;
    for (int i = 0; i < limbs; ++i) {
        c->limbPos[i] = LimbPos(c, id, a, i);
        MotionWakeDesc wake = {
            .radiusM = move == HBCP_DIEM_SUONG ? .45f : (i >= 2 ? .92f : .80f),
            .tailLifetimeSec = .26f, .emissionDurationSec = wakeDur,
            .velocityScale = .78f, .swirlMps = (i & 1) ? -2.2f : 2.2f,
            .receiverMask = MOTION_RECEIVER_ALL_ENV, .priority = 12
        };
        c->wake[i] = MotionFields_CreateWake(&wake);

        VFX_ColdAirflowConfig lc = ColdAir(VFX_COLD_AIRFLOW_PRESET_LIMB_STREAM,
                                           c->limbPos[i], c->limbPos[i]);
        lc.density    = (i >= 2) ? 1.45f : 1.25f;
        lc.puffRadius = (i >= 2) ? 0.28f : 0.24f;
        lc.snowRatio  = (i >= 2) ? 0.90f : 0.72f;
        c->limbAirflow[i] = VFX_ComposeColdAirflow(&lc);
    }

    RegisterSkillCastAnimSeconds(s->index, seconds);
    Skill_RequestAnimExact(id, custom ? g->clip : g->fallback, seconds);
    PlayCastSound(EFFECT_PRESET_ICE_SHATTER);
}

/* Twin white snow-ice paths + braided ColdAirflow streams race from launch
 * flanks to c->aim over 0.62s (>= 0.60s C9 telegraph). Killed cleanly on abort. */
static void OpenSeal(Cast *c, float windup)
{
    Vector3 base = Ground(c->origin, 0.0f);
    float telDur = windup - SEAL_OPEN;
    for (int h = 0; h < 2; ++h) {
        float sign = h ? 1.0f : -1.0f;
        Vector3 foot = Ground(Offset(base, c->side, sign * .42f), 0.0f);
        Powder(foot, c->forward, VFX_IMPACT_DUST_SHAPE_DIRECTIONAL, .64f);
        VFX_SurfaceFreezeConfig path = Ice(VFX_SURFACE_FREEZE_PRESET_PATH_HOARFROST,
                                           foot, telDur, .24f, .44f);
        path.target = c->aim;
        path.pathWidth = .44f;
        path.crackDensity = 1.15f;
        path.pathPointCount = 5;
        path.pathPoints[0] = foot;
        path.pathPoints[1] = Ground(Offset(Vector3Lerp(foot, c->aim, .35f), c->side, sign * .88f), 0.0f);
        path.pathPoints[2] = Ground(Offset(Vector3Lerp(foot, c->aim, .66f), c->side, sign * 1.32f), 0.0f);
        path.pathPoints[3] = Ground(Offset(Vector3Lerp(foot, c->aim, .92f), c->side, sign * .82f), 0.0f);
        path.pathPoints[4] = c->aim;
        c->tell[h] = VFX_ComposeSurfaceFreeze(&path);

        VFX_ColdAirflowConfig st = ColdAir(VFX_COLD_AIRFLOW_PRESET_PALM_CURRENT, foot, c->aim);
        st.pathPointCount = 5;
        for (int k = 0; k < 5; ++k) {
            st.pathPoints[k] = path.pathPoints[k];
            st.pathPoints[k].y += .24f + .10f * sinf((k / 4.0f) * PI);
        }
        st.radius = .44f;
        st.strandRadius = .15f;
        st.emitDuration = telDur * .90f;
        st.flowSpeed = 8.4f;
        st.density = 1.10f;
        st.puffRadius = .28f;
        st.katabaticRatio = .80f;
        st.snowRatio = .68f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&st));
    }

    Vector3 aimLow = Ground(c->aim, .24f);
    VFX_ColdAirflowConfig conv = ColdAir(VFX_COLD_AIRFLOW_PRESET_FROST_CYCLONE, aimLow, aimLow);
    conv.radius = 2.60f;
    conv.emitDuration = telDur;
    conv.flowSpeed = 4.2f;
    conv.swirlSpeed = 5.4f;
    conv.density = 1.15f;
    conv.puffRadius = .32f;
    conv.snowRatio = .75f;
    TrackAirflow(c, VFX_ComposeColdAirflow(&conv));
}

/* Mid-windup anticipation beats matched to each animation's coil/launch pose. */
static void Gather(Cast *c, HBCPMove move)
{
    const Vector3 up = { 0.0f, 1.0f, 0.0f };
    Vector3 low = Ground(c->origin, .10f);

    if (move == HBCP_PHAT_TUYET) {
        VFX_SurfaceFreezeConfig stance = Ice(VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE,
                                             Ground(c->origin, 0.0f), .24f, .38f, .45f);
        stance.radius = 1.18f;
        stance.frostDensity = 0.96f;
        VFX_ComposeSurfaceFreeze(&stance);
        VFX_ColdAirflowConfig coil = ColdAir(VFX_COLD_AIRFLOW_PRESET_CRESCENT_SWEEP,
                                             Ground(c->origin, .65f), c->limbPos[0]);
        coil.forward = Vector3Negate(c->side);
        coil.radius = 1.15f;
        coil.arcSpanDeg = 105.0f;
        coil.emitDuration = .18f;
        coil.swirlSpeed = -4.6f;
        coil.density = 1.05f;
        coil.puffRadius = .28f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&coil));
    } else if (move == HBCP_HAN_LUU_SONG_CHUONG) {
        VFX_ColdAirflowConfig eddy = ColdAir(VFX_COLD_AIRFLOW_PRESET_MOON_HALO,
                                             Ground(c->origin, .72f), Ground(c->origin, .72f));
        eddy.radius = 1.05f;
        eddy.emitDuration = .26f;
        eddy.density = 1.10f;
        eddy.puffRadius = .28f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&eddy));
    } else if (move == HBCP_HOI_PHONG_NHIEP_TUYET) {
        VFX_SurfaceFreezeConfig inner = Ice(VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE,
                                            Ground(c->origin, 0.0f), .32f, .52f, .45f);
        inner.radius = 1.78f;
        inner.crackDensity = 1.08f;
        VFX_ComposeSurfaceFreeze(&inner);
        Vector3 center = Ground(c->origin, .36f);
        VFX_ColdAirflowConfig orb = ColdAir(VFX_COLD_AIRFLOW_PRESET_MOON_HALO, center, center);
        orb.radius = 1.85f;
        orb.emitDuration = .36f;
        orb.swirlSpeed = 7.8f;
        orb.density = 1.35f;
        orb.puffRadius = .32f;
        orb.katabaticRatio = .85f;
        orb.snowRatio = .95f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&orb));
        Wind_SpawnVortex(center, up, 4.6f, 11.0f, 6.5f, .80f);
        MotionFields_SpawnStaticVortex(center, up, GATHER_RADIUS, 6.2f, 7.5f, .80f, .10f, .20f);
    } else if (move == HBCP_BANG_HA_HOP_AN) {
        VFX_SurfaceFreezeConfig launch = Ice(VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE,
                                             Ground(c->origin, 0.0f), .20f, .48f, .42f);
        launch.radius = 1.38f;
        launch.crackDensity = 1.18f;
        VFX_ComposeSurfaceFreeze(&launch);
        VFX_ColdAirflowConfig lift = ColdAir(VFX_COLD_AIRFLOW_PRESET_EARTH_SLAM_BLOOM, low, low);
        lift.radius = 1.55f;
        lift.emitDuration = .18f;
        lift.flowSpeed = 4.6f;
        lift.density = 1.05f;
        lift.puffRadius = .34f;
        lift.snowRatio = .85f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&lift));
        Powder(low, up, VFX_IMPACT_DUST_SHAPE_GROUND_RING, .84f);
    } else if (move == HBCP_BAO_NGUYET) {
        VFX_SurfaceFreezeConfig moon = Ice(VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE,
                                           Ground(c->origin, 0.0f), .26f, .62f, .46f);
        moon.radius = 1.56f;
        moon.frostDensity = 1.00f;
        VFX_ComposeSurfaceFreeze(&moon);
        VFX_ColdAirflowConfig halo = ColdAir(VFX_COLD_AIRFLOW_PRESET_MOON_HALO,
                                             Ground(c->origin, .85f), Ground(c->origin, .85f));
        halo.radius = 1.05f;
        halo.emitDuration = .24f;
        halo.density = 1.05f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&halo));
    } else if (move == HBCP_TUYET_TAN_HOI_XUAN) {
        VFX_SurfaceFreezeConfig inner = Ice(VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE,
                                            Ground(c->origin, 0.0f), .36f, .42f, .48f);
        inner.radius = 1.58f;
        inner.frostDensity = 0.96f;
        VFX_ComposeSurfaceFreeze(&inner);
        VFX_ColdAirflowConfig rise = ColdAir(VFX_COLD_AIRFLOW_PRESET_MOON_HALO,
                                             Ground(c->origin, .36f), Ground(c->origin, .36f));
        rise.radius = 1.35f;
        rise.emitDuration = .34f;
        rise.density = 1.20f;
        rise.katabaticRatio = .85f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&rise));
        Wind_SpawnGust(low, up, 1.75f, 3.8f, .36f);
    }
}

static void Release(Cast *c, HBCPMove move)
{
    const Vector3 up = { 0.0f, 1.0f, 0.0f };
    Vector3 p = c->limbPos[0];
    Vector3 mid = Vector3Lerp(p, c->limbPos[1], .5f);
    Vector3 low = Ground(c->origin, .10f);

    switch (move) {
    case HBCP_DIEM_SUONG: {
        Vector3 strikeEnd = Ground(Offset(p, c->forward, 2.05f), .38f);
        VFX_ColdAirflowConfig thrust = ColdAir(VFX_COLD_AIRFLOW_PRESET_PALM_CURRENT, p, strikeEnd);
        thrust.radius = .44f;
        thrust.strandRadius = .14f;
        thrust.emitDuration = .24f;
        thrust.flowSpeed = 8.4f;
        thrust.density = 1.35f;
        thrust.puffRadius = .32f;
        thrust.katabaticRatio = .85f;
        thrust.snowRatio = .90f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&thrust));

        VFX_SurfaceFreezeConfig tongue = Ice(VFX_SURFACE_FREEZE_PRESET_PATH_HOARFROST,
                                             Ground(Offset(c->origin, c->forward, .25f), 0.0f),
                                             .16f, .34f, .42f);
        tongue.target = Ground(Offset(c->origin, c->forward, 2.08f), 0.0f);
        tongue.pathWidth = .40f;
        tongue.crackDensity = 1.08f;
        VFX_ComposeSurfaceFreeze(&tongue);
        Powder(p, c->forward, VFX_IMPACT_DUST_SHAPE_DIRECTIONAL, .74f);
        GranularSnowCurtain(Ground(Offset(c->origin, c->forward, 1.15f), .28f),
                            Ground(Offset(c->origin, c->forward, 2.25f), .45f),
                            0.95f, 2.8f, 2.4f, 1.8f, 28);
        Wind_SpawnGust(p, c->forward, 1.85f, 8.2f, .28f);
        Push(c, 2.1f, .65f, .18f);
        break;
    }
    case HBCP_PHAT_TUYET: {
        /* hk_hkmala_000117_02 diagonal whip -> curved snow-ice crescent + ARC_SWEEP cold airflow */
        VFX_SurfaceFreezeConfig arc = Ice(VFX_SURFACE_FREEZE_PRESET_PATH_HOARFROST,
                                          Ground(p, 0.0f), .20f, .44f, .48f);
        arc.pathWidth = .62f;
        arc.crackDensity = 1.20f;
        arc.pathPointCount = 5;
        for (int i = 0; i < 5; ++i) {
            float angle = (i - 2) * .48f;
            Vector3 radial = Vector3Add(Vector3Scale(c->forward, cosf(angle)),
                                        Vector3Scale(c->side, sinf(angle)));
            float r = 1.48f + .38f * i;
            arc.pathPoints[i] = Ground(Offset(c->origin, radial, r), 0.0f);
        }
        arc.source = arc.pathPoints[0];
        arc.target = arc.pathPoints[4];
        VFX_ComposeSurfaceFreeze(&arc);

        VFX_ColdAirflowConfig sweep = ColdAir(VFX_COLD_AIRFLOW_PRESET_CRESCENT_SWEEP,
                                              Ground(c->origin, .65f), arc.pathPoints[2]);
        sweep.forward = c->forward;
        sweep.radius = 2.18f;
        sweep.arcSpanDeg = 148.0f;
        sweep.emitDuration = .34f;
        sweep.density = 1.45f;
        sweep.puffRadius = .36f;
        sweep.katabaticRatio = .85f;
        sweep.snowRatio = 1.0f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&sweep));

        GranularSnowCurtain(Ground(Offset(c->origin, c->forward, 1.65f), .32f),
                            Ground(Offset(c->origin, c->forward, 2.65f), .68f),
                            1.65f, 2.6f, 3.8f, 2.0f, 36);
        Vector3 sweepDir = Vector3Normalize(Vector3Add(c->forward, c->side));
        Wind_SpawnGust(p, sweepDir, 3.4f, 8.6f, .38f);
        Wind_SpawnVortex(Ground(Offset(c->origin, c->forward, 1.35f), .45f), up, 2.8f, 6.4f, 2.4f, .55f);
        Powder(p, sweepDir, VFX_IMPACT_DUST_SHAPE_DIRECTIONAL, .92f);
        Push(c, 3.4f, 2.8f, .24f);
        break;
    }
    case HBCP_HAN_LUU_SONG_CHUONG: {
        /* kf_tai_g_482_2 twin-palm push -> 7.5m snow-ice lane + braided PATH_STREAM cold river */
        Vector3 end = Ground(Offset(c->origin, c->forward, WAVE_LENGTH), 0.0f);
        VFX_SurfaceFreezeConfig path = Ice(VFX_SURFACE_FREEZE_PRESET_PATH_FROST_TRAIL,
                                           Ground(c->origin, 0.0f), WAVE_SECONDS, .48f, .58f);
        path.target = end;
        path.pathWidth = WAVE_HALF_WIDTH + .10f;
        path.crackDensity = 1.24f;
        VFX_ComposeSurfaceFreeze(&path);

        VFX_ColdAirflowConfig river = ColdAir(VFX_COLD_AIRFLOW_PRESET_PALM_CURRENT, mid, end);
        river.pathPointCount = 6;
        for (int i = 0; i < 6; ++i) {
            float frac = i / 5.0f;
            float sway = sinf(frac * PI * 2.0f) * .28f;
            Vector3 base = Offset(Offset(c->origin, c->forward, .45f + frac * (WAVE_LENGTH - .45f)),
                                  c->side, sway);
            river.pathPoints[i] = Ground(base, .78f - .44f * frac);
        }
        river.radius = .92f;
        river.strandRadius = .28f;
        river.emitDuration = WAVE_SECONDS;
        river.flowSpeed = 11.2f;
        river.swirlSpeed = 4.2f;
        river.density = 1.55f;
        river.puffRadius = .38f;
        river.katabaticRatio = .95f;
        river.snowRatio = 1.0f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&river));

        GranularSnowCurtain(Ground(Offset(c->origin, c->forward, 2.4f), .36f),
                            Ground(Offset(c->origin, c->forward, 5.8f), .56f),
                            1.45f, 3.2f, 2.6f, 2.1f, 42);
        Wind_SpawnGust(mid, c->forward, 3.8f, 9.8f, .46f);
        Push(c, WAVE_LENGTH, WAVE_HALF_WIDTH, WAVE_SECONDS);
        break;
    }
    case HBCP_HOI_PHONG_NHIEP_TUYET: {
        /* sweep_kick_a_to_b 360-deg whirlwind -> white permafrost ring + FROST_CYCLONE */
        VFX_SurfaceFreezeConfig field = Ice(VFX_SURFACE_FREEZE_PRESET_PERMAFROST_FIELD,
                                            Ground(c->origin, 0.0f), .36f, .88f, .58f);
        field.radius = GATHER_RADIUS - .25f;
        field.crackDensity = 1.28f;
        VFX_ComposeSurfaceFreeze(&field);

        Vector3 vortexMid = Ground(c->origin, .40f);
        VFX_ColdAirflowConfig cyc = ColdAir(VFX_COLD_AIRFLOW_PRESET_FROST_CYCLONE, vortexMid, vortexMid);
        cyc.radius = 3.35f;
        cyc.emitDuration = .68f;
        cyc.strandCount = 3;
        cyc.density = 1.55f;
        cyc.puffRadius = .38f;
        cyc.katabaticRatio = .95f;
        cyc.snowRatio = 1.0f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&cyc));

        GranularSnowCurtain(low, Offset(low, up, .95f), 2.45f, 2.2f, 5.6f, 2.2f, 46);
        Wind_SpawnVortex(low, up, 4.8f, 6.2f, 11.4f, .68f);
        MotionFields_SpawnStaticAttractor(vortexMid, GATHER_RADIUS, 12.5f, .36f, .02f, .14f);
        Powder(vortexMid, up, VFX_IMPACT_DUST_SHAPE_GROUND_RING, 1.18f);
        break;
    }
    case HBCP_BANG_HA_HOP_AN: {
        /* nghich_long_tran_dia earth-slamming right palm -> dual white seals + dual katabatic blooms */
        Vector3 slamGround = Ground(c->limbPos[0], 0.0f);
        VFX_SurfaceFreezeConfig palmIce = Ice(VFX_SURFACE_FREEZE_PRESET_PERMAFROST_FIELD,
                                              slamGround, .14f, .78f, .52f);
        palmIce.radius = 2.05f;
        palmIce.crackDensity = 1.36f;
        VFX_ComposeSurfaceFreeze(&palmIce);

        VFX_SurfaceFreezeConfig field = Ice(VFX_SURFACE_FREEZE_PRESET_PERMAFROST_FIELD,
                                            c->aim, .15f, .88f, .58f);
        field.radius = SEAL_RADIUS;
        field.crackDensity = 1.45f;
        VFX_ComposeSurfaceFreeze(&field);

        Vector3 aimGround = Ground(c->aim, .22f);
        Vector3 slamLift  = Ground(slamGround, .20f);
        VFX_ColdAirflowConfig aimBloom = ColdAir(VFX_COLD_AIRFLOW_PRESET_EARTH_SLAM_BLOOM, aimGround, aimGround);
        aimBloom.radius = 3.05f;
        aimBloom.emitDuration = .32f;
        aimBloom.density = 1.65f;
        aimBloom.puffRadius = .42f;
        aimBloom.katabaticRatio = 1.0f;
        aimBloom.snowRatio = 1.0f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&aimBloom));

        VFX_ColdAirflowConfig palmBloom = ColdAir(VFX_COLD_AIRFLOW_PRESET_EARTH_SLAM_BLOOM, slamLift, slamLift);
        palmBloom.radius = 1.95f;
        palmBloom.emitDuration = .24f;
        palmBloom.flowSpeed = 5.2f;
        palmBloom.density = 1.15f;
        palmBloom.puffRadius = .36f;
        palmBloom.katabaticRatio = .95f;
        palmBloom.snowRatio = .85f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&palmBloom));

        GranularSnowCurtain(aimGround, Offset(aimGround, up, 1.05f), 2.25f, 2.8f, 3.8f, 2.2f, 52);
        MotionFields_SpawnRadialBurst(aimGround, SEAL_RADIUS, 18.0f, 4.2f, .58f, .34f, .03f, .15f);
        Wind_SpawnRadialBlast(aimGround, 5.2f, 10.4f, .52f);
        Wind_SpawnRadialBlast(slamLift, 3.0f, 7.0f, .36f);

        Powder(aimGround, up, VFX_IMPACT_DUST_SHAPE_GROUND_RING, 1.58f);
        Powder(slamLift, up, VFX_IMPACT_DUST_SHAPE_GROUND_RING, 1.04f);
        break;
    }
    case HBCP_BAO_NGUYET: {
        Vector3 bodyMid = Ground(c->origin, .90f);
        VFX_ColdAirflowConfig halo = ColdAir(VFX_COLD_AIRFLOW_PRESET_MOON_HALO, bodyMid, bodyMid);
        halo.radius = 1.16f;
        halo.emitDuration = .64f;
        halo.density = 1.40f;
        halo.puffRadius = .32f;
        halo.snowRatio = .95f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&halo));

        GranularSnowCurtain(low, Offset(low, up, .95f), 1.35f, 1.6f, 3.6f, 1.9f, 28);
        MotionFields_SpawnStaticVortex(bodyMid, up, 1.15f, 3.8f, 1.4f, .44f, .05f, .14f);
        Wind_SpawnVortex(bodyMid, up, 1.65f, 5.4f, 1.8f, .52f);
        break;
    }
    case HBCP_TUYET_TAN_HOI_XUAN: {
        VFX_SurfaceFreezeConfig thaw = Ice(VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE,
                                           Ground(c->origin, 0.0f), .40f, .48f, .72f);
        thaw.radius = 3.85f;
        thaw.frostDensity = 0.94f;
        VFX_ComposeSurfaceFreeze(&thaw);

        VFX_ColdAirflowConfig bloom = ColdAir(VFX_COLD_AIRFLOW_PRESET_EARTH_SLAM_BLOOM,
                                              Ground(c->origin, .26f), Ground(c->origin, .26f));
        bloom.radius = 3.65f;
        bloom.emitDuration = .38f;
        bloom.flowSpeed = 5.0f;
        bloom.swirlSpeed = 2.4f;
        bloom.density = 1.45f;
        bloom.puffRadius = .38f;
        bloom.katabaticRatio = .90f;
        bloom.snowRatio = 1.0f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&bloom));

        GranularSnowCurtain(low, Offset(low, up, .90f), 2.15f, 2.0f, 2.4f, 2.1f, 38);
        MotionFields_SpawnPressureWave(low, 10.0f, .64f, 7.0f, THAW_RADIUS, .48f, .03f, .18f,
                                       MOTION_RECEIVER_ALL_ENV);
        Wind_SpawnRadialBlast(low, 5.0f, 7.8f, .55f);
        break;
    }
    default: break;
    }
}

static float Amount(const VoHocSkillDef *d, VoHocFx fx)
{
    for (int i = 0; i < d->fxCount; ++i)
        if (d->fx[i].fx == fx) return d->fx[i].amount;
    return 0.0f;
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
    if (slow > 0.0f) Entity_AddModifier(target, .70f, slow / .30f);
    if (pull > 0.0f) Entity_ApplyPull(target, c->origin, pull / .36f, .36f);
    if (freeze > 0.0f) Entity_ApplyFreeze(target, freeze);
    if (Amount(d, VH_FX_FROST_MARK) > 0.0f) FrostMark(c, owner, target);
    if (d->shape == VH_SHAPE_SINGLE) {
        pos.y += 1.08f;
        Powder(pos, c->forward, VFX_IMPACT_DUST_SHAPE_FAN_PLANE, .54f);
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
            if (fabsf(a->position.y - Ground(a->position, 0.0f).y) > .85f) continue;
        } else if (fabsf(delta.y) > 1.5f) continue;
        if (move == HBCP_HAN_LUU_SONG_CHUONG) {
            unsigned int bit = 1u << (target & 31);
            if (x < prev || x > front || z > WAVE_HALF_WIDTH || (c->struck[target / 32] & bit)) continue;
            c->struck[target / 32] |= bit;
        } else if (dist2 > radius * radius) continue;
        if (move == HBCP_DIEM_SUONG) {
            if (x > 0.0f && z <= .60f && dist2 <= best) {
                nearest = target;
                best = dist2;
            }
            continue;
        }
        if (move == HBCP_PHAT_TUYET && (x <= 0.0f || z > x * 1.42f)) continue;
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
        Entity_AddModifier(ally, 1.0f + Amount(d, VH_FX_SPEED) / 3.0f, 3);
        if (ally != id) Powder(Ground(a->position, .08f), (Vector3){0, 1, 0},
                               VFX_IMPACT_DUST_SHAPE_GROUND_RING, .46f);
    }
}

static void AdvanceWave(Cast *c, int id, float before, float after)
{
    float prev = Clamp(before / WAVE_SECONDS, 0.0f, 1.0f);
    float front = Clamp(after / WAVE_SECONDS, 0.0f, 1.0f);
    if (!c->replay) Strike(c, HBCP_HAN_LUU_SONG_CHUONG, id, prev * WAVE_LENGTH, front * WAVE_LENGTH);
    if (prev < 1.0f && front >= 1.0f) {
        Vector3 p = Ground(Offset(c->origin, c->forward, WAVE_LENGTH), .22f);
        Powder(p, c->forward, VFX_IMPACT_DUST_SHAPE_DIRECTIONAL, 1.02f);
        VFX_ColdAirflowConfig crest = ColdAir(VFX_COLD_AIRFLOW_PRESET_EARTH_SLAM_BLOOM, p, p);
        crest.radius = 1.65f;
        crest.emitDuration = .18f;
        crest.flowSpeed = 4.6f;
        crest.density = 1.05f;
        crest.puffRadius = .34f;
        TrackAirflow(c, VFX_ComposeColdAirflow(&crest));
    }
}

/* Visual choreography accents synced to secondary animation peaks (no extra hits). */
static void UpdateChoreographyBeats(Cast *c, HBCPMove move, float prevU, float curU)
{
    const Vector3 up = { 0.0f, 1.0f, 0.0f };

    if (move == HBCP_HAN_LUU_SONG_CHUONG) {
        if (!(c->beatFlags & 1u) && prevU < .87f && curU >= .87f) {
            c->beatFlags |= 1u;
            Vector3 mid = Vector3Lerp(c->limbPos[0], c->limbPos[1], .5f);
            VFX_ColdAirflowConfig snap = ColdAir(VFX_COLD_AIRFLOW_PRESET_PALM_CURRENT,
                                                 mid, Offset(mid, c->forward, 2.8f));
            snap.radius = .52f;
            snap.emitDuration = .20f;
            snap.density = 1.25f;
            snap.puffRadius = .32f;
            TrackAirflow(c, VFX_ComposeColdAirflow(&snap));
        }
    } else if (move == HBCP_HOI_PHONG_NHIEP_TUYET) {
        if (!(c->beatFlags & 1u) && prevU < .39f && curU >= .39f) {
            c->beatFlags |= 1u;
            Vector3 rf = c->limbPos[2];
            Vector3 out = Vector3Subtract(rf, c->origin);
            out.y = 0.0f;
            out = (Vector3LengthSqr(out) < .01f) ? c->forward : Vector3Normalize(out);
            VFX_ColdAirflowConfig sw = ColdAir(VFX_COLD_AIRFLOW_PRESET_CRESCENT_SWEEP,
                                               Ground(c->origin, .22f), rf);
            sw.forward = out;
            sw.radius = 1.65f;
            sw.arcSpanDeg = 135.0f;
            sw.emitDuration = .20f;
            sw.density = 1.15f;
            sw.puffRadius = .32f;
            TrackAirflow(c, VFX_ComposeColdAirflow(&sw));
            Wind_SpawnVortex(Ground(c->origin, .25f), up, 4.2f, 5.5f, 9.5f, .45f);
        }
        if (!(c->beatFlags & 2u) && prevU < .57f && curU >= .57f) {
            c->beatFlags |= 2u;
            Vector3 lf = c->limbPos[3];
            Vector3 out = Vector3Subtract(lf, c->origin);
            out.y = 0.0f;
            out = (Vector3LengthSqr(out) < .01f) ? c->side : Vector3Normalize(out);
            VFX_ColdAirflowConfig sw = ColdAir(VFX_COLD_AIRFLOW_PRESET_CRESCENT_SWEEP,
                                               Ground(c->origin, .22f), lf);
            sw.forward = out;
            sw.radius = 1.75f;
            sw.arcSpanDeg = 135.0f;
            sw.emitDuration = .20f;
            sw.density = 1.10f;
            sw.puffRadius = .30f;
            TrackAirflow(c, VFX_ComposeColdAirflow(&sw));
        }
    } else if (move == HBCP_BANG_HA_HOP_AN) {
        if (!(c->beatFlags & 1u) && prevU < .33f && curU >= .33f) {
            c->beatFlags |= 1u;
            Vector3 apex = Vector3Lerp(c->limbPos[0], c->limbPos[1], .5f);
            VFX_ColdAirflowConfig halo = ColdAir(VFX_COLD_AIRFLOW_PRESET_MOON_HALO, apex, apex);
            halo.radius = 0.95f;
            halo.emitDuration = .24f;
            halo.density = 1.15f;
            halo.puffRadius = .32f;
            halo.katabaticRatio = .35f;
            TrackAirflow(c, VFX_ComposeColdAirflow(&halo));
        }
    }
}

void HBCP_Update(HBCPMove move, float dt)
{
    MoveState *s = &s_moves[move];
    if (!s->count || dt <= 0.0f) return;
    const float contact = s->def->castSecs;
    const PalmGesture *g = &kGesture[move];
    const int limbs = LimbCount(move);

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
        float prevU = c->duration > .001f ? Clamp(prev / c->duration, 0.0f, 1.0f) : 1.0f;
        float curU  = c->duration > .001f ? Clamp(c->age / c->duration, 0.0f, 1.0f) : 1.0f;
        float streamStopTime = c->duration * g->streamStopU;

        if (prev < contact && a && a->active) c->origin = a->position;

        if (!c->streamsStopped) {
            for (int i = 0; i < limbs; ++i) {
                Vector3 p = LimbPos(c, id, a, i);
                Vector3 v = Vector3Scale(Vector3Subtract(p, c->limbPos[i]), 1.0f / dt);
                float speed = Vector3Length(v);
                if (speed > 16.0f) v = Vector3Scale(v, 16.0f / speed);
                if (c->wake[i] != MOTION_FIELD_INVALID)
                    MotionFields_RecordWake(c->wake[i], p, v, speed > 45.0f);
                if (c->limbAirflow[i] > 0)
                    VFX_ColdAirflow_UpdateSocket(c->limbAirflow[i], p, v);
                c->limbPos[i] = p;
            }
            if (c->age >= streamStopTime) {
                StopLimbAirflows(c);
                EndWakes(c);
            }
        }

        if (prev < contact) {
            float gatherTime = (move == HBCP_BANG_HA_HOP_AN) ? .11f
                             : (move == HBCP_HOI_PHONG_NHIEP_TUYET) ? .26f
                             : contact * .40f;
            if (prev < gatherTime && c->age >= gatherTime) Gather(c, move);
            if (move == HBCP_BANG_HA_HOP_AN && prev < SEAL_OPEN && c->age >= SEAL_OPEN)
                OpenSeal(c, contact);
            if (c->age >= contact) {
                if (move != HBCP_HOI_PHONG_NHIEP_TUYET) EndWakes(c);
                Release(c, move);
                if (!c->replay && move != HBCP_HAN_LUU_SONG_CHUONG) {
                    if (s->def->role == VH_ROLE_SUPPORT) Support(c, move, id, a);
                    else Strike(c, move, id, 0.0f, 0.0f);
                }
                if (s->def->role == VH_ROLE_STRIKE) PlayImpactSound(EFFECT_PRESET_ICE_SHATTER);
            }
        }

        UpdateChoreographyBeats(c, move, prevU, curU);

        float end = c->duration;
        if (move == HBCP_HAN_LUU_SONG_CHUONG) {
            if (c->age >= contact && prev < contact + WAVE_SECONDS)
                AdvanceWave(c, id, prev - contact, c->age - contact);
            end = fmaxf(end, contact + WAVE_SECONDS);
        }
        if (c->age >= end) HBCP_Abort(move, id);
    }
}
