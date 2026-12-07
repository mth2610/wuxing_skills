#ifndef XDLC_LIET_HOA_XUNG_THIEN_SKILL_H
#define XDLC_LIET_HOA_XUNG_THIEN_SKILL_H

#include "skills/skill_manager.h"

void InitXdlcLietHoaXungThienSkill(int screenWidth, int screenHeight);
void CastXdlcLietHoaXungThienSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateXdlcLietHoaXungThienSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawXdlcLietHoaXungThienSkill(void);
void UnloadXdlcLietHoaXungThienSkill(void);

#endif
