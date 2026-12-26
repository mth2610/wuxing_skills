#include "skills/metal/thap_hoan_vu_dieu/thap_hoan_vu_dieu.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "skills/skill_helper.h"
#include "entities/entities.h"
#include "combat/combat.h"
#include "core/composition/visual_composer.h"
#include "core/vfx_light.h"
#include "core/screen_distort.h"
#include "core/time_fx.h"
#include "environment/wind/wind_system.h"
#include "audio/audio_system.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#ifndef PI
#define PI 3.1415926535f
#endif

/* ============================================================================
 * THẬP HOÀN VŨ ĐIỆU (Metal / Kim — 5 Strikes + 2 Supports, Ten-Ring Gauntlets)
 *
 *   - 10 forged-steel rings worn 5 per forearm (live bone anchors)
 *   - Physics identity: Elastic steel recoil, shearing arcs, resonant shockwaves
 *   - Balance identity: Công + Khống control bruiser (Q up to 2.40), 13/13 VFX tier
 *   - Strictly zero malloc/free, zero raw Color{} literals, zero camera shake
 * ============================================================================ */

#define THVD_MAX_ACTIVE       12
#define THVD_MAX_PROJECTILES  16
#define THVD_MAX_HIT_TRACK    16

#define THVD_CROSS_HIT        0.18f
#define THVD_HOOK_START       0.34f
#define THVD_HOOK_HIT         0.52f
#define THVD_PROBE_RANGE      3.15f
#define THVD_WHIP_RANGE       5.40f
#define THVD_WHIP_SECS        1.45f
#define THVD_WHIP_REVS        2.85f
#define THVD_WHIP_SPEED       18.5f
#define THVD_WHIP_RADIUS      0.90f
#define THVD_BARRAGE_RANGE    8.50f
#define THVD_BARRAGE_STATUS_SECS 1.05f
/* Last launch at 0.66s, up to 0.515s in flight, then recoil to the wrist. */
#define THVD_BARRAGE_VISUAL_SECS 1.50f
#define THVD_BARRAGE_SPEED    16.5f
#define THVD_BARRAGE_RADIUS   0.52f
#define THVD_SLAM_TELEGRAPH   0.65f
#define THVD_SLAM_RADIUS      3.20f
#define THVD_SCATTER_WINDUP   0.36f
#define THVD_SCATTER_RADIUS   4.50f
#define THVD_AEGIS_SECS       2.20f
#define THVD_AEGIS_RADIUS     1.85f
#define THVD_GALE_SECS        2.00f
#define THVD_GALE_RADIUS      5.00f

typedef enum {
    THVD_PROJ_WHIP = 0,
    THVD_PROJ_BARRAGE
} ThvdProjKind;

typedef struct {
    bool     active;
    ThvdMove move;
    int      ownerId;
    int      team;
    int      skillIndex;
    float    elapsed;
    float    duration;
    int      stage;
    int      ringHandle;
    Vector3  origin;
    Vector3  dir;
    float    yaw;
    int      hitIds[THVD_MAX_HIT_TRACK];
    int      hitCount;
    int      statusIds[THVD_MAX_HIT_TRACK];
    int      statusCount;
    int      deflectLeft;
} ThvdCastInst;

typedef struct {
    bool         active;
    ThvdProjKind kind;
    int          ownerId;
    int          skillIndex;
    int          slotId;
    int          castRingHandle;
    int          ringIndex;
    Vector3      origin;
    Vector3      pos;
    Vector3      dir;
    float        traveled;
    float        maxDist;
    float        speed;
    float        radius;
    int          hitIds[THVD_MAX_HIT_TRACK];
    int          hitCount;
} ThvdProj;

static ThvdCastInst s_casts[THVD_MAX_ACTIVE];
static ThvdProj     s_projs[THVD_MAX_PROJECTILES];
static int          s_skillIdx[THVD_MOVE_COUNT] = { -1, -1, -1, -1, -1, -1, -1 };
static int          s_wornHandle[MAX_AGENTS];

static const char *kThvdSkillNames[THVD_MOVE_COUNT] = {
    "THVD_THIET_TY_TRAN_HOAN",
    "THVD_LONG_TIEN_THAP_HOAN",
    "THVD_LIEN_HOAN_PHONG_NHAT",
    "THVD_THAP_HOAN_CHAN_DIA",
    "THVD_THAP_HOAN_BAO_PHA",
    "THVD_THAP_HOAN_HO_THUAN",
    "THVD_TOAN_HOAN_NGU_PHONG"
};

static inline Color Thvd_ForgeLightColor(bool imperialGold)
{
    return imperialGold
        ? ColorLerp(ELEMENT_COLOR_EARTH, ELEMENT_COLOR_METAL, 0.28f)
        : ColorLerp(ELEMENT_COLOR_EARTH, ELEMENT_COLOR_METAL, 0.45f);
}

static inline float Thvd_GroundY(float x, float z)
{
    return VFX_GroundHeightFromMap(x, z, NULL);
}

static inline Vector3 Thvd_FlatDir(Vector3 from, Vector3 to)
{
    Vector3 d = { to.x - from.x, 0.0f, to.z - from.z };
    float lenSq = d.x * d.x + d.z * d.z;
    if (lenSq < 1e-6f) return (Vector3){ 0.0f, 0.0f, 1.0f };
    float inv = 1.0f / sqrtf(lenSq);
    return (Vector3){ d.x * inv, 0.0f, d.z * inv };
}

static inline bool Thvd_WasHit(const int *ids, int count, int targetId)
{
    for (int i = 0; i < count; i++) {
        if (ids[i] == targetId) return true;
    }
    return false;
}

static inline void Thvd_MarkHit(int *ids, int *count, int targetId)
{
    if (*count < THVD_MAX_HIT_TRACK) {
        ids[(*count)++] = targetId;
    }
}

