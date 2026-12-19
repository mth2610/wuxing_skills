#ifndef CAU_TRUC_THU_SKILL_H
#define CAU_TRUC_THU_SKILL_H

#include "skills/skill_manager.h"

struct SkillProjectile;
void InitCauTrucThuSkill(int width, int height);
void CastCauTrucThuSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateCauTrucThuSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawCauTrucThuSkill(void);
void UnloadCauTrucThuSkill(void);
bool IsCauTrucThuSkillCoiling(void);
int GetCauTrucThuSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateCauTrucThuProjectile(int index);

#endif
