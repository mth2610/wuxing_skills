#ifndef THOAT_TROC_BO_SKILL_H
#define THOAT_TROC_BO_SKILL_H

#include "skills/skill_manager.h"

struct SkillProjectile;
void InitThoatTrocBoSkill(int width, int height);
void CastThoatTrocBoSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateThoatTrocBoSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawThoatTrocBoSkill(void);
void UnloadThoatTrocBoSkill(void);
bool IsThoatTrocBoSkillCoiling(void);
int GetThoatTrocBoSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateThoatTrocBoProjectile(int index);

#endif
