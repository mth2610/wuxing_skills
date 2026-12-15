#ifndef LFKP_DIEP_ANH_LIEN_THICH_SKILL_H
#define LFKP_DIEP_ANH_LIEN_THICH_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/lang_phong_kiem_phap/lang_phong_kiem_phap.h"

void InitLfkpDiepAnhLienThichSkill(int width, int height);
void CastLfkpDiepAnhLienThichSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateLfkpDiepAnhLienThichSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawLfkpDiepAnhLienThichSkill(void);
void UnloadLfkpDiepAnhLienThichSkill(void);
bool IsLfkpDiepAnhLienThichSkillCoiling(void);
int  GetLfkpDiepAnhLienThichSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateLfkpDiepAnhLienThichProjectile(int index);

#endif /* LFKP_DIEP_ANH_LIEN_THICH_SKILL_H */