static void Thvd_ResolveSkillIndices(void)
{
    int total = GetRegisteredSkillCount();
    for (int i = 0; i < THVD_MOVE_COUNT; i++) {
        if (s_skillIdx[i] >= 0) continue;
        for (int k = 0; k < total; k++) {
            const char *nm = GetRegisteredSkillName(k);
            if (nm && strcmp(nm, kThvdSkillNames[i]) == 0) {
                s_skillIdx[i] = k;
                break;
            }
        }
    }
}

/* Take both joints from the same pose. A missing bone can yield the character
 * origin, which must not stretch the stack from a good wrist to the feet. */
static void Thvd_SampleArm(const struct CharacterAnimState *anim, Vector3 pos, float yaw,
                           const char *elbowBone, const char *handBone,
                           Vector3 *elbow, Vector3 *hand)
{
    const Vector3 zero = { 0 };
    Vector3 e, h;
    if (!SkillHelper_GetBoneWorldPos(anim, pos, yaw, elbowBone, zero, &e) ||
        !SkillHelper_GetBoneWorldPos(anim, pos, yaw, handBone, zero, &h)) return;
    float lengthSq = Vector3DistanceSqr(e, h);
    if (lengthSq >= 0.10f * 0.10f && lengthSq <= 0.60f * 0.60f &&
        Vector3DistanceSqr(e, pos) < 9.0f && Vector3DistanceSqr(h, pos) < 9.0f) {
        *elbow = e;
        *hand = h;
    }
}

static void Thvd_UpdateRingAnchors(int handle, int agentId, Vector3 basePos, Vector3 dir,
                                   bool followFacing)
{
    if (handle <= 0) return;
    const Agent *a = Entity_GetAgent(agentId);
    Vector3 pos = (a && a->active) ? a->position : basePos;
    float yaw = (a && a->active) ? a->facingYaw : atan2f(dir.x, dir.z);
    Vector3 fwd = { sinf(yaw), 0.0f, cosf(yaw) };
    Vector3 rgt = { fwd.z, 0.0f, -fwd.x };

    Vector3 rE = Vector3Add(pos, Vector3Add(Vector3Scale(rgt,  0.34f), (Vector3){ 0.0f, 1.08f, 0.0f }));
    Vector3 rH = Vector3Add(pos, Vector3Add(Vector3Scale(rgt,  0.30f), Vector3Add(Vector3Scale(fwd, 0.44f), (Vector3){ 0.0f, 1.02f, 0.0f })));
    Vector3 lE = Vector3Add(pos, Vector3Add(Vector3Scale(rgt, -0.34f), (Vector3){ 0.0f, 1.08f, 0.0f }));
    Vector3 lH = Vector3Add(pos, Vector3Add(Vector3Scale(rgt, -0.30f), Vector3Add(Vector3Scale(fwd, 0.44f), (Vector3){ 0.0f, 1.02f, 0.0f })));

    const struct CharacterAnimState *anim = SkillManager_GetAgentAnim(agentId);
    if (a && anim) {
        Thvd_SampleArm(anim, pos, yaw, "mixamorig:RightForeArm", "mixamorig:RightHand", &rE, &rH);
        Thvd_SampleArm(anim, pos, yaw, "mixamorig:LeftForeArm", "mixamorig:LeftHand", &lE, &lH);
    }

    /* Keep the guard in front of the torso. Attacks retain their combat heading. */
    VFX_TenRings_SetTransform(handle, pos, followFacing ? fwd : dir);
    VFX_TenRings_SetAnchors(handle, rE, rH, lE, lH);
}

bool Thvd_IsActive(int agentId)
{
    for (int i = 0; i < THVD_MAX_ACTIVE; i++) {
        if (s_casts[i].active && s_casts[i].ownerId == agentId) return true;
    }
    return false;
}

bool Thvd_HasEquippedSkill(int agentId)
{
    const Agent *a = Entity_GetAgent(agentId);
    if (!a || !a->active || a->health <= 0.0f) return false;
    for (int i = 0; i < AGENT_SKILL_SLOTS; i++) {
        int sid = a->equippedSkills[i];
        if (sid < 0) continue;
        const char *name = GetRegisteredSkillName(sid);
        if (name && strncmp(name, "THVD_", 5) == 0) return true;
    }
    return false;
}

bool Thvd_ShouldWearRings(int agentId)
{
    return Thvd_HasEquippedSkill(agentId) || Thvd_IsActive(agentId);
}

void Thvd_SyncWornRingsEx(int agentId, bool forceWear)
{
    if (agentId < 0 || agentId >= MAX_AGENTS) return;
    const Agent *a = Entity_GetAgent(agentId);
    bool alive = (a && a->active && a->health > 0.0f);
    bool casting = Thvd_IsActive(agentId);
    bool shouldWear = alive && !casting && (forceWear || Thvd_HasEquippedSkill(agentId));

    if (!shouldWear) {
        if (s_wornHandle[agentId] > 0) {
            VFX_TenRings_Kill(s_wornHandle[agentId]);
            s_wornHandle[agentId] = 0;
        }
        return;
    }

    if (s_wornHandle[agentId] <= 0) {
        VFX_TenRingsConfig cfg = VFX_TenRings_DefaultConfig(VFX_TEN_RINGS_MODE_FOREARM, VFX_TEN_RINGS_HAN_THIET);
        cfg.persistent = true;
        cfg.duration   = 2.0f;
        cfg.intensity  = 0.88f;
        cfg.bloomBoost = 0.12f;
        cfg.showArcs   = false;
        Vector3 fwd = { sinf(a->facingYaw), 0.0f, cosf(a->facingYaw) };
        s_wornHandle[agentId] = VFX_TenRings_SpawnEx(a->position, fwd, &cfg);
    }
    Vector3 fwd = { sinf(a->facingYaw), 0.0f, cosf(a->facingYaw) };
    Thvd_UpdateRingAnchors(s_wornHandle[agentId], agentId, a->position, fwd, true);
}

void Thvd_SyncWornRings(int agentId)
{
    Thvd_SyncWornRingsEx(agentId, false);
}

