#ifndef TTC_BE_CAN_CHUONG_SKILL_H
#define TTC_BE_CAN_CHUONG_SKILL_H

#include "skills/skill_manager.h"

void InitTtcBeCanChuongSkill(int screenWidth, int screenHeight);
void CastTtcBeCanChuongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateTtcBeCanChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcBeCanChuongSkill(void);
void UnloadTtcBeCanChuongSkill(void);

#endif
