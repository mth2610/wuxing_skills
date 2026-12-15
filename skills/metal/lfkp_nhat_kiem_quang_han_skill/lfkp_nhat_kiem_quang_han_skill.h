#ifndef LFKP_NHAT_KIEM_QUANG_HAN_SKILL_H
#define LFKP_NHAT_KIEM_QUANG_HAN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/lang_phong_kiem_phap/lang_phong_kiem_phap.h"

void InitLfkpNhatKiemQuangHanSkill(int width, int height);
void CastLfkpNhatKiemQuangHanSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateLfkpNhatKiemQuangHanSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawLfkpNhatKiemQuangHanSkill(void);
void UnloadLfkpNhatKiemQuangHanSkill(void);
bool IsLfkpNhatKiemQuangHanSkillCoiling(void);
int  GetLfkpNhatKiemQuangHanSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateLfkpNhatKiemQuangHanProjectile(int index);

#endif /* LFKP_NHAT_KIEM_QUANG_HAN_SKILL_H */
