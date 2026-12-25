#include "skills/wood/kho_moc_kiem_phap/kho_moc_kiem_phap.h"
#include "skills/skill_helper.h"
#include "character/character_model.h"
#include "entities/entities.h"
#include "core/composition/visual_composer.h"
#include "core/time_fx.h"
#include "environment/wind/wind_system.h"
#include "audio/audio_system.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * KHÔ MỘC KIẾM PHÁP — LẠC DIỆP TRỤY THIÊN (Wood / Mộc, Grounded Martial Tier 3)
 *
 * Restrained wuxia palette — NO afterimages, flares, lights, glowing ground
 * rings, or ink splashes. Only:
 *   1. Subtle Vô Ảnh (VFX_SLASH_PRESET_AIR_MACH) air-refraction blade cuts
 *   2. Dry autumn leaves (BODY_LAMINA_LEAF_DRY, WOOD_VINE_STYLE_GOLDEN_AMBER)
 *      peeling continuously off the real mixamorig:RightHand sword tip
 *   3. Flipbook earth dust & grit (VFX_IMPACT_DUST_VARIANT_DUST_PUFF +
 *      VFX_IMPACT_DUST_MEDIUM_EARTH), scattered using Thô Thiển Công Phu's
 *      motion-synced BACK_WAKE & arc-stepped tangent puff choreography
 *
 * Driven 1:1 by the 3-clip sword_tg chain (Skill_RequestAnimExact):
 *   Phase 0 — sword_tg_leap        (1.60s -> 1.00s, 1.60x): lift 0.00 -> 4.35m
 *   Phase 1 — sword_tg_dive_loop   (1.40s -> 1.12s, 1.25x): drop 4.35 -> 2.35m
 *   Phase 2 — sword_tg_plunge_land (1.60s -> 1.08s, 1.48x): baked 3.30 -> 0.87m
 * ============================================================================ */

#define KMKP_MAX_ACTIVE          4
#define KMKP_MAX_HIT_TRACK       16
#define KMKP_MAX_LEAVES_PER_CAST 260
#define KMKP_DUST_WAKE_MAX       8
#define KMKP_DUST_WAKE_STEP_M    0.58f

#define KMKP_LEAP_DUR            1.00f
#define KMKP_DIVE_DUR            1.12f
#define KMKP_LAND_DUR            1.08f
#define KMKP_TOTAL_DUR           (KMKP_LEAP_DUR + KMKP_DIVE_DUR + KMKP_LAND_DUR)

#define KMKP_APEX_OFFSET_Y       4.35f  /* + 0.95m local hips = 5.30m */
#define KMKP_DIVE_END_OFFSET_Y   2.35f  /* + 0.95m local hips = 3.30m (matches plunge_land[0]) */
#define KMKP_LEAP_FWD_FRAC       0.30f
#define KMKP_MIN_DASH_DIST       2.20f
#define KMKP_MAX_DASH_DIST       7.20f
#define KMKP_DEFAULT_DASH_DIST   4.80f

#define KMKP_BLADE_HILT_OFFSET_Y 0.10f
#define KMKP_BLADE_TIP_OFFSET_Y  0.85f
#define KMKP_RIBBON_FADE_SECS    0.24f

#define KMKP_DIVE_AOE_RADIUS     3.10f
#define KMKP_LAND_AOE_RADIUS     3.90f
#define KMKP_DIVE_GRAZE_DMG      2.00f
#define KMKP_LAND_DMG            16.00f
#define KMKP_LAND_BLEED_TOTAL    6.00f
#define KMKP_LAND_VULN_SECS      2.50f
#define KMKP_LAND_SLOW_SECS      1.80f
#define KMKP_LAND_KB_SPEED       2.80f

typedef enum {
    KMKP_PHASE_LEAP = 0,
    KMKP_PHASE_DIVE,
    KMKP_PHASE_LAND
} KmkpPhase;

typedef struct {
    bool         active;
    KmkpMove     move;
    int          ownerId;
    KmkpPhase    phase;
    float        elapsed;
    float        tipDistAccum;
    bool         hasPrevTip;
    Vector3      prevTip;
    Vector3      lastDustPos;
    int          dustWakeCount;
    Vector3      origin;
    Vector3      impactPos;
    Vector3      curPos;
    Vector3      dir;
    float        yaw;
    float        dashDist;
    int          ribbonHandle;
    int          leavesSpawned;
    unsigned int rngState;
    unsigned int leapFlags;
    unsigned int diveFlags;
    unsigned int landFlags;
    int          landHitIds[KMKP_MAX_HIT_TRACK];
    int          landHitCount;
} KmkpCastInst;

static KmkpCastInst s_casts[KMKP_MAX_ACTIVE];
static unsigned int s_castSeq = 1u;

/* ── Deterministic fast PRNG ────────────────────────────────────────────── */
static unsigned int Kmkp_NextU32(KmkpCastInst *c)
{
    unsigned int x = c->rngState;
    if (x == 0u) x = 0x6D2B79F5u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    c->rngState = x;
    return x;
}

static float Kmkp_Rand01(KmkpCastInst *c)
{
    return (float)(Kmkp_NextU32(c) & 0x00FFFFFFu) / (float)0x01000000u;
}

