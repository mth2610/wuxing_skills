#include "skills/earth/tho_thien_cong_phu/tho_thien_cong_phu.h"
#include "audio/audio_system.h"
#include "entities/entities.h"
#include "skills/skill_manager.h"
#include "raymath.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

typedef struct {
    const char *skillName;
    const char *displayName;
    const char *animClip;
    float       castSecs;
    float       range;
    float       damage;
    float       knockback;
    Color       vfxColor;
} TtcpMoveSpec;

static const TtcpMoveSpec kTtcpSpecs[TTCP_MOVE_COUNT] = {
    [TTCP_DON_CUI] = {
        "TTCP_DON_CUI_QUYEN", "Đốn Củi Quyền", "punching",
        0.72f, 2.6f, 16.0f, 1.8f, { 225, 195, 130, 255 }
    },
    [TTCP_DAY_MAI_CHEO] = {
        "TTCP_DAY_MAI_CHEO_CHUONG", "Đẩy Mái Chèo Chưởng", "hook_punch",
        1.05f, 3.4f, 18.0f, 4.2f, { 210, 180, 115, 255 }
    },
    [TTCP_DA_GOC_DAU] = {
        "TTCP_DA_GOC_DAU_CUOC", "Đá Gốc Dâu Cước", "mma_kick",
        1.05f, 2.9f, 19.0f, 2.2f, { 205, 175, 105, 255 }
    },
    [TTCP_PHONG_TRAN_BO] = {
        "TTCP_PHONG_TRAN_BO", "Phong Trần Bộ", "flip_kick",
        1.05f, 4.2f, 20.0f, 3.2f, { 165, 225, 235, 255 }
    },
    [TTCP_LIEN_HOAN_THO] = {
        "TTCP_LIEN_HOAN_THO_QUYEN", "Tảo Địa Quét Cước", "leg_sweep",
        1.35f, 3.4f, 24.0f, 3.0f, { 245, 205, 120, 255 }
    },
    [TTCP_THU_TAN_BAI_DAU] = {
        "TTCP_THU_TAN_BAI_DAU", "Thủ Tấn Bãi Dâu", "wide_arm_spell_casting",
        1.65f, 0.0f, 0.0f, 0.0f, { 195, 165, 110, 255 }
    },
    [TTCP_DUONG_TUC] = {
        "TTCP_DUONG_TUC_KHINH_THAN", "Dưỡng Tức Khinh Thân", "spell_casting",
        1.85f, 0.0f, 0.0f, 0.0f, { 145, 225, 185, 255 }
    },
};

typedef struct {
    bool    active;
    TtcpMove move;
    Vector3 origin;
    Vector3 dir;
    float   timer;
    float   duration;
} TtcpRingVfx;

#define TTCP_MAX_VFX 16
static TtcpRingVfx s_vfx[TTCP_MAX_VFX];
static bool s_moveInited[TTCP_MOVE_COUNT];

static void SpawnRingVfx(TtcpMove move, Vector3 origin, Vector3 dir, float duration)
{
    for (int i = 0; i < TTCP_MAX_VFX; ++i) {
        if (!s_vfx[i].active) {
            s_vfx[i].active = true;
            s_vfx[i].move = move;
            s_vfx[i].origin = origin;
            s_vfx[i].dir = dir;
            s_vfx[i].timer = 0.0f;
            s_vfx[i].duration = duration;
            return;
        }
    }
    s_vfx[0].active = true;
    s_vfx[0].move = move;
    s_vfx[0].origin = origin;
    s_vfx[0].dir = dir;
    s_vfx[0].timer = 0.0f;
    s_vfx[0].duration = duration;
}

void Ttcp_InitMove(TtcpMove move, int width, int height)
{
    (void)width;
    (void)height;
    if (move < 0 || move >= TTCP_MOVE_COUNT) return;
    s_moveInited[move] = true;
    int idx = Skill_GetIndexByName(kTtcpSpecs[move].skillName);
    if (idx >= 0) {
        RegisterSkillCastAnimSeconds(idx, kTtcpSpecs[move].castSecs);
    }
}

