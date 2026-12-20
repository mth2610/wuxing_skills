#ifndef NHQ_THO_CHAN_CUOC_SKILL_H
#define NHQ_THO_CHAN_CUOC_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"

void InitNhqThoChanCuocSkill(int width, int height);
void CastNhqThoChanCuocSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateNhqThoChanCuocSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNhqThoChanCuocSkill(void);
void UnloadNhqThoChanCuocSkill(void);
bool IsNhqThoChanCuocSkillCoiling(void);
struct SkillProjectile;
int  GetNhqThoChanCuocSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateNhqThoChanCuocProjectile(int index);

#endif /* NHQ_THO_CHAN_CUOC_SKILL_H */
