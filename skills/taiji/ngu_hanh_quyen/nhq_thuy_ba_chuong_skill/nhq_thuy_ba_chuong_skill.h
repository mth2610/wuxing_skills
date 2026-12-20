#ifndef NHQ_THUY_BA_CHUONG_SKILL_H
#define NHQ_THUY_BA_CHUONG_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"

void InitNhqThuyBaChuongSkill(int width, int height);
void CastNhqThuyBaChuongSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateNhqThuyBaChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNhqThuyBaChuongSkill(void);
void UnloadNhqThuyBaChuongSkill(void);
bool IsNhqThuyBaChuongSkillCoiling(void);
struct SkillProjectile;
int  GetNhqThuyBaChuongSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateNhqThuyBaChuongProjectile(int index);

#endif /* NHQ_THUY_BA_CHUONG_SKILL_H */
