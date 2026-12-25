#ifndef KMKP_LAC_DIEP_TRUY_THIEN_SKILL_H
#define KMKP_LAC_DIEP_TRUY_THIEN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/wood/kho_moc_kiem_phap/kho_moc_kiem_phap.h"

void InitKmkpLacDiepTruyThienSkill(int width, int height);
void CastKmkpLacDiepTruyThienSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateKmkpLacDiepTruyThienSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawKmkpLacDiepTruyThienSkill(void);
void UnloadKmkpLacDiepTruyThienSkill(void);
bool IsKmkpLacDiepTruyThienSkillCoiling(void);
int  GetKmkpLacDiepTruyThienSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateKmkpLacDiepTruyThienProjectile(int index);

#endif /* KMKP_LAC_DIEP_TRUY_THIEN_SKILL_H */
