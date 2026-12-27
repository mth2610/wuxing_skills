#ifndef HBCP_DIEM_SUONG_SKILL_H
#define HBCP_DIEM_SUONG_SKILL_H

#include "skills/skill_manager.h"

void InitHbcpDiemSuongSkill(int width, int height);
void CastHbcpDiemSuongSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateHbcpDiemSuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawHbcpDiemSuongSkill(void);
void UnloadHbcpDiemSuongSkill(void);
bool IsHbcpDiemSuongSkillCoiling(void);
struct SkillProjectile;
int GetHbcpDiemSuongSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateHbcpDiemSuongProjectile(int index);

#endif
