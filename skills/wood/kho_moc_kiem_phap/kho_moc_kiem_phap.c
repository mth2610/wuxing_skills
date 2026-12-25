#include "skills/wood/kho_moc_kiem_phap/kho_moc_kiem_phap.h"
#include "skills/skill_helper.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "character/character_model.h"
#include "combat/combat.h"
#include "entities/entities.h"
#include "core/composition/visual_composer.h"
#include "core/motion/motion_fields.h"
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
 *
 * Move 2 — TẢO DIỆP HỒI PHONG (KMKP_TAO_DIEP_HOI_PHONG):
 *   Authored for `sword_km_low_drag_sweep` (2.30s, 138f @ 60fps, in-place XZ),
 *   with automatic fallback to `sword_heavy_spin_sweep` until that clip ships:
 *     - 0.23-0.42s (f14-f25): low dirt-drag scrape (BACK_WAKE dust + side leaves)
 *     - 0.42-0.85s (f25-f51): 270° ground-hugging scythe sweep + 4-step dust arc
 *     - 0.85-1.35s (f51-f81): windswept lean-back rising S-curve leaf ribbon
 *     - 1.43s (f86):          gongbu foot-plant dust puff
 *     - 1.48s (f89):          reverse diagonal Vô Ảnh sever + dry-leaf burst
 *     - 1.60-2.30s (f96-f138): dead-stop stillness hold & quiet recovery
 *
 * Move 3 — LÃO CHI XUYEN TÂM (KMKP_LAO_CHI_XUYEN_TAM):
 *   Authored for `sword_km_whip_pierce` (1.90s, 114f @ 60fps, in-place XZ),
 *   with automatic fallback to `sword_thrust_stab` until that clip ships:
 *     - 0.00-0.47s (f0-f28):   crane-bow coil + trembling leaves near left hand
 *     - 0.47-0.67s (f28-f40):  slingshot corkscrew burst + BACK_WAKE earth dust
 *     - 0.67s (f40):           razor Vô Ảnh thrust needle + leaf cone + line pierce
 *     - 0.93s (f56):           branch-shake rightward leaf flick + wind gust
 *     - 1.03-1.37s (f62-f82):  cross-over retreating step + foot-plant dust
 *
 * Moves 1-7 all match Lạc Diệp Trụy Thiên's multi-act cinematic caliber
 * (dramatic displacement, stillness/vacuum contrast, layered dry-leaf walls,
 * real helical wind vortices, thick TTCP flipbook dust, restrained Vô Ảnh):
 *   1. KMKP_LAO_CHI_XUYEN_TAM — Coil -> 6.5m piercing dash-through corridor
 *      -> suspended vacuum leaf tunnel -> delayed sideways wind-snap shear!
 *   2. KMKP_TAO_DIEP_HOI_PHONG — 4.5m dirt-carving blade skid -> twin 300°
 *      autumn leaf-wall sweeps -> hoisted curtain -> crushing split cleave!
 *   3. KMKP_KHO_MOC_PHAN_DIEN — Staggered triple-crescent wind-leaf volley
 *      culminating in a giant 14m churning cyclone wave that bursts at end!
 *   4. KMKP_LAC_DIEP_TU_PHUONG — 3-tier collapsing leaf tornado + dust bowl
 *      pulling enemies in -> vacuum hush -> crushing stomp root explosion!
 *   5. KMKP_LAC_DIEP_TRUY_THIEN — Leap -> inverted flurry -> sword-plant land!
 *   6. KMKP_KHO_DANG_HO_THAN  — Roaring counter-rotating autumn leaf fortress
 *      hugging caster + violent cross-cut shred burst on deflect!
 *   7. KMKP_THU_PHONG_BO      — Weightless 3.8m aerial Qinggong glide-step
 *      trailing a double-helix leaf slipstream + 5m landing empowerment ring!
 * ============================================================================ */

#define KMKP_MAX_ACTIVE          12
#define KMKP_MAX_PROJECTILES     16
#define KMKP_MAX_HIT_TRACK       16
#define KMKP_MAX_LEAVES_PER_CAST 420
#define KMKP_DUST_WAKE_MAX       14
#define KMKP_DUST_WAKE_STEP_M    0.55f

/* ── Move 1: Lạc Diệp Trụy Thiên ────────────────────────────────────────── */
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

#define KMKP_DIVE_AOE_RADIUS     3.10f
#define KMKP_LAND_AOE_RADIUS     3.90f
#define KMKP_DIVE_GRAZE_DMG      2.00f
#define KMKP_LAND_DMG            16.00f
#define KMKP_LAND_BLEED_TOTAL    6.00f
#define KMKP_LAND_VULN_SECS      2.50f
#define KMKP_LAND_SLOW_SECS      1.80f
#define KMKP_LAND_KB_SPEED       2.80f

/* ── Move 2: Tảo Diệp Hồi Phong (skid -> twin leaf-wall sweeps -> split) ── */
#define KMKP_SWEEP_CLIP_NAME     "sword_km_low_drag_sweep"
#define KMKP_SWEEP_FALLBACK_CLIP "sword_heavy_spin_sweep"
#define KMKP_SWEEP_TOTAL_DUR     2.35f
#define KMKP_SWEEP_DRAG_START    0.16f  /* f10 */
#define KMKP_SWEEP_DRAG_END      0.42f  /* f25 */
#define KMKP_SWEEP_APEX          0.62f  /* f37 */
#define KMKP_SWEEP_APEX_2        0.78f  /* f47 — twin upper wave */
#define KMKP_SWEEP_ARC_END       0.90f  /* f54 */
#define KMKP_SWEEP_RISE_PEAK     1.30f  /* f78 */
#define KMKP_SWEEP_FOOT_PLANT    1.43f  /* f86 */
#define KMKP_SWEEP_CUT_APEX      1.50f  /* f90 */
#define KMKP_SWEEP_DEAD_STOP     1.64f  /* f98 */

#define KMKP_SWEEP_MIN_DIST      2.60f
#define KMKP_SWEEP_MAX_DIST      5.20f
#define KMKP_SWEEP_DEFAULT_DIST  4.20f
#define KMKP_SWEEP_ARC_STEPS     6
#define KMKP_SWEEP_AOE_RADIUS    3.60f
#define KMKP_SWEEP_HIT_DMG       8.00f
#define KMKP_SWEEP_CUT_RANGE     3.70f
#define KMKP_SWEEP_CUT_DMG       10.00f
#define KMKP_SWEEP_CUT_BLEED     4.00f
#define KMKP_SWEEP_VULN_SECS     2.50f
#define KMKP_SWEEP_SLOW_SECS     2.00f
#define KMKP_SWEEP_CUT_KB_SPEED  2.40f

/* ── Move 1: Lão Chi Xuyên Tâm (coil -> 6.5m flash-through -> delayed snap) ─ */
#define KMKP_PIERCE_CLIP_NAME     "sword_km_whip_pierce"
#define KMKP_PIERCE_FALLBACK_CLIP "ual2_sword_dash"
#define KMKP_PIERCE_TOTAL_DUR     1.95f
#define KMKP_PIERCE_COIL_PEAK     0.28f
#define KMKP_PIERCE_SNAP_START    0.42f
#define KMKP_PIERCE_DASH_END      0.66f
#define KMKP_PIERCE_APEX          0.66f
#define KMKP_PIERCE_FLICK_PEAK    1.04f  /* delayed ghost-cut snap after stillness! */
#define KMKP_PIERCE_FLICK_END     1.18f
#define KMKP_PIERCE_RETREAT_PLANT 1.48f

#define KMKP_PIERCE_MIN_DIST      4.00f
#define KMKP_PIERCE_MAX_DIST      7.20f
#define KMKP_PIERCE_DEFAULT_DIST  6.20f
#define KMKP_PIERCE_RETREAT_DIST  0.55f
#define KMKP_PIERCE_HALF_WIDTH    1.05f
#define KMKP_PIERCE_DASH_DMG      8.00f
#define KMKP_PIERCE_SNAP_DMG      6.00f  /* 8 + 6 = 14.0 total matching codex */
#define KMKP_PIERCE_BLEED_TOTAL   5.00f
#define KMKP_PIERCE_VULN_SECS     1.80f
#define KMKP_PIERCE_KB_SPEED      2.20f

/* ── Move 3: Khô Mộc Phản Diện (staggered triple-crescent leaf volley) ──── */
#define KMKP_WAVE_CLIP_NAME       "sword_km_backhand_wave"
#define KMKP_WAVE_FALLBACK_CLIP   "sword_combo_double_slash"
#define KMKP_WAVE_CAST_DUR        1.45f
#define KMKP_WAVE_REL_1           0.26f
#define KMKP_WAVE_REL_2           0.46f
#define KMKP_WAVE_REL_3           0.72f
#define KMKP_WAVE_SPEED           21.0f
#define KMKP_WAVE_MAX_DIST        13.5f
#define KMKP_WAVE_RADIUS          0.95f
#define KMKP_WAVE_BIG_RADIUS      1.35f
#define KMKP_WAVE_SMALL_DMG       4.5f
#define KMKP_WAVE_BIG_DMG         8.5f   /* 4.5 + 4.5 + 8.5 = 17.5 total matching codex */
#define KMKP_WAVE_BLEED_TOTAL     4.0f
#define KMKP_WAVE_SLOW_SECS       2.0f

/* ── Move 4: Lạc Diệp Tứ Phương (3-tier leaf tornado -> hush -> stomp) ──── */
#define KMKP_GATHER_CLIP_NAME     "sword_km_spiral_gather"
#define KMKP_GATHER_FALLBACK_CLIP "sword_whirlwind_360_high"
#define KMKP_GATHER_TOTAL_DUR     1.85f
#define KMKP_GATHER_PULL_START    0.18f
#define KMKP_GATHER_HUSH_T        0.84f  /* dramatic brief vacuum hush before stomp */
#define KMKP_GATHER_STOMP_T       0.98f
#define KMKP_GATHER_RADIUS        4.80f
#define KMKP_GATHER_DMG           16.0f
#define KMKP_GATHER_ROOT_SECS     0.90f

/* ── Move 6: Khô Đằng Hộ Thân (roaring autumn leaf-wall fortress) ───────── */
#define KMKP_GUARD_CLIP_NAME      "sword_km_pine_guard"
#define KMKP_GUARD_FALLBACK_CLIP  "ual2_sword_block"
#define KMKP_GUARD_TOTAL_DUR      2.40f
#define KMKP_GUARD_PARRY_RADIUS   2.05f
#define KMKP_GUARD_SHIELD_HP      22.0f
#define KMKP_GUARD_SHIELD_SECS    3.50f

/* ── Move 7: Thu Phong Bộ (aerial Qinggong glide-step + leaf slipstream) ── */
#define KMKP_BREEZE_CLIP_NAME     "sword_km_breeze_step"
#define KMKP_BREEZE_FALLBACK_CLIP "kc_double_jump"
#define KMKP_BREEZE_TOTAL_DUR     1.35f
#define KMKP_BREEZE_GLIDE_DIST    3.80f
#define KMKP_BREEZE_GLIDE_H       1.10f
#define KMKP_BREEZE_AURA_RADIUS   5.20f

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
    int          sweepArcIdx;
    int          pierceSnapIdx;
    int          guardPulseIdx;
    MotionFieldHandle wakeHandle;
    bool         hasPrevWake;
    Vector3      prevWakePos;
    bool         usingCustomClip;
    int          skillIndex;
    int          team;
    int          deflectLeft;
    float        leafTrailAccum;
    Vector3      origin;
    Vector3      impactPos;
    Vector3      curPos;
    Vector3      dir;
    float        yaw;
    float        dashDist;
    int          leavesSpawned;
    unsigned int rngState;
    unsigned int leapFlags;
    unsigned int diveFlags;
    unsigned int landFlags;
    int          landHitIds[KMKP_MAX_HIT_TRACK];
    int          landHitCount;
    int          cutHitIds[KMKP_MAX_HIT_TRACK];
    int          cutHitCount;
} KmkpCastInst;

