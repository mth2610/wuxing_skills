#ifndef TVKP_TUYET_KINH_HOAN_KIEM_SKILL_H
#define TVKP_TUYET_KINH_HOAN_KIEM_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"

void InitTvkpTuyetKinhHoanKiemSkill(int width, int height);
void CastTvkpTuyetKinhHoanKiemSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTvkpTuyetKinhHoanKiemSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTvkpTuyetKinhHoanKiemSkill(void);
void UnloadTvkpTuyetKinhHoanKiemSkill(void);
bool IsTvkpTuyetKinhHoanKiemSkillCoiling(void);
int  GetTvkpTuyetKinhHoanKiemSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateTvkpTuyetKinhHoanKiemProjectile(int index);

#endif /* TVKP_TUYET_KINH_HOAN_KIEM_SKILL_H */
