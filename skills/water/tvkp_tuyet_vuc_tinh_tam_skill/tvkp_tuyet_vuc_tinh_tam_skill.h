#ifndef TVKP_TUYET_VUC_TINH_TAM_SKILL_H
#define TVKP_TUYET_VUC_TINH_TAM_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"

void InitTvkpTuyetVucTinhTamSkill(int width, int height);
void CastTvkpTuyetVucTinhTamSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvkpTuyetVucTinhTamSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvkpTuyetVucTinhTamSkill(void);
void UnloadTvkpTuyetVucTinhTamSkill(void);
bool IsTvkpTuyetVucTinhTamSkillCoiling(void);
int  GetTvkpTuyetVucTinhTamSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateTvkpTuyetVucTinhTamProjectile(int index);

#endif /* TVKP_TUYET_VUC_TINH_TAM_SKILL_H */
