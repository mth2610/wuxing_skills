#ifndef KHEP_PHEN_THU_SKILL_H
#define KHEP_PHEN_THU_SKILL_H

#include "skills/skill_manager.h"

struct SkillProjectile;
void InitKhepPhenThuSkill(int width, int height);
void CastKhepPhenThuSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateKhepPhenThuSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawKhepPhenThuSkill(void);
void UnloadKhepPhenThuSkill(void);
bool IsKhepPhenThuSkillCoiling(void);
int GetKhepPhenThuSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateKhepPhenThuProjectile(int index);

#endif