static float Kmkp_RandRange(KmkpCastInst *c, float lo, float hi)
{
    return lo + (hi - lo) * Kmkp_Rand01(c);
}

static VFX_WoodLeafShape Kmkp_PickLeafShape(KmkpCastInst *c)
{
    float r = Kmkp_Rand01(c);
    if (r < 0.55f) return WOOD_LEAF_SHAPE_MAPLE;
    if (r < 0.85f) return WOOD_LEAF_SHAPE_WILLOW;
    return WOOD_LEAF_SHAPE_OVAL;
}

static float Kmkp_GroundY(float x, float z)
{
    float g = VFX_GroundHeightFromMap(x, z, NULL);
    return (isfinite(g) && g >= -1000.0f) ? g : 0.0f;
}

static Vector3 Kmkp_FlatDir(Vector3 from, Vector3 to, bool *outZero)
{
    Vector3 d = { to.x - from.x, 0.0f, to.z - from.z };
    float l2 = d.x * d.x + d.z * d.z;
    if (l2 < 1e-4f) {
        if (outZero) *outZero = true;
        return (Vector3){ 0.0f, 0.0f, 1.0f };
    }
    if (outZero) *outZero = false;
    float inv = 1.0f / sqrtf(l2);
    return (Vector3){ d.x * inv, 0.0f, d.z * inv };
}

static bool Kmkp_WasHit(const int *ids, int count, int targetId)
{
    for (int i = 0; i < count; ++i) {
        if (ids[i] == targetId) return true;
    }
    return false;
}

static void Kmkp_MarkHit(int *ids, int *count, int targetId)
{
    if (*count < KMKP_MAX_HIT_TRACK) ids[(*count)++] = targetId;
}

static void Kmkp_SetPose(int agentId, Vector3 pos, float yaw, bool overridePos)
{
    SkillAgentPoseOverride pose = { 0 };
    pose.active       = true;
    pose.overridePos  = overridePos;
    pose.position     = pos;
    pose.yawRadians   = yaw;
    pose.pitchRadians = 0.0f; /* Inversion is baked inside sword_tg clips */
    pose.rollRadians  = 0.0f;
    pose.pivotY       = 0.90f;
    Skill_SetAgentPoseOverride(agentId, &pose);
}

/* ── Live sword hilt/tip kinematics (with safe analytical fallback) ─────── */
static void Kmkp_SampleBladeWorld(const KmkpCastInst *c, Vector3 *outHilt, Vector3 *outTip)
{
    const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(c->ownerId);
    if (anim && CharacterModel_IsLoaded()) {
        Vector3 hilt = { 0 }, tip = { 0 };
        if (SkillHelper_GetBoneWorldPos(anim, c->curPos, c->yaw, "mixamorig:RightHand",
                                        (Vector3){ 0.0f, KMKP_BLADE_HILT_OFFSET_Y, 0.0f }, &hilt) &&
            SkillHelper_GetBoneWorldPos(anim, c->curPos, c->yaw, "mixamorig:RightHand",
                                        (Vector3){ 0.0f, KMKP_BLADE_TIP_OFFSET_Y, 0.0f }, &tip)) {
            float d2 = Vector3DistanceSqr(hilt, c->curPos);
            if (isfinite(tip.x) && isfinite(tip.y) && isfinite(tip.z) && d2 < 25.0f) {
                *outHilt = hilt;
                *outTip  = tip;
                return;
            }
        }
    }

    float phaseAng = c->elapsed * 11.0f;
    Vector3 right = { -c->dir.z, 0.0f, c->dir.x };
    float localY = (c->phase == KMKP_PHASE_DIVE) ? 0.30f :
                   (c->phase == KMKP_PHASE_LAND) ? 0.85f : 1.25f;
    Vector3 hilt = Vector3Add(c->curPos, (Vector3){
        c->dir.x * 0.25f + right.x * 0.38f * cosf(phaseAng),
        localY,
        c->dir.z * 0.25f + right.z * 0.38f * cosf(phaseAng)
    });
    Vector3 dirFallback = (c->phase == KMKP_PHASE_DIVE)
        ? Vector3Normalize((Vector3){ c->dir.x * 0.25f + sinf(phaseAng) * 0.45f, -0.88f,
                                      c->dir.z * 0.25f + cosf(phaseAng) * 0.45f })
        : Vector3Normalize((Vector3){ c->dir.x * 0.72f + right.x * sinf(phaseAng) * 0.45f,
                                      0.32f, c->dir.z * 0.72f + right.z * sinf(phaseAng) * 0.45f });
    *outHilt = hilt;
    *outTip  = Vector3Add(hilt, Vector3Scale(dirFallback, 0.75f));
}

