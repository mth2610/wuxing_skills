#ifndef DOT_TRUC_CHI_SKILL_H
#define DOT_TRUC_CHI_SKILL_H

#include "skills/skill_manager.h"

struct SkillProjectile;
void InitDotTrucChiSkill(int width, int height);
void CastDotTrucChiSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateDotTrucChiSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawDotTrucChiSkill(void);
void UnloadDotTrucChiSkill(void);
bool IsDotTrucChiSkillCoiling(void);
int GetDotTrucChiSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateDotTrucChiProjectile(int index);

#endif
