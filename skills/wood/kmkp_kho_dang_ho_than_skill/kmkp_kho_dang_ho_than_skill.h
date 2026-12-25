#ifndef KMKP_KHO_DANG_HO_THAN_SKILL_H
#define KMKP_KHO_DANG_HO_THAN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/wood/kho_moc_kiem_phap/kho_moc_kiem_phap.h"

void InitKmkpKhoDangHoThanSkill(int width, int height);
void CastKmkpKhoDangHoThanSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateKmkpKhoDangHoThanSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawKmkpKhoDangHoThanSkill(void);
void UnloadKmkpKhoDangHoThanSkill(void);
bool IsKmkpKhoDangHoThanSkillCoiling(void);
int  GetKmkpKhoDangHoThanSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateKmkpKhoDangHoThanProjectile(int index);

#endif /* KMKP_KHO_DANG_HO_THAN_SKILL_H */