/* ── Flipbook earth dust (TTCP-style wake, hang drag & grit tuning) ────── */
static void Kmkp_EmitEarthDust(Vector3 pos, Vector3 dir, VFX_ImpactDustPreset preset,
                               VFX_ImpactDustShape shape, float scale, float severity01,
                               float opacityMul, float drag, float speedMul,
                               float buoyancy, bool isWake, bool snapToGround)
{
    VFX_ImpactDustConfig cfg = VFX_ImpactDust_DefaultConfig();
    VFX_ImpactDust_ApplyPreset(&cfg, preset);
    cfg.variant        = VFX_IMPACT_DUST_VARIANT_DUST_PUFF;
    cfg.shape          = shape;
    cfg.medium         = VFX_IMPACT_DUST_MEDIUM_EARTH;
    cfg.material       = VC_MAT_EARTH;
    cfg.direction      = dir;
    cfg.scale          = scale;
    cfg.severity01     = severity01;
    cfg.opacityMul     = opacityMul;
    cfg.lifetimeMul    = isWake ? 0.78f : 0.92f;
    cfg.hangDrag       = drag;
    cfg.speedMul       = speedMul;
    cfg.buoyancy       = buoyancy;
    if (isWake) {
        cfg.coreRatio   = 0.46f;
        cfg.ringRatio   = 0.24f;
        cfg.streakRatio = 0.64f;
        cfg.gritRatio   = 0.58f;
    }
    cfg.collideGround  = snapToGround;
    cfg.useWorldGround = snapToGround;
    if (snapToGround) pos.y = Kmkp_GroundY(pos.x, pos.z) + 0.04f;
    VFX_ComposeImpactDustEx(pos, &cfg);
}

static void Kmkp_EmitDustSweepRing(Vector3 center, float ringRadius, int steps,
                                   float baseYaw, float coneDeg, float scale,
                                   float severity01, float opacityMul, bool snapToGround)
{
    for (int i = 0; i < steps; ++i) {
        float ang = baseYaw + (2.0f * PI * (float)i) / (float)steps;
        Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
        Vector3 tangent = Vector3Normalize((Vector3){ -sinf(ang), 0.16f, cosf(ang) });
        Vector3 pt = Vector3Add(center, Vector3Scale(rad, ringRadius));

        VFX_ImpactDustConfig cfg = VFX_ImpactDust_DefaultConfig();
        VFX_ImpactDust_ApplyPreset(&cfg, VFX_IMPACT_DUST_PRESET_KICK);
        cfg.variant        = VFX_IMPACT_DUST_VARIANT_DUST_PUFF;
        cfg.medium         = VFX_IMPACT_DUST_MEDIUM_EARTH;
        cfg.material       = VC_MAT_EARTH;
        cfg.direction      = tangent;
        cfg.coneAngleDeg   = coneDeg;
        cfg.scale          = scale;
        cfg.severity01     = severity01;
        cfg.opacityMul     = opacityMul;
        cfg.lifetimeMul    = 0.78f;
        cfg.hangDrag       = 5.5f;
        cfg.speedMul       = 0.85f;
        cfg.buoyancy       = 0.05f;
        cfg.recoilRatio    = 0.06f;
        cfg.coreRatio      = 0.46f;
        cfg.ringRatio      = 0.22f;
        cfg.streakRatio    = 0.62f;
        cfg.gritRatio      = 0.65f;
        cfg.collideGround  = snapToGround;
        cfg.useWorldGround = snapToGround;
        if (snapToGround) pt.y = Kmkp_GroundY(pt.x, pt.z) + 0.06f;
        VFX_ComposeImpactDustEx(pt, &cfg);
    }
}

static void Kmkp_StepAirDustWake(KmkpCastInst *c, Vector3 pos)
{
    if (c->dustWakeCount >= KMKP_DUST_WAKE_MAX) return;
    Vector3 delta = Vector3Subtract(pos, c->lastDustPos);
    if (Vector3Length(delta) < KMKP_DUST_WAKE_STEP_M) return;

    float u = (float)c->dustWakeCount / (float)(KMKP_DUST_WAKE_MAX - 1);
    Vector3 moveDir = Vector3Normalize(delta);
    Vector3 backDir = Vector3Normalize(Vector3Add(Vector3Negate(moveDir),
                                                  (Vector3){ 0.0f, 0.20f, 0.0f }));
    Kmkp_EmitEarthDust(pos, backDir, VFX_IMPACT_DUST_PRESET_KICK,
                       VFX_IMPACT_DUST_SHAPE_BACK_WAKE,
                       Lerp(0.62f, 0.42f, u), Lerp(0.32f, 0.20f, u),
                       Lerp(0.56f, 0.36f, u), 5.5f, Lerp(0.95f, 0.68f, u),
                       -0.08f, true, false);
    c->lastDustPos = pos;
    c->dustWakeCount++;
}

/* ── Dry autumn leaf emitters (golden-amber dried wood, bounded budget) ─── */
static void Kmkp_EmitDryLeafCluster(KmkpCastInst *c, Vector3 origin, float radius,
                                    int count, Vector3 baseVel, float velSpread,
                                    float sizeScale, float lifeMin, float lifeMax)
{
    if (count <= 0 || c->leavesSpawned >= KMKP_MAX_LEAVES_PER_CAST) return;
    int remain = KMKP_MAX_LEAVES_PER_CAST - c->leavesSpawned;
    if (count > remain) count = remain;

    while (count > 0) {
        int chunk = (count > 6) ? 6 : count;

        VFX_FoliageSpawnParams p = VFX_FoliageSpawnParams_Default();
        p.kind            = BOTANICAL_KIND_LEAF;
        p.leafShape       = Kmkp_PickLeafShape(c);
        p.style           = WOOD_VINE_STYLE_GOLDEN_AMBER;
        p.origin          = origin;
        p.radius          = radius;
        p.count           = chunk;
        p.attached        = false;
        p.initialVelocity = baseVel;
        p.velocitySpread  = velSpread;
        p.mass            = 0.0f; /* Derived from BODY_LAMINA_LEAF_DRY */
        p.densityKgM3     = 0.0f;
        p.size            = 0.13f * sizeScale * Kmkp_RandRange(c, 0.85f, 1.25f);
        p.growth          = 1.0f;
        p.lifetime        = Kmkp_RandRange(c, lifeMin, lifeMax);
        p.seed            = Kmkp_NextU32(c);
        p.bodyMaterial    = BODY_LAMINA_LEAF_DRY;

        VFX_FoliageSystem_SpawnCluster(&p);
        c->leavesSpawned += chunk;
        count -= chunk;
    }
}

