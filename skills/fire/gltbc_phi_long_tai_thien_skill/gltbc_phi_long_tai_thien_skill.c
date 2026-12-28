#include "skills/fire/gltbc_phi_long_tai_thien_skill/gltbc_phi_long_tai_thien_skill.h"
#include "skills/skill_boilerplate.h"
#include "skills/skill_helper.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "core/composition/visual_composer.h"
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

/* Phi Long Tại Thiên — High-Altitude Leap -> Overhead Dragon Grasp -> Heavy Ground Slam.
 * Driven 1:1 against `sword_run_jump_slam` (dur=3.35s in humanoid_anims.glb) via
 * Skill_RequestAnimExact(..., PLTT_ANIM_SECS) so clip normalized time u == elapsed / PLTT_ANIM_SECS:
 *   u=0.00..0.22 (0.00..0.27s): launch crouch coil; dragon erupts skyward behind caster (u>=0.12)
 *   u=0.22       (0.27s):       explosive takeoff (ground ring + sparks + takeoff rock chips)
 *   u=0.22..0.40 (0.27..0.50s): soaring aerial leap (+2.45m extraY -> ~5.15m hands) to seize dragon overhead
 *   u=0.39       (0.48s):       overhead dragon grasp at zenith (hands lock onto dragon neck + clasp burst)
 *   u=0.40..0.55 (0.50..0.68s): heavy cubic drag-slam plunge; hands & dragon dive coupled straight down
 *   u=0.55       (0.68s):       colossal impact -> radial molten cracks + flying small rocks + ground fire!
 *   u=0.55..0.78 (0.68..0.97s): crouched slam hold as dragon tail plunges into crater; pose releases at 0.78
 *   0.68..2.68s  (2.00s):       shattered crater continues blazing with surface-clinging ground flames
 */
#define MAX_PLTT_INST          3
#define PLTT_SPINE_BONES       24
#define PLTT_BASE_SCALE        0.44f
#define PLTT_ANIM_SECS         1.80f
#define PLTT_IGNITE_U          0.12f
#define PLTT_TAKEOFF_U         0.22f
#define PLTT_APEX_U            0.40f
#define PLTT_GRASP_U           0.38f
#define PLTT_IMPACT_U          0.55f
#define PLTT_RELEASE_POSE_U    0.78f
#define PLTT_DRAGON_DISSOLVE   0.46f
#define PLTT_GROUND_FIRE_SECS  2.00f
#define PLTT_LEAP_EXTRA_Y      2.45f
#define PLTT_HIT_RADIUS        2.85f
#define PLTT_SPARK_PERIOD      0.028f
#define PLTT_ARC_SAMPLES       48
#define PLTT_ARC_U_MIN        -1.25f
#define PLTT_ARC_U_MAX         2.35f

typedef struct {
    Vector3 apexPos;
    Vector3 dir;
    Vector3 right;
    float   fwdSpan;
    float   dropH;
    float   latAmp;
    float   waveSign;
    float   uSamples[PLTT_ARC_SAMPLES + 1];
    float   sSamples[PLTT_ARC_SAMPLES + 1]; /* shifted so s == 0 at u == 0 (overhead grasp apex) */
    float   sImpact;                        /* arc distance from apex (u=0) to impactPoint (u=1) */
} PhiLongDragCurve;

typedef struct {
    bool              active;
    bool              dragonSpawned;
    bool              tookOff;
    bool              grasped;
    bool              impacted;
    bool              poseActive;
    bool              poseReleased;
    int               ownerAgentId;
    int               modelHandle;
    int               crackHandle;
    int               fireHandle;
    MotionFieldHandle wakeHandle;
    PhiLongDragCurve  dragCurve;
    Vector3           anchor;
    Vector3           landPos;
    Vector3           impactPoint;
    Vector3           dir;
    Vector3           right;
    Vector3           prevHeadPos;
    float             yaw;
    float             headArc;
    float             elapsed;
    float             impactElapsed;
    float             sparkTimer;
    float             damage;
    float             sizeScale;
} PhiLongInst;

static PhiLongInst s_inst[MAX_PLTT_INST];
static int         s_skillIndex = -1;

SKILL_EMPTY_PROJECTILE_API(GltbcPhiLongTaiThien)

static Vector3 PhiLongDrag_EvalParam(float u, const PhiLongDragCurve *c)
{
    Vector3 p = Vector3Add(c->apexPos, Vector3Scale(c->dir, c->fwdSpan * u));
    p.y = c->apexPos.y - c->dropH * u * u;
    /* Smooth serpentine flare between takeoff/apex and apex/impact; exactly 0 at u=0 (hands) & u=1 (impact) */
    float latEnv = (fabsf(u) < 1.0f) ? sinf(u * PI) : 0.0f;
    p = Vector3Add(p, Vector3Scale(c->right, latEnv * c->latAmp * c->waveSign));
    return p;
}

