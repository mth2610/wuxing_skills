#include "skills/metal/lang_phong_kiem_phap/lang_phong_kiem_phap.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "skills/skill_helper.h"
#include "character/character_model.h"
#include "entities/entities.h"
#include "combat/combat.h"
#include "core/afterimage.h"
#include "core/composition/visual_composer.h"
#include "core/time_fx.h"
#include "environment/wind/wind_system.h"
#include "audio/audio_system.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* ============================================================================
 * LĂNG PHONG KIẾM PHÁP (Metal / Kim — 5 Strikes + 2 Supports, Qinggong Sword)
 *
 * Art direction: "Vô Ảnh Kiếm Phong" (Air Mach Refraction + Razor Wind-Sheen).
 *   - Unified visual language: VFX_SLASH_PRESET_AIR_MACH across all blade arcs,
 *     needle thrusts, flying crescents, sever lines, and live weapon trails.
 *   - Strict Animation <-> Qinggong <-> VFX Harmony:
 *       Every move uses trimmed UAL2 combat sword animations played near 1.0-2.0x
 *       natural speed (never clamped mid-windup at 2.25x), releasing VFX and
 *       damage on the exact swing/thrust/plunge apex frame.
 * ============================================================================ */

#define LFKP_MAX_ACTIVE       12
#define LFKP_MAX_PROJECTILES  8
#define LFKP_MAX_HIT_TRACK    16

#define LFKP_PROBE_LUNGE      1.65f
#define LFKP_PROBE_STEP2      0.85f
#define LFKP_PROBE_RANGE      3.25f
#define LFKP_WAVE_SPEED       24.0f
#define LFKP_WAVE_MAX_DIST    14.5f
#define LFKP_WAVE_RADIUS      0.90f
#define LFKP_DASH_COIL_SECS   0.14f
#define LFKP_DASH_GLIDE_SECS  0.34f
#define LFKP_DASH_DIST        5.80f
#define LFKP_VAULT_FWD        2.40f
#define LFKP_VAULT_HEIGHT     1.65f
#define LFKP_VAULT_SECS       0.76f
#define LFKP_IAIDO_COIL_SECS  0.26f
#define LFKP_IAIDO_LEAP_SECS  0.36f
#define LFKP_IAIDO_LUNGE      3.40f
#define LFKP_IAIDO_HEIGHT     1.55f
#define LFKP_PARRY_SECS       2.20f
#define LFKP_PARRY_RADIUS     1.65f
#define LFKP_AURA_RADIUS      5.00f

typedef struct {
    bool     active;
    LfkpMove move;
    int      ownerId;
    int      team;
    int      skillIndex;
    float    elapsed;
    float    duration;
    int      stage;
    float    afterimageAccum;
    Vector3  origin;
    Vector3  dir;
    float    yaw;
    int      hitIds[LFKP_MAX_HIT_TRACK];
    int      hitCount;
    int      deflectLeft;
    int      vfxHandleA;
} LfkpCastInst;

typedef struct {
    bool    active;
    int     ownerId;
    int     team;
    int     skillIndex;
    int     slotId;
    Vector3 pos;
    Vector3 dir;
    float   traveled;
    int     hitIds[LFKP_MAX_HIT_TRACK];
    int     hitCount;
} LfkpWaveProj;

static LfkpCastInst s_casts[LFKP_MAX_ACTIVE];
static LfkpWaveProj s_waves[LFKP_MAX_PROJECTILES];
static int          s_skillIdx[LFKP_MOVE_COUNT] = { -1, -1, -1, -1, -1, -1, -1 };

static const char *kLfkpSkillNames[LFKP_MOVE_COUNT] = {
    "LFKP_TRUY_PHONG_THICH",
    "LFKP_TOAI_KHONG_KIEM_KHI",
    "LFKP_THAP_BO_SAT_NHAN",
    "LFKP_DIEP_ANH_LIEN_THICH",
    "LFKP_NHAT_KIEM_QUANG_HAN",
    "LFKP_TA_PHONG_PHAN_KIEM",
    "LFKP_NGU_PHONG_BO"
};

static inline float Lfkp_GroundY(float x, float z)
{
    return VFX_GroundHeightFromMap(x, z, NULL);
}

static inline Vector3 Lfkp_FlatDir(Vector3 from, Vector3 to)
{
    Vector3 d = { to.x - from.x, 0.0f, to.z - from.z };
    float lenSq = d.x * d.x + d.z * d.z;
    if (lenSq < 1e-6f) return (Vector3){ 0.0f, 0.0f, 1.0f };
    float inv = 1.0f / sqrtf(lenSq);
    return (Vector3){ d.x * inv, 0.0f, d.z * inv };
}

static inline bool Lfkp_WasHit(const int *ids, int count, int targetId)
{
    for (int i = 0; i < count; i++) {
        if (ids[i] == targetId) return true;
    }
    return false;
}

static inline void Lfkp_MarkHit(int *ids, int *count, int targetId)
{
    if (*count < LFKP_MAX_HIT_TRACK) {
        ids[(*count)++] = targetId;
    }
}

static void Lfkp_SetPose(int agentId, Vector3 pos, float yaw, bool overridePos)
{
    SkillAgentPoseOverride pose = { 0 };
    pose.active      = true;
    pose.overridePos = overridePos;
    pose.position    = pos;
    pose.yawRadians  = yaw;
    pose.pivotY      = 0.90f;
    Skill_SetAgentPoseOverride(agentId, &pose);
}

