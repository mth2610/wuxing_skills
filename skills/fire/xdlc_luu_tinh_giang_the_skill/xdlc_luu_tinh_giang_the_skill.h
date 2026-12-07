#ifndef XDLC_LUU_TINH_GIANG_THE_SKILL_H
#define XDLC_LUU_TINH_GIANG_THE_SKILL_H

#include "skills/skill_manager.h"

void InitXdlcLuuTinhGiangTheSkill(int screenWidth, int screenHeight);
void CastXdlcLuuTinhGiangTheSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateXdlcLuuTinhGiangTheSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawXdlcLuuTinhGiangTheSkill(void);
void UnloadXdlcLuuTinhGiangTheSkill(void);

#endif