static void PhiLongDrag_BuildTable(PhiLongDragCurve *c)
{
    float rawS[PLTT_ARC_SAMPLES + 1];
    rawS[0] = 0.0f;
    for (int i = 0; i <= PLTT_ARC_SAMPLES; i++) {
        c->uSamples[i] = PLTT_ARC_U_MIN +
            (PLTT_ARC_U_MAX - PLTT_ARC_U_MIN) * ((float)i / (float)PLTT_ARC_SAMPLES);
    }
    for (int i = 1; i <= PLTT_ARC_SAMPLES; i++) {
        Vector3 a = PhiLongDrag_EvalParam(c->uSamples[i - 1], c);
        Vector3 b = PhiLongDrag_EvalParam(c->uSamples[i], c);
        rawS[i] = rawS[i - 1] + Vector3Distance(a, b);
    }

    /* Interpolate raw arc length at u = 0 (apex) and u = 1 (impact) */
    float t0 = (0.0f - PLTT_ARC_U_MIN) / (PLTT_ARC_U_MAX - PLTT_ARC_U_MIN) * (float)PLTT_ARC_SAMPLES;
    int i0 = (int)Clamp(floorf(t0), 0.0f, (float)(PLTT_ARC_SAMPLES - 1));
    float s0 = Lerp(rawS[i0], rawS[i0 + 1], t0 - (float)i0);

    float t1 = (1.0f - PLTT_ARC_U_MIN) / (PLTT_ARC_U_MAX - PLTT_ARC_U_MIN) * (float)PLTT_ARC_SAMPLES;
    int i1 = (int)Clamp(floorf(t1), 0.0f, (float)(PLTT_ARC_SAMPLES - 1));
    float s1 = Lerp(rawS[i1], rawS[i1 + 1], t1 - (float)i1);

    for (int i = 0; i <= PLTT_ARC_SAMPLES; i++) {
        c->sSamples[i] = rawS[i] - s0;
    }
    c->sImpact = fmaxf(s1 - s0, 0.5f);
}

static float PhiLongDrag_ArcAtParam(const PhiLongDragCurve *c, float u)
{
    float uc = Clamp(u, PLTT_ARC_U_MIN, PLTT_ARC_U_MAX);
    float tf = (uc - PLTT_ARC_U_MIN) / (PLTT_ARC_U_MAX - PLTT_ARC_U_MIN) * (float)PLTT_ARC_SAMPLES;
    int idx = (int)Clamp(floorf(tf), 0.0f, (float)(PLTT_ARC_SAMPLES - 1));
    return Lerp(c->sSamples[idx], c->sSamples[idx + 1], tf - (float)idx);
}

static Vector3 PhiLongDrag_Evaluate(float s, void *userData)
{
    const PhiLongDragCurve *c = (const PhiLongDragCurve *)userData;
    if (!c) return (Vector3){ 0.0f, 1.5f, 0.0f };

    if (s <= c->sSamples[0]) {
        /* Smooth linear tangent extrapolation behind takeoff */
        Vector3 p0 = PhiLongDrag_EvalParam(c->uSamples[0], c);
        Vector3 p1 = PhiLongDrag_EvalParam(c->uSamples[1], c);
        Vector3 tan = Vector3Normalize(Vector3Subtract(p1, p0));
        return Vector3Add(p0, Vector3Scale(tan, s - c->sSamples[0]));
    }
    if (s >= c->sSamples[PLTT_ARC_SAMPLES]) {
        /* Smooth linear plunge continuation straight underground past crater */
        Vector3 pN = PhiLongDrag_EvalParam(c->uSamples[PLTT_ARC_SAMPLES], c);
        Vector3 pP = PhiLongDrag_EvalParam(c->uSamples[PLTT_ARC_SAMPLES - 1], c);
        Vector3 tan = Vector3Normalize(Vector3Subtract(pN, pP));
        return Vector3Add(pN, Vector3Scale(tan, s - c->sSamples[PLTT_ARC_SAMPLES]));
    }

    int lo = 0;
    int hi = PLTT_ARC_SAMPLES;
    while (hi - lo > 1) {
        int mid = (lo + hi) >> 1;
        if (c->sSamples[mid] <= s) lo = mid;
        else hi = mid;
    }
    float span = fmaxf(c->sSamples[hi] - c->sSamples[lo], 1e-5f);
    float f = (s - c->sSamples[lo]) / span;
    float u = Lerp(c->uSamples[lo], c->uSamples[hi], f);
    return PhiLongDrag_EvalParam(u, c);
}

