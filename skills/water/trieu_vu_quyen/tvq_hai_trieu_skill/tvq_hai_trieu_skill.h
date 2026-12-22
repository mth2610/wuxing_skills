#ifndef TVQ_HAI_TRIEU_SKILL_H
#define TVQ_HAI_TRIEU_SKILL_H

#include "skills/skill_manager.h"

void InitTvqHaiTrieuSkill(int width, int height);
void CastTvqHaiTrieuSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvqHaiTrieuSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvqHaiTrieuSkill(void);
void UnloadTvqHaiTrieuSkill(void);
bool IsTvqHaiTrieuSkillCoiling(void);
struct SkillProjectile;
int GetTvqHaiTrieuSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateTvqHaiTrieuProjectile(int index);

#endif
