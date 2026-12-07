#ifndef NDTC_THANH_LINH_TAN_DOC_SKILL_H
#define NDTC_THANH_LINH_TAN_DOC_SKILL_H

#include "skills/skill_manager.h"

void InitNdtcThanhLinhTanDocSkill(int screenWidth, int screenHeight);
void CastNdtcThanhLinhTanDocSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateNdtcThanhLinhTanDocSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNdtcThanhLinhTanDocSkill(void);
void UnloadNdtcThanhLinhTanDocSkill(void);

#endif