static Vector3 SampleCasterHandMidpoint(const PhiLongInst *inst, Vector3 charPos, float pitchRad)
{
    const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(inst->ownerAgentId);
    if (anim) {
        Vector3 rPos = { 0 }, lPos = { 0 };
        bool okR = SkillHelper_GetBoneWorldPosTilted(anim, charPos, inst->yaw, pitchRad, 0.0f, 0.90f,
                                                     "mixamorig:RightHand", (Vector3){ 0.0f, 0.06f, 0.0f }, &rPos);
        bool okL = SkillHelper_GetBoneWorldPosTilted(anim, charPos, inst->yaw, pitchRad, 0.0f, 0.90f,
                                                     "mixamorig:LeftHand", (Vector3){ 0.0f, 0.06f, 0.0f }, &lPos);
        if (okR && okL) return Vector3Lerp(rPos, lPos, 0.5f);
        if (okR) return rPos;
    }
    return (Vector3){ charPos.x, charPos.y + 2.55f * inst->sizeScale, charPos.z };
}

static void ClearPhiLongPose(PhiLongInst *inst, bool snapToGround)
{
    if (!inst) return;
    if (inst->poseActive) {
        Skill_ClearAgentPoseOverride(inst->ownerAgentId);
        inst->poseActive = false;
        if (snapToGround) {
            const Agent *owner = Entity_GetAgent(inst->ownerAgentId);
            if (owner && owner->active) {
                Vector3 gPos = owner->position;
                gPos.y = MapManager_GetGroundHeightAt(gPos.x, gPos.z);
                Entity_SetPosition(inst->ownerAgentId, gPos);
            }
        }
    }
    inst->poseReleased = true;
}

static void ReleasePhiLong(PhiLongInst *inst, bool hardCleanup)
{
    if (!inst) return;
    ClearPhiLongPose(inst, hardCleanup);
    if (inst->modelHandle >= 0) { VFXModel_Kill(inst->modelHandle); inst->modelHandle = -1; }
    if (inst->fireHandle > 0)   { VFX_KillFire(inst->fireHandle); inst->fireHandle = 0; }
    if (hardCleanup && inst->crackHandle >= 0) {
        VFX_KillEarthCrack(inst->crackHandle);
        inst->crackHandle = -1;
    }
    VFX_DragonQi_EndMotionWake(&inst->wakeHandle, true);
    inst->active = false;
}

static void AbortPhiLong(int agentId)
{
    for (int i = 0; i < MAX_PLTT_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) {
            ReleasePhiLong(&s_inst[i], true);
        }
    }
}

static bool HasActivePhiLong(int agentId)
{
    for (int i = 0; i < MAX_PLTT_INST; i++) {
        /* Report active only during the jump-slam action, not during lingering ground fire */
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId && !s_inst[i].poseReleased) {
            return true;
        }
    }
    return false;
}

static void SpawnSkyDragon(PhiLongInst *inst)
{
    if (inst->dragonSpawned) return;
    inst->dragonSpawned = true;
    inst->headArc = PhiLongDrag_ArcAtParam(&inst->dragCurve, -0.88f);

    Color flameBody = (Color){ 242, 188, 62, 255 }; // lint: allow-color
    Color flameGlow = (Color){ 250, 190, 42, 255 }; // lint: allow-color

    int asset = VFX_DragonQi_GetAsset();
    if (asset >= 0) {
        VFXModelSpawnParams mp = { 0 };
        mp.position      = PhiLongDrag_Evaluate(inst->headArc, &inst->dragCurve);
        mp.scale         = PLTT_BASE_SCALE * inst->sizeScale;
        mp.loop          = true;
        mp.lifetime      = (PLTT_ANIM_SECS * PLTT_IMPACT_U - inst->elapsed) + PLTT_DRAGON_DISSOLVE + 0.16f;
        mp.fadeInTime    = 0.06f;
        mp.fadeOutTime   = PLTT_DRAGON_DISSOLVE * 0.78f;
        mp.style         = VFX_MODEL_STYLE_QI_SPIRIT;
        mp.tint          = flameBody;
        mp.glowColor     = flameGlow;
        mp.glowIntensity = 2.25f;
        mp.opacity       = 0.84f;
        inst->modelHandle = VFXModel_Spawn(asset, &mp);
        if (inst->modelHandle >= 0) {
            VFXModel_SetSpineReveal(inst->modelHandle, 0.0f, 0.18f);
            VFXModel_SetSpinePathOverride(inst->modelHandle, PLTT_SPINE_BONES,
                                          inst->headArc, PLTT_BASE_SCALE * inst->sizeScale,
                                          1.65f, 0.42f, PhiLongDrag_Evaluate, &inst->dragCurve);
        }
    }

    inst->prevHeadPos = PhiLongDrag_Evaluate(inst->headArc, &inst->dragCurve);
    inst->wakeHandle  = VFX_DragonQi_CreateMotionWake(2.5f * inst->sizeScale, 0.95f,
                                                      0.98f, 10.0f * inst->dragCurve.waveSign);
    VFX_DragonQi_UpdateMotionWake(inst->wakeHandle, inst->prevHeadPos,
                                  (Vector3){ inst->dir.x * 6.0f, 9.0f, inst->dir.z * 6.0f });
}

