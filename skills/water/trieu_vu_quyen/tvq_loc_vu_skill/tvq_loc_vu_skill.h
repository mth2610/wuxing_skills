#ifndef TVQ_LOC_VU_SKILL_H
#define TVQ_LOC_VU_SKILL_H

#include "skills/skill_manager.h"

void InitTvqLocVuSkill(int width, int height);
void CastTvqLocVuSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvqLocVuSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvqLocVuSkill(void);
void UnloadTvqLocVuSkill(void);
bool IsTvqLocVuSkillCoiling(void);
struct SkillProjectile;
int GetTvqLocVuSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateTvqLocVuProjectile(int index);

#endif
