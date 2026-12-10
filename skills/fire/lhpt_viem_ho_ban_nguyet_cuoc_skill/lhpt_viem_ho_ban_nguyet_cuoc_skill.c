#include "skills/fire/lhpt_viem_ho_ban_nguyet_cuoc_skill/lhpt_viem_ho_ban_nguyet_cuoc_skill.h"
#include "skills/skill_boilerplate.h"
#include "skills/skill_helper.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "core/composition/visual_composer.h"
#include "core/granular/granular_sim.h"
#include "core/wind/wind_system.h"
#include "maps/map_manager.h"
#include "entities/entities.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_VHBN_INST     4
#define MAX_VHBN_HIT      16
#define VHBN_MAX_RANGE    5.6f
#define VHBN_WAVE_SPEED   11.0f  /* crescent travel speed (m/s) — crack syncs to this */
#define VHBN_CRESCENT_R   3.8f   /* half-moon radius (visual): centre buried at ground
                                  * level, so the visible height above ground doubles */
#define VHBN_CRESCENT_W   1.50f  /* crescent blade width (radial thickness) */
#define VHBN_HIT_R        1.9f   /* gameplay disc radius — visual resize must not
                                  * silently widen the hitbox */
#define VHBN_TRAIL_STEP   0.55f  /* ground-fire / debris spawn spacing along the path (m) */
#define VHBN_CRACK_LEAD   1.0f   /* fissure tip stays this far in front of the blade (m) */

typedef struct {
    bool    active;
    bool    sweeping;
    int     ownerAgentId;
    Vector3 origin;      /* caster ground anchor (hit reference) */
    Vector3 pivot;       /* kick swing pivot (FireKickArc) */
    Vector3 dir;         /* travel direction (horizontal) */
    Vector3 planeNormal;
    Vector3 targetPos;   /* cast target (crescent travels here) */
    Vector3 waveOrigin;  /* crescent centre start (ground level, half-buried) */
    float   elapsed;
    float   castSecs;
    float   trailAccum;  /* distance since last ground-fire/debris spawn */
    int     trailTick;   /* alternates debris puffs along the trail */
    float   travelDist;  /* total crescent travel distance (m) */
    float   waveDist;    /* distance travelled so far (m) */
    float   damage;
    float   sizeScale;
    int     slashHandle; /* live crescent-wave slash (killed on abort/end) */
    int     hitIds[MAX_VHBN_HIT];
    int     hitCount;
} ViemHoInst;

static ViemHoInst s_inst[MAX_VHBN_INST];
static int        s_skillIndex = -1;

SKILL_EMPTY_PROJECTILE_API(LhptViemHoBanNguyetCuoc)

static bool AlreadyHit(const ViemHoInst *inst, int tid)
{
    for (int i = 0; i < inst->hitCount; i++) {
        if (inst->hitIds[i] == tid) return true;
    }
    return false;
}

static Vector3 VhbnGroundAt(float x, float z)
{
    return (Vector3){ x, MapManager_GetGroundHeightAt(x, z), z };
}

/* Pure every-frame airborne Shader-Puff crescent wave (no sword-slash blade sheet) */
static void EmitCrescentPuff(Vector3 pos, float radius, float life, int count, bool dynLight)
{
    VFX_FireConfig cfg = VFX_Fire_DefaultConfig();
    VFX_Fire_ApplyPreset(&cfg, VFX_FIRE_PRESET_FIREBALL);
    cfg.preset          = VFX_FIRE_PRESET_CUSTOM;
    cfg.mode            = VFX_FIRE_MODE_SHADER_PUFF; /* Airborne crescent wave: mandatory Shader-Puff */
    cfg.emitterShape    = VFX_FIRE_EMITTER_SPHERE;
    cfg.emissionMode    = VFX_FIRE_EMIT_STEADY;
    cfg.motionType      = VFX_FIRE_MOTION_AIRFLOW;
    cfg.attachment      = VFX_FIRE_ATTACH_FREE;
    cfg.particleCount   = count;
    cfg.particleRadius  = radius;
    cfg.sourceRadius    = radius * 0.55f;
    cfg.buoyancy        = 3.2f;
    cfg.turbulenceSpeed = 2.4f;
    cfg.distortion      = 0.60f;
    cfg.softness        = 0.38f;
    cfg.lifetime        = life;
    cfg.coreHeat        = 1.35f;
    cfg.intensity       = 1.85f;
    cfg.emissiveBoost   = 1.40f;
    cfg.emitSparks      = true;
    cfg.emitSmoke       = false;
    cfg.dynamicLight    = dynLight;
    VFX_ComposeGuidedFire(pos, &cfg);
}

