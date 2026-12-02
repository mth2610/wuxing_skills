#ifndef TTC_DUONG_CAN_HOI_TUC_SKILL_H
#define TTC_DUONG_CAN_HOI_TUC_SKILL_H

#include "skills/skill_manager.h"

void InitTtcDuongCanHoiTucSkill(int screenWidth, int screenHeight);
void CastTtcDuongCanHoiTucSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateTtcDuongCanHoiTucSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcDuongCanHoiTucSkill(void);
void UnloadTtcDuongCanHoiTucSkill(void);

#endif
