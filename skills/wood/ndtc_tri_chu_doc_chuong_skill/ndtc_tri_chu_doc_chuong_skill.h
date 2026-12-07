#ifndef NDTC_TRI_CHU_DOC_CHUONG_SKILL_H
#define NDTC_TRI_CHU_DOC_CHUONG_SKILL_H

#include "skills/skill_manager.h"

void InitNdtcTriChuDocChuongSkill(int screenWidth, int screenHeight);
void CastNdtcTriChuDocChuongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateNdtcTriChuDocChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNdtcTriChuDocChuongSkill(void);
void UnloadNdtcTriChuDocChuongSkill(void);

#endif
