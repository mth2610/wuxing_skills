#ifndef NDTC_HAT_VI_QUET_DOC_CHUONG_SKILL_H
#define NDTC_HAT_VI_QUET_DOC_CHUONG_SKILL_H

#include "skills/skill_manager.h"

void InitNdtcHatViQuetDocChuongSkill(int screenWidth, int screenHeight);
void CastNdtcHatViQuetDocChuongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateNdtcHatViQuetDocChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNdtcHatViQuetDocChuongSkill(void);
void UnloadNdtcHatViQuetDocChuongSkill(void);

#endif
