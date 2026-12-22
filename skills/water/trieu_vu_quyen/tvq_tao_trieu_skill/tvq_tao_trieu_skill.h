#ifndef TVQ_TAO_TRIEU_SKILL_H
#define TVQ_TAO_TRIEU_SKILL_H

#include "skills/skill_manager.h"

void InitTvqTaoTrieuSkill(int width, int height);
void CastTvqTaoTrieuSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvqTaoTrieuSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvqTaoTrieuSkill(void);
void UnloadTvqTaoTrieuSkill(void);
bool IsTvqTaoTrieuSkillCoiling(void);
struct SkillProjectile;
int GetTvqTaoTrieuSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateTvqTaoTrieuProjectile(int index);

#endif
