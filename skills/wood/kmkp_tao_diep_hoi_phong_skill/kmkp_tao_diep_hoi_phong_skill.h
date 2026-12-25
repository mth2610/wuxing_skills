#ifndef KMKP_TAO_DIEP_HOI_PHONG_SKILL_H
#define KMKP_TAO_DIEP_HOI_PHONG_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/wood/kho_moc_kiem_phap/kho_moc_kiem_phap.h"

void InitKmkpTaoDiepHoiPhongSkill(int width, int height);
void CastKmkpTaoDiepHoiPhongSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateKmkpTaoDiepHoiPhongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawKmkpTaoDiepHoiPhongSkill(void);
void UnloadKmkpTaoDiepHoiPhongSkill(void);
bool IsKmkpTaoDiepHoiPhongSkillCoiling(void);
int  GetKmkpTaoDiepHoiPhongSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateKmkpTaoDiepHoiPhongProjectile(int index);

#endif /* KMKP_TAO_DIEP_HOI_PHONG_SKILL_H */
