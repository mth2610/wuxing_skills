#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"
#include "skills/skill_helper.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "combat/combat.h"
#include "core/afterimage.h"
#include "core/composition/visual_composer.h"
#include "core/motion/motion_env_recipe.h"
#include "core/time_fx.h"
#include "core/wind/wind_system.h"
#include "character/character_model.h"
#include "entities/entities.h"
#include "maps/map_manager.h"
#include "raymath.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Tuyết Vực Kiếm Pháp (Ink-Glacier Swordplay — Hàn Mặc Băng Kiếm) ────────
 * 1 unit = 1 meter. Zero malloc/free; static pools only.
 * High-contrast Ink-Glacier visual direction (`VFX_SLASH_PRESET_GLACIAL_INK` +
 * deep sapphire refractive Ice Swords + Frozen Humanoid Ice-Statue Clone +
 * Tru Tiên Frost Sword Mandala) designed to pop cleanly on both night arenas
 * and bright sunlit sand/snow. */

#define TVKP_MAX_RANGE_PROBE      3.20f
#define TVKP_WAVE_SPEED           22.0f
#define TVKP_WAVE_MAX_DIST        14.50f
#define TVKP_WAVE_RADIUS          0.95f
#define TVKP_HAN_MANG_WAVES       5
#define TVKP_HAN_MANG_HOVER_H     2.30f
#define TVKP_DASH_DIST            5.60f
#define TVKP_DASH_ACTIVE_SECS     0.24f
#define TVKP_DASH_HIT_RADIUS      2.35f
#define TVKP_CAGE_RADIUS          3.60f
#define TVKP_CAGE_TELEGRAPH_SECS  0.66f /* >= 0.60s mandatory C9 telegraph */
#define TVKP_DOMAIN_RADIUS        3.00f
#define TVKP_DOMAIN_LUNGE_DIST    3.20f
#define TVKP_DOMAIN_SHATTER_DELAY 0.42f
#define TVKP_WARD_DURATION        3.50f
#define TVKP_WARD_RADIUS          1.45f
#define TVKP_ZONE_RADIUS          3.80f
#define TVKP_ZONE_DURATION        4.50f
#define TVKP_ZONE_PULSES          4

typedef struct {
    const char *skillName;
    const char *animWindup;
    const char *animActive;
    float       maxCastDist;
    float       activeSecs;
    float       recoverySecs;
    float       faceWeight;
} TvkpMoveSpec;

static const TvkpMoveSpec kTvkpMoves[TVKP_MOVE_COUNT] = {
    [TVKP_SO_TUYET]    = { "TVKP_SO_TUYET_DIEM_KIEM",   "sword_equip_over_shoulder", "sword_slash_rising_diag", 3.2f, 0.34f, 0.14f, 3.0f },
    [TVKP_HAN_MANG]    = { "TVKP_HAN_MANG_TIET_ANH",    "backflip",                  "backflip",                9.5f, 1.38f, 0.22f, 3.0f },
    [TVKP_TAP_TUYET]   = { "TVKP_TAP_TUYET_LUOC_ANH",   "sword_lunge_dash_slash",    "sword_lunge_dash_slash",  5.6f, 0.50f, 0.20f, 3.0f },
    [TVKP_BANG_LUAN]   = { "TVKP_BANG_LUAN_TOA_DIA",    "sword_heavy_spin_sweep",    "sword_thrust_upward",     8.0f, 0.48f, 0.28f, 3.0f },
    [TVKP_THIEN_SUONG] = { "TVKP_THIEN_SUONG_TOAI_VUC", "jump",                      "sword_cleave_downward",   6.5f, 0.56f, 0.35f, 3.0f },
    [TVKP_TUYET_KINH]  = { "TVKP_TUYET_KINH_HOAN_KIEM", "sword_slash_inward",        NULL,                      0.0f, TVKP_WARD_DURATION, 0.16f, 0.0f },
    [TVKP_TINH_TAM]    = { "TVKP_TUYET_VUC_TINH_TAM",   "sword_run_jump_slam",       NULL,                      0.0f, TVKP_ZONE_DURATION, 0.20f, 3.0f },
};

typedef enum {
    TVKP_PHASE_INACTIVE = 0,
    TVKP_PHASE_WINDUP,
    TVKP_PHASE_ACTIVE,
    TVKP_PHASE_RECOVERY
} TvkpPhase;

typedef struct {
    bool    active;
    Vector3 pos;
    Vector3 dir;
    float   dist;
    float   maxDist;
    float   dmgWeight;
    int     vfxHandle;
} TvkpWave;

typedef struct {
    bool      active;
    bool      freeCast;
    TvkpPhase phase;
    int       ownerAgentId;
    int       slot;
    Vector3   startPos;
    Vector3   targetPos;
    Vector3   dir;
    float     phaseTimer;
    float     elapsed;
    float     windupSecs;
    float     activeSecs;
    float     recoverySecs;
    float     pveScale;
    float     ghostAccum;
    int       subStep;
    int       deflectsRemaining;
    int       pulseIndex;
    int       vfxHandleA;
    int       vfxHandleB;
    int       vfxHandleC;
    TvkpWave  waves[TVKP_HAN_MANG_WAVES];
    int       wavesSpawned;
    uint32_t  markedMask;
    Vector3   aerialAnchor;
    bool      aerialHoverActive;
    MotionRecipeInstance motionRecipe;
} TvkpCast;

static TvkpCast s_casts[TVKP_MOVE_COUNT][MAX_AGENTS];
static const VoHocSkillDef *s_defs[TVKP_MOVE_COUNT];
static int s_skillIds[TVKP_MOVE_COUNT];

/* ── Helpers ─────────────────────────────────────────────────────────────── */

static Vector3 Tvkp_FlatDir(Vector3 from, Vector3 to)
{
    Vector3 d = { to.x - from.x, 0.0f, to.z - from.z };
    float len = Vector3Length(d);
    if (len < 0.001f) return (Vector3){ 0.0f, 0.0f, 1.0f };
    return Vector3Scale(d, 1.0f / len);
}

static Vector3 Tvkp_GroundPos(float x, float z)
{
    return (Vector3){ x, VFX_GroundHeightFromMap(x, z, NULL), z };
}

static Vector3 Tvkp_ClampTarget(Vector3 origin, Vector3 target, float maxDist)
{
    Vector3 d = Vector3Subtract(target, origin);
    float len = Vector3Length(d);
    if (len < 0.01f) return Vector3Add(origin, (Vector3){ 0.0f, 0.0f, maxDist * 0.5f });
    if (maxDist > 0.0f && len > maxDist) {
        return Vector3Add(origin, Vector3Scale(d, maxDist / len));
    }
    return target;
}

static Vector3 Tvkp_ClampArenaXZ(Vector3 startPos, Vector3 p)
{
    Vector3 center = { 0 };
    float   radius = 0.0f;
    MapManager_GetActiveBounds(&center, &radius);
    if (radius > 1.0f) {
        Vector3 ds = { startPos.x - center.x, 0.0f, startPos.z - center.z };
        if (Vector3Length(ds) <= radius) {
            Vector3 d = { p.x - center.x, 0.0f, p.z - center.z };
            float len = Vector3Length(d);
            float maxR = radius - 0.65f;
            if (len > maxR && len > 0.001f) {
                p.x = center.x + (d.x / len) * maxR;
                p.z = center.z + (d.z / len) * maxR;
            }
        }
    }
    return p;
}

static void Tvkp_SetPose(int agentId, Vector3 pos, Vector3 faceDir, float pitchRad)
{
    SkillAgentPoseOverride pose = { 0 };
    pose.active       = true;
    pose.overridePos  = true;
    pose.position     = pos;
    pose.yawRadians   = atan2f(faceDir.x, faceDir.z);
    pose.pitchRadians = pitchRad;
    pose.pivotY       = 0.90f;
    Skill_SetAgentPoseOverride(agentId, &pose);
    Entity_SetPosition(agentId, pos);
}

static void Tvkp_SpawnAfterimage(Vector3 pos, float yawRad, unsigned char alpha, float life)
{
    if (!CharacterModel_IsLoaded()) return;
    Matrix xf = MatrixMultiply(MatrixRotateY(yawRad), MatrixTranslate(pos.x, pos.y, pos.z));
    Afterimage_Spawn(CharacterModel_GetModel(), xf, ColorAlpha(ELEMENT_COLOR_WATER, (float)alpha / 255.0f), life);
}

static void Tvkp_SpawnSnowBlizzard(Vector3 from, Vector3 to, int grains, float spread,
                                   float launchSpeed, float swirlSpeed, float life)
{
    VFX_GranularSandConfig gcfg = VFX_GranularSand_DefaultConfig();
    VFX_GranularSand_ApplyPreset(&gcfg, VFX_GRANULAR_PRESET_FROST_SHARD_BLIZZARD);
    gcfg.grainCount     = grains;
    gcfg.spreadRadius   = spread;
    gcfg.bedRadius      = spread * 1.45f;
    gcfg.chargeDuration = 0.08f;
    gcfg.launchSpeed    = launchSpeed;
    gcfg.swirlSpeed     = swirlSpeed;
    gcfg.lifetime       = life;
    VFX_ComposeGranularSandEx(from, to, &gcfg);
}

