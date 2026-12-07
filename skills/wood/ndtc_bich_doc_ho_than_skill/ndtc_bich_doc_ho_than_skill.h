#ifndef NDTC_BICH_DOC_HO_THAN_SKILL_H
#define NDTC_BICH_DOC_HO_THAN_SKILL_H

#include "skills/skill_manager.h"

void InitNdtcBichDocHoThanSkill(int screenWidth, int screenHeight);
void CastNdtcBichDocHoThanSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateNdtcBichDocHoThanSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNdtcBichDocHoThanSkill(void);
void UnloadNdtcBichDocHoThanSkill(void);

#endif
