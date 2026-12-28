#include "skills/fire/gltbc_kien_long_tai_dien_skill/gltbc_kien_long_tai_dien_skill.h"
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

/* Kiến Long Tại Điền — Flip Back Kick -> Ground Crack -> Vertical Sky-Erupt -> Straight-Down Slam.
 * Synced 1:1 with `flip_kick` (dur=2.017s in humanoid_anims.glb) via Skill_RequestAnimExact(0.92s):
 *   0.00..0.34s (u=0.00..0.37): step-in & launch into backflip kick
 *   0.34s       (u=0.37):       earth cracks open ahead of kick (radial molten cracks + flying rocks)
 *   0.36..0.82s (u=0.39..0.89): flash upward kick (u=0.45..0.55) launches dragon straight up to +7.3m sky
 *                               (Hit 1 at 0.44s: 40% dmg + Armor Break Vulnerable + Burn + Dragon Mark)
 *   0.82..0.94s (u=0.89..1.00): caster lands in low crouch while dragon whips 180 deg at +7.3m sky zenith
 *   0.94..1.20s:                accelerating straight-down vertical meteor plunge back into the ground
 *   1.20s:                      heavy slam impact (Hit 2: 60% dmg + knockback + wider cracks + flying rocks!)
 *   1.20..1.56s:                dragon body & tail plunge into the shattered crater, dissolving head -> tail
 */
#define MAX_KLTD_INST      4
#define KLTD_SPINE_BONES   24
#define KLTD_BASE_SCALE    0.40f
#define KLTD_ANIM_SECS     0.92f
#define KLTD_CRACK_TIME    0.34f
#define KLTD_ERUPT_TIME    0.36f
#define KLTD_BREACH_HIT    0.44f /* Synced to flip_kick upward flash-kick apex (u=0.48) */
#define KLTD_ZENITH_TIME   0.82f
#define KLTD_PLUNGE_START  0.94f
#define KLTD_SLAM_TIME     1.20f
#define KLTD_DISSOLVE      0.36f
#define KLTD_HIT_RADIUS    2.15f
#define KLTD_SPARK_PERIOD  0.028f

typedef struct {
    Vector3 origin;     /* Field center on ground */
    Vector3 dir;
    Vector3 right;
    float   groundY;
    float   scale;
    float   waveSign;
    float   alpha;      /* ~4.9 deg horizontal tilt so Bishop upRef never gimbal-flips */
    float   rTop;       /* Overhead 180-deg turnaround radius */
    float   yTopBase;   /* Base height of overhead loop */
    float   ySeam;      /* Exact seam height between vertical pillars and overhead loop */
    float   yStart;     /* Underground spawn Y offset */
    float   hAsc;       /* Arc length from underground up to top-loop entry */
    float   lTop;       /* Arc length across overhead turnaround */
    float   hPlunge;    /* Arc length from top-loop exit straight down to ground */
    float   sTopEnd;    /* hAsc + lTop */
    float   sImpact;    /* hAsc + lTop + hPlunge */
} KienLongSkyCurve;

typedef struct {
    bool              active;
    bool              cracked;
    bool              dragonSpawned;
    bool              breachHitFired;
    bool              zenithFired;
    bool              slammed;
    int               ownerAgentId;
    int               modelHandle;
    int               eruptCrackHandle;
    int               slamCrackHandle;
    MotionFieldHandle wakeHandle;
    KienLongSkyCurve  skyCurve;
    Vector3           fieldPoint;
    Vector3           dir;
    Vector3           prevHeadPos;
    float             headArc;
    float             elapsed;
    float             sparkTimer;
    float             damage;
    float             sizeScale;
    int               breachHitIds[12];
    int               breachHitCount;
} KienLongInst;

static KienLongInst s_inst[MAX_KLTD_INST];
static int          s_skillIndex = -1;

SKILL_EMPTY_PROJECTILE_API(GltbcKienLongTaiDien)

