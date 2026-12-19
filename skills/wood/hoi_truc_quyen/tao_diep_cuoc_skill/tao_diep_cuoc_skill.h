#ifndef TAO_DIEP_CUOC_SKILL_H
#define TAO_DIEP_CUOC_SKILL_H

#include "skills/skill_manager.h"

struct SkillProjectile;
void InitTaoDiepCuocSkill(int width, int height);
void CastTaoDiepCuocSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTaoDiepCuocSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTaoDiepCuocSkill(void);
void UnloadTaoDiepCuocSkill(void);
bool IsTaoDiepCuocSkillCoiling(void);
int GetTaoDiepCuocSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateTaoDiepCuocProjectile(int index);

#endif
