#ifndef HBCP_TUYET_TAN_HOI_XUAN_SKILL_H
#define HBCP_TUYET_TAN_HOI_XUAN_SKILL_H

#include "skills/skill_manager.h"

void InitHbcpTuyetTanHoiXuanSkill(int width, int height);
void CastHbcpTuyetTanHoiXuanSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateHbcpTuyetTanHoiXuanSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawHbcpTuyetTanHoiXuanSkill(void);
void UnloadHbcpTuyetTanHoiXuanSkill(void);
bool IsHbcpTuyetTanHoiXuanSkillCoiling(void);
struct SkillProjectile;
int GetHbcpTuyetTanHoiXuanSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateHbcpTuyetTanHoiXuanProjectile(int index);

#endif
