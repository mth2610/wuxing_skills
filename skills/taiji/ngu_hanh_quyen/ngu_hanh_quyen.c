#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_internal.h"
#include "combat/combat.h"
#include "core/liquid/liquid_impact.h"
#include "core/liquid/liquid_swe.h"
#include "core/status_vfx.h"
#include "core/time_fx.h"
#include "core/wind/wind_system.h"
#include "post_process/camera_fx.h"
#include "skills/skill_helper.h"
#include "skills/vo_hoc/vo_hoc_sets.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NHQ_REGEN_DURATION     4.0f
#define NHQ_BLEED_DURATION     3.0f
#define NHQ_BURN_DURATION      3.0f
#define NHQ_SHIELD_DURATION    4.0f
#define NHQ_MINOR_REFUND_ICD   1.5f
#define NHQ_CYCLE_WINDOW       4.0f
#define NHQ_CYCLE_ICD          4.0f

static unsigned char s_stanceCount[MAX_AGENTS];
static float s_regenTimeLeft[MAX_AGENTS];
static float s_regenManaRate[MAX_AGENTS];
static float s_regenHealRate[MAX_AGENTS];
static float s_petalAccum[MAX_AGENTS];
static float s_shieldTimeLeft[MAX_AGENTS];
static int   s_shieldHandle[MAX_AGENTS];
static float s_minorIcd[MAX_AGENTS];
static float s_cycleIcd[MAX_AGENTS];
static float s_lastHitTimer[MAX_AGENTS];
static int   s_lastHitElement[MAX_AGENTS];
static bool  s_handlesInit = false;

static void EnsureHandlesInit(void) {
    if (s_handlesInit) return;
    for (int i = 0; i < MAX_AGENTS; i++) {
        s_shieldHandle[i] = -1;
        s_lastHitElement[i] = -1;
    }
    s_handlesInit = true;
}

bool NguHanhQuyen_IsActive(int agentId) {
    return agentId >= 0 && agentId < MAX_AGENTS && s_stanceCount[agentId] > 0;
}

void NguHanhQuyen_ResetState(void) {
    EnsureHandlesInit();
    for (int i = 0; i < MAX_AGENTS; i++) {
        if (s_shieldHandle[i] >= 0) {
            VFX_ShieldShell_Stop(s_shieldHandle[i]);
            s_shieldHandle[i] = -1;
        }
        s_lastHitElement[i] = -1;
    }
    memset(s_stanceCount, 0, sizeof(s_stanceCount));
    memset(s_regenTimeLeft, 0, sizeof(s_regenTimeLeft));
    memset(s_regenManaRate, 0, sizeof(s_regenManaRate));
    memset(s_regenHealRate, 0, sizeof(s_regenHealRate));
    memset(s_petalAccum, 0, sizeof(s_petalAccum));
    memset(s_shieldTimeLeft, 0, sizeof(s_shieldTimeLeft));
    memset(s_minorIcd, 0, sizeof(s_minorIcd));
    memset(s_cycleIcd, 0, sizeof(s_cycleIcd));
    memset(s_lastHitTimer, 0, sizeof(s_lastHitTimer));
}

static float Amount(const VoHocSkillDef *d, VoHocFx fx) {
    for (int i = 0; i < d->fxCount; i++) {
        if (d->fx[i].fx == fx) return d->fx[i].amount;
    }
    return 0.0f;
}

static void KillTransientVfx(NHQMoveKind kind, int handle) {
    if (handle < 0) return;
    if (kind == NHQ_KIND_METAL_PIERCE) VFX_MetalLance_Kill(handle);
    else if (kind == NHQ_KIND_WATER_WAVE) LiquidSWE_Kill(handle);
}

static void EmitFistFlamePuff(Vector3 pos, float radius, float life, int count, bool blast) {
    VFX_FireConfig cfg = VFX_Fire_DefaultConfig();
    VFX_Fire_ApplyPreset(&cfg, blast ? VFX_FIRE_PRESET_FIREBALL : VFX_FIRE_PRESET_CUSTOM);
    cfg.preset          = VFX_FIRE_PRESET_CUSTOM;
    cfg.mode            = VFX_FIRE_MODE_SHADER_PUFF;
    cfg.emitterShape    = VFX_FIRE_EMITTER_SPHERE;
    cfg.emissionMode    = blast ? VFX_FIRE_EMIT_BURST : VFX_FIRE_EMIT_STEADY;
    cfg.motionType      = blast ? VFX_FIRE_MOTION_BLAST : VFX_FIRE_MOTION_AIRFLOW;
    cfg.attachment      = VFX_FIRE_ATTACH_FREE;
    cfg.particleCount   = count;
    cfg.particleRadius  = radius;
    cfg.sourceRadius    = radius * 0.55f;
    cfg.fieldSpeed      = blast ? 5.6f : 1.8f;
    cfg.buoyancy        = blast ? 3.1f : 2.5f;
    cfg.turbulenceSpeed = 2.4f;
    cfg.distortion      = 0.56f;
    cfg.softness        = 0.36f;
    cfg.lifetime        = life;
    cfg.coreHeat        = 1.42f;
    cfg.intensity       = blast ? 1.88f : 1.68f;
    cfg.emissiveBoost   = blast ? 1.40f : 1.24f;
    cfg.emitSparks      = true;
    cfg.emitSmoke       = false;
    cfg.dynamicLight    = blast;
    VFX_ComposeGuidedFire(pos, &cfg);
}

