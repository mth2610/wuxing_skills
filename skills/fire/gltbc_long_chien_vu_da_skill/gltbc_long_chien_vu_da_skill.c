#include "skills/fire/gltbc_long_chien_vu_da_skill/gltbc_long_chien_vu_da_skill.h"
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

#ifndef PI
#define PI 3.1415926535f
#endif

#define MAX_LCVD_INST     3
#define LCVD_SPINE_BONES  24
#define LCVD_BASE_SCALE   0.36f
#define LCVD_WINDUP_SECS  0.10f
#define LCVD_SPEED_MPS    18.5f
#define LCVD_DISSOLVE     0.32f
#define LCVD_HIT_RADIUS   2.10f
#define LCVD_SPARK_PERIOD 0.034f

typedef struct {
    bool                active;
    bool                launched;
    bool                impacted;
    int                 ownerAgentId;
    int                 modelHandles[2];
    MotionFieldHandle   wakeHandles[2];
    VFX_DragonCurveSpec curves[2];
    Vector3             origin;
    Vector3             prevHeadPos[2];
    float               targetRange;
    float               flightSecs;
    float               headArc;
    float               elapsed;
    float               impactTime;
    float               sparkTimer;
    float               damage;
    float               sizeScale;
} LongChienInst;

static LongChienInst s_inst[MAX_LCVD_INST];
static int           s_skillIndex = -1;

SKILL_EMPTY_PROJECTILE_API(GltbcLongChienVuDa)

static void ReleaseLongChien(LongChienInst *inst)
{
    if (!inst) return;
    for (int j = 0; j < 2; j++) {
        if (inst->modelHandles[j] >= 0) { VFXModel_Kill(inst->modelHandles[j]); inst->modelHandles[j] = -1; }
        VFX_DragonQi_EndMotionWake(&inst->wakeHandles[j], true);
    }
    inst->active = false;
}

static void AbortLongChien(int agentId)
{
    for (int i = 0; i < MAX_LCVD_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) ReleaseLongChien(&s_inst[i]);
    }
}

static bool HasActiveLongChien(int agentId)
{
    for (int i = 0; i < MAX_LCVD_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) return true;
    }
    return false;
}

void InitGltbcLongChienVuDaSkill(int screenWidth, int screenHeight)
{
    (void)screenWidth;
    (void)screenHeight;
    VFX_Fire_Warmup();
    for (int i = 0; i < MAX_LCVD_INST; i++) {
        s_inst[i].active = false;
        s_inst[i].modelHandles[0] = s_inst[i].modelHandles[1] = -1;
    }
    (void)VFX_DragonQi_GetAsset();

    s_skillIndex = Skill_GetIndexByName("GLTBC_LONG_CHIEN_VU_DA");
    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_LONG_CHIEN_VU_DA");
    if (s_skillIndex >= 0 && def) {
        RegisterSkillManaCost(s_skillIndex, def->mana);
        RegisterSkillCooldown(s_skillIndex, def->cooldown);
        RegisterSkillCastAnimSeconds(s_skillIndex, def->castSecs);
        RegisterSkillAbort(s_skillIndex, AbortLongChien);
        RegisterSkillLifecycleQuery(s_skillIndex, HasActiveLongChien);
    }
}

void CastGltbcLongChienVuDaSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params)
{
    int slot = -1;
    for (int i = 0; i < MAX_LCVD_INST; i++) {
        if (!s_inst[i].active) { slot = i; break; }
    }
    if (slot < 0) { slot = 0; ReleaseLongChien(&s_inst[0]); }

    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_LONG_CHIEN_VU_DA");
    float baseDmg = def ? def->baseDamage : 16.0f;
    float lvlMult = (params.level > 1) ? (1.0f + 0.18f * (float)(params.level - 1)) : 1.0f;
    float scale   = (params.sizeScale > 0.1f) ? params.sizeScale : 1.0f;

    const Agent *owner = Entity_GetAgent(agentId);
    Vector3 anchor = owner ? owner->position : startPos;
    Vector3 dir    = Vector3Subtract(target, anchor);
    dir.y = 0.0f;
    float d = Vector3Length(dir);
    dir = (d < 0.01f) ? (Vector3){ 0.0f, 0.0f, 1.0f } : Vector3Scale(dir, 1.0f / d);

    /* Twin-palm alternating barrage */
    Skill_RequestAnim(agentId, "taiji_cloud_hands", 0.65f);

    Vector3 origin = Vector3Add(anchor, Vector3Scale(dir, 0.9f));
    float gY = MapManager_GetGroundHeightAt(origin.x, origin.z);
    origin.y = gY + 1.25f;

    float targetRange = Clamp(d - 0.9f, 4.0f, 11.5f);
    float flightSecs  = fmaxf((targetRange - 0.85f) / LCVD_SPEED_MPS, 0.16f);

    LongChienInst *inst = &s_inst[slot];
    *inst = (LongChienInst){ 0 };
    inst->active       = true;
    inst->ownerAgentId = agentId;
    inst->modelHandles[0] = inst->modelHandles[1] = -1;
    inst->origin       = origin;
    inst->targetRange  = targetRange;
    inst->flightSecs   = flightSecs;
    inst->headArc      = 0.35f;
    inst->damage       = baseDmg * lvlMult;
    inst->sizeScale    = scale;

    Color flameBody = (Color){ 242, 188, 62, 255 }; // lint: allow-color
    Color flameGlow = (Color){ 250, 190, 42, 255 }; // lint: allow-color
    int asset = VFX_DragonQi_GetAsset();

    for (int j = 0; j < 2; j++) {
        inst->curves[j].kind        = VFX_DRAGON_CURVE_HELIX;
        inst->curves[j].origin      = origin;
        inst->curves[j].dir         = dir;
        inst->curves[j].right       = (Vector3){ -dir.z, 0.0f, dir.x };
        inst->curves[j].groundY     = gY;
        inst->curves[j].scale       = scale;
        inst->curves[j].range       = targetRange;
        inst->curves[j].latAmp      = 0.72f * scale;
        inst->curves[j].verAmp      = 0.48f * scale;
        inst->curves[j].waveSign    = 1.0f;
        inst->curves[j].phaseOffset = (j == 0) ? 0.0f : PI;

        if (asset >= 0) {
            VFXModelSpawnParams mp = { 0 };
            mp.position      = origin;
            mp.scale         = LCVD_BASE_SCALE * scale;
            mp.loop          = true;
            mp.lifetime      = LCVD_WINDUP_SECS + flightSecs + LCVD_DISSOLVE + 0.15f;
            mp.fadeInTime    = 0.06f;
            mp.fadeOutTime   = LCVD_DISSOLVE;
            mp.style         = VFX_MODEL_STYLE_QI_SPIRIT;
            mp.tint          = flameBody;
            mp.glowColor     = flameGlow;
            mp.glowIntensity = 2.20f;
            mp.opacity       = 0.84f;
            inst->modelHandles[j] = VFXModel_Spawn(asset, &mp);
            if (inst->modelHandles[j] >= 0) {
                VFXModel_SetSpineReveal(inst->modelHandles[j], 0.0f, (j == 0) ? 0.22f : 0.12f);
                VFXModel_SetSpinePathOverride(inst->modelHandles[j], LCVD_SPINE_BONES,
                                              inst->headArc, LCVD_BASE_SCALE * scale,
                                              1.7f, 0.36f, VFX_DragonCurve_Evaluate, &inst->curves[j]);
            }
        }
        /* Counter-swirling twin helical MotionWake fields whip sparks into a double vortex */
        inst->prevHeadPos[j] = VFX_DragonCurve_Evaluate(inst->headArc, &inst->curves[j]);
        inst->wakeHandles[j] = VFX_DragonQi_CreateMotionWake(2.1f * scale,
                                                             LCVD_WINDUP_SECS + flightSecs + 0.12f,
                                                             0.85f, (j == 0) ? 9.0f : -9.0f);
        VFX_DragonQi_UpdateMotionWake(inst->wakeHandles[j], inst->prevHeadPos[j],
                                      Vector3Scale(dir, LCVD_SPEED_MPS * 0.45f));
    }

    VFX_DragonQi_EmitWakeSparks(origin, dir, 0.95f * scale, 10);
    VFXLight_Spawn(origin, (Color){ 255, 212, 92, 255 }, 2.4f * scale, LCVD_WINDUP_SECS, VFX_PRIORITY_HIGH_ULTIMATE); // lint: allow-color
    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
}

