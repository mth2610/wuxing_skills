#ifndef XDLC_HOA_VAN_PHAN_CHUONG_SKILL_H
#define XDLC_HOA_VAN_PHAN_CHUONG_SKILL_H

#include "skills/skill_manager.h"

void InitXdlcHoaVanPhanChuongSkill(int screenWidth, int screenHeight);
void CastXdlcHoaVanPhanChuongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateXdlcHoaVanPhanChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawXdlcHoaVanPhanChuongSkill(void);
void UnloadXdlcHoaVanPhanChuongSkill(void);

#endif
