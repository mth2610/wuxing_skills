#include "skills/fire/gltbc_tiem_long_vat_dung_skill/gltbc_tiem_long_vat_dung_skill.h"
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

/* Tiềm Long Vật Dụng — Jumping Inside Crescent Kick + Arc-Following Golden Dragon.
 * Keyframes measured directly from `inside_crescent_kick` in humanoid_anims.glb (dur=2.667s),
 * played via Skill_RequestAnimExact over TLVD_ANIM_SECS so normalized clip time u == elapsed / TLVD_ANIM_SECS:
 *   u=0.00..0.19 (0.00..0.15s): gap-close dash into crouched coil
 *   u=0.25       (0.20s):       golden dragon ignites at coiled back-right foot (-155 deg, low)
 *   u=0.40       (0.32s):       explosive kickoff (GROUND_RING + launch sparks) as RFoot whips forward
 *   u=0.50       (0.40s):       front crescent apex (+10 deg, y~1.21m) -> melee crescent strike + CDR
 *   u=0.54       (0.43s):       high crescent crest (+84 deg, y~1.45m) sweeping across left flank
 *   u=0.64       (0.51s):       foot plants (+192 deg) -> dragon peels off smoothly along momentum arc
 */
#define MAX_TLVD_INST        4
#define TLVD_SPINE_BONES     24
#define TLVD_BASE_SCALE      0.34f
#define TLVD_ANIM_SECS       0.80f
#define TLVD_DURATION        0.84f
#define TLVD_IGNITE_U        0.25f
#define TLVD_LIFTOFF_U       0.40f
#define TLVD_STRIKE_U        0.50f
#define TLVD_ARC_RADIUS      1.26f
#define TLVD_ARC_VER_AMP     0.64f
#define TLVD_ARC_LAT_AMP     0.05f
#define TLVD_ARC_CREST_RAD   1.134464f /* +65 deg: measured vertical apex of inside_crescent_kick RFoot */
#define TLVD_HIT_RADIUS      1.85f
#define TLVD_SPARK_PERIOD    0.030f

typedef struct {
    bool                active;
    bool                dragonSpawned;
    bool                liftedOff;
    bool                struck;
    int                 ownerAgentId;
    int                 modelHandle;
    MotionFieldHandle   wakeHandle;
    VFX_DragonCurveSpec curve;
    Vector3             prevHeadPos;
    float               headArc;
    float               elapsed;
    float               sparkTimer;
    float               damage;
    float               sizeScale;
} TiemLongInst;

static TiemLongInst s_inst[MAX_TLVD_INST];
static int          s_skillIndex = -1;

SKILL_EMPTY_PROJECTILE_API(GltbcTiemLongVatDung)

/* Monotonic azimuth angle (deg) fitted to mixamorig:RightFoot in `inside_crescent_kick`:
 *   0 deg = +dir (front), -90 deg = +right, +90 deg = -right (left), +180 deg = -dir (behind). */
static float EvalTiemLongKickAngleDeg(float u)
{
    static const float kU[7]   = { 0.38f,   0.42f,   0.46f,  0.50f, 0.54f,  0.59f,  0.64f };
    static const float kDeg[7] = { -145.0f, -130.0f, -44.0f, 10.0f, 84.0f, 148.0f, 192.0f };

    if (u <= kU[0]) {
        float w = Clamp((u - TLVD_IGNITE_U) / (kU[0] - TLVD_IGNITE_U), 0.0f, 1.0f);
        return -155.0f + 10.0f * w;
    }
    if (u >= kU[6]) {
        float du = Clamp((u - kU[6]) / 0.36f, 0.0f, 1.0f);
        return kDeg[6] + 58.0f * (1.0f - (1.0f - du) * (1.0f - du));
    }
    for (int k = 0; k < 6; k++) {
        if (u <= kU[k + 1]) {
            float t = (u - kU[k]) / (kU[k + 1] - kU[k]);
            float s = t * 0.55f + (t * t * (3.0f - 2.0f * t)) * 0.45f;
            return kDeg[k] + (kDeg[k + 1] - kDeg[k]) * s;
        }
    }
    return kDeg[6];
}