typedef struct {
    bool         active;
    int          ownerId;
    int          team;
    int          skillIndex;
    int          slotId;
    Vector3      pos;
    Vector3      dir;
    float        traveled;
    float        maxDist;
    float        radius;
    float        dmg;
    bool         isHeavy;
    float        dustAccum;
    float        leafAccum;
    unsigned int rngState;
    int          hitIds[KMKP_MAX_HIT_TRACK];
    int          hitCount;
} KmkpWaveProj;

static KmkpCastInst s_casts[KMKP_MAX_ACTIVE];
static KmkpWaveProj s_waves[KMKP_MAX_PROJECTILES];
static int          s_skillIdx[KMKP_MOVE_COUNT] = { -1, -1, -1, -1, -1, -1, -1 };
static unsigned int s_castSeq = 1u;

static const char *kKmkpSkillNames[KMKP_MOVE_COUNT] = {
    [KMKP_LAC_DIEP_TRUY_THIEN] = "KMKP_LAC_DIEP_TRUY_THIEN",
    [KMKP_TAO_DIEP_HOI_PHONG]  = "KMKP_TAO_DIEP_HOI_PHONG",
    [KMKP_LAO_CHI_XUYEN_TAM]   = "KMKP_LAO_CHI_XUYEN_TAM",
    [KMKP_KHO_MOC_PHAN_DIEN]   = "KMKP_KHO_MOC_PHAN_DIEN",
    [KMKP_LAC_DIEP_TU_PHUONG]  = "KMKP_LAC_DIEP_TU_PHUONG",
    [KMKP_KHO_DANG_HO_THAN]    = "KMKP_KHO_DANG_HO_THAN",
    [KMKP_THU_PHONG_BO]        = "KMKP_THU_PHONG_BO",
};

static void Kmkp_ResolveSkillIndices(void)
{
    int total = GetRegisteredSkillCount();
    for (int i = 0; i < KMKP_MOVE_COUNT; ++i) {
        if (s_skillIdx[i] >= 0) continue;
        for (int k = 0; k < total; ++k) {
            const char *nm = GetRegisteredSkillName(k);
            if (nm && strcmp(nm, kKmkpSkillNames[i]) == 0) {
                s_skillIdx[i] = k;
                const VoHocSkillDef *def = VoHoc_FindByName(nm);
                if (def) {
                    RegisterSkillManaCost(k, def->mana);
                    RegisterSkillCooldown(k, def->cooldown);
                    RegisterSkillCastAnimSeconds(k, def->castSecs);
                }
                break;
            }
        }
    }
}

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

static bool Kmkp_SampleTerrainHeight(float x, float z, void *ud, float *outH)
{
    (void)ud;
    if (!outH) return false;
    *outH = Kmkp_GroundY(x, z);
    return true;
}

static void Kmkp_EndWake(KmkpCastInst *c)
{
    if (!c || c->wakeHandle == MOTION_FIELD_INVALID) return;
    MotionFields_EndWake(c->wakeHandle);
    c->wakeHandle = MOTION_FIELD_INVALID;
    c->hasPrevWake = false;
}

static void Kmkp_StartWake(KmkpCastInst *c, float radiusM, float tailLife,
                           float emitDur, float velScale, float swirlMps)
{
    if (!c) return;
    Kmkp_EndWake(c);
    MotionWakeDesc wd = {
        .radiusM             = radiusM,
        .tailLifetimeSec     = tailLife,
        .emissionDurationSec = emitDur,
        .velocityScale       = velScale,
        .swirlMps            = swirlMps,
        .priority            = 12,
        .receiverMask        = MOTION_RECEIVER_ALL_ENV
    };
    c->wakeHandle = MotionFields_CreateWake(&wd);
    c->hasPrevWake = false;
}

static void Kmkp_RecordWake(KmkpCastInst *c, Vector3 pos, float dt, float minLiftY)
{
    if (!c || c->wakeHandle == MOTION_FIELD_INVALID) return;
    /* Couple wake height near ground canopy so grass bends and settled leaves lift */
    float gY = Kmkp_GroundY(pos.x, pos.z);
    if (pos.y > gY + 1.05f) pos.y = gY + 1.05f;
    if (pos.y < gY + 0.35f) pos.y = gY + 0.35f;

    Vector3 vel = Vector3Scale(c->dir, 8.0f);
    if (c->hasPrevWake && dt > 1e-4f) {
        vel = Vector3Scale(Vector3Subtract(pos, c->prevWakePos), 1.0f / dt);
        float spd = Vector3Length(vel);
        if (spd > 28.0f) vel = Vector3Scale(vel, 28.0f / spd);
    }
    if (vel.y < minLiftY) vel.y = minLiftY;
    MotionFields_RecordWake(c->wakeHandle, pos, vel, false);
    c->prevWakePos = pos;
    c->hasPrevWake = true;
}

static void Kmkp_SpawnGroundWave(Vector3 origin, float speedMps, float halfWidthM,
                                 float heightBandM, float peakForceN, float liftRatio,
                                 float durationSec)
{
    MotionTerrainWaveDesc tw = {
        .origin         = origin,
        .speedMps       = speedMps,
        .halfWidthM     = halfWidthM,
        .peakForceN     = peakForceN,
        .decayDistanceM = speedMps * durationSec,
        .heightBandM    = heightBandM,
        .liftRatio      = liftRatio,
        .durationSec    = durationSec,
        .attackSec      = 0.04f,
        .fadeSec        = fminf(0.24f, durationSec * 0.35f),
        .receiverMask   = MOTION_RECEIVER_ALL_ENV
    };
    MotionFields_SpawnTerrainPressureWave(&tw, Kmkp_SampleTerrainHeight, NULL);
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

static float Kmkp_PickLeafSizeScale(KmkpCastInst *c)
{
    float r = Kmkp_Rand01(c);
    if (r < 0.15f) return 0.68f; /* Fine dry fragments for depth & parallax */
    if (r < 0.82f) return 1.02f; /* Primary autumn leaf silhouette */
    return 1.36f;                /* Hero leaves readable from isometric camera */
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
        float tier = (sizeScale > 0.0f) ? sizeScale : Kmkp_PickLeafSizeScale(c);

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
        /* SpawnCluster applies its own ±15% jitter, so pass clean tier scale here */
        p.size            = 0.135f * tier;
        p.growth          = 1.0f;
        p.lifetime        = Kmkp_RandRange(c, lifeMin, lifeMax);
        p.seed            = Kmkp_NextU32(c);
        p.bodyMaterial    = BODY_LAMINA_LEAF_DRY;

        VFX_FoliageSystem_SpawnCluster(&p);
        c->leavesSpawned += chunk;
        count -= chunk;
    }
}

static void Kmkp_EmitLeafArcBand(KmkpCastInst *c, Vector3 center, float innerR,
                                 float heightSpan, float arcCenterRad, float arcSpanRad,
                                 int totalLeaves, float outSpeed, float upSpeed,
                                 float swirlSpeed, float lifeMin, float lifeMax)
{
    if (totalLeaves <= 0 || c->leavesSpawned >= KMKP_MAX_LEAVES_PER_CAST) return;
    int perSlot = (totalLeaves > 32) ? 2 : 1;
    int slots = (totalLeaves + perSlot - 1) / perSlot;
    float startAng = arcCenterRad - 0.5f * arcSpanRad;
    bool fullRing = (arcSpanRad >= 6.20f);
    float baseJit = fullRing ? Kmkp_RandRange(c, 0.0f, 2.0f * PI) : 0.0f;

    int remaining = totalLeaves;
    for (int i = 0; i < slots && remaining > 0; ++i) {
        int n = (remaining < perSlot) ? remaining : perSlot;
        remaining -= n;

        float u = fullRing
            ? ((float)i / (float)slots)
            : ((slots > 1) ? ((float)i / (float)(slots - 1)) : 0.5f);
        float ang = baseJit + startAng + u * arcSpanRad
                  + Kmkp_RandRange(c, -0.09f, 0.09f);
        Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
        Vector3 tan = { -rad.z, 0.0f, rad.x };
        float rJit = innerR * Kmkp_RandRange(c, 0.78f, 1.24f);
        float yOff = 0.08f + heightSpan * Kmkp_Rand01(c);
        Vector3 pos = {
            center.x + rad.x * rJit,
            center.y + yOff,
            center.z + rad.z * rJit
        };
        float sp = outSpeed   * Kmkp_RandRange(c, 0.74f, 1.28f);
        float up = upSpeed    * Kmkp_RandRange(c, 0.70f, 1.32f);
        float sw = swirlSpeed * Kmkp_RandRange(c, 0.74f, 1.28f);
        Vector3 vel = {
            rad.x * sp + tan.x * sw,
            up,
            rad.z * sp + tan.z * sw
        };
        Kmkp_EmitDryLeafCluster(c, pos, 0.20f, n, vel, 0.52f, 0.0f, lifeMin, lifeMax);
    }
}

static void Kmkp_EmitLeafRing(KmkpCastInst *c, Vector3 center, float innerR,
                              int totalLeaves, float outSpeed, float upSpeed,
                              float swirlSpeed, float lifeMin, float lifeMax)
{
    Kmkp_EmitLeafArcBand(c, center, innerR, 0.34f, 0.0f, 2.0f * PI,
                         totalLeaves, outSpeed, upSpeed, swirlSpeed, lifeMin, lifeMax);
}