static void EmitBreathLeaves(Vector3 center, int count, unsigned int seed) {
    VFX_WoodPetalConfig pc = VFX_WoodPetal_DefaultConfig();
    pc.origin = (Vector3){ center.x, center.y + 0.45f, center.z };
    pc.radius = 1.00f;
    pc.count = count;
    pc.initialVelocity = (Vector3){ 0.0f, 1.12f, 0.0f };
    pc.velocitySpread = 0.74f;
    pc.size = 0.072f;
    pc.style = WOOD_VINE_STYLE_JADE_EMERALD;
    pc.seed = seed;
    VFX_ComposeWoodPetals(&pc);
}

void NHQ_Init(NHQMove *m, const char *name, const char *clip, NHQMoveKind kind,
              float reach, float angleDeg, float halfWidth, float height,
              int maxTargets, float recovery, float dashSpeed,
              void (*abortCast)(int), bool (*active)(int)) {
    EnsureHandlesInit();
    NHQ_Abort(m, -1);
    memset(m, 0, sizeof(*m));
    int index = Skill_GetIndexByName(name);
    m->def = VoHoc_FindByName(name);
    if (!m->def || index < 0) {
        TraceLog(LOG_ERROR, "Ngũ Hành Quyền missing registry entry %s", name);
        return;
    }
    m->clip = clip;
    m->kind = kind;
    m->index = index;
    m->reach = reach;
    m->halfAngle = angleDeg * DEG2RAD;
    m->halfWidth = halfWidth;
    m->height = height;
    m->maxTargets = maxTargets;
    m->recovery = recovery;
    m->dashSpeed = dashSpeed;
    for (int i = 0; i < MAX_AGENTS; i++) m->casts[i].vfxHandle = -1;
    if (kind == NHQ_KIND_FIRE_BURST) VFX_Fire_Warmup();
    RegisterSkillManaCost(index, m->def->mana);
    RegisterSkillCooldown(index, m->def->cooldown);
    RegisterSkillCastAnimSeconds(index, m->def->castSecs + recovery);
    RegisterSkillAbort(index, abortCast);
    RegisterSkillLifecycleQuery(index, active);
    SetSkillOverrides(index, CAST_PATH_PROJECTILE, CAST_ANCHOR_CASTER, 1, 1.0f);
}

void NHQ_Abort(NHQMove *m, int id) {
    if (id < 0) {
        for (int i = 0; m->count && i < MAX_AGENTS; i++) NHQ_Abort(m, i);
    } else if (id < MAX_AGENTS && m->casts[id].active) {
        KillTransientVfx(m->kind, m->casts[id].vfxHandle);
        m->casts[id].vfxHandle = -1;
        m->casts[id].active = false;
        m->count--;
        if (s_stanceCount[id] > 0) s_stanceCount[id]--;
    }
}

