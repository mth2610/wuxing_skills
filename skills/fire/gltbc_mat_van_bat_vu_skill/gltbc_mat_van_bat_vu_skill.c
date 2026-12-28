#include "skills/fire/gltbc_mat_van_bat_vu_skill/gltbc_mat_van_bat_vu_skill.h"
#include "skills/skill_boilerplate.h"
#include "skills/skill_helper.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "core/composition/visual_composer.h"
#include "core/vfx_model/vfx_model.h"
#include "core/vfx_light.h"
#include "maps/map_manager.h"
#include "entities/entities.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_MVBV_INST      2
#define MVBV_SPINE_BONES   24
#define MVBV_BASE_SCALE    0.36f
#define MVBV_DURATION      5.0f
#define MVBV_OPEN_TIME     0.22f
#define MVBV_DISSOLVE_SECS 0.42f
#define MVBV_SPARK_PERIOD  0.052f
#define MVBV_RADIUS        3.8f

typedef struct {
    bool                active;
    bool                opened;
    bool                closing;
    int                 ownerAgentId;
    int                 modelHandle;
    MotionFieldHandle   wakeHandle;
    VFX_DragonCurveSpec curve;
    Vector3             center;
    Vector3             prevHeadPos;
    float               elapsed;
    float               tickTimer;
    float               sparkTimer;
    float               sizeScale;
} MatVanInst;

static MatVanInst s_inst[MAX_MVBV_INST];
static int        s_skillIndex = -1;

SKILL_EMPTY_PROJECTILE_API(GltbcMatVanBatVu)

static void ReleaseMatVan(MatVanInst *inst)
{
    if (!inst) return;
    if (inst->modelHandle >= 0) { VFXModel_Kill(inst->modelHandle); inst->modelHandle = -1; }
    VFX_DragonQi_EndMotionWake(&inst->wakeHandle, true);
    inst->active = false;
}

static void AbortMatVan(int agentId)
{
    for (int i = 0; i < MAX_MVBV_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) ReleaseMatVan(&s_inst[i]);
    }
}

static bool HasActiveMatVan(int agentId)
{
    for (int i = 0; i < MAX_MVBV_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) return true;
    }
    return false;
}

void InitGltbcMatVanBatVuSkill(int screenWidth, int screenHeight)
{
    (void)screenWidth;
    (void)screenHeight;
    VFX_Fire_Warmup();
    for (int i = 0; i < MAX_MVBV_INST; i++) {
        s_inst[i].active      = false;
        s_inst[i].modelHandle = -1;
    }
    (void)VFX_DragonQi_GetAsset();

    s_skillIndex = Skill_GetIndexByName("GLTBC_MAT_VAN_BAT_VU");
    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_MAT_VAN_BAT_VU");
    if (s_skillIndex >= 0 && def) {
        RegisterSkillManaCost(s_skillIndex, def->mana);
        RegisterSkillCooldown(s_skillIndex, def->cooldown);
        RegisterSkillCastAnimSeconds(s_skillIndex, def->castSecs);
        RegisterSkillAbort(s_skillIndex, AbortMatVan);
        RegisterSkillLifecycleQuery(s_skillIndex, HasActiveMatVan);
    }
}

void CastGltbcMatVanBatVuSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params)
{
    (void)target;
    int slot = -1;
    for (int i = 0; i < MAX_MVBV_INST; i++) {
        if (!s_inst[i].active) { slot = i; break; }
    }
    if (slot < 0) { slot = 0; ReleaseMatVan(&s_inst[0]); }

    float scale = (params.sizeScale > 0.1f) ? params.sizeScale : 1.0f;
    const Agent *owner = Entity_GetAgent(agentId);
    Vector3 center = owner ? owner->position : startPos;
    float gY = MapManager_GetGroundHeightAt(center.x, center.z);
    center.y = gY;

    Skill_RequestAnim(agentId, "casting", 0.55f);
    /* Immediate CDR pulse on cast */
    SkillManager_ReduceAgentCooldowns(agentId, 2.5f);

    MatVanInst *inst = &s_inst[slot];
    *inst = (MatVanInst){ 0 };
    inst->active       = true;
    inst->ownerAgentId = agentId;
    inst->modelHandle  = -1;
    inst->center       = center;
    inst->sizeScale    = scale;

    inst->curve.kind        = VFX_DRAGON_CURVE_ORBIT;
    inst->curve.origin      = (Vector3){ center.x, gY + 1.45f, center.z };
    inst->curve.dir         = (Vector3){ 1.0f, 0.0f, 0.0f };
    inst->curve.right       = (Vector3){ 0.0f, 0.0f, 1.0f };
    inst->curve.scale       = scale;
    inst->curve.radius      = MVBV_RADIUS * 0.72f * scale;
    inst->curve.verAmp      = 0.35f * scale;
    inst->curve.waveSign    = 1.0f;
    inst->curve.phaseOffset = 0.0f;

    Color flameBody = (Color){ 242, 188, 62, 255 }; // lint: allow-color
    Color flameGlow = (Color){ 250, 190, 42, 255 }; // lint: allow-color

    int asset = VFX_DragonQi_GetAsset();
    if (asset >= 0) {
        VFXModelSpawnParams mp = { 0 };
        mp.position      = inst->curve.origin;
        mp.scale         = MVBV_BASE_SCALE * scale;
        mp.loop          = true;
        mp.lifetime      = MVBV_DURATION + 0.15f;
        mp.fadeInTime    = 0.22f;
        mp.fadeOutTime   = MVBV_DISSOLVE_SECS;
        mp.style         = VFX_MODEL_STYLE_QI_SPIRIT;
        mp.tint          = flameBody;
        mp.glowColor     = flameGlow;
        mp.glowIntensity = 2.20f;
        mp.opacity       = 0.84f;
        inst->modelHandle = VFXModel_Spawn(asset, &mp);
        if (inst->modelHandle >= 0) {
            VFXModel_SetSpineReveal(inst->modelHandle, 0.0f, 0.12f);
            VFXModel_SetSpinePathOverride(inst->modelHandle, MVBV_SPINE_BONES,
                                          0.0f, MVBV_BASE_SCALE * scale,
                                          1.2f, 0.25f, VFX_DragonCurve_Evaluate, &inst->curve);
        }
    }

    inst->prevHeadPos = VFX_DragonCurve_Evaluate(0.0f, &inst->curve);
    inst->wakeHandle  = VFX_DragonQi_CreateMotionWake(2.4f * scale, MVBV_DURATION, 1.05f, 7.8f);
    VFX_DragonQi_UpdateMotionWake(inst->wakeHandle, inst->prevHeadPos, (Vector3){ 0.0f, 0.5f, 6.0f });

    VFXLight_Spawn((Vector3){ center.x, gY + 1.1f, center.z },
                   (Color){ 255, 212, 92, 255 }, 3.0f * scale, MVBV_OPEN_TIME, VFX_PRIORITY_HIGH_ULTIMATE); // lint: allow-color
    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
}

