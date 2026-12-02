#ifndef TTC_THU_MACH_HO_TAM_SKILL_H
#define TTC_THU_MACH_HO_TAM_SKILL_H

#include "skills/skill_manager.h"

void InitTtcThuMachHoTamSkill(int screenWidth, int screenHeight);
void CastTtcThuMachHoTamSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateTtcThuMachHoTamSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcThuMachHoTamSkill(void);
void UnloadTtcThuMachHoTamSkill(void);

#endif
