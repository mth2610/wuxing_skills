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

/* Long Chiến Vu Dã — `phi_long_toan_chuong` Horizontal Corkscrew Drill + Co-Rotating Twin Golden Dragons.
 * Keyframes measured directly from `phi_long_toan_chuong` (dur=2.500s in humanoid_anims.glb),
 * played via Skill_RequestAnimExact(..., LCVD_ANIM_SECS) so clip normalized time u == elapsed / LCVD_ANIM_SECS:
 *   u=0.00..0.14 (0.00..0.175s): low coiled crouch on anchor (HipsY=0.69m)
 *   u=0.14..0.24 (0.175..0.30s): explosive horizontal Superman leap (HipsY->1.65m); twin dragons ignite on L/R flanks
 *   u=0.24..0.57 (0.30..0.71s):  +720 deg (2 full revolutions) horizontal barrel-roll corkscrew along +dir;
 *                                both dragons spin +720 deg in 1:1 phase lock wrapped right around the spinning body!
 *   u=0.57..0.64 (0.71..0.80s):  finisher right-palm thrust (RH Z=+1.11m) launches both dragons forward into detonation!
 *   u=0.64..0.76 (0.80..0.95s):  clean landing crouch slide while dragons dissolve head -> tail
 *   u=0.76..1.00 (0.95..1.25s):  heroic stand-up recovery
 */
#define MAX_LCVD_INST       3
#define LCVD_SPINE_BONES    24
#define LCVD_BASE_SCALE     0.34f
#define LCVD_ANIM_SECS      1.95f
#define LCVD_TAKEOFF_U      0.14f
#define LCVD_SPIN_START_U   0.24f
#define LCVD_SPIN_END_U     0.57f
#define LCVD_FINISHER_U     0.62f
#define LCVD_LAND_U         0.76f
#define LCVD_DISSOLVE_SECS  0.44f
#define LCVD_HELIX_RADIUS   0.88f
#define LCVD_HIT_RADIUS     2.15f
#define LCVD_DRILL_RADIUS   1.85f
#define LCVD_SPARK_PERIOD   0.028f

typedef struct {
    Vector3 origin;       /* Caster launch ground anchor */
    Vector3 dir;
    Vector3 right;
    float   groundY;
    float   scale;
    float   spinStartZ;   /* Forward distance where +720 deg barrel roll begins */
    float   spinDistZ;    /* Forward distance covered across the +720 deg barrel roll */
    float   totalZ;       /* Total forward distance to finisher convergence */
    float   helixRadius;  /* Twin-dragon orbital radius hugging spinning body */
    float   omegaZ;       /* Radians per meter of Z across spinDistZ (4*PI / spinDistZ) */
    float   arcScale;     /* ds/dz across the twin helix -> exact uniform 24-bone spacing */
    float   phase0;       /* 0.0f = Left flank (co-rotates w/ L shoulder), PI = Right flank (R shoulder) */
    bool    impacted;
    float   impactArc;
} LongChienSpiralCurve;

typedef struct {
    bool                 active;
    bool                 tookOff;
    bool                 dragonsSpawned;
    bool                 impacted;
    bool                 poseActive;
    bool                 poseReleased;
    int                  ownerAgentId;
    int                  modelHandles[2];
    MotionFieldHandle    wakeHandles[2];
    LongChienSpiralCurve curves[2];
    Vector3              anchor;
    Vector3              dir;
    Vector3              right;
    Vector3              prevHeadPos[2];
    float                yaw;
    float                spinStartZ;
    float                spinDistZ;
    float                landGlideZ;
    float                surgeExtraZ;
    float                headArc;
    float                elapsed;
    float                impactTime;
    float                sparkTimer;
    float                damage;
    float                sizeScale;
    int                  drillHitIds[12];
    int                  drillHitCount;
} LongChienInst;

static LongChienInst s_inst[MAX_LCVD_INST];
static int           s_skillIndex = -1;

SKILL_EMPTY_PROJECTILE_API(GltbcLongChienVuDa)

/* Measured barrel-roll progress (0 -> 1 over u=0.24..0.57 matching phi_long_toan_chuong's +720 deg roll_Z) */
static float EvalCorkscrewRollFrac(float u)
{
    float k = Clamp((u - LCVD_SPIN_START_U) / (LCVD_SPIN_END_U - LCVD_SPIN_START_U), 0.0f, 1.0f);
    float kp = powf(k, 1.12f);
    return kp * kp * (3.0f - 2.0f * kp);
}

