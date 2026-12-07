#ifndef NDTC_THIEM_THU_PHE_TAM_SKILL_H
#define NDTC_THIEM_THU_PHE_TAM_SKILL_H

#include "skills/skill_manager.h"

void InitNdtcThiemThuPheTamSkill(int screenWidth, int screenHeight);
void CastNdtcThiemThuPheTamSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateNdtcThiemThuPheTamSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNdtcThiemThuPheTamSkill(void);
void UnloadNdtcThiemThuPheTamSkill(void);

#endif
