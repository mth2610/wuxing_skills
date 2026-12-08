#ifndef TVKP_HAN_MANG_TIET_ANH_SKILL_H
#define TVKP_HAN_MANG_TIET_ANH_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"

void InitTvkpHanMangTietAnhSkill(int width, int height);
void CastTvkpHanMangTietAnhSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvkpHanMangTietAnhSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvkpHanMangTietAnhSkill(void);
void UnloadTvkpHanMangTietAnhSkill(void);
bool IsTvkpHanMangTietAnhSkillCoiling(void);
int  GetTvkpHanMangTietAnhSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateTvkpHanMangTietAnhProjectile(int index);

#endif /* TVKP_HAN_MANG_TIET_ANH_SKILL_H */