static void Lfkp_SpawnAfterimage(Vector3 pos, float yawRad, unsigned char alpha, float life)
{
    if (!CharacterModel_IsLoaded()) return;
    Matrix xf = MatrixMultiply(MatrixRotateY(yawRad), MatrixTranslate(pos.x, pos.y, pos.z));
    Color tint = ColorAlpha(ColorLerp(ELEMENT_COLOR_METAL, (Color){ 220, 238, 255, 255 }, 0.50f),
                            (float)alpha / 255.0f);
    Afterimage_Spawn(CharacterModel_GetModel(), xf, tint, life);
}

static void Lfkp_SpawnAirArc(Vector3 origin, Vector3 dir, float radius, float width,
                             float arcDeg, float tiltDeg, float duration, float airEdge)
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
    sc.airEdge     = airEdge;
    sc.duration    = duration;
    sc.scale       = 1.0f;
    VFX_Slash_Spawn(&sc);
}

static void Lfkp_SpawnQinggongSwirl(Vector3 groundPos, Vector3 dir, float radius, float height,
                                    float tiltDeg, float duration)
{
    Vector3 p = { groundPos.x, groundPos.y + height, groundPos.z };
    VFX_SlashConfig sc = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AIR_MACH);
    sc.shape       = VFX_SLASH_SHAPE_ARC;
    sc.origin      = p;
    sc.dir         = dir;
    sc.planeNormal = (Vector3){ 0.0f, 0.0f, 0.0f };
    sc.radius      = radius;
    sc.width       = 0.26f;
    sc.arcDeg      = 270.0f;
    sc.tiltDeg     = tiltDeg;
    sc.twist       = 0.14f;
    sc.airEdge     = 0.28f;
    sc.duration    = duration;
    sc.scale       = 1.0f;
    VFX_Slash_Spawn(&sc);
}

static void Lfkp_SpawnAirSever(Vector3 startPos, Vector3 endPos, float width, float duration)
{
    Vector3 d = Vector3Subtract(endPos, startPos);
    if (Vector3LengthSqr(d) < 0.01f) return;
    VFX_SlashConfig sc = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AIR_MACH);
    sc.shape    = VFX_SLASH_SHAPE_SEVER_LINE;
    sc.origin   = startPos;
    sc.endPos   = endPos;
    sc.dir      = Vector3Normalize(d);
    sc.width    = width;
    sc.airEdge  = 0.40f;
    sc.duration = duration;
    sc.scale    = 1.0f;
    VFX_Slash_Spawn(&sc);
}

static void Lfkp_SpawnSteelHitFlash(Vector3 hitPos, Vector3 dir, float scale)
{
    Vector3 flashPos = { hitPos.x, hitPos.y + 1.00f, hitPos.z };
    VFX_SteelGlint_Spawn(flashPos, dir, scale, 0.20f);
    Audio_PlaySFXAt(SFX_MELEE_HIT, flashPos);
}

static void Lfkp_CleanupCastVfx(LfkpCastInst *c)
{
    if (!c) return;
    if (c->move == LFKP_TA_PHONG && c->vfxHandleA > 0) {
        VFX_MetalParryGuard_Stop(c->vfxHandleA);
        c->vfxHandleA = 0;
    }
    if (c->move != LFKP_TA_PHONG) {
        Skill_ClearAgentPoseOverride(c->ownerId);
    }
}

static void Lfkp_ResolveSkillIndices(void)
{
    int total = GetRegisteredSkillCount();
    for (int i = 0; i < LFKP_MOVE_COUNT; i++) {
        if (s_skillIdx[i] >= 0) continue;
        for (int k = 0; k < total; k++) {
            const char *nm = GetRegisteredSkillName(k);
            if (nm && strcmp(nm, kLfkpSkillNames[i]) == 0) {
                s_skillIdx[i] = k;
                break;
            }
        }
    }
}