static void Kmkp_EmitLeafLineSpray(KmkpCastInst *c, Vector3 p0, Vector3 p1,
                                   int totalLeaves, Vector3 sideDir, float sideSpeed,
                                   float upSpeed, bool alternateSides,
                                   float lifeMin, float lifeMax)
{
    if (totalLeaves <= 0 || c->leavesSpawned >= KMKP_MAX_LEAVES_PER_CAST) return;
    int perSlot = (totalLeaves > 24) ? 2 : 1;
    int slots = (totalLeaves + perSlot - 1) / perSlot;
    int remaining = totalLeaves;
    for (int i = 0; i < slots && remaining > 0; ++i) {
        int n = (remaining < perSlot) ? remaining : perSlot;
        remaining -= n;
        float u = (slots > 1) ? ((float)i / (float)(slots - 1)) : 0.5f;
        Vector3 pos = Vector3Lerp(p0, p1, u);
        pos.y += Kmkp_RandRange(c, -0.10f, 0.14f);
        float sgn = (alternateSides && (i & 1)) ? -1.0f : 1.0f;
        Vector3 vel = Vector3Scale(sideDir, sgn * sideSpeed * Kmkp_RandRange(c, 0.72f, 1.32f));
        vel.y += upSpeed * Kmkp_RandRange(c, 0.65f, 1.35f);
        Kmkp_EmitDryLeafCluster(c, pos, 0.18f, n, vel, 0.55f, 0.0f, lifeMin, lifeMax);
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

    Vector3 refUp = (fabsf(tipVel.y) < 0.9f * fmaxf(vLen, 1.0f))
        ? (Vector3){ 0.0f, 1.0f, 0.0f } : (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 perp = (vLen > 0.25f)
        ? Vector3Normalize(Vector3CrossProduct(tipVel, refUp))
        : (Vector3){ -c->dir.z, 0.0f, c->dir.x };

    float startAccum = c->tipDistAccum;
    c->tipDistAccum += dist;
    int emittedSteps = 0;
    /* Interpolate along prevTip -> tip so fast dashes & dives leave zero gaps */
    while (c->tipDistAccum >= stepDist && emittedSteps < 6 &&
           c->leavesSpawned < KMKP_MAX_LEAVES_PER_CAST) {
        float need = stepDist - startAccum;
        float frac = (dist > 1e-4f) ? Clamp(need / dist, 0.0f, 1.0f) : 1.0f;
        startAccum -= stepDist;
        c->tipDistAccum -= stepDist;
        emittedSteps++;

        Vector3 spawnPos = Vector3Lerp(c->prevTip, tip, frac);
        spawnPos = Vector3Add(spawnPos, Vector3Scale(perp, Kmkp_RandRange(c, -0.10f, 0.10f)));
        Vector3 vel = Vector3Scale(tipVel, inheritFrac);
        float vl = Vector3Length(vel);
        if (vl > 4.4f) vel = Vector3Scale(vel, 4.4f / vl);
        vel.y += liftY + Kmkp_RandRange(c, -0.12f, 0.36f);
        vel = Vector3Add(vel, Vector3Scale(perp, Kmkp_RandRange(c, -0.55f, 0.55f)));

        Kmkp_EmitDryLeafCluster(c, spawnPos, 0.09f, burstCount, vel, spread * 0.80f,
                                0.0f, 3.6f, 5.4f);
    }
    if (c->tipDistAccum >= stepDist) c->tipDistAccum = fmodf(c->tipDistAccum, stepDist);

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

        float mult = 1.0f;
        float bonusDmg = VoHoc_OnTruyThienConsume(c->ownerId, tid, c->skillIndex, &mult);
        Entity_ApplyDamageFrom(tid, c->ownerId, KMKP_LAND_DMG * mult + bonusDmg, 1.0f,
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

static void Kmkp_ApplySweepHit(KmkpCastInst *c)
{
    Vector3 right = { -c->dir.z, 0.0f, c->dir.x };
    int ids[16];
    int n = Entity_GetNearbyTargets(c->curPos, KMKP_SWEEP_AOE_RADIUS, ids, 16);
    int hitAny = 0;
    for (int i = 0; i < n; ++i) {
        int tid = ids[i];
        if (tid == c->ownerId || Kmkp_WasHit(c->landHitIds, c->landHitCount, tid)) continue;
        if (!Entity_CanDamageTarget(c->ownerId, tid)) continue;
        const Agent *tgt = Entity_GetAgent(tid);
        if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

        /* Wide 260° front-to-side scythe arc (skips directly behind) */
        bool zero = false;
        Vector3 toT = Kmkp_FlatDir(c->curPos, tgt->position, &zero);
        if (!zero && Vector3DotProduct(toT, c->dir) < -0.64f &&
            Vector3DistanceSqr(c->curPos, tgt->position) > 0.70f * 0.70f) {
            continue;
        }

        Kmkp_MarkHit(c->landHitIds, &c->landHitCount, tid);
        /* Gentle sideways trip-tug along CCW sweep direction (right -> front -> left) */
        Vector3 tug = Vector3Scale(Vector3Normalize(Vector3Add(Vector3Scale(right, -0.75f),
                                                               Vector3Scale(c->dir, 0.35f))), 1.25f);
        Entity_ApplyDamageFrom(tid, c->ownerId, KMKP_SWEEP_HIT_DMG, 1.0f, tug);
        Entity_ApplyStatus(tid, STATUS_VULNERABLE, 0.20f, KMKP_SWEEP_VULN_SECS, c->ownerId);
        Entity_AddModifier(tid, 0.65f, KMKP_SWEEP_SLOW_SECS);
        VoHoc_ApplyDryWoodMark(c->ownerId, tid, 1);
        hitAny++;
    }
    if (hitAny > 0) {
        Audio_PlaySFXAt(SFX_MELEE_HIT, (Vector3){ c->curPos.x, c->curPos.y + 0.75f, c->curPos.z });
    }
}

static void Kmkp_ApplySweepCutHit(KmkpCastInst *c)
{
    Vector3 center = Vector3Add(c->curPos, Vector3Scale(c->dir, 0.90f));
    int ids[16];
    int n = Entity_GetNearbyTargets(center, KMKP_SWEEP_CUT_RANGE, ids, 16);
    int hitAny = 0;
    for (int i = 0; i < n; ++i) {
        int tid = ids[i];
        if (tid == c->ownerId || Kmkp_WasHit(c->cutHitIds, c->cutHitCount, tid)) continue;
        if (!Entity_CanDamageTarget(c->ownerId, tid)) continue;
        const Agent *tgt = Entity_GetAgent(tid);
        if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

        bool zero = false;
        Vector3 toT = Kmkp_FlatDir(c->curPos, tgt->position, &zero);
        if (!zero && Vector3DotProduct(toT, c->dir) < 0.15f &&
            Vector3DistanceSqr(c->curPos, tgt->position) > 0.75f * 0.75f) {
            continue;
        }

        Kmkp_MarkHit(c->cutHitIds, &c->cutHitCount, tid);
        Entity_ApplyDamageFrom(tid, c->ownerId, KMKP_SWEEP_CUT_DMG, 1.0f,
                               Vector3Scale(c->dir, KMKP_SWEEP_CUT_KB_SPEED));
        Entity_ApplyStatus(tid, STATUS_BLEED, KMKP_SWEEP_CUT_BLEED / 3.0f, 3.0f, c->ownerId);
        hitAny++;
    }
    if (hitAny > 0) {
        TimeFX_Hitstop(0.040f, 0.08f);
        Audio_PlaySFXAt(SFX_MELEE_HIT, (Vector3){ center.x, center.y + 0.95f, center.z });
    }
}

static void Kmkp_ApplyPierceLineHit(KmkpCastInst *c, float lineLen, float dmg,
                                    bool applyMark, float kbSpeed, float hitstop)
{
    int ids[16];
    Vector3 mid = Vector3Add(c->origin, Vector3Scale(c->dir, lineLen * 0.5f));
    int n = Entity_GetNearbyTargets(mid, lineLen * 0.65f, ids, 16);
    int hitAny = 0;
    for (int i = 0; i < n; ++i) {
        int tid = ids[i];
        int *hitList = applyMark ? c->landHitIds : c->cutHitIds;
        int *hitCnt  = applyMark ? &c->landHitCount : &c->cutHitCount;
        if (tid == c->ownerId || Kmkp_WasHit(hitList, *hitCnt, tid)) continue;
        if (!Entity_CanDamageTarget(c->ownerId, tid)) continue;
        const Agent *tgt = Entity_GetAgent(tid);
        if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

        float dx = tgt->position.x - c->origin.x;
        float dz = tgt->position.z - c->origin.z;
        float along = dx * c->dir.x + dz * c->dir.z;
        float perp  = fabsf(-dx * c->dir.z + dz * c->dir.x);
        if (along < -0.55f || along > lineLen + 0.85f || perp > KMKP_PIERCE_HALF_WIDTH) {
            continue;
        }

        Kmkp_MarkHit(hitList, hitCnt, tid);
        Entity_ApplyDamageFrom(tid, c->ownerId, dmg, 1.0f,
                               Vector3Scale(c->dir, kbSpeed));
        if (applyMark) {
            Entity_ApplyStatus(tid, STATUS_VULNERABLE, 0.30f, KMKP_PIERCE_VULN_SECS, c->ownerId);
            VoHoc_ApplyDryWoodMark(c->ownerId, tid, 1);
        } else {
            Entity_ApplyStatus(tid, STATUS_BLEED, KMKP_PIERCE_BLEED_TOTAL / 3.0f, 3.0f, c->ownerId);
        }
        hitAny++;
    }
    if (hitAny > 0 && hitstop > 0.0f) {
        TimeFX_Hitstop(hitstop, 0.08f);
        Audio_PlaySFXAt(SFX_MELEE_HIT, (Vector3){ mid.x, mid.y + 1.00f, mid.z });
    }
}

static void Kmkp_Cleanup(KmkpCastInst *c)
{
    if (!c) return;
    Kmkp_EndWake(c);
    Skill_ClearAgentPoseOverride(c->ownerId);
}

/* ── Projectile lifecycle & update (KMKP_KHO_MOC_PHAN_DIEN) ─────────────── */
bool Kmkp_IsProjectileCoiling(void)
{
    for (int i = 0; i < KMKP_MAX_ACTIVE; ++i) {
        if (s_casts[i].active && s_casts[i].move == KMKP_KHO_MOC_PHAN_DIEN &&
            s_casts[i].elapsed < KMKP_WAVE_REL_1) {
            return true;
        }
    }
    return false;
}

int Kmkp_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles)
{
    if (!outProjectiles || maxProjectiles <= 0) return 0;
    int n = 0;
    for (int i = 0; i < KMKP_MAX_PROJECTILES && n < maxProjectiles; ++i) {
        if (!s_waves[i].active) continue;
        outProjectiles[n].position = s_waves[i].pos;
        outProjectiles[n].radius   = s_waves[i].radius;
        outProjectiles[n].active   = true;
        n++;
    }
    return n;
}

void Kmkp_DeactivateProjectile(int index)
{
    int n = 0;
    for (int i = 0; i < KMKP_MAX_PROJECTILES; ++i) {
        if (!s_waves[i].active) continue;
        if (n == index) { s_waves[i].active = false; return; }
        n++;
    }
}

static void Kmkp_SpawnWaveProj(const KmkpCastInst *c, float yawOffDeg, float tiltDeg,
                               float heightY, float width, float arcDeg,
                               float radius, float dmg, float maxDist, bool isHeavy)
{
    int slot = -1;
    for (int i = 0; i < KMKP_MAX_PROJECTILES; ++i) {
        if (!s_waves[i].active) { slot = i; break; }
    }
    if (slot < 0) return;

    float ang = yawOffDeg * DEG2RAD;
    Vector3 dir = Vector3Normalize((Vector3){
        c->dir.x * cosf(ang) - c->dir.z * sinf(ang), 0.0f,
        c->dir.x * sinf(ang) + c->dir.z * cosf(ang)
    });
    Vector3 launchPos = {
        c->curPos.x + dir.x * 0.95f,
        c->curPos.y + heightY,
        c->curPos.z + dir.z * 0.95f
    };

    KmkpWaveProj *w = &s_waves[slot];
    memset(w, 0, sizeof(*w));
    w->active     = true;
    w->ownerId    = c->ownerId;
    w->team       = c->team;
    w->skillIndex = c->skillIndex;
    w->slotId     = slot;
    w->pos        = launchPos;
    w->dir        = dir;
    w->maxDist    = maxDist;
    w->radius     = radius;
    w->dmg        = dmg;
    w->isHeavy    = isHeavy;
    w->rngState   = c->rngState ^ (0x517CC1B7u + (unsigned int)slot * 31u);

    VFX_SlashConfig sc = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AIR_MACH);
    sc.shape    = VFX_SLASH_SHAPE_CRESCENT_WAVE;
    sc.origin   = launchPos;
    sc.dir      = dir;
    sc.range    = maxDist;
    sc.width    = width;
    sc.arcDeg   = arcDeg;
    sc.tiltDeg  = tiltDeg;
    sc.airEdge  = isHeavy ? 0.36f : 0.28f;
    sc.glow     = isHeavy ? 0.68f : 0.56f;
    sc.duration = maxDist / KMKP_WAVE_SPEED;
    sc.scale    = isHeavy ? 1.18f : 0.94f;
    VFX_Slash_Spawn(&sc);
    Wind_SpawnGust(launchPos, dir, isHeavy ? 3.2f : 2.2f, isHeavy ? 11.5f : 8.8f, 0.34f);
    Audio_PlaySFXAt(SFX_MARTIAL_SWING, launchPos);
}

static void Kmkp_UpdateWaves(float dt)
{
    const ClashEvent *events = NULL;
    int evCount = Combat_PeekEvents(&events);

    for (int i = 0; i < KMKP_MAX_PROJECTILES; ++i) {
        KmkpWaveProj *w = &s_waves[i];
        if (!w->active) continue;

        int instId = (w->skillIndex >= 0 ? w->skillIndex : 920) * 1000 + w->slotId;
        bool destroyedByClash = false;
        for (int e = 0; e < evCount; ++e) {
            const ClashEvent *ev = &events[e];
            if (ev->skillInstanceId == instId &&
                (ev->outcome == CLASH_B_WINS || ev->outcome == CLASH_MUTUAL_DESTROY)) {
                destroyedByClash = true;
                Kmkp_EmitEarthDust(ev->clashPoint, Vector3Negate(w->dir),
                                   VFX_IMPACT_DUST_PRESET_CLASH, VFX_IMPACT_DUST_SHAPE_FAN_PLANE,
                                   w->isHeavy ? 1.25f : 0.90f, w->isHeavy ? 0.78f : 0.55f,
                                   0.85f, 5.1f, 1.00f, -0.08f, false, false);
                break;
            }
        }
        if (destroyedByClash) { w->active = false; continue; }

        float step = KMKP_WAVE_SPEED * dt;
        w->pos = Vector3Add(w->pos, Vector3Scale(w->dir, step));
        w->traveled += step;
        w->dustAccum += step;
        w->leafAccum += step;

        float dustStep = w->isHeavy ? 0.95f : 1.45f;
        if (w->dustAccum >= dustStep) {
            w->dustAccum = 0.0f;
            Vector3 gPt = { w->pos.x, Kmkp_GroundY(w->pos.x, w->pos.z) + 0.06f, w->pos.z };
            Kmkp_EmitEarthDust(gPt, Vector3Negate(w->dir),
                               VFX_IMPACT_DUST_PRESET_KICK, VFX_IMPACT_DUST_SHAPE_BACK_WAKE,
                               w->isHeavy ? 0.85f : 0.60f, w->isHeavy ? 0.48f : 0.30f,
                               w->isHeavy ? 0.72f : 0.52f, 5.4f, 0.90f, -0.06f, true, true);
        }
        float leafStep = w->isHeavy ? 0.34f : 0.56f;
        if (w->leafAccum >= leafStep) {
            w->leafAccum = 0.0f;
            Vector3 perp = { -w->dir.z, 0.0f, w->dir.x };
            int arcN = w->isHeavy ? 9 : 5;
            float arcW = w->isHeavy ? 1.15f : 0.68f;
            for (int li = 0; li < arcN; ++li) {
                float u = (arcN > 1) ? ((float)li / (float)(arcN - 1)) : 0.5f;
                float lat = (u * 2.0f - 1.0f) * arcW;
                float bowBack = -0.32f * (lat * lat) / fmaxf(arcW * arcW, 0.1f);
                w->rngState = w->rngState * 1664525u + 1013904223u;
                float r0 = (float)(w->rngState & 0x00FFFFFFu) / (float)0x01000000u;
                VFX_FoliageSpawnParams lp = VFX_FoliageSpawnParams_Default();
                lp.kind            = BOTANICAL_KIND_LEAF;
                lp.leafShape       = (r0 < 0.55f) ? WOOD_LEAF_SHAPE_MAPLE
                                                  : (r0 < 0.85f) ? WOOD_LEAF_SHAPE_WILLOW : WOOD_LEAF_SHAPE_OVAL;
                lp.style           = WOOD_VINE_STYLE_GOLDEN_AMBER;
                lp.origin          = Vector3Add(w->pos,
                                                Vector3Add(Vector3Scale(perp, lat),
                                                           (Vector3){ w->dir.x * bowBack, (r0 - 0.5f) * 0.42f, w->dir.z * bowBack }));
                lp.radius          = 0.16f;
                lp.count           = 1;
                lp.attached        = false;
                lp.initialVelocity = Vector3Add(Vector3Scale(w->dir, w->isHeavy ? 3.4f : 2.3f),
                                                Vector3Add(Vector3Scale(perp, lat * 1.45f),
                                                           (Vector3){ 0.0f, w->isHeavy ? 1.05f : 0.65f, 0.0f }));
                lp.velocitySpread  = 0.65f;
                lp.mass            = 0.0f;
                lp.size            = (r0 > 0.82f) ? 0.175f : (r0 < 0.15f) ? 0.095f : 0.135f;
                lp.growth          = 1.0f;
                lp.lifetime        = 3.8f + r0 * 1.4f;
                lp.seed            = w->rngState;
                lp.bodyMaterial    = BODY_LAMINA_LEAF_DRY;
                VFX_FoliageSystem_SpawnCluster(&lp);
            }
        }

        Combat_SubmitProjectile(w->ownerId, ELEM_WOOD, w->pos, w->radius, 0.0f, 0.0f, instId);

        int ids[16];
        int n = Entity_GetNearbyTargets(w->pos, w->radius + 0.65f, ids, 16);
        for (int k = 0; k < n; ++k) {
            int tid = ids[k];
            if (tid == w->ownerId || Kmkp_WasHit(w->hitIds, w->hitCount, tid)) continue;
            if (!Entity_CanDamageTarget(w->ownerId, tid)) continue;
            const Agent *tgt = Entity_GetAgent(tid);
            if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

            Kmkp_MarkHit(w->hitIds, &w->hitCount, tid);
            Entity_ApplyDamageFrom(tid, w->ownerId, w->dmg, 1.0f,
                                   Vector3Scale(w->dir, w->isHeavy ? 2.1f : 0.8f));
            Entity_ApplyStatus(tid, STATUS_BLEED, (KMKP_WAVE_BLEED_TOTAL * (w->isHeavy ? 0.5f : 0.25f)) / 3.0f, 3.0f, w->ownerId);
            Entity_AddModifier(tid, 0.75f, KMKP_WAVE_SLOW_SECS);
            if (w->isHeavy) VoHoc_ApplyDryWoodMark(w->ownerId, tid, 1);
            Kmkp_EmitEarthDust((Vector3){ tgt->position.x, tgt->position.y + 0.90f, tgt->position.z },
                               w->dir, VFX_IMPACT_DUST_PRESET_PUNCH, VFX_IMPACT_DUST_SHAPE_DIRECTIONAL,
                               w->isHeavy ? 0.88f : 0.60f, w->isHeavy ? 0.54f : 0.34f,
                               0.68f, 5.2f, 0.92f, -0.06f, true, false);
            Audio_PlaySFXAt(SFX_MELEE_HIT, tgt->position);
        }

        if (w->traveled >= w->maxDist) {
            if (w->isHeavy) {
                /* Final cyclone wave bursts into a dramatic leaf bloom + dust shock at end! */
                Vector3 gEnd = { w->pos.x, Kmkp_GroundY(w->pos.x, w->pos.z) + 0.08f, w->pos.z };
                Kmkp_EmitEarthDust(gEnd, (Vector3){ 0.0f, 1.0f, 0.0f },
                                   VFX_IMPACT_DUST_PRESET_GROUND_SLAM, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                                   1.22f, 0.74f, 0.86f, 5.1f, 1.02f, -0.14f, false, true);
                Wind_SpawnRadialBlast(gEnd, 5.2f, 8.8f, 0.48f);
                Kmkp_SpawnGroundWave(gEnd, 12.0f, 1.2f, 2.6f, 32.0f, 0.52f, 0.65f);
                int burstN = 36;
                for (int bi = 0; bi < burstN; ++bi) {
                    w->rngState = w->rngState * 1664525u + 1013904223u;
                    float r0 = (float)(w->rngState & 0x00FFFFFFu) / (float)0x01000000u;
                    float ang = (2.0f * PI * (float)bi) / (float)burstN + (r0 - 0.5f) * 0.18f;
                    Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
                    Vector3 tan = { -rad.z, 0.0f, rad.x };
                    VFX_FoliageSpawnParams endL = VFX_FoliageSpawnParams_Default();
                    endL.kind            = BOTANICAL_KIND_LEAF;
                    endL.leafShape       = (r0 < 0.55f) ? WOOD_LEAF_SHAPE_MAPLE
                                                        : (r0 < 0.85f) ? WOOD_LEAF_SHAPE_WILLOW : WOOD_LEAF_SHAPE_OVAL;
                    endL.style           = WOOD_VINE_STYLE_GOLDEN_AMBER;
                    endL.origin          = Vector3Add(gEnd,
                                                      (Vector3){ rad.x * (0.45f + r0 * 0.55f),
                                                                 0.10f + r0 * 0.60f,
                                                                 rad.z * (0.45f + r0 * 0.55f) });
                    endL.radius          = 0.16f;
                    endL.count           = 1;
                    endL.attached        = false;
                    endL.initialVelocity = (Vector3){
                        rad.x * (3.6f + r0 * 1.4f) + tan.x * 2.2f,
                        1.4f + r0 * 1.6f,
                        rad.z * (3.6f + r0 * 1.4f) + tan.z * 2.2f
                    };
                    endL.velocitySpread  = 0.55f;
                    endL.size            = (r0 > 0.82f) ? 0.18f : (r0 < 0.15f) ? 0.095f : 0.135f;
                    endL.growth          = 1.0f;
                    endL.lifetime        = 4.0f + r0 * 1.6f;
                    endL.bodyMaterial    = BODY_LAMINA_LEAF_DRY;
                    endL.seed            = w->rngState;
                    VFX_FoliageSystem_SpawnCluster(&endL);
                }
            }
            w->active = false;
        }
    }
}

/* ── Lifecycle ──────────────────────────────────────────────────────────── */
void Kmkp_Init(KmkpMove move)
{
    (void)move;
    Kmkp_ResolveSkillIndices();
}

void Kmkp_Unload(KmkpMove move)
{
    for (int i = 0; i < KMKP_MAX_ACTIVE; ++i) {
        if (s_casts[i].active && s_casts[i].move == move) {
            Kmkp_Cleanup(&s_casts[i]);
            s_casts[i].active = false;
        }
    }
    if (move == KMKP_KHO_MOC_PHAN_DIEN) {
        for (int i = 0; i < KMKP_MAX_PROJECTILES; ++i) {
            s_waves[i].active = false;
        }
    }
}

void Kmkp_Cast(KmkpMove move, int agentId, Vector3 start, Vector3 target)
{
    if (move < 0 || move >= KMKP_MOVE_COUNT) return;
    Kmkp_ResolveSkillIndices();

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

    bool isSweep  = (move == KMKP_TAO_DIEP_HOI_PHONG);
    bool isPierce = (move == KMKP_LAO_CHI_XUYEN_TAM);
    bool zeroDir  = false;
    Vector3 dir = Kmkp_FlatDir(origin, target, &zeroDir);
    float rawDist = zeroDir
        ? (isSweep ? KMKP_SWEEP_DEFAULT_DIST
                   : isPierce ? KMKP_PIERCE_DEFAULT_DIST : KMKP_DEFAULT_DASH_DIST)
        : Vector3Distance((Vector3){ origin.x, 0.0f, origin.z },
                          (Vector3){ target.x, 0.0f, target.z });
    if (zeroDir && caster) {
        dir = (Vector3){ sinf(caster->facingYaw), 0.0f, cosf(caster->facingYaw) };
    }
    float dashDist = isSweep
        ? Clamp(rawDist, KMKP_SWEEP_MIN_DIST, KMKP_SWEEP_MAX_DIST)
        : isPierce
            ? Clamp(rawDist, KMKP_PIERCE_MIN_DIST, KMKP_PIERCE_MAX_DIST)
            : Clamp(rawDist, KMKP_MIN_DASH_DIST, KMKP_MAX_DASH_DIST);
    Vector3 impactPos = Vector3Add(origin, Vector3Scale(dir, dashDist));
    impactPos.y = Kmkp_GroundY(impactPos.x, impactPos.z);

    KmkpCastInst *c = &s_casts[slot];
    memset(c, 0, sizeof(*c));
    c->active       = true;
    c->move         = move;
    c->ownerId      = agentId;
    c->skillIndex   = s_skillIdx[move];
    c->team         = caster ? caster->team : 0;
    c->phase        = KMKP_PHASE_LEAP;
    c->origin       = origin;
    c->lastDustPos  = origin;
    c->impactPos    = impactPos;
    c->curPos       = origin;
    c->dir          = dir;
    c->yaw          = atan2f(dir.x, dir.z);
    c->dashDist     = dashDist;
    c->rngState     = (s_castSeq++ * 0x9E3779B9u) ^ 0xA511E9B3u ^ (unsigned int)(agentId + 1);

    if (move == KMKP_TAO_DIEP_HOI_PHONG) {
        c->usingCustomClip = (CharacterModel_FindAnimIndex(KMKP_SWEEP_CLIP_NAME) >= 0);
        Skill_RequestAnimExact(agentId,
                               c->usingCustomClip ? KMKP_SWEEP_CLIP_NAME : KMKP_SWEEP_FALLBACK_CLIP,
                               KMKP_SWEEP_TOTAL_DUR);
        Kmkp_StartWake(c, 2.20f, 0.85f, 1.05f, 0.85f, 5.5f);
        Kmkp_SetPose(agentId, c->curPos, c->yaw, true);
    } else if (move == KMKP_LAO_CHI_XUYEN_TAM) {
        c->usingCustomClip = (CharacterModel_FindAnimIndex(KMKP_PIERCE_CLIP_NAME) >= 0);
        Skill_RequestAnimExact(agentId,
                               c->usingCustomClip ? KMKP_PIERCE_CLIP_NAME : KMKP_PIERCE_FALLBACK_CLIP,
                               KMKP_PIERCE_TOTAL_DUR);
        Kmkp_SetPose(agentId, c->curPos, c->yaw, true);
    } else if (move == KMKP_KHO_MOC_PHAN_DIEN) {
        c->usingCustomClip = (CharacterModel_FindAnimIndex(KMKP_WAVE_CLIP_NAME) >= 0);
        Skill_RequestAnimExact(agentId,
                               c->usingCustomClip ? KMKP_WAVE_CLIP_NAME : KMKP_WAVE_FALLBACK_CLIP,
                               KMKP_WAVE_CAST_DUR);
        Kmkp_SetPose(agentId, c->curPos, c->yaw, false);
    } else if (move == KMKP_LAC_DIEP_TU_PHUONG) {
        c->usingCustomClip = (CharacterModel_FindAnimIndex(KMKP_GATHER_CLIP_NAME) >= 0);
        Skill_RequestAnimExact(agentId,
                               c->usingCustomClip ? KMKP_GATHER_CLIP_NAME : KMKP_GATHER_FALLBACK_CLIP,
                               KMKP_GATHER_TOTAL_DUR);
        Kmkp_SetPose(agentId, c->curPos, c->yaw, false);
    } else if (move == KMKP_KHO_DANG_HO_THAN) {
        c->deflectLeft = 2;
        c->usingCustomClip = (CharacterModel_FindAnimIndex(KMKP_GUARD_CLIP_NAME) >= 0);
        Skill_RequestAnimExact(agentId,
                               c->usingCustomClip ? KMKP_GUARD_CLIP_NAME : KMKP_GUARD_FALLBACK_CLIP,
                               0.80f);
        Entity_StartParry(agentId);
        Entity_AddShield(agentId, KMKP_GUARD_SHIELD_HP, KMKP_GUARD_SHIELD_SECS);
        Entity_Cleanse(agentId);
        Kmkp_EmitEarthDust(c->origin, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_GROUND_SLAM, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           1.18f, 0.62f, 0.82f, 5.2f, 0.94f, -0.08f, false, true);
        Kmkp_EmitDustSweepRing(c->origin, 1.45f, 4, atan2f(c->dir.z, c->dir.x),
                              34.0f, 0.66f, 0.36f, 0.68f, true);
        Wind_SpawnVortex(c->origin, (Vector3){ 0.0f, 1.0f, 0.0f }, 2.6f, 8.2f, 2.2f, 1.15f);
        MotionFields_SpawnStaticVortex((Vector3){ c->origin.x, c->origin.y + 0.6f, c->origin.z },
                                       (Vector3){ 0.0f, 1.0f, 0.0f }, 3.0f, 7.8f, 10.0f,
                                       KMKP_GUARD_TOTAL_DUR, 0.10f, 0.35f);
        Kmkp_EmitLeafArcBand(c, c->origin, 1.25f, 1.35f, 0.0f, 2.0f * PI,
                             48, -0.8f, 2.1f, 4.4f, 3.2f, 4.6f);
    } else if (move == KMKP_THU_PHONG_BO) {
        c->usingCustomClip = (CharacterModel_FindAnimIndex(KMKP_BREEZE_CLIP_NAME) >= 0);
        Skill_RequestAnimExact(agentId,
                               c->usingCustomClip ? KMKP_BREEZE_CLIP_NAME : KMKP_BREEZE_FALLBACK_CLIP,
                               c->usingCustomClip ? KMKP_BREEZE_TOTAL_DUR : 0.62f);
        Kmkp_SetPose(agentId, c->curPos, c->yaw, true);
        Entity_AddModifier(agentId, 1.32f, 4.5f);
        Entity_RestoreMana(agentId, 36.0f);
        SkillManager_ReduceAgentCooldowns(agentId, 2.5f);
        for (int i = 0; i < MAX_AGENTS; ++i) {
            const Agent *ally = Entity_GetAgent(i);
            if (!ally || !ally->active || ally->health <= 0.0f || i == agentId) continue;
            if (ally->team != c->team) continue;
            if (Vector3DistanceSqr(ally->position, c->origin) <= KMKP_BREEZE_AURA_RADIUS * KMKP_BREEZE_AURA_RADIUS) {
                Entity_AddModifier(i, 1.32f, 4.5f);
                Entity_RestoreMana(i, 36.0f);
                SkillManager_ReduceAgentCooldowns(i, 2.5f);
            }
        }
        Kmkp_EmitEarthDust(c->origin, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_FOOTSTEP, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           1.02f, 0.56f, 0.78f, 5.3f, 0.94f, -0.04f, true, true);
        Wind_SpawnVortex(c->origin, (Vector3){ 0.0f, 1.0f, 0.0f }, 3.8f, 8.2f, 1.8f, 0.75f);
        Kmkp_StartWake(c, 2.20f, 0.85f, 1.05f, 0.90f, 4.2f);
        Kmkp_EmitLeafArcBand(c, c->origin, 1.05f, 0.45f, 0.0f, 2.0f * PI,
                             42, 2.6f, 2.6f, 4.2f, 3.8f, 5.4f);
    } else {
        Skill_RequestAnimExact(agentId, "sword_tg_leap", KMKP_LEAP_DUR);
        Kmkp_StartWake(c, 2.40f, 0.90f, KMKP_LEAP_DUR + KMKP_DIVE_DUR + 0.15f, 0.85f, 4.8f);
        Kmkp_SetPose(agentId, c->curPos, c->yaw, true);
    }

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
        Kmkp_RecordWake(c, c->curPos, dt, 2.2f);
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
    Kmkp_RecordWake(c, c->curPos, dt, 1.8f);

    if (c->elapsed >= KMKP_LEAP_DUR + KMKP_DIVE_DUR) {
        c->phase = KMKP_PHASE_LAND;
        c->hasPrevTip = false;
        Kmkp_EndWake(c);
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
        Kmkp_SpawnGroundWave(c->curPos, 14.0f, 1.4f, 3.2f, 44.0f, 0.62f, 0.86f);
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

    if (landT < 0.13f || (landT >= 0.34f && landT <= 0.60f)) {
        Kmkp_StreamLeavesFromTip(c, tip, dt, 0.22f, 2, 0.24f, 0.50f, 0.68f);
    } else {
        c->prevTip = tip;
    }
}

/* ── Move 2 update: Tảo Diệp Hồi Phong (skid -> twin leaf-wall -> split) ── */
static void Kmkp_UpdateSweepMove(KmkpCastInst *c, float dt, Vector3 tip)
{
    static const float kArcTimes[KMKP_SWEEP_ARC_STEPS] = { 0.44f, 0.52f, 0.60f, 0.68f, 0.76f, 0.84f };
    float t = c->elapsed;
    Vector3 right = { -c->dir.z, 0.0f, c->dir.x };

    /* Long 4.2m low blade-drag skid across Act 1 + Act 2 (0.00-0.90s) */
    float slideU = Clamp(t / KMKP_SWEEP_ARC_END, 0.0f, 1.0f);
    float slideEase = 1.0f - powf(1.0f - slideU, 2.15f);
    c->curPos = Vector3Add(c->origin, Vector3Scale(c->dir, c->dashDist * slideEase));
    c->curPos.y = Kmkp_GroundY(c->curPos.x, c->curPos.z);
    Kmkp_SetPose(c->ownerId, c->curPos, c->yaw, true);

    /* Dirt-carving blade furrow: thick continuous BACK_WAKE + rooster-tail leaves */
    Vector3 fxTip = tip;
    if (!c->usingCustomClip && t >= KMKP_SWEEP_DRAG_START && t < KMKP_SWEEP_DRAG_END) {
        fxTip = Vector3Add(c->curPos, Vector3Add(Vector3Scale(right, 0.58f),
                                                 Vector3Scale(c->dir, -0.68f)));
        fxTip.y = c->curPos.y + 0.08f;
    }
    if (t >= KMKP_SWEEP_DRAG_START && t < KMKP_SWEEP_DRAG_END) {
        Kmkp_StreamLeavesFromTip(c, fxTip, dt, 0.16f, 2, 0.22f, 0.95f, 0.98f);
        Vector3 dragPt = { fxTip.x, Kmkp_GroundY(fxTip.x, fxTip.z) + 0.06f, fxTip.z };
        Kmkp_StepAirDustWake(c, dragPt);
    }

    if (!(c->leapFlags & 1u) && t >= KMKP_SWEEP_DRAG_END) {
        c->leapFlags |= 1u;
        c->hasPrevTip = false;
        Audio_PlaySFXAt(SFX_MARTIAL_SWING, c->curPos);
    }

    /* Act 2: 6-step billowing earth-dust wave + massive golden-leaf wall */
    while (c->sweepArcIdx < KMKP_SWEEP_ARC_STEPS && t >= kArcTimes[c->sweepArcIdx]) {
        float u = (float)c->sweepArcIdx / (float)(KMKP_SWEEP_ARC_STEPS - 1);
        float baseYaw = atan2f(c->dir.z, c->dir.x);
        float ang = baseYaw + (-2.35f + u * 4.70f);
        Vector3 rad = { cosf(ang), 0.0f, sinf(ang) };
        Vector3 tan = Vector3Normalize((Vector3){ -sinf(ang), 0.18f, cosf(ang) });
        Vector3 arcPt = Vector3Add(c->curPos, Vector3Scale(rad, 1.55f));
        arcPt.y = Kmkp_GroundY(arcPt.x, arcPt.z) + 0.06f;

        VFX_ImpactDustConfig cfg = VFX_ImpactDust_DefaultConfig();
        VFX_ImpactDust_ApplyPreset(&cfg, VFX_IMPACT_DUST_PRESET_KICK);
        cfg.variant        = VFX_IMPACT_DUST_VARIANT_DUST_PUFF;
        cfg.medium         = VFX_IMPACT_DUST_MEDIUM_EARTH;
        cfg.material       = VC_MAT_EARTH;
        cfg.direction      = tan;
        cfg.coneAngleDeg   = 36.0f;
        cfg.scale          = Lerp(0.68f, 0.92f, sinf(u * PI));
        cfg.severity01     = Lerp(0.38f, 0.56f, sinf(u * PI));
        cfg.opacityMul     = 0.80f;
        cfg.lifetimeMul    = 0.86f;
        cfg.hangDrag       = 5.4f;
        cfg.speedMul       = 0.94f;
        cfg.buoyancy       = 0.06f;
        cfg.recoilRatio    = 0.08f;
        cfg.coreRatio      = 0.48f;
        cfg.ringRatio      = 0.24f;
        cfg.streakRatio    = 0.66f;
        cfg.gritRatio      = 0.68f;
        cfg.collideGround  = true;
        cfg.useWorldGround = true;
        VFX_ComposeImpactDustEx(arcPt, &cfg);

        Vector3 leafVel = Vector3Add(Vector3Scale(tan, 3.8f), Vector3Scale(rad, 1.8f));
        leafVel.y = 1.55f + 0.70f * sinf(u * PI);
        Vector3 bandP0 = Vector3Add(arcPt, Vector3Scale(rad, -0.35f));
        Vector3 bandP1 = Vector3Add(arcPt, Vector3Scale(rad,  0.40f));
        bandP0.y += 0.08f + 0.12f * u;
        bandP1.y += 0.24f + 0.50f * u;
        Vector3 leafXZ = Vector3Normalize((Vector3){ leafVel.x, 0.0f, leafVel.z });
        float leafSpdXZ = Vector3Length((Vector3){ leafVel.x, 0.0f, leafVel.z });
        Kmkp_EmitLeafLineSpray(c, bandP0, bandP1, 9, leafXZ, leafSpdXZ,
                               leafVel.y, false, 3.8f, 5.4f);
        c->sweepArcIdx++;
    }

    /* Twin staggered Vô Ảnh scythe waves sweeping low then mid-high */
    if (!(c->leapFlags & 2u) && t >= KMKP_SWEEP_APEX) {
        c->leapFlags |= 2u;
        Kmkp_SpawnVoAnhCut((Vector3){ c->curPos.x, c->curPos.y + 0.28f, c->curPos.z },
                           c->dir, 2.25f, 0.34f, 290.0f, 6.0f, 0.30f);
        Kmkp_EmitLeafArcBand(c, c->curPos, 1.45f, 0.55f, atan2f(c->dir.z, c->dir.x),
                             290.0f * DEG2RAD, 44, 4.2f, 1.3f, 3.8f, 4.0f, 5.6f);
        Kmkp_ApplySweepHit(c);
    }
    if (!(c->leapFlags & 64u) && t >= KMKP_SWEEP_APEX_2) {
        c->leapFlags |= 64u;
        Kmkp_SpawnVoAnhCut((Vector3){ c->curPos.x, c->curPos.y + 0.88f, c->curPos.z },
                           c->dir, 2.05f, 0.30f, -240.0f, -14.0f, 0.26f);
    }

    /* Act 3 (0.90s): hoist a vertical curtain of dry leaves in front of caster */
    if (!(c->leapFlags & 4u) && t >= KMKP_SWEEP_ARC_END) {
        c->leapFlags |= 4u;
        if (!c->usingCustomClip) Skill_RequestAnimExact(c->ownerId, "sword_cleave_downward", 0.72f);
        Wind_SpawnVortex(Vector3Add(c->curPos, Vector3Scale(c->dir, 1.1f)),
                         (Vector3){ 0.0f, 1.0f, 0.0f }, 3.2f, 8.2f, 1.8f, 0.65f);
        Kmkp_EmitLeafArcBand(c, Vector3Add(c->curPos, Vector3Scale(c->dir, 1.0f)),
                             1.10f, 0.65f, atan2f(c->dir.z, c->dir.x), 260.0f * DEG2RAD,
                             38, 0.65f, 3.6f, 2.8f, 3.8f, 5.4f);
        c->hasPrevTip = false;
    }

    if (t >= KMKP_SWEEP_DRAG_END && t < KMKP_SWEEP_DEAD_STOP) {
        float lift = (t >= KMKP_SWEEP_ARC_END && t <= KMKP_SWEEP_RISE_PEAK) ? 1.55f : 0.50f;
        Kmkp_StreamLeavesFromTip(c, tip, dt, 0.24f, 2, 0.28f, lift, 0.85f);
    }

    if (!(c->leapFlags & 8u) && t >= KMKP_SWEEP_FOOT_PLANT) {
        c->leapFlags |= 8u;
        Vector3 footPos = Vector3Add(c->curPos, Vector3Scale(c->dir, 0.45f));
        Kmkp_EmitEarthDust(footPos, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_FOOTSTEP, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           1.02f, 0.60f, 0.84f, 5.2f, 0.95f, -0.08f, true, true);
    }

    if (t <= KMKP_SWEEP_ARC_END) {
        Kmkp_RecordWake(c, c->curPos, dt, 2.0f);
    } else if (c->wakeHandle != MOTION_FIELD_INVALID) {
        Kmkp_EndWake(c);
    }

    /* Act 4 (1.50s): crushing overhead split cleave tearing the leaf curtain in half! */
    if (!(c->leapFlags & 16u) && t >= KMKP_SWEEP_CUT_APEX) {
        c->leapFlags |= 16u;
        Vector3 s0 = Vector3Add(c->curPos, Vector3Add(Vector3Scale(right, -1.25f),
                                                      Vector3Scale(c->dir, 0.85f)));
        s0.y = c->curPos.y + 2.55f;
        Vector3 s1 = Vector3Add(c->curPos, Vector3Add(Vector3Scale(right,  1.25f),
                                                      Vector3Scale(c->dir, 2.25f)));
        s1.y = c->curPos.y + 0.18f;
        Kmkp_SpawnVoAnhSever(s0, s1, 0.34f, 0.28f);

        Vector3 gImpact = Vector3Add(c->curPos, Vector3Scale(c->dir, 1.85f));
        gImpact.y = Kmkp_GroundY(gImpact.x, gImpact.z) + 0.06f;
        Kmkp_EmitEarthDust(gImpact, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_GROUND_SLAM, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           1.28f, 0.82f, 0.90f, 5.1f, 1.05f, -0.14f, false, true);
        Kmkp_EmitLeafLineSpray(c, s0, s1, 24, right, 3.8f, 1.15f, true, 4.0f, 5.6f);
        Kmkp_EmitLeafArcBand(c, gImpact, 0.55f, 0.26f, 0.0f, 2.0f * PI,
                             28, 4.6f, 1.9f, 2.4f, 4.0f, 5.6f);
        Wind_SpawnRadialBlast(gImpact, 5.4f, 9.8f, 0.48f);
        Kmkp_SpawnGroundWave(gImpact, 13.0f, 1.3f, 2.8f, 36.0f, 0.55f, 0.72f);
        Audio_PlaySFXAt(SFX_CLASH, gImpact);
        Kmkp_ApplySweepCutHit(c);
    }
}

/* ── Move 1 update: Lão Chi Xuyên Tâm (coil -> 6.5m flash-through -> snap) ─ */
static void Kmkp_UpdatePierceMove(KmkpCastInst *c, float dt, Vector3 tip)
{
    float t = c->elapsed;
    Vector3 right = { -c->dir.z, 0.0f, c->dir.x };

    float fwdOffset = 0.0f;
    if (t >= KMKP_PIERCE_SNAP_START && t <= KMKP_PIERCE_DASH_END) {
        float u = Clamp((t - KMKP_PIERCE_SNAP_START) / (KMKP_PIERCE_DASH_END - KMKP_PIERCE_SNAP_START), 0.0f, 1.0f);
        fwdOffset = c->dashDist * (1.0f - powf(1.0f - u, 2.4f));
    } else if (t > KMKP_PIERCE_DASH_END && t < KMKP_PIERCE_FLICK_END) {
        fwdOffset = c->dashDist;
    } else if (t >= KMKP_PIERCE_FLICK_END) {
        float rU = Clamp((t - KMKP_PIERCE_FLICK_END) / (KMKP_PIERCE_RETREAT_PLANT - KMKP_PIERCE_FLICK_END), 0.0f, 1.0f);
        fwdOffset = c->dashDist - KMKP_PIERCE_RETREAT_DIST * (1.0f - powf(1.0f - rU, 2.0f));
    }
    c->curPos = Vector3Add(c->origin, Vector3Scale(c->dir, fwdOffset));
    c->curPos.y = Kmkp_GroundY(c->curPos.x, c->curPos.z);
    Kmkp_SetPose(c->ownerId, c->curPos, c->yaw, true);

    /* Act 1 (0.28s): intense coiled draw sucking ground leaves inward toward blade */
    if (!(c->leapFlags & 1u) && t >= KMKP_PIERCE_COIL_PEAK) {
        c->leapFlags |= 1u;
        Kmkp_EmitEarthDust(c->origin, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_FOOTSTEP, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           0.92f, 0.46f, 0.72f, 5.3f, 0.85f, 0.04f, true, true);
        Wind_SpawnVortex(c->origin, (Vector3){ 0.0f, 1.0f, 0.0f }, 3.2f, 7.6f, 3.0f, 0.36f);
        Kmkp_EmitLeafArcBand(c, c->origin, 1.65f, 0.45f, 0.0f, 2.0f * PI,
                             28, -2.4f, 1.3f, 2.8f, 3.2f, 4.8f);
    }

    /* Act 2 (0.42s): explosive bow-snap flash-through — 3 staggered Vô Ảnh lances! */
    if (!(c->leapFlags & 2u) && t >= KMKP_PIERCE_SNAP_START) {
        c->leapFlags |= 2u;
        c->hasPrevTip = false;
        c->lastDustPos = c->curPos;

        Vector3 s0 = { c->origin.x, c->origin.y + 1.02f, c->origin.z };
        Vector3 s1 = Vector3Add(s0, Vector3Scale(c->dir, c->dashDist + 1.15f));
        VFX_Slash_SpawnThrust(VFX_SLASH_PRESET_AIR_MACH, s0, c->dir,
                              c->dashDist + 1.15f, 0.0f, 0.34f, 0.96f);
        Kmkp_SpawnVoAnhSever(s0, s1, 0.32f, 0.42f);
        Wind_SpawnGust(s0, c->dir, 2.8f, 13.0f, 0.36f);
        Kmkp_StartWake(c, 2.10f, 0.85f, 0.45f, 0.90f, 4.8f);
        Kmkp_EmitEarthDust(c->origin, Vector3Negate(c->dir),
                           VFX_IMPACT_DUST_PRESET_GROUND_SLAM, VFX_IMPACT_DUST_SHAPE_BACK_WAKE,
                           1.12f, 0.68f, 0.85f, 5.2f, 1.04f, -0.06f, false, true);
        Audio_PlaySFXAt(SFX_MARTIAL_SWING, s0);
    }

    /* Continuous dense suspended leaf tunnel & dust trench throughout the dash */
    if (t >= KMKP_PIERCE_SNAP_START && t <= KMKP_PIERCE_DASH_END) {
        Kmkp_StepAirDustWake(c, (Vector3){ c->curPos.x, c->curPos.y + 0.14f, c->curPos.z });
        Kmkp_RecordWake(c, c->curPos, dt, 2.0f);
        Kmkp_StreamLeavesFromTip(c, tip, dt, 0.16f, 2, 0.14f, 0.60f, 0.90f);
        Kmkp_ApplyPierceLineHit(c, c->dashDist, KMKP_PIERCE_DASH_DMG, true, 0.6f, 0.0f);
    }

    /* Skidding brake stop (0.66s): crisp dust spray + quiet hush before snap! */
    if (!(c->leapFlags & 8u) && t >= KMKP_PIERCE_APEX) {
        c->leapFlags |= 8u;
        Kmkp_EndWake(c);
        Kmkp_EmitEarthDust(c->curPos, c->dir,
                           VFX_IMPACT_DUST_PRESET_FOOTSTEP, VFX_IMPACT_DUST_SHAPE_DIRECTIONAL,
                           1.08f, 0.64f, 0.84f, 5.2f, 1.00f, -0.08f, true, true);
        Kmkp_EmitLeafArcBand(c, c->curPos, 0.85f, 0.35f, atan2f(c->dir.z, c->dir.x),
                             240.0f * DEG2RAD, 28, 3.2f, 1.6f, 2.4f, 3.6f, 5.2f);
    }

    /* Act 3 (1.04..1.145s): staggered delayed ghost-cut shear tearing down the corridor! */
    if (!(c->leapFlags & 16u) && t >= KMKP_PIERCE_FLICK_PEAK) {
        c->leapFlags |= 16u;
        Wind_SpawnGust(Vector3Lerp(c->origin, c->curPos, 0.5f), right, 4.5f, 10.5f, 0.42f);
        Audio_PlaySFXAt(SFX_CLASH, c->curPos);
        Kmkp_ApplyPierceLineHit(c, c->dashDist, KMKP_PIERCE_SNAP_DMG, false, KMKP_PIERCE_KB_SPEED, 0.048f);
    }
    while (c->pierceSnapIdx < 4 && t >= KMKP_PIERCE_FLICK_PEAK + 0.035f * (float)c->pierceSnapIdx) {
        int s = c->pierceSnapIdx;
        float u = (float)s / 3.0f;
        float sgn = (s & 1) ? -1.0f : 1.0f;
        Vector3 p = Vector3Add(c->origin, Vector3Scale(c->dir, c->dashDist * (0.18f + 0.72f * u)));
        p.y = Kmkp_GroundY(p.x, p.z) + 0.72f + 0.55f * (s & 1);
        Vector3 f0 = Vector3Add(p, Vector3Add(Vector3Scale(right, -1.35f * sgn), (Vector3){ 0.0f, -0.22f, 0.0f }));
        Vector3 f1 = Vector3Add(p, Vector3Add(Vector3Scale(right,  1.45f * sgn), (Vector3){ 0.0f,  0.28f, 0.0f }));
        Kmkp_SpawnVoAnhSever(f0, f1, 0.24f, 0.24f);
        Kmkp_EmitLeafLineSpray(c, f0, f1, 18, Vector3Normalize(Vector3Add(Vector3Scale(right, sgn), Vector3Scale(c->dir, 0.25f))),
                               4.4f, 0.95f, false, 4.0f, 5.6f);
        Kmkp_EmitEarthDust(p, Vector3Scale(right, sgn), VFX_IMPACT_DUST_PRESET_KICK,
                           VFX_IMPACT_DUST_SHAPE_DIRECTIONAL,
                           0.82f, 0.48f, 0.68f, 5.4f, 0.96f, -0.06f, true, false);
        c->pierceSnapIdx++;
    }

    if (!(c->leapFlags & 64u) && t >= KMKP_PIERCE_RETREAT_PLANT) {
        c->leapFlags |= 64u;
        Kmkp_EmitEarthDust(c->curPos, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_FOOTSTEP, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           0.76f, 0.38f, 0.68f, 5.3f, 0.88f, -0.06f, true, true);
    }
}

/* ── Move 3 update: Khô Mộc Phản Diện (staggered triple-crescent volley) ── */
static void Kmkp_UpdateWaveCast(KmkpCastInst *c, float dt, Vector3 tip)
{
    float t = c->elapsed;
    const Agent *owner = Entity_GetAgent(c->ownerId);
    if (owner && owner->active) c->curPos = owner->position;

    if (t <= 0.95f) {
        Kmkp_StreamLeavesFromTip(c, tip, dt, 0.18f, 2, 0.28f, 0.55f, 0.80f);
    }
    if (!(c->leapFlags & 1u) && t >= KMKP_WAVE_REL_1) {
        c->leapFlags |= 1u;
        Vector3 right = { -c->dir.z, 0.0f, c->dir.x };
        Kmkp_SpawnWaveProj(c, -8.0f, -16.0f, 0.70f, 0.62f, 118.0f,
                           KMKP_WAVE_RADIUS, KMKP_WAVE_SMALL_DMG, KMKP_WAVE_MAX_DIST * 0.86f, false);
        Kmkp_EmitEarthDust(c->curPos, c->dir,
                           VFX_IMPACT_DUST_PRESET_FOOTSTEP, VFX_IMPACT_DUST_SHAPE_DIRECTIONAL,
                           0.78f, 0.44f, 0.68f, 5.3f, 0.90f, -0.06f, true, true);
        Vector3 a0 = Vector3Add(tip, Vector3Add(Vector3Scale(right, -0.75f), (Vector3){ 0.0f, -0.22f, 0.0f }));
        Vector3 a1 = Vector3Add(tip, Vector3Add(Vector3Scale(right,  0.75f), (Vector3){ 0.0f,  0.22f, 0.0f }));
        Kmkp_EmitLeafLineSpray(c, a0, a1, 18, c->dir, 4.2f, 0.85f, false, 3.6f, 5.2f);
    }
    if (!(c->leapFlags & 4u) && t >= KMKP_WAVE_REL_2) {
        c->leapFlags |= 4u;
        Vector3 right = { -c->dir.z, 0.0f, c->dir.x };
        Kmkp_SpawnWaveProj(c,  8.0f,  18.0f, 1.15f, 0.64f, -122.0f,
                           KMKP_WAVE_RADIUS, KMKP_WAVE_SMALL_DMG, KMKP_WAVE_MAX_DIST * 0.90f, false);
        Vector3 b0 = Vector3Add(tip, Vector3Add(Vector3Scale(right, -0.78f), (Vector3){ 0.0f,  0.26f, 0.0f }));
        Vector3 b1 = Vector3Add(tip, Vector3Add(Vector3Scale(right,  0.78f), (Vector3){ 0.0f, -0.22f, 0.0f }));
        Kmkp_EmitLeafLineSpray(c, b0, b1, 20, c->dir, 4.5f, 0.95f, false, 3.6f, 5.2f);
    }
    if (!(c->leapFlags & 8u) && t >= KMKP_WAVE_REL_3) {
        c->leapFlags |= 8u;
        Kmkp_SpawnWaveProj(c, 0.0f, 4.0f, 1.00f, 0.96f, 152.0f,
                           KMKP_WAVE_BIG_RADIUS, KMKP_WAVE_BIG_DMG, KMKP_WAVE_MAX_DIST, true);
        Kmkp_EmitEarthDust(c->curPos, c->dir,
                           VFX_IMPACT_DUST_PRESET_GROUND_SLAM, VFX_IMPACT_DUST_SHAPE_DIRECTIONAL,
                           1.15f, 0.72f, 0.86f, 5.1f, 1.02f, -0.08f, false, true);
        Kmkp_EmitLeafArcBand(c, Vector3Add(c->curPos, Vector3Scale(c->dir, 1.0f)),
                             0.90f, 0.55f, atan2f(c->dir.z, c->dir.x), 210.0f * DEG2RAD,
                             34, 4.8f, 1.4f, 2.2f, 4.0f, 5.6f);
    }
}

/* ── Move 4 update: Lạc Diệp Tứ Phương (3-tier tornado -> hush -> stomp) ── */
static void Kmkp_UpdateGatherMove(KmkpCastInst *c, float dt, Vector3 tip)
{
    float t = c->elapsed;
    const Agent *owner = Entity_GetAgent(c->ownerId);
    if (owner && owner->active) c->curPos = owner->position;

    /* Tier 1 low tornado + inward enemy pull */
    if (!(c->leapFlags & 1u) && t >= KMKP_GATHER_PULL_START) {
        c->leapFlags |= 1u;
        Wind_SpawnVortex((Vector3){ c->curPos.x, c->curPos.y + 0.50f, c->curPos.z },
                         (Vector3){ 0.0f, 1.0f, 0.0f }, KMKP_GATHER_RADIUS, 9.2f, 4.2f, 0.70f);
        MotionFields_SpawnStaticVortex((Vector3){ c->curPos.x, c->origin.y + 0.6f, c->curPos.z },
                                       (Vector3){ 0.0f, 1.0f, 0.0f }, KMKP_GATHER_RADIUS,
                                       10.5f, 16.0f, 0.72f, 0.06f, 0.14f);
        Kmkp_EmitDustSweepRing(c->curPos, 2.40f, 6, atan2f(c->dir.z, c->dir.x),
                              36.0f, 0.78f, 0.46f, 0.76f, true);
        Kmkp_EmitLeafArcBand(c, (Vector3){ c->curPos.x, c->curPos.y + 0.20f, c->curPos.z },
                             3.20f, 0.70f, 0.0f, 2.0f * PI, 52, -3.4f, 2.2f, 4.4f, 3.8f, 5.4f);
        Kmkp_SpawnVoAnhCut((Vector3){ c->curPos.x, c->curPos.y + 0.45f, c->curPos.z },
                           c->dir, 2.35f, 0.30f, 310.0f, 6.0f, 0.32f);

        int ids[16];
        int n = Entity_GetNearbyTargets(c->curPos, KMKP_GATHER_RADIUS, ids, 16);
        for (int i = 0; i < n; ++i) {
            int tid = ids[i];
            if (tid == c->ownerId || !Entity_CanDamageTarget(c->ownerId, tid)) continue;
            Entity_ApplyPull(tid, c->curPos, 4.6f, 0.58f);
        }
    }
    /* Tier 2 mid rising cone wall */
    if (!(c->leapFlags & 4u) && t >= 0.44f) {
        c->leapFlags |= 4u;
        Vector3 mid = { c->curPos.x, c->curPos.y + 0.90f, c->curPos.z };
        Wind_SpawnVortex((Vector3){ c->curPos.x, c->curPos.y + 1.25f, c->curPos.z },
                         (Vector3){ 0.0f, 1.0f, 0.0f }, KMKP_GATHER_RADIUS * 0.75f, 10.2f, 3.8f, 0.46f);
        Kmkp_EmitLeafArcBand(c, mid, 2.10f, 0.70f, 0.0f, 2.0f * PI, 44, -2.6f, 2.8f, 4.8f, 3.6f, 5.2f);
        Kmkp_SpawnVoAnhCut((Vector3){ c->curPos.x, c->curPos.y + 1.25f, c->curPos.z },
                           c->dir, 1.95f, 0.30f, -300.0f, -10.0f, 0.28f);
    }
    /* Tier 3 apex tight spiral crown */
    if (!(c->leapFlags & 8u) && t >= 0.68f) {
        c->leapFlags |= 8u;
        Vector3 hi = { c->curPos.x, c->curPos.y + 1.60f, c->curPos.z };
        Kmkp_EmitLeafArcBand(c, hi, 1.35f, 0.65f, 0.0f, 2.0f * PI, 34, -1.8f, 2.2f, 5.2f, 3.6f, 5.2f);
        if (!c->usingCustomClip) Skill_RequestAnimExact(c->ownerId, "ual2_sword_ground_pound", 0.58f);
    }

    if (t >= 0.16f && t < KMKP_GATHER_HUSH_T) {
        Kmkp_StreamLeavesFromTip(c, tip, dt, 0.24f, 2, 0.22f, 1.35f, 0.90f);
    }

    /* Crushing stomp after brief vacuum hush (0.84 -> 0.98s) */
    if (!(c->leapFlags & 2u) && t >= KMKP_GATHER_STOMP_T) {
        c->leapFlags |= 2u;
        Kmkp_EmitEarthDust(c->curPos, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_GROUND_SLAM, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           1.48f, 0.90f, 0.92f, 5.1f, 1.10f, -0.14f, false, true);
        Kmkp_EmitDustSweepRing(c->curPos, 1.30f, 4, atan2f(c->dir.z, c->dir.x) + 0.4f,
                              34.0f, 0.80f, 0.46f, 0.78f, true);
        Kmkp_SpawnVoAnhCut((Vector3){ c->curPos.x, c->curPos.y + 0.38f, c->curPos.z },
                           c->dir, 2.65f, 0.36f, 340.0f, 4.0f, 0.30f);
        Kmkp_EmitLeafArcBand(c, c->curPos, 0.70f, 0.45f, 0.0f, 2.0f * PI,
                             68, 5.2f, 2.2f, 2.6f, 4.0f, 5.8f);
        Wind_SpawnRadialBlast((Vector3){ c->curPos.x, c->curPos.y + 0.25f, c->curPos.z }, 6.4f, 11.2f, 0.55f);
        Kmkp_SpawnGroundWave(c->curPos, 13.5f, 1.4f, 3.0f, 42.0f, 0.60f, 0.82f);
        Audio_PlaySFXAt(SFX_CLASH, c->curPos);

        int ids[16];
        int n = Entity_GetNearbyTargets(c->curPos, KMKP_GATHER_RADIUS, ids, 16);
        int hitAny = 0;
        for (int i = 0; i < n; ++i) {
            int tid = ids[i];
            if (tid == c->ownerId || Kmkp_WasHit(c->landHitIds, c->landHitCount, tid)) continue;
            if (!Entity_CanDamageTarget(c->ownerId, tid)) continue;
            const Agent *tgt = Entity_GetAgent(tid);
            if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

            Kmkp_MarkHit(c->landHitIds, &c->landHitCount, tid);
            Entity_ApplyDamageFrom(tid, c->ownerId, KMKP_GATHER_DMG, 1.0f, (Vector3){ 0 });
            Entity_ApplyRoot(tid, KMKP_GATHER_ROOT_SECS);
            VoHoc_ApplyDryWoodMark(c->ownerId, tid, 2);
            hitAny++;
        }
        if (hitAny > 0) {
            TimeFX_Hitstop(0.052f, 0.08f);
            Audio_PlaySFXAt(SFX_MELEE_HIT, (Vector3){ c->curPos.x, c->curPos.y + 0.85f, c->curPos.z });
        }
    }
}

/* ── Move 6 update: Khô Đằng Hộ Thân (roaring autumn leaf-wall fortress) ── */
static void Kmkp_UpdateGuardMove(KmkpCastInst *c, float dt)
{
    const Agent *owner = Entity_GetAgent(c->ownerId);
    if (!owner || !owner->active || owner->health <= 0.0f) return;
    c->curPos = owner->position;
    c->leafTrailAccum += dt;
    if (c->leafTrailAccum >= 0.24f && c->leavesSpawned < KMKP_MAX_LEAVES_PER_CAST) {
        c->leafTrailAccum = 0.0f;
        /* Coherent lower vortex shell + alternating upper counter-rotating collar */
        Kmkp_EmitLeafArcBand(c, (Vector3){ c->curPos.x, c->curPos.y + 0.12f, c->curPos.z },
                             1.18f, 0.92f, 0.0f, 2.0f * PI, 8, -0.35f, 1.65f, 4.6f, 2.4f, 3.4f);
        if ((c->guardPulseIdx & 1) == 0) {
            Kmkp_EmitLeafArcBand(c, (Vector3){ c->curPos.x, c->curPos.y + 0.95f, c->curPos.z },
                                 1.45f, 0.70f, 0.0f, 2.0f * PI, 6, -0.25f, 0.85f, -3.0f, 2.2f, 3.2f);
        }
        c->guardPulseIdx++;
        Wind_SpawnVortex(c->curPos, (Vector3){ 0.0f, 1.0f, 0.0f }, 2.2f, 7.2f, 2.0f, 0.34f);
    }
    if (c->deflectLeft > 0) {
        CombatDeflectInfo hits[4];
        int blocked = Combat_DeflectProjectilesInRadiusEx(owner->position, KMKP_GUARD_PARRY_RADIUS,
                                                          c->ownerId, c->deflectLeft, hits, 4);
        if (blocked > 0) {
            c->deflectLeft -= blocked;
            Vector3 dPos = hits[0].pos;
            bool zero = false;
            Vector3 outDir = Kmkp_FlatDir(owner->position, dPos, &zero);
            if (zero) outDir = c->dir;

            if (!c->usingCustomClip) Skill_RequestAnimExact(c->ownerId, "sword_slash_quick_cut", 0.36f);
            Kmkp_EmitEarthDust(dPos, outDir,
                               VFX_IMPACT_DUST_PRESET_CLASH, VFX_IMPACT_DUST_SHAPE_FAN_PLANE,
                               1.22f, 0.78f, 0.88f, 5.1f, 1.04f, -0.06f, false, false);
            Kmkp_EmitDryLeafCluster(c, dPos, 0.32f, 28, Vector3Scale(outDir, 4.2f), 2.0f,
                                    1.08f, 3.0f, 4.4f);
            Vector3 chest = { owner->position.x, owner->position.y + 1.05f, owner->position.z };
            Kmkp_SpawnVoAnhCut(chest, outDir, 1.75f, 0.30f, 170.0f, -24.0f, 0.24f);
            Kmkp_SpawnVoAnhCut(chest, outDir, 1.65f, 0.28f, -170.0f, 24.0f, 0.24f);
            Wind_SpawnRadialBlast(dPos, 4.8f, 8.8f, 0.38f);
            MotionFields_SpawnPressureWave(dPos, 16.0f, 1.0f, 30.0f, 6.0f,
                                           0.42f, 0.02f, 0.14f, MOTION_RECEIVER_ALL_ENV);
            TimeFX_Hitstop(0.042f, 0.08f);
            Audio_PlaySFXAt(SFX_CLASH, dPos);
        }
    }
}

/* ── Move 7 update: Thu Phong Bộ (aerial Qinggong glide-step + slipstream) ─ */
static void Kmkp_UpdateBreezeMove(KmkpCastInst *c, float dt, Vector3 tip)
{
    float t = c->elapsed;
    float glideDur = 0.96f;
    float u = Clamp(t / glideDur, 0.0f, 1.0f);
    float arcH = sinf(u * PI) * KMKP_BREEZE_GLIDE_H;
    float easeX = 1.0f - powf(1.0f - u, 1.8f);

    c->curPos = Vector3Add(c->origin, Vector3Scale(c->dir, KMKP_BREEZE_GLIDE_DIST * easeX));
    c->curPos.y = Kmkp_GroundY(c->curPos.x, c->curPos.z) + arcH;
    Kmkp_SetPose(c->ownerId, c->curPos, c->yaw, true);

    if (!c->usingCustomClip && !(c->leapFlags & 4u) && t >= 0.42f) {
        c->leapFlags |= 4u;
        Skill_RequestAnimExact(c->ownerId, "kc_glide_loop", 0.56f);
    }

    if (t < glideDur) {
        Vector3 right = { -c->dir.z, 0.0f, c->dir.x };
        Kmkp_StepAirDustWake(c, (Vector3){ c->curPos.x, c->curPos.y + 0.12f, c->curPos.z });
        Kmkp_RecordWake(c, c->curPos, dt, 1.8f);
        Kmkp_StreamLeavesFromTip(c, tip, dt, 0.14f, 2, 0.18f, 0.65f, 0.85f);
        c->leafTrailAccum += dt;
        if (c->leafTrailAccum >= 0.055f) {
            c->leafTrailAccum = 0.0f;
            float sway = sinf(t * 14.0f) * 0.22f;
            Vector3 footPt = Vector3Add((Vector3){ c->curPos.x, c->curPos.y + 0.20f, c->curPos.z },
                                        Vector3Scale(right, sway));
            Vector3 footVel = Vector3Add(Vector3Scale(c->dir, -1.2f),
                                         Vector3Add(Vector3Scale(right, -sway * 2.2f),
                                                    (Vector3){ 0.0f, 0.45f, 0.0f }));
            Kmkp_EmitDryLeafCluster(c, footPt, 0.12f, 2, footVel, 0.55f, 0.0f, 3.6f, 5.2f);
        }
    }

    /* Feather-soft landing ripple empowering the whole 5.2m area */
    if (!(c->leapFlags & 1u) && t >= glideDur) {
        c->leapFlags |= 1u;
        if (!c->usingCustomClip) Skill_RequestAnimExact(c->ownerId, "kc_land", 0.45f);
        c->curPos.y = Kmkp_GroundY(c->curPos.x, c->curPos.z);
        Kmkp_EmitEarthDust(c->curPos, (Vector3){ 0.0f, 1.0f, 0.0f },
                           VFX_IMPACT_DUST_PRESET_FOOTSTEP, VFX_IMPACT_DUST_SHAPE_GROUND_RING,
                           1.12f, 0.54f, 0.78f, 5.3f, 0.96f, -0.04f, true, true);
        Kmkp_EndWake(c);
        Wind_SpawnRadialBlast(c->curPos, KMKP_BREEZE_AURA_RADIUS, 7.6f, 0.50f);
        Kmkp_SpawnGroundWave(c->curPos, 12.0f, 1.1f, 2.4f, 28.0f, 0.55f, 0.68f);
        Kmkp_EmitLeafArcBand(c, c->curPos, 0.85f, 0.35f, 0.0f, 2.0f * PI,
                             48, 4.2f, 1.8f, 3.0f, 3.8f, 5.4f);
    }
}

void Kmkp_Update(KmkpMove move, float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;

    if (move == KMKP_KHO_MOC_PHAN_DIEN) {
        Kmkp_UpdateWaves(dt);
    }

    for (int i = 0; i < KMKP_MAX_ACTIVE; ++i) {
        KmkpCastInst *c = &s_casts[i];
        if (!c->active || c->move != move) continue;

        c->elapsed += dt;

        Vector3 hilt = { 0 }, tip = { 0 };
        Kmkp_SampleBladeWorld(c, &hilt, &tip);

        if (c->move == KMKP_TAO_DIEP_HOI_PHONG) {
            Kmkp_UpdateSweepMove(c, dt, tip);
            if (c->elapsed >= KMKP_SWEEP_TOTAL_DUR) { Kmkp_Cleanup(c); c->active = false; }
        } else if (c->move == KMKP_LAO_CHI_XUYEN_TAM) {
            Kmkp_UpdatePierceMove(c, dt, tip);
            if (c->elapsed >= KMKP_PIERCE_TOTAL_DUR) { Kmkp_Cleanup(c); c->active = false; }
        } else if (c->move == KMKP_KHO_MOC_PHAN_DIEN) {
            Kmkp_UpdateWaveCast(c, dt, tip);
            if (c->elapsed >= KMKP_WAVE_CAST_DUR) { Kmkp_Cleanup(c); c->active = false; }
        } else if (c->move == KMKP_LAC_DIEP_TU_PHUONG) {
            Kmkp_UpdateGatherMove(c, dt, tip);
            if (c->elapsed >= KMKP_GATHER_TOTAL_DUR) { Kmkp_Cleanup(c); c->active = false; }
        } else if (c->move == KMKP_KHO_DANG_HO_THAN) {
            Kmkp_UpdateGuardMove(c, dt);
            if (c->elapsed >= KMKP_GUARD_TOTAL_DUR) { Kmkp_Cleanup(c); c->active = false; }
        } else if (c->move == KMKP_THU_PHONG_BO) {
            Kmkp_UpdateBreezeMove(c, dt, tip);
            if (c->elapsed >= KMKP_BREEZE_TOTAL_DUR) { Kmkp_Cleanup(c); c->active = false; }
        } else {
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
}

void Kmkp_Draw(KmkpMove move)
{
    (void)move;
}
