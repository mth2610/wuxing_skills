#ifndef TVQ_XUYEN_HA_SKILL_H
#define TVQ_XUYEN_HA_SKILL_H

#include "skills/skill_manager.h"

void InitTvqXuyenHaSkill(int width, int height);
void CastTvqXuyenHaSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvqXuyenHaSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvqXuyenHaSkill(void);
void UnloadTvqXuyenHaSkill(void);
bool IsTvqXuyenHaSkillCoiling(void);
struct SkillProjectile;
int GetTvqXuyenHaSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateTvqXuyenHaProjectile(int index);

#endif
