#ifndef KMKP_LAC_DIEP_TU_PHUONG_SKILL_H
#define KMKP_LAC_DIEP_TU_PHUONG_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/wood/kho_moc_kiem_phap/kho_moc_kiem_phap.h"

void InitKmkpLacDiepTuPhuongSkill(int width, int height);
void CastKmkpLacDiepTuPhuongSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateKmkpLacDiepTuPhuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawKmkpLacDiepTuPhuongSkill(void);
void UnloadKmkpLacDiepTuPhuongSkill(void);
bool IsKmkpLacDiepTuPhuongSkillCoiling(void);
int  GetKmkpLacDiepTuPhuongSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateKmkpLacDiepTuPhuongProjectile(int index);

#endif /* KMKP_LAC_DIEP_TU_PHUONG_SKILL_H */
