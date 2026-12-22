#ifndef TVQ_DAN_LUU_SKILL_H
#define TVQ_DAN_LUU_SKILL_H

#include "skills/skill_manager.h"

void InitTvqDanLuuSkill(int width, int height);
void CastTvqDanLuuSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvqDanLuuSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvqDanLuuSkill(void);
void UnloadTvqDanLuuSkill(void);
bool IsTvqDanLuuSkillCoiling(void);
struct SkillProjectile;
int GetTvqDanLuuSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateTvqDanLuuProjectile(int index);

#endif