void Ttcp_CastMove(TtcpMove move, int agentId, Vector3 startPos, Vector3 targetPos, SkillParams params)
{
    (void)params;
    if (move < 0 || move >= TTCP_MOVE_COUNT) return;
    const TtcpMoveSpec *spec = &kTtcpSpecs[move];
    const Agent *caster = Entity_GetAgent(agentId);
    Vector3 origin = caster ? caster->position : startPos;

    Vector3 dir = Vector3Subtract(targetPos, origin);
    dir.y = 0.0f;
    float len = Vector3Length(dir);
    if (len < 0.001f) {
        float yaw = caster ? caster->facingYaw : 0.0f;
        dir = (Vector3){ sinf(yaw), 0.0f, cosf(yaw) };
    } else {
        dir = Vector3Scale(dir, 1.0f / len);
    }

    Skill_RequestAnim(agentId, spec->animClip, spec->castSecs);
    AddFloatingText((Vector3){ origin.x, origin.y + 1.85f, origin.z },
                    spec->displayName, spec->vfxColor, 15.0f, 0.85f);

    if (move == TTCP_PHONG_TRAN_BO) {
        // Khinh Công forward burst + flying kick
        Entity_Dash(agentId, dir, 13.5f);
    }

    if (move == TTCP_THU_TAN_BAI_DAU) {
        // Support 1 (Key 6): Shield + brief dodge/guard grace
        Entity_ArmDodgeGrace(agentId, 1.25f);
        Entity_Heal(agentId, 8.0f);
        SpawnRingVfx(move, origin, dir, 0.65f);
        return;
    }

    if (move == TTCP_DUONG_TUC) {
        // Support 2 (Key 7): Heal + Mana + Khinh Công speed boost
        Entity_Heal(agentId, 14.0f);
        Entity_RestoreMana(agentId, 20.0f);
        Entity_ApplyAoEBuff(origin, 2.5f, 1.28f, 3.5f, caster ? caster->team : TEAM_ALLY);
        SpawnRingVfx(move, origin, dir, 0.75f);
        return;
    }

    // Strike moves (Keys 1..5): melee hit volume in front of caster
    Vector3 hitCenter = Vector3Add(origin, Vector3Scale(dir, spec->range * 0.55f));
    float hitRadius = spec->range * 0.65f;
    int ids[16];
    int count = Entity_GetNearbyTargets(hitCenter, hitRadius, ids, 16);
    bool landed = false;
    for (int i = 0; i < count; ++i) {
        int tid = ids[i];
        if (tid == agentId) continue;
        const Agent *t = Entity_GetAgent(tid);
        if (!t || !t->active) continue;
        if (caster && t->team == caster->team && !caster->duelFlag) continue;

        Vector3 kb = Vector3Scale(dir, spec->knockback);
        Entity_ApplyDamageFrom(tid, agentId, spec->damage, 1.0f, kb);
        landed = true;
        if (move == TTCP_LIEN_HOAN_THO) {
            Entity_ApplyStun(tid, 0.65f);
        } else if (move == TTCP_DA_GOC_DAU) {
            Entity_ApplyStatus(tid, STATUS_WEAKEN, 0.20f, 2.2f, agentId);
        }
    }
    if (landed) {
        Audio_PlaySFXAt(SFX_MELEE_HIT, hitCenter);
    }
    SpawnRingVfx(move, hitCenter, dir, 0.38f);
}

void Ttcp_UpdateMove(TtcpMove move, float dt, Vector3 enemyPos, float enemyRadius)
{
    (void)enemyPos;
    (void)enemyRadius;
    for (int i = 0; i < TTCP_MAX_VFX; ++i) {
        if (!s_vfx[i].active || s_vfx[i].move != move) continue;
        s_vfx[i].timer += dt;
        if (s_vfx[i].timer >= s_vfx[i].duration) {
            s_vfx[i].active = false;
        }
    }
}

void Ttcp_DrawMove(TtcpMove move)
{
    if (move < 0 || move >= TTCP_MOVE_COUNT) return;
    const TtcpMoveSpec *spec = &kTtcpSpecs[move];
    for (int i = 0; i < TTCP_MAX_VFX; ++i) {
        if (!s_vfx[i].active || s_vfx[i].move != move) continue;
        float t = Clamp(s_vfx[i].timer / s_vfx[i].duration, 0.0f, 1.0f);
        float alpha = (1.0f - t) * 0.65f;
        float rad = (move >= TTCP_THU_TAN_BAI_DAU) ? (0.65f + t * 1.45f) : (0.45f + t * 1.20f);
        Vector3 p = { s_vfx[i].origin.x, s_vfx[i].origin.y + 0.14f, s_vfx[i].origin.z };
        DrawCylinderWiresEx(p, (Vector3){ p.x, p.y + 0.06f, p.z }, rad, rad, 18, ColorAlpha(spec->vfxColor, alpha));
        if (move < TTCP_THU_TAN_BAI_DAU) {
            Vector3 tip = Vector3Add(p, Vector3Scale(s_vfx[i].dir, 0.8f + t * 1.1f));
            DrawLine3D((Vector3){ p.x, p.y + 0.85f, p.z }, (Vector3){ tip.x, tip.y + 0.85f, tip.z },
                       ColorAlpha(spec->vfxColor, alpha));
        }
    }
}

void Ttcp_UnloadMove(TtcpMove move)
{
    if (move < 0 || move >= TTCP_MOVE_COUNT) return;
    s_moveInited[move] = false;
    for (int i = 0; i < TTCP_MAX_VFX; ++i) {
        if (s_vfx[i].move == move) s_vfx[i].active = false;
    }
}
