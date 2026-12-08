#ifndef TVKP_TAP_TUYET_LUOC_ANH_SKILL_H
#define TVKP_TAP_TUYET_LUOC_ANH_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"

void InitTvkpTapTuyetLuocAnhSkill(int width, int height);
void CastTvkpTapTuyetLuocAnhSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvkpTapTuyetLuocAnhSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvkpTapTuyetLuocAnhSkill(void);
void UnloadTvkpTapTuyetLuocAnhSkill(void);
bool IsTvkpTapTuyetLuocAnhSkillCoiling(void);
int  GetTvkpTapTuyetLuocAnhSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateTvkpTapTuyetLuocAnhProjectile(int index);

#endif /* TVKP_TAP_TUYET_LUOC_ANH_SKILL_H */
