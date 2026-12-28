#include "skills/fire/gltbc_than_long_bai_vi_skill/gltbc_than_long_bai_vi_skill.h"
#include "skills/skill_boilerplate.h"
#include "skills/skill_helper.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "core/composition/visual_composer.h"
#include "core/vfx_model/vfx_model.h"
#include "core/vfx_light.h"
#include "core/wind/wind_system.h"
#include "maps/map_manager.h"
#include "entities/entities.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_TLBV_INST     4
#define TLBV_SPINE_BONES  24
#define TLBV_BASE_SCALE   0.36f
#define TLBV_WHIP_PEAK    0.18f /* Synced to castSecs=0.18s & hurricane_kick whip peak */
#define TLBV_DURATION     0.78f
#define TLBV_SPARK_PERIOD 0.034f

typedef struct {
    bool                active;
    bool                whipFired;
    int                 ownerAgentId;
    int                 modelHandle;
    MotionFieldHandle   wakeHandle;
    VFX_DragonCurveSpec curve;
    Vector3             prevHeadPos;
    float               elapsed;
    float               sparkTimer;
    float               sizeScale;
} ThanLongInst;

static ThanLongInst s_inst[MAX_TLBV_INST];
static int          s_skillIndex = -1;

SKILL_EMPTY_PROJECTILE_API(GltbcThanLongBaiVi)

static void ReleaseThanLong(ThanLongInst *inst)
{
    if (!inst) return;
    if (inst->modelHandle >= 0) { VFXModel_Kill(inst->modelHandle); inst->modelHandle = -1; }
    VFX_DragonQi_EndMotionWake(&inst->wakeHandle, true);
    inst->active = false;
}

static void AbortThanLong(int agentId)
{
    for (int i = 0; i < MAX_TLBV_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) ReleaseThanLong(&s_inst[i]);
    }
}

static bool HasActiveThanLong(int agentId)
{
    for (int i = 0; i < MAX_TLBV_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) return true;
    }
    return false;
}

void InitGltbcThanLongBaiViSkill(int screenWidth, int screenHeight)
{
    (void)screenWidth;
    (void)screenHeight;
    VFX_Fire_Warmup();
    for (int i = 0; i < MAX_TLBV_INST; i++) {
        s_inst[i].active      = false;
        s_inst[i].modelHandle = -1;
    }
    (void)VFX_DragonQi_GetAsset();

    s_skillIndex = Skill_GetIndexByName("GLTBC_THAN_LONG_BAI_VI");
    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_THAN_LONG_BAI_VI");
    if (s_skillIndex >= 0 && def) {
        RegisterSkillManaCost(s_skillIndex, def->mana);
        RegisterSkillCooldown(s_skillIndex, def->cooldown);
        RegisterSkillCastAnimSeconds(s_skillIndex, def->castSecs);
        RegisterSkillAbort(s_skillIndex, AbortThanLong);
        RegisterSkillLifecycleQuery(s_skillIndex, HasActiveThanLong);
    }
}

void CastGltbcThanLongBaiViSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params)
{
    (void)target;
    int slot = -1;
    for (int i = 0; i < MAX_TLBV_INST; i++) {
        if (!s_inst[i].active) { slot = i; break; }
    }
    if (slot < 0) { slot = 0; ReleaseThanLong(&s_inst[0]); }

    float scale = (params.sizeScale > 0.1f) ? params.sizeScale : 1.0f;
    const Agent *owner = Entity_GetAgent(agentId);
    Vector3 center = owner ? owner->position : startPos;
    float gY = MapManager_GetGroundHeightAt(center.x, center.z);
    center.y = gY + 1.05f;

    /* Cleanse CC + Shield + Block + Speed + Mana (Support Slot 6) */
    Skill_RequestAnim(agentId, "hurricane_kick", 0.55f);
    Entity_Cleanse(agentId);
    Entity_AddShield(agentId, 20.0f, 4.0f);
    Entity_AddModifier(agentId, 1.35f, 3.5f);
    Entity_RestoreMana(agentId, 20.0f);

    ThanLongInst *inst = &s_inst[slot];
    *inst = (ThanLongInst){ 0 };
    inst->active       = true;
    inst->ownerAgentId = agentId;
    inst->modelHandle  = -1;
    inst->sizeScale    = scale;

    inst->curve.kind        = VFX_DRAGON_CURVE_ORBIT;
    inst->curve.origin      = center;
    inst->curve.dir         = (Vector3){ 1.0f, 0.0f, 0.0f };
    inst->curve.right       = (Vector3){ 0.0f, 0.0f, 1.0f };
    inst->curve.scale       = scale;
    inst->curve.radius      = 1.85f * scale;
    inst->curve.verAmp      = 0.22f * scale;
    inst->curve.waveSign    = 1.0f;
    inst->curve.phaseOffset = owner ? owner->facingYaw : 0.0f;

    Color flameBody = (Color){ 242, 188, 62, 255 }; // lint: allow-color
    Color flameGlow = (Color){ 250, 190, 42, 255 }; // lint: allow-color

    int asset = VFX_DragonQi_GetAsset();
    if (asset >= 0) {
        VFXModelSpawnParams mp = { 0 };
        mp.position      = center;
        mp.scale         = TLBV_BASE_SCALE * scale;
        mp.loop          = true;
        mp.lifetime      = TLBV_DURATION + 0.1f;
        mp.fadeInTime    = 0.06f;
        mp.fadeOutTime   = 0.26f;
        mp.style         = VFX_MODEL_STYLE_QI_SPIRIT;
        mp.tint          = flameBody;
        mp.glowColor     = flameGlow;
        mp.glowIntensity = 2.25f;
        mp.opacity       = 0.84f;
        inst->modelHandle = VFXModel_Spawn(asset, &mp);
        if (inst->modelHandle >= 0) {
            VFXModel_SetSpineReveal(inst->modelHandle, 0.0f, 0.15f);
            VFXModel_SetSpinePathOverride(inst->modelHandle, TLBV_SPINE_BONES,
                                          0.0f, TLBV_BASE_SCALE * scale,
                                          1.6f, 0.36f, VFX_DragonCurve_Evaluate, &inst->curve);
        }
    }

    inst->prevHeadPos = VFX_DragonCurve_Evaluate(0.0f, &inst->curve);
    inst->wakeHandle  = VFX_DragonQi_CreateMotionWake(2.2f * scale, TLBV_DURATION * 0.78f, 0.78f, 9.5f);
    VFX_DragonQi_UpdateMotionWake(inst->wakeHandle, inst->prevHeadPos, (Vector3){ 0.0f, 0.5f, 12.0f });

    /* Immediate cleanse & golden protective dome */
    {
        VFX_RaymarchShockwaveConfig dome = VFX_RaymarchShockwave_DefaultConfig();
        dome.position           = center;
        dome.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
        dome.shape              = VFX_RAYMARCH_SHOCK_SPHERE_DOME;
        dome.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
        dome.scale              = 0.66f * scale;
        dome.duration           = 0.56f;
        dome.exposure           = 0.98f;
        dome.smokeDensity       = 0.0f;
        dome.refractionStrength = 0.88f;
        dome.maxSteps           = 20;
        VFX_ComposeRaymarchShockwave(&dome);
        VFX_ComposeEmberBurst(center, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_HOLY, 0.68f * scale, 0.55f);
    }
    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
}

