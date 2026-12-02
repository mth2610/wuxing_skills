#ifndef TOI_TAM_CHUONG_H
#define TOI_TAM_CHUONG_H

#include "skills/skill_manager.h"

typedef enum {
    TTC_THON_MACH,
    TTC_DAN_CAN,
    TTC_HOANH_MACH,
    TTC_BE_CAN,
    TTC_DOAN_MACH,
    TTC_HO_TAM,
    TTC_HOI_TUC,
    TTC_MOVE_COUNT
} TtcMove;

#define TTC_SAP_MARK_STACKS 3
#define TTC_SAP_MARK_ROOT_SECS 0.60f

void Ttc_Init(TtcMove move);
void Ttc_Cast(TtcMove move, int agentId, Vector3 start, Vector3 target);
void Ttc_Update(TtcMove move, float dt);
void Ttc_Draw(TtcMove move);
void Ttc_Unload(TtcMove move);
void Ttc_RegisterSelfTest(void);

/* The generated registry discovers the explicit prototypes in each move's header. */
#define TTC_SKILL_CALLBACKS(name, move)                                              \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Ttc_Init(move);                                   \
    }                                                                               \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,                \
                           SkillParams params) {                                     \
        (void)params; Ttc_Cast(move, agentId, start, target);                        \
    }                                                                               \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {         \
        (void)enemyPos; (void)enemyRadius; Ttc_Update(move, dt);                      \
    }                                                                               \
    void Draw##name##Skill(void) { Ttc_Draw(move); }                                 \
    void Unload##name##Skill(void) { Ttc_Unload(move); }

#endif
