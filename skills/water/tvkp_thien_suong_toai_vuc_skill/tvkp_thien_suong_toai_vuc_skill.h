#ifndef TVKP_THIEN_SUONG_TOAI_VUC_SKILL_H
#define TVKP_THIEN_SUONG_TOAI_VUC_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"

void InitTvkpThienSuongToaiVucSkill(int width, int height);
void CastTvkpThienSuongToaiVucSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvkpThienSuongToaiVucSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvkpThienSuongToaiVucSkill(void);
void UnloadTvkpThienSuongToaiVucSkill(void);
bool IsTvkpThienSuongToaiVucSkillCoiling(void);
int  GetTvkpThienSuongToaiVucSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateTvkpThienSuongToaiVucProjectile(int index);

#endif /* TVKP_THIEN_SUONG_TOAI_VUC_SKILL_H */