void NHQ_Cast(NHQMove *m, int id, Vector3 start, Vector3 aim, SkillParams params) {
    EnsureHandlesInit();
    if (!m->def || id < 0 || id >= MAX_AGENTS) return;
    const Agent *a = Entity_GetAgent(id);
    bool replay = SkillManager_IsFreeCast();
    if (!replay && (!a || !a->active || a->health <= 0)) return;
    Vector3 origin = a ? a->position : start;
    Vector3 dir = Vector3Subtract(aim, origin);
    dir.y = 0.0f;
    float yaw = a ? a->facingYaw : 0.0f;
    if (Vector3LengthSqr(dir) < 0.0001f) {
        dir = (Vector3){ sinf(yaw), 0.0f, cosf(yaw) };
    }
    Vector3 fwd = Vector3Normalize(dir);
    float scale = 1.0f;
    if (a && params.level > 1 && a->lastCastSkillIndex == m->index) {
        scale = fmaxf(1.0f, a->lastCastDamageScale);
    }
    if (!m->casts[id].active) {
        m->count++;
        s_stanceCount[id]++;
    } else {
        KillTransientVfx(m->kind, m->casts[id].vfxHandle);
    }
    m->casts[id] = (NHQCast){
        .age = 0.0f, .scale = scale,
        .origin = origin, .forward = fwd,
        .vfxHandle = -1, .active = true, .replay = replay,
        .released = false, .windupFxDone = false
    };
    Skill_RequestAnim(id, m->clip, m->def->castSecs + m->recovery);
    /* Phong Trần Bộ lunge carried over onto Hỏa Diễm Quyền. */
    if (!replay && m->dashSpeed > 0.0f) {
        Entity_Dash(id, fwd, m->dashSpeed);
    }
    PlayCastSound(m->kind == NHQ_KIND_METAL_PIERCE ? EFFECT_PRESET_METAL_SHARD :
                  m->kind == NHQ_KIND_WOOD_VINE    ? EFFECT_PRESET_WOOD_BLOOM :
                  m->kind == NHQ_KIND_WATER_WAVE   ? EFFECT_PRESET_WATER_SPLASH :
                  m->kind == NHQ_KIND_FIRE_BURST   ? EFFECT_PRESET_FIRE_EXPLOSION :
                  m->kind == NHQ_KIND_EARTH_STOMP  ? EFFECT_PRESET_EARTH_CRACK :
                  EFFECT_PRESET_TAIJI_BURST);
}

static void ApplySetSynergy(int casterId, int element) {
    int tier = VoHoc_GetAgentSetTier(casterId, VH_SET_NGU_HANH_QUYEN);
    if (tier >= VO_HOC_TIER_MINOR_COUNT && s_minorIcd[casterId] <= 0.0f) {
        s_minorIcd[casterId] = NHQ_MINOR_REFUND_ICD;
        Entity_RestoreMana(casterId, 2.0f);
    }
    int prev = s_lastHitElement[casterId];
    if (tier >= VO_HOC_TIER_MAJOR_COUNT && prev >= 0 && s_lastHitTimer[casterId] > 0.0f &&
        ((prev + 1) % 5) == element && s_cycleIcd[casterId] <= 0.0f) {
        s_cycleIcd[casterId] = NHQ_CYCLE_ICD;
        Entity_RestoreMana(casterId, 3.0f);
        SkillManager_ReduceAgentCooldowns(casterId, 0.6f);
    }
    s_lastHitElement[casterId] = element;
    s_lastHitTimer[casterId] = NHQ_CYCLE_WINDOW;
}

static bool ApplyStrikeHit(const NHQMove *m, int casterId, const NHQCast *c, int targetId) {
    const VoHocSkillDef *d = m->def;
    const Agent *t = Entity_GetAgent(targetId);
    if (!t) return false;
    Vector3 delta = Vector3Subtract(t->position, c->origin);
    delta.y = 0.0f;
    Vector3 outDir = (Vector3LengthSqr(delta) > 0.0001f) ? Vector3Normalize(delta) : c->forward;
    float kb = Amount(d, VH_FX_KB);
    Entity_ApplyDamageFrom(targetId, casterId, d->baseDamage, c->scale, Vector3Scale(outDir, kb));
    if (!t->active || t->health <= 0.0f) return true;

    switch (m->kind) {
        case NHQ_KIND_METAL_PIERCE: {
            float bleed = Amount(d, VH_FX_BLEED);
            if (bleed > 0.0f) {
                Entity_ApplyStatus(targetId, STATUS_BLEED, bleed / NHQ_BLEED_DURATION,
                                   NHQ_BLEED_DURATION, casterId);
            }
            VFX_SteelGlint_Spawn((Vector3){ t->position.x, t->position.y + 1.05f, t->position.z },
                                 c->forward, 0.78f, 0.18f);
            break;
        }
        case NHQ_KIND_WOOD_VINE: {
            float root = Amount(d, VH_FX_ROOT);
            if (root > 0.0f) Entity_ApplyRoot(targetId, root);
            break;
        }
        case NHQ_KIND_WATER_WAVE: {
            float slow = Amount(d, VH_FX_SLOW);
            if (slow > 0.0f) Entity_AddModifier(targetId, 0.80f, slow / 0.20f);
            break;
        }
        case NHQ_KIND_FIRE_BURST: {
            float burn = Amount(d, VH_FX_BURN);
            if (burn > 0.0f) {
                Entity_ApplyStatus(targetId, STATUS_BURN, burn / NHQ_BURN_DURATION,
                                   NHQ_BURN_DURATION, casterId);
                StatusVFX_Attach(targetId, EFFECT_PRESET_FIRE_EXPLOSION, NHQ_BURN_DURATION);
            }
            break;
        }
        case NHQ_KIND_EARTH_STOMP: {
            float stun = Amount(d, VH_FX_STUN);
            float weaken = Amount(d, VH_FX_WEAKEN);
            if (stun > 0.0f) Entity_ApplyStun(targetId, stun);
            if (weaken > 0.0f) Entity_ApplyStatus(targetId, STATUS_WEAKEN, 0.20f, weaken / 0.20f, casterId);
            break;
        }
        default:
            break;
    }
    return true;
}