static float Tvkp_PvEScale(int agentId, int skillIdx)
{
    const Agent *a = Entity_GetAgent(agentId);
    if (!a) return 1.0f;
    if (a->lastCastSkillIndex == skillIdx && a->lastCastDamageScale > 0.05f) {
        return a->lastCastDamageScale;
    }
    return 1.0f;
}

static void Tvkp_SpawnInkSlash(Vector3 origin, Vector3 dir, float radius, float width,
                               float arcDeg, float tiltDeg, float duration, VFX_SlashShape shape)
{
    VFX_SlashConfig sc = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_GLACIAL_INK);
    sc.shape       = shape;
    sc.origin      = origin;
    sc.dir         = dir;
    sc.planeNormal = (Vector3){ 0.0f, 1.0f, 0.0f };
    sc.radius      = radius;
    sc.width       = width;
    sc.arcDeg      = arcDeg;
    sc.tiltDeg     = tiltDeg;
    sc.duration    = duration;
    sc.scale       = 1.0f;
    VFX_Slash_Spawn(&sc);
}

static void Tvkp_SpawnSeverLine(Vector3 from, Vector3 to, float width, float duration)
{
    Vector3 d = Vector3Subtract(to, from);
    if (Vector3LengthSqr(d) < 0.01f) return;
    VFX_SlashConfig sc = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_GLACIAL_INK);
    sc.shape    = VFX_SLASH_SHAPE_SEVER_LINE;
    sc.origin   = from;
    sc.endPos   = to;
    sc.dir      = Vector3Normalize(d);
    sc.width    = width;
    sc.duration = duration;
    sc.scale    = 1.0f;
    VFX_Slash_Spawn(&sc);
}

static void Tvkp_CleanupVfx(TvkpMove move, TvkpCast *c)
{
    if (!c) return;
    if (move == TVKP_SO_TUYET || move == TVKP_HAN_MANG ||
        move == TVKP_TAP_TUYET || move == TVKP_THIEN_SUONG) {
        Skill_ClearAgentPoseOverride(c->ownerAgentId);
    }
    if (move == TVKP_HAN_MANG) {
        if (c->vfxHandleB > 0) { VFX_QiStrands_Kill(c->vfxHandleB); c->vfxHandleB = 0; }
        for (int w = 0; w < TVKP_HAN_MANG_WAVES; w++) {
            if (c->waves[w].vfxHandle > 0) {
                VFX_Slash_Kill(c->waves[w].vfxHandle);
                c->waves[w].vfxHandle = 0;
            }
            c->waves[w].active = false;
        }
    } else if (move == TVKP_TAP_TUYET) {
        if (c->vfxHandleA > 0) { VFX_FrostEcho_Kill(c->vfxHandleA); c->vfxHandleA = 0; }
        if (c->vfxHandleB > 0) { VFX_LightningArc_Kill(c->vfxHandleB); c->vfxHandleB = 0; }
    } else if (move == TVKP_BANG_LUAN) {
        if (c->vfxHandleA > 0) { VFX_IceSwordArray_Kill(c->vfxHandleA); c->vfxHandleA = 0; }
        if (c->vfxHandleB > 0) { VFX_InkSpread_Kill(c->vfxHandleB); c->vfxHandleB = 0; }
    } else if (move == TVKP_THIEN_SUONG) {
        if (c->vfxHandleA > 0) { VFX_IceSwordArray_Kill(c->vfxHandleA); c->vfxHandleA = 0; }
        if (c->vfxHandleB > 0) { VFX_QiStrands_Kill(c->vfxHandleB); c->vfxHandleB = 0; }
    } else if (move == TVKP_TUYET_KINH) {
        if (c->vfxHandleA > 0) { VFX_IceSwordArray_Kill(c->vfxHandleA); c->vfxHandleA = 0; }
        if (c->vfxHandleB > 0) { VFX_QiStrands_Kill(c->vfxHandleB); c->vfxHandleB = 0; }
    } else if (move == TVKP_TINH_TAM) {
        if (c->vfxHandleA > 0) { VFX_IceSwordArray_Kill(c->vfxHandleA); c->vfxHandleA = 0; }
        if (c->vfxHandleB > 0) { VFX_InkSpread_Kill(c->vfxHandleB); c->vfxHandleB = 0; }
        if (c->vfxHandleC > 0) { VFX_QiStrands_Kill(c->vfxHandleC); c->vfxHandleC = 0; }
    }
    MotionRecipe_Stop(&c->motionRecipe);
}

static void Tvkp_ApplyDamageSlowMark(int attackerId, int targetId, float dmg,
                                     float slowPct, float slowSecs, int markStacks,
                                     Vector3 kbVec, bool applyFreeCast)
{
    if (applyFreeCast) return;
    Entity_ApplyDamageFrom(targetId, attackerId, dmg, 1.0f, kbVec);
    if (slowPct > 0.0f && slowSecs > 0.0f) {
        Entity_AddModifier(targetId, 1.0f - slowPct, slowSecs);
    }
    if (markStacks > 0) {
        VoHoc_ApplyFrostMark(attackerId, targetId, markStacks);
    }
}

/* ── Abort & Lifecycle Queries ───────────────────────────────────────────── */

static void Tvkp_AbortAgent(int agentId)
{
    if (agentId < 0 || agentId >= MAX_AGENTS) return;
    for (int m = 0; m < TVKP_MOVE_COUNT; m++) {
        TvkpCast *c = &s_casts[m][agentId];
        if (c->active) {
            Tvkp_CleanupVfx((TvkpMove)m, c);
            c->active = false;
            c->phase  = TVKP_PHASE_INACTIVE;
        }
    }
}

static bool Tvkp_HasActive0(int a) { return (a >= 0 && a < MAX_AGENTS) && s_casts[0][a].active; }
static bool Tvkp_HasActive1(int a) { return (a >= 0 && a < MAX_AGENTS) && s_casts[1][a].active; }
static bool Tvkp_HasActive2(int a) { return (a >= 0 && a < MAX_AGENTS) && s_casts[2][a].active; }
static bool Tvkp_HasActive3(int a) { return (a >= 0 && a < MAX_AGENTS) && s_casts[3][a].active; }
static bool Tvkp_HasActive4(int a) { return (a >= 0 && a < MAX_AGENTS) && s_casts[4][a].active; }
static bool Tvkp_HasActive5(int a) { return (a >= 0 && a < MAX_AGENTS) && s_casts[5][a].active; }
static bool Tvkp_HasActive6(int a) { return (a >= 0 && a < MAX_AGENTS) && s_casts[6][a].active; }

typedef bool (*TvkpLifecycleFn)(int);
static const TvkpLifecycleFn kLifecycleFns[TVKP_MOVE_COUNT] = {
    Tvkp_HasActive0, Tvkp_HasActive1, Tvkp_HasActive2, Tvkp_HasActive3,
    Tvkp_HasActive4, Tvkp_HasActive5, Tvkp_HasActive6
};

/* ── Init / Unload ───────────────────────────────────────────────────────── */

void Tvkp_Init(TvkpMove move)
{
    if (move < 0 || move >= TVKP_MOVE_COUNT) return;
    for (int i = 0; i < MAX_AGENTS; i++) {
        memset(&s_casts[move][i], 0, sizeof(TvkpCast));
    }
    const char *name = kTvkpMoves[move].skillName;
    s_skillIds[move] = Skill_GetIndexByName(name);
    s_defs[move]     = VoHoc_FindByName(name);
    if (s_skillIds[move] >= 0 && s_defs[move]) {
        RegisterSkillManaCost(s_skillIds[move], s_defs[move]->mana);
        RegisterSkillCooldown(s_skillIds[move], s_defs[move]->cooldown);
        RegisterSkillCastAnimSeconds(s_skillIds[move], s_defs[move]->castSecs);
        RegisterSkillAbort(s_skillIds[move], Tvkp_AbortAgent);
        RegisterSkillLifecycleQuery(s_skillIds[move], kLifecycleFns[move]);
    }
}

void Tvkp_Unload(TvkpMove move)
{
    if (move < 0 || move >= TVKP_MOVE_COUNT) return;
    for (int i = 0; i < MAX_AGENTS; i++) {
        if (s_casts[move][i].active) {
            Tvkp_CleanupVfx(move, &s_casts[move][i]);
            s_casts[move][i].active = false;
            s_casts[move][i].phase  = TVKP_PHASE_INACTIVE;
        }
    }
}

/* ── Cast (Phase 1: Wind-up / Khởi) ──────────────────────────────────────── */

