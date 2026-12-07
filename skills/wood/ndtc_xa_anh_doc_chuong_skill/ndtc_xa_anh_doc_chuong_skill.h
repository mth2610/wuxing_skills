#ifndef NDTC_XA_ANH_DOC_CHUONG_SKILL_H
#define NDTC_XA_ANH_DOC_CHUONG_SKILL_H

#include "skills/skill_manager.h"

void InitNdtcXaAnhDocChuongSkill(int screenWidth, int screenHeight);
void CastNdtcXaAnhDocChuongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateNdtcXaAnhDocChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNdtcXaAnhDocChuongSkill(void);
void UnloadNdtcXaAnhDocChuongSkill(void);

#endif