static Vector3 CasterRightHand(int id, Vector3 origin, Vector3 forward) {
    const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(id);
    float yaw = atan2f(forward.x, forward.z);
    Vector3 out = Vector3Add(origin, (Vector3){ forward.x * 0.42f - forward.z * 0.24f, 1.15f,
                                                forward.z * 0.42f + forward.x * 0.24f });
    if (anim) {
        Vector3 bone;
        if (SkillHelper_GetBoneWorldPos(anim, origin, yaw, "mixamorig:RightHand", (Vector3){ 0.0f }, &bone) &&
            Vector3DistanceSqr(bone, origin) > 0.0025f) {
            return bone;
        }
    }
    return out;
}

static void SpawnWaterSplash(Vector3 pos, Vector3 dir, float force01, float scale) {
    LiquidImpactEvent ev = { 0 };
    ev.hitPoint = pos;
    ev.hitNormal = (Vector3){ 0.0f, 1.0f, 0.0f };
    ev.impulseDirection = dir;
    ev.force01 = force01;
    ev.scale = scale;
    ev.bodyColor = ELEMENT_COLOR_WATER;
    LiquidImpact_SpawnWater(&ev);
}

static void SpawnReleaseVFX(NHQMove *m, int id, NHQCast *c) {
    Vector3 origin = c->origin;
    Vector3 chest = { origin.x, origin.y + 1.12f, origin.z };
    float groundY = VFX_GroundHeightFromMap(origin.x, origin.z, NULL) + 0.04f;
    Vector3 groundPt = { origin.x, groundY, origin.z };

    switch (m->kind) {
        case NHQ_KIND_METAL_PIERCE: {
            Vector3 launch = Vector3Add(chest, Vector3Scale(c->forward, 0.40f));
            Vector3 tip = Vector3Add(launch, Vector3Scale(c->forward, m->reach * 0.85f));
            c->vfxHandle = VFX_MetalLance_Spawn(launch, c->forward, 0.90f, 0.34f);
            VFX_Slash_SpawnThrust(VFX_SLASH_PRESET_FORGED_STEEL, launch, c->forward,
                                  m->reach, 0.18f, 0.26f, 1.0f);
            VFX_MartialShockCone_Spawn(launch, c->forward, VC_MAT_METAL, 2.25f, 0.72f, 0.24f);
            VFX_SteelGlint_Spawn(tip, c->forward, 0.95f, 0.20f);
            VFX_ComposeRibbonBurstVariant(launch, VC_MAT_METAL, 0.72f, 0.85f, VFX_RIBBON_BURST_OUTWARD);
            Wind_SpawnRadialBlast(launch, 2.4f, 6.0f, 0.20f);
            PlayImpactSound(EFFECT_PRESET_METAL_SHARD);
            break;
        }
        case NHQ_KIND_WOOD_VINE: {
            Vector3 bindPt = Vector3Add(groundPt, Vector3Scale(c->forward, m->reach * 0.72f));
            VFX_ComposeRibbonBurstVariant(Vector3Add(bindPt, (Vector3){ 0.0f, 0.55f, 0.0f }),
                                          VC_MAT_WOOD, 0.62f, 0.55f, VFX_RIBBON_BURST_OUTWARD);
            EmitBreathLeaves(Vector3Add(bindPt, (Vector3){ 0.0f, 0.30f, 0.0f }), 22,
                             3301u + (unsigned)id * 17u);
            PlayImpactSound(EFFECT_PRESET_WOOD_BLOOM);
            break;
        }
        case NHQ_KIND_WATER_WAVE: {
            Vector3 waveStart = Vector3Add(origin, Vector3Scale(c->forward, 0.55f));
            Vector3 waveEnd = Vector3Add(waveStart, Vector3Scale(c->forward, m->reach));
            LiquidSWEDesc desc = LiquidSWE_DefaultDesc();
            desc.pattern = LIQUID_SWE_PATTERN_TIDAL_WAVE;
            desc.source = waveStart;
            desc.target = waveEnd;
            desc.waveHeight = 0.96f;
            desc.waveSpeed = 14.0f;
            desc.width = 3.8f;
            desc.length = m->reach;
            desc.duration = 0.85f;
            desc.curlIntensity = 1.0f;
            desc.deepColor = ELEMENT_COLOR_WATER;
            desc.cryoMode = 0.0f;
            desc.emitCrestSpray = true;
            desc.emitWetGround = false;
            desc.fastMartialStrike = true;
            desc.allowCompactBounds = true;
            c->vfxHandle = LiquidSWE_Spawn(&desc);
            VFX_MartialShockCone_Spawn(Vector3Add(chest, Vector3Scale(c->forward, 0.45f)),
                                       c->forward, VC_MAT_WATER, 2.35f, 0.92f, 0.28f);
            SpawnWaterSplash(Vector3Add(origin, Vector3Scale(c->forward, 1.35f)), c->forward, 0.45f, 0.65f);
            Wind_SpawnRadialBlast(waveStart, 2.6f, 6.5f, 0.25f);
            PlayImpactSound(EFFECT_PRESET_WATER_SPLASH);
            break;
        }
        case NHQ_KIND_FIRE_BURST: {
            Vector3 impactPt = Vector3Add(chest, Vector3Scale(c->forward, 1.60f));
            Vector3 scorchPt = { impactPt.x, groundY, impactPt.z };
            EmitFistFlamePuff(impactPt, 0.30f, 0.32f, 52, true);
            VFX_ComposeFireballBurst(impactPt, VC_MAT_FIRE, 0.82f, 0.78f);
            VFX_MartialShockCone_Spawn(impactPt, c->forward, VC_MAT_FIRE, 2.25f, 0.95f, 0.26f);
            VFX_ComposeEmberBurst(impactPt, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_FIRE, 1.05f, 0.80f);
            VFX_ComposeDecalVariant(scorchPt, VC_MAT_FIRE, 1.30f, 0.65f, 0.85f, VFX_DECAL_VARIANT_SCORCH);
            Wind_SpawnRadialBlast(impactPt, 2.6f, 7.5f, 0.22f);
            CameraFX_Shake(0.28f);
            PlayImpactSound(EFFECT_PRESET_FIRE_EXPLOSION);
            break;
        }
        case NHQ_KIND_EARTH_STOMP: {
            VFX_EarthSpikeConfig spikeCfg = VFX_EarthSpike_DefaultConfig();
            VFX_EarthSpike_ApplyPreset(&spikeCfg, VFX_EARTH_SPIKE_PRESET_EARTH_SPIKES);
            spikeCfg.shape = VFX_EARTH_SPIKE_SHAPE_OBELISK;
            spikeCfg.style = VFX_EARTH_SPIKE_STYLE_SOIL;
            spikeCfg.formation = VFX_EARTH_SPIKE_FORMATION_RING;
            spikeCfg.exitMode = VFX_EARTH_SPIKE_EXIT_SHATTER;
            spikeCfg.facetCount = 5;
            spikeCfg.heightSegments = 5;
            spikeCfg.jaggedness = 0.72f;
            spikeCfg.spikeCount = 7;
            spikeCfg.formationRadius = 1.45f;
            spikeCfg.height = 0.78f;
            spikeCfg.baseRadius = 0.34f;
            spikeCfg.topRadiusRatio = 0.30f;
            spikeCfg.tiltMaxDeg = 42.0f;
            spikeCfg.baseColor = (Color){ 126, 94, 62, 255 };
            spikeCfg.accentColor = (Color){ 186, 146, 92, 255 };
            spikeCfg.staggerDelay = 0.0f;
            spikeCfg.eruptDuration = 0.07f;
            spikeCfg.holdDuration = 0.34f;
            spikeCfg.retractDuration = 0.18f;
            spikeCfg.emissionIntensity = 0.0f;
            spikeCfg.emitDust = true;
            spikeCfg.emitDebris = true;
            spikeCfg.debrisChips = 10;
            spikeCfg.spawnGroundCrack = false;
            spikeCfg.groundWaveBurst = false;
            VFX_ComposeEarthSpikeEx(groundPt, groundPt, &spikeCfg);

            VFX_EarthCrackConfig ccfg = VFX_EarthCrack_DefaultConfig();
            VFX_EarthCrack_ApplyStyle(&ccfg, VFX_EARTH_CRACK_STYLE_ANCIENT_EARTH);
            ccfg.mainWidth = 0.14f;
            ccfg.branchWidth = 0.045f;
            ccfg.depth = 0.045f;
            ccfg.jaggedness = 0.40f;
            ccfg.radialBranchCount = 6;
            ccfg.subBranchDensity = 1;
            ccfg.spreadDuration = 0.10f;
            ccfg.holdDuration = 0.90f;
            ccfg.fadeDuration = 0.40f;
            ccfg.veinGlowIntensity = 0.45f;
            ccfg.glowColor = ELEMENT_COLOR_EARTH;
            VFX_ComposeEarthCrackRadial(groundPt, m->reach * 0.85f, &ccfg);
            VFX_ComposeGroundDustRing(groundPt, VC_MAT_EARTH, 1.50f, 0.55f);
            VFX_ComposeImpactDustVariant(groundPt, VC_MAT_EARTH, 1.25f, 0.55f, VFX_IMPACT_DUST_VARIANT_DUST_PUFF);
            VFX_ComposeDebrisShards((Vector3){ origin.x, origin.y + 0.22f, origin.z },
                                    (Vector3){ 0.0f, 3.8f, 0.0f }, VC_MAT_EARTH, 0.14f, 12);
            VFX_MartialShockCone_Spawn((Vector3){ origin.x, origin.y + 0.90f, origin.z },
                                       c->forward, VC_MAT_EARTH, 2.40f, 1.15f, 0.28f);
            Wind_SpawnRadialBlast(groundPt, 3.0f, 8.0f, 0.28f);
            CameraFX_Shake(0.45f);
            PlayImpactSound(EFFECT_PRESET_EARTH_CRACK);
            break;
        }
        case NHQ_KIND_DUONG_KHI: {
            VFX_ShockRingDesc sw = VFX_ShockRing_DefaultDesc(VFX_SHOCK_RING_PULSE);
            sw.inward = true;
            sw.intensity = 0.45f;
            VFX_SpawnShockRingEx(groundPt, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_WOOD, 1.55f, 0.55f, &sw);
            VFX_ComposeRibbonBurstVariant(chest, VC_MAT_WOOD, 0.88f, 0.72f, VFX_RIBBON_BURST_VORTEX_CONVERGE);
            VFX_ComposeCleanseBurst(origin, VC_MAT_WOOD, 1.25f);
            EmitBreathLeaves(origin, 14, 4409u + (unsigned)id * 23u);
            break;
        }
        case NHQ_KIND_HO_THE: {
            if (s_shieldHandle[id] >= 0) VFX_ShieldShell_Stop(s_shieldHandle[id]);
            VFX_ShieldDesc sd = VFX_Shield_DefaultDesc(VFX_SHIELD_PRESET_CHANKHI);
            sd.groundMode = VFX_SHIELD_GROUND_SUNKEN;
            sd.opacity = 0.58f;
            sd.emission = 0.62f;
            sd.usePresetColors = true;
            s_shieldHandle[id] = VFX_Shield_SpawnEx(origin, VC_MAT_TAIJI, 1.32f, 0.90f, &sd);
            s_shieldTimeLeft[id] = NHQ_SHIELD_DURATION;
            VFX_ComposeCleanseBurst(origin, VC_MAT_TAIJI, 1.35f);
            break;
        }
    }
}

