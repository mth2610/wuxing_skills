#ifndef HBCP_BANG_HA_HOP_AN_SKILL_H
#define HBCP_BANG_HA_HOP_AN_SKILL_H

#include "skills/skill_manager.h"

void InitHbcpBangHaHopAnSkill(int width, int height);
void CastHbcpBangHaHopAnSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateHbcpBangHaHopAnSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawHbcpBangHaHopAnSkill(void);
void UnloadHbcpBangHaHopAnSkill(void);
bool IsHbcpBangHaHopAnSkillCoiling(void);
struct SkillProjectile;
int GetHbcpBangHaHopAnSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateHbcpBangHaHopAnProjectile(int index);

#endif