static void KienLongSky_Build(KienLongSkyCurve *c, Vector3 origin, Vector3 dir, float groundY, float scale, float waveSign)
{
    c->origin   = origin;
    c->dir      = dir;
    c->right    = (Vector3){ -dir.z, 0.0f, dir.x };
    c->groundY  = groundY;
    c->scale    = scale;
    c->waveSign = waveSign;

    c->alpha    = 0.085f; /* ~4.9 deg -> |T_horiz|=0.085 > 0.05 everywhere (zero Bishop-frame flip) */
    c->rTop     = 0.78f * scale;
    c->yTopBase = 6.50f * scale;
    c->yStart   = -0.95f * scale;
    float sa    = sinf(c->alpha);
    float ca    = cosf(c->alpha);
    c->ySeam    = c->yTopBase - c->rTop * sa;
    c->hAsc     = (c->ySeam - c->yStart) / ca;
    c->lTop     = (PI + 2.0f * c->alpha) * c->rTop;
    c->hPlunge  = (c->ySeam - 0.06f) / ca;
    c->sTopEnd  = c->hAsc + c->lTop;
    c->sImpact  = c->sTopEnd + c->hPlunge;
}

/* C1-continuous (0.004 deg seam continuity):
 *   s in [0, hAsc]:        vertical skyward eruption from underground with tight rising spiral
 *   s in [hAsc, sTopEnd]:  180-deg overhead sky turnaround at +7.3m zenith
 *   s > sTopEnd:           straight-down vertical meteor plunge right back onto fieldPoint! */
static Vector3 KienLongSky_Evaluate(float s, void *userData)
{
    const KienLongSkyCurve *c = (const KienLongSkyCurve *)userData;
    if (!c) return (Vector3){ 0.0f, 1.5f, 0.0f };

    float sc = (c->scale > 0.05f) ? c->scale : 1.0f;
    float sa = sinf(c->alpha);
    float ca = cosf(c->alpha);
    float fwd, rt, yOff;

    if (s < 0.0f) {
        float f0 = -c->rTop * ca + c->hAsc * sa;
        fwd  = f0 - s * sa;
        rt   = 0.0f;
        yOff = c->yStart + s * ca;
    } else if (s <= c->hAsc) {
        float u   = s / fmaxf(c->hAsc, 0.1f);
        float sPi = sinf(u * PI);
        float we  = sPi * sPi; /* zero value & zero slope at s=0 and s=hAsc */
        float rem = c->hAsc - s;
        fwd  = -c->rTop * ca + rem * sa + cosf(u * 2.0f * PI) * 0.16f * sc * we;
        rt   = sinf(u * 2.0f * PI) * 0.28f * sc * we * c->waveSign;
        yOff = c->ySeam - rem * ca;
    } else if (s <= c->sTopEnd) {
        float th  = -c->alpha + (s - c->hAsc) / fmaxf(c->rTop, 0.1f);
        float uT  = (s - c->hAsc) / fmaxf(c->lTop, 0.1f);
        float sPi = sinf(uT * PI);
        fwd  = -c->rTop * cosf(th);
        rt   = 0.20f * sc * (sPi * sPi) * c->waveSign;
        yOff = c->yTopBase + c->rTop * sinf(th);
    } else {
        float ds  = s - c->sTopEnd;
        float u   = Clamp(ds / fmaxf(c->hPlunge, 0.1f), 0.0f, 1.0f);
        float sPi = sinf(u * PI);
        float we  = sPi * sPi;
        fwd  = c->rTop * ca - ds * sa + sinf(u * 2.0f * PI) * 0.12f * sc * we;
        rt   = -sinf(u * 2.0f * PI) * 0.20f * sc * we * c->waveSign;
        yOff = c->ySeam - ds * ca;
    }

    Vector3 p = Vector3Add(c->origin, Vector3Scale(c->dir, fwd));
    p = Vector3Add(p, Vector3Scale(c->right, rt));
    p.y = c->groundY + yOff;
    return p;
}

