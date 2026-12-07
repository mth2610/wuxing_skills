#ifndef XDLC_XICH_DUONG_DIEM_CHUONG_SKILL_H
#define XDLC_XICH_DUONG_DIEM_CHUONG_SKILL_H

#include "skills/skill_manager.h"

void InitXdlcXichDuongDiemChuongSkill(int screenWidth, int screenHeight);
void CastXdlcXichDuongDiemChuongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateXdlcXichDuongDiemChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawXdlcXichDuongDiemChuongSkill(void);
void UnloadXdlcXichDuongDiemChuongSkill(void);

#endif
