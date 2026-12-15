#ifndef LFKP_TRUY_PHONG_THICH_SKILL_H
#define LFKP_TRUY_PHONG_THICH_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/lang_phong_kiem_phap/lang_phong_kiem_phap.h"

void InitLfkpTruyPhongThichSkill(int width, int height);
void CastLfkpTruyPhongThichSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateLfkpTruyPhongThichSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawLfkpTruyPhongThichSkill(void);
void UnloadLfkpTruyPhongThichSkill(void);
bool IsLfkpTruyPhongThichSkillCoiling(void);
int  GetLfkpTruyPhongThichSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateLfkpTruyPhongThichProjectile(int index);

#endif /* LFKP_TRUY_PHONG_THICH_SKILL_H */