void Tvkp_Cast(TvkpMove move, int agentId, Vector3 start, Vector3 target)
{
    if (move < 0 || move >= TVKP_MOVE_COUNT) return;
    if (agentId < 0 || agentId >= MAX_AGENTS) return;

    TvkpCast *c = &s_casts[move][agentId];
    if (c->active) {
        Tvkp_CleanupVfx(move, c);
    }
    memset(c, 0, sizeof(*c));

    const Agent *owner = Entity_GetAgent(agentId);
    Vector3 anchor = owner ? owner->position : start;
    Vector3 dir    = Tvkp_FlatDir(anchor, target);

    const VoHocSkillDef *def = s_defs[move] ? s_defs[move] : VoHoc_FindByName(kTvkpMoves[move].skillName);
    float windup = def ? def->castSecs : 0.25f;

    c->active       = true;
    c->freeCast     = SkillManager_IsFreeCast();
    c->phase        = TVKP_PHASE_WINDUP;
    c->ownerAgentId = agentId;
    c->slot         = agentId;
    c->startPos     = anchor;
    c->targetPos    = Tvkp_ClampTarget(anchor, target, kTvkpMoves[move].maxCastDist);
    c->dir          = dir;
    c->windupSecs   = windup;
    c->activeSecs   = kTvkpMoves[move].activeSecs;
    c->recoverySecs = kTvkpMoves[move].recoverySecs;
    c->pveScale     = Tvkp_PvEScale(agentId, s_skillIds[move]);

    if (kTvkpMoves[move].animWindup) {
        Skill_RequestAnim(agentId, kTvkpMoves[move].animWindup, windup);
    }

    switch (move) {
    case TVKP_SO_TUYET: {
        /* Iaido coil-in before Triangle Flash-Step Sever */
        Vector3 gp = Tvkp_GroundPos(anchor.x, anchor.z);
        VFX_InkSpreadConfig ic = VFX_InkSpread_DefaultConfig();
        ic.variant = VFX_INK_GLACIAL_FROST;
        ic.radius  = 1.25f;
        ic.inward  = true;
        ic.density = 0.80f;
        VFX_InkSpread_SpawnEx(gp, &ic, windup + 0.12f);
        Tvkp_SpawnAfterimage(anchor, owner ? owner->facingYaw : atan2f(dir.x, dir.z), 165, 0.28f);
        PlayCastSound(EFFECT_PRESET_ICE_SHATTER);
        break;
    }
    case TVKP_HAN_MANG: {
        /* Backflip #1 begins immediately on cast */
        Tvkp_SpawnAfterimage(anchor, owner ? owner->facingYaw : atan2f(dir.x, dir.z), 175, 0.30f);
        VFX_InkSpreadConfig ic = VFX_InkSpread_DefaultConfig();
        ic.variant = VFX_INK_GLACIAL_FROST;
        ic.radius  = 1.25f;
        ic.density = 0.80f;
        VFX_InkSpread_SpawnEx(Tvkp_GroundPos(anchor.x, anchor.z), &ic, 0.48f);
        PlayCastSound(EFFECT_PRESET_ICE_SHATTER);
        break;
    }
    case TVKP_TAP_TUYET: {
        /* Freeze departure ground circle right before leaving the Frozen Humanoid Clone */
        VFX_InkSpreadConfig ic = VFX_InkSpread_DefaultConfig();
        ic.variant = VFX_INK_GLACIAL_FROST;
        ic.radius  = 1.35f;
        ic.inward  = true;
        VFX_InkSpread_SpawnEx(Tvkp_GroundPos(anchor.x, anchor.z), &ic, windup + 0.20f);
        PlayCastSound(EFFECT_PRESET_ICE_SHATTER);
        break;
    }
    case TVKP_BANG_LUAN: {
        /* C9 Mandatory >= 0.60s Telegraph: Spinning 6-Sword Horizontal Guillotine Wheel
         * + Tru Tiên Frost Sword Mandala — ZERO ugly stock crystal spikes! */
        Vector3 tg = Tvkp_GroundPos(c->targetPos.x, c->targetPos.z);
        c->targetPos = tg;

        VFX_IceSwordArrayConfig wcfg = VFX_IceSwordArray_DefaultConfig();
        wcfg.mode           = VFX_ICE_SWORD_LOTUS_WHEEL;
        wcfg.swordCount     = 6;
        wcfg.swordScale     = 1.05f;
        wcfg.canopyRadius   = TVKP_CAGE_RADIUS;
        wcfg.emergeDuration = 0.16f;
        c->vfxHandleA = VFX_IceSwordArray_Spawn(anchor, tg, &wcfg);

        VFX_InkSpreadConfig ic = VFX_InkSpread_DefaultConfig();
        ic.variant  = VFX_INK_GLACIAL_FROST;
        ic.radius   = TVKP_CAGE_RADIUS * 1.05f;
        ic.inward   = true;
        ic.density  = 0.85f;
        c->vfxHandleB = VFX_InkSpread_SpawnEx(tg, &ic, windup + 0.25f);
        /* Physical swirling snow ring marking the 0.66s C9 telegraph boundary (no magic rune circle) */
        Tvkp_SpawnSnowBlizzard(tg, (Vector3){ tg.x, tg.y + 0.85f, tg.z },
                               480, TVKP_CAGE_RADIUS * 0.88f, 3.2f, 8.5f, windup + 0.30f);
        PlayCastSound(EFFECT_PRESET_ICE_SHATTER);
        break;
    }
    case TVKP_THIEN_SUONG: {
        /* Vault skyward as Sovereign 3.3m Crystal Greatsword + 7-Sword Canopy manifests */
        Vector3 center = Tvkp_GroundPos(anchor.x + dir.x * TVKP_DOMAIN_LUNGE_DIST,
                                        anchor.z + dir.z * TVKP_DOMAIN_LUNGE_DIST);
        c->targetPos = center;

        VFX_IceSwordArrayConfig iscfg = VFX_IceSwordArray_DefaultConfig();
        iscfg.mode           = VFX_ICE_SWORD_CANOPY_RAIN;
        iscfg.swordCount     = 8;
        iscfg.swordScale     = 1.12f;
        iscfg.canopyRadius   = TVKP_DOMAIN_RADIUS;
        iscfg.canopyHeight   = 3.80f;
        iscfg.emergeDuration = windup * 0.75f;
        c->vfxHandleA = VFX_IceSwordArray_Spawn(anchor, center, &iscfg);

        VFX_QiStrandsConfig qc = VFX_QiStrands_DefaultConfig();
        qc.variant     = VFX_QI_STRANDS_GLACIAL_WIND;
        qc.radius      = TVKP_DOMAIN_RADIUS * 1.15f;
        qc.strandCount = 5;
        qc.ribbonWidth = 0.24f;
        qc.swirlSpeed  = 2.10f;
        c->vfxHandleB = VFX_QiStrands_SpawnEx(center, &qc, windup + 0.55f);
        PlayCastSound(EFFECT_PRESET_ICE_SHATTER);
        break;
    }
    case TVKP_TUYET_KINH:
    case TVKP_TINH_TAM:
        PlayCastSound(EFFECT_PRESET_ICE_SHATTER);
        break;
    default:
        break;
    }
}

/* ── Phase 2 Transition (Phát) ───────────────────────────────────────────── */

