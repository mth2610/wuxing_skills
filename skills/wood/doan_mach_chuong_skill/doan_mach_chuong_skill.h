#ifndef TTC_DOAN_MACH_CHUONG_SKILL_H
#define TTC_DOAN_MACH_CHUONG_SKILL_H

#include "skills/skill_manager.h"

void InitTtcDoanMachChuongSkill(int screenWidth, int screenHeight);
void CastTtcDoanMachChuongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateTtcDoanMachChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcDoanMachChuongSkill(void);
void UnloadTtcDoanMachChuongSkill(void);

#endif