static void TriggerPhiLongGroundImpact(PhiLongInst *inst)
{
    inst->impacted      = true;
    inst->impactElapsed = 0.0f;
    VFX_DragonQi_EndMotionWake(&inst->wakeHandle, false);

    float sc = inst->sizeScale;
    Vector3 groundPt = inst->impactPoint;
    groundPt.y = MapManager_GetGroundHeightAt(groundPt.x, groundPt.z);
    Vector3 slamPos = { groundPt.x, groundPt.y + 0.24f, groundPt.z };

    /* 1. Volumetric Dragon Slam (golden energy burst + DOUBLE_PULSE shockwave + SPHERE_DOME + embers) */
    VFX_ComposeDragonSlam(slamPos, sc * 1.25f, true);

    /* 2. Ground Shatter: radial molten basalt cracks with Imperial Molten Gold glowing veins */
    {
        VFX_EarthCrackConfig cr = VFX_EarthCrack_DefaultConfig();
        VFX_EarthCrack_ApplyPreset(&cr, VFX_EARTH_CRACK_PRESET_RADIAL_BURST);
        VFX_EarthCrack_ApplyStyle(&cr, VFX_EARTH_CRACK_STYLE_MOLTEN_BASALT);
        cr.glowColor         = (Color){ 255, 162, 38, 255 };  // lint: allow-color
        cr.leadFrontColor    = (Color){ 255, 224, 124, 255 }; // lint: allow-color
        cr.veinGlowIntensity = 3.25f;
        cr.radialBranchCount = 8;
        cr.subBranchDensity  = 4;
        cr.mainWidth         = 0.34f * sc;
        cr.branchWidth       = 0.14f * sc;
        cr.depth             = 0.22f * sc;
        cr.spreadDuration    = 0.16f;
        cr.holdDuration      = 2.35f;
        cr.fadeDuration      = 0.85f;
        cr.emitDebris        = true;
        cr.emitDust          = false;
        cr.emitDecal         = false;
        cr.windShockwave     = true;
        cr.cameraTrauma      = false;
        cr.seed              = (int)GetRandomValue(1, 9999);
        inst->crackHandle    = VFX_ComposeEarthCrackRadial(groundPt, 3.30f * sc, &cr);
    }

    /* 3. Flying Small Rocks: central crater clod blast + 8-spoke radial pebble/stone spray */
    VFX_ComposeDebrisShards((Vector3){ groundPt.x, groundPt.y + 0.16f, groundPt.z },
                            (Vector3){ 0.0f, 5.4f * sc, 0.0f },
                            VC_MAT_EARTH, 0.13f * sc, 16);
    for (int k = 0; k < 8; k++) {
        float ang = ((float)k / 8.0f) * 2.0f * PI + 0.22f;
        float ca = cosf(ang), sa = sinf(ang);
        Vector3 rimPos = { groundPt.x + ca * 0.55f * sc, groundPt.y + 0.12f, groundPt.z + sa * 0.55f * sc };
        Vector3 stoneVel = { ca * 4.4f * sc, (4.0f + 1.4f * (float)(k % 2)) * sc, sa * 4.4f * sc };
        float chipSize = ((k % 2 == 0) ? 0.088f : 0.064f) * sc;
        VFX_ComposeDebrisShards(rimPos, stoneVel, VC_MAT_EARTH, chipSize, 4);
    }

    /* 4. Burning Ground Ignition: immediate surface-clinging flame eruption across the crater */
    {
        VFX_FireConfig burstFire = VFX_Fire_DefaultConfig();
        VFX_Fire_ApplyPreset(&burstFire, VFX_FIRE_PRESET_GROUND_FIRE);
        burstFire.preset         = VFX_FIRE_PRESET_CUSTOM; /* Keep custom overrides intact */
        burstFire.emissionMode   = VFX_FIRE_EMIT_BURST;
        burstFire.emitterShape   = VFX_FIRE_EMITTER_CIRCLE;
        burstFire.attachment     = VFX_FIRE_ATTACH_SURFACE_CLING;
        burstFire.mode           = VFX_FIRE_MODE_SHADER_TONGUE;
        burstFire.sourceRadius   = 2.35f * sc;
        burstFire.particleCount  = 88;
        burstFire.particleRadius = 0.28f * sc;
        burstFire.lifetime       = 0.95f;
        burstFire.riseMultiplier = 1.45f;
        burstFire.intensity      = 1.65f;
        burstFire.coreHeat       = 1.75f;
        burstFire.emissiveBoost  = 1.95f;
        burstFire.emitSparks     = true;
        burstFire.emitSmoke      = false;
        burstFire.dynamicLight   = false;
        inst->fireHandle = VFX_ComposeFireEx(groundPt, &burstFire);
    }

    /* 5. Combat Damage, Burn, Launch & Dragon Marks */
    int targets[16];
    int cnt = Entity_GetNearbyTargets(slamPos, PLTT_HIT_RADIUS * sc, targets, 16);
    bool hitAny = false;
    for (int k = 0; k < cnt; k++) {
        int tid = targets[k];
        if (tid == inst->ownerAgentId || !Entity_CanDamageTarget(inst->ownerAgentId, tid)) continue;
        Entity_ApplyDamageFrom(tid, inst->ownerAgentId, inst->damage, 0.0f, (Vector3){ 0.0f, 0.0f, 0.0f });
        Entity_ApplyStatus(tid, STATUS_BURN, 18.0f / 3.0f, 3.0f, inst->ownerAgentId);
        /* 0.70s airtime launch */
        Entity_ApplyLaunch(tid, 3.45f, (Vector3){ 0.0f, 0.0f, 0.0f });
        VoHoc_ApplyDragonMark(inst->ownerAgentId, tid, 2);
        hitAny = true;
    }

    PlayImpactSound(EFFECT_PRESET_EARTH_CRACK);
    PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);
    TimeFX_Hitstop(hitAny ? 0.065f : 0.038f, 0.06f);
}