static void Tvkp_EnterActive(TvkpMove move, TvkpCast *c)
{
    c->phase      = TVKP_PHASE_ACTIVE;
    c->phaseTimer = 0.0f;

    const Agent *owner = Entity_GetAgent(c->ownerAgentId);
    Vector3 anchor = owner ? owner->position : c->startPos;
    Vector3 dir    = c->dir;

    if (kTvkpMoves[move].animActive) {
        Skill_RequestAnim(c->ownerAgentId, kTvkpMoves[move].animActive,
                          (move == TVKP_HAN_MANG) ? 0.26f : c->activeSecs);
    }

    switch (move) {
    case TVKP_SO_TUYET: {
        /* Beat 1: Blink-step to target's LEFT flank + bold Ink-Glacier diagonal slash */
        Vector3 right = { -dir.z, 0.0f, dir.x };
        Vector3 leftFlank = Tvkp_ClampArenaXZ(c->startPos,
                                              Vector3Add(Vector3Subtract(c->targetPos, Vector3Scale(dir, 0.55f)),
                                                         Vector3Scale(right, -1.25f)));
        leftFlank.y = VFX_GroundHeightFromMap(leftFlank.x, leftFlank.z, NULL);
        Vector3 aim1 = Tvkp_FlatDir(leftFlank, c->targetPos);
        Tvkp_SetPose(c->ownerAgentId, leftFlank, aim1, 0.12f);
        Tvkp_SpawnAfterimage(leftFlank, atan2f(aim1.x, aim1.z), 195, 0.26f);

        Vector3 slashOrigin = { leftFlank.x + aim1.x * 0.40f, leftFlank.y + 1.05f, leftFlank.z + aim1.z * 0.40f };
        Tvkp_SpawnInkSlash(slashOrigin, aim1, 2.35f, 0.88f, 138.0f, 36.0f, 0.26f, VFX_SLASH_SHAPE_ARC);
        c->subStep = 0;
        break;
    }
    case TVKP_HAN_MANG: {
        /* Backflip #2 chaining out of Backflip #1 */
        Tvkp_SpawnAfterimage(anchor, owner ? owner->facingYaw : atan2f(dir.x, dir.z), 185, 0.32f);
        VFX_SpawnShockRing(Tvkp_GroundPos(anchor.x, anchor.z), (Vector3){ 0.0f, 1.0f, 0.0f },
                           VC_MAT_ICE, 1.20f, 0.24f);
        c->subStep           = 0;
        c->wavesSpawned      = 0;
        c->markedMask        = 0;
        c->aerialHoverActive = false;
        break;
    }
    case TVKP_TAP_TUYET: {
        /* Flash-freeze character's exact mid-lunge pose into Frozen Humanoid Clone, then skate PAST target */
        VFX_FrostEchoConfig fcfg = VFX_FrostEcho_DefaultConfig();
        if (CharacterModel_IsLoaded()) {
            fcfg.model = CharacterModel_GetModel();
            if (CharacterModel_IsGpuSkinningEnabled()) {
                CharacterModel_EnsureGpuSkinAttribs(&fcfg.model);
            }
        }
        fcfg.hasYaw   = true;
        fcfg.yawRad   = owner ? owner->facingYaw : atan2f(dir.x, dir.z);
        fcfg.scale    = 1.0f;
        fcfg.holdSecs = 0.42f;
        c->vfxHandleA = VFX_FrostEcho_Spawn(Tvkp_GroundPos(c->startPos.x, c->startPos.z), dir, &fcfg);

        /* Razor Ink-Glacier Sever-Line carving through the 5.6m black-ice dash path */
        Vector3 dashEnd = Tvkp_ClampArenaXZ(c->startPos, Vector3Add(c->startPos, Vector3Scale(dir, TVKP_DASH_DIST)));
        dashEnd.y = VFX_GroundHeightFromMap(dashEnd.x, dashEnd.z, NULL);
        Tvkp_SpawnSeverLine(
            (Vector3){ c->startPos.x, c->startPos.y + 0.95f, c->startPos.z },
            (Vector3){ dashEnd.x,     dashEnd.y     + 0.95f, dashEnd.z },
            0.92f, 0.34f);
        /* Physical snow & ice-shard wake sprayed along the 5.6m black-ice skate corridor */
        Tvkp_SpawnSnowBlizzard(Tvkp_GroundPos(c->startPos.x, c->startPos.z),
                               dashEnd, 640, 0.95f, 9.5f, 4.5f, 1.45f);

        c->ghostAccum = 0.04f;
        c->subStep    = 0;
        break;
    }
    case TVKP_BANG_LUAN: {
        /* IRIS GUILLOTINE CLOSURE: 6 orbiting Ice Swords snap radially inward + 6 intersecting Sever-Lines */
        Vector3 tg = c->targetPos;
        VFX_IceSwordArray_TriggerPlunge(c->vfxHandleA, tg);

        for (int s = 0; s < 6; s++) {
            float ang = ((float)s / 6.0f) * PI + 0.26f;
            Vector3 ax = { cosf(ang), 0.0f, sinf(ang) };
            Vector3 pA = { tg.x - ax.x * TVKP_CAGE_RADIUS, tg.y + 0.78f, tg.z - ax.z * TVKP_CAGE_RADIUS };
            Vector3 pB = { tg.x + ax.x * TVKP_CAGE_RADIUS, tg.y + 0.78f, tg.z + ax.z * TVKP_CAGE_RADIUS };
            Tvkp_SpawnSeverLine(pA, pB, 0.76f, 0.32f);
        }
        VFX_SpawnShockRing(tg, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_ICE, TVKP_CAGE_RADIUS * 1.05f, 0.34f);
        VFX_ComposeNeedleBurst((Vector3){ tg.x, tg.y + 0.12f, tg.z }, (Vector3){ 0.0f, 1.0f, 0.0f },
                               TVKP_CAGE_RADIUS * 0.95f, 0.30f, VFX_NEEDLE_FROST_CRYSTAL);
        /* Swirling 1200-grain Frost-Shard Vortex spinning inside the closing sword wheel */
        Tvkp_SpawnSnowBlizzard(tg, (Vector3){ tg.x, tg.y + 1.85f, tg.z },
                               1200, 2.35f, 6.2f, 9.2f, 2.20f);
        Wind_SpawnRadialBlast(tg, TVKP_CAGE_RADIUS, 8.5f, 0.26f);

        if (!c->freeCast) {
            float baseDmg = s_defs[move] ? s_defs[move]->baseDamage : 24.5f;
            int ids[24];
            int cnt = Entity_GetNearbyTargets(tg, TVKP_CAGE_RADIUS, ids, 24);
            for (int i = 0; i < cnt; i++) {
                if (!Entity_CanDamageTarget(c->ownerAgentId, ids[i])) continue;
                Entity_ApplyDamageFrom(ids[i], c->ownerAgentId, baseDmg * c->pveScale, 1.0f, (Vector3){ 0 });
                Entity_ApplyFreeze(ids[i], 0.85f);
                Entity_ApplyRoot(ids[i], 1.20f);
                VoHoc_ApplyFrostMark(c->ownerAgentId, ids[i], 1);
            }
        }
        c->subStep = 0;
        PlayImpactSound(EFFECT_PRESET_ICE_SHATTER);
        break;
    }
    case TVKP_THIEN_SUONG: {
        /* Dive-Cleave down alongside the colossal Sovereign Crystal Greatsword */
        Vector3 center = c->targetPos;
        VFX_IceSwordArray_TriggerPlunge(c->vfxHandleA, center);
        c->subStep = 0;
        PlayCastSound(EFFECT_PRESET_ICE_SHATTER);
        break;
    }
    case TVKP_TUYET_KINH: {
        /* 3 Floating Orbiting Ice-Mirror Guard Blades (replaces invisible shield bubble!) */
        if (!c->freeCast) {
            Entity_Cleanse(c->ownerAgentId);
            Entity_AddShield(c->ownerAgentId, 22.0f * c->pveScale, TVKP_WARD_DURATION);
            Entity_AddModifier(c->ownerAgentId, 1.25f, 3.0f);
        }
        c->deflectsRemaining = 2;

        VFX_IceSwordArrayConfig gcfg = VFX_IceSwordArray_DefaultConfig();
        gcfg.mode           = VFX_ICE_SWORD_ORBIT_GUARD;
        gcfg.swordCount     = 3;
        gcfg.swordScale     = 0.72f;
        gcfg.canopyRadius   = 1.25f;
        gcfg.emergeDuration = 0.16f;
        gcfg.holdEmbedSecs  = TVKP_WARD_DURATION;
        c->vfxHandleA = VFX_IceSwordArray_Spawn(anchor, anchor, &gcfg);

        VFX_QiStrandsConfig qc = VFX_QiStrands_DefaultConfig();
        qc.variant     = VFX_QI_STRANDS_GLACIAL_WIND;
        qc.radius      = 1.38f;
        qc.strandCount = 3;
        qc.ribbonWidth = 0.18f;
        qc.swirlSpeed  = 2.60f;
        c->vfxHandleB = VFX_QiStrands_SpawnEx(Tvkp_GroundPos(anchor.x, anchor.z), &qc, TVKP_WARD_DURATION);
        Tvkp_SpawnSnowBlizzard(Tvkp_GroundPos(anchor.x, anchor.z),
                               (Vector3){ anchor.x, anchor.y + 1.45f, anchor.z },
                               420, 1.15f, 2.8f, 8.2f, 2.10f);
        VFX_ComposeCleanseBurst(anchor, VC_MAT_ICE, 1.45f);
        break;
    }
    case TVKP_TINH_TAM: {
        /* Sword-Planted Snowfall Courtyard: 1 tall Sovereign Crystal Jian + Tru Tiên Calligraphy Mandala */
        Vector3 plantPos = Tvkp_GroundPos(anchor.x + dir.x * 1.15f, anchor.z + dir.z * 1.15f);
        c->targetPos = plantPos;

        VFX_IceSwordArrayConfig pcfg = VFX_IceSwordArray_DefaultConfig();
        pcfg.mode           = VFX_ICE_SWORD_SOLO_PLANT;
        pcfg.swordCount     = 1;
        pcfg.swordScale     = 1.12f;
        pcfg.canopyRadius   = TVKP_ZONE_RADIUS;
        pcfg.emergeDuration = 0.20f;
        pcfg.holdEmbedSecs  = TVKP_ZONE_DURATION;
        c->vfxHandleA = VFX_IceSwordArray_Spawn(anchor, plantPos, &pcfg);

        VFX_InkSpreadConfig ic = VFX_InkSpread_DefaultConfig();
        ic.variant  = VFX_INK_GLACIAL_FROST;
        ic.radius   = TVKP_ZONE_RADIUS;
        ic.emission = 1.05f;
        ic.density  = 0.80f;
        c->vfxHandleB = VFX_InkSpread_SpawnEx(plantPos, &ic, TVKP_ZONE_DURATION);

        VFX_QiStrandsConfig qc = VFX_QiStrands_DefaultConfig();
        qc.variant     = VFX_QI_STRANDS_GLACIAL_WIND;
        qc.radius      = TVKP_ZONE_RADIUS * 0.85f;
        qc.strandCount = 3;
        qc.ribbonWidth = 0.14f;
        qc.swirlSpeed  = 0.95f;
        c->vfxHandleC  = VFX_QiStrands_SpawnEx(plantPos, &qc, TVKP_ZONE_DURATION);

        MotionRecipeColdDowndraftDesc cd = MotionRecipe_ColdDowndraftDefault();
        cd.origin           = plantPos;
        cd.radiusM          = TVKP_ZONE_RADIUS;
        cd.heightM          = 0.85f;
        cd.durationSec      = TVKP_ZONE_DURATION;
        cd.spawnFogVolume   = false; /* C11: keep torso layer crystal-clear */
        cd.frostGround      = false;
        c->motionRecipe     = MotionRecipe_ColdDowndraft(&cd);
        c->pulseIndex       = 0;
        break;
    }
    default:
        break;
    }
}

