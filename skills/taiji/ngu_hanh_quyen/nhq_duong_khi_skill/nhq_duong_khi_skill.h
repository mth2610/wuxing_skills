#ifndef NHQ_DUONG_KHI_SKILL_H
#define NHQ_DUONG_KHI_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"

void InitNhqDuongKhiSkill(int width, int height);
void CastNhqDuongKhiSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateNhqDuongKhiSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNhqDuongKhiSkill(void);
void UnloadNhqDuongKhiSkill(void);
bool IsNhqDuongKhiSkillCoiling(void);
struct SkillProjectile;
int  GetNhqDuongKhiSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateNhqDuongKhiProjectile(int index);

#endif /* NHQ_DUONG_KHI_SKILL_H */
