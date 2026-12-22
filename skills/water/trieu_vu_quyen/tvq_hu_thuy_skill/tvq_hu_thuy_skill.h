#ifndef TVQ_HU_THUY_SKILL_H
#define TVQ_HU_THUY_SKILL_H

#include "skills/skill_manager.h"

void InitTvqHuThuySkill(int width, int height);
void CastTvqHuThuySkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvqHuThuySkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvqHuThuySkill(void);
void UnloadTvqHuThuySkill(void);
bool IsTvqHuThuySkillCoiling(void);
struct SkillProjectile;
int GetTvqHuThuySkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateTvqHuThuyProjectile(int index);

#endif