void InitGltbcPhiLongTaiThienSkill(int screenWidth, int screenHeight)
{
    (void)screenWidth;
    (void)screenHeight;
    VFX_Fire_Warmup();
    for (int i = 0; i < MAX_PLTT_INST; i++) {
        s_inst[i].active      = false;
        s_inst[i].modelHandle = -1;
        s_inst[i].crackHandle = -1;
        s_inst[i].fireHandle  = 0;
    }
    (void)VFX_DragonQi_GetAsset();

    s_skillIndex = Skill_GetIndexByName("GLTBC_PHI_LONG_TAI_THIEN");
    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_PHI_LONG_TAI_THIEN");
    if (s_skillIndex >= 0 && def) {
        RegisterSkillManaCost(s_skillIndex, def->mana);
        RegisterSkillCooldown(s_skillIndex, def->cooldown);
        RegisterSkillCastAnimSeconds(s_skillIndex, def->castSecs);
        RegisterSkillAbort(s_skillIndex, AbortPhiLong);
        RegisterSkillLifecycleQuery(s_skillIndex, HasActivePhiLong);
    }
}

void CastGltbcPhiLongTaiThienSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params)
{
    int slot = -1;
    for (int i = 0; i < MAX_PLTT_INST; i++) {
        if (!s_inst[i].active) { slot = i; break; }
    }
    if (slot < 0) { slot = 0; ReleasePhiLong(&s_inst[0], true); }

    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_PHI_LONG_TAI_THIEN");
    float baseDmg = def ? def->baseDamage : 24.0f;
    float lvlMult = (params.level > 1) ? (1.0f + 0.18f * (float)(params.level - 1)) : 1.0f;
    float scale   = (params.sizeScale > 0.1f) ? params.sizeScale : 1.0f;

    const Agent *owner = Entity_GetAgent(agentId);
    Vector3 anchor = owner ? owner->position : startPos;
    anchor.y = MapManager_GetGroundHeightAt(anchor.x, anchor.z);

    Vector3 dir = Vector3Subtract(target, anchor);
    dir.y = 0.0f;
    float d = Vector3Length(dir);
    dir = (d < 0.01f) ? (Vector3){ 0.0f, 0.0f, 1.0f } : Vector3Scale(dir, 1.0f / d);

    float clampedDist = Clamp(d, 2.5f, 8.5f);
    Vector3 impactPt  = Vector3Add(anchor, Vector3Scale(dir, clampedDist));
    impactPt.y        = MapManager_GetGroundHeightAt(impactPt.x, impactPt.z);

    /* Caster's feet land 0.72m behind impactPoint so both slamming palms (local Z=+0.70m) hit dead-center */
    float landDist  = fmaxf(clampedDist - 0.72f * scale, 0.65f);
    Vector3 landPos = Vector3Add(anchor, Vector3Scale(dir, landDist));
    landPos.y       = MapManager_GetGroundHeightAt(landPos.x, landPos.z);

    /* Exact-timed high jump + heavy two-handed overhead ground slam */
    Skill_RequestAnimExact(agentId, "sword_run_jump_slam", PLTT_ANIM_SECS);
    float yaw = atan2f(dir.x, dir.z);
    Entity_SetFacingYaw(agentId, yaw);

    PhiLongInst *inst = &s_inst[slot];
    *inst = (PhiLongInst){ 0 };
    inst->active       = true;
    inst->ownerAgentId = agentId;
    inst->modelHandle  = -1;
    inst->crackHandle  = -1;
    inst->fireHandle   = 0;
    inst->anchor       = anchor;
    inst->landPos      = landPos;
    inst->impactPoint  = impactPt;
    inst->dir          = dir;
    inst->right        = (Vector3){ -dir.z, 0.0f, dir.x };
    inst->yaw          = yaw;
    inst->damage       = baseDmg * lvlMult;
    inst->sizeScale    = scale;

    /* Build coupled overhead whip-arch curve:
     * u=0 (apexPos) sits directly at the caster's raised overhead hands (~5.15m high at u_anim=0.40);
     * u=1 hits exact impactPoint on the ground at u_anim=0.55. */
    Vector3 apexXZ   = Vector3Lerp(anchor, landPos, 0.62f);
    float apexBaseY  = Lerp(anchor.y, landPos.y, 0.62f);
    Vector3 apexPos  = Vector3Add(apexXZ, Vector3Scale(dir, -0.35f * scale));
    apexPos.y        = apexBaseY + (PLTT_LEAP_EXTRA_Y + 2.68f) * scale;

    inst->dragCurve.apexPos  = apexPos;
    inst->dragCurve.dir      = dir;
    inst->dragCurve.right    = inst->right;
    inst->dragCurve.fwdSpan  = Vector3DotProduct(Vector3Subtract(impactPt, apexPos), dir);
    inst->dragCurve.dropH    = fmaxf(apexPos.y - (impactPt.y + 0.06f), 1.5f);
    inst->dragCurve.latAmp   = 0.34f * scale;
    inst->dragCurve.waveSign = (GetRandomValue(0, 1) == 0) ? 1.0f : -1.0f;
    PhiLongDrag_BuildTable(&inst->dragCurve);

    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
}

