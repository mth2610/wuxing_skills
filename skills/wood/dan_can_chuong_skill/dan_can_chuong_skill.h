#ifndef TTC_DAN_CAN_CHUONG_SKILL_H
#define TTC_DAN_CAN_CHUONG_SKILL_H

#include "skills/skill_manager.h"

void InitTtcDanCanChuongSkill(int screenWidth, int screenHeight);
void CastTtcDanCanChuongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateTtcDanCanChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcDanCanChuongSkill(void);
void UnloadTtcDanCanChuongSkill(void);

#endif