static int Lfkp_AllocCast(LfkpMove move, int agentId, Vector3 start, Vector3 target, float duration)
{
    int slot = -1;
    for (int i = 0; i < LFKP_MAX_ACTIVE; i++) {
        if (!s_casts[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        Lfkp_CleanupCastVfx(&s_casts[slot]);
    }

    const Agent *caster = Entity_GetAgent(agentId);
    Vector3 origin = caster ? caster->position : start;
    origin.y = Lfkp_GroundY(origin.x, origin.z);
    Vector3 dir = Lfkp_FlatDir(origin, target);

    LfkpCastInst *c = &s_casts[slot];
    memset(c, 0, sizeof(*c));
    c->active     = true;
    c->move       = move;
    c->ownerId    = agentId;
    c->team       = caster ? caster->team : 0;
    c->skillIndex = s_skillIdx[move];
    c->duration   = duration;
    c->origin     = origin;
    c->dir        = dir;
    c->yaw        = atan2f(dir.x, dir.z);
    return slot;
}

static void Lfkp_ApplySingleHit(LfkpCastInst *c, int targetId, float dmg, float bleedTotal,
                                float vulnDur, float silenceDur, float slowDur,
                                float kbDist, bool applyMark, bool consumeFinisher,
                                float glintScale)
{
    const Agent *tgt = Entity_GetAgent(targetId);
    if (!tgt || !tgt->active || tgt->health <= 0.0f) return;

    float mult = 1.0f;
    float bonusDmg = 0.0f;
    if (consumeFinisher) {
        bonusDmg = VoHoc_OnQuangHanConsume(c->ownerId, targetId, c->skillIndex, &mult);
    }

    Vector3 kb = (kbDist > 0.01f) ? Vector3Scale(c->dir, kbDist * 2.4f) : (Vector3){ 0 };
    Entity_ApplyDamageFrom(targetId, c->ownerId, dmg * mult + bonusDmg, 1.0f, kb);

    if (bleedTotal > 0.01f) {
        Entity_ApplyStatus(targetId, STATUS_BLEED, bleedTotal / 3.0f, 3.0f, c->ownerId);
    }
    if (vulnDur > 0.01f) {
        Entity_ApplyStatus(targetId, STATUS_VULNERABLE, 0.30f, vulnDur, c->ownerId);
    }
    if (silenceDur > 0.01f) {
        Entity_ApplySilence(targetId, silenceDur);
    }
    if (slowDur > 0.01f) {
        Entity_AddModifier(targetId, 0.65f, slowDur);
    }
    if (applyMark) {
        VoHoc_ApplySteelMark(c->ownerId, targetId, 1);
    }

    Lfkp_SpawnSteelHitFlash(tgt->position, c->dir, glintScale);
}

static void Lfkp_HitEnemiesInArc(LfkpCastInst *c, Vector3 center, float range, float minCos,
                                 float dmg, float bleedTotal, float vulnDur, float silenceDur,
                                 float slowDur, float kbDist, bool applyMark, bool consumeFinisher,
                                 int maxTargets, float glintScale)
{
    int ids[16];
    int n = Entity_GetNearbyTargets(center, range, ids, 16);
    int hitNow = 0;
    for (int i = 0; i < n && hitNow < maxTargets; i++) {
        int tid = ids[i];
        if (tid == c->ownerId || Lfkp_WasHit(c->hitIds, c->hitCount, tid)) continue;
        if (!Entity_CanDamageTarget(c->ownerId, tid)) continue;
        const Agent *tgt = Entity_GetAgent(tid);
        if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

        if (minCos > -0.99f) {
            Vector3 toT = Lfkp_FlatDir(center, tgt->position);
            float distSq = Vector3DistanceSqr(center, tgt->position);
            if (distSq > 0.45f * 0.45f && (toT.x * c->dir.x + toT.z * c->dir.z) < minCos) {
                continue;
            }
        }
        Lfkp_MarkHit(c->hitIds, &c->hitCount, tid);
        Lfkp_ApplySingleHit(c, tid, dmg, bleedTotal, vulnDur, silenceDur, slowDur,
                            kbDist, applyMark, consumeFinisher, glintScale);
        hitNow++;
    }
    if (hitNow > 0 && consumeFinisher) {
        TimeFX_Hitstop(0.045f, 0.08f);
    }
}

/* ============================================================================
 * Lifecycle
 * ============================================================================ */

void Lfkp_Init(LfkpMove move)
{
    (void)move;
    Lfkp_ResolveSkillIndices();
}

void Lfkp_Unload(LfkpMove move)
{
    for (int i = 0; i < LFKP_MAX_ACTIVE; i++) {
        if (s_casts[i].active && s_casts[i].move == move) {
            Lfkp_CleanupCastVfx(&s_casts[i]);
            s_casts[i].active = false;
        }
    }
    if (move == LFKP_TOAI_KHONG) {
        for (int i = 0; i < LFKP_MAX_PROJECTILES; i++) {
            s_waves[i].active = false;
        }
    }
}

void Lfkp_Cast(LfkpMove move, int agentId, Vector3 start, Vector3 target)
{
    Lfkp_ResolveSkillIndices();

    switch (move) {
        case LFKP_TRUY_PHONG: {
            /* Beat 1: ual2_sword_light_a (0.37s natural -> 0.32s, 1.15x) -> Beat 2: ual2_sword_heavy_b (0.50s -> 0.42s, 1.19x) */
            int slot = Lfkp_AllocCast(move, agentId, start, target, 0.74f);
            LfkpCastInst *c = &s_casts[slot];
            Skill_RequestAnim(agentId, "ual2_sword_light_a", 0.32f);
            Wind_SpawnGust(c->origin, c->dir, 2.2f, 6.5f, 0.24f);
            break;
        }

        case LFKP_TOAI_KHONG: {
            /* Crisp trimmed ual2_sword_regular_a (0.433s natural -> 0.46s, ~0.94x natural speed).
             * Sword draws back 0.00-0.21s, whips across front at 0.22s -> launches wave on exact apex! */
            int slot = Lfkp_AllocCast(move, agentId, start, target, 0.50f);
            LfkpCastInst *c = &s_casts[slot];
            Skill_RequestAnim(agentId, "ual2_sword_regular_a", 0.46f);
            Lfkp_SetPose(agentId, c->origin, c->yaw, false);
            break;
        }

        case LFKP_THAP_BO: {
            /* Full unbroken ual2_sword_dash (1.567s natural -> 0.70s at 2.24x):
             * 0.00-0.14s coil crouch -> 0.14-0.48s 5.8m Qinggong flash glide -> 0.48-0.70s slash stop! */
            int slot = Lfkp_AllocCast(move, agentId, start, target, 0.70f);
            LfkpCastInst *c = &s_casts[slot];
            Skill_RequestAnim(agentId, "ual2_sword_dash", 0.70f);
            Lfkp_SetPose(agentId, c->origin, c->yaw, true);
            break;
        }

        case LFKP_DIEP_ANH: {
            /* Silky 2-clip aerial choreography: ual2_sword_aerial_a (0.40s -> 0.34s)
             * flowing seamlessly into ual2_sword_aerial_b (0.57s -> 0.42s) — zero jerky restarts! */
            int slot = Lfkp_AllocCast(move, agentId, start, target, LFKP_VAULT_SECS);
            LfkpCastInst *c = &s_casts[slot];
            Skill_RequestAnim(agentId, "ual2_sword_aerial_a", 0.34f);
            Lfkp_SpawnAfterimage(c->origin, c->yaw, 130, 0.28f);
            Lfkp_SpawnQinggongSwirl(c->origin, c->dir, 1.10f, 0.14f, -10.0f, 0.28f);
            Wind_SpawnGust(c->origin, Vector3Normalize((Vector3){ c->dir.x, 1.2f, c->dir.z }), 2.4f, 6.5f, 0.28f);
            break;
        }

        case LFKP_QUANG_HAN: {
            /* Phase 1 (0.00-0.26s): ual1_sword_enter draw-poise + sharp hilt diamond glint
             * Phase 2 (0.26-0.84s): full ual2_sword_ground_pound (1.17s -> 0.58s, 2.01x) leap & plunge cleave! */
            int slot = Lfkp_AllocCast(move, agentId, start, target, 0.86f);
            LfkpCastInst *c = &s_casts[slot];
            Skill_RequestAnim(agentId, "ual1_sword_enter", 0.58f);
            Lfkp_SetPose(agentId, c->origin, c->yaw, true);
            Vector3 rgt = { -c->dir.z, 0.0f, c->dir.x };
            Vector3 hilt = Vector3Add(c->origin, Vector3Add(Vector3Scale(rgt, -0.20f), (Vector3){ 0.0f, 0.94f, 0.0f }));
            VFX_SteelGlint_Spawn(hilt, c->dir, 0.82f, LFKP_IAIDO_COIL_SECS + 0.04f);
            break;
        }

        case LFKP_TA_PHONG: {
            /* Authentic sword guard clip: ual2_sword_block (1.233s -> 0.68s, 1.81x) */
            int slot = Lfkp_AllocCast(move, agentId, start, target, LFKP_PARRY_SECS);
            LfkpCastInst *c = &s_casts[slot];
            c->deflectLeft = 2;
            Skill_RequestAnim(agentId, "ual2_sword_block", 0.68f);
            Entity_StartParry(agentId);
            Entity_AddShield(agentId, 16.0f, 3.0f);
            Entity_Cleanse(agentId);
            Entity_AddModifier(agentId, 1.34f, 5.0f);

            c->vfxHandleA = VFX_MetalParryGuard_Spawn(c->origin, 1.30f, LFKP_PARRY_SECS);
            VFX_MetalParryGuard_SetTransform(c->vfxHandleA, c->origin, c->dir);
            Audio_PlaySFXAt(SFX_MARTIAL_SWING, c->origin);
            break;
        }

        case LFKP_NGU_PHONG: {
            /* Feather-light Qinggong spin-hop: sword_aerial_spin_360 (1.35s -> 0.62s, 2.18x) */
            int slot = Lfkp_AllocCast(move, agentId, start, target, 0.62f);
            LfkpCastInst *c = &s_casts[slot];
            Skill_RequestAnim(agentId, "sword_aerial_spin_360", 0.62f);

            Entity_AddModifier(agentId, 1.36f, 5.0f);
            Entity_RestoreMana(agentId, 35.0f);
            SkillManager_ReduceAgentCooldowns(agentId, 2.1f);

            for (int i = 0; i < MAX_AGENTS; i++) {
                const Agent *ally = Entity_GetAgent(i);
                if (!ally || !ally->active || ally->health <= 0.0f || i == agentId) continue;
                if (ally->team != c->team) continue;
                if (Vector3DistanceSqr(ally->position, c->origin) <= LFKP_AURA_RADIUS * LFKP_AURA_RADIUS) {
                    Entity_AddModifier(i, 1.36f, 5.0f);
                    Entity_RestoreMana(i, 35.0f);
                    SkillManager_ReduceAgentCooldowns(i, 2.1f);
                }
            }

            Vector3 oppDir = { -c->dir.x, 0.0f, -c->dir.z };
            Lfkp_SpawnQinggongSwirl(c->origin, c->dir,   1.35f, 0.24f,  14.0f, 0.50f);
            Lfkp_SpawnQinggongSwirl(c->origin, oppDir,   1.90f, 0.56f, -14.0f, 0.56f);
            Wind_SpawnVortex(c->origin, (Vector3){ 0.0f, 1.0f, 0.0f }, 2.8f, 7.0f, 2.0f, 0.42f);
            Audio_PlaySFXAt(SFX_MARTIAL_SWING, c->origin);
            break;
        }

        default:
            break;
    }
}

static void Lfkp_SpawnWaveProjectile(const LfkpCastInst *c)
{
    int slot = -1;
    for (int i = 0; i < LFKP_MAX_PROJECTILES; i++) {
        if (!s_waves[i].active) { slot = i; break; }
    }
    if (slot < 0) return;

    Vector3 launchPos = {
        c->origin.x + c->dir.x * 0.85f,
        c->origin.y + 1.05f,
        c->origin.z + c->dir.z * 0.85f
    };

    LfkpWaveProj *w = &s_waves[slot];
    memset(w, 0, sizeof(*w));
    w->active     = true;
    w->ownerId    = c->ownerId;
    w->team       = c->team;
    w->skillIndex = c->skillIndex;
    w->slotId     = slot;
    w->pos        = launchPos;
    w->dir        = c->dir;

    VFX_SlashConfig sc = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AIR_MACH);
    sc.shape    = VFX_SLASH_SHAPE_CRESCENT_WAVE;
    sc.origin   = launchPos;
    sc.dir      = c->dir;
    sc.range    = LFKP_WAVE_MAX_DIST;
    sc.width    = 0.72f;
    sc.arcDeg   = 128.0f;
    sc.tiltDeg  = 10.0f;
    sc.airEdge  = 0.38f;
    sc.duration = LFKP_WAVE_MAX_DIST / LFKP_WAVE_SPEED;
    sc.scale    = 1.0f;
    VFX_Slash_Spawn(&sc);
    Wind_SpawnGust(launchPos, c->dir, 2.6f, 10.0f, 0.32f);
    Audio_PlaySFXAt(SFX_MARTIAL_SWING, launchPos);
}

static void Lfkp_UpdateCast(LfkpCastInst *c, float dt)
{
    c->elapsed += dt;

    switch (c->move) {
        case LFKP_TRUY_PHONG: {
            /* Beat 1 lunge (0.00-0.30s) + Beat 2 thrust step-in (0.32-0.54s) */
            float d1 = LFKP_PROBE_LUNGE * (1.0f - powf(1.0f - Clamp(c->elapsed / 0.28f, 0.0f, 1.0f), 2.0f));
            float t2 = Clamp((c->elapsed - 0.32f) / 0.22f, 0.0f, 1.0f);
            float d2 = LFKP_PROBE_STEP2 * (1.0f - powf(1.0f - t2, 2.0f));
            Vector3 p = Vector3Add(c->origin, Vector3Scale(c->dir, d1 + d2));
            p.y = Lfkp_GroundY(p.x, p.z);
            Lfkp_SetPose(c->ownerId, p, c->yaw, true);

            /* Beat 1 swing apex (0.16s / 0.32s of ual2_sword_light_a): pure WeaponTrail + hit */
            if (c->stage == 0 && c->elapsed >= 0.16f) {
                c->stage = 1;
                Audio_PlaySFXAt(SFX_MARTIAL_SWING, p);
                Lfkp_HitEnemiesInArc(c, p, LFKP_PROBE_RANGE, 0.45f,
                                     7.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 1, 0.85f);
            }
            /* Beat 2 start (0.32s): ual2_sword_heavy_b (0.50s natural -> 0.42s) */
            if (c->stage == 1 && c->elapsed >= 0.32f) {
                c->stage = 2;
                Skill_RequestAnim(c->ownerId, "ual2_sword_heavy_b", 0.42f);
            }
            /* Beat 2 apex (0.50s — 43% into ual2_sword_heavy_b): needle thrust fires on exact snap */
            if (c->stage == 2 && c->elapsed >= 0.50f) {
                c->stage = 3;
                c->hitCount = 0;
                Vector3 thrustPos = { p.x + c->dir.x * 0.28f, p.y + 1.08f, p.z + c->dir.z * 0.28f };
                VFX_Slash_SpawnThrust(VFX_SLASH_PRESET_AIR_MACH, thrustPos, c->dir,
                                      3.2f, 0.0f, 0.24f, 1.0f);
                Vector3 tipPos = Vector3Add(thrustPos, Vector3Scale(c->dir, 2.85f));
                VFX_SteelGlint_Spawn(tipPos, c->dir, 0.95f, 0.18f);
                Audio_PlaySFXAt(SFX_MARTIAL_SWING, thrustPos);
                Lfkp_HitEnemiesInArc(c, p, LFKP_PROBE_RANGE + 0.45f, 0.65f,
                                     10.5f, 4.0f, 1.50f, 0.0f, 0.0f, 0.0f, true, false, 1, 1.05f);
            }
            break;
        }

        case LFKP_TOAI_KHONG: {
            /* ual2_sword_regular_a (0.46s): blade whips across front right at 0.22s! */
            if (c->stage == 0 && c->elapsed >= 0.22f) {
                c->stage = 1;
                Lfkp_SpawnWaveProjectile(c);
            }
            break;
        }

        case LFKP_THAP_BO: {
            /* 0.00-0.12s: crouch coil. At 0.12s, the piercing Vô Ảnh sword-qi streak
             * shoots forward FIRST along the full 5.8m lane; then the swordsman
             * flashes through the cloven air (0.14-0.48s) with afterimages & blade trail. */
            if (c->stage == 0 && c->elapsed >= LFKP_DASH_COIL_SECS - 0.02f) {
                c->stage = 1;
                Vector3 s0 = { c->origin.x + c->dir.x * 0.25f, c->origin.y + 1.04f, c->origin.z + c->dir.z * 0.25f };
                Vector3 s1 = { c->origin.x + c->dir.x * (LFKP_DASH_DIST + 0.65f), c->origin.y + 1.04f,
                               c->origin.z + c->dir.z * (LFKP_DASH_DIST + 0.65f) };
                VFX_Slash_SpawnThrust(VFX_SLASH_PRESET_AIR_MACH, s0, c->dir,
                                      LFKP_DASH_DIST + 0.60f, 0.0f, 0.34f, 1.05f);
                Lfkp_SpawnAirSever(s0, s1, 0.32f, 0.38f);
                Lfkp_SpawnAfterimage(c->origin, c->yaw, 145, 0.30f);
                Lfkp_SpawnQinggongSwirl(c->origin, c->dir, 1.15f, 0.18f, 10.0f, 0.26f);
                Wind_SpawnGust(c->origin, c->dir, 2.8f, 12.0f, 0.30f);
                Audio_PlaySFXAt(SFX_MARTIAL_SWING, s0);
            }

            if (c->elapsed < LFKP_DASH_COIL_SECS) {
                Lfkp_SetPose(c->ownerId, c->origin, c->yaw, true);
            } else {
                float tDash = Clamp((c->elapsed - LFKP_DASH_COIL_SECS) / LFKP_DASH_GLIDE_SECS, 0.0f, 1.0f);
                float ease  = 1.0f - powf(1.0f - tDash, 2.2f);
                Vector3 p   = Vector3Add(c->origin, Vector3Scale(c->dir, LFKP_DASH_DIST * ease));
                p.y = Lfkp_GroundY(p.x, p.z);
                Lfkp_SetPose(c->ownerId, p, c->yaw, true);

                if (tDash < 0.90f) {
                    c->afterimageAccum += dt;
                    if (c->afterimageAccum >= 0.065f) {
                        c->afterimageAccum = 0.0f;
                        Lfkp_SpawnAfterimage(p, c->yaw, 115, 0.24f);
                    }
                }

                if (tDash <= 1.0f) {
                    Lfkp_HitEnemiesInArc(c, p, 1.85f, -1.0f,
                                         19.0f, 5.0f, 0.0f, 1.50f, 0.0f, 0.0f, true, false, 4, 1.10f);
                }

                /* Crisp blade-stop diamond glint on arrival */
                if (c->stage == 1 && tDash >= 0.88f) {
                    c->stage = 2;
                    Vector3 endGlint = { p.x + c->dir.x * 0.55f, p.y + 1.02f, p.z + c->dir.z * 0.55f };
                    VFX_SteelGlint_Spawn(endGlint, c->dir, 1.15f, 0.22f);
                }
            }
            break;
        }

        case LFKP_DIEP_ANH: {
            float t = Clamp(c->elapsed / LFKP_VAULT_SECS, 0.0f, 1.0f);
            float arcH = 4.0f * t * (1.0f - t) * LFKP_VAULT_HEIGHT;
            Vector3 p = Vector3Add(c->origin, Vector3Scale(c->dir, LFKP_VAULT_FWD * t));
            p.y = Lfkp_GroundY(p.x, p.z) + arcH;
            Lfkp_SetPose(c->ownerId, p, c->yaw, true);

            if (t > 0.12f && t < 0.86f) {
                c->afterimageAccum += dt;
                if (c->afterimageAccum >= 0.095f) {
                    c->afterimageAccum = 0.0f;
                    Lfkp_SpawnAfterimage(p, c->yaw, 100, 0.24f);
                }
            }

            /* 3 staggered mid-air needle thrusts synced to aerial_a (0.20s) & aerial_b (0.34s switch -> 0.42s, 0.56s) */
            if (c->stage == 0 && c->elapsed >= 0.20f) {
                c->stage = 1;
                float ang = -15.0f * DEG2RAD;
                Vector3 tDir = Vector3Normalize((Vector3){
                    c->dir.x * cosf(ang) - c->dir.z * sinf(ang), -0.26f,
                    c->dir.x * sinf(ang) + c->dir.z * cosf(ang)
                });
                Vector3 thrustPos = { p.x, p.y + 0.95f, p.z };
                VFX_Slash_SpawnThrust(VFX_SLASH_PRESET_AIR_MACH, thrustPos, tDir, 3.5f, 0.0f, 0.24f, 1.0f);
                VFX_SteelGlint_Spawn(Vector3Add(thrustPos, Vector3Scale(tDir, 2.95f)), tDir, 0.85f, 0.18f);
                Audio_PlaySFXAt(SFX_MARTIAL_SWING, thrustPos);
            } else if (c->stage == 1 && c->elapsed >= 0.34f) {
                c->stage = 2;
                Skill_RequestAnim(c->ownerId, "ual2_sword_aerial_b", 0.42f);
            } else if (c->stage == 2 && c->elapsed >= 0.44f) {
                c->stage = 3;
                Vector3 tDir = Vector3Normalize((Vector3){ c->dir.x, -0.26f, c->dir.z });
                Vector3 thrustPos = { p.x, p.y + 0.95f, p.z };
                VFX_Slash_SpawnThrust(VFX_SLASH_PRESET_AIR_MACH, thrustPos, tDir, 3.5f, 0.0f, 0.24f, 1.0f);
                VFX_SteelGlint_Spawn(Vector3Add(thrustPos, Vector3Scale(tDir, 2.95f)), tDir, 0.85f, 0.18f);
                Audio_PlaySFXAt(SFX_MARTIAL_SWING, thrustPos);
            } else if (c->stage == 3 && c->elapsed >= 0.56f) {
                c->stage = 4;
                float ang = 15.0f * DEG2RAD;
                Vector3 tDir = Vector3Normalize((Vector3){
                    c->dir.x * cosf(ang) - c->dir.z * sinf(ang), -0.26f,
                    c->dir.x * sinf(ang) + c->dir.z * cosf(ang)
                });
                Vector3 thrustPos = { p.x, p.y + 0.95f, p.z };
                VFX_Slash_SpawnThrust(VFX_SLASH_PRESET_AIR_MACH, thrustPos, tDir, 3.5f, 0.0f, 0.24f, 1.0f);
                VFX_SteelGlint_Spawn(Vector3Add(thrustPos, Vector3Scale(tDir, 2.95f)), tDir, 0.85f, 0.18f);
                Audio_PlaySFXAt(SFX_MARTIAL_SWING, thrustPos);
                Vector3 hitCenter = { p.x + c->dir.x * 1.4f, Lfkp_GroundY(p.x, p.z), p.z + c->dir.z * 1.4f };
                Lfkp_HitEnemiesInArc(c, hitCenter, 3.2f, 0.45f,
                                     16.5f, 0.0f, 2.15f, 0.0f, 2.0f, 0.0f, true, false, 6, 1.05f);
            }
            break;
        }

        case LFKP_QUANG_HAN: {
            if (c->elapsed < LFKP_IAIDO_COIL_SECS) {
                Lfkp_SetPose(c->ownerId, c->origin, c->yaw, true);
            } else {
                float leapT = Clamp((c->elapsed - LFKP_IAIDO_COIL_SECS) / LFKP_IAIDO_LEAP_SECS, 0.0f, 1.0f);
                float arcH  = 4.0f * leapT * (1.0f - leapT) * LFKP_IAIDO_HEIGHT;
                Vector3 p   = Vector3Add(c->origin, Vector3Scale(c->dir, LFKP_IAIDO_LUNGE * leapT));
                p.y = Lfkp_GroundY(p.x, p.z) + arcH;
                Lfkp_SetPose(c->ownerId, p, c->yaw, true);

                if (c->stage == 0) {
                    c->stage = 1;
                    Lfkp_SpawnAfterimage(c->origin, c->yaw, 150, 0.34f);
                    Lfkp_SpawnQinggongSwirl(c->origin, c->dir, 1.30f, 0.20f, 12.0f, 0.28f);
                    /* Full ual2_sword_ground_pound (1.167s natural -> 0.58s, 2.01x): rise -> plunge impact at 0.36s! */
                    Skill_RequestAnim(c->ownerId, "ual2_sword_ground_pound", 0.58f);
                    Wind_SpawnGust(c->origin, c->dir, 3.2f, 12.0f, 0.28f);
                }

                if (leapT > 0.10f && leapT < 0.85f) {
                    c->afterimageAccum += dt;
                    if (c->afterimageAccum >= 0.07f) {
                        c->afterimageAccum = 0.0f;
                        Lfkp_SpawnAfterimage(p, c->yaw, 120, 0.24f);
                    }
                }

                /* Climax landing cut synced exactly to ual2_sword_ground_pound impact (leapT >= 0.94 -> 0.60s) */
                if (c->stage == 1 && leapT >= 0.94f) {
                    c->stage = 2;
                    Vector3 landPos = { p.x, Lfkp_GroundY(p.x, p.z), p.z };
                    Vector3 cutPos  = { landPos.x, landPos.y + 1.05f, landPos.z };

                    Lfkp_SpawnAirArc(cutPos, c->dir, 3.05f, 0.78f, 195.0f, -12.0f, 0.34f, 0.38f);
                    Vector3 sv0 = Vector3Add(cutPos, Vector3Scale(c->dir, -0.55f));
                    Vector3 sv1 = Vector3Add(cutPos, Vector3Scale(c->dir,  4.00f));
                    Lfkp_SpawnAirSever(sv0, sv1, 0.44f, 0.34f);
                    VFX_SteelGlint_Spawn(Vector3Add(cutPos, Vector3Scale(c->dir, 2.00f)), c->dir, 1.45f, 0.26f);
                    Lfkp_SpawnQinggongSwirl(landPos, c->dir, 2.25f, 0.16f, -6.0f, 0.32f);
                    Audio_PlaySFXAt(SFX_MARTIAL_SWING, cutPos);

                    Lfkp_HitEnemiesInArc(c, landPos, 3.60f, -0.15f,
                                         20.5f, 4.5f, 0.0f, 1.65f, 0.0f, 3.0f, false, true, 8, 1.35f);
                }
            }
            break;
        }

        case LFKP_TA_PHONG: {
            const Agent *owner = Entity_GetAgent(c->ownerId);
            if (owner && owner->active && owner->health > 0.0f) {
                /* Trigger opening guard flash right as sword locks into ual2_sword_block (0.14s) */
                if (c->stage == 0 && c->elapsed >= 0.14f) {
                    c->stage = 1;
                    Vector3 guardPos = { owner->position.x, owner->position.y + 1.05f, owner->position.z };
                    Lfkp_SpawnAirArc(guardPos, c->dir, 1.20f, 0.32f, 200.0f, 16.0f, 0.26f, 0.34f);
                    VFX_SteelGlint_Spawn(Vector3Add(guardPos, Vector3Scale(c->dir, 0.45f)), c->dir, 0.78f, 0.18f);
                }
                if (c->vfxHandleA > 0) {
                    Vector3 fwd = { sinf(owner->facingYaw), 0.0f, cosf(owner->facingYaw) };
                    VFX_MetalParryGuard_SetTransform(c->vfxHandleA, owner->position, fwd);
                }
                if (c->deflectLeft > 0) {
                    CombatDeflectInfo hits[4];
                    int blocked = Combat_DeflectProjectilesInRadiusEx(owner->position, LFKP_PARRY_RADIUS,
                                                                      c->ownerId, c->deflectLeft, hits, 4);
                    if (blocked > 0) {
                        c->deflectLeft -= blocked;
                        Vector3 dPos = hits[0].pos;
                        if (c->vfxHandleA > 0) VFX_MetalParryGuard_TriggerDeflect(c->vfxHandleA, dPos);
                        Vector3 flashPos = { owner->position.x, owner->position.y + 1.05f, owner->position.z };
                        Lfkp_SpawnAirArc(flashPos, c->dir, 1.25f, 0.38f, 150.0f, -22.0f, 0.22f, 0.40f);
                        VFX_SteelGlint_Spawn(dPos, c->dir, 1.15f, 0.22f);
                        Audio_PlaySFXAt(SFX_MELEE_HIT, dPos);
                    }
                }
            }
            break;
        }

        case LFKP_NGU_PHONG: {
            /* Gentle feather-light Qinggong hop synced to sword_aerial_spin_360 */
            float t = Clamp(c->elapsed / 0.52f, 0.0f, 1.0f);
            float arcH = 4.0f * t * (1.0f - t) * 0.42f;
            Vector3 p = { c->origin.x, Lfkp_GroundY(c->origin.x, c->origin.z) + arcH, c->origin.z };
            Lfkp_SetPose(c->ownerId, p, c->yaw, true);
            break;
        }

        default:
            break;
    }

    if (c->elapsed >= c->duration) {
        Lfkp_CleanupCastVfx(c);
        c->active = false;
    }
}

static void Lfkp_UpdateWaves(float dt)
{
    const ClashEvent *events = NULL;
    int evCount = Combat_PeekEvents(&events);

    for (int i = 0; i < LFKP_MAX_PROJECTILES; i++) {
        LfkpWaveProj *w = &s_waves[i];
        if (!w->active) continue;

        int instId = (w->skillIndex >= 0 ? w->skillIndex : 900) * 1000 + w->slotId;
        bool destroyedByClash = false;
        for (int e = 0; e < evCount; e++) {
            const ClashEvent *ev = &events[e];
            if (ev->skillInstanceId == instId &&
                (ev->outcome == CLASH_B_WINS || ev->outcome == CLASH_MUTUAL_DESTROY)) {
                destroyedByClash = true;
                VFX_SteelGlint_Spawn(ev->clashPoint, w->dir, 1.20f, 0.22f);
                break;
            }
        }
        if (destroyedByClash) {
            w->active = false;
            continue;
        }

        float step = LFKP_WAVE_SPEED * dt;
        w->pos = Vector3Add(w->pos, Vector3Scale(w->dir, step));
        w->traveled += step;

        Combat_SubmitProjectile(w->ownerId, ELEM_METAL, w->pos, LFKP_WAVE_RADIUS, 0.0f, 0.0f, instId);

        int ids[16];
        int n = Entity_GetNearbyTargets(w->pos, LFKP_WAVE_RADIUS + 0.65f, ids, 16);
        for (int k = 0; k < n; k++) {
            int tid = ids[k];
            if (tid == w->ownerId || Lfkp_WasHit(w->hitIds, w->hitCount, tid)) continue;
            if (!Entity_CanDamageTarget(w->ownerId, tid)) continue;
            const Agent *tgt = Entity_GetAgent(tid);
            if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

            Lfkp_MarkHit(w->hitIds, &w->hitCount, tid);
            Entity_ApplyDamageFrom(tid, w->ownerId, 18.0f, 1.0f, Vector3Scale(w->dir, 1.5f));
            Entity_ApplyStatus(tid, STATUS_VULNERABLE, 0.30f, 2.33f, w->ownerId);
            VoHoc_ApplySteelMark(w->ownerId, tid, 1);
            Lfkp_SpawnSteelHitFlash(tgt->position, w->dir, 1.05f);
        }

        if (w->traveled >= LFKP_WAVE_MAX_DIST) {
            w->active = false;
        }
    }
}

void Lfkp_Update(LfkpMove move, float dt)
{
    if (dt <= 0.0f) return;
    for (int i = 0; i < LFKP_MAX_ACTIVE; i++) {
        if (s_casts[i].active && s_casts[i].move == move) {
            Lfkp_UpdateCast(&s_casts[i], dt);
        }
    }
    if (move == LFKP_TOAI_KHONG) {
        Lfkp_UpdateWaves(dt);
    }
}

void Lfkp_Draw(LfkpMove move)
{
    (void)move;
}

bool Lfkp_IsProjectileCoiling(void)
{
    return false;
}

int Lfkp_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles)
{
    if (!outProjectiles || maxProjectiles <= 0) return 0;
    int out = 0;
    for (int i = 0; i < LFKP_MAX_PROJECTILES && out < maxProjectiles; i++) {
        if (!s_waves[i].active) continue;
        outProjectiles[out].position = s_waves[i].pos;
        outProjectiles[out].radius   = LFKP_WAVE_RADIUS;
        outProjectiles[out].active   = true;
        out++;
    }
    return out;
}

void Lfkp_DeactivateProjectile(int index)
{
    if (index < 0 || index >= LFKP_MAX_PROJECTILES) return;
    s_waves[index].active = false;
}
