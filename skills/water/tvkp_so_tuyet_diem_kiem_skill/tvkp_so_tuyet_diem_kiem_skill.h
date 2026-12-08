#ifndef TVKP_SO_TUYET_DIEM_KIEM_SKILL_H
#define TVKP_SO_TUYET_DIEM_KIEM_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"

void InitTvkpSoTuyetDiemKiemSkill(int width, int height);
void CastTvkpSoTuyetDiemKiemSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvkpSoTuyetDiemKiemSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvkpSoTuyetDiemKiemSkill(void);
void UnloadTvkpSoTuyetDiemKiemSkill(void);
bool IsTvkpSoTuyetDiemKiemSkillCoiling(void);
int  GetTvkpSoTuyetDiemKiemSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateTvkpSoTuyetDiemKiemProjectile(int index);

#endif /* TVKP_SO_TUYET_DIEM_KIEM_SKILL_H */
