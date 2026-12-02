#ifndef TTC_HOANH_MACH_CHUONG_SKILL_H
#define TTC_HOANH_MACH_CHUONG_SKILL_H

#include "skills/skill_manager.h"

void InitTtcHoanhMachChuongSkill(int screenWidth, int screenHeight);
void CastTtcHoanhMachChuongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateTtcHoanhMachChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcHoanhMachChuongSkill(void);
void UnloadTtcHoanhMachChuongSkill(void);

#endif
