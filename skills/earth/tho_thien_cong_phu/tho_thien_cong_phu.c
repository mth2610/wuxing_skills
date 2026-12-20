#include "skills/earth/tho_thien_cong_phu/tho_thien_cong_phu.h"
#include "audio/audio_system.h"
#include "core/composition/visual_composer.h"
#include "entities/entities.h"
#include "raymath.h"
#include "skills/skill_manager.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *skillName;
    const char *displayName;
    const char *animClip;
    float       castSecs;
    float       range;
    float       damage;
    float       knockback;
    float       dustScale;
    Color       vfxColor;
} TtcpMoveSpec;

static const TtcpMoveSpec kTtcpSpecs[TTCP_MOVE_COUNT] = {
    [TTCP_DON_CUI] = {
        "TTCP_DON_CUI_QUYEN", "Đốn Củi Quyền", "punching",
        0.72f, 2.6f, 16.0f, 1.8f, 0.85f, { 225, 195, 130, 255 }
    },
    [TTCP_DAY_MAI_CHEO] = {
        "TTCP_DAY_MAI_CHEO_CHUONG", "Đẩy Mái Chèo Chưởng", "hook_punch",
        1.05f, 3.4f, 18.0f, 4.2f, 1.00f, { 210, 180, 115, 255 }
    },
    [TTCP_DA_GOC_DAU] = {
        "TTCP_DA_GOC_DAU_CUOC", "Đá Gốc Dâu Cước", "mma_kick",
        1.05f, 2.9f, 19.0f, 2.2f, 0.95f, { 205, 175, 105, 255 }
    },
    [TTCP_PHONG_TRAN_BO] = {
        "TTCP_PHONG_TRAN_BO", "Phong Trần Bộ", "flip_kick",
        1.05f, 4.2f, 20.0f, 3.2f, 1.15f, { 200, 195, 160, 255 }
    },
    [TTCP_LIEN_HOAN_THO] = {
        "TTCP_LIEN_HOAN_THO_QUYEN", "Tảo Địa Quét Cước", "leg_sweep",
        1.35f, 3.4f, 24.0f, 3.0f, 1.25f, { 235, 200, 125, 255 }
    },
    [TTCP_THU_TAN_BAI_DAU] = {
        "TTCP_THU_TAN_BAI_DAU", "Thủ Tấn Bãi Dâu", "wide_arm_spell_casting",
        1.65f, 0.0f, 0.0f, 0.0f, 1.05f, { 195, 165, 110, 255 }
    },
    [TTCP_DUONG_TUC] = {
        "TTCP_DUONG_TUC_KHINH_THAN", "Dưỡng Tức Khinh Thân", "spell_casting",
        1.85f, 0.0f, 0.0f, 0.0f, 1.15f, { 185, 205, 170, 255 }
    },
};

static float s_stanceTimeLeft[MAX_AGENTS];
static bool  s_moveInited[TTCP_MOVE_COUNT];

bool Ttcp_IsActive(int agentId)
{
    return agentId >= 0 && agentId < MAX_AGENTS && s_stanceTimeLeft[agentId] > 0.0f;
}

void Ttcp_ResetState(void)
{
    memset(s_stanceTimeLeft, 0, sizeof(s_stanceTimeLeft));
}

void Ttcp_InitMove(TtcpMove move, int width, int height)
{
    (void)width;
    (void)height;
    if (move < 0 || move >= TTCP_MOVE_COUNT) return;
    s_moveInited[move] = true;
    int idx = Skill_GetIndexByName(kTtcpSpecs[move].skillName);
    if (idx >= 0) {
        /* Raw physical starter kung-fu: always costs 0 mana. */
        RegisterSkillManaCost(idx, 0.0f);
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
    bool replay = SkillManager_IsFreeCast();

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
    if (agentId >= 0 && agentId < MAX_AGENTS) {
        s_stanceTimeLeft[agentId] = fmaxf(s_stanceTimeLeft[agentId], spec->castSecs);
    }
    AddFloatingText((Vector3){ origin.x, origin.y + 1.85f, origin.z },
                    spec->displayName, spec->vfxColor, 15.0f, 0.85f);

    float groundY = VFX_GroundHeightFromMap(origin.x, origin.z, NULL) + 0.04f;
    Vector3 groundPt = { origin.x, groundY, origin.z };

    if (move == TTCP_PHONG_TRAN_BO && !replay) {
        Entity_Dash(agentId, dir, 13.5f);
    }

    if (move == TTCP_THU_TAN_BAI_DAU) {
        if (!replay) {
            Entity_ArmDodgeGrace(agentId, 1.25f);
            Entity_Heal(agentId, 8.0f);
        }
        VFX_ComposeGroundDustRing(groundPt, VC_MAT_EARTH, 1.05f, 0.45f);
        return;
    }

    if (move == TTCP_DUONG_TUC) {
        if (!replay) {
            Entity_Heal(agentId, 14.0f);
            Entity_RestoreMana(agentId, 20.0f);
            Entity_ApplyAoEBuff(origin, 2.5f, 1.28f, 3.5f, caster ? caster->team : TEAM_ALLY);
        }
        VFX_ComposeGroundDustRing(groundPt, VC_MAT_EARTH, 1.15f, 0.50f);
        return;
    }

    /* Raw physical strike: neutral dust feedback, zero elemental energy. */
    Vector3 hitCenter = Vector3Add(origin, Vector3Scale(dir, spec->range * 0.55f));
    Vector3 dustPt = { hitCenter.x, groundY, hitCenter.z };
    VFX_ComposeGroundDustRing(dustPt, VC_MAT_EARTH, 0.90f * spec->dustScale, 0.40f);
    VFX_ComposeImpactDustVariant(dustPt, VC_MAT_EARTH, 0.78f * spec->dustScale, 0.38f,
                                 VFX_IMPACT_DUST_VARIANT_DUST_PUFF);
    if (replay) return;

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
}

void Ttcp_UpdateMove(TtcpMove move, float dt, Vector3 enemyPos, float enemyRadius)
{
    (void)enemyPos;
    (void)enemyRadius;
    if (move != TTCP_DON_CUI || dt <= 0.0f) return;
    for (int id = 0; id < MAX_AGENTS; ++id) {
        if (s_stanceTimeLeft[id] > 0.0f) {
            s_stanceTimeLeft[id] = fmaxf(0.0f, s_stanceTimeLeft[id] - dt);
        }
    }
}

void Ttcp_DrawMove(TtcpMove move)
{
    (void)move;
}

void Ttcp_UnloadMove(TtcpMove move)
{
    if (move < 0 || move >= TTCP_MOVE_COUNT) return;
    s_moveInited[move] = false;
    bool anyLeft = false;
    for (int i = 0; i < TTCP_MOVE_COUNT; ++i) {
        if (s_moveInited[i]) { anyLeft = true; break; }
    }
    if (!anyLeft) Ttcp_ResetState();
}
