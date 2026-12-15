#ifndef LFKP_NGU_PHONG_BO_SKILL_H
#define LFKP_NGU_PHONG_BO_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/lang_phong_kiem_phap/lang_phong_kiem_phap.h"

void InitLfkpNguPhongBoSkill(int width, int height);
void CastLfkpNguPhongBoSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateLfkpNguPhongBoSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawLfkpNguPhongBoSkill(void);
void UnloadLfkpNguPhongBoSkill(void);
bool IsLfkpNguPhongBoSkillCoiling(void);
int  GetLfkpNguPhongBoSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateLfkpNguPhongBoProjectile(int index);

#endif /* LFKP_NGU_PHONG_BO_SKILL_H */
