#ifndef NHQ_MOC_DANG_CHUONG_SKILL_H
#define NHQ_MOC_DANG_CHUONG_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"

void InitNhqMocDangChuongSkill(int width, int height);
void CastNhqMocDangChuongSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateNhqMocDangChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNhqMocDangChuongSkill(void);
void UnloadNhqMocDangChuongSkill(void);
bool IsNhqMocDangChuongSkillCoiling(void);
struct SkillProjectile;
int  GetNhqMocDangChuongSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateNhqMocDangChuongProjectile(int index);

#endif /* NHQ_MOC_DANG_CHUONG_SKILL_H */
