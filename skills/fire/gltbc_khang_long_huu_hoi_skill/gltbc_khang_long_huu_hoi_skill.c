#include "skills/fire/gltbc_khang_long_huu_hoi_skill/gltbc_khang_long_huu_hoi_skill.h"
#include "skills/skill_helper.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "core/composition/visual_composer.h"
#include "core/motion/motion_env_recipe.h"
#include "core/vfx_model/vfx_model.h"
#include "core/vfx_light.h"
#include "core/time_fx.h"
#include "maps/map_manager.h"
#include "entities/entities.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Kháng Long Hữu Hối — Martial Kata Qi Gather (4 Orbiting Golden Dragons) -> Staggered 4-Dragon Palm Surge.
 * Exact two-clip seamless sequence verified from humanoid_anims.glb (0.000m seam match between clips):
 *   Stage 1 (0.00..0.68s): `standing_2h_cast_spell_01` via Skill_RequestAnimExact(0.68s)
 *     - Flowing high-low-high martial arm sweeps & footwork while 4 smaller golden dragons
 *       weave in out-of-phase counter-rotating 3D orbits around the caster.
 *   Stage 2 (0.68..1.32s): `standing_2h_magic_attack_02` via Skill_RequestAnimExact(0.64s)
 *     - 0.68..1.00s (u2=0.00..0.50): hip-coil gather tightens all 4 dragons around caster flanks.
 *     - 1.00..1.24s (staggered 0/80/160/240ms): double-palm thrust peels the 4 dragons off their
 *       orbits in cascading out-of-phase 3D helical arcs that hammer the target 1-2-3-4!
 */
#define MAX_KLHH_INST       3
#define KLHH_DRAGON_COUNT   4
#define KLHH_SPINE_BONES    24
#define KLHH_SMALL_SCALE    0.26f
#define KLHH_KATA_SECS      1.15f
#define KLHH_PALM_SECS      1.10f
#define KLHH_LAUNCH_SECS    (KLHH_KATA_SECS + KLHH_PALM_SECS * 0.50f) /* 1.70s exact palm-thrust frame */
#define KLHH_SPEED_MPS      16.0f
#define KLHH_MIN_RANGE_M    3.5f
#define KLHH_MAX_RANGE_M    13.0f
#define KLHH_DISSOLVE_SECS  0.44f
#define KLHH_HIT_RADIUS     1.65f
#define KLHH_ORBIT_R_WIDE   1.58f
#define KLHH_ORBIT_R_REL    0.86f
#define KLHH_ORBIT_R_NOM    1.25f
#define KLHH_SPARK_PERIOD   0.034f

typedef struct {
    Vector3 origin;
    Vector3 dir;
    Vector3 right;
    float   groundY;
    float   scale;
    float   targetRange;
    float   sideSign;     /* +1 right flank (CCW), -1 left flank (CW) */
    float   yRelOff;      /* Vertical offset at release (+upper / -lower) */
    float   yWave;        /* Orbit 3D vertical weave amplitude */
    float   braidHalfTurns; /* Per-dragon out-of-phase spiral twist count */
    float   midFlare;     /* Per-dragon mid-flight radial arch expansion */
    float   orbitRadNom;
    float   sRelease;
    bool    impacted;
    float   impactArc;
} KhangLongDragonCurve;

typedef struct {
    int                  modelHandle;
    bool                 launched;
    bool                 impacted;
    float                launchTime;
    float                flightSecs;
    float                impactTime;
    KhangLongDragonCurve curve;
    Vector3              prevHeadPos;
    float                headArc;
} KhangLongDragon;

typedef struct {
    bool                 active;
    bool                 palmAnimTriggered;
    bool                 palmBurstFired;
    bool                 impactPointLocked;
    int                  ownerAgentId;
    int                  lockedTargetId;
    int                  impactedCount;
    float                consumeMult;
    bool                 consumeComputed;
    KhangLongDragon      dragons[KLHH_DRAGON_COUNT];
    MotionFieldHandle    wakeHandles[2]; /* Counter-rotating pair wakes (CCW + CW) */
    Vector3              casterOrigin;
    Vector3              lockedImpactPos;
    Vector3              dir;
    Vector3              right;
    float                groundY;
    float                targetRange;
    float                elapsed;
    float                sparkTimer;
    float                damage;
    float                sizeScale;
    MotionRecipeInstance castRecipe;
    MotionRecipeInstance impactRecipe;
} KhangLongInst;

static KhangLongInst s_inst[MAX_KLHH_INST];
static int           s_skillIndex    = -1;
static int           s_tiemLongIndex = -1;

