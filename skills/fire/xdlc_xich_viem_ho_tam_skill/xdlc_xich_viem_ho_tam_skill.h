#ifndef XDLC_XICH_VIEM_HO_TAM_SKILL_H
#define XDLC_XICH_VIEM_HO_TAM_SKILL_H

#include "skills/skill_manager.h"

void InitXdlcXichViemHoTamSkill(int screenWidth, int screenHeight);
void CastXdlcXichViemHoTamSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateXdlcXichViemHoTamSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawXdlcXichViemHoTamSkill(void);
void UnloadXdlcXichViemHoTamSkill(void);

#endif
