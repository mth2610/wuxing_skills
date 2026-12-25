#ifndef KMKP_LAO_CHI_XUYEN_TAM_SKILL_H
#define KMKP_LAO_CHI_XUYEN_TAM_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/wood/kho_moc_kiem_phap/kho_moc_kiem_phap.h"

void InitKmkpLaoChiXuyenTamSkill(int width, int height);
void CastKmkpLaoChiXuyenTamSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateKmkpLaoChiXuyenTamSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawKmkpLaoChiXuyenTamSkill(void);
void UnloadKmkpLaoChiXuyenTamSkill(void);
bool IsKmkpLaoChiXuyenTamSkillCoiling(void);
int  GetKmkpLaoChiXuyenTamSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateKmkpLaoChiXuyenTamProjectile(int index);

#endif /* KMKP_LAO_CHI_XUYEN_TAM_SKILL_H */