static void Kmkp_EmitLeafRing(KmkpCastInst *c, Vector3 center, float innerR,
                              int totalLeaves, float outSpeed, float upSpeed,
                              float swirlSpeed, float lifeMin, float lifeMax)
{
    if (totalLeaves <= 0 || c->leavesSpawned >= KMKP_MAX_LEAVES_PER_CAST) return;
    int spokes = (totalLeaves > 16) ? 16 : totalLeaves;
    int perSpoke = totalLeaves / spokes;
    int extra = totalLeaves % spokes;
    float baseAng = Kmkp_RandRange(c, 0.0f, 2.0f * PI);

    for (int i = 0; i < spokes; ++i) {
        int n = perSpoke + ((i < extra) ? 1 : 0);
        if (n <= 0) continue;
        float ang = baseAng + (2.0f * PI * (float)i) / (float)spokes + Kmkp_RandRange(c, -0.14f, 0.14f);
        Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
        Vector3 tan = { -rad.z, 0.0f, rad.x };
        float rJit = innerR * Kmkp_RandRange(c, 0.80f, 1.22f);
        Vector3 pos = {
            center.x + rad.x * rJit,
            center.y + Kmkp_RandRange(c, 0.06f, 0.24f),
            center.z + rad.z * rJit
        };
        float sp = outSpeed   * Kmkp_RandRange(c, 0.72f, 1.30f);
        float up = upSpeed    * Kmkp_RandRange(c, 0.65f, 1.40f);
        float sw = swirlSpeed * Kmkp_RandRange(c, 0.70f, 1.30f);
        Vector3 vel = {
            rad.x * sp + tan.x * sw,
            up,
            rad.z * sp + tan.z * sw
        };
        Kmkp_EmitDryLeafCluster(c, pos, 0.15f, n, vel, 0.90f,
                                Kmkp_RandRange(c, 0.90f, 1.18f), lifeMin, lifeMax);
    }
}

static void Kmkp_StreamLeavesFromTip(KmkpCastInst *c, Vector3 tip, float dt,
                                     float stepDist, int burstCount, float inheritFrac,
                                     float liftY, float spread)
{
    if (!c->hasPrevTip) {
        c->prevTip = tip;
        c->hasPrevTip = true;
        return;
    }

    Vector3 delta = Vector3Subtract(tip, c->prevTip);
    float dist = Vector3Length(delta);
    Vector3 tipVel = (dt > 1e-4f) ? Vector3Scale(delta, 1.0f / dt) : (Vector3){ 0 };
    float vLen = Vector3Length(tipVel);
    if (vLen > 16.0f) tipVel = Vector3Scale(tipVel, 16.0f / vLen);

    c->tipDistAccum += dist;
    if (c->tipDistAccum >= stepDist && c->leavesSpawned < KMKP_MAX_LEAVES_PER_CAST) {
        c->tipDistAccum = fmodf(c->tipDistAccum, stepDist);

        Vector3 refUp = (fabsf(tipVel.y) < 0.9f * fmaxf(vLen, 1.0f))
            ? (Vector3){ 0.0f, 1.0f, 0.0f } : (Vector3){ 1.0f, 0.0f, 0.0f };
        Vector3 perp = (vLen > 0.25f)
            ? Vector3Normalize(Vector3CrossProduct(tipVel, refUp))
            : (Vector3){ -c->dir.z, 0.0f, c->dir.x };

        Vector3 spawnPos = Vector3Add(tip, Vector3Scale(perp, Kmkp_RandRange(c, -0.09f, 0.09f)));
        Vector3 vel = Vector3Scale(tipVel, inheritFrac);
        float vl = Vector3Length(vel);
        if (vl > 4.4f) vel = Vector3Scale(vel, 4.4f / vl);
        vel.y += liftY + Kmkp_RandRange(c, -0.15f, 0.40f);
        vel = Vector3Add(vel, Vector3Scale(perp, Kmkp_RandRange(c, -0.60f, 0.60f)));

        Kmkp_EmitDryLeafCluster(c, spawnPos, 0.08f, burstCount, vel, spread,
                                1.0f, 3.0f, 4.6f);
    }

    c->prevTip = tip;
}

