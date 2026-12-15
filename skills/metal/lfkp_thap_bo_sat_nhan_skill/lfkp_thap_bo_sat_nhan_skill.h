#ifndef LFKP_THAP_BO_SAT_NHAN_SKILL_H
#define LFKP_THAP_BO_SAT_NHAN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/lang_phong_kiem_phap/lang_phong_kiem_phap.h"

void InitLfkpThapBoSatNhanSkill(int width, int height);
void CastLfkpThapBoSatNhanSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateLfkpThapBoSatNhanSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawLfkpThapBoSatNhanSkill(void);
void UnloadLfkpThapBoSatNhanSkill(void);
bool IsLfkpThapBoSatNhanSkillCoiling(void);
int  GetLfkpThapBoSatNhanSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateLfkpThapBoSatNhanProjectile(int index);

#endif /* LFKP_THAP_BO_SAT_NHAN_SKILL_H */
