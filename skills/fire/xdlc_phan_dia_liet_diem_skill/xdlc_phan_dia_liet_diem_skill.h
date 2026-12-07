#ifndef XDLC_PHAN_DIA_LIET_DIEM_SKILL_H
#define XDLC_PHAN_DIA_LIET_DIEM_SKILL_H

#include "skills/skill_manager.h"

void InitXdlcPhanDiaLietDiemSkill(int screenWidth, int screenHeight);
void CastXdlcPhanDiaLietDiemSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateXdlcPhanDiaLietDiemSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawXdlcPhanDiaLietDiemSkill(void);
void UnloadXdlcPhanDiaLietDiemSkill(void);

#endif
