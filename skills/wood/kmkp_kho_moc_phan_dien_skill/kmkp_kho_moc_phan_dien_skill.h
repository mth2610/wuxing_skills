#ifndef KMKP_KHO_MOC_PHAN_DIEN_SKILL_H
#define KMKP_KHO_MOC_PHAN_DIEN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/wood/kho_moc_kiem_phap/kho_moc_kiem_phap.h"

void InitKmkpKhoMocPhanDienSkill(int width, int height);
void CastKmkpKhoMocPhanDienSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateKmkpKhoMocPhanDienSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawKmkpKhoMocPhanDienSkill(void);
void UnloadKmkpKhoMocPhanDienSkill(void);
bool IsKmkpKhoMocPhanDienSkillCoiling(void);
int  GetKmkpKhoMocPhanDienSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateKmkpKhoMocPhanDienProjectile(int index);

#endif /* KMKP_KHO_MOC_PHAN_DIEN_SKILL_H */