static void Release(NHQMove *m, int id, NHQCast *c) {
    const VoHocSkillDef *d = m->def;
    SpawnReleaseVFX(m, id, c);
    if (c->replay) return;

    if (m->kind == NHQ_KIND_DUONG_KHI) {
        float mana = Amount(d, VH_FX_MANA);
        float heal = Amount(d, VH_FX_HEAL);
        s_regenTimeLeft[id] = NHQ_REGEN_DURATION;
        s_regenManaRate[id] = mana / NHQ_REGEN_DURATION;
        s_regenHealRate[id] = (heal * c->scale) / NHQ_REGEN_DURATION;
        s_petalAccum[id] = 0.0f;
        return;
    }
    if (m->kind == NHQ_KIND_HO_THE) {
        float shield = Amount(d, VH_FX_SHIELD);
        if (shield > 0.0f) Entity_AddShield(id, shield * c->scale, NHQ_SHIELD_DURATION);
        if (Amount(d, VH_FX_CLEANSE) > 0.0f) Entity_Cleanse(id);
        if (Amount(d, VH_FX_BLOCK) > 0.0f) {
            int deflected = Combat_DeflectProjectilesInRadius(c->origin, 2.2f, id);
            if (deflected > 0) {
                VFX_ComposeDeflectFlash((Vector3){ c->origin.x, c->origin.y + 1.0f, c->origin.z },
                                        c->forward, VC_MAT_TAIJI, 0.95f);
            }
        }
        return;
    }

    int ids[MAX_AGENTS];
    float queryRadius = sqrtf(m->reach * m->reach + m->height * m->height) + 0.5f;
    int count = Entity_GetNearbyTargets(c->origin, queryRadius, ids, MAX_AGENTS);
    float cosLimit = cosf(m->halfAngle);
    int hitCount = 0;
    for (int i = 0; i < count; i++) {
        if (m->maxTargets > 0 && hitCount >= m->maxTargets) break;
        int target = ids[i];
        if (target == id || !Entity_CanDamageTarget(id, target)) continue;
        const Agent *a = Entity_GetAgent(target);
        if (!a) continue;
        Vector3 delta = Vector3Subtract(a->position, c->origin);
        if (fabsf(delta.y) > m->height) continue;
        delta.y = 0.0f;
        bool inHit = false;
        if (m->kind == NHQ_KIND_METAL_PIERCE) {
            float along = Vector3DotProduct(delta, c->forward);
            float perpSq = fmaxf(0.0f, Vector3LengthSqr(delta) - along * along);
            inHit = (along >= 0.0f && along <= m->reach && perpSq <= m->halfWidth * m->halfWidth);
        } else if (m->kind == NHQ_KIND_EARTH_STOMP) {
            inHit = (Vector3LengthSqr(delta) <= m->reach * m->reach);
        } else {
            float distSq = Vector3LengthSqr(delta);
            float dist = sqrtf(distSq);
            inHit = (dist <= m->reach && (dist < 0.05f || Vector3DotProduct(delta, c->forward) >= dist * cosLimit));
        }
        if (!inHit) continue;
        if (ApplyStrikeHit(m, id, c, target)) hitCount++;
    }
    if (hitCount > 0) {
        if (m->kind == NHQ_KIND_METAL_PIERCE || m->kind == NHQ_KIND_FIRE_BURST) {
            TimeFX_Hitstop(0.035f, 0.08f);
        } else if (m->kind == NHQ_KIND_EARTH_STOMP) {
            TimeFX_Hitstop(0.055f, 0.07f);
        }
        ApplySetSynergy(id, d->element);
    }
}