static float ComputeKickArcScale(const VFX_DragonCurveSpec *curve)
{
    return sqrtf(curve->radius * curve->radius + 0.5f * curve->verAmp * curve->verAmp);
}

static void SyncKickOriginToOwner(TiemLongInst *inst)
{
    const Agent *owner = Entity_GetAgent(inst->ownerAgentId);
    if (!owner || !owner->active) return;
    Vector3 anchor = owner->position;
    inst->curve.origin  = Vector3Add(anchor, Vector3Scale(inst->curve.dir, 0.18f * inst->sizeScale));
    inst->curve.groundY = MapManager_GetGroundHeightAt(anchor.x, anchor.z);
    inst->curve.origin.y = inst->curve.groundY;
}

static void SpawnKickDragon(TiemLongInst *inst, float u)
{
    if (inst->dragonSpawned) return;
    inst->dragonSpawned = true;

    SyncKickOriginToOwner(inst);
    float arcScale = ComputeKickArcScale(&inst->curve);
    inst->headArc  = (EvalTiemLongKickAngleDeg(u) * DEG2RAD) * arcScale;

    Color flameBody = (Color){ 242, 188, 62, 255 }; // lint: allow-color
    Color flameGlow = (Color){ 250, 190, 42, 255 }; // lint: allow-color

    int asset = VFX_DragonQi_GetAsset();
    if (asset >= 0) {
        VFXModelSpawnParams mp = { 0 };
        mp.position      = inst->curve.origin;
        mp.scale         = TLVD_BASE_SCALE * inst->sizeScale;
        mp.loop          = true;
        mp.lifetime      = (TLVD_DURATION - inst->elapsed) + 0.12f;
        mp.fadeInTime    = 0.06f;
        mp.fadeOutTime   = 0.18f;
        mp.style         = VFX_MODEL_STYLE_QI_SPIRIT;
        mp.tint          = flameBody;
        mp.glowColor     = flameGlow;
        mp.glowIntensity = 2.20f;
        mp.opacity       = 0.84f;
        inst->modelHandle = VFXModel_Spawn(asset, &mp);
        if (inst->modelHandle >= 0) {
            VFXModel_SetSpineReveal(inst->modelHandle, 0.0f, 0.14f);
            VFXModel_SetSpinePathOverride(inst->modelHandle, TLVD_SPINE_BONES,
                                          inst->headArc, TLVD_BASE_SCALE * inst->sizeScale,
                                          1.45f, 0.36f, VFX_DragonCurve_Evaluate, &inst->curve);
        }
    }

    inst->prevHeadPos = VFX_DragonCurve_Evaluate(inst->headArc, &inst->curve);
    inst->wakeHandle  = VFX_DragonQi_CreateMotionWake(1.85f * inst->sizeScale, 0.44f, 0.72f, 9.5f);
    VFX_DragonQi_UpdateMotionWake(inst->wakeHandle, inst->prevHeadPos,
                                  (Vector3){ inst->curve.dir.x * 8.0f, 3.5f, inst->curve.dir.z * 8.0f });
}

static void ReleaseTiemLong(TiemLongInst *inst)
{
    if (!inst) return;
    if (inst->modelHandle >= 0) { VFXModel_Kill(inst->modelHandle); inst->modelHandle = -1; }
    VFX_DragonQi_EndMotionWake(&inst->wakeHandle, true);
    inst->active = false;
}

static void AbortTiemLong(int agentId)
{
    for (int i = 0; i < MAX_TLVD_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) ReleaseTiemLong(&s_inst[i]);
    }
}

static bool HasActiveTiemLong(int agentId)
{
    for (int i = 0; i < MAX_TLVD_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) return true;
    }
    return false;
}

