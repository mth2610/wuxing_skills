#ifndef LFKP_TA_PHONG_PHAN_KIEM_SKILL_H
#define LFKP_TA_PHONG_PHAN_KIEM_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/lang_phong_kiem_phap/lang_phong_kiem_phap.h"

void InitLfkpTaPhongPhanKiemSkill(int width, int height);
void CastLfkpTaPhongPhanKiemSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateLfkpTaPhongPhanKiemSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawLfkpTaPhongPhanKiemSkill(void);
void UnloadLfkpTaPhongPhanKiemSkill(void);
bool IsLfkpTaPhongPhanKiemSkillCoiling(void);
int  GetLfkpTaPhongPhanKiemSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateLfkpTaPhongPhanKiemProjectile(int index);

#endif /* LFKP_TA_PHONG_PHAN_KIEM_SKILL_H */