static void ReleaseKienLong(KienLongInst *inst, bool hardCleanup)
{
    if (!inst) return;
    if (inst->modelHandle >= 0) { VFXModel_Kill(inst->modelHandle); inst->modelHandle = -1; }
    if (hardCleanup) {
        if (inst->eruptCrackHandle >= 0) { VFX_KillEarthCrack(inst->eruptCrackHandle); inst->eruptCrackHandle = -1; }
        if (inst->slamCrackHandle >= 0)  { VFX_KillEarthCrack(inst->slamCrackHandle);  inst->slamCrackHandle = -1; }
    }
    VFX_DragonQi_EndMotionWake(&inst->wakeHandle, true);
    inst->active = false;
}

static void AbortKienLong(int agentId)
{
    for (int i = 0; i < MAX_KLTD_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) ReleaseKienLong(&s_inst[i], true);
    }
}

static bool HasActiveKienLong(int agentId)
{
    for (int i = 0; i < MAX_KLTD_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) return true;
    }
    return false;
}

static void SpawnSkyEruptDragon(KienLongInst *inst)
{
    if (inst->dragonSpawned) return;
    inst->dragonSpawned = true;
    inst->headArc       = 0.20f * inst->sizeScale;

    Color flameBody = (Color){ 242, 188, 62, 255 }; // lint: allow-color
    Color flameGlow = (Color){ 250, 190, 42, 255 }; // lint: allow-color

    int asset = VFX_DragonQi_GetAsset();
    if (asset >= 0) {
        VFXModelSpawnParams mp = { 0 };
        mp.position      = KienLongSky_Evaluate(inst->headArc, &inst->skyCurve);
        mp.scale         = KLTD_BASE_SCALE * inst->sizeScale;
        mp.loop          = true;
        mp.lifetime      = (KLTD_SLAM_TIME - inst->elapsed) + KLTD_DISSOLVE + 0.16f;
        mp.fadeInTime    = 0.05f;
        mp.fadeOutTime   = KLTD_DISSOLVE * 0.85f;
        mp.style         = VFX_MODEL_STYLE_QI_SPIRIT;
        mp.tint          = flameBody;
        mp.glowColor     = flameGlow;
        mp.glowIntensity = 2.25f;
        mp.opacity       = 0.85f;
        inst->modelHandle = VFXModel_Spawn(asset, &mp);
        if (inst->modelHandle >= 0) {
            VFXModel_SetSpineReveal(inst->modelHandle, 0.0f, 0.16f);
            VFXModel_SetSpinePathOverride(inst->modelHandle, KLTD_SPINE_BONES,
                                          inst->headArc, KLTD_BASE_SCALE * inst->sizeScale,
                                          1.45f, 0.48f, KienLongSky_Evaluate, &inst->skyCurve);
        }
    }

    inst->prevHeadPos = KienLongSky_Evaluate(inst->headArc, &inst->skyCurve);
    inst->wakeHandle  = VFX_DragonQi_CreateMotionWake(2.25f * inst->sizeScale,
                                                      (KLTD_SLAM_TIME - inst->elapsed) + 0.10f,
                                                      0.85f, 9.5f * inst->skyCurve.waveSign);
    VFX_DragonQi_UpdateMotionWake(inst->wakeHandle, inst->prevHeadPos, (Vector3){ 0.0f, 16.0f, 0.0f });
}

