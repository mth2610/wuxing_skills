#ifndef TVQ_HOI_LAN_SKILL_H
#define TVQ_HOI_LAN_SKILL_H

#include "skills/skill_manager.h"

void InitTvqHoiLanSkill(int width, int height);
void CastTvqHoiLanSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvqHoiLanSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvqHoiLanSkill(void);
void UnloadTvqHoiLanSkill(void);
bool IsTvqHoiLanSkillCoiling(void);
struct SkillProjectile;
int GetTvqHoiLanSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateTvqHoiLanProjectile(int index);

#endif