/* ── Update (Windup, Active & Recovery) ──────────────────────────────────── */

void Tvkp_Update(TvkpMove move, float dt)
{
    if (move < 0 || move >= TVKP_MOVE_COUNT) return;

    for (int i = 0; i < MAX_AGENTS; i++) {
        TvkpCast *c = &s_casts[move][i];
        if (!c->active) continue;

        c->elapsed    += dt;
        c->phaseTimer += dt;

        const Agent *owner = Entity_GetAgent(c->ownerAgentId);
        if (!owner) {
            Tvkp_CleanupVfx(move, c);
            c->active = false;
            c->phase  = TVKP_PHASE_INACTIVE;
            continue;
        }

        if (c->phase == TVKP_PHASE_WINDUP) {
            if (move == TVKP_HAN_MANG) {
                /* Backflip #1 smooth parabolic retreat */
                float t01 = Clamp(c->phaseTimer / fmaxf(c->windupSecs, 0.05f), 0.0f, 1.0f);
                Vector3 backDir = Vector3Scale(c->dir, -1.0f);
                Vector3 xz = Tvkp_ClampArenaXZ(c->startPos, Vector3Add(c->startPos, Vector3Scale(backDir, 2.05f * t01)));
                float   gY = VFX_GroundHeightFromMap(xz.x, xz.z, NULL);
                Tvkp_SetPose(c->ownerAgentId, (Vector3){ xz.x, gY + sinf(t01 * PI) * 0.85f, xz.z },
                             c->dir, -0.18f * sinf(t01 * PI));
            } else if (move == TVKP_THIEN_SUONG) {
                /* Vault skyward alongside the manifesting Sovereign Greatsword */
                float t01  = Clamp(c->phaseTimer / fmaxf(c->windupSecs, 0.05f), 0.0f, 1.0f);
                float ease = 1.0f - (1.0f - t01) * (1.0f - t01);
                Vector3 xz = Tvkp_ClampArenaXZ(c->startPos, Vector3Lerp(c->startPos, c->targetPos, 0.45f * ease));
                float   gY = VFX_GroundHeightFromMap(xz.x, xz.z, NULL);
                Tvkp_SetPose(c->ownerAgentId, (Vector3){ xz.x, gY + 2.05f * ease, xz.z },
                             c->dir, 0.14f * ease);
            }
            if (c->phaseTimer >= c->windupSecs) {
                Tvkp_EnterActive(move, c);
            }
            continue;
        }

        if (c->phase == TVKP_PHASE_ACTIVE) {
            switch (move) {
            case TVKP_SO_TUYET: {
                Vector3 right = { -c->dir.z, 0.0f, c->dir.x };
                if (c->subStep == 0 && c->phaseTimer >= 0.11f) {
                    /* Beat 2: Snap-step to RIGHT flank + mirror Ink-Glacier X-cross slash */
                    c->subStep = 1;
                    Skill_RequestAnim(c->ownerAgentId, "sword_slash_down_diag", 0.13f);
                    Vector3 rightFlank = Tvkp_ClampArenaXZ(c->startPos,
                                                           Vector3Add(Vector3Add(c->targetPos, Vector3Scale(c->dir, 0.40f)),
                                                                      Vector3Scale(right, 1.25f)));
                    rightFlank.y = VFX_GroundHeightFromMap(rightFlank.x, rightFlank.z, NULL);
                    Vector3 aim2 = Tvkp_FlatDir(rightFlank, c->targetPos);
                    Tvkp_SetPose(c->ownerAgentId, rightFlank, aim2, 0.12f);
                    Tvkp_SpawnAfterimage(rightFlank, atan2f(aim2.x, aim2.z), 195, 0.26f);

                    Vector3 slashOrigin = { rightFlank.x + aim2.x * 0.40f, rightFlank.y + 1.05f, rightFlank.z + aim2.z * 0.40f };
                    Tvkp_SpawnInkSlash(slashOrigin, aim2, 2.35f, 0.88f, -142.0f, -38.0f, 0.26f, VFX_SLASH_SHAPE_ARC);
                } else if (c->subStep == 1 && c->phaseTimer >= 0.22f) {
                    /* Beat 3: Vault front-center + piercing 4.2m Ink-Glacier SEVER_LINE through the X! */
                    c->subStep = 2;
                    Skill_RequestAnim(c->ownerAgentId, "sword_thrust_stab", 0.20f);
                    Vector3 frontPos = Tvkp_ClampArenaXZ(c->startPos,
                                                         Vector3Subtract(c->targetPos, Vector3Scale(c->dir, 1.35f)));
                    frontPos.y = VFX_GroundHeightFromMap(frontPos.x, frontPos.z, NULL);
                    Vector3 aim3 = Tvkp_FlatDir(frontPos, c->targetPos);
                    Tvkp_SetPose(c->ownerAgentId, frontPos, aim3, 0.08f);
                    Skill_ClearAgentPoseOverride(c->ownerAgentId);

                    Vector3 lineA = { frontPos.x + aim3.x * 0.35f, frontPos.y + 1.02f, frontPos.z + aim3.z * 0.35f };
                    Vector3 lineB = { c->targetPos.x + aim3.x * 2.10f, c->targetPos.y + 1.02f, c->targetPos.z + aim3.z * 2.10f };
                    Tvkp_SpawnSeverLine(lineA, lineB, 1.05f, 0.32f);

                    Vector3 tip = { c->targetPos.x, c->targetPos.y + 1.00f, c->targetPos.z };
                    VFX_ComposeNeedleBurst(tip, aim3, 1.35f, 0.26f, VFX_NEEDLE_FROST_CRYSTAL);
                    Tvkp_SpawnSnowBlizzard(lineA, lineB, 520, 0.65f, 10.5f, 3.6f, 1.15f);
                    VFX_SpawnShockRing(Tvkp_GroundPos(c->targetPos.x, c->targetPos.z),
                                       (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_ICE, 1.55f, 0.24f);

                    int ids[12];
                    int cnt = Entity_GetNearbyTargets(c->targetPos, 1.65f, ids, 12);
                    float dmg = s_defs[move] ? s_defs[move]->baseDamage : 20.5f;
                    for (int k = 0; k < cnt; k++) {
                        if (!Entity_CanDamageTarget(c->ownerAgentId, ids[k])) continue;
                        Tvkp_ApplyDamageSlowMark(c->ownerAgentId, ids[k], dmg * c->pveScale,
                                                 0.30f, 2.0f, 1, (Vector3){ 0 }, c->freeCast);
                        VFX_CrystalShatter_Spawn(tip, aim3, 3.8f, 8, 0.11f, VFX_CRYSTAL_STYLE_ICE);
                        break;
                    }
                    PlayImpactSound(EFFECT_PRESET_ICE_SHATTER);
                }
                break;
            }
            case TVKP_HAN_MANG: {
                Vector3 backDir = Vector3Scale(c->dir, -1.0f);

                /* Stage 0 (0.00s..0.26s): Continuous Backflip #2 further back */
                if (c->phaseTimer < 0.26f) {
                    float t01 = Clamp(c->phaseTimer / 0.26f, 0.0f, 1.0f);
                    Vector3 xz = Tvkp_ClampArenaXZ(c->startPos, Vector3Add(c->startPos, Vector3Scale(backDir, 2.05f + 2.15f * t01)));
                    float   gY = VFX_GroundHeightFromMap(xz.x, xz.z, NULL);
                    Tvkp_SetPose(c->ownerAgentId, (Vector3){ xz.x, gY + sinf(t01 * PI) * 1.05f, xz.z },
                                 c->dir, -0.22f * sinf(t01 * PI));
                }
                /* Stage 1 (0.26s..0.44s): High Sky-Vault to 2.30m mid-air */
                else if (c->phaseTimer < 0.44f) {
                    if (c->subStep == 0) {
                        c->subStep = 1;
                        Skill_RequestAnim(c->ownerAgentId, "jump", 0.24f);
                        Vector3 gp = Tvkp_GroundPos(owner->position.x, owner->position.z);
                        VFX_SpawnShockRing(gp, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_ICE, 1.55f, 0.28f);
                        VFX_QiStrandsConfig qc = VFX_QiStrands_DefaultConfig();
                        qc.variant     = VFX_QI_STRANDS_GLACIAL_WIND;
                        qc.radius      = 1.35f;
                        qc.strandCount = 4;
                        qc.ribbonWidth = 0.20f;
                        qc.swirlSpeed  = 2.10f;
                        c->vfxHandleB  = VFX_QiStrands_SpawnEx(gp, &qc, 0.72f);
                        Tvkp_SpawnSnowBlizzard(gp, (Vector3){ gp.x, gp.y + 2.2f, gp.z },
                                               480, 1.05f, 6.2f, 7.0f, 1.35f);
                        Tvkp_SpawnAfterimage(owner->position, owner->facingYaw, 195, 0.34f);
                        PlayCastSound(EFFECT_PRESET_ICE_SHATTER);
                    }
                    float t01  = Clamp((c->phaseTimer - 0.26f) / 0.18f, 0.0f, 1.0f);
                    float ease = 1.0f - (1.0f - t01) * (1.0f - t01);
                    Vector3 xz = Tvkp_ClampArenaXZ(c->startPos, Vector3Add(c->startPos, Vector3Scale(backDir, 4.20f + 0.55f * ease)));
                    float   gY = VFX_GroundHeightFromMap(xz.x, xz.z, NULL);
                    c->aerialAnchor = (Vector3){ xz.x, gY, xz.z };
                    Tvkp_SetPose(c->ownerAgentId, (Vector3){ xz.x, gY + TVKP_HAN_MANG_HOVER_H * ease, xz.z },
                                 c->dir, 0.10f * ease);
                }

                /* Stage 2 (0.44s..1.06s): Mid-air suspension + 5 Ink-Glacier Frost-Qi Slashes */
                if (c->phaseTimer >= 0.44f && c->phaseTimer < 1.06f) {
                    if (!c->aerialHoverActive) {
                        Vector3 xz = Tvkp_ClampArenaXZ(c->startPos, Vector3Add(c->startPos, Vector3Scale(backDir, 4.75f)));
                        c->aerialAnchor      = Tvkp_GroundPos(xz.x, xz.z);
                        c->aerialHoverActive = true;
                    }
                    float hoverY = c->aerialAnchor.y + TVKP_HAN_MANG_HOVER_H
                                 + 0.12f * sinf((c->phaseTimer - 0.44f) * 5.2f);
                    Vector3 aimDirNow = Tvkp_FlatDir(c->aerialAnchor, c->targetPos);
                    Tvkp_SetPose(c->ownerAgentId,
                                 (Vector3){ c->aerialAnchor.x, hoverY, c->aerialAnchor.z },
                                 aimDirNow, 0.18f);

                    static const char *const kSlashClips[TVKP_HAN_MANG_WAVES] = {
                        "sword_slash_outward",
                        "sword_slash_inward",
                        "sword_slash_rising_diag",
                        "sword_slash_down_diag",
                        "sword_slash_horizontal_wide"
                    };
                    static const float kSlashTilts[TVKP_HAN_MANG_WAVES]   = { -34.0f,  34.0f, -48.0f,  48.0f,   0.0f };
                    static const float kSlashArcs[TVKP_HAN_MANG_WAVES]    = { 128.0f,-128.0f, 136.0f,-136.0f, 156.0f };
                    static const float kSlashWeights[TVKP_HAN_MANG_WAVES] = {   0.18f,  0.18f,  0.18f,  0.18f,  0.28f };
                    static const float kSlashLatOff[TVKP_HAN_MANG_WAVES]  = {  -0.44f,  0.44f, -0.24f,  0.24f,  0.00f };

                    while (c->wavesSpawned < TVKP_HAN_MANG_WAVES &&
                           c->phaseTimer >= 0.46f + (float)c->wavesSpawned * 0.095f) {
                        int k = c->wavesSpawned++;
                        bool isFinisher = (k == TVKP_HAN_MANG_WAVES - 1);
                        Skill_RequestAnim(c->ownerAgentId, kSlashClips[k], isFinisher ? 0.20f : 0.13f);

                        Vector3 aimDir = Tvkp_FlatDir(c->aerialAnchor, c->targetPos);
                        Vector3 right  = { -aimDir.z, 0.0f, aimDir.x };
                        Vector3 launchOrigin = {
                            c->aerialAnchor.x + aimDir.x * 0.72f + right.x * (kSlashLatOff[k] * 0.45f),
                            hoverY + 1.05f,
                            c->aerialAnchor.z + aimDir.z * 0.72f + right.z * (kSlashLatOff[k] * 0.45f)
                        };
                        Vector3 tgGround = Tvkp_GroundPos(c->targetPos.x + right.x * kSlashLatOff[k],
                                                          c->targetPos.z + right.z * kSlashLatOff[k]);
                        Vector3 aimPoint = { tgGround.x, tgGround.y + 0.78f, tgGround.z };
                        Vector3 delta    = Vector3Subtract(aimPoint, launchOrigin);
                        float   distToT  = Vector3Length(delta);
                        Vector3 flight3D = (distToT > 0.1f) ? Vector3Scale(delta, 1.0f / distToT) : aimDir;
                        float   maxFlight = Clamp(distToT + 2.4f, 5.5f, TVKP_WAVE_MAX_DIST);

                        /* High-contrast Ink-Glacier mid-air sword arc around hero */
                        Tvkp_SpawnInkSlash(
                            (Vector3){ c->aerialAnchor.x + aimDir.x * 0.35f, hoverY + 1.02f, c->aerialAnchor.z + aimDir.z * 0.35f },
                            aimDir, isFinisher ? 2.40f : 1.95f, isFinisher ? 0.92f : 0.72f,
                            kSlashArcs[k], kSlashTilts[k], isFinisher ? 0.26f : 0.19f, VFX_SLASH_SHAPE_ARC);

                        /* Flying 3D downward-angled Ink-Glacier Frost-Qi Crescent Wave */
                        VFX_SlashConfig sc = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_GLACIAL_INK);
                        sc.shape    = VFX_SLASH_SHAPE_CRESCENT_WAVE;
                        sc.origin   = launchOrigin;
                        sc.dir      = flight3D;
                        sc.radius   = isFinisher ? 2.15f : 1.62f;
                        sc.width    = isFinisher ? 0.86f : 0.66f;
                        sc.arcDeg   = isFinisher ? 156.0f : 132.0f;
                        sc.tiltDeg  = kSlashTilts[k];
                        sc.range    = maxFlight;
                        sc.duration = maxFlight / TVKP_WAVE_SPEED;

                        TvkpWave *w = &c->waves[k];
                        w->active    = true;
                        w->pos       = launchOrigin;
                        w->dir       = flight3D;
                        w->dist      = 0.0f;
                        w->maxDist   = maxFlight;
                        w->dmgWeight = kSlashWeights[k];
                        w->vfxHandle = VFX_Slash_Spawn(&sc);

                        if (isFinisher) {
                            VFX_InkSpreadConfig ic = VFX_InkSpread_DefaultConfig();
                            ic.variant = VFX_INK_GLACIAL_FROST;
                            ic.radius  = 2.10f;
                            ic.density = 0.85f;
                            VFX_InkSpread_SpawnEx(tgGround, &ic, 0.85f);
                            /* High-velocity snow & ice-shard blizzard jet riding the 5th finisher slash */
                            Tvkp_SpawnSnowBlizzard(launchOrigin, aimPoint, 960, 0.95f, 13.5f, 6.5f, 1.80f);
                        }
                        PlayCastSound(EFFECT_PRESET_ICE_SHATTER);
                    }
                } else if (c->phaseTimer >= 1.06f && c->aerialHoverActive) {
                    /* Stage 3 (1.06s..1.32s): Graceful descent & landing */
                    if (c->subStep < 2) {
                        c->subStep = 2;
                        Skill_RequestAnim(c->ownerAgentId, "jumping_down", 0.26f);
                    }
                    float tDesc = Clamp((c->phaseTimer - 1.06f) / 0.26f, 0.0f, 1.0f);
                    float curY  = c->aerialAnchor.y + TVKP_HAN_MANG_HOVER_H * (1.0f - tDesc * tDesc);
                    Tvkp_SetPose(c->ownerAgentId,
                                 (Vector3){ c->aerialAnchor.x, curY, c->aerialAnchor.z },
                                 Tvkp_FlatDir(c->aerialAnchor, c->targetPos), 0.0f);
                    if (tDesc >= 1.0f && c->subStep < 3) {
                        c->subStep = 3;
                        Skill_ClearAgentPoseOverride(c->ownerAgentId);
                        VFX_SpawnShockRing(c->aerialAnchor, (Vector3){ 0.0f, 1.0f, 0.0f },
                                           VC_MAT_ICE, 1.35f, 0.24f);
                    }
                }

                /* Simulate all 5 flying 3D Ink-Glacier Crescent Waves & poll clash events */
                float baseDmg = s_defs[move] ? s_defs[move]->baseDamage : 21.5f;
                const ClashEvent *events = NULL;
                int evCount = Combat_PeekEvents(&events);

                for (int k = 0; k < TVKP_HAN_MANG_WAVES; k++) {
                    TvkpWave *w = &c->waves[k];
                    if (!w->active) continue;

                    float step = TVKP_WAVE_SPEED * dt;
                    w->pos  = Vector3Add(w->pos, Vector3Scale(w->dir, step));
                    w->dist += step;

                    int instId = s_skillIds[TVKP_HAN_MANG] * 1000 + c->slot * 8 + k;
                    if (!c->freeCast) {
                        Combat_SubmitProjectile(c->ownerAgentId, ELEM_WATER,
                                                w->pos, TVKP_WAVE_RADIUS,
                                                baseDmg * w->dmgWeight * c->pveScale, 0.85f, instId);
                    }

                    bool destroyed = false;
                    for (int e = 0; e < evCount; e++) {
                        if (events[e].skillInstanceId != instId) continue;
                        if (events[e].outcome == CLASH_HIT_AGENT) {
                            int hitId = events[e].otherAgentId;
                            if (hitId >= 0 && !c->freeCast) {
                                Entity_AddModifier(hitId, 0.70f, 1.6f);
                                uint32_t bit = (hitId < 32) ? (1u << (unsigned)hitId) : 0u;
                                if ((c->markedMask & bit) == 0u) {
                                    c->markedMask |= bit;
                                    VoHoc_ApplyFrostMark(c->ownerAgentId, hitId, 1);
                                }
                            }
                            VFX_CrystalShatter_Spawn(events[e].clashPoint, w->dir, 4.0f,
                                                     (k == TVKP_HAN_MANG_WAVES - 1) ? 10 : 5,
                                                     0.11f, VFX_CRYSTAL_STYLE_ICE);
                            VFX_ComposeNeedleBurst(events[e].clashPoint, w->dir,
                                                   (k == TVKP_HAN_MANG_WAVES - 1) ? 1.45f : 0.90f,
                                                   0.22f, VFX_NEEDLE_FROST_CRYSTAL);
                            PlayImpactSound(EFFECT_PRESET_ICE_SHATTER);
                            destroyed = true;
                            break;
                        } else if (events[e].outcome == CLASH_B_WINS || events[e].outcome == CLASH_MUTUAL_DESTROY) {
                            VFX_ComposeClashBurst(events[e].clashPoint, ELEM_WATER, events[e].otherElem, events[e].outcome);
                            VFX_CrystalShatter_Spawn(events[e].clashPoint, w->dir, 3.4f, 6, 0.11f, VFX_CRYSTAL_STYLE_ICE);
                            destroyed = true;
                            break;
                        }
                    }

                    float gY = VFX_GroundHeightFromMap(w->pos.x, w->pos.z, NULL);
                    if (!destroyed && (w->pos.y <= gY + 0.25f || w->dist >= w->maxDist)) {
                        Vector3 impPt = { w->pos.x, gY + 0.08f, w->pos.z };
                        VFX_CrystalShatter_Spawn(impPt, (Vector3){ 0.0f, 1.0f, 0.0f }, 3.4f,
                                                 (k == TVKP_HAN_MANG_WAVES - 1) ? 10 : 4,
                                                 0.10f, VFX_CRYSTAL_STYLE_ICE);
                        if (k == TVKP_HAN_MANG_WAVES - 1) {
                            VFX_ComposeNeedleBurst(impPt, (Vector3){ 0.0f, 1.0f, 0.0f },
                                                   1.45f, 0.24f, VFX_NEEDLE_FROST_CRYSTAL);
                        }
                        destroyed = true;
                    }

                    if (destroyed) {
                        if (w->vfxHandle > 0) { VFX_Slash_Kill(w->vfxHandle); w->vfxHandle = 0; }
                        w->active = false;
                    }
                }
                break;
            }
            case TVKP_TAP_TUYET: {
                if (c->phaseTimer < TVKP_DASH_ACTIVE_SECS) {
                    /* Smooth 5.6m black-ice skate glide PAST target */
                    float t01  = Clamp(c->phaseTimer / TVKP_DASH_ACTIVE_SECS, 0.0f, 1.0f);
                    float ease = 1.0f - (1.0f - t01) * (1.0f - t01);
                    Vector3 xz = Tvkp_ClampArenaXZ(c->startPos, Vector3Add(c->startPos, Vector3Scale(c->dir, TVKP_DASH_DIST * ease)));
                    float   gY = VFX_GroundHeightFromMap(xz.x, xz.z, NULL);
                    Tvkp_SetPose(c->ownerAgentId, (Vector3){ xz.x, gY, xz.z }, c->dir, 0.16f);

                    c->ghostAccum += dt;
                    if (c->ghostAccum >= 0.045f) {
                        c->ghostAccum = 0.0f;
                        Tvkp_SpawnAfterimage((Vector3){ xz.x, gY, xz.z }, atan2f(c->dir.x, c->dir.z), 175, 0.28f);
                    }
                } else if (c->subStep == 0) {
                    /* Brake + 270° Ink-Glacier Spin Sweep + Ice-Lightning Qi Thread back to Frozen Clone */
                    c->subStep = 1;
                    Skill_ClearAgentPoseOverride(c->ownerAgentId);
                    Skill_RequestAnim(c->ownerAgentId, "sword_heavy_spin_sweep", 0.24f);

                    Vector3 center = owner->position;
                    Tvkp_SpawnInkSlash((Vector3){ center.x, center.y + 0.98f, center.z },
                                       c->dir, TVKP_DASH_HIT_RADIUS, 0.82f, 270.0f, 8.0f, 0.28f,
                                       VFX_SLASH_SHAPE_WHIRLWIND);

                    /* Glacial lightning tether snapping from sword tip BACK to Frozen Humanoid Clone */
                    VFX_LightningArcConfig lcfg = VFX_LightningArc_DefaultConfig();
                    lcfg.material           = VC_MAT_ICE;
                    lcfg.width              = 0.09f;
                    lcfg.travelDuration     = 0.08f;
                    lcfg.postImpactDuration = 0.18f;
                    lcfg.jaggedness         = 0.45f;
                    lcfg.branchCount        = 1;
                    Vector3 bladePt = { center.x, center.y + 1.05f, center.z };
                    Vector3 clonePt = { c->startPos.x, c->startPos.y + 1.10f, c->startPos.z };
                    c->vfxHandleB = VFX_LightningArc_Spawn(bladePt, clonePt, &lcfg);

                    int ids[16];
                    int cnt = Entity_GetNearbyTargets(center, TVKP_DASH_HIT_RADIUS, ids, 16);
                    float dmg = s_defs[move] ? s_defs[move]->baseDamage : 23.0f;
                    for (int k = 0; k < cnt; k++) {
                        if (!Entity_CanDamageTarget(c->ownerAgentId, ids[k])) continue;
                        Tvkp_ApplyDamageSlowMark(c->ownerAgentId, ids[k], dmg * c->pveScale,
                                                 0.35f, 1.8f, 1, (Vector3){ 0 }, c->freeCast);
                        if (!c->freeCast) Entity_ApplyRoot(ids[k], 0.85f);
                    }
                    PlayImpactSound(EFFECT_PRESET_ICE_SHATTER);
                } else if (c->subStep == 1 && c->phaseTimer >= 0.38f) {
                    /* Remote Chấn Kiếm Detonation of Frozen Humanoid Clone! */
                    c->subStep = 2;
                    if (c->vfxHandleA > 0) {
                        VFX_FrostEcho_Detonate(c->vfxHandleA);
                        c->vfxHandleA = 0;
                    }
                }
                break;
            }
            case TVKP_BANG_LUAN: {
                if (c->subStep == 0 && c->phaseTimer >= 0.34f) {
                    c->subStep = 1;
                    if (c->vfxHandleA > 0) {
                        VFX_IceSwordArray_DetonateAll(c->vfxHandleA);
                        c->vfxHandleA = 0;
                    }
                }
                break;
            }
            case TVKP_THIEN_SUONG: {
                if (c->phaseTimer < 0.14f) {
                    /* Dramatic descending dive-cleave alongside Sovereign Crystal Greatsword */
                    float t01  = Clamp(c->phaseTimer / 0.14f, 0.0f, 1.0f);
                    float ease = t01 * t01;
                    Vector3 midAir = Vector3Lerp(c->startPos, c->targetPos, 0.45f);
                    Vector3 landPt = Tvkp_ClampArenaXZ(c->startPos,
                                                       Vector3Subtract(c->targetPos, Vector3Scale(c->dir, 1.15f)));
                    Vector3 xz = Vector3Lerp(midAir, landPt, ease);
                    float   gY = VFX_GroundHeightFromMap(xz.x, xz.z, NULL);
                    Tvkp_SetPose(c->ownerAgentId,
                                 (Vector3){ xz.x, gY + 2.05f * (1.0f - ease), xz.z },
                                 c->dir, 0.24f * (1.0f - ease));
                } else if (c->subStep == 0) {
                    /* Climax Impact: Dual 3.6m Ink-Glacier Cross-Cleaves + 6-Ray Ground Fissure Sever-Lines */
                    c->subStep = 1;
                    Skill_ClearAgentPoseOverride(c->ownerAgentId);
                    Vector3 center = c->targetPos;
                    Vector3 slashOrigin = { center.x - c->dir.x * 0.45f, center.y + 1.15f, center.z - c->dir.z * 0.45f };

                    Tvkp_SpawnInkSlash(slashOrigin, c->dir, 3.65f, 1.15f, 165.0f, -40.0f, 0.38f, VFX_SLASH_SHAPE_ARC);
                    Tvkp_SpawnInkSlash(slashOrigin, c->dir, 3.45f, 1.05f, -155.0f, 34.0f, 0.36f, VFX_SLASH_SHAPE_ARC);

                    for (int r = 0; r < 6; r++) {
                        float ang = ((float)r / 6.0f) * 2.0f * PI + 0.18f;
                        Vector3 rayEnd = {
                            center.x + cosf(ang) * (TVKP_DOMAIN_RADIUS * 1.18f),
                            center.y + 0.18f,
                            center.z + sinf(ang) * (TVKP_DOMAIN_RADIUS * 1.18f)
                        };
                        Tvkp_SpawnSeverLine((Vector3){ center.x, center.y + 0.18f, center.z }, rayEnd, 0.68f, 0.40f);
                    }
                    VFX_SpawnShockRing(center, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_ICE, TVKP_DOMAIN_RADIUS * 1.12f, 0.36f);
                    /* Colossal 1800-grain Glacial Blizzard Tempest erupting across the Sword Domain */
                    Tvkp_SpawnSnowBlizzard(center, (Vector3){ center.x, center.y + 2.6f, center.z },
                                           1800, 2.55f, 9.2f, 8.6f, 2.60f);

                    if (!c->freeCast) {
                        float baseDmg = s_defs[move] ? s_defs[move]->baseDamage : 26.5f;
                        int ids[24];
                        int cnt = Entity_GetNearbyTargets(center, TVKP_DOMAIN_RADIUS, ids, 24);
                        for (int k = 0; k < cnt; k++) {
                            if (!Entity_CanDamageTarget(c->ownerAgentId, ids[k])) continue;
                            float mult = 1.0f;
                            float bonus = VoHoc_OnThienSuongConsume(c->ownerAgentId, ids[k],
                                                                    s_skillIds[TVKP_THIEN_SUONG],
                                                                    s_skillIds[TVKP_SO_TUYET], &mult);
                            float totalDmg = (baseDmg * mult + bonus) * c->pveScale;
                            Vector3 kb = Vector3Scale(Tvkp_FlatDir(center, Entity_GetAgent(ids[k])->position), 3.0f);
                            Entity_ApplyDamageFrom(ids[k], c->ownerAgentId, totalDmg, 1.0f, kb);
                            Entity_ApplyFreeze(ids[k], 0.75f);
                        }
                    }
                    TimeFX_Hitstop(0.060f, 0.22f);
                    PlayImpactSound(EFFECT_PRESET_ICE_SHATTER);
                } else if (c->subStep == 1 && c->phaseTimer >= TVKP_DOMAIN_SHATTER_DELAY) {
                    /* Chấn Kiếm: Shatter all 8 towering Ice Swords simultaneously */
                    c->subStep = 2;
                    if (c->vfxHandleA > 0) {
                        VFX_IceSwordArray_DetonateAll(c->vfxHandleA);
                        c->vfxHandleA = 0;
                    }
                    PlayImpactSound(EFFECT_PRESET_ICE_SHATTER);
                }
                break;
            }
            case TVKP_TUYET_KINH: {
                /* Keep the 3 orbiting Ice-Mirror Guard blades locked around the moving hero */
                if (c->vfxHandleA > 0) {
                    VFX_IceSwordArray_SetAnchor(c->vfxHandleA, owner->position);
                }
                if (c->deflectsRemaining > 0) {
                    CombatDeflectInfo hits[4];
                    int deflected = Combat_DeflectProjectilesInRadiusEx(
                        owner->position, TVKP_WARD_RADIUS, c->ownerAgentId,
                        c->deflectsRemaining, hits, 4);
                    if (deflected > 0) {
                        c->deflectsRemaining -= deflected;
                        for (int h = 0; h < deflected && h < 4; h++) {
                            Vector3 fromPt = { owner->position.x, owner->position.y + 1.05f, owner->position.z };
                            Vector3 toPt   = { hits[h].pos.x, hits[h].pos.y + 0.15f, hits[h].pos.z };
                            Tvkp_SpawnSeverLine(fromPt, toPt, 0.85f, 0.26f);
                            VFX_ComposeClashBurst(hits[h].pos, ELEM_WATER, hits[h].elem, CLASH_B_WINS);
                            VFX_ComposeNeedleBurst(hits[h].pos, Tvkp_FlatDir(owner->position, hits[h].pos),
                                                   1.25f, 0.22f, VFX_NEEDLE_FROST_CRYSTAL);
                        }
                        PlayImpactSound(EFFECT_PRESET_ICE_SHATTER);
                    }
                }
                break;
            }
            case TVKP_TINH_TAM: {
                float pulseInterval = TVKP_ZONE_DURATION / (float)TVKP_ZONE_PULSES;
                if (c->pulseIndex < TVKP_ZONE_PULSES && c->elapsed >= c->windupSecs + (float)c->pulseIndex * pulseInterval) {
                    c->pulseIndex++;
                    /* Rich drifting snow powder & sparkling ice flakes dancing around the planted Jian */
                    Tvkp_SpawnSnowBlizzard(
                        (Vector3){ c->targetPos.x, c->targetPos.y + 0.18f, c->targetPos.z },
                        (Vector3){ c->targetPos.x, c->targetPos.y + 1.85f, c->targetPos.z },
                        480, TVKP_ZONE_RADIUS * 0.72f, 2.8f, 3.4f, 2.10f);

                    if (!c->freeCast) {
                        int ids[24];
                        int cnt = Entity_GetNearbyTargets(c->targetPos, TVKP_ZONE_RADIUS, ids, 24);
                        for (int k = 0; k < cnt; k++) {
                            const Agent *tgt = Entity_GetAgent(ids[k]);
                            if (!tgt) continue;
                            if (tgt->team == owner->team) {
                                Entity_Heal(ids[k], (16.0f / (float)TVKP_ZONE_PULSES) * c->pveScale);
                                Entity_RestoreMana(ids[k], 24.0f / (float)TVKP_ZONE_PULSES);
                                SkillManager_ReduceAgentCooldowns(ids[k], 1.8f / (float)TVKP_ZONE_PULSES);
                            } else if (Entity_CanDamageTarget(c->ownerAgentId, ids[k])) {
                                Entity_AddModifier(ids[k], 0.65f, 1.4f);
                            }
                        }
                    }
                }
                break;
            }
            default:
                break;
            }

            if (c->phase == TVKP_PHASE_ACTIVE && c->phaseTimer >= c->activeSecs) {
                c->phase      = TVKP_PHASE_RECOVERY;
                c->phaseTimer = 0.0f;
                if (move == TVKP_SO_TUYET || move == TVKP_HAN_MANG ||
                    move == TVKP_TAP_TUYET || move == TVKP_THIEN_SUONG) {
                    Skill_ClearAgentPoseOverride(c->ownerAgentId);
                }
            }
            continue;
        }

        if (c->phase == TVKP_PHASE_RECOVERY) {
            if (c->phaseTimer >= c->recoverySecs) {
                Tvkp_CleanupVfx(move, c);
                c->active = false;
                c->phase  = TVKP_PHASE_INACTIVE;
            }
        }
    }
}