void InitGltbcKienLongTaiDienSkill(int screenWidth, int screenHeight)
{
    (void)screenWidth;
    (void)screenHeight;
    VFX_Fire_Warmup();
    for (int i = 0; i < MAX_KLTD_INST; i++) {
        s_inst[i].active           = false;
        s_inst[i].modelHandle      = -1;
        s_inst[i].eruptCrackHandle = -1;
        s_inst[i].slamCrackHandle  = -1;
    }
    (void)VFX_DragonQi_GetAsset();

    s_skillIndex = Skill_GetIndexByName("GLTBC_KIEN_LONG_TAI_DIEN");
    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_KIEN_LONG_TAI_DIEN");
    if (s_skillIndex >= 0 && def) {
        RegisterSkillManaCost(s_skillIndex, def->mana);
        RegisterSkillCooldown(s_skillIndex, def->cooldown);
        RegisterSkillCastAnimSeconds(s_skillIndex, def->castSecs);
        RegisterSkillAbort(s_skillIndex, AbortKienLong);
        RegisterSkillLifecycleQuery(s_skillIndex, HasActiveKienLong);
    }
}

void CastGltbcKienLongTaiDienSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params)
{
    int slot = -1;
    for (int i = 0; i < MAX_KLTD_INST; i++) {
        if (!s_inst[i].active) { slot = i; break; }
    }
    if (slot < 0) { slot = 0; ReleaseKienLong(&s_inst[0], true); }

    const VoHocSkillDef *def = VoHoc_FindByName("GLTBC_KIEN_LONG_TAI_DIEN");
    float baseDmg = def ? def->baseDamage : 21.0f;
    float lvlMult = (params.level > 1) ? (1.0f + 0.18f * (float)(params.level - 1)) : 1.0f;
    float scale   = (params.sizeScale > 0.1f) ? params.sizeScale : 1.0f;

    const Agent *owner = Entity_GetAgent(agentId);
    Vector3 anchor = owner ? owner->position : startPos;
    Vector3 dir    = Vector3Subtract(target, anchor);
    dir.y = 0.0f;
    float d = Vector3Length(dir);
    dir = (d < 0.01f) ? (Vector3){ 0.0f, 0.0f, 1.0f } : Vector3Scale(dir, 1.0f / d);

    /* Exact-timed acrobatic backflip flash kick (`flip_kick`) */
    Skill_RequestAnimExact(agentId, "flip_kick", KLTD_ANIM_SECS);
    Entity_SetFacingYaw(agentId, atan2f(dir.x, dir.z));

    /* Field fissure point right in front of the backflip kick / beneath target */
    float fieldDist = Clamp(d, 1.85f * scale, 4.60f * scale);
    Vector3 fieldPt = Vector3Add(anchor, Vector3Scale(dir, fieldDist));
    float gY        = MapManager_GetGroundHeightAt(fieldPt.x, fieldPt.z);
    fieldPt.y       = gY;

    KienLongInst *inst = &s_inst[slot];
    *inst = (KienLongInst){ 0 };
    inst->active           = true;
    inst->ownerAgentId     = agentId;
    inst->modelHandle      = -1;
    inst->eruptCrackHandle = -1;
    inst->slamCrackHandle  = -1;
    inst->fieldPoint       = fieldPt;
    inst->dir              = dir;
    inst->damage           = baseDmg * lvlMult;
    inst->sizeScale        = scale;

    float waveSign = (GetRandomValue(0, 1) == 0) ? 1.0f : -1.0f;
    KienLongSky_Build(&inst->skyCurve, fieldPt, dir, gY, scale, waveSign);

    /* Crisp launch sparks at fighter's takeoff foot */
    float footGY = MapManager_GetGroundHeightAt(anchor.x, anchor.z);
    VFX_DragonQi_EmitWakeSparks((Vector3){ anchor.x, footGY + 0.25f, anchor.z },
                                (Vector3){ dir.x * 0.4f, 1.0f, dir.z * 0.4f }, 0.85f * scale, 8);
    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
}

