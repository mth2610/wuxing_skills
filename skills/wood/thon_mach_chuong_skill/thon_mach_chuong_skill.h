#ifndef TTC_THON_MACH_CHUONG_SKILL_H
#define TTC_THON_MACH_CHUONG_SKILL_H

#include "skills/skill_manager.h"

void InitTtcThonMachChuongSkill(int screenWidth, int screenHeight);
void CastTtcThonMachChuongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateTtcThonMachChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcThonMachChuongSkill(void);
void UnloadTtcThonMachChuongSkill(void);

#endif
