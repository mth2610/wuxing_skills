#ifndef TVKP_BANG_LUAN_TOA_DIA_SKILL_H
#define TVKP_BANG_LUAN_TOA_DIA_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"

void InitTvkpBangLuanToaDiaSkill(int width, int height);
void CastTvkpBangLuanToaDiaSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvkpBangLuanToaDiaSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvkpBangLuanToaDiaSkill(void);
void UnloadTvkpBangLuanToaDiaSkill(void);
bool IsTvkpBangLuanToaDiaSkillCoiling(void);
int  GetTvkpBangLuanToaDiaSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateTvkpBangLuanToaDiaProjectile(int index);

#endif /* TVKP_BANG_LUAN_TOA_DIA_SKILL_H */