void UpdateGltbcKienLongTaiDienSkill(float dt, Vector3 enemyPos, float enemyRadius)
{
    (void)enemyPos;
    (void)enemyRadius;

    for (int i = 0; i < MAX_KLTD_INST; i++) {
        KienLongInst *inst = &s_inst[i];
        if (!inst->active) continue;

        inst->elapsed += dt;
        float sc = inst->sizeScale;

        /* Beat 1 (0.34s, flip_kick liftoff): Ground cracks open + upward rock chunks! */
        if (!inst->cracked && inst->elapsed >= KLTD_CRACK_TIME) {
            inst->cracked = true;
            VFX_EarthCrackConfig cr = VFX_EarthCrack_DefaultConfig();
            VFX_EarthCrack_ApplyPreset(&cr, VFX_EARTH_CRACK_PRESET_RADIAL_BURST);
            VFX_EarthCrack_ApplyStyle(&cr, VFX_EARTH_CRACK_STYLE_MOLTEN_BASALT);
            cr.glowColor         = (Color){ 255, 168, 42, 255 };  // lint: allow-color
            cr.leadFrontColor    = (Color){ 255, 228, 128, 255 }; // lint: allow-color
            cr.veinGlowIntensity = 3.1f;
            cr.radialBranchCount = 7;
            cr.subBranchDensity  = 3;
            cr.mainWidth         = 0.28f * sc;
            cr.branchWidth       = 0.12f * sc;
            cr.depth             = 0.18f * sc;
            cr.spreadDuration    = 0.14f;
            cr.holdDuration      = 2.20f;
            cr.fadeDuration      = 0.75f;
            cr.emitDebris        = true;
            cr.emitDust          = false;
            cr.emitDecal         = false;
            cr.windShockwave     = true;
            cr.cameraTrauma      = false;
            cr.seed              = (int)GetRandomValue(1, 9999);
            inst->eruptCrackHandle = VFX_ComposeEarthCrackRadial(inst->fieldPoint, 2.55f * sc, &cr);

            Vector3 eruptRingPos = { inst->fieldPoint.x, inst->fieldPoint.y + 0.14f, inst->fieldPoint.z };
            VFX_RaymarchShockwaveConfig ring = VFX_RaymarchShockwave_DefaultConfig();
            ring.position           = eruptRingPos;
            ring.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
            ring.shape              = VFX_RAYMARCH_SHOCK_GROUND_RING;
            ring.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
            ring.scale              = 0.56f * sc;
            ring.duration           = 0.56f;
            ring.exposure           = 0.96f;
            ring.smokeDensity       = 0.0f;
            ring.refractionStrength = 0.78f;
            ring.maxSteps           = 18;
            ring.enableLight        = false;
            VFX_ComposeRaymarchShockwave(&ring);

            VFX_ComposeDebrisShards((Vector3){ inst->fieldPoint.x, inst->fieldPoint.y + 0.16f, inst->fieldPoint.z },
                                    (Vector3){ 0.0f, 5.6f * sc, 0.0f }, VC_MAT_EARTH, 0.11f * sc, 16);
            VFX_ComposeEmberBurst(eruptRingPos, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_HOLY, 0.78f * sc, 0.65f);
            PlayImpactSound(EFFECT_PRESET_EARTH_CRACK);
        }

        /* Beat 2 (0.36s): Dragon bursts out of the cracked ground and rockets straight up into the sky! */
        if (!inst->dragonSpawned && inst->elapsed >= KLTD_ERUPT_TIME) {
            SpawnSkyEruptDragon(inst);
        }

        if (inst->dragonSpawned) {
            float sZenith  = inst->skyCurve.hAsc + 0.5f * inst->skyCurve.lTop;
            float revStart = 0.0f;
            float revEnd   = Clamp(0.16f + ((inst->elapsed - KLTD_ERUPT_TIME) / 0.20f) * 0.84f, 0.16f, 1.0f);
            float jawOpen  = 0.50f;

            if (inst->elapsed <= KLTD_ZENITH_TIME) {
                /* Explosive skyward launch out of the cracked ground -> slowing gently at +7.3m zenith */
                float a = Clamp((inst->elapsed - KLTD_ERUPT_TIME) / (KLTD_ZENITH_TIME - KLTD_ERUPT_TIME), 0.0f, 1.0f);
                float ease = 1.0f - powf(fmaxf(1.0f - a, 0.0f), 1.75f);
                inst->headArc = 0.20f * sc + (sZenith - 0.20f * sc) * ease;
                jawOpen = Lerp(0.46f, 0.66f, a);
            } else if (inst->elapsed <= KLTD_PLUNGE_START) {
                /* Dramatic 180-deg overhead sky turnaround pointing straight back down */
                float t = Clamp((inst->elapsed - KLTD_ZENITH_TIME) / (KLTD_PLUNGE_START - KLTD_ZENITH_TIME), 0.0f, 1.0f);
                float sm = t * t * (3.0f - 2.0f * t);
                inst->headArc = Lerp(sZenith, inst->skyCurve.sTopEnd, sm);
                jawOpen = 0.72f;
            } else if (!inst->slammed) {
                /* Blistering cubic straight-down meteor plunge into the field! */
                float p = Clamp((inst->elapsed - KLTD_PLUNGE_START) / (KLTD_SLAM_TIME - KLTD_PLUNGE_START), 0.0f, 1.0f);
                float plungeEase = 0.22f * p + 0.78f * powf(p, 2.25f);
                inst->headArc = Lerp(inst->skyCurve.sTopEnd, inst->skyCurve.sImpact, plungeEase);
                jawOpen = 0.74f;
            } else {
                /* Post-slam: drive dragon body & tail violently straight down into the crater */
                float postSec = inst->elapsed - KLTD_SLAM_TIME;
                float pt      = Clamp(postSec / KLTD_DISSOLVE, 0.0f, 1.0f);
                inst->headArc = inst->skyCurve.sImpact + 20.0f * sc * postSec;
                revStart      = Clamp(pt * 1.12f, 0.0f, 1.0f);
                jawOpen       = 0.78f;
            }

            if (inst->modelHandle >= 0) {
                VFXModel_SetSpineReveal(inst->modelHandle, revStart, revEnd);
                VFXModel_SetSpinePathOverride(inst->modelHandle, KLTD_SPINE_BONES,
                                              inst->headArc, KLTD_BASE_SCALE * sc,
                                              1.45f, jawOpen, KienLongSky_Evaluate, &inst->skyCurve);
            }

            Vector3 headPos = KienLongSky_Evaluate(inst->headArc, &inst->skyCurve);
            Vector3 tailPos = KienLongSky_Evaluate(inst->headArc - 2.4f * sc, &inst->skyCurve);
            if (inst->modelHandle >= 0) {
                VFXModel_GetBoneWorldPos(inst->modelHandle, "head", &headPos, NULL);
                VFXModel_GetBoneWorldPos(inst->modelHandle, "tail_06", &tailPos, NULL);
            }

            /* Beat 3 (0.44s, flash-kick apex): Upward breach hit (40% dmg + Vulnerable + Burn + Mark) */
            if (!inst->breachHitFired && inst->elapsed >= KLTD_BREACH_HIT) {
                inst->breachHitFired = true;
                Vector3 breachPos = { inst->fieldPoint.x, inst->fieldPoint.y + 0.95f * sc, inst->fieldPoint.z };

                VFX_VolumetricEnergyBurstConfig burst = VFX_VolumetricEnergyBurst_DefaultConfig();
                burst.position           = breachPos;
                burst.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
                burst.scale              = 0.42f * sc;
                burst.duration           = 0.62f;
                burst.exposure           = 0.96f;
                burst.smokeDensity       = 0.0f;
                burst.refractionStrength = 0.72f;
                burst.maxSteps           = 22;
                VFX_ComposeVolumetricEnergyBurst(&burst);

                int targets[12];
                int cnt = Entity_GetNearbyTargets(inst->fieldPoint, KLTD_HIT_RADIUS * sc, targets, 12);
                bool hitAny = false;
                for (int k = 0; k < cnt; k++) {
                    int tid = targets[k];
                    if (tid == inst->ownerAgentId || !Entity_CanDamageTarget(inst->ownerAgentId, tid)) continue;
                    Entity_ApplyDamageFrom(tid, inst->ownerAgentId, inst->damage * 0.40f, 0.0f,
                                           (Vector3){ 0.0f, 0.0f, 0.0f });
                    Entity_ApplyStatus(tid, STATUS_BURN, 10.0f / 3.0f, 3.0f, inst->ownerAgentId);
                    Entity_ApplyStatus(tid, STATUS_VULNERABLE, 0.20f, 3.0f, inst->ownerAgentId);
                    VoHoc_ApplyDragonMark(inst->ownerAgentId, tid, 1);
                    if (inst->breachHitCount < 12) inst->breachHitIds[inst->breachHitCount++] = tid;
                    hitAny = true;
                }
                if (hitAny) TimeFX_Hitstop(0.025f, 0.14f);
            }

            /* Beat 4 (0.82s): High-sky zenith roar flash & downward lock-on sparks */
            if (!inst->zenithFired && inst->elapsed >= KLTD_ZENITH_TIME) {
                inst->zenithFired = true;
                VFX_DragonQi_EmitWakeSparks(headPos, (Vector3){ 0.0f, -1.0f, 0.0f }, 1.05f * sc, 12);
                VFXLight_Spawn(headPos, (Color){ 255, 224, 118, 255 }, 3.4f * sc, 0.16f, VFX_PRIORITY_HIGH_ULTIMATE); // lint: allow-color
            }

            if (!inst->slammed) {
                Vector3 headVel = (dt > 1e-4f)
                    ? Vector3Scale(Vector3Subtract(headPos, inst->prevHeadPos), 1.0f / dt)
                    : (Vector3){ 0.0f, (inst->elapsed < KLTD_ZENITH_TIME) ? 16.0f : -22.0f, 0.0f };
                VFX_DragonQi_UpdateMotionWake(inst->wakeHandle, headPos, headVel);
                inst->prevHeadPos = headPos;

                inst->sparkTimer += dt;
                if (inst->sparkTimer >= KLTD_SPARK_PERIOD) {
                    inst->sparkTimer = 0.0f;
                    Vector3 midPos = Vector3Lerp(headPos, tailPos, 0.45f);
                    VFX_DragonQi_EmitWakeSparks(midPos, headVel, 0.88f * sc, 4);
                    VFX_DragonQi_EmitWakeSparks(tailPos, headVel, 0.84f * sc, 4);
                    VFXLight_Spawn(headPos, (Color){ 255, 212, 92, 255 }, 2.6f * sc, 0.09f, VFX_PRIORITY_LOW); // lint: allow-color
                }
            }

            /* Beat 5 (1.20s): Straight-down meteor slam back into the ground! */
            if (!inst->slammed && inst->elapsed >= KLTD_SLAM_TIME) {
                inst->slammed = true;
                VFX_DragonQi_EndMotionWake(&inst->wakeHandle, false);

                Vector3 slamPt = KienLongSky_Evaluate(inst->skyCurve.sImpact, &inst->skyCurve);
                slamPt.y       = MapManager_GetGroundHeightAt(slamPt.x, slamPt.z);
                Vector3 slamPos = { slamPt.x, slamPt.y + 0.22f, slamPt.z };

                /* Full golden DragonSlam detonation + wider molten cracks + flying small rocks! */
                VFX_ComposeDragonSlam(slamPos, sc * 1.15f, true);
                {
                    VFX_EarthCrackConfig cr = VFX_EarthCrack_DefaultConfig();
                    VFX_EarthCrack_ApplyPreset(&cr, VFX_EARTH_CRACK_PRESET_RADIAL_BURST);
                    VFX_EarthCrack_ApplyStyle(&cr, VFX_EARTH_CRACK_STYLE_MOLTEN_BASALT);
                    cr.glowColor         = (Color){ 255, 162, 38, 255 };  // lint: allow-color
                    cr.leadFrontColor    = (Color){ 255, 224, 124, 255 }; // lint: allow-color
                    cr.veinGlowIntensity = 3.25f;
                    cr.radialBranchCount = 8;
                    cr.subBranchDensity  = 4;
                    cr.mainWidth         = 0.32f * sc;
                    cr.branchWidth       = 0.14f * sc;
                    cr.depth             = 0.20f * sc;
                    cr.spreadDuration    = 0.15f;
                    cr.holdDuration      = 2.25f;
                    cr.fadeDuration      = 0.80f;
                    cr.emitDebris        = true;
                    cr.emitDust          = false;
                    cr.emitDecal         = false;
                    cr.windShockwave     = true;
                    cr.cameraTrauma      = false;
                    cr.seed              = (int)GetRandomValue(1, 9999);
                    inst->slamCrackHandle = VFX_ComposeEarthCrackRadial(slamPt, 3.05f * sc, &cr);
                }

                VFX_ComposeDebrisShards((Vector3){ slamPt.x, slamPt.y + 0.16f, slamPt.z },
                                        (Vector3){ 0.0f, 5.2f * sc, 0.0f }, VC_MAT_EARTH, 0.12f * sc, 14);
                for (int k = 0; k < 6; k++) {
                    float ang = ((float)k / 6.0f) * 2.0f * PI + 0.35f;
                    float ca = cosf(ang), sa = sinf(ang);
                    Vector3 rimPos = { slamPt.x + ca * 0.48f * sc, slamPt.y + 0.12f, slamPt.z + sa * 0.48f * sc };
                    Vector3 sVel   = { ca * 4.0f * sc, 4.4f * sc, sa * 4.0f * sc };
                    VFX_ComposeDebrisShards(rimPos, sVel, VC_MAT_EARTH, 0.072f * sc, 3);
                }

                int targets[12];
                int cnt = Entity_GetNearbyTargets(slamPt, KLTD_HIT_RADIUS * sc, targets, 12);
                bool hitAny = false;
                for (int k = 0; k < cnt; k++) {
                    int tid = targets[k];
                    if (tid == inst->ownerAgentId || !Entity_CanDamageTarget(inst->ownerAgentId, tid)) continue;
                    bool alreadyHit = false;
                    for (int h = 0; h < inst->breachHitCount; h++) {
                        if (inst->breachHitIds[h] == tid) { alreadyHit = true; break; }
                    }
                    Entity_ApplyDamageFrom(tid, inst->ownerAgentId, inst->damage * 0.60f, 0.0f,
                                           Vector3Scale(inst->dir, 1.5f));
                    if (!alreadyHit) {
                        Entity_ApplyStatus(tid, STATUS_BURN, 10.0f / 3.0f, 3.0f, inst->ownerAgentId);
                        Entity_ApplyStatus(tid, STATUS_VULNERABLE, 0.20f, 3.0f, inst->ownerAgentId);
                        VoHoc_ApplyDragonMark(inst->ownerAgentId, tid, 1);
                    }
                    hitAny = true;
                }

                PlayImpactSound(EFFECT_PRESET_EARTH_CRACK);
                PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);
                TimeFX_Hitstop(hitAny ? 0.050f : 0.030f, 0.07f);
            }
        }

        if (inst->elapsed >= KLTD_SLAM_TIME + KLTD_DISSOLVE) ReleaseKienLong(inst, false);
    }
}

void DrawGltbcKienLongTaiDienSkill(void) { }

void UnloadGltbcKienLongTaiDienSkill(void)
{
    for (int i = 0; i < MAX_KLTD_INST; i++) ReleaseKienLong(&s_inst[i], true);
}