static void Thvd_CleanupCast(ThvdCastInst *c)
{
    if (!c) return;
    int owner = c->ownerId;
    if (c->ringHandle > 0) {
        if (Thvd_HasEquippedSkill(owner)) VFX_TenRings_Kill(c->ringHandle);
        else VFX_TenRings_Stop(c->ringHandle);
        c->ringHandle = 0;
    }
}

static int Thvd_AllocCast(ThvdMove move, int agentId, Vector3 start, Vector3 target,
                          float duration, VFX_TenRingsMode mode, float range)
{
    int slot = -1;
    for (int i = 0; i < THVD_MAX_ACTIVE; i++) {
        if (!s_casts[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        Thvd_CleanupCast(&s_casts[slot]);
    }

    const Agent *caster = Entity_GetAgent(agentId);
    Vector3 origin = caster ? caster->position : start;
    origin.y = Thvd_GroundY(origin.x, origin.z);
    Vector3 dir = Thvd_FlatDir(origin, target);

    ThvdCastInst *c = &s_casts[slot];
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

    /* Immediately hand off worn wrist rings to this cast (zero doubled rings). */
    if (agentId >= 0 && agentId < MAX_AGENTS && s_wornHandle[agentId] > 0) {
        VFX_TenRings_Kill(s_wornHandle[agentId]);
        s_wornHandle[agentId] = 0;
    }

    bool harmonyStance = (move == THVD_HO_THUAN || move == THVD_NGU_PHONG || move == THVD_BAO_PHA);
    VFX_TenRingsPreset preset = harmonyStance ? VFX_TEN_RINGS_HOLY : VFX_TEN_RINGS_HAN_THIET;
    VFX_TenRingsConfig cfg = VFX_TenRings_DefaultConfig(mode, preset);
    cfg.range = range;
    cfg.duration = duration;
    cfg.intensity = harmonyStance ? 0.96f : 1.0f;
    cfg.bloomBoost = harmonyStance ? 0.44f : 0.50f;
    cfg.showArcs = (mode == VFX_TEN_RINGS_MODE_WHIP || mode == VFX_TEN_RINGS_MODE_AEGIS);
    c->ringHandle = VFX_TenRings_SpawnEx(origin, dir, &cfg);
    Thvd_UpdateRingAnchors(c->ringHandle, agentId, origin, dir, move == THVD_HO_THUAN);
    return slot;
}

static void Thvd_Impact(int ringHandle, Vector3 fp, Vector3 dir, float scale)
{
    if (ringHandle > 0) VFX_TenRings_TriggerBurst(ringHandle, fp, 4);
    VFX_SteelGlint_Spawn(fp, dir, scale * 0.48f, 0.11f);
    VFXLight_Spawn(fp, Thvd_ForgeLightColor(false), 1.65f * scale, 0.14f, VFX_PRIORITY_LOW);
    Audio_PlaySFXAt(SFX_MELEE_HIT, fp);
}

static void Thvd_SpawnProj(const ThvdCastInst *c, ThvdProjKind kind, int ringIndex,
                           float maxDist, float speed, float radius)
{
    int slot = -1;
    for (int i = 0; i < THVD_MAX_PROJECTILES; i++) {
        if (!s_projs[i].active) { slot = i; break; }
    }
    if (slot < 0) return;

    const Agent *a = Entity_GetAgent(c->ownerId);
    Vector3 base = (a && a->active) ? a->position : c->origin;
    Vector3 launchPos = {
        base.x + c->dir.x * 0.65f,
        base.y + 1.04f,
        base.z + c->dir.z * 0.65f
    };

    ThvdProj *p = &s_projs[slot];
    memset(p, 0, sizeof(*p));
    p->active         = true;
    p->kind           = kind;
    p->ownerId        = c->ownerId;
    p->skillIndex     = c->skillIndex;
    p->slotId         = slot;
    p->castRingHandle = c->ringHandle;
    p->ringIndex      = ringIndex;
    p->origin         = launchPos;
    p->pos            = launchPos;
    p->dir            = c->dir;
    p->maxDist        = maxDist;
    p->speed          = speed;
    p->radius         = radius;
}

static void Thvd_HitEnemiesInRadius(ThvdCastInst *c, Vector3 center, float radius, float minCos,
                                    float dmg, float bleedTotal, float slowSecs, float silenceSecs,
                                    float launchVy, float kbScale, bool applyMark, bool consumeFinisher,
                                    int maxTargets, float glintScale)
{
    int ids[16];
    int n = Entity_GetNearbyTargets(center, radius, ids, 16);
    int hitNow = 0;
    for (int i = 0; i < n && hitNow < maxTargets; i++) {
        int tid = ids[i];
        if (tid == c->ownerId || Thvd_WasHit(c->hitIds, c->hitCount, tid)) continue;
        if (!Entity_CanDamageTarget(c->ownerId, tid)) continue;
        const Agent *tgt = Entity_GetAgent(tid);
        if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

        if (minCos > -0.99f) {
            Vector3 toT = Thvd_FlatDir(center, tgt->position);
            float d2 = Vector3DistanceSqr(center, tgt->position);
            if (d2 > 0.45f * 0.45f && (toT.x * c->dir.x + toT.z * c->dir.z) < minCos) continue;
        }
        Thvd_MarkHit(c->hitIds, &c->hitCount, tid);

        float mult = 1.0f;
        float bonusDmg = 0.0f;
        if (consumeFinisher) {
            bonusDmg = VoHoc_OnBaoPhaConsume(c->ownerId, tid, c->skillIndex, &mult);
            if (bonusDmg > 0.0f && c->ringHandle > 0) {
                VFX_TenRings_SetResonance(c->ringHandle, true);
                Audio_PlaySFXAt(SFX_CLASH, tgt->position);
            }
        }

        Vector3 pushDir = (minCos <= -0.99f) ? Thvd_FlatDir(center, tgt->position) : c->dir;
        Vector3 kb = (kbScale > 0.01f) ? Vector3Scale(pushDir, kbScale) : (Vector3){ 0.0f, 0.0f, 0.0f };
        if (launchVy > 0.01f) {
            Entity_ApplyDamageFrom(tid, c->ownerId, dmg * mult + bonusDmg, 1.0f, (Vector3){ 0.0f, 0.0f, 0.0f });
            Entity_ApplyLaunch(tid, launchVy, kb);
        } else {
            Entity_ApplyDamageFrom(tid, c->ownerId, dmg * mult + bonusDmg, 1.0f, kb);
        }
        if (bleedTotal > 0.01f) {
            Entity_ApplyStatus(tid, STATUS_BLEED, bleedTotal / 3.0f, 3.0f, c->ownerId);
        }
        if (slowSecs > 0.01f) {
            Entity_AddModifier(tid, 0.65f, slowSecs);
        }
        if (silenceSecs > 0.01f) {
            Entity_ApplySilence(tid, silenceSecs);
        }
        if (applyMark) {
            VoHoc_ApplyRingMark(c->ownerId, tid, 1);
        }
        /* A crowd hit shares the central impulse. Avoid a fan of overlapping flares. */
        if (hitNow == 0) {
            Vector3 contact = Vector3Add(tgt->position, (Vector3){ 0, 1.0f, 0 });
            Thvd_Impact(c->ringHandle, contact, pushDir, glintScale);
        }
        hitNow++;
    }
    if (hitNow > 0 && (consumeFinisher || launchVy > 0.01f)) {
        TimeFX_Hitstop(0.045f, 0.08f);
    }
}

void Thvd_Init(ThvdMove move)
{
    (void)move;
    Thvd_ResolveSkillIndices();
}

void Thvd_Unload(ThvdMove move)
{
    for (int i = 0; i < THVD_MAX_ACTIVE; i++) {
        if (s_casts[i].active && s_casts[i].move == move) {
            Thvd_CleanupCast(&s_casts[i]);
            s_casts[i].active = false;
        }
    }
    if (move == THVD_LONG_TIEN || move == THVD_LIEN_HOAN) {
        ThvdProjKind kind = (move == THVD_LONG_TIEN) ? THVD_PROJ_WHIP : THVD_PROJ_BARRAGE;
        for (int i = 0; i < THVD_MAX_PROJECTILES; i++) {
            if (s_projs[i].active && s_projs[i].kind == kind) {
                s_projs[i].active = false;
            }
        }
    }
    if (move == THVD_THIET_TY) {
        for (int i = 0; i < MAX_AGENTS; i++) {
            if (s_wornHandle[i] > 0) {
                VFX_TenRings_Kill(s_wornHandle[i]);
                s_wornHandle[i] = 0;
            }
        }
    }
}

void Thvd_Cast(ThvdMove move, int agentId, Vector3 start, Vector3 target)
{
    Thvd_ResolveSkillIndices();

    switch (move) {
        case THVD_THIET_TY: {
            int slot = Thvd_AllocCast(move, agentId, start, target, 0.72f,
                                      VFX_TEN_RINGS_MODE_FOREARM, 2.2f);
            /* Peak forward wrist reach in humanoid_anims.glb, frame 68 of 0..120. */
            Skill_RequestAnimExact(agentId, "cross_punch", THVD_CROSS_HIT * (120.0f / 68.0f));
            Wind_SpawnGust(s_casts[slot].origin, s_casts[slot].dir, 1.8f, 6.0f, 0.22f);
            Audio_PlaySFXAt(SFX_MARTIAL_SWING, s_casts[slot].origin);
            break;
        }

        case THVD_LONG_TIEN: {
            int slot = Thvd_AllocCast(move, agentId, start, target, THVD_WHIP_SECS,
                                      VFX_TEN_RINGS_MODE_WHIP, THVD_WHIP_RANGE);
            Skill_RequestAnim(agentId, "standing_2h_cast_spell_01", THVD_WHIP_SECS * 0.85f);
            Audio_PlaySFXAt(SFX_CAST_METAL, s_casts[slot].origin);
            Audio_PlaySFXAt(SFX_MARTIAL_SWING, s_casts[slot].origin);
            break;
        }

        case THVD_LIEN_HOAN: {
            int slot = Thvd_AllocCast(move, agentId, start, target, THVD_BARRAGE_VISUAL_SECS,
                                      VFX_TEN_RINGS_MODE_BARRAGE, THVD_BARRAGE_RANGE);
            Skill_RequestAnim(agentId, "punch_combo", 0.92f);
            Audio_PlaySFXAt(SFX_CAST_METAL, s_casts[slot].origin);
            break;
        }

        case THVD_CHAN_DIA: {
            /* C9: >= 0.60s overhead trembling ring-stack telegraph + subtle ground ripple */
            int slot = Thvd_AllocCast(move, agentId, start, target, 1.30f,
                                      VFX_TEN_RINGS_MODE_SLAM, THVD_SLAM_RADIUS);
            ThvdCastInst *c = &s_casts[slot];
            /* Hands bottom out on frames 83 and 84 of 0..177. */
            Skill_RequestAnimExact(agentId, "standing_2h_magic_area_attack_0",
                                   THVD_SLAM_TELEGRAPH * (177.0f / 84.0f));
            Vector3 imp = Vector3Add(c->origin, Vector3Scale(c->dir, 1.10f));
            imp.y = Thvd_GroundY(imp.x, imp.z) + 0.06f;
            VFX_TenRings_SpawnPulse(imp, (Vector3){ 0.0f, 1.0f, 0.0f }, VFX_TEN_RINGS_HAN_THIET,
                                    THVD_SLAM_RADIUS, THVD_SLAM_TELEGRAPH, 0.56f, true);
            Audio_PlaySFXAt(SFX_CAST_METAL, c->origin);
            break;
        }

        case THVD_BAO_PHA: {
            /* 1.60s: 0.36s armillary coil -> burst -> magnetic return of all 10 rings to the wrists */
            int slot = Thvd_AllocCast(move, agentId, start, target, 1.60f,
                                      VFX_TEN_RINGS_MODE_SCATTER, THVD_SCATTER_RADIUS);
            ThvdCastInst *c = &s_casts[slot];
            /* Maximum separation of the hands at frame 51 of 0..212. */
            Skill_RequestAnimExact(agentId, "wide_arm_spell_casting",
                                   THVD_SCATTER_WINDUP * (212.0f / 51.0f));
            Vector3 chest = { c->origin.x, c->origin.y + 1.05f, c->origin.z };
            VFX_TenRings_SpawnPulse(chest, (Vector3){ 0.0f, 1.0f, 0.0f }, VFX_TEN_RINGS_HOLY,
                                    1.95f, THVD_SCATTER_WINDUP, 0.50f, true);
            Audio_PlaySFXAt(SFX_CAST_METAL, c->origin);
            break;
        }

        case THVD_HO_THUAN: {
            int slot = Thvd_AllocCast(move, agentId, start, target, THVD_AEGIS_SECS,
                                      VFX_TEN_RINGS_MODE_AEGIS, THVD_AEGIS_RADIUS);
            ThvdCastInst *c = &s_casts[slot];
            c->deflectLeft = 2;
            Skill_RequestAnim(agentId, "two_hand_spell_casting", 0.72f);
            Entity_StartParry(agentId);
            Entity_AddShield(agentId, 16.0f, 3.0f);
            Entity_Cleanse(agentId);
            Entity_AddModifier(agentId, 1.34f, 5.0f);
            VFXLight_Spawn((Vector3){ c->origin.x, c->origin.y + 1.05f, c->origin.z },
                           Thvd_ForgeLightColor(true), 2.2f, 0.32f, VFX_PRIORITY_LOW);
            Audio_PlaySFXAt(SFX_CAST_METAL, c->origin);
            break;
        }

        case THVD_NGU_PHONG: {
            int slot = Thvd_AllocCast(move, agentId, start, target, THVD_GALE_SECS,
                                      VFX_TEN_RINGS_MODE_GALE, 2.4f);
            ThvdCastInst *c = &s_casts[slot];
            Skill_RequestAnim(agentId, "standing_2h_cast_spell_01", 0.75f);
            Entity_AddModifier(agentId, 1.36f, 5.0f);
            Entity_RestoreMana(agentId, 35.0f);
            SkillManager_ReduceAgentCooldowns(agentId, 2.1f);
            for (int i = 0; i < MAX_AGENTS; i++) {
                const Agent *ally = Entity_GetAgent(i);
                if (!ally || !ally->active || ally->health <= 0.0f || i == agentId) continue;
                if (ally->team != c->team) continue;
                if (Vector3DistanceSqr(ally->position, c->origin) <= THVD_GALE_RADIUS * THVD_GALE_RADIUS) {
                    Entity_AddModifier(i, 1.36f, 5.0f);
                    Entity_RestoreMana(i, 35.0f);
                    SkillManager_ReduceAgentCooldowns(i, 2.1f);
                }
            }
            Vector3 ground = { c->origin.x, Thvd_GroundY(c->origin.x, c->origin.z) + 0.06f, c->origin.z };
            VFX_TenRings_SpawnPulse(ground, (Vector3){ 0.0f, 1.0f, 0.0f }, VFX_TEN_RINGS_HOLY,
                                    THVD_GALE_RADIUS, 0.42f, 0.46f, false);
            VFXLight_Spawn((Vector3){ c->origin.x, c->origin.y + 1.08f, c->origin.z },
                           Thvd_ForgeLightColor(true), 2.6f, 0.42f, VFX_PRIORITY_LOW);
            Wind_SpawnVortex(c->origin, (Vector3){ 0.0f, 1.0f, 0.0f }, 2.6f, 6.5f, 1.8f, 0.55f);
            Audio_PlaySFXAt(SFX_CAST_METAL, c->origin);
            break;
        }

        default:
            break;
    }
}

static void Thvd_UpdateCast(ThvdCastInst *c, float dt)
{
    c->elapsed += dt;
    Thvd_UpdateRingAnchors(c->ringHandle, c->ownerId, c->origin, c->dir,
                           c->move == THVD_HO_THUAN);

    switch (c->move) {
        case THVD_THIET_TY: {
            const Agent *owner = Entity_GetAgent(c->ownerId);
            Vector3 p = (owner && owner->active) ? owner->position : c->origin;
            if (c->stage == 0 && c->elapsed >= THVD_CROSS_HIT) {
                c->stage = 1;
                Vector3 fist = { p.x + c->dir.x * 0.85f, p.y + 1.08f, p.z + c->dir.z * 0.85f };
                VFXLight_Spawn(fist, Thvd_ForgeLightColor(false), 1.65f, 0.12f, VFX_PRIORITY_LOW);
                Thvd_HitEnemiesInRadius(c, p, THVD_PROBE_RANGE, 0.40f,
                                        8.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 1, 0.85f);
            } else if (c->stage == 1 && c->elapsed >= THVD_HOOK_START) {
                c->stage = 2;
                /* Right hand reaches the front of the arc at frame 68 of 0..130. */
                Skill_RequestAnimExact(c->ownerId, "hook_punch",
                                       (THVD_HOOK_HIT - THVD_HOOK_START) * (130.0f / 68.0f));
            } else if (c->stage == 2 && c->elapsed >= THVD_HOOK_HIT) {
                c->stage = 3;
                c->hitCount = 0;
                Vector3 fist = { p.x + c->dir.x * 0.92f, p.y + 1.08f, p.z + c->dir.z * 0.92f };
                VFX_TenRings_SpawnPulse(fist, c->dir, VFX_TEN_RINGS_HAN_THIET,
                                        0.86f, 0.15f, 0.68f, false);
                VFXLight_Spawn(fist, Thvd_ForgeLightColor(true), 2.15f, 0.15f, VFX_PRIORITY_LOW);
                /* 0.35 slow * 1.00s = 0.35 UL-units of slow */
                Thvd_HitEnemiesInRadius(c, p, THVD_PROBE_RANGE + 0.30f, 0.45f,
                                        10.5f, 5.0f, 1.00f, 0.0f, 0.0f, 0.0f, true, false, 1, 1.05f);
            }
            break;
        }

        case THVD_LONG_TIEN: {
            /* Spinning dragon-whip cord sweeps ~2.85 revolutions around caster (3 hit beats = 17.5 total dmg) */
            const Agent *owner = Entity_GetAgent(c->ownerId);
            Vector3 base = (owner && owner->active) ? owner->position : c->origin;
            float t01 = Clamp(c->elapsed / c->duration, 0.0f, 1.0f);
            /* Mirror TR_EvalRings WHIP reach: easeOutQuad crack-out, easeInOutQuad retract. */
            float env = 1.0f;
            if (t01 < 0.14f) {
                float u = t01 / 0.14f;
                env = 1.0f - (1.0f - u) * (1.0f - u);
            } else if (t01 > 0.84f) {
                float u = Clamp((t01 - 0.84f) / 0.16f, 0.0f, 1.0f);
                float ret = u < 0.5f ? 2.0f * u * u
                                     : 1.0f - ((-2.0f * u + 2.0f) * (-2.0f * u + 2.0f)) * 0.5f;
                env = 1.0f - ret;
            }
            float baseAng = atan2f(c->dir.z, c->dir.x);
            float theta = baseAng + t01 * (THVD_WHIP_REVS * 2.0f * PI);
            Vector3 whipDir = { cosf(theta), 0.0f, sinf(theta) };
            float reach = THVD_WHIP_RANGE * env;

            int rev = (int)(t01 * 3.0f);
            if (rev > c->stage && rev < 3) {
                c->stage = rev;
                c->hitCount = 0; /* Allow next full revolution to sweep enemies again */
                Vector3 skim = Vector3Add(base, Vector3Scale(whipDir, reach * 0.86f));
                skim.y = Thvd_GroundY(skim.x, skim.z) + 0.16f;
                if (c->ringHandle > 0) VFX_TenRings_TriggerBurst(c->ringHandle, skim, 4);
                VFXLight_Spawn(skim, Thvd_ForgeLightColor(false), 2.1f, 0.16f, VFX_PRIORITY_LOW);
                Audio_PlaySFXAt(SFX_MARTIAL_SWING, base);
            }

            if (reach > 0.65f) {
                int ids[16];
                int n = Entity_GetNearbyTargets(base, reach + 0.70f, ids, 16);
                for (int i = 0; i < n; i++) {
                    int tid = ids[i];
                    if (tid == c->ownerId || Thvd_WasHit(c->hitIds, c->hitCount, tid)) continue;
                    if (!Entity_CanDamageTarget(c->ownerId, tid)) continue;
                    const Agent *tgt = Entity_GetAgent(tid);
                    if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

                    Vector3 toT = { tgt->position.x - base.x, 0.0f, tgt->position.z - base.z };
                    float along = toT.x * whipDir.x + toT.z * whipDir.z;
                    float perp = fabsf(toT.x * (-whipDir.z) + toT.z * whipDir.x);
                    if (along < -0.25f || along > reach + 0.60f || perp > 1.05f) continue;

                    Thvd_MarkHit(c->hitIds, &c->hitCount, tid);
                    Entity_ApplyDamageFrom(tid, c->ownerId, 17.5f / 3.0f, 1.0f, (Vector3){ 0.0f, 0.0f, 0.0f });
                    if (!Thvd_WasHit(c->statusIds, c->statusCount, tid)) {
                        Thvd_MarkHit(c->statusIds, &c->statusCount, tid);
                        Entity_ApplyPull(tid, base, 4.5f, 0.40f);
                        Entity_AddModifier(tid, 0.65f, 1.20f);
                        VoHoc_ApplyRingMark(c->ownerId, tid, 1);
                    }
                    Vector3 contact = Vector3Add(tgt->position, (Vector3){ 0, 1.0f, 0 });
                    Thvd_Impact(c->ringHandle, contact, whipDir, 1.00f);
                }
            }
            break;
        }

        case THVD_LIEN_HOAN: {
            static const float kTimes[5] = { 0.10f, 0.24f, 0.38f, 0.52f, 0.66f };
            if (c->stage < 5 && c->elapsed >= kTimes[c->stage]) {
                Thvd_SpawnProj(c, THVD_PROJ_BARRAGE, c->stage, THVD_BARRAGE_RANGE,
                               THVD_BARRAGE_SPEED, THVD_BARRAGE_RADIUS);
                const Agent *owner = Entity_GetAgent(c->ownerId);
                Vector3 bp = (owner && owner->active) ? owner->position : c->origin;
                Audio_PlaySFXAt(SFX_MARTIAL_SWING, bp);
                c->stage++;
            }
            break;
        }

        case THVD_CHAN_DIA: {
            if (c->stage == 0 && c->elapsed >= THVD_SLAM_TELEGRAPH) {
                c->stage = 1;
                const Agent *owner = Entity_GetAgent(c->ownerId);
                Vector3 base = (owner && owner->active) ? owner->position : c->origin;
                Vector3 imp = Vector3Add(base, Vector3Scale(c->dir, 1.10f));
                imp.y = Thvd_GroundY(imp.x, imp.z);
                if (c->ringHandle > 0) VFX_TenRings_TriggerBurst(c->ringHandle, imp, 9);
                if (c->ringHandle > 0) VFX_TenRings_TriggerSurge(c->ringHandle);

                /* Native forged-iron ground acoustic pulse over the existing seismic fractures. */
                VFX_TenRings_SpawnPulse((Vector3){ imp.x, imp.y + 0.06f, imp.z },
                                        (Vector3){ 0.0f, 1.0f, 0.0f }, VFX_TEN_RINGS_HAN_THIET,
                                        THVD_SLAM_RADIUS * 1.06f, 0.34f, 0.88f, false);

                /* Keep fractures low so the rebounding rings stay visible. */
                for (int k = 0; k < 5; k++) {
                    float a = atan2f(c->dir.z, c->dir.x) + (float)k * (2.0f * PI / 5.0f) + 0.3141f;
                    Vector3 wDir = { cosf(a), 0.0f, sinf(a) };
                    Vector3 wEnd = Vector3Add(imp, Vector3Scale(wDir, THVD_SLAM_RADIUS));
                    VFX_SeismicWaveConfig sw = VFX_SeismicWave_DefaultConfig();
                    VFX_SeismicWave_ApplyPreset(&sw, VFX_SEISMIC_PRESET_JAGGED_FRACTURE);
                    sw.travelSpeed    = 11.0f;
                    sw.waveWidth      = 0.85f;
                    sw.waveAmplitude  = 0.14f;
                    sw.slabCount      = 4;
                    sw.slabRadius     = 0.19f;
                    sw.packetLength   = 2.2f;
                    sw.impactBurst    = false;
                    sw.terminalPillar = false;
                    sw.emitFissure    = false;
                    sw.emitDebris     = false;
                    /* All five crests originate together. Only the forward one
                     * kicks up dust, leaving the character and recall visible. */
                    sw.emitDust       = (k == 0);
                    sw.dustRate       = 3.0f;
                    sw.veinGlow       = 0.0f;
                    VFX_ComposeSeismicWaveEx(imp, wEnd, &sw);
                }
                VFXLight_Spawn((Vector3){ imp.x, imp.y + 0.35f, imp.z },
                               Thvd_ForgeLightColor(true), 3.6f, 0.28f, VFX_PRIORITY_HIGH_ULTIMATE);
                ScreenDistort_Add((Vector3){ imp.x, imp.y + 0.25f, imp.z },
                                  THVD_SLAM_RADIUS, 0.016f, 0.22f, 11.0f);
                Wind_SpawnRadialBlast(imp, THVD_SLAM_RADIUS + 1.0f, 9.5f, 0.28f);
                Audio_PlaySFXAt(SFX_MELEE_HIT, imp);
                Audio_PlaySFXAt(SFX_CLASH, imp);

                /* 0.80s airtime -> v_y = 0.5 * 9.81 * 0.80 = 3.924 m/s; 0.35 slow * 3.86s = 1.35 */
                Thvd_HitEnemiesInRadius(c, imp, THVD_SLAM_RADIUS, -1.0f,
                                        21.0f, 0.0f, 3.86f, 0.0f, 3.924f, 6.0f, false, false, 8, 1.30f);
            }
            break;
        }

        case THVD_BAO_PHA: {
            if (c->stage == 0 && c->elapsed >= THVD_SCATTER_WINDUP) {
                c->stage = 1;
                const Agent *owner = Entity_GetAgent(c->ownerId);
                Vector3 base = (owner && owner->active) ? owner->position : c->origin;
                Vector3 chest = { base.x, base.y + 1.05f, base.z };
                if (c->ringHandle > 0) VFX_TenRings_TriggerBurst(c->ringHandle, chest, 10);
                if (c->ringHandle > 0) VFX_TenRings_TriggerSurge(c->ringHandle);

                VFX_TenRings_SpawnPulse(chest, (Vector3){ 0.0f, 1.0f, 0.0f }, VFX_TEN_RINGS_HOLY,
                                        THVD_SCATTER_RADIUS, 0.32f, 0.92f, false);
                VFXLight_Spawn(chest, Thvd_ForgeLightColor(true), 4.2f, 0.28f, VFX_PRIORITY_HIGH_ULTIMATE);
                ScreenDistort_Add(chest, THVD_SCATTER_RADIUS * 0.92f, 0.018f, 0.24f, 14.0f);
                Wind_SpawnRadialBlast(chest, THVD_SCATTER_RADIUS + 0.8f, 11.0f, 0.30f);
                Audio_PlaySFXAt(SFX_MELEE_HIT, chest);

                Thvd_HitEnemiesInRadius(c, base, THVD_SCATTER_RADIUS, -1.0f,
                                        20.0f, 6.0f, 0.0f, 0.80f, 0.0f, 4.2f, false, true, 10, 1.40f);
            }
            break;
        }

        case THVD_HO_THUAN: {
            const Agent *owner = Entity_GetAgent(c->ownerId);
            if (owner && owner->active && owner->health > 0.0f && c->deflectLeft > 0) {
                CombatDeflectInfo hits[4];
                int blocked = Combat_DeflectProjectilesInRadiusEx(owner->position, THVD_AEGIS_RADIUS,
                                                                  c->ownerId, c->deflectLeft, hits, 4);
                if (blocked > 0) {
                    c->deflectLeft -= blocked;
                    for (int i = 0; i < blocked; i++) {
                        Vector3 dPos = hits[i].pos;
                        Vector3 normal = Thvd_FlatDir(owner->position, dPos);
                        VFX_TenRings_SpawnPulse(dPos, normal, VFX_TEN_RINGS_HOLY,
                                                0.78f, 0.18f, 0.85f, false);
                        if (c->ringHandle > 0) VFX_TenRings_PulseDeflect(c->ringHandle, dPos);
                        VFXLight_Spawn(dPos, Thvd_ForgeLightColor(true), 2.1f, 0.16f, VFX_PRIORITY_LOW);
                        Audio_PlaySFXAt(SFX_CLASH, dPos);
                        Thvd_Impact(c->ringHandle, dPos, normal, 1.0f);
                    }
                }
            }
            break;
        }

        case THVD_NGU_PHONG:
            break;

        default:
            break;
    }

    if (c->elapsed >= c->duration) {
        int owner = c->ownerId;
        Thvd_CleanupCast(c);
        c->active = false;
        Thvd_SyncWornRings(owner);
    }
}

/* Render the same trajectory submitted to Combat, including an early recall. */
static void Thvd_TrackRing(const ThvdProj *p, Vector3 pos, bool returning)
{
    if (p->kind == THVD_PROJ_BARRAGE && p->castRingHandle > 0)
        VFX_TenRings_SetProjectile(p->castRingHandle, p->ringIndex, pos, returning);
}

static void Thvd_UpdateProjectiles(ThvdProjKind kind, float dt)
{
    const ClashEvent *events = NULL;
    int evCount = Combat_PeekEvents(&events);

    for (int i = 0; i < THVD_MAX_PROJECTILES; i++) {
        ThvdProj *p = &s_projs[i];
        if (!p->active || p->kind != kind) continue;

        int instId = (p->skillIndex >= 0 ? p->skillIndex : 940) * 1000 + p->slotId;
        bool destroyed = false;
        for (int e = 0; e < evCount; e++) {
            const ClashEvent *ev = &events[e];
            if (ev->skillInstanceId == instId &&
                (ev->outcome == CLASH_B_WINS || ev->outcome == CLASH_MUTUAL_DESTROY)) {
                destroyed = true;
                Thvd_TrackRing(p, ev->clashPoint, true);
                Thvd_Impact(p->castRingHandle, ev->clashPoint, p->dir, 1.10f);
                break;
            }
        }
        if (destroyed) {
            p->active = false;
            continue;
        }

        float step = p->speed * dt;
        p->traveled += step;
        float u = Clamp(p->traveled / p->maxDist, 0.0f, 1.0f);
        Vector3 rgt = { p->dir.z, 0.0f, -p->dir.x };
        float sway = (kind == THVD_PROJ_BARRAGE)
            ? sinf(u * 2.0f * PI) * 0.58f * ((p->ringIndex & 1) ? 1.0f : -1.0f)
            : sinf(u * PI) * 0.35f;
        p->pos = Vector3Add(p->origin,
                 Vector3Add(Vector3Scale(p->dir, p->traveled), Vector3Scale(rgt, sway)));

        Thvd_TrackRing(p, p->pos, p->traveled >= p->maxDist);
        Combat_SubmitProjectile(p->ownerId, ELEM_METAL, p->pos, p->radius, 0.0f, 0.0f, instId);

        int ids[16];
        int n = Entity_GetNearbyTargets(p->pos, p->radius + 0.55f, ids, 16);
        for (int k = 0; k < n; k++) {
            int tid = ids[k];
            if (tid == p->ownerId || Thvd_WasHit(p->hitIds, p->hitCount, tid)) continue;
            if (!Entity_CanDamageTarget(p->ownerId, tid)) continue;
            const Agent *tgt = Entity_GetAgent(tid);
            if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

            Thvd_MarkHit(p->hitIds, &p->hitCount, tid);
            if (kind == THVD_PROJ_WHIP) {
                const Agent *caster = Entity_GetAgent(p->ownerId);
                Vector3 pullTo = caster ? caster->position : p->origin;
                Entity_ApplyDamageFrom(tid, p->ownerId, 17.5f, 1.0f, (Vector3){ 0.0f, 0.0f, 0.0f });
                Entity_ApplyPull(tid, pullTo, 4.5f, 0.40f);
                Entity_AddModifier(tid, 0.65f, 1.20f);
                VoHoc_ApplyRingMark(p->ownerId, tid, 1);
                Thvd_Impact(p->castRingHandle, p->pos, p->dir, 1.05f);
            } else {
                /* 5 staggered rings: 3.8 dmg each (19.0 total); silence/bleed/mark once per cast */
                Entity_ApplyDamageFrom(tid, p->ownerId, 3.8f, 1.0f, (Vector3){ 0.0f, 0.0f, 0.0f });
                bool statusApplied = false;
                for (int ci = 0; ci < THVD_MAX_ACTIVE; ci++) {
                    ThvdCastInst *c = &s_casts[ci];
                    if (c->active && c->elapsed < THVD_BARRAGE_STATUS_SECS &&
                        c->ownerId == p->ownerId && c->ringHandle == p->castRingHandle) {
                        if (!Thvd_WasHit(c->statusIds, c->statusCount, tid)) {
                            Thvd_MarkHit(c->statusIds, &c->statusCount, tid);
                            Entity_ApplyStatus(tid, STATUS_BLEED, 6.0f / 3.0f, 3.0f, p->ownerId);
                            Entity_ApplySilence(tid, 1.15f);
                            VoHoc_ApplyRingMark(p->ownerId, tid, 1);
                        }
                        statusApplied = true;
                        break;
                    }
                }
                if (!statusApplied && p->ringIndex == 0) {
                    Entity_ApplyStatus(tid, STATUS_BLEED, 6.0f / 3.0f, 3.0f, p->ownerId);
                    Entity_ApplySilence(tid, 1.15f);
                    VoHoc_ApplyRingMark(p->ownerId, tid, 1);
                }
                Thvd_Impact(p->castRingHandle, p->pos, p->dir, 0.85f);
            }
        }

        if (p->traveled >= p->maxDist) {
            p->active = false;
        }
    }
}

void Thvd_Update(ThvdMove move, float dt)
{
    if (dt <= 0.0f) return;
    for (int i = 0; i < THVD_MAX_ACTIVE; i++) {
        if (s_casts[i].active && s_casts[i].move == move) {
            Thvd_UpdateCast(&s_casts[i], dt);
        }
    }
    if (move == THVD_LONG_TIEN) {
        Thvd_UpdateProjectiles(THVD_PROJ_WHIP, dt);
    } else if (move == THVD_LIEN_HOAN) {
        Thvd_UpdateProjectiles(THVD_PROJ_BARRAGE, dt);
    }
}

void Thvd_Draw(ThvdMove move)
{
    (void)move;
}

bool Thvd_IsProjectileCoiling(void)
{
    return false;
}

int Thvd_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles)
{
    if (!outProjectiles || maxProjectiles <= 0) return 0;
    int out = 0;
    for (int i = 0; i < THVD_MAX_PROJECTILES && out < maxProjectiles; i++) {
        if (!s_projs[i].active) continue;
        outProjectiles[out].position = s_projs[i].pos;
        outProjectiles[out].radius   = s_projs[i].radius;
        outProjectiles[out].active   = true;
        out++;
    }
    return out;
}

void Thvd_DeactivateProjectile(int index)
{
    if (index < 0 || index >= THVD_MAX_PROJECTILES) return;
    if (s_projs[index].active) Thvd_TrackRing(&s_projs[index], s_projs[index].pos, true);
    s_projs[index].active = false;
}