void InitGltbcTiemLongVatDungSkill(int screenWidth, int screenHeight)
{
    (void)screenWidth;
    (void)screenHeight;
    VFX_Fire_Warmup();
    for (int i = 0; i < MAX_TLVD_INST; i++) {
        s_inst[i].active      = false;
        s_inst[i].modelHandle = -1;
    }
    (void)VFX_DragonQi_GetAsset();

    s_skillIndex = Skill_GetIndexByName("GLTBC_TIEM_LONG_VAT_DUNG");
    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_TIEM_LONG_VAT_DUNG");
    if (s_skillIndex >= 0 && def) {
        RegisterSkillManaCost(s_skillIndex, def->mana);
        RegisterSkillCooldown(s_skillIndex, def->cooldown);
        RegisterSkillCastAnimSeconds(s_skillIndex, def->castSecs);
        RegisterSkillAbort(s_skillIndex, AbortTiemLong);
        RegisterSkillLifecycleQuery(s_skillIndex, HasActiveTiemLong);
    }
}

void CastGltbcTiemLongVatDungSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params)
{
    int slot = -1;
    for (int i = 0; i < MAX_TLVD_INST; i++) {
        if (!s_inst[i].active) { slot = i; break; }
    }
    if (slot < 0) { slot = 0; ReleaseTiemLong(&s_inst[0]); }

    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_TIEM_LONG_VAT_DUNG");
    float baseDmg = def ? def->baseDamage : 14.0f;
    float lvlMult = (params.level > 1) ? (1.0f + 0.18f * (float)(params.level - 1)) : 1.0f;
    float scale   = (params.sizeScale > 0.1f) ? params.sizeScale : 1.0f;

    const Agent *owner = Entity_GetAgent(agentId);
    Vector3 anchor = owner ? owner->position : startPos;
    Vector3 dir    = Vector3Subtract(target, anchor);
    dir.y = 0.0f;
    float d = Vector3Length(dir);
    dir = (d < 0.01f) ? (Vector3){ 0.0f, 0.0f, 1.0f } : Vector3Scale(dir, 1.0f / d);

    /* Exact-timed jumping inside crescent kick + distance-clamped step-in dash
     * so mid-range casts close right into kick range without overshooting melee foes. */
    Skill_RequestAnimExact(agentId, "inside_crescent_kick", TLVD_ANIM_SECS);
    float dashDist = Clamp(d - 1.25f * scale, 0.0f, 2.10f * scale);
    if (dashDist > 0.20f) {
        Entity_Dash(agentId, dir, dashDist / 0.15f);
    }

    float gY = MapManager_GetGroundHeightAt(anchor.x, anchor.z);
    Vector3 arcCenter = Vector3Add(anchor, Vector3Scale(dir, 0.18f * scale));
    arcCenter.y = gY;

    TiemLongInst *inst = &s_inst[slot];
    *inst = (TiemLongInst){ 0 };
    inst->active       = true;
    inst->ownerAgentId = agentId;
    inst->modelHandle  = -1;
    inst->damage       = baseDmg * lvlMult;
    inst->sizeScale    = scale;

    inst->curve.kind        = VFX_DRAGON_CURVE_KICK_ARC;
    inst->curve.origin      = arcCenter;
    inst->curve.dir         = dir;
    inst->curve.right       = (Vector3){ -dir.z, 0.0f, dir.x };
    inst->curve.groundY     = gY;
    inst->curve.scale       = scale;
    inst->curve.radius      = TLVD_ARC_RADIUS * scale;
    inst->curve.verAmp      = TLVD_ARC_VER_AMP * scale;
    inst->curve.latAmp      = TLVD_ARC_LAT_AMP * scale;
    inst->curve.waveSign    = 1.0f; /* Right-foot inside crescent kick: right -> front -> left */
    inst->curve.phaseOffset = TLVD_ARC_CREST_RAD;

    /* Crisp heel-launch sparks on cast / dash initiation */
    VFX_DragonQi_EmitWakeSparks((Vector3){ anchor.x, gY + 0.28f, anchor.z }, dir, 0.85f * scale, 8);
    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
}

