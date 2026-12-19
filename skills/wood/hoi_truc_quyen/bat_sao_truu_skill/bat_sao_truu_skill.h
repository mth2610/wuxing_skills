#ifndef BAT_SAO_TRUU_SKILL_H
#define BAT_SAO_TRUU_SKILL_H

#include "skills/skill_manager.h"

struct SkillProjectile;
void InitBatSaoTruuSkill(int width, int height);
void CastBatSaoTruuSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateBatSaoTruuSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawBatSaoTruuSkill(void);
void UnloadBatSaoTruuSkill(void);
bool IsBatSaoTruuSkillCoiling(void);
int GetBatSaoTruuSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateBatSaoTruuProjectile(int index);

#endif