/* Per-dragon launch stagger, speed multiplier, and out-of-phase helical profiles */
static const float kLaunchDelay[KLHH_DRAGON_COUNT]   = { 0.00f, 0.11f, 0.22f, 0.33f };
static const float kSpeedMult[KLHH_DRAGON_COUNT]     = { 1.05f, 1.02f, 0.99f, 1.04f };
static const float kDmgShare[KLHH_DRAGON_COUNT]      = { 0.25f, 0.20f, 0.20f, 0.35f };
static const float kSide[KLHH_DRAGON_COUNT]          = { +1.0f, -1.0f, +1.0f, -1.0f };
static const float kYOff[KLHH_DRAGON_COUNT]          = { +0.44f, +0.44f, -0.24f, -0.24f };
static const float kYWave[KLHH_DRAGON_COUNT]         = { +0.24f, -0.24f, -0.24f, +0.24f };
static const float kTurns[KLHH_DRAGON_COUNT]         = {  1.00f,  1.08f,  1.25f,  1.35f };
static const float kBraidHalfTurns[KLHH_DRAGON_COUNT]= {  1.45f,  1.95f,  1.25f,  2.25f };
static const float kMidFlare[KLHH_DRAGON_COUNT]      = {  0.24f,  0.54f,  0.42f,  0.68f };

/* Single C1-continuous world-space curve per dragon:
 *   s <= sRelease: 3D tightening orbit around caster, arriving at (+sideSign*R_rel, yRelOff, 0)
 *                  with exact +dir forward tangent at its own staggered launchTime.
 *   s >  sRelease: out-of-phase flaring helical arc converging tightly onto targetRange. */
static Vector3 KhangLongDragon_Evaluate(float s, void *userData)
{
    const KhangLongDragonCurve *c = (const KhangLongDragonCurve *)userData;
    if (!c) return (Vector3){ 0.0f, 1.25f, 0.0f };

    float sc    = (c->scale > 0.05f) ? c->scale : 1.0f;
    float yBase = c->groundY + 1.25f * sc;

    if (s <= c->sRelease) {
        float tightenSpan = 2.40f * sc;
        float ut = Clamp((s - (c->sRelease - tightenSpan)) / fmaxf(tightenSpan, 0.25f), 0.0f, 1.0f);
        float sm = ut * ut * (3.0f - 2.0f * ut);
        float R  = Lerp(KLHH_ORBIT_R_WIDE * sc, KLHH_ORBIT_R_REL * sc, sm);
        float phi = (s - c->sRelease) / fmaxf(c->orbitRadNom, 0.25f);

        float fwd = sinf(phi) * R;
        float rt  = cosf(phi) * R * c->sideSign;
        /* (1 - cos(2*phi)) has zero value AND zero slope at phi=0 -> C1 continuous! */
        float y   = yBase + c->yRelOff + c->yWave * (1.0f - cosf(2.0f * phi)) * 0.5f;

        Vector3 p = Vector3Add(c->origin, Vector3Scale(c->dir, fwd));
        p = Vector3Add(p, Vector3Scale(c->right, rt));
        p.y = y;
        return p;
    }

    float df  = s - c->sRelease;
    float rng = fmaxf(c->targetRange, 1.0f);
    float tc  = Clamp(df / rng, 0.0f, 1.0f);
    float sm  = tc * tc * (3.0f - 2.0f * tc);
    float sPi = sinf(tc * PI);
    /* sin^2(tc * PI) has zero slope at tc=0 and tc=1 -> C1 seamless flare & tight convergence */
    float env = (1.0f - sm * 0.90f) + (sPi * sPi) * c->midFlare;

    float braidAng = sm * (c->braidHalfTurns * PI) * c->sideSign;
    float cb = cosf(braidAng), sb = sinf(braidAng);
    float r0 = KLHH_ORBIT_R_REL * sc * c->sideSign;
    float y0 = c->yRelOff;

    float rt = (r0 * cb - y0 * sb) * env;
    float dy = (r0 * sb + y0 * cb) * env;

    float impactRise = 0.0f;
    if (c->impacted && s > c->impactArc - 0.25f) {
        impactRise = fmaxf(0.0f, s - (c->impactArc - 0.25f)) * 0.45f;
    }

    Vector3 p = Vector3Add(c->origin, Vector3Scale(c->dir, df));
    p = Vector3Add(p, Vector3Scale(c->right, rt));
    float gY = MapManager_GetGroundHeightAt(p.x, p.z);
    p.y = fmaxf(gY + 1.25f * sc + dy + impactRise, gY + 0.34f * sc);
    return p;
}

static Vector3 SampleCasterPalmMidpoint(const KhangLongInst *inst)
{
    const Agent *owner = Entity_GetAgent(inst->ownerAgentId);
    const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(inst->ownerAgentId);
    Vector3 basePos = (owner && owner->active) ? owner->position : inst->casterOrigin;
    float yaw = atan2f(inst->dir.x, inst->dir.z);
    if (anim) {
        Vector3 rPos = { 0 }, lPos = { 0 };
        bool okR = SkillHelper_GetBoneWorldPos(anim, basePos, yaw, "mixamorig:RightHand",
                                               (Vector3){ 0.0f, 0.06f, 0.0f }, &rPos);
        bool okL = SkillHelper_GetBoneWorldPos(anim, basePos, yaw, "mixamorig:LeftHand",
                                               (Vector3){ 0.0f, 0.06f, 0.0f }, &lPos);
        if (okR && okL) return Vector3Lerp(rPos, lPos, 0.5f);
        if (okR) return rPos;
    }
    return Vector3Add((Vector3){ basePos.x, inst->groundY + 1.22f * inst->sizeScale, basePos.z },
                      Vector3Scale(inst->dir, 0.75f * inst->sizeScale));
}