void UpdateGltbcThanLongBaiViSkill(float dt, Vector3 enemyPos, float enemyRadius)
{
    (void)enemyPos;
    (void)enemyRadius;

    for (int i = 0; i < MAX_TLBV_INST; i++) {
        ThanLongInst *inst = &s_inst[i];
        if (!inst->active) continue;

        inst->elapsed    += dt;
        inst->sparkTimer += dt;
        const Agent *owner = Entity_GetAgent(inst->ownerAgentId);
        if (owner) {
            float gY = MapManager_GetGroundHeightAt(owner->position.x, owner->position.z);
            inst->curve.origin = (Vector3){ owner->position.x, gY + 1.05f, owner->position.z };
        }

        float t = Clamp(inst->elapsed / TLBV_DURATION, 0.0f, 1.0f);
        float arc = t * 14.8f; /* Fast 360+ degree protective dragon tail whip */
        float revEnd   = Clamp(0.15f + 0.85f * (inst->elapsed / 0.14f), 0.15f, 1.0f);
        float revStart = (t > 0.62f) ? Clamp((t - 0.62f) / 0.38f, 0.0f, 1.0f) : 0.0f;

        if (inst->modelHandle >= 0) {
            VFXModel_SetSpineReveal(inst->modelHandle, revStart, revEnd);
            VFXModel_SetSpinePathOverride(inst->modelHandle, TLBV_SPINE_BONES,
                                          arc, TLBV_BASE_SCALE * inst->sizeScale,
                                          1.6f, 0.46f, VFX_DragonCurve_Evaluate, &inst->curve);
        }

        /* Exact hurricane_kick whip peak (0.18s): ground radial tail-whip shockwave + wind blast */
        if (!inst->whipFired && inst->elapsed >= TLBV_WHIP_PEAK) {
            inst->whipFired = true;
            float gY = MapManager_GetGroundHeightAt(inst->curve.origin.x, inst->curve.origin.z);
            Vector3 gp = { inst->curve.origin.x, gY + 0.16f, inst->curve.origin.z };
            VFX_RaymarchShockwaveConfig whipRing = VFX_RaymarchShockwave_DefaultConfig();
            whipRing.position           = gp;
            whipRing.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
            whipRing.shape              = VFX_RAYMARCH_SHOCK_GROUND_RING;
            whipRing.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
            whipRing.scale              = 0.64f * inst->sizeScale;
            whipRing.duration           = 0.52f;
            whipRing.exposure           = 0.94f;
            whipRing.smokeDensity       = 0.0f;
            whipRing.refractionStrength = 0.72f;
            whipRing.maxSteps           = 18;
            whipRing.enableLight        = false;
            VFX_ComposeRaymarchShockwave(&whipRing);
            Wind_SpawnRadialBlast(inst->curve.origin, 2.8f * inst->sizeScale, 7.5f, 0.22f);
        }

        Vector3 hp = VFX_DragonCurve_Evaluate(arc, &inst->curve);
        Vector3 tp = VFX_DragonCurve_Evaluate(fmaxf(arc - 2.2f * inst->sizeScale, 0.0f), &inst->curve);
        if (inst->modelHandle >= 0) {
            VFXModel_GetBoneWorldPos(inst->modelHandle, "head", &hp, NULL);
            VFXModel_GetBoneWorldPos(inst->modelHandle, "tail_06", &tp, NULL);
        }
        Vector3 headVel = (dt > 1e-4f)
            ? Vector3Scale(Vector3Subtract(hp, inst->prevHeadPos), 1.0f / dt)
            : Vector3Subtract(VFX_DragonCurve_Evaluate(arc + 0.30f, &inst->curve), hp);
        if (revStart < 0.75f) {
            VFX_DragonQi_UpdateMotionWake(inst->wakeHandle, hp, headVel);
            inst->prevHeadPos = hp;
        } else {
            VFX_DragonQi_EndMotionWake(&inst->wakeHandle, false);
        }

        if (inst->sparkTimer >= TLBV_SPARK_PERIOD && revStart < 0.75f) {
            inst->sparkTimer = 0.0f;
            Vector3 midPos = Vector3Lerp(hp, tp, 0.45f);
            VFX_DragonQi_EmitWakeSparks(midPos, headVel, 0.86f * inst->sizeScale, 4);
            VFX_DragonQi_EmitWakeSparks(tp, headVel, 0.82f * inst->sizeScale, 4);
            VFXLight_Spawn(hp, (Color){ 255, 212, 92, 255 }, 2.4f * inst->sizeScale, 0.10f, VFX_PRIORITY_LOW); // lint: allow-color
        }

        if (inst->elapsed >= TLBV_DURATION) ReleaseThanLong(inst);
    }
}

void DrawGltbcThanLongBaiViSkill(void) { }

void UnloadGltbcThanLongBaiViSkill(void)
{
    for (int i = 0; i < MAX_TLBV_INST; i++) ReleaseThanLong(&s_inst[i]);
}