void UpdateGltbcTiemLongVatDungSkill(float dt, Vector3 enemyPos, float enemyRadius)
{
    (void)enemyPos;
    (void)enemyRadius;

    for (int i = 0; i < MAX_TLVD_INST; i++) {
        TiemLongInst *inst = &s_inst[i];
        if (!inst->active) continue;

        inst->elapsed    += dt;
        inst->sparkTimer += dt;
        float u = Clamp(inst->elapsed / TLVD_ANIM_SECS, 0.0f, 1.0f);

        SyncKickOriginToOwner(inst);

        /* Ignite dragon at coiled back-right foot once dash finishes into crouch load */
        if (!inst->dragonSpawned && u >= TLVD_IGNITE_U) {
            SpawnKickDragon(inst, u);
        }

        if (inst->dragonSpawned) {
            float headDeg  = EvalTiemLongKickAngleDeg(u);
            float arcScale = ComputeKickArcScale(&inst->curve);
            inst->headArc  = (headDeg * DEG2RAD) * arcScale;

            /* Unfurl spine strictly along the foot's swept arc: tail emerges from takeoff (-145 deg)
             * as the head races forward with the kicking foot, reaching 100% by the high front sweep. */
            float revEnd   = Clamp(0.10f + ((headDeg + 145.0f) / 169.0f) * 0.90f, 0.10f, 1.0f);
            float revStart = (u > 0.62f) ? Clamp((u - 0.62f) / 0.38f, 0.0f, 1.0f) : 0.0f;
            float jawOpen  = (u >= 0.44f && u <= 0.62f) ? 0.58f : 0.36f;

            if (inst->modelHandle >= 0) {
                VFXModel_SetSpineReveal(inst->modelHandle, revStart, revEnd);
                VFXModel_SetSpinePathOverride(inst->modelHandle, TLVD_SPINE_BONES,
                                              inst->headArc, TLVD_BASE_SCALE * inst->sizeScale,
                                              1.45f, jawOpen,
                                              VFX_DragonCurve_Evaluate, &inst->curve);
            }

            Vector3 headPos = VFX_DragonCurve_Evaluate(inst->headArc, &inst->curve);
            Vector3 tailPos = VFX_DragonCurve_Evaluate(inst->headArc - 2.1f * inst->sizeScale, &inst->curve);
            if (inst->modelHandle >= 0) {
                VFXModel_GetBoneWorldPos(inst->modelHandle, "head", &headPos, NULL);
                VFXModel_GetBoneWorldPos(inst->modelHandle, "tail_06", &tailPos, NULL);
            }

            /* Exact jumping takeoff frame (u=0.40): ground ring under launching foot + sparks */
            if (!inst->liftedOff && u >= TLVD_LIFTOFF_U) {
                inst->liftedOff = true;
                Vector3 footGround = {
                    inst->curve.origin.x,
                    inst->curve.groundY + 0.14f,
                    inst->curve.origin.z
                };
                VFX_RaymarchShockwaveConfig liftRing = VFX_RaymarchShockwave_DefaultConfig();
                liftRing.position           = footGround;
                liftRing.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
                liftRing.shape              = VFX_RAYMARCH_SHOCK_GROUND_RING;
                liftRing.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
                liftRing.scale              = 0.44f * inst->sizeScale;
                liftRing.duration           = 0.50f;
                liftRing.exposure           = 0.94f;
                liftRing.smokeDensity       = 0.0f;
                liftRing.refractionStrength = 0.72f;
                liftRing.maxSteps           = 18;
                VFX_ComposeRaymarchShockwave(&liftRing);
                VFX_DragonQi_EmitWakeSparks(headPos, inst->curve.dir, 0.85f * inst->sizeScale, 8);
            }

            Vector3 headVel = (dt > 1e-4f)
                ? Vector3Scale(Vector3Subtract(headPos, inst->prevHeadPos), 1.0f / dt)
                : (Vector3){ inst->curve.dir.x * 10.0f, 4.0f, inst->curve.dir.z * 10.0f };
            if (revStart < 0.72f) {
                VFX_DragonQi_UpdateMotionWake(inst->wakeHandle, headPos, headVel);
                inst->prevHeadPos = headPos;
            } else {
                VFX_DragonQi_EndMotionWake(&inst->wakeHandle, false);
            }

            /* Refined warm burnished-gold embers emitted from mid-body & tail so the
             * golden crescent dragon head stays crisp and unobstructed along the foot arc. */
            if (u >= 0.38f && inst->sparkTimer >= TLVD_SPARK_PERIOD && revStart < 0.72f) {
                inst->sparkTimer = 0.0f;
                Vector3 midPos = Vector3Lerp(headPos, tailPos, 0.48f);
                VFX_DragonQi_EmitWakeSparks(midPos, headVel, 0.84f * inst->sizeScale, 4);
                VFX_DragonQi_EmitWakeSparks(tailPos, headVel, 0.80f * inst->sizeScale, 4);
                VFXLight_Spawn(headPos, (Color){ 255, 212, 92, 255 }, 2.3f * inst->sizeScale, 0.10f, VFX_PRIORITY_LOW); // lint: allow-color
            }

            /* Exact front crescent-kick apex (u=0.50): sweep strike right where foot + dragon cross front */
            if (!inst->struck && u >= TLVD_STRIKE_U) {
                inst->struck = true;
                Vector3 hitCenter = Vector3Add(inst->curve.origin,
                                               Vector3Scale(inst->curve.dir, 1.05f * inst->sizeScale));
                hitCenter.y = inst->curve.groundY + 1.15f * inst->sizeScale;

                /* Kick impulse sweeps forward and slightly left matching right-foot crescent momentum */
                Vector3 sweepDir = Vector3Normalize(Vector3Add(
                    Vector3Scale(inst->curve.dir, 1.0f),
                    Vector3Scale(inst->curve.right, -0.55f)));

                int targets[8];
                int cnt = Entity_GetNearbyTargets(hitCenter, TLVD_HIT_RADIUS * inst->sizeScale, targets, 8);
                bool hitAny = false;
                for (int k = 0; k < cnt; k++) {
                    int tid = targets[k];
                    if (tid == inst->ownerAgentId || !Entity_CanDamageTarget(inst->ownerAgentId, tid)) continue;
                    Entity_ApplyDamageFrom(tid, inst->ownerAgentId, inst->damage, 0.0f,
                                           Vector3Scale(sweepDir, 1.35f));
                    Entity_ApplyStatus(tid, STATUS_BURN, 7.0f / 3.0f, 3.0f, inst->ownerAgentId);
                    VoHoc_ApplyDragonMark(inst->ownerAgentId, tid, 1);
                    hitAny = true;
                }

                {
                    VFX_VolumetricEnergyBurstConfig hitBurst = VFX_VolumetricEnergyBurst_DefaultConfig();
                    hitBurst.position           = headPos;
                    hitBurst.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
                    hitBurst.scale              = (hitAny ? 0.44f : 0.34f) * inst->sizeScale;
                    hitBurst.duration           = hitAny ? 0.72f : 0.56f;
                    hitBurst.exposure           = hitAny ? 0.96f : 0.86f;
                    hitBurst.smokeDensity       = 0.0f;
                    hitBurst.refractionStrength = hitAny ? 0.75f : 0.50f;
                    hitBurst.maxSteps           = 24;
                    VFX_ComposeVolumetricEnergyBurst(&hitBurst);
                }
                if (hitAny) {
                    /* Next Station Jianghu 2 signature: Tiềm Long hit reduces cooldowns */
                    SkillManager_ReduceAgentCooldowns(inst->ownerAgentId, 0.55f);
                    VFX_ComposeEmberBurst(headPos, sweepDir, VC_MAT_HOLY,
                                          0.72f * inst->sizeScale, 0.70f);
                    TimeFX_Hitstop(0.035f, 0.10f);
                    PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);
                }
            }
        }

        if (inst->elapsed >= TLVD_DURATION) ReleaseTiemLong(inst);
    }
}

void DrawGltbcTiemLongVatDungSkill(void) { }

void UnloadGltbcTiemLongVatDungSkill(void)
{
    for (int i = 0; i < MAX_TLVD_INST; i++) ReleaseTiemLong(&s_inst[i]);
}