static void SyncCurvesToCaster(KhangLongInst *inst, Vector3 anchor, Vector3 dir, float targetRange)
{
    Vector3 right = { -dir.z, 0.0f, dir.x };
    float gY = MapManager_GetGroundHeightAt(anchor.x, anchor.z);
    inst->casterOrigin = anchor;
    inst->dir          = dir;
    inst->right        = right;
    inst->groundY      = gY;
    inst->targetRange  = targetRange;
    for (int d = 0; d < KLHH_DRAGON_COUNT; d++) {
        inst->dragons[d].flightSecs        = fmaxf(targetRange / (KLHH_SPEED_MPS * kSpeedMult[d]), 0.16f);
        inst->dragons[d].curve.origin      = anchor;
        inst->dragons[d].curve.dir         = dir;
        inst->dragons[d].curve.right       = right;
        inst->dragons[d].curve.groundY     = gY;
        inst->dragons[d].curve.targetRange = targetRange;
    }
}

static void ReleaseDragonInstance(KhangLongInst *inst)
{
    if (!inst) return;
    for (int d = 0; d < KLHH_DRAGON_COUNT; d++) {
        if (inst->dragons[d].modelHandle >= 0) {
            VFXModel_Kill(inst->dragons[d].modelHandle);
            inst->dragons[d].modelHandle = -1;
        }
    }
    for (int w = 0; w < 2; w++) {
        VFX_DragonQi_EndMotionWake(&inst->wakeHandles[w], true);
    }
    MotionRecipe_Stop(&inst->castRecipe);
    MotionRecipe_Stop(&inst->impactRecipe);
    inst->active = false;
}

static void AbortGltbcKhangLong(int agentId)
{
    for (int i = 0; i < MAX_KLHH_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) {
            ReleaseDragonInstance(&s_inst[i]);
        }
    }
}

static bool HasActiveGltbcKhangLong(int agentId)
{
    for (int i = 0; i < MAX_KLHH_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) return true;
    }
    return false;
}

bool IsGltbcKhangLongHuuHoiSkillCoiling(void)
{
    for (int i = 0; i < MAX_KLHH_INST; i++) {
        if (s_inst[i].active && !s_inst[i].palmBurstFired) return true;
    }
    return false;
}

int GetGltbcKhangLongHuuHoiSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles)
{
    if (!outProjectiles || maxProjectiles <= 0) return 0;
    int count = 0;
    for (int i = 0; i < MAX_KLHH_INST && count < maxProjectiles; i++) {
        if (!s_inst[i].active) continue;
        for (int d = 0; d < KLHH_DRAGON_COUNT && count < maxProjectiles; d++) {
            KhangLongDragon *dr = &s_inst[i].dragons[d];
            if (!dr->launched || dr->impacted) continue;
            Vector3 hitPos = KhangLongDragon_Evaluate(dr->headArc, &dr->curve);
            if (dr->modelHandle >= 0) {
                VFXModel_GetBoneWorldPos(dr->modelHandle, "head", &hitPos, NULL);
            }
            outProjectiles[count].position = hitPos;
            outProjectiles[count].radius   = (KLHH_HIT_RADIUS * 0.72f) * s_inst[i].sizeScale;
            outProjectiles[count].active   = true;
            count++;
        }
    }
    return count;
}

void DeactivateGltbcKhangLongHuuHoiProjectile(int index)
{
    if (index < 0) return;
    int instIdx   = index / KLHH_DRAGON_COUNT;
    int dragonIdx = index % KLHH_DRAGON_COUNT;
    if (instIdx >= MAX_KLHH_INST) return;
    KhangLongInst *inst = &s_inst[instIdx];
    if (!inst->active) return;
    KhangLongDragon *dr = &inst->dragons[dragonIdx];
    if (!dr->impacted) {
        dr->impacted        = true;
        dr->impactTime      = inst->elapsed;
        dr->curve.impacted  = true;
        dr->curve.impactArc = dr->headArc;
        inst->impactedCount++;
    }
}

void InitGltbcKhangLongHuuHoiSkill(int screenWidth, int screenHeight)
{
    (void)screenWidth;
    (void)screenHeight;
    VFX_Fire_Warmup();
    for (int i = 0; i < MAX_KLHH_INST; i++) {
        s_inst[i].active = false;
        for (int d = 0; d < KLHH_DRAGON_COUNT; d++) {
            s_inst[i].dragons[d].modelHandle = -1;
        }
    }

    (void)VFX_DragonQi_GetAsset();
    s_skillIndex    = Skill_GetIndexByName("GLTBC_KHANG_LONG_HUU_HOI");
    s_tiemLongIndex = Skill_GetIndexByName("GLTBC_TIEM_LONG_VAT_DUNG");
    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_KHANG_LONG_HUU_HOI");
    if (s_skillIndex >= 0 && def) {
        RegisterSkillManaCost(s_skillIndex, def->mana);
        RegisterSkillCooldown(s_skillIndex, def->cooldown);
        RegisterSkillCastAnimSeconds(s_skillIndex, def->castSecs);
        RegisterSkillAbort(s_skillIndex, AbortGltbcKhangLong);
        RegisterSkillLifecycleQuery(s_skillIndex, HasActiveGltbcKhangLong);
    }
}

