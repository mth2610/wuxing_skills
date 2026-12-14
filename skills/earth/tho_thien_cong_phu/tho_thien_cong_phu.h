#ifndef SKILLS_EARTH_THO_THIEN_CONG_PHU_H
#define SKILLS_EARTH_THO_THIEN_CONG_PHU_H

#include "raylib.h"
#include "skills/skill_manager.h"

typedef enum {
    TTCP_DON_CUI = 0,       /* Phím 1: Đốn Củi Quyền (punch_combo / cross_punch) */
    TTCP_DAY_MAI_CHEO,      /* Phím 2: Đẩy Mái Chèo Chưởng (standing_1h_magic_attack_01) */
    TTCP_DA_GOC_DAU,        /* Phím 3: Đá Gốc Dâu Cước (roundhouse_kick / mma_kick) */
    TTCP_PHONG_TRAN_BO,     /* Phím 4: Phong Trần Bộ — Khinh Công Đột Kích (flying_kick) */
    TTCP_LIEN_HOAN_THO,     /* Phím 5: Liên Hoàn Thô Quyền (flying_knee_punch_combo) */
    TTCP_THU_TAN_BAI_DAU,   /* Phím 6: Thủ Tấn Bãi Dâu — Hộ Thuẫn & Đỡ Đòn (Trợ) */
    TTCP_DUONG_TUC,         /* Phím 7: Dưỡng Tức Khinh Thân — Hồi Máu/Nội Lực/Khinh Công (Trợ) */
    TTCP_MOVE_COUNT
} TtcpMove;

void Ttcp_InitMove(TtcpMove move, int width, int height);
void Ttcp_CastMove(TtcpMove move, int agentId, Vector3 startPos, Vector3 targetPos, SkillParams params);
void Ttcp_UpdateMove(TtcpMove move, float dt, Vector3 enemyPos, float enemyRadius);
void Ttcp_DrawMove(TtcpMove move);
void Ttcp_UnloadMove(TtcpMove move);

#define TTCP_SKILL_CALLBACKS(Prefix, MoveEnum)                                                         \
    void Init##Prefix##Skill(int width, int height) { Ttcp_InitMove((MoveEnum), width, height); }      \
    void Cast##Prefix##Skill(int agentId, Vector3 start, Vector3 target, SkillParams params) {         \
        Ttcp_CastMove((MoveEnum), agentId, start, target, params);                                     \
    }                                                                                                  \
    void Update##Prefix##Skill(float dt, Vector3 enemyPos, float enemyRadius) {                        \
        Ttcp_UpdateMove((MoveEnum), dt, enemyPos, enemyRadius);                                        \
    }                                                                                                  \
    void Draw##Prefix##Skill(void) { Ttcp_DrawMove((MoveEnum)); }                                      \
    void Unload##Prefix##Skill(void) { Ttcp_UnloadMove((MoveEnum)); }

#endif /* SKILLS_EARTH_THO_THIEN_CONG_PHU_H */