/* Burning ground left behind the wave: surface-clinging guided fire patches
 * stamped along the path as the crescent passes, so the scorched trail keeps
 * burning briefly after the blade has moved on. */
static void EmitGroundFireTrail(Vector3 groundPos, float scale)
{
    VFX_FireConfig cfg = VFX_Fire_DefaultConfig();
    VFX_Fire_ApplyPreset(&cfg, VFX_FIRE_PRESET_GROUND_FIRE);
    cfg.emitterShape    = VFX_FIRE_EMITTER_CIRCLE;
    cfg.attachment      = VFX_FIRE_ATTACH_SURFACE_CLING;
    cfg.emissionMode    = VFX_FIRE_EMIT_STEADY;
    cfg.particleCount   = 56;
    cfg.particleRadius  = 0.55f * scale;
    cfg.sourceRadius    = 0.55f * scale;
    cfg.buoyancy        = 0.7f; /* low creeping flame hugging the ground */
    cfg.turbulenceSpeed = 1.4f;
    cfg.lifetime        = 3.2f; /* stationary scorched strip: outlives the pass */
    cfg.intensity       = 1.70f;
    cfg.emitSparks      = false;
    cfg.emitSmoke       = false;
    cfg.dynamicLight    = false; /* stamped every ~0.5m — no light budget per stamp */
    VFX_ComposeGuidedFire((Vector3){ groundPos.x, groundPos.y + 0.06f, groundPos.z }, &cfg);
}

/* Small rock chips kicked out of the fissure where the buried crescent ploughs
 * through the ground (free airborne gravel tracers, short-lived). */
static void EmitRockDebris(Vector3 groundPos, Vector3 dir, float scale, int grains)
{
    VFX_GranularSandConfig gcfg = VFX_GranularSand_DefaultConfig();
    gcfg.materialId        = GRANULAR_MAT_COARSE_GRAVEL;
    gcfg.airborneFree      = true;
    gcfg.ringDistribution  = false;
    gcfg.grainCount        = grains;
    gcfg.grainRadius       = 0.050f * scale;
    gcfg.spreadRadius      = 0.38f * scale;
    gcfg.bedRadius         = 0.0f;
    gcfg.chargeDuration    = 0.0f;
    gcfg.launchSpeed       = 3.4f;
    gcfg.swirlSpeed        = 1.2f;
    gcfg.lifetime          = 0.85f;
    gcfg.dustIntensity     = 0.0f;
    gcfg.freeWindInfluence = 0.25f; /* rocks barely ride the wind */
    Vector3 from = (Vector3){ groundPos.x, groundPos.y + 0.10f, groundPos.z };
    Vector3 to   = (Vector3){ from.x + dir.x * 1.3f, from.y + 1.5f, from.z + dir.z * 1.3f };
    VFX_ComposeGranularSandEx(from, to, &gcfg);
}

/* Kill the live crescent slash if any (abort / slot reuse). The molten crack
 * and ground-fire trail are fire-and-forget and expire on their own. */
static void VhbnKillSlash(ViemHoInst *inst)
{
    if (inst->slashHandle > 0) {
        VFX_Slash_Kill(inst->slashHandle);
        inst->slashHandle = 0;
    }
}

static void AbortLhptViemHo(int agentId)
{
    for (int i = 0; i < MAX_VHBN_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) {
            VhbnKillSlash(&s_inst[i]);
            s_inst[i].active = false;
        }
    }
}

static bool HasActiveLhptViemHo(int agentId)
{
    for (int i = 0; i < MAX_VHBN_INST; i++) {
        if (s_inst[i].active && s_inst[i].ownerAgentId == agentId) return true;
    }
    return false;
}

void InitLhptViemHoBanNguyetCuocSkill(int screenWidth, int screenHeight)
{
    (void)screenWidth;
    (void)screenHeight;
    VFX_Fire_Warmup();
    for (int i = 0; i < MAX_VHBN_INST; i++) s_inst[i].active = false;

    s_skillIndex = Skill_GetIndexByName("LHPT_VIEM_HO_BAN_NGUYET_CUOC");
    const VoHocSkillDef *def = VoHoc_FindByName("LHPT_VIEM_HO_BAN_NGUYET_CUOC");
    if (s_skillIndex >= 0 && def) {
        RegisterSkillManaCost(s_skillIndex, def->mana);
        RegisterSkillCooldown(s_skillIndex, def->cooldown);
        RegisterSkillCastAnimSeconds(s_skillIndex, def->castSecs);
        RegisterSkillAbort(s_skillIndex, AbortLhptViemHo);
        RegisterSkillLifecycleQuery(s_skillIndex, HasActiveLhptViemHo);
    }
}

void CastLhptViemHoBanNguyetCuocSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params)
{
    int slot = -1;
    for (int i = 0; i < MAX_VHBN_INST; i++) {
        if (!s_inst[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;

    const VoHocSkillDef *def = VoHoc_FindByName("LHPT_VIEM_HO_BAN_NGUYET_CUOC");
    float baseDmg = def ? def->baseDamage : 16.0f;
    float pveMult = (params.level > 1) ? (1.0f + 0.18f * (float)(params.level - 1)) : 1.0f;
    float scale   = (params.sizeScale > 0.1f) ? params.sizeScale : 1.0f;

    const Agent *owner = Entity_GetAgent(agentId);
    Vector3 anchor = owner ? owner->position : startPos;
    Vector3 dir    = Vector3Subtract(target, anchor);
    dir.y = 0.0f;
    float d = Vector3Length(dir);
    dir = (d < 0.01f) ? (Vector3){ 0.0f, 0.0f, 1.0f } : Vector3Scale(dir, 1.0f / d);

    /* Khởi: Xoay hông vung cước bán nguyệt (inside_crescent_kick) */
    Skill_RequestAnim(agentId, "inside_crescent_kick", 0.62f);

    ViemHoInst *inst = &s_inst[slot];
    if (inst->active) VhbnKillSlash(inst); /* slot reuse: don't orphan the old blade */
    *inst = (ViemHoInst){0};
    inst->active       = true;
    inst->sweeping     = false;
    inst->ownerAgentId = agentId;
    inst->origin       = anchor;
    inst->pivot        = (Vector3){ anchor.x, MapManager_GetGroundHeightAt(anchor.x, anchor.z) + 1.05f, anchor.z };
    inst->dir          = dir;
    inst->planeNormal  = (Vector3){ 0.0f, 1.0f, 0.0f };
    inst->targetPos    = target;
    inst->castSecs     = def ? def->castSecs : 0.28f;
    inst->damage       = baseDmg * pveMult;
    inst->sizeScale    = scale;

    PlayCastSound(EFFECT_PRESET_FIRE_EXPLOSION);
}

void UpdateLhptViemHoBanNguyetCuocSkill(float dt, Vector3 enemyPos, float enemyRadius)
{
    (void)enemyPos;
    (void)enemyRadius;

    for (int i = 0; i < MAX_VHBN_INST; i++) {
        ViemHoInst *inst = &s_inst[i];
        if (!inst->active) continue;

        inst->elapsed += dt;
        const Agent *owner = Entity_GetAgent(inst->ownerAgentId);
        const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(inst->ownerAgentId);

        if (!inst->sweeping) {
            /* Wrap chambering RightFoot in rolling Shader-Puff fire */
            if (owner && anim) {
                Vector3 footPos;
                if (SkillHelper_GetBoneWorldPos(anim, owner->position, owner->facingYaw,
                                                "mixamorig:RightFoot", (Vector3){ 0.0f, 0.06f, 0.0f }, &footPos)) {
                    EmitCrescentPuff(footPos, 0.24f * inst->sizeScale, 0.22f, 55, false);
                }
            }
            if (inst->elapsed >= inst->castSecs) {
                /* Phát: cước đá ra MỘT bán nguyệt dựng đứng (mặt phẳng vuông góc
                 * mặt đất + hướng bay), tâm chìm tại mặt đất nên nửa dưới nằm
                 * dưới lòng đất, nửa trên trượt tới target. Đất nứt + đá văng +
                 * mặt đất cháy bám theo đường sóng đi. */
                inst->sweeping  = true;
                inst->waveDist  = 0.0f;
                inst->trailAccum = 0.0f;
                inst->trailTick = 0;
                if (owner) {
                    inst->origin = owner->position;
                    inst->pivot  = (Vector3){
                        owner->position.x,
                        MapManager_GetGroundHeightAt(owner->position.x, owner->position.z) + 1.05f,
                        owner->position.z
                    };
                }
                if (owner && anim) {
                    Vector3 bPivot, bDir, bNormal;
                    if (SkillHelper_SampleBoneSwingPlane(anim, owner->position, owner->facingYaw,
                                                         "mixamorig:RightFoot", (Vector3){ 0.0f, 0.15f, 0.25f },
                                                         &bPivot, &bDir, &bNormal)) {
                        inst->pivot = bPivot;
                        if (bNormal.y < 0.0f) bNormal = Vector3Negate(bNormal);
                        inst->planeNormal = Vector3Normalize(Vector3Lerp((Vector3){ 0.0f, 1.0f, 0.0f }, bNormal, 0.45f));
                    }
                }

                /* Launch point: just ahead of the kicking foot, centre ON the ground */
                Vector3 launchXZ = Vector3Add(inst->origin, Vector3Scale(inst->dir, 0.55f));
                inst->waveOrigin = VhbnGroundAt(launchXZ.x, launchXZ.z);

                Vector3 toTgt = Vector3Subtract(inst->targetPos, inst->waveOrigin);
                toTgt.y = 0.0f;
                float distToTgt = Vector3Length(toTgt);
                float travel = Clamp(distToTgt + 1.0f, 2.4f, VHBN_MAX_RANGE) * inst->sizeScale;
                inst->travelDist = travel;
                float travelSecs = travel / VHBN_WAVE_SPEED;

                /* The kick swing itself at the caster */
                Wind_SpawnGust(inst->pivot, inst->dir, 3.0f * inst->sizeScale, 8.5f, 0.22f);
                VFX_FireKickArc_Spawn(inst->pivot, inst->dir, inst->planeNormal,
                                      1.40f * inst->sizeScale, 130.0f, 0.24f, inst->sizeScale);

                /* Flying half-moon: vertical disc (dir horizontal), centre buried
                 * at ground level — the lower semicircle ploughs underground. */
                VFX_SlashConfig sc = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_FLAME_PLASMA);
                sc.shape       = VFX_SLASH_SHAPE_CRESCENT_WAVE;
                sc.origin      = (Vector3){ inst->waveOrigin.x, inst->waveOrigin.y + 0.02f, inst->waveOrigin.z };
                sc.dir         = inst->dir;
                sc.radius      = VHBN_CRESCENT_R * inst->sizeScale;
                sc.width       = VHBN_CRESCENT_W * inst->sizeScale;
                sc.arcDeg      = 180.0f;
                /* Tilt 90° rotates the disc normal from world-up to the
                 * horizontal side axis: the crescent plane stands VERTICAL,
                 * perpendicular to the ground. (Tilt 0 lays it flat, parallel
                 * to the ground; planeNormal=dir is projected away by the
                 * engine's normal resolver, so tilt is the correct lever.) */
                sc.tiltDeg     = 90.0f;
                sc.range       = travel;
                sc.duration    = travelSecs;
                sc.texContrast = 1.25f;
                sc.glow        = 1.10f;
                inst->slashHandle = VFX_Slash_Spawn(&sc);

                /* Molten fissure runs a fixed gap AHEAD of the blade: the tip
                 * starts VHBN_CRACK_LEAD metres in front and spreads at the
                 * blade's own speed (linearSpread), so the gap never closes and
                 * the crescent can never overtake it. Eased spread was the bug:
                 * the front raced to the end in the first half of the flight and
                 * then sat still, which read as "the blade is faster". */
                float crackLead = VHBN_CRACK_LEAD * inst->sizeScale;
                Vector3 crackStartXZ = Vector3Add(inst->waveOrigin, Vector3Scale(inst->dir, crackLead));
                Vector3 crackStart   = VhbnGroundAt(crackStartXZ.x, crackStartXZ.z);
                Vector3 crackEndXZ   = Vector3Add(inst->waveOrigin, Vector3Scale(inst->dir, travel + crackLead));
                Vector3 crackEnd     = VhbnGroundAt(crackEndXZ.x, crackEndXZ.z);
                VFX_EarthCrackConfig ccfg = VFX_EarthCrack_DefaultConfig();
                VFX_EarthCrack_ApplyPreset(&ccfg, VFX_EARTH_CRACK_PRESET_MOLTEN_VEINS);
                ccfg.mode             = VFX_EARTH_CRACK_MODE_PATH_AB;
                ccfg.style            = VFX_EARTH_CRACK_STYLE_MOLTEN_BASALT;
                ccfg.mainWidth        = 0.55f * inst->sizeScale;
                ccfg.branchWidth      = 0.16f * inst->sizeScale;
                ccfg.depth            = 0.32f;
                ccfg.jaggedness       = 0.70f;
                ccfg.linearSpread     = true;
                ccfg.spreadDuration   = travelSecs; /* tip speed = blade speed (11 m/s) */
                ccfg.holdDuration     = 1.70f;
                ccfg.fadeDuration     = 1.30f;
                ccfg.veinGlowIntensity = 2.4f;
                ccfg.emitDebris       = true;
                ccfg.emitDust         = true;
                ccfg.emitDecal        = true;
                ccfg.windShockwave    = false;
                ccfg.cameraTrauma     = false; /* no camera shake in skills (§8) */
                VFX_ComposeEarthCrackAB(crackStart, crackEnd, ccfg.mainWidth, &ccfg);

                /* Launch burst: the kick point erupts with rock chips + embers */
                EmitRockDebris(inst->waveOrigin, inst->dir, inst->sizeScale, 26);
                EmitGroundFireTrail(inst->waveOrigin, inst->sizeScale);
                VFX_ComposeEmberBurst((Vector3){ inst->waveOrigin.x, inst->waveOrigin.y + 0.35f, inst->waveOrigin.z },
                                      inst->dir, VC_MAT_FIRE, 0.90f * inst->sizeScale, 0.80f);
            }
            continue;
        }

        /* ── Sweeping: rigid half-moon travelling toward the target ────────── */
        float step = VHBN_WAVE_SPEED * dt;
        inst->waveDist += step;
        if (inst->waveDist > inst->travelDist) inst->waveDist = inst->travelDist;

        Vector3 waveXZ  = Vector3Add(inst->waveOrigin, Vector3Scale(inst->dir, inst->waveDist));
        Vector3 wavePos = VhbnGroundAt(waveXZ.x, waveXZ.z);

        /* Scorched wake: stamp burning ground + rock chips at FIXED path points
         * the blade has already passed (0.85m behind the leading edge), so the
         * fire stays put on the earth — it must never read as flames travelling
         * with the crescent. No ember bursts at the blade front either. */
        inst->trailAccum += step;
        if (inst->trailAccum >= VHBN_TRAIL_STEP) {
            inst->trailAccum = 0.0f;
            Vector3 wakeXZ = Vector3Add(wavePos, Vector3Scale(inst->dir, -0.85f));
            Vector3 wakePt = VhbnGroundAt(wakeXZ.x, wakeXZ.z);
            EmitGroundFireTrail(wakePt, inst->sizeScale);
            if ((inst->trailTick++ & 1) == 0) {
                EmitRockDebris(wakePt, inst->dir, inst->sizeScale, 14);
            }
        }

        /* Swept-disc hitbox: anything touching the travelling half-moon burns */
        float hitR = VHBN_HIT_R * inst->sizeScale + 0.45f;
        int targets[16];
        int cnt = Entity_GetNearbyTargets(wavePos, hitR, targets, 16);
        for (int k = 0; k < cnt; k++) {
            int tid = targets[k];
            if (tid == inst->ownerAgentId || AlreadyHit(inst, tid) || !Entity_CanDamageTarget(inst->ownerAgentId, tid)) continue;
            const Agent *tgt = Entity_GetAgent(tid);
            if (!tgt) continue;
            Vector3 toT = Vector3Subtract(tgt->position, wavePos);
            toT.y = 0.0f;
            if (Vector3Length(toT) > hitR) continue;

            if (inst->hitCount < MAX_VHBN_HIT) inst->hitIds[inst->hitCount++] = tid;
            Entity_ApplyDamageFrom(tid, inst->ownerAgentId, inst->damage, 0.0f, Vector3Scale(inst->dir, 3.2f));
            Entity_ApplyStatus(tid, STATUS_BURN, 11.0f / 3.5f, 3.5f, inst->ownerAgentId);
            VoHoc_ApplyFireMark(inst->ownerAgentId, tid, 1);
            VFX_ComposeEmberBurst((Vector3){ tgt->position.x, tgt->position.y + 0.9f, tgt->position.z },
                                  inst->dir, VC_MAT_FIRE, 0.85f * inst->sizeScale, 0.85f);
            PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);
        }

        if (inst->waveDist >= inst->travelDist) {
            /* Wave spends itself at the far end: last eruption of chips + fire */
            EmitRockDebris(wavePos, inst->dir, inst->sizeScale, 22);
            EmitGroundFireTrail(wavePos, inst->sizeScale);
            VFX_ComposeEmberBurst((Vector3){ wavePos.x, wavePos.y + 0.35f, wavePos.z },
                                  inst->dir, VC_MAT_FIRE, 0.90f * inst->sizeScale, 0.80f);
            VhbnKillSlash(inst);
            inst->active = false;
        }
    }
}

void DrawLhptViemHoBanNguyetCuocSkill(void) { }

void UnloadLhptViemHoBanNguyetCuocSkill(void)
{
    for (int i = 0; i < MAX_VHBN_INST; i++) {
        VhbnKillSlash(&s_inst[i]);
        s_inst[i].active = false;
    }
}