/* ── Draw (All visuals owned by physical Ice Swords, Ink-Glacier Slashes & Snow Granulars) */

void Tvkp_Draw(TvkpMove move)
{
    (void)move;
}

/* ── Projectile Query API (Hàn Mang Tiệt Ảnh 5-Wave Barrage) ─────────────── */

bool Tvkp_IsProjectileCoiling(void)
{
    for (int i = 0; i < MAX_AGENTS; i++) {
        const TvkpCast *c = &s_casts[TVKP_HAN_MANG][i];
        if (c->active && (c->phase == TVKP_PHASE_WINDUP || (c->phase == TVKP_PHASE_ACTIVE && c->wavesSpawned == 0))) {
            return true;
        }
    }
    return false;
}

int Tvkp_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles)
{
    if (!outProjectiles || maxProjectiles <= 0) return 0;
    int n = 0;
    for (int i = 0; i < MAX_AGENTS && n < maxProjectiles; i++) {
        const TvkpCast *c = &s_casts[TVKP_HAN_MANG][i];
        if (!c->active || c->phase != TVKP_PHASE_ACTIVE) continue;
        for (int k = 0; k < TVKP_HAN_MANG_WAVES && n < maxProjectiles; k++) {
            if (!c->waves[k].active) continue;
            outProjectiles[n].position = c->waves[k].pos;
            outProjectiles[n].radius   = TVKP_WAVE_RADIUS;
            outProjectiles[n].active   = true;
            n++;
        }
    }
    return n;
}

void Tvkp_DeactivateProjectile(int index)
{
    if (index < 0) return;
    int n = 0;
    for (int i = 0; i < MAX_AGENTS; i++) {
        TvkpCast *c = &s_casts[TVKP_HAN_MANG][i];
        if (!c->active || c->phase != TVKP_PHASE_ACTIVE) continue;
        for (int k = 0; k < TVKP_HAN_MANG_WAVES; k++) {
            if (!c->waves[k].active) continue;
            if (n == index) {
                if (c->waves[k].vfxHandle > 0) {
                    VFX_Slash_Kill(c->waves[k].vfxHandle);
                    c->waves[k].vfxHandle = 0;
                }
                c->waves[k].active = false;
                return;
            }
            n++;
        }
    }
}