void UpdateGltbcLongChienVuDaSkill(float dt, Vector3 enemyPos, float enemyRadius)
{
    (void)enemyPos;
    (void)enemyRadius;

    for (int i = 0; i < MAX_LCVD_INST; i++) {
        LongChienInst *inst = &s_inst[i];
        if (!inst->active) continue;

        inst->elapsed += dt;
        float revStart = 0.0f;
        float revEnd0  = 1.0f;
        float revEnd1  = 1.0f;

        if (!inst->launched) {
            float w = Clamp(inst->elapsed / LCVD_WINDUP_SECS, 0.0f, 1.0f);
            inst->headArc = 0.35f + 0.50f * (w * w);
            revEnd0 = Clamp(0.22f + 0.78f * w, 0.22f, 1.0f);
            revEnd1 = Clamp(0.12f + 0.88f * Clamp((inst->elapsed - 0.03f) / (LCVD_WINDUP_SECS - 0.03f), 0.0f, 1.0f), 0.12f, 1.0f);
            if (inst->elapsed >= LCVD_WINDUP_SECS) {
                inst->launched = true;
                /* Exact release frame: twin-dragon launch ember burst */
                VFX_DragonQi_EmitWakeSparks(inst->origin, inst->curves[0].dir, 1.05f * inst->sizeScale, 14);
            }
        } else if (!inst->impacted) {
            float ft = Clamp((inst->elapsed - LCVD_WINDUP_SECS) / fmaxf(inst->flightSecs, 0.05f), 0.0f, 1.0f);
            inst->headArc = 0.85f + (inst->targetRange - 0.85f) * (0.76f * ft + 0.24f * ft * ft);
        } else {
            float pt = Clamp((inst->elapsed - inst->impactTime) / LCVD_DISSOLVE, 0.0f, 1.0f);
            float inv = 1.0f - pt;
            inst->headArc = inst->curves[0].impactArc + 1.9f * (1.0f - inv * inv);
            revStart = pt;
        }

        Vector3 centerHead = { 0 };
        Vector3 headPos[2];
        Vector3 headVel[2];
        for (int j = 0; j < 2; j++) {
            float arcJ = inst->headArc - ((j == 1) ? 0.35f : 0.0f);
            float revEndJ = (j == 0) ? revEnd0 : revEnd1;
            if (inst->modelHandles[j] >= 0) {
                VFXModel_SetSpineReveal(inst->modelHandles[j], revStart, revEndJ);
                VFXModel_SetSpinePathOverride(inst->modelHandles[j], LCVD_SPINE_BONES,
                                              arcJ, LCVD_BASE_SCALE * inst->sizeScale,
                                              1.7f, inst->impacted ? 0.70f : 0.46f,
                                              VFX_DragonCurve_Evaluate, &inst->curves[j]);
            }
            headPos[j] = VFX_DragonCurve_Evaluate(arcJ, &inst->curves[j]);
            if (inst->modelHandles[j] >= 0) VFXModel_GetBoneWorldPos(inst->modelHandles[j], "head", &headPos[j], NULL);
            headVel[j] = (dt > 1e-4f)
                ? Vector3Scale(Vector3Subtract(headPos[j], inst->prevHeadPos[j]), 1.0f / dt)
                : Vector3Scale(inst->curves[j].dir, LCVD_SPEED_MPS);
            if (!inst->impacted) {
                VFX_DragonQi_UpdateMotionWake(inst->wakeHandles[j], headPos[j], headVel[j]);
                inst->prevHeadPos[j] = headPos[j];
            }
            centerHead = Vector3Add(centerHead, Vector3Scale(headPos[j], 0.5f));
        }

        if (inst->launched && !inst->impacted) {
            inst->sparkTimer += dt;
            if (inst->sparkTimer >= LCVD_SPARK_PERIOD) {
                inst->sparkTimer = 0.0f;
                Vector3 trail0 = VFX_DragonCurve_Evaluate(fmaxf(inst->headArc - 1.4f * inst->sizeScale, 0.0f), &inst->curves[0]);
                Vector3 trail1 = VFX_DragonCurve_Evaluate(fmaxf(inst->headArc - 1.75f * inst->sizeScale, 0.0f), &inst->curves[1]);
                VFX_DragonQi_EmitWakeSparks(trail0, headVel[0], 0.85f * inst->sizeScale, 4);
                VFX_DragonQi_EmitWakeSparks(trail1, headVel[1], 0.85f * inst->sizeScale, 4);
                VFXLight_Spawn(centerHead, (Color){ 255, 212, 92, 255 }, 2.7f * inst->sizeScale, 0.10f, VFX_PRIORITY_LOW); // lint: allow-color
            }

            int nearIds[8];
            int nearCnt = Entity_GetNearbyTargets(centerHead, LCVD_HIT_RADIUS * inst->sizeScale, nearIds, 8);
            bool hitAny = false;
            for (int k = 0; k < nearCnt; k++) {
                if (nearIds[k] != inst->ownerAgentId && Entity_CanDamageTarget(inst->ownerAgentId, nearIds[k])) {
                    hitAny = true;
                    break;
                }
            }
            if (hitAny || (inst->elapsed - LCVD_WINDUP_SECS) >= inst->flightSecs) {
                inst->impacted = true;
                inst->impactTime = inst->elapsed;
                for (int j = 0; j < 2; j++) {
                    inst->curves[j].impacted  = true;
                    inst->curves[j].impactArc = inst->headArc;
                    VFX_DragonQi_EndMotionWake(&inst->wakeHandles[j], false);
                }
                VFX_ComposeDragonSlam(centerHead, inst->sizeScale * 1.02f, false);

                int targets[12];
                int cnt = Entity_GetNearbyTargets(centerHead, LCVD_HIT_RADIUS * inst->sizeScale, targets, 12);
                bool damaged = false;
                for (int k = 0; k < cnt; k++) {
                    int tid = targets[k];
                    if (tid == inst->ownerAgentId || !Entity_CanDamageTarget(inst->ownerAgentId, tid)) continue;
                    Entity_ApplyDamageFrom(tid, inst->ownerAgentId, inst->damage, 0.0f,
                                           Vector3Scale(inst->curves[0].dir, 3.2f));
                    Entity_ApplyStatus(tid, STATUS_BURN, 11.0f / 3.0f, 3.0f, inst->ownerAgentId);
                    VoHoc_ApplyDragonMark(inst->ownerAgentId, tid, 1);
                    damaged = true;
                }
                PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);
                if (damaged) {
                    TimeFX_Hitstop(0.045f, 0.08f);
                }
            }
        }

        if (inst->impacted && (inst->elapsed - inst->impactTime) >= LCVD_DISSOLVE) {
            ReleaseLongChien(inst);
        }
    }
}

void DrawGltbcLongChienVuDaSkill(void) { }

void UnloadGltbcLongChienVuDaSkill(void)
{
    for (int i = 0; i < MAX_LCVD_INST; i++) ReleaseLongChien(&s_inst[i]);
}