void UpdateGltbcPhiLongTaiThienSkill(float dt, Vector3 enemyPos, float enemyRadius)
{
    (void)enemyPos;
    (void)enemyRadius;

    for (int i = 0; i < MAX_PLTT_INST; i++) {
        PhiLongInst *inst = &s_inst[i];
        if (!inst->active) continue;

        inst->elapsed += dt;
        float u = Clamp(inst->elapsed / PLTT_ANIM_SECS, 0.0f, 1.0f);
        float sc = inst->sizeScale;

        /* 1. Drive high-altitude leap + heavy overhead slam body trajectory */
        const Agent *owner = Entity_GetAgent(inst->ownerAgentId);
        Vector3 charPos = owner ? owner->position : inst->anchor;
        float curPitch = 0.0f;

        if (!inst->poseReleased) {
            if (!owner || !owner->active) {
                ClearPhiLongPose(inst, false);
            } else if (u < PLTT_RELEASE_POSE_U) {
                float extraY = 0.0f;
                float horizT = 0.0f;

                if (u <= PLTT_TAKEOFF_U) {
                    extraY   = 0.0f;
                    horizT   = 0.0f;
                    curPitch = 0.0f;
                } else if (u <= PLTT_APEX_U) {
                    float a = Clamp((u - PLTT_TAKEOFF_U) / (PLTT_APEX_U - PLTT_TAKEOFF_U), 0.0f, 1.0f);
                    float sm = a * a * (3.0f - 2.0f * a);
                    extraY   = PLTT_LEAP_EXTRA_Y * sc * (1.0f - powf(fmaxf(1.0f - a, 0.0f), 2.15f));
                    horizT   = 0.62f * sm;
                    curPitch = -0.15f * sinf(a * PI * 0.5f);
                } else if (u <= PLTT_IMPACT_U) {
                    float p = Clamp((u - PLTT_APEX_U) / (PLTT_IMPACT_U - PLTT_APEX_U), 0.0f, 1.0f);
                    /* Heavy cubic drop: brief zenith hang-time -> violent meteor slam down */
                    float dropEase = 0.14f * p + 0.86f * p * p * p;
                    extraY   = PLTT_LEAP_EXTRA_Y * sc * (1.0f - dropEase);
                    horizT   = 0.62f + 0.38f * dropEase;
                    curPitch = Lerp(-0.15f, 0.28f, dropEase);
                } else {
                    float r = Clamp((u - PLTT_IMPACT_U) / (PLTT_RELEASE_POSE_U - PLTT_IMPACT_U), 0.0f, 1.0f);
                    float sm = r * r * (3.0f - 2.0f * r);
                    extraY   = 0.0f;
                    horizT   = 1.0f;
                    curPitch = 0.28f * (1.0f - sm);
                }

                float baseY = Lerp(inst->anchor.y, inst->landPos.y, horizT);
                charPos = (Vector3){
                    Lerp(inst->anchor.x, inst->landPos.x, horizT),
                    baseY + extraY,
                    Lerp(inst->anchor.z, inst->landPos.z, horizT)
                };

                SkillAgentPoseOverride pose = {
                    .active       = true,
                    .overridePos  = true,
                    .position     = charPos,
                    .yawRadians   = inst->yaw,
                    .pitchRadians = curPitch,
                    .rollRadians  = 0.0f,
                    .pivotY       = 0.90f,
                };
                Skill_SetAgentPoseOverride(inst->ownerAgentId, &pose);
                Entity_SetPosition(inst->ownerAgentId, charPos);
                Entity_SetFacingYaw(inst->ownerAgentId, inst->yaw);
                inst->poseActive = true;
            } else {
                ClearPhiLongPose(inst, true);
            }
        }

        /* 2. Takeoff burst at exact boot liftoff frame (u=0.22) */
        if (!inst->tookOff && u >= PLTT_TAKEOFF_U) {
            inst->tookOff = true;
            Vector3 footPos = { inst->anchor.x, inst->anchor.y + 0.14f, inst->anchor.z };
            VFX_RaymarchShockwaveConfig takeoff = VFX_RaymarchShockwave_DefaultConfig();
            takeoff.position           = footPos;
            takeoff.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
            takeoff.shape              = VFX_RAYMARCH_SHOCK_GROUND_RING;
            takeoff.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
            takeoff.scale              = 0.50f * sc;
            takeoff.duration           = 0.46f;
            takeoff.exposure           = 0.94f;
            takeoff.smokeDensity       = 0.0f;
            takeoff.refractionStrength = 0.65f;
            takeoff.maxSteps           = 18;
            takeoff.enableLight        = false;
            VFX_ComposeRaymarchShockwave(&takeoff);
            VFX_ComposeEmberBurst(footPos, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_HOLY, 0.55f * sc, 0.45f);
            VFX_ComposeDebrisShards(footPos, (Vector3){ -inst->dir.x * 1.8f, 2.8f, -inst->dir.z * 1.8f },
                                    VC_MAT_EARTH, 0.055f * sc, 6);
        }

        /* 3. Ignite sky dragon arching up behind leaping caster into overhead hands */
        if (!inst->dragonSpawned && u >= PLTT_IGNITE_U) {
            SpawnSkyDragon(inst);
        }

        if (inst->dragonSpawned && inst->modelHandle >= 0) {
            float revStart = 0.0f;
            float revEnd   = Clamp(0.18f + ((u - PLTT_IGNITE_U) / (PLTT_APEX_U - PLTT_IGNITE_U)) * 0.82f,
                                   0.18f, 1.0f);
            float jawOpen  = 0.44f;

            if (!inst->impacted) {
                if (u <= PLTT_APEX_U) {
                    /* Dragon rockets up from behind caster and arrives right in raised overhead hands */
                    float a = Clamp((u - PLTT_IGNITE_U) / (PLTT_APEX_U - PLTT_IGNITE_U), 0.0f, 1.0f);
                    float sm = a * a * (3.0f - 2.0f * a);
                    float uParam = -0.88f * (1.0f - sm);
                    inst->headArc = PhiLongDrag_ArcAtParam(&inst->dragCurve, uParam);
                    jawOpen = Lerp(0.42f, 0.68f, sm);
                } else {
                    /* Coupled downward drag-slam: roaring dragon head leads right ahead of slamming palms */
                    float p = Clamp((u - PLTT_APEX_U) / (PLTT_IMPACT_U - PLTT_APEX_U), 0.0f, 1.0f);
                    float dragEase = 0.18f * p + 0.82f * powf(p, 2.15f);
                    inst->headArc = inst->dragCurve.sImpact * dragEase;
                    jawOpen = 0.72f;
                }
            } else {
                /* Post-impact: drive dragon body & tail violently down into the shattering crater */
                float pt = Clamp(inst->impactElapsed / PLTT_DRAGON_DISSOLVE, 0.0f, 1.0f);
                float plungeSpeed = fmaxf(inst->dragCurve.sImpact / 0.20f, 18.0f);
                inst->headArc = inst->dragCurve.sImpact + plungeSpeed * inst->impactElapsed;
                revStart = Clamp(pt * 1.15f, 0.0f, 1.0f);
                jawOpen  = 0.76f;
            }

            VFXModel_SetSpineReveal(inst->modelHandle, revStart, revEnd);
            VFXModel_SetSpinePathOverride(inst->modelHandle, PLTT_SPINE_BONES,
                                          inst->headArc, PLTT_BASE_SCALE * sc,
                                          1.65f, jawOpen,
                                          PhiLongDrag_Evaluate, &inst->dragCurve);

            Vector3 headPos = PhiLongDrag_Evaluate(inst->headArc, &inst->dragCurve);
            Vector3 tailPos = PhiLongDrag_Evaluate(inst->headArc - 2.6f * sc, &inst->dragCurve);
            VFXModel_GetBoneWorldPos(inst->modelHandle, "head", &headPos, NULL);
            VFXModel_GetBoneWorldPos(inst->modelHandle, "tail_06", &tailPos, NULL);

            /* Overhead Grasp Beat (u=0.38): visual clasp spark & light right at fighter's raised hands */
            if (!inst->grasped && u >= PLTT_GRASP_U) {
                inst->grasped = true;
                Vector3 handsPos = SampleCasterHandMidpoint(inst, charPos, curPitch);
                Vector3 downDir  = Vector3Normalize(Vector3Subtract(inst->impactPoint, handsPos));
                VFX_DragonQi_EmitWakeSparks(handsPos, downDir, 1.08f * sc, 12);
                VFXLight_Spawn(handsPos, (Color){ 255, 224, 118, 255 }, 3.4f * sc, 0.14f, VFX_PRIORITY_HIGH_ULTIMATE); // lint: allow-color
            }

            if (!inst->impacted) {
                Vector3 headVel = (dt > 1e-4f)
                    ? Vector3Scale(Vector3Subtract(headPos, inst->prevHeadPos), 1.0f / dt)
                    : Vector3Subtract(inst->impactPoint, headPos);
                VFX_DragonQi_UpdateMotionWake(inst->wakeHandle, headPos, headVel);
                inst->prevHeadPos = headPos;

                inst->sparkTimer += dt;
                if (inst->sparkTimer >= PLTT_SPARK_PERIOD) {
                    inst->sparkTimer = 0.0f;
                    Vector3 midPos = Vector3Lerp(headPos, tailPos, 0.45f);
                    VFX_DragonQi_EmitWakeSparks(midPos, headVel, 0.90f * sc, 4);
                    VFX_DragonQi_EmitWakeSparks(tailPos, headVel, 0.86f * sc, 5);
                    VFXLight_Spawn(headPos, (Color){ 255, 212, 92, 255 }, 2.9f * sc, 0.10f, VFX_PRIORITY_LOW); // lint: allow-color
                }
            } else if (inst->impactElapsed >= PLTT_DRAGON_DISSOLVE) {
                VFXModel_Kill(inst->modelHandle);
                inst->modelHandle = -1;
            }
        }

        /* 4. Exact Slam Impact Frame (u=0.55): crack earth, fling small rocks, ignite ground flames! */
        if (!inst->impacted && u >= PLTT_IMPACT_U) {
            TriggerPhiLongGroundImpact(inst);
        } else if (inst->impacted) {
            /* 5. Sustained Blazing Ground Crater (2.0s after slam) */
            inst->impactElapsed += dt;
            if (inst->impactElapsed < PLTT_GROUND_FIRE_SECS) {
                float fadeOut = 1.0f - Clamp((inst->impactElapsed - (PLTT_GROUND_FIRE_SECS - 0.65f)) / 0.65f, 0.0f, 1.0f);
                VFX_FireConfig burnFire = VFX_Fire_DefaultConfig();
                VFX_Fire_ApplyPreset(&burnFire, VFX_FIRE_PRESET_GROUND_FIRE);
                burnFire.preset         = VFX_FIRE_PRESET_CUSTOM;
                burnFire.emissionMode   = VFX_FIRE_EMIT_PULSING;
                burnFire.emitterShape   = VFX_FIRE_EMITTER_CIRCLE;
                burnFire.attachment     = VFX_FIRE_ATTACH_SURFACE_CLING;
                burnFire.mode           = VFX_FIRE_MODE_SHADER_TONGUE;
                burnFire.sourceRadius   = 2.25f * sc * (0.75f + 0.25f * fadeOut);
                burnFire.particleCount  = (int)(130.0f * fadeOut);
                burnFire.particleRadius = 0.23f * sc;
                burnFire.lifetime       = 0.85f;
                burnFire.riseMultiplier = 1.15f;
                burnFire.intensity      = 1.40f * fadeOut;
                burnFire.coreHeat       = 1.55f;
                burnFire.emissiveBoost  = 1.75f * fadeOut;
                burnFire.emitSparks     = (fadeOut > 0.35f);
                burnFire.emitSmoke      = false;
                burnFire.dynamicLight   = (fadeOut > 0.20f);
                if (burnFire.particleCount >= 8) {
                    inst->fireHandle = VFX_ComposeFireEx(inst->impactPoint, &burnFire);
                }
            } else {
                ReleasePhiLong(inst, false);
            }
        }
    }
}

void DrawGltbcPhiLongTaiThienSkill(void) { }

void UnloadGltbcPhiLongTaiThienSkill(void)
{
    for (int i = 0; i < MAX_PLTT_INST; i++) ReleasePhiLong(&s_inst[i], true);
}