/* ── Restrained Vô Ảnh (Air Mach) air-refraction cuts ───────────────────── */
static void Kmkp_SpawnVoAnhCut(Vector3 origin, Vector3 dir, float radius, float width,
                               float arcDeg, float tiltDeg, float duration)
{
    VFX_SlashConfig sc = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AIR_MACH);
    sc.shape       = VFX_SLASH_SHAPE_ARC;
    sc.origin      = origin;
    sc.dir         = dir;
    sc.planeNormal = (Vector3){ 0.0f, 0.0f, 0.0f };
    sc.radius      = radius;
    sc.width       = width;
    sc.arcDeg      = arcDeg;
    sc.tiltDeg     = tiltDeg;
    sc.twist       = 0.14f;
    sc.airEdge     = 0.24f;
    sc.glow        = 0.55f;
    sc.duration    = duration;
    sc.scale       = 0.92f;
    VFX_Slash_Spawn(&sc);
}

static void Kmkp_SpawnVoAnhSever(Vector3 startPos, Vector3 endPos, float width, float duration)
{
    Vector3 d = Vector3Subtract(endPos, startPos);
    if (Vector3LengthSqr(d) < 0.01f) return;
    VFX_SlashConfig sc = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AIR_MACH);
    sc.shape    = VFX_SLASH_SHAPE_SEVER_LINE;
    sc.origin   = startPos;
    sc.endPos   = endPos;
    sc.dir      = Vector3Normalize(d);
    sc.width    = width;
    sc.airEdge  = 0.26f;
    sc.glow     = 0.55f;
    sc.duration = duration;
    sc.scale    = 0.90f;
    VFX_Slash_Spawn(&sc);
}

static void Kmkp_SpawnDiveThrust(const KmkpCastInst *c, Vector3 tipPos, float yawFanDeg,
                                 float length, float dur)
{
    float ang = yawFanDeg * DEG2RAD;
    Vector3 aim = Vector3Normalize((Vector3){
        c->dir.x * cosf(ang) - c->dir.z * sinf(ang),
        -1.95f,
        c->dir.x * sinf(ang) + c->dir.z * cosf(ang)
    });
    VFX_Slash_SpawnThrust(VFX_SLASH_PRESET_AIR_MACH, tipPos, aim, length, 0.0f, dur, 0.78f);
    Audio_PlaySFXAt(SFX_MARTIAL_SWING, tipPos);
}

/* ── Combat hit helpers ─────────────────────────────────────────────────── */
static void Kmkp_ApplyDiveGraze(const KmkpCastInst *c, Vector3 centerXZ)
{
    Vector3 ground = { centerXZ.x, Kmkp_GroundY(centerXZ.x, centerXZ.z), centerXZ.z };
    int ids[16];
    int n = Entity_GetNearbyTargets(ground, KMKP_DIVE_AOE_RADIUS, ids, 16);
    for (int i = 0; i < n; ++i) {
        int tid = ids[i];
        if (tid == c->ownerId || !Entity_CanDamageTarget(c->ownerId, tid)) continue;
        const Agent *tgt = Entity_GetAgent(tid);
        if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;
        Entity_ApplyDamageFrom(tid, c->ownerId, KMKP_DIVE_GRAZE_DMG, 1.0f,
                               (Vector3){ 0.0f, 0.0f, 0.0f });
    }
}

static void Kmkp_ApplyPlungeImpact(KmkpCastInst *c, Vector3 landPos)
{
    int ids[16];
    int n = Entity_GetNearbyTargets(landPos, KMKP_LAND_AOE_RADIUS, ids, 16);
    int hitAny = 0;
    for (int i = 0; i < n; ++i) {
        int tid = ids[i];
        if (tid == c->ownerId || Kmkp_WasHit(c->landHitIds, c->landHitCount, tid)) continue;
        if (!Entity_CanDamageTarget(c->ownerId, tid)) continue;
        const Agent *tgt = Entity_GetAgent(tid);
        if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

        Kmkp_MarkHit(c->landHitIds, &c->landHitCount, tid);
        bool zero = false;
        Vector3 outDir = Kmkp_FlatDir(landPos, tgt->position, &zero);
        if (zero) outDir = c->dir;

        Entity_ApplyDamageFrom(tid, c->ownerId, KMKP_LAND_DMG, 1.0f,
                               Vector3Scale(outDir, KMKP_LAND_KB_SPEED));
        Entity_ApplyStatus(tid, STATUS_BLEED, KMKP_LAND_BLEED_TOTAL / 3.0f, 3.0f, c->ownerId);
        Entity_ApplyStatus(tid, STATUS_VULNERABLE, 0.25f, KMKP_LAND_VULN_SECS, c->ownerId);
        Entity_AddModifier(tid, 0.70f, KMKP_LAND_SLOW_SECS);
        hitAny++;
    }
    if (hitAny > 0) {
        TimeFX_Hitstop(0.048f, 0.08f);
        Audio_PlaySFXAt(SFX_MELEE_HIT, (Vector3){ landPos.x, landPos.y + 0.90f, landPos.z });
    }
}

static void Kmkp_Cleanup(KmkpCastInst *c)
{
    if (!c) return;
    if (c->ribbonHandle > 0) {
        VFX_Slash_EndWeaponRibbon(c->ribbonHandle);
        c->ribbonHandle = 0;
    }
    Skill_ClearAgentPoseOverride(c->ownerId);
}

/* ── Lifecycle ──────────────────────────────────────────────────────────── */
void Kmkp_Init(KmkpMove move)
{
    (void)move;
}