/* Twin co-rotating barrel-roll helix around the character's horizontal flight axis (+dir):
 *   right = -cos(theta) * R, up = +sin(theta) * R -> exact match with phi_long_toan_chuong +roll_Z!
 *   - Before spinStartZ: smoothly runs straight along Left/Right flanks (zero slope kink at spinStartZ)
 *   - Across [spinStartZ, spinStartZ + spinDistZ]: +720 deg twin corkscrew locked 1:1 with character spin
 *   - Past spinStartZ + spinDistZ: tightens into twin finisher spearhead slamming into target! */
static Vector3 LongChienSpiral_Evaluate(float s, void *userData)
{
    const LongChienSpiralCurve *c = (const LongChienSpiralCurve *)userData;
    if (!c) return (Vector3){ 0.0f, 1.65f, 0.0f };

    float sc = (c->scale > 0.05f) ? c->scale : 1.0f;
    float z  = s / fmaxf(c->arcScale, 0.5f);

    float theta = c->phase0;
    float rad   = c->helixRadius;
    float yAxis = 1.66f * sc;

    if (z <= c->spinStartZ) {
        /* Lead-in straight flanking approach into the corkscrew (C1 continuous at z == spinStartZ) */
        float leadU = Clamp((z + 1.0f) / fmaxf(c->spinStartZ + 1.0f, 0.5f), 0.0f, 1.0f);
        yAxis = Lerp(1.22f * sc, 1.68f * sc, leadU * leadU * (3.0f - 2.0f * leadU));
    } else if (z <= c->spinStartZ + c->spinDistZ) {
        /* Core +720 deg (4*PI) horizontal twin-dragon corkscrew wrapping around spinning body */
        float dz = z - c->spinStartZ;
        float uS = dz / fmaxf(c->spinDistZ, 0.5f);
        theta = c->phase0 + dz * c->omegaZ;
        /* Match phi_long_toan_chuong's real aerial HipsY curve (1.68 -> 1.88 -> 1.56) */
        yAxis = (1.68f + 0.18f * sinf(uS * PI) - 0.12f * uS) * sc;
    } else {
        /* Post-spin finisher palm surge: tighten radius & converge straight onto impact point */
        float overZ = z - (c->spinStartZ + c->spinDistZ);
        float surgeSpan = fmaxf(c->totalZ - (c->spinStartZ + c->spinDistZ), 0.6f);
        float uF = Clamp(overZ / surgeSpan, 0.0f, 1.0f);
        float sm = uF * uF * (3.0f - 2.0f * uF);
        theta = c->phase0 + 4.0f * PI + overZ * (c->omegaZ * 0.35f);
        rad   = Lerp(c->helixRadius, 0.24f * sc, sm);
        yAxis = Lerp(1.56f * sc, 1.24f * sc, sm);
    }

    float impactRise = 0.0f;
    if (c->impacted && s > c->impactArc - 0.25f) {
        impactRise = fmaxf(0.0f, s - (c->impactArc - 0.25f)) * 0.35f;
    }

    float rt = -cosf(theta) * rad;
    float up =  sinf(theta) * rad;

    Vector3 p = Vector3Add(c->origin, Vector3Scale(c->dir, z));
    p = Vector3Add(p, Vector3Scale(c->right, rt));
    float gY = MapManager_GetGroundHeightAt(p.x, p.z);
    p.y = fmaxf(gY + yAxis + up + impactRise, gY + 0.38f * sc);
    return p;
}

static void ClearLongChienPose(LongChienInst *inst, bool snapToGround)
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

