#ifndef XDLC_DUONG_VIEM_TU_KHI_SKILL_H
#define XDLC_DUONG_VIEM_TU_KHI_SKILL_H

#include "skills/skill_manager.h"

void InitXdlcDuongViemTuKhiSkill(int screenWidth, int screenHeight);
void CastXdlcDuongViemTuKhiSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateXdlcDuongViemTuKhiSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawXdlcDuongViemTuKhiSkill(void);
void UnloadXdlcDuongViemTuKhiSkill(void);

#endif