void Kmkp_Unload(KmkpMove move)
{
    for (int i = 0; i < KMKP_MAX_ACTIVE; ++i) {
        if (s_casts[i].active && s_casts[i].move == move) {
            Kmkp_Cleanup(&s_casts[i]);
            s_casts[i].active = false;
        }
    }
}

void Kmkp_Cast(KmkpMove move, int agentId, Vector3 start, Vector3 target)
{
    if (move != KMKP_LAC_DIEP_TRUY_THIEN) return;

    int slot = -1;
    for (int i = 0; i < KMKP_MAX_ACTIVE; ++i) {
        if (!s_casts[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        Kmkp_Cleanup(&s_casts[0]);
    }

    const Agent *caster = Entity_GetAgent(agentId);
    Vector3 origin = caster ? caster->position : start;
    origin.y = Kmkp_GroundY(origin.x, origin.z);

    bool zeroDir = false;
    Vector3 dir = Kmkp_FlatDir(origin, target, &zeroDir);
    float rawDist = zeroDir ? KMKP_DEFAULT_DASH_DIST
                            : Vector3Distance((Vector3){ origin.x, 0.0f, origin.z },
                                              (Vector3){ target.x, 0.0f, target.z });
    if (zeroDir && caster) {
        dir = (Vector3){ sinf(caster->facingYaw), 0.0f, cosf(caster->facingYaw) };
    }
    float dashDist = Clamp(rawDist, KMKP_MIN_DASH_DIST, KMKP_MAX_DASH_DIST);
    Vector3 impactPos = Vector3Add(origin, Vector3Scale(dir, dashDist));
    impactPos.y = Kmkp_GroundY(impactPos.x, impactPos.z);

    KmkpCastInst *c = &s_casts[slot];
    memset(c, 0, sizeof(*c));
    c->active       = true;
    c->move         = move;
    c->ownerId      = agentId;
    c->phase        = KMKP_PHASE_LEAP;
    c->origin       = origin;
    c->lastDustPos  = origin;
    c->impactPos    = impactPos;
    c->curPos       = origin;
    c->dir          = dir;
    c->yaw          = atan2f(dir.x, dir.z);
    c->dashDist     = dashDist;
    c->rngState     = (s_castSeq++ * 0x9E3779B9u) ^ 0xA511E9B3u ^ (unsigned int)(agentId + 1);
    c->ribbonHandle = VFX_Slash_BeginWeaponRibbon(VFX_SLASH_PRESET_AIR_MACH,
                                                  KMKP_RIBBON_FADE_SECS, 0.85f);

    Skill_RequestAnimExact(agentId, "sword_tg_leap", KMKP_LEAP_DUR);
    Kmkp_SetPose(agentId, c->curPos, c->yaw, true);
    Audio_PlaySFXAt(SFX_MARTIAL_SWING, origin);
}

static void Kmkp_UpdateLeap(KmkpCastInst *c, float dt, Vector3 hilt, Vector3 tip)
{
    (void)hilt;
    float norm = Clamp(c->elapsed / KMKP_LEAP_DUR, 0.0f, 1.0f);

    float liftT = Clamp((norm - 0.25f) / 0.75f, 0.0f, 1.0f);
    float easeY = 1.0f - powf(1.0f - liftT, 2.15f);
    float fwdD  = c->dashDist * KMKP_LEAP_FWD_FRAC * liftT;

    c->curPos = Vector3Add(c->origin, Vector3Scale(c->dir, fwdD));
    c->curPos.y = Kmkp_GroundY(c->curPos.x, c->curPos.z) + KMKP_APEX_OFFSET_Y * easeY;
    Kmkp_SetPose(c->ownerId, c->curPos, c->yaw, true);

    /* Liftoff: flipbook earth dust kick + ground dry leaves lifted by rising gust */
    if (!(c->leapFlags & 1u) && norm >= 0.25f) {
        c->leapFlags |= 1u;
        Kmkp_EmitEarthDust(c->origin, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_FOOTSTEP, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           0.90f, 0.50f, 0.80f, 5.3f, 0.92f, -0.06f, true, true);
        Wind_SpawnGust(c->origin, Vector3Normalize((Vector3){ c->dir.x * 0.25f, 1.0f, c->dir.z * 0.25f }),
                       2.8f, 8.2f, 0.36f);
        Kmkp_EmitLeafRing(c, c->origin, 0.90f, 26, 2.0f, 3.0f, 2.4f, 3.0f, 4.5f);
        c->lastDustPos = c->curPos;
    }

    /* Tuck inversion flourish (0.81): small scatter of dry leaves from blade tip */
    if (!(c->leapFlags & 2u) && norm >= 0.81f) {
        c->leapFlags |= 2u;
        Kmkp_EmitDryLeafCluster(c, tip, 0.20f, 12, (Vector3){ 0.0f, 0.9f, 0.0f }, 1.5f,
                                1.05f, 3.0f, 4.5f);
        Audio_PlaySFXAt(SFX_MARTIAL_SWING, tip);
    }

    if (norm >= 0.28f) {
        Kmkp_StreamLeavesFromTip(c, tip, dt, 0.22f, 2, 0.22f, 0.50f, 0.65f);
        Kmkp_StepAirDustWake(c, c->curPos);
    }

    if (c->elapsed >= KMKP_LEAP_DUR) {
        c->phase = KMKP_PHASE_DIVE;
        c->hasPrevTip = false;
        Skill_RequestAnimExact(c->ownerId, "sword_tg_dive_loop", KMKP_DIVE_DUR);
        Vector3 vortexPos = { c->curPos.x, c->curPos.y - 0.5f, c->curPos.z };
        Wind_SpawnVortex(vortexPos, (Vector3){ 0.0f, -1.0f, 0.0f }, 3.2f, 7.0f, 1.5f, 0.62f);
    }
}

static void Kmkp_UpdateDive(KmkpCastInst *c, float dt, Vector3 hilt, Vector3 tip)
{
    (void)hilt;
    float diveT = Clamp((c->elapsed - KMKP_LEAP_DUR) / KMKP_DIVE_DUR, 0.0f, 1.0f);
    float descEase = 0.72f * diveT + 0.28f * diveT * diveT;
    float fwdFrac  = KMKP_LEAP_FWD_FRAC + (1.0f - KMKP_LEAP_FWD_FRAC) * diveT;

    Vector3 p = Vector3Add(c->origin, Vector3Scale(c->dir, c->dashDist * fwdFrac));
    float targetG = Kmkp_GroundY(p.x, p.z);
    p.y = targetG + KMKP_APEX_OFFSET_Y
        + (KMKP_DIVE_END_OFFSET_Y - KMKP_APEX_OFFSET_Y) * descEase;
    c->curPos = p;
    Kmkp_SetPose(c->ownerId, c->curPos, c->yaw, true);

    /* Refresh helical wind so dry leaves spiral naturally down the plunge path */
    if (!(c->diveFlags & 128u) && diveT >= 0.50f) {
        c->diveFlags |= 128u;
        Vector3 vPos = { c->curPos.x, c->curPos.y - 0.8f, c->curPos.z };
        Wind_SpawnVortex(vPos, (Vector3){ 0.0f, -1.0f, 0.0f }, 3.4f, 7.8f, 1.8f, 0.60f);
    }

    /* Subtle Vô Ảnh thrusts + dry-leaf / faint dust beats locked to wrist peaks */
    if (!(c->diveFlags & 1u) && diveT >= 0.05f) {
        c->diveFlags |= 1u;
        Kmkp_SpawnDiveThrust(c, tip, 0.0f, 3.0f, 0.20f);
        Kmkp_ApplyDiveGraze(c, c->impactPos);
    }
    if (!(c->diveFlags & 2u) && diveT >= 0.25f) {
        c->diveFlags |= 2u;
        Kmkp_EmitDryLeafCluster(c, tip, 0.18f, 8, (Vector3){ 0.0f, 0.5f, 0.0f }, 1.6f,
                                1.02f, 3.0f, 4.5f);
    }
    if (!(c->diveFlags & 4u) && diveT >= 0.39f) {
        c->diveFlags |= 4u;
        Kmkp_EmitDryLeafCluster(c, tip, 0.18f, 8, (Vector3){ 0.0f, 0.4f, 0.0f }, 1.6f,
                                1.02f, 3.0f, 4.5f);
        Kmkp_ApplyDiveGraze(c, c->impactPos);
    }
    if (!(c->diveFlags & 8u) && diveT >= 0.52f) {
        c->diveFlags |= 8u;
        Kmkp_SpawnDiveThrust(c, tip, -10.0f, 3.2f, 0.19f);
    }
    if (!(c->diveFlags & 16u) && diveT >= 0.62f) {
        c->diveFlags |= 16u;
        Kmkp_ApplyDiveGraze(c, c->impactPos);
    }
    if (!(c->diveFlags & 32u) && diveT >= 0.70f) {
        c->diveFlags |= 32u;
        Kmkp_SpawnDiveThrust(c, tip, 0.0f, 3.4f, 0.20f);
    }
    /* Climax whip slash at norm=0.89: understated air cut + TTCP tangent dust sweep + leaf ring */
    if (!(c->diveFlags & 64u) && diveT >= 0.89f) {
        c->diveFlags |= 64u;
        Vector3 arcC = { c->curPos.x, c->curPos.y + 0.18f, c->curPos.z };
        Kmkp_SpawnVoAnhCut(arcC, c->dir, 1.85f, 0.28f, 220.0f, 12.0f, 0.26f);
        Kmkp_EmitLeafRing(c, arcC, 0.95f, 32, 3.2f, 0.8f, 3.5f, 3.2f, 4.6f);
        Kmkp_EmitDustSweepRing(arcC, 1.05f, 4, atan2f(c->dir.z, c->dir.x),
                              32.0f, 0.62f, 0.34f, 0.58f, false);
        Kmkp_ApplyDiveGraze(c, c->impactPos);
        Audio_PlaySFXAt(SFX_MARTIAL_SWING, arcC);
    }

    Kmkp_StreamLeavesFromTip(c, tip, dt, 0.16f, 2, 0.28f, 0.40f, 0.80f);
    Kmkp_StepAirDustWake(c, c->curPos);

    if (c->elapsed >= KMKP_LEAP_DUR + KMKP_DIVE_DUR) {
        c->phase = KMKP_PHASE_LAND;
        c->hasPrevTip = false;
        c->curPos = (Vector3){ c->impactPos.x, Kmkp_GroundY(c->impactPos.x, c->impactPos.z), c->impactPos.z };
        Skill_RequestAnimExact(c->ownerId, "sword_tg_plunge_land", KMKP_LAND_DUR);
        Kmkp_SetPose(c->ownerId, c->curPos, c->yaw, true);
    }
}

static void Kmkp_UpdateLand(KmkpCastInst *c, float dt, Vector3 hilt, Vector3 tip)
{
    (void)hilt;
    float landT = Clamp((c->elapsed - (KMKP_LEAP_DUR + KMKP_DIVE_DUR)) / KMKP_LAND_DUR, 0.0f, 1.0f);
    c->curPos = (Vector3){ c->impactPos.x, Kmkp_GroundY(c->impactPos.x, c->impactPos.z), c->impactPos.z };
    Kmkp_SetPose(c->ownerId, c->curPos, c->yaw, true);

    /* Sword-plant impact: thin Vô Ảnh seam, TTCP flipbook slam + radial earth sweep, autumn leaves */
    if (!(c->landFlags & 1u) && landT >= 0.13f) {
        c->landFlags |= 1u;
        Vector3 gPos = { c->curPos.x, c->curPos.y + 0.05f, c->curPos.z };

        Kmkp_SpawnVoAnhSever((Vector3){ gPos.x, gPos.y + 4.20f, gPos.z }, gPos, 0.24f, 0.22f);
        Kmkp_EmitEarthDust(c->curPos, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_GROUND_SLAM, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           1.35f, 0.86f, 0.92f, 5.1f, 1.08f, -0.14f, false, true);
        Kmkp_EmitDustSweepRing(c->curPos, 1.15f, 4, atan2f(c->dir.z, c->dir.x) + 0.40f,
                              32.0f, 0.72f, 0.40f, 0.72f, true);
        Wind_SpawnRadialBlast((Vector3){ gPos.x, gPos.y + 0.25f, gPos.z }, 6.0f, 10.5f, 0.55f);
        Kmkp_EmitLeafRing(c, c->curPos, 0.60f, 58, 4.4f, 2.1f, 2.1f, 3.2f, 4.8f);

        Audio_PlaySFXAt(SFX_CLASH, gPos);
        Kmkp_ApplyPlungeImpact(c, c->curPos);
    }

    /* Backflip extraction: subtle dirt kick + upward dry leaves pulled free */
    if (!(c->landFlags & 2u) && landT >= 0.36f) {
        c->landFlags |= 2u;
        Kmkp_EmitEarthDust(c->curPos, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_FOOTSTEP, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           0.72f, 0.36f, 0.66f, 5.3f, 0.88f, -0.06f, true, true);
        Kmkp_EmitDryLeafCluster(c, tip, 0.20f, 14, (Vector3){ 0.0f, 2.0f, 0.0f }, 1.4f,
                                1.02f, 3.0f, 4.4f);
        Audio_PlaySFXAt(SFX_MARTIAL_SWING, tip);
    }

    /* Heavy deep-crouch touchdown: flipbook earth puff + gentle rustle of settled leaves */
    if (!(c->landFlags & 4u) && landT >= 0.62f) {
        c->landFlags |= 4u;
        Kmkp_EmitEarthDust(c->curPos, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_FOOTSTEP, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           0.92f, 0.54f, 0.78f, 5.3f, 0.90f, -0.06f, true, true);
        Wind_SpawnRadialBlast((Vector3){ c->curPos.x, c->curPos.y + 0.10f, c->curPos.z },
                              3.8f, 4.4f, 0.35f);
        VFX_FoliageSystem_DetachInRadius(c->curPos, 2.4f, (Vector3){ 0.0f, 1.3f, 0.0f });
    }

    if (!(c->landFlags & 8u) && landT >= 0.72f) {
        c->landFlags |= 8u;
        if (c->ribbonHandle > 0) {
            VFX_Slash_EndWeaponRibbon(c->ribbonHandle);
            c->ribbonHandle = 0;
        }
    }

    if (landT < 0.13f || (landT >= 0.34f && landT <= 0.60f)) {
        Kmkp_StreamLeavesFromTip(c, tip, dt, 0.22f, 2, 0.24f, 0.50f, 0.68f);
    } else {
        c->prevTip = tip;
    }
}

void Kmkp_Update(KmkpMove move, float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;

    for (int i = 0; i < KMKP_MAX_ACTIVE; ++i) {
        KmkpCastInst *c = &s_casts[i];
        if (!c->active || c->move != move) continue;

        c->elapsed += dt;

        Vector3 hilt = { 0 }, tip = { 0 };
        Kmkp_SampleBladeWorld(c, &hilt, &tip);
        if (c->ribbonHandle > 0) {
            VFX_Slash_FeedWeaponSample(c->ribbonHandle, hilt, tip);
        }

        if (c->phase == KMKP_PHASE_LEAP) {
            Kmkp_UpdateLeap(c, dt, hilt, tip);
        } else if (c->phase == KMKP_PHASE_DIVE) {
            Kmkp_UpdateDive(c, dt, hilt, tip);
        } else {
            Kmkp_UpdateLand(c, dt, hilt, tip);
        }

        if (c->elapsed >= KMKP_TOTAL_DUR) {
            Kmkp_Cleanup(c);
            c->active = false;
        }
    }
}

void Kmkp_Draw(KmkpMove move)
{
    (void)move;
}