static void TickAgentTimers(int id, float dt) {
    if (s_minorIcd[id] > 0.0f) s_minorIcd[id] = fmaxf(0.0f, s_minorIcd[id] - dt);
    if (s_cycleIcd[id] > 0.0f) s_cycleIcd[id] = fmaxf(0.0f, s_cycleIcd[id] - dt);
    if (s_lastHitTimer[id] > 0.0f) {
        s_lastHitTimer[id] = fmaxf(0.0f, s_lastHitTimer[id] - dt);
        if (s_lastHitTimer[id] <= 0.0f) s_lastHitElement[id] = -1;
    }
    if (s_shieldTimeLeft[id] > 0.0f) {
        const Agent *a = Entity_GetAgent(id);
        s_shieldTimeLeft[id] = fmaxf(0.0f, s_shieldTimeLeft[id] - dt);
        if (!a || !a->active || a->health <= 0.0f || s_shieldTimeLeft[id] <= 0.0f) {
            if (s_shieldHandle[id] >= 0) {
                VFX_ShieldShell_Stop(s_shieldHandle[id]);
                s_shieldHandle[id] = -1;
            }
            s_shieldTimeLeft[id] = 0.0f;
        } else if (s_shieldHandle[id] >= 0) {
            VFX_ShieldShell_SetTransform(s_shieldHandle[id], a->position);
        }
    }
    if (s_regenTimeLeft[id] > 0.0f) {
        const Agent *a = Entity_GetAgent(id);
        if (!a || !a->active || a->health <= 0.0f) {
            s_regenTimeLeft[id] = 0.0f;
            return;
        }
        float step = fminf(dt, s_regenTimeLeft[id]);
        s_regenTimeLeft[id] -= step;
        if (s_regenManaRate[id] > 0.0f) Entity_RestoreMana(id, s_regenManaRate[id] * step);
        if (s_regenHealRate[id] > 0.0f) Entity_Heal(id, s_regenHealRate[id] * step);
        s_petalAccum[id] += step;
        if (s_petalAccum[id] >= 0.45f) {
            s_petalAccum[id] = 0.0f;
            EmitBreathLeaves(a->position, 4,
                             5501u + (unsigned)id * 13u + (unsigned)(s_regenTimeLeft[id] * 10.0f));
        }
    }
}