static void ReleaseLongChien(LongChienInst *inst)
{
    if (!inst) return;
    ClearLongChienPose(inst, true);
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

static void SpawnTwinSpinDragons(LongChienInst *inst)
{
    if (inst->dragonsSpawned) return;
    inst->dragonsSpawned = true;

    Color flameBody = (Color){ 242, 188, 62, 255 }; // lint: allow-color
    Color flameGlow = (Color){ 250, 190, 42, 255 }; // lint: allow-color
    int asset = VFX_DragonQi_GetAsset();
    float sc  = inst->sizeScale;

    for (int j = 0; j < 2; j++) {
        Vector3 initPos = LongChienSpiral_Evaluate(inst->headArc, &inst->curves[j]);
        inst->prevHeadPos[j] = initPos;

        if (asset >= 0) {
            VFXModelSpawnParams mp = { 0 };
            mp.position      = initPos;
            mp.scale         = LCVD_BASE_SCALE * sc;
            mp.loop          = true;
            mp.lifetime      = (LCVD_ANIM_SECS - inst->elapsed) + LCVD_DISSOLVE_SECS + 0.16f;
            mp.fadeInTime    = 0.05f;
            mp.fadeOutTime   = LCVD_DISSOLVE_SECS * 0.85f;
            mp.style         = VFX_MODEL_STYLE_QI_SPIRIT;
            mp.tint          = flameBody;
            mp.glowColor     = flameGlow;
            mp.glowIntensity = 2.25f;
            mp.opacity       = 0.85f;
            inst->modelHandles[j] = VFXModel_Spawn(asset, &mp);
            if (inst->modelHandles[j] >= 0) {
                VFXModel_SetSpineReveal(inst->modelHandles[j], 0.0f, 0.16f);
                VFXModel_SetSpinePathOverride(inst->modelHandles[j], LCVD_SPINE_BONES,
                                              inst->headArc, LCVD_BASE_SCALE * sc,
                                              1.70f, 0.42f, LongChienSpiral_Evaluate, &inst->curves[j]);
            }
        }

        /* Twin co-rotating helical MotionWakes sweep embers into a spinning golden drill vortex */
        inst->wakeHandles[j] = VFX_DragonQi_CreateMotionWake(2.05f * sc,
                                                             (LCVD_ANIM_SECS * LCVD_FINISHER_U - inst->elapsed) + 0.12f,
                                                             0.82f, 10.5f);
        VFX_DragonQi_UpdateMotionWake(inst->wakeHandles[j], initPos, Vector3Scale(inst->dir, 14.0f));
    }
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
    float gY       = MapManager_GetGroundHeightAt(anchor.x, anchor.z);
    anchor.y       = gY;

    Vector3 dir = Vector3Subtract(target, anchor);
    dir.y = 0.0f;
    float d = Vector3Length(dir);
    dir = (d < 0.01f) ? (Vector3){ 0.0f, 0.0f, 1.0f } : Vector3Scale(dir, 1.0f / d);

    /* Exact-timed horizontal aerial barrel-roll spiral palm (`phi_long_toan_chuong`) */
    Skill_RequestAnimExact(agentId, "phi_long_toan_chuong", LCVD_ANIM_SECS);
    float yaw = atan2f(dir.x, dir.z);
    Entity_SetFacingYaw(agentId, yaw);

    /* Forward travel distances:
     *   spinStartZ (0.65m): leap launch into horizontal pose (u=0.14..0.24)
     *   spinDistZ  (3.8..7.2m): +720 deg twin-dragon corkscrew drill (u=0.24..0.57)
     *   landGlideZ (0.75m): gentle landing momentum slide (u=0.57..0.76)
     *   surgeExtraZ (1.45m): twin dragons burst past finisher palm (u=0.57..0.62) into target! */
    float desiredRange = Clamp(d, 4.6f * scale, 9.4f * scale);
    float spinStartZ   = 0.65f * scale;
    float surgeExtraZ  = 1.45f * scale;
    float spinDistZ    = fmaxf(desiredRange - spinStartZ - surgeExtraZ, 3.0f * scale);
    float landGlideZ   = 0.72f * scale;
    float totalZ       = spinStartZ + spinDistZ + surgeExtraZ;

    LongChienInst *inst = &s_inst[slot];
    *inst = (LongChienInst){ 0 };
    inst->active       = true;
    inst->ownerAgentId = agentId;
    inst->modelHandles[0] = inst->modelHandles[1] = -1;
    inst->anchor       = anchor;
    inst->dir          = dir;
    inst->right        = (Vector3){ -dir.z, 0.0f, dir.x };
    inst->yaw          = yaw;
    inst->spinStartZ   = spinStartZ;
    inst->spinDistZ    = spinDistZ;
    inst->landGlideZ   = landGlideZ;
    inst->surgeExtraZ  = surgeExtraZ;
    inst->damage       = baseDmg * lvlMult;
    inst->sizeScale    = scale;

    float helixR   = LCVD_HELIX_RADIUS * scale;
    float omegaZ   = (4.0f * PI) / fmaxf(spinDistZ, 1.0f);
    float arcScale = sqrtf(1.0f + (helixR * omegaZ) * (helixR * omegaZ));
    inst->headArc  = (0.35f * scale) * arcScale;

    for (int j = 0; j < 2; j++) {
        inst->curves[j].origin      = anchor;
        inst->curves[j].dir         = dir;
        inst->curves[j].right       = inst->right;
        inst->curves[j].groundY     = gY;
        inst->curves[j].scale       = scale;
        inst->curves[j].spinStartZ  = spinStartZ;
        inst->curves[j].spinDistZ   = spinDistZ;
        inst->curves[j].totalZ      = totalZ;
        inst->curves[j].helixRadius = helixR;
        inst->curves[j].omegaZ      = omegaZ;
        inst->curves[j].arcScale    = arcScale;
        inst->curves[j].phase0      = (j == 0) ? 0.0f : PI;
    }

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
        float u  = Clamp(inst->elapsed / LCVD_ANIM_SECS, 0.0f, 1.0f);
        float sc = inst->sizeScale;

        /* 1. Drive caster forward along the corkscrew flight axis via Skill_SetAgentPoseOverride
         *    so BOTH sandbox_core.c (player->position) and game_screen.c move the character
         *    together with the 2 co-rotating dragons! */
        const Agent *owner = Entity_GetAgent(inst->ownerAgentId);
        float charZ = 0.0f;
        if (u <= LCVD_TAKEOFF_U) {
            charZ = 0.0f;
        } else if (u <= LCVD_SPIN_START_U) {
            float a = Clamp((u - LCVD_TAKEOFF_U) / (LCVD_SPIN_START_U - LCVD_TAKEOFF_U), 0.0f, 1.0f);
            charZ = inst->spinStartZ * (a * a * (3.0f - 2.0f * a));
        } else if (u <= LCVD_SPIN_END_U) {
            charZ = inst->spinStartZ + inst->spinDistZ * EvalCorkscrewRollFrac(u);
        } else if (u <= LCVD_LAND_U) {
            float l = Clamp((u - LCVD_SPIN_END_U) / (LCVD_LAND_U - LCVD_SPIN_END_U), 0.0f, 1.0f);
            float easeOut = 1.0f - (1.0f - l) * (1.0f - l);
            charZ = inst->spinStartZ + inst->spinDistZ + inst->landGlideZ * easeOut;
        } else {
            charZ = inst->spinStartZ + inst->spinDistZ + inst->landGlideZ;
        }

        float actualCharZ = charZ;
        if (!inst->poseReleased) {
            if (!owner || !owner->active) {
                ClearLongChienPose(inst, false);
            } else if (u < LCVD_LAND_U) {
                Vector3 desiredPos = Vector3Add(inst->anchor, Vector3Scale(inst->dir, charZ));
                float gY = MapManager_GetGroundHeightAt(desiredPos.x, desiredPos.z);
                desiredPos.y = gY;
                MapManager_ResolveCollision(&desiredPos, 0.35f, 0.45f, &gY);
                desiredPos.y = gY;

                SkillAgentPoseOverride pose = {
                    .active       = true,
                    .overridePos  = true,
                    .position     = desiredPos,
                    .yawRadians   = inst->yaw,
                    .pitchRadians = 0.0f,
                    .rollRadians  = 0.0f,
                    .pivotY       = 0.90f,
                };
                Skill_SetAgentPoseOverride(inst->ownerAgentId, &pose);
                Entity_SetPosition(inst->ownerAgentId, desiredPos);
                Entity_SetFacingYaw(inst->ownerAgentId, inst->yaw);
                inst->poseActive = true;
                actualCharZ = Vector3DotProduct(Vector3Subtract(desiredPos, inst->anchor), inst->dir);
            } else {
                ClearLongChienPose(inst, true);
            }
        }

        /* 2. Takeoff burst at exact crouch-release frame (u=0.14) */
        if (!inst->tookOff && u >= LCVD_TAKEOFF_U) {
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
            VFX_DragonQi_EmitWakeSparks(footPos, inst->dir, 0.95f * sc, 12);
            SpawnTwinSpinDragons(inst);
        }

        /* 3. Update twin co-rotating dragons locked 1:1 with character's +720 deg corkscrew */
        if (inst->dragonsSpawned) {
            float arcScale = inst->curves[0].arcScale;
            float revStart = 0.0f;
            float revEnd   = Clamp(0.16f + ((u - LCVD_TAKEOFF_U) / 0.18f) * 0.84f, 0.16f, 1.0f);
            float jawOpen  = 0.48f;

            if (!inst->impacted) {
                float headZ;
                if (u <= LCVD_SPIN_START_U) {
                    /* Emerge along Left/Right flanks leading ahead of horizontal takeoff */
                    float a = Clamp((u - LCVD_TAKEOFF_U) / (LCVD_SPIN_START_U - LCVD_TAKEOFF_U), 0.0f, 1.0f);
                    headZ = Lerp(0.35f * sc, actualCharZ + 0.85f * sc, a * a * (3.0f - 2.0f * a));
                } else if (u <= LCVD_SPIN_END_U) {
                    /* Exact 1:1 phase lock: roaring dragon heads ride right at the spinning fighter's leading palm */
                    headZ = actualCharZ + 0.85f * sc;
                    jawOpen = 0.56f;
                } else {
                    /* Finisher palm thrust (u=0.57..0.62): twin dragons surge forward past palm into target */
                    float f = Clamp((u - LCVD_SPIN_END_U) / (LCVD_FINISHER_U - LCVD_SPIN_END_U), 0.0f, 1.0f);
                    headZ = (inst->spinStartZ + inst->spinDistZ + 0.85f * sc) +
                            (inst->surgeExtraZ - 0.30f * sc) * (0.40f * f + 0.60f * f * f);
                    jawOpen = 0.68f;
                }
                inst->headArc = headZ * arcScale;
            } else {
                float pt  = Clamp((inst->elapsed - inst->impactTime) / LCVD_DISSOLVE_SECS, 0.0f, 1.0f);
                float inv = 1.0f - pt;
                inst->headArc = inst->curves[0].impactArc + (2.0f * sc) * arcScale * 0.45f * (1.0f - inv * inv);
                revStart = pt;
                jawOpen  = 0.74f;
                if (pt >= 1.0f) {
                    for (int j = 0; j < 2; j++) {
                        if (inst->modelHandles[j] >= 0) {
                            VFXModel_Kill(inst->modelHandles[j]);
                            inst->modelHandles[j] = -1;
                        }
                    }
                }
            }

            Vector3 centerHead = { 0 };
            Vector3 headPos[2];
            Vector3 tailPos[2];
            Vector3 headVel[2];
            for (int j = 0; j < 2; j++) {
                if (inst->modelHandles[j] >= 0) {
                    VFXModel_SetSpineReveal(inst->modelHandles[j], revStart, revEnd);
                    VFXModel_SetSpinePathOverride(inst->modelHandles[j], LCVD_SPINE_BONES,
                                                  inst->headArc, LCVD_BASE_SCALE * sc,
                                                  1.70f, jawOpen, LongChienSpiral_Evaluate, &inst->curves[j]);
                }
                headPos[j] = LongChienSpiral_Evaluate(inst->headArc, &inst->curves[j]);
                tailPos[j] = LongChienSpiral_Evaluate(inst->headArc - 2.2f * sc, &inst->curves[j]);
                if (inst->modelHandles[j] >= 0) {
                    VFXModel_GetBoneWorldPos(inst->modelHandles[j], "head", &headPos[j], NULL);
                    VFXModel_GetBoneWorldPos(inst->modelHandles[j], "tail_06", &tailPos[j], NULL);
                }
                headVel[j] = (dt > 1e-4f)
                    ? Vector3Scale(Vector3Subtract(headPos[j], inst->prevHeadPos[j]), 1.0f / dt)
                    : Vector3Scale(inst->dir, 18.0f);
                if (!inst->impacted) {
                    VFX_DragonQi_UpdateMotionWake(inst->wakeHandles[j], headPos[j], headVel[j]);
                    inst->prevHeadPos[j] = headPos[j];
                }
                centerHead = Vector3Add(centerHead, Vector3Scale(headPos[j], 0.5f));
            }

            if (!inst->impacted) {
                inst->sparkTimer += dt;
                if (inst->sparkTimer >= LCVD_SPARK_PERIOD) {
                    inst->sparkTimer = 0.0f;
                    for (int j = 0; j < 2; j++) {
                        Vector3 midPos = Vector3Lerp(headPos[j], tailPos[j], 0.48f);
                        VFX_DragonQi_EmitWakeSparks(midPos, headVel[j], 0.80f * sc, 3);
                        VFX_DragonQi_EmitWakeSparks(tailPos[j], headVel[j], 0.76f * sc, 3);
                    }
                    VFXLight_Spawn(centerHead, (Color){ 255, 212, 92, 255 }, 2.7f * sc, 0.09f, VFX_PRIORITY_LOW); // lint: allow-color
                }

                /* Mid-drill piercing hits during the +720 deg corkscrew (40% dmg + gentle carry forward) */
                if (u >= LCVD_SPIN_START_U && u < LCVD_FINISHER_U) {
                    int nearIds[12];
                    int nearCnt = Entity_GetNearbyTargets(centerHead, LCVD_DRILL_RADIUS * sc, nearIds, 12);
                    for (int k = 0; k < nearCnt; k++) {
                        int tid = nearIds[k];
                        if (tid == inst->ownerAgentId || !Entity_CanDamageTarget(inst->ownerAgentId, tid)) continue;
                        bool seen = false;
                        for (int h = 0; h < inst->drillHitCount; h++) {
                            if (inst->drillHitIds[h] == tid) { seen = true; break; }
                        }
                        if (seen) continue;
                        if (inst->drillHitCount < 12) inst->drillHitIds[inst->drillHitCount++] = tid;
                        Entity_ApplyDamageFrom(tid, inst->ownerAgentId, inst->damage * 0.40f, 0.0f,
                                               Vector3Scale(inst->dir, 1.0f));
                        Entity_ApplyStatus(tid, STATUS_BURN, 11.0f / 3.0f, 3.0f, inst->ownerAgentId);
                        VoHoc_ApplyDragonMark(inst->ownerAgentId, tid, 1);
                        VFX_DragonQi_EmitWakeSparks(centerHead, inst->dir, 0.90f * sc, 8);
                    }
                }

                /* Finisher Palm Detonation (u >= 0.62): twin dragons smash together into target! */
                if (u >= LCVD_FINISHER_U) {
                    inst->impacted   = true;
                    inst->impactTime = inst->elapsed;
                    for (int j = 0; j < 2; j++) {
                        inst->curves[j].impacted  = true;
                        inst->curves[j].impactArc = inst->headArc;
                        VFX_DragonQi_EndMotionWake(&inst->wakeHandles[j], false);
                    }
                    VFX_ComposeDragonSlam(centerHead, sc * 1.08f, false);

                    int targets[12];
                    int cnt = Entity_GetNearbyTargets(centerHead, LCVD_HIT_RADIUS * sc, targets, 12);
                    bool damaged = false;
                    for (int k = 0; k < cnt; k++) {
                        int tid = targets[k];
                        if (tid == inst->ownerAgentId || !Entity_CanDamageTarget(inst->ownerAgentId, tid)) continue;
                        bool hitInDrill = false;
                        for (int h = 0; h < inst->drillHitCount; h++) {
                            if (inst->drillHitIds[h] == tid) { hitInDrill = true; break; }
                        }
                        float dmgFrac = hitInDrill ? 0.60f : 1.00f;
                        Entity_ApplyDamageFrom(tid, inst->ownerAgentId, inst->damage * dmgFrac, 0.0f,
                                               Vector3Scale(inst->dir, 3.2f));
                        if (!hitInDrill) {
                            Entity_ApplyStatus(tid, STATUS_BURN, 11.0f / 3.0f, 3.0f, inst->ownerAgentId);
                            VoHoc_ApplyDragonMark(inst->ownerAgentId, tid, 1);
                        }
                        damaged = true;
                    }
                    PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);
                    if (damaged) {
                        TimeFX_Hitstop(0.048f, 0.08f);
                    }
                }
            }
        }

        if (inst->elapsed >= LCVD_ANIM_SECS && inst->impacted &&
            (inst->elapsed - inst->impactTime) >= LCVD_DISSOLVE_SECS) {
            ReleaseLongChien(inst);
        }
    }
}

void DrawGltbcLongChienVuDaSkill(void) { }

void UnloadGltbcLongChienVuDaSkill(void)
{
    for (int i = 0; i < MAX_LCVD_INST; i++) ReleaseLongChien(&s_inst[i]);
}
