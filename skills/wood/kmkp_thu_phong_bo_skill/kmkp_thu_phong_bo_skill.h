#ifndef KMKP_THU_PHONG_BO_SKILL_H
#define KMKP_THU_PHONG_BO_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/wood/kho_moc_kiem_phap/kho_moc_kiem_phap.h"

void InitKmkpThuPhongBoSkill(int width, int height);
void CastKmkpThuPhongBoSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateKmkpThuPhongBoSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawKmkpThuPhongBoSkill(void);
void UnloadKmkpThuPhongBoSkill(void);
bool IsKmkpThuPhongBoSkillCoiling(void);
int  GetKmkpThuPhongBoSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateKmkpThuPhongBoProjectile(int index);

#endif /* KMKP_THU_PHONG_BO_SKILL_H */