void NHQ_Update(NHQMove *m, float dt) {
    if (dt <= 0.0f) return;
    if (m->kind == NHQ_KIND_DUONG_KHI) {
        for (int id = 0; id < MAX_AGENTS; id++) TickAgentTimers(id, dt);
    }
    if (!m->count) return;
    for (int id = 0; id < MAX_AGENTS; id++) {
        NHQCast *c = &m->casts[id];
        if (!c->active) continue;
        const Agent *a = Entity_GetAgent(id);
        float windup = m->def->castSecs;
        if (!c->replay && (!a || !a->active || a->health <= 0.0f || a->vState == AGENT_RING_OUT_FALLING ||
            (c->age < windup && (Entity_IsStunned(id) || Entity_IsFrozen(id))))) {
            NHQ_Abort(m, id);
            continue;
        }
        if (a && a->active) c->origin = a->position;
        c->age += dt;

        if (c->age < windup) {
            Vector3 hand = CasterRightHand(id, c->origin, c->forward);
            if (m->kind == NHQ_KIND_METAL_PIERCE && !c->windupFxDone) {
                c->windupFxDone = true;
                Vector3 guard = Vector3Add((Vector3){ c->origin.x, c->origin.y + 1.12f, c->origin.z },
                                           Vector3Scale(c->forward, 0.38f));
                VFX_SteelGlint_Spawn(guard, c->forward, 0.58f, windup + 0.02f);
            } else if (m->kind == NHQ_KIND_WATER_WAVE && !c->windupFxDone) {
                c->windupFxDone = true;
                Vector3 palmMid = Vector3Add((Vector3){ c->origin.x, c->origin.y + 1.05f, c->origin.z },
                                             Vector3Scale(c->forward, 0.62f));
                VFX_ShockRingDesc sw = VFX_ShockRing_DefaultDesc(VFX_SHOCK_RING_PULSE);
                sw.inward = true;
                sw.intensity = 0.42f;
                VFX_SpawnShockRingEx(palmMid, c->forward, VC_MAT_WATER, 0.72f, windup + 0.04f, &sw);
            } else if (m->kind == NHQ_KIND_FIRE_BURST) {
                EmitFistFlamePuff(hand, 0.22f, 0.22f, 42, false);
            } else if (m->kind == NHQ_KIND_EARTH_STOMP && !c->windupFxDone) {
                c->windupFxDone = true;
                float groundY = VFX_GroundHeightFromMap(c->origin.x, c->origin.z, NULL) + 0.04f;
                VFX_ComposeGroundDustRing((Vector3){ c->origin.x, groundY, c->origin.z },
                                          VC_MAT_EARTH, 0.72f, 0.35f);
            }
        }
        if (m->kind == NHQ_KIND_METAL_PIERCE && c->vfxHandle >= 0) {
            float prog = Clamp((c->age - windup) / 0.28f, 0.0f, 1.0f);
            Vector3 p = Vector3Add((Vector3){ c->origin.x, c->origin.y + 1.12f, c->origin.z },
                                   Vector3Scale(c->forward, 0.40f + prog * m->reach));
            VFX_MetalLance_SetPos(c->vfxHandle, p, c->forward);
        }
        if (!c->released && c->age >= windup) {
            c->released = true;
            Release(m, id, c);
        }
        if (c->age >= windup + m->recovery) NHQ_Abort(m, id);
    }
}

Vector3 NHQ_Point(const NHQPose *p, float forward, float side, float height) {
    Vector3 v = Vector3Add(Vector3Scale(p->forward, forward), Vector3Scale(p->right, side));
    v.y = height;
    return Vector3Add(p->origin, v);
}

static float Ease(float t) {
    t = Clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

void NHQ_Draw(const NHQMove *m, void (*draw)(const NHQPose *)) {
    if (!m->count || !draw) return;
    for (int id = 0; id < MAX_AGENTS; id++) {
        const NHQCast *c = &m->casts[id];
        if (!c->active) continue;
        float windup = m->def->castSecs;
        float t = c->age / fmaxf(windup, 0.05f);
        NHQPose p = {
            .origin = c->origin, .forward = c->forward,
            .right = { -c->forward.z, 0.0f, c->forward.x },
            .age = c->age, .windup = windup, .recovery = m->recovery,
            .load = Ease(t / 0.70f), .snap = Ease((t - 0.65f) / 0.35f),
            .recoil = Ease((c->age - windup) / fmaxf(m->recovery, 0.05f)),
            .reach = m->reach, .yaw = atan2f(c->forward.x, c->forward.z), .caster = id
        };
        draw(&p);
    }
}