void UpdateGltbcMatVanBatVuSkill(float dt, Vector3 enemyPos, float enemyRadius)
{
    (void)enemyPos;
    (void)enemyRadius;

    for (int i = 0; i < MAX_MVBV_INST; i++) {
        MatVanInst *inst = &s_inst[i];
        if (!inst->active) continue;

        inst->elapsed    += dt;
        inst->tickTimer  += dt;
        inst->sparkTimer += dt;

        float arc = inst->elapsed * 7.2f; /* Steady majestic coiling orbit */
        float revEnd = Clamp(0.12f + 0.88f * (inst->elapsed / 0.30f), 0.12f, 1.0f);
        float revStart = (inst->elapsed > (MVBV_DURATION - MVBV_DISSOLVE_SECS))
            ? Clamp((inst->elapsed - (MVBV_DURATION - MVBV_DISSOLVE_SECS)) / MVBV_DISSOLVE_SECS, 0.0f, 1.0f)
            : 0.0f;

        if (inst->modelHandle >= 0) {
            VFXModel_SetSpineReveal(inst->modelHandle, revStart, revEnd);
            VFXModel_SetSpinePathOverride(inst->modelHandle, MVBV_SPINE_BONES,
                                          arc, MVBV_BASE_SCALE * inst->sizeScale,
                                          1.2f, 0.28f, VFX_DragonCurve_Evaluate, &inst->curve);
        }

        /* Exact casting release peak (0.22s): grand Double-Pulse sanctuary opening */
        if (!inst->opened && inst->elapsed >= MVBV_OPEN_TIME) {
            inst->opened = true;
            VFX_RaymarchShockwaveConfig zoneShock = VFX_RaymarchShockwave_DefaultConfig();
            zoneShock.position           = (Vector3){ inst->center.x, inst->center.y + 0.16f, inst->center.z };
            zoneShock.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
            zoneShock.shape              = VFX_RAYMARCH_SHOCK_DOUBLE_PULSE;
            zoneShock.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
            zoneShock.scale              = 0.94f * inst->sizeScale;
            zoneShock.duration           = 0.92f;
            zoneShock.exposure           = 0.96f;
            zoneShock.smokeDensity       = 0.0f;
            zoneShock.refractionStrength = 0.72f;
            zoneShock.maxSteps           = 20;
            VFX_ComposeRaymarchShockwave(&zoneShock);
            VFX_ComposeEmberBurst((Vector3){ inst->center.x, inst->center.y + 0.25f, inst->center.z },
                                  (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_HOLY,
                                  0.78f * inst->sizeScale, 0.55f);
        }

        /* Record orbiting dragon MotionWake + emit swirling golden embers around head & tail */
        Vector3 headPos = VFX_DragonCurve_Evaluate(arc, &inst->curve);
        Vector3 tailPos = VFX_DragonCurve_Evaluate(arc - 2.4f * inst->sizeScale, &inst->curve);
        if (inst->modelHandle >= 0) {
            VFXModel_GetBoneWorldPos(inst->modelHandle, "head", &headPos, NULL);
            VFXModel_GetBoneWorldPos(inst->modelHandle, "tail_06", &tailPos, NULL);
        }
        Vector3 headVel = (dt > 1e-4f)
            ? Vector3Scale(Vector3Subtract(headPos, inst->prevHeadPos), 1.0f / dt)
            : Vector3Subtract(VFX_DragonCurve_Evaluate(arc + 0.25f, &inst->curve), headPos);
        if (revStart < 0.75f) {
            VFX_DragonQi_UpdateMotionWake(inst->wakeHandle, headPos, headVel);
            inst->prevHeadPos = headPos;
        }
        if (inst->sparkTimer >= MVBV_SPARK_PERIOD && revStart < 0.75f) {
            inst->sparkTimer = 0.0f;
            Vector3 midPos = Vector3Lerp(headPos, tailPos, 0.45f);
            VFX_DragonQi_EmitWakeSparks(midPos, headVel, 0.80f * inst->sizeScale, 4);
            VFX_DragonQi_EmitWakeSparks(tailPos, headVel, 0.76f * inst->sizeScale, 4);
            VFXLight_Spawn(headPos, (Color){ 255, 212, 92, 255 }, 2.4f * inst->sizeScale, 0.14f, VFX_PRIORITY_LOW); // lint: allow-color
        }

        /* Exact 1.0s sanctuary heartbeat ticks (skip redundant pulse on final exit frame) */
        if (inst->tickTimer >= 1.0f) {
            inst->tickTimer -= 1.0f;
            float rad = MVBV_RADIUS * inst->sizeScale;

            /* Ally mana regen + haste inside zone */
            const Agent *owner = Entity_GetAgent(inst->ownerAgentId);
            if (owner && Vector3Distance(owner->position, inst->center) <= rad) {
                Entity_RestoreMana(inst->ownerAgentId, 7.0f);
                Entity_AddModifier(inst->ownerAgentId, 1.25f, 1.2f);
            }

            /* Enemies inside zone suffer armor break + Long Ấn */
            int targets[12];
            int cnt = Entity_GetNearbyTargets(inst->center, rad, targets, 12);
            for (int k = 0; k < cnt; k++) {
                int tid = targets[k];
                if (tid == inst->ownerAgentId || !Entity_CanDamageTarget(inst->ownerAgentId, tid)) continue;
                Entity_ApplyStatus(tid, STATUS_VULNERABLE, 0.20f, 1.5f, inst->ownerAgentId);
                VoHoc_ApplyDragonMark(inst->ownerAgentId, tid, 1);
            }

            if (inst->elapsed < MVBV_DURATION - 0.35f) {
                VFX_RaymarchShockwaveConfig pulseRing = VFX_RaymarchShockwave_DefaultConfig();
                pulseRing.position           = (Vector3){ inst->center.x, inst->center.y + 0.16f, inst->center.z };
                pulseRing.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
                pulseRing.shape              = VFX_RAYMARCH_SHOCK_GROUND_RING;
                pulseRing.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
                pulseRing.scale              = 0.88f * inst->sizeScale;
                pulseRing.duration           = 0.74f;
                pulseRing.exposure           = 0.88f;
                pulseRing.smokeDensity       = 0.0f;
                pulseRing.refractionStrength = 0.45f;
                pulseRing.maxSteps           = 18;
                pulseRing.enableLight        = false;
                VFX_ComposeRaymarchShockwave(&pulseRing);
                VFXLight_Spawn((Vector3){ inst->center.x, inst->center.y + 0.8f, inst->center.z },
                               (Color){ 255, 212, 92, 255 }, 3.2f * inst->sizeScale, 0.22f, VFX_PRIORITY_LOW); // lint: allow-color
            }
        }

        /* Soft closing spherical dome dissipation as the dragon dissolves */
        if (!inst->closing && inst->elapsed >= MVBV_DURATION - MVBV_DISSOLVE_SECS) {
            inst->closing = true;
            VFX_DragonQi_EndMotionWake(&inst->wakeHandle, false);
            VFX_RaymarchShockwaveConfig closeDome = VFX_RaymarchShockwave_DefaultConfig();
            closeDome.position           = (Vector3){ inst->center.x, inst->center.y + 1.05f, inst->center.z };
            closeDome.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
            closeDome.shape              = VFX_RAYMARCH_SHOCK_SPHERE_DOME;
            closeDome.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
            closeDome.scale              = 0.72f * inst->sizeScale;
            closeDome.duration           = MVBV_DISSOLVE_SECS + 0.10f;
            closeDome.exposure           = 0.74f;
            closeDome.smokeDensity       = 0.0f;
            closeDome.refractionStrength = 0.35f;
            closeDome.maxSteps           = 18;
            closeDome.enableLight        = false;
            VFX_ComposeRaymarchShockwave(&closeDome);
        }

        if (inst->elapsed >= MVBV_DURATION) ReleaseMatVan(inst);
    }
}

void DrawGltbcMatVanBatVuSkill(void) { }

void UnloadGltbcMatVanBatVuSkill(void)
{
    for (int i = 0; i < MAX_MVBV_INST; i++) ReleaseMatVan(&s_inst[i]);
}