static void TriggerSingleDragonImpact(KhangLongInst *inst, int dragonIdx, Vector3 hitPos)
{
    KhangLongDragon *dr = &inst->dragons[dragonIdx];
    if (dr->impacted) return;

    dr->impacted        = true;
    dr->impactTime      = inst->elapsed;
    dr->curve.impacted  = true;
    dr->curve.impactArc = dr->headArc;
    inst->impactedCount++;

    bool isFirst = (inst->impactedCount == 1);
    bool isFinal = (inst->impactedCount >= KLHH_DRAGON_COUNT);
    float sc = inst->sizeScale;

    if (isFirst) {
        inst->lockedImpactPos   = hitPos;
        inst->impactPointLocked = true;
    }

    if (isFinal) {
        for (int w = 0; w < 2; w++) {
            VFX_DragonQi_EndMotionWake(&inst->wakeHandles[w], false);
        }
        /* Climactic 4th dragon arrival: full DragonSlam detonation + thermal updraft */
        VFX_ComposeDragonSlam(hitPos, sc * 1.22f, true);
        MotionRecipeThermalPlumeDesc tp = MotionRecipe_ThermalPlumeDefault();
        tp.origin         = (Vector3){ hitPos.x, MapManager_GetGroundHeightAt(hitPos.x, hitPos.z), hitPos.z };
        tp.heightM        = 5.2f * sc;
        tp.baseRadiusM    = 1.55f * sc;
        tp.topRadiusM     = 2.95f * sc;
        tp.durationSec    = 1.8f;
        tp.spawnFogVolume = false;
        tp.scorchGround   = false;
        inst->impactRecipe = MotionRecipe_ThermalPlume(&tp);
    } else {
        /* Staggered 1st/2nd/3rd dragon strike: crisp golden burst + ember spray */
        VFX_VolumetricEnergyBurstConfig burst = VFX_VolumetricEnergyBurst_DefaultConfig();
        burst.position           = hitPos;
        burst.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
        burst.scale              = (0.38f + 0.06f * (float)inst->impactedCount) * sc;
        burst.duration           = 0.56f;
        burst.exposure           = 0.96f;
        burst.smokeDensity       = 0.0f;
        burst.refractionStrength = 0.72f;
        burst.maxSteps           = 22;
        VFX_ComposeVolumetricEnergyBurst(&burst);

        VFX_ComposeEmberBurst(hitPos, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_HOLY, 0.78f * sc, 0.70f);
        VFXLight_Spawn(hitPos, (Color){ 255, 214, 96, 255 }, 3.2f * sc, 0.14f, VFX_PRIORITY_HIGH_ULTIMATE); // lint: allow-color
    }

    /* Staggered combat payoff totaling 100% of Kháng Long damage:
     *   1st hit: consumes Dragon Marks once, applies burn + 0.55s stun (pinning foe for dragons 2-4!)
     *   2nd/3rd hits: rapid golden battering ticks
     *   4th hit: heavy finisher blow + full 2.5f knockback + heavy hitstop! */
    int targets[12];
    int cnt = Entity_GetNearbyTargets(hitPos, KLHH_HIT_RADIUS * sc, targets, 12);
    bool hitAny = false;
    float share = kDmgShare[dragonIdx];
    for (int k = 0; k < cnt; k++) {
        int tid = targets[k];
        if (tid == inst->ownerAgentId || !Entity_CanDamageTarget(inst->ownerAgentId, tid)) continue;
        if (!inst->consumeComputed) {
            float mult = 1.0f;
            VoHoc_OnKhangLongConsume(inst->ownerAgentId, tid, s_skillIndex, s_tiemLongIndex, &mult);
            inst->consumeMult     = mult;
            inst->consumeComputed = true;
        }
        Vector3 kb = isFinal ? Vector3Scale(inst->dir, 2.5f) : (Vector3){ 0.0f, 0.0f, 0.0f };
        Entity_ApplyDamageFrom(tid, inst->ownerAgentId, inst->damage * inst->consumeMult * share, 0.0f, kb);
        if (isFirst) {
            Entity_ApplyStatus(tid, STATUS_BURN, 11.0f / 3.0f, 3.0f, inst->ownerAgentId);
            Entity_ApplyStun(tid, 0.55f);
        }
        hitAny = true;
    }

    PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);
    if (hitAny) {
        TimeFX_Hitstop(isFinal ? 0.055f : 0.022f, isFinal ? 0.08f : 0.14f);
    }
}

void CastGltbcKhangLongHuuHoiSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params)
{
    int slot = -1;
    for (int i = 0; i < MAX_KLHH_INST; i++) {
        if (!s_inst[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        ReleaseDragonInstance(&s_inst[0]);
    }

    int asset = VFX_DragonQi_GetAsset();
    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_KHANG_LONG_HUU_HOI");
    float baseDmg = def ? def->baseDamage : 33.0f;
    float lvlMult = (params.level > 1) ? (1.0f + 0.18f * (float)(params.level - 1)) : 1.0f;

    const Agent *owner = Entity_GetAgent(agentId);
    Vector3 anchor = owner ? owner->position : startPos;
    float groundY  = MapManager_GetGroundHeightAt(anchor.x, anchor.z);
    anchor.y       = groundY;

    Vector3 dir = Vector3Subtract(target, anchor);
    dir.y = 0.0f;
    float d = Vector3Length(dir);
    dir = (d < 0.01f) ? (Vector3){ 0.0f, 0.0f, 1.0f } : Vector3Scale(dir, 1.0f / d);

    float scale       = (params.sizeScale > 0.1f) ? params.sizeScale : 1.0f;
    float targetRange = Clamp(d, KLHH_MIN_RANGE_M, KLHH_MAX_RANGE_M);

    /* Lock onto enemy near `target` so the 4 dragons stay aimed through the 1.0s kata */
    int lockedTargetId = -1;
    {
        int nearIds[8];
        int nCnt = Entity_GetNearbyTargets(target, 2.2f, nearIds, 8);
        float bestD2 = 1e9f;
        for (int k = 0; k < nCnt; k++) {
            int tid = nearIds[k];
            if (tid == agentId || !Entity_CanDamageTarget(agentId, tid)) continue;
            const Agent *ta = Entity_GetAgent(tid);
            if (!ta || !ta->active) continue;
            float d2 = Vector3DistanceSqr(ta->position, target);
            if (d2 < bestD2) { bestD2 = d2; lockedTargetId = tid; }
        }
    }

    /* Stage 1: Martial Qi-gather hand/foot kata (`standing_2h_cast_spell_01`) */
    Skill_RequestAnimExact(agentId, "standing_2h_cast_spell_01", KLHH_KATA_SECS);
    Entity_SetFacingYaw(agentId, atan2f(dir.x, dir.z));

    KhangLongInst *inst = &s_inst[slot];
    *inst = (KhangLongInst){ 0 };
    inst->active         = true;
    inst->ownerAgentId   = agentId;
    inst->lockedTargetId = lockedTargetId;
    inst->consumeMult    = 1.0f;
    inst->casterOrigin   = anchor;
    inst->dir            = dir;
    inst->right          = (Vector3){ -dir.z, 0.0f, dir.x };
    inst->groundY        = groundY;
    inst->targetRange    = targetRange;
    inst->damage         = baseDmg * lvlMult;
    inst->sizeScale      = scale;

    Color flameBody = (Color){ 242, 188, 62, 255 }; // lint: allow-color
    Color flameGlow = (Color){ 250, 190, 42, 255 }; // lint: allow-color

    float maxFlight = fmaxf(targetRange / (KLHH_SPEED_MPS * 0.99f), 0.16f);
    float totalLife = KLHH_LAUNCH_SECS + kLaunchDelay[KLHH_DRAGON_COUNT - 1] + maxFlight + KLHH_DISSOLVE_SECS + 0.30f;

    for (int k = 0; k < KLHH_DRAGON_COUNT; k++) {
        KhangLongDragon *dr = &inst->dragons[k];
        dr->modelHandle          = -1;
        dr->headArc              = 0.0f;
        dr->launchTime           = KLHH_LAUNCH_SECS + kLaunchDelay[k];
        dr->flightSecs           = fmaxf(targetRange / (KLHH_SPEED_MPS * kSpeedMult[k]), 0.16f);
        dr->curve.origin         = anchor;
        dr->curve.dir            = dir;
        dr->curve.right          = inst->right;
        dr->curve.groundY        = groundY;
        dr->curve.scale          = scale;
        dr->curve.targetRange    = targetRange;
        dr->curve.sideSign       = kSide[k];
        dr->curve.yRelOff        = kYOff[k] * scale;
        dr->curve.yWave          = kYWave[k] * scale;
        dr->curve.braidHalfTurns = kBraidHalfTurns[k];
        dr->curve.midFlare       = kMidFlare[k];
        dr->curve.orbitRadNom    = KLHH_ORBIT_R_NOM * scale;
        dr->curve.sRelease       = (2.0f * PI * kTurns[k]) * dr->curve.orbitRadNom;

        Vector3 spawnPos = KhangLongDragon_Evaluate(0.0f, &dr->curve);
        dr->prevHeadPos = spawnPos;

        if (asset >= 0) {
            VFXModelSpawnParams mp = { 0 };
            mp.position      = spawnPos;
            mp.scale         = KLHH_SMALL_SCALE * scale;
            mp.loop          = true;
            mp.lifetime      = totalLife;
            mp.fadeInTime    = 0.08f;
            mp.fadeOutTime   = KLHH_DISSOLVE_SECS;
            mp.style         = VFX_MODEL_STYLE_QI_SPIRIT;
            mp.tint          = flameBody;
            mp.glowColor     = flameGlow;
            mp.glowIntensity = 2.25f;
            mp.opacity       = 0.86f;
            dr->modelHandle = VFXModel_Spawn(asset, &mp);
            if (dr->modelHandle >= 0) {
                VFXModel_SetSpineReveal(dr->modelHandle, 0.0f, 0.14f);
                VFXModel_SetSpinePathOverride(dr->modelHandle, KLHH_SPINE_BONES,
                                              dr->headArc, KLHH_SMALL_SCALE * scale,
                                              1.55f, 0.34f, KhangLongDragon_Evaluate, &dr->curve);
            }
        }
    }

    /* Counter-rotating 3D helical MotionWake fields sweep golden embers along the staggered formation */
    float wakeDur = KLHH_LAUNCH_SECS + kLaunchDelay[KLHH_DRAGON_COUNT - 1] + maxFlight + 0.14f;
    inst->wakeHandles[0] = VFX_DragonQi_CreateMotionWake(2.0f * scale, wakeDur, 0.82f, +8.5f);
    inst->wakeHandles[1] = VFX_DragonQi_CreateMotionWake(2.0f * scale, wakeDur, 0.82f, -8.5f);
    VFX_DragonQi_UpdateMotionWake(inst->wakeHandles[0], inst->dragons[0].prevHeadPos, Vector3Scale(dir, 6.0f));
    VFX_DragonQi_UpdateMotionWake(inst->wakeHandles[1], inst->dragons[1].prevHeadPos, Vector3Scale(dir, 6.0f));

    /* Pure 3D golden ground breath ring + kickoff sparks for Qi gather initiation */
    {
        VFX_RaymarchShockwaveConfig gatherRing = VFX_RaymarchShockwave_DefaultConfig();
        gatherRing.position           = (Vector3){ anchor.x, groundY + 0.14f, anchor.z };
        gatherRing.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
        gatherRing.shape              = VFX_RAYMARCH_SHOCK_GROUND_RING;
        gatherRing.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
        gatherRing.scale              = 0.54f * scale;
        gatherRing.duration           = 0.62f;
        gatherRing.exposure           = 0.92f;
        gatherRing.smokeDensity       = 0.0f;
        gatherRing.refractionStrength = 0.65f;
        gatherRing.maxSteps           = 18;
        gatherRing.enableLight        = false;
        VFX_ComposeRaymarchShockwave(&gatherRing);
    }
    VFX_DragonQi_EmitWakeSparks((Vector3){ anchor.x, groundY + 1.15f * scale, anchor.z },
                                (Vector3){ 0.0f, 1.0f, 0.0f }, 0.95f * scale, 12);
    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
}

void UpdateGltbcKhangLongHuuHoiSkill(float dt, Vector3 enemyPos, float enemyRadius)
{
    (void)enemyPos;
    (void)enemyRadius;

    for (int i = 0; i < MAX_KLHH_INST; i++) {
        KhangLongInst *inst = &s_inst[i];
        if (!inst->active) continue;

        inst->elapsed += dt;
        float sc = inst->sizeScale;

        /* Stage 2 handoff at 0.68s: exact 0.000m seam into hip-coil & double-palm thrust */
        if (!inst->palmAnimTriggered && inst->elapsed >= KLHH_KATA_SECS) {
            inst->palmAnimTriggered = true;
            Skill_RequestAnimExact(inst->ownerAgentId, "standing_2h_magic_attack_02", KLHH_PALM_SECS);
        }

        /* Keep orbiting dragons anchored to live caster & smoothly aimed up to palm thrust */
        if (!inst->palmBurstFired) {
            const Agent *owner = Entity_GetAgent(inst->ownerAgentId);
            Vector3 anchor = (owner && owner->active) ? owner->position : inst->casterOrigin;
            Vector3 dir = inst->dir;
            float range = inst->targetRange;

            if (inst->lockedTargetId >= 0) {
                const Agent *ta = Entity_GetAgent(inst->lockedTargetId);
                if (ta && ta->active) {
                    Vector3 toT = Vector3Subtract(ta->position, anchor);
                    toT.y = 0.0f;
                    float td = Vector3Length(toT);
                    if (td > 0.25f) {
                        dir   = Vector3Scale(toT, 1.0f / td);
                        range = Clamp(td, KLHH_MIN_RANGE_M, KLHH_MAX_RANGE_M);
                    }
                }
            }
            if (owner && owner->active) {
                Entity_SetFacingYaw(inst->ownerAgentId, atan2f(dir.x, dir.z));
            }
            SyncCurvesToCaster(inst, anchor, dir, range);
        }

        /* Exact double-palm thrust release beat (1.00s): cone blast + palm burst + stance ground ring */
        if (!inst->palmBurstFired && inst->elapsed >= KLHH_LAUNCH_SECS) {
            inst->palmBurstFired = true;
            Vector3 palmPos = SampleCasterPalmMidpoint(inst);

            MotionRecipeConeBlastDesc cb = MotionRecipe_ConeBlastDefault();
            cb.origin       = palmPos;
            cb.direction    = inst->dir;
            cb.speedMps     = KLHH_SPEED_MPS;
            cb.startRadiusM = 0.90f * sc;
            cb.endRadiusM   = 3.4f * sc;
            cb.peakForceN   = 30.0f * sc;
            cb.swirlMps     = 9.5f;
            cb.durationSec  = inst->dragons[KLHH_DRAGON_COUNT - 1].flightSecs + kLaunchDelay[KLHH_DRAGON_COUNT - 1] + 0.10f;
            cb.carveFog     = true;
            inst->castRecipe = MotionRecipe_ConeBlast(&cb);

            VFX_VolumetricEnergyBurstConfig palmBurst = VFX_VolumetricEnergyBurst_DefaultConfig();
            palmBurst.position           = palmPos;
            palmBurst.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
            palmBurst.scale              = 0.30f * sc;
            palmBurst.duration           = 0.42f;
            palmBurst.exposure           = 0.94f;
            palmBurst.smokeDensity       = 0.0f;
            palmBurst.refractionStrength = 0.60f;
            palmBurst.maxSteps           = 20;
            VFX_ComposeVolumetricEnergyBurst(&palmBurst);

            VFX_RaymarchShockwaveConfig launchRing = VFX_RaymarchShockwave_DefaultConfig();
            launchRing.position           = (Vector3){ inst->casterOrigin.x, inst->groundY + 0.14f, inst->casterOrigin.z };
            launchRing.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
            launchRing.shape              = VFX_RAYMARCH_SHOCK_GROUND_RING;
            launchRing.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
            launchRing.scale              = 0.56f * sc;
            launchRing.duration           = 0.48f;
            launchRing.exposure           = 0.96f;
            launchRing.smokeDensity       = 0.0f;
            launchRing.refractionStrength = 0.72f;
            launchRing.maxSteps           = 18;
            launchRing.enableLight        = false;
            VFX_ComposeRaymarchShockwave(&launchRing);

            VFX_DragonQi_EmitWakeSparks(palmPos, inst->dir, 1.12f * sc, 16);
            PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
        }

        /* Advance each dragon independently along its own staggered phase! */
        Vector3 headPositions[KLHH_DRAGON_COUNT];
        Vector3 tailPositions[KLHH_DRAGON_COUNT];
        Vector3 headVels[KLHH_DRAGON_COUNT];
        bool allDone = true;

        for (int d = 0; d < KLHH_DRAGON_COUNT; d++) {
            KhangLongDragon *dr = &inst->dragons[d];
            float revStart = 0.0f;
            float revEnd   = Clamp(0.14f + (inst->elapsed / 0.38f) * 0.86f, 0.14f, 1.0f);
            float jawOpen  = 0.44f;

            if (!dr->launched) {
                float uG   = Clamp(inst->elapsed / fmaxf(dr->launchTime, 0.05f), 0.0f, 1.0f);
                float prog = 0.76f * uG + 0.24f * (uG * uG);
                dr->headArc = dr->curve.sRelease * prog;
                jawOpen     = Lerp(0.32f, 0.58f, uG);
                if (inst->elapsed >= dr->launchTime) {
                    dr->launched = true;
                    dr->headArc  = dr->curve.sRelease;
                    /* Crisp per-dragon peeling spark burst on staggered takeoff */
                    if (d > 0) {
                        Vector3 relPos = KhangLongDragon_Evaluate(dr->headArc, &dr->curve);
                        VFX_DragonQi_EmitWakeSparks(relPos, inst->dir, 0.82f * sc, 6);
                    }
                }
            } else if (!dr->impacted) {
                float ft    = Clamp((inst->elapsed - dr->launchTime) / fmaxf(dr->flightSecs, 0.06f), 0.0f, 1.0f);
                float accel = 0.74f * ft + 0.26f * (ft * ft);
                dr->headArc = dr->curve.sRelease + dr->curve.targetRange * accel;
                jawOpen     = 0.58f;
            } else {
                float pt  = Clamp((inst->elapsed - dr->impactTime) / KLHH_DISSOLVE_SECS, 0.0f, 1.0f);
                float inv = 1.0f - pt;
                dr->headArc = dr->curve.impactArc + 2.15f * (1.0f - inv * inv);
                revStart    = pt;
                jawOpen     = 0.74f;
                if (pt >= 1.0f && dr->modelHandle >= 0) {
                    VFXModel_Kill(dr->modelHandle);
                    dr->modelHandle = -1;
                }
            }

            if (!dr->impacted || (inst->elapsed - dr->impactTime) < KLHH_DISSOLVE_SECS) {
                allDone = false;
            }

            if (dr->modelHandle >= 0) {
                VFXModel_SetSpineReveal(dr->modelHandle, revStart, revEnd);
                VFXModel_SetSpinePathOverride(dr->modelHandle, KLHH_SPINE_BONES,
                                              dr->headArc, KLHH_SMALL_SCALE * sc,
                                              1.60f, jawOpen, KhangLongDragon_Evaluate, &dr->curve);
            }

            Vector3 hPos = KhangLongDragon_Evaluate(dr->headArc, &dr->curve);
            Vector3 tPos = KhangLongDragon_Evaluate(dr->headArc - 1.9f * sc, &dr->curve);
            if (dr->modelHandle >= 0) {
                VFXModel_GetBoneWorldPos(dr->modelHandle, "head", &hPos, NULL);
                VFXModel_GetBoneWorldPos(dr->modelHandle, "tail_06", &tPos, NULL);
            }

            headVels[d] = (dt > 1e-4f)
                ? Vector3Scale(Vector3Subtract(hPos, dr->prevHeadPos), 1.0f / dt)
                : Vector3Scale(inst->dir, KLHH_SPEED_MPS);
            dr->prevHeadPos  = hPos;
            headPositions[d] = hPos;
            tailPositions[d] = tPos;

            /* Per-dragon impact check once launched */
            if (dr->launched && !dr->impacted) {
                bool reachedEnd = (inst->elapsed - dr->launchTime) >= dr->flightSecs;
                bool hitTarget  = false;
                if (inst->impactPointLocked) {
                    /* Trailing dragons converge cleanly onto the locked impact zone */
                    float distToImpact = Vector3Distance(hPos, inst->lockedImpactPos);
                    if (distToImpact <= 0.85f * sc) hitTarget = true;
                } else {
                    int nearIds[8];
                    int nearCnt = Entity_GetNearbyTargets(hPos, KLHH_HIT_RADIUS * sc, nearIds, 8);
                    for (int k = 0; k < nearCnt; k++) {
                        if (nearIds[k] != inst->ownerAgentId && Entity_CanDamageTarget(inst->ownerAgentId, nearIds[k])) {
                            hitTarget = true;
                            break;
                        }
                    }
                }
                if (hitTarget || reachedEnd) {
                    Vector3 burstPos = inst->impactPointLocked ? inst->lockedImpactPos : hPos;
                    TriggerSingleDragonImpact(inst, d, burstPos);
                }
            }
        }

        /* Keep counter-rotating MotionWakes tracking whichever CCW / CW dragons are still in flight */
        if (inst->impactedCount < KLHH_DRAGON_COUNT) {
            int ccwIdx = !inst->dragons[0].impacted ? 0 : 2;
            int cwIdx  = !inst->dragons[1].impacted ? 1 : 3;
            if (!inst->dragons[ccwIdx].impacted) {
                VFX_DragonQi_UpdateMotionWake(inst->wakeHandles[0], headPositions[ccwIdx], headVels[ccwIdx]);
            }
            if (!inst->dragons[cwIdx].impacted) {
                VFX_DragonQi_UpdateMotionWake(inst->wakeHandles[1], headPositions[cwIdx], headVels[cwIdx]);
            }

            inst->sparkTimer += dt;
            if (inst->sparkTimer >= KLHH_SPARK_PERIOD) {
                inst->sparkTimer = 0.0f;
                int basePair = (((int)(inst->elapsed / KLHH_SPARK_PERIOD)) & 1) * 2;
                for (int p = 0; p < 2; p++) {
                    int idx = basePair + p;
                    if (inst->dragons[idx].impacted) continue;
                    Vector3 midPos = Vector3Lerp(headPositions[idx], tailPositions[idx], 0.50f);
                    VFX_DragonQi_EmitWakeSparks(midPos, headVels[idx], 0.72f * sc, 2);
                    VFX_DragonQi_EmitWakeSparks(tailPositions[idx], headVels[idx], 0.68f * sc, 2);
                }
                Color auraLight = (Color){ 255, 212, 92, 255 }; // lint: allow-color
                if (!inst->palmBurstFired) {
                    Vector3 handsPos = SampleCasterPalmMidpoint(inst);
                    float uG = Clamp(inst->elapsed / KLHH_LAUNCH_SECS, 0.0f, 1.0f);
                    VFXLight_Spawn(handsPos, auraLight, (1.8f + 1.4f * uG) * sc, 0.09f, VFX_PRIORITY_LOW);
                } else {
                    int leadIdx = !inst->dragons[0].impacted ? 0 : (!inst->dragons[1].impacted ? 1 : (!inst->dragons[2].impacted ? 2 : 3));
                    VFXLight_Spawn(headPositions[leadIdx], auraLight, 2.9f * sc, 0.10f, VFX_PRIORITY_LOW);
                }
            }
        }

        if (allDone) {
            ReleaseDragonInstance(inst);
        }
    }
}

void DrawGltbcKhangLongHuuHoiSkill(void) { }

void UnloadGltbcKhangLongHuuHoiSkill(void)
{
    for (int i = 0; i < MAX_KLHH_INST; i++) ReleaseDragonInstance(&s_inst[i]);
}
