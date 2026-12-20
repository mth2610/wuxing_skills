#ifndef NHQ_NGU_HANH_HO_THE_SKILL_H
#define NHQ_NGU_HANH_HO_THE_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"

void InitNhqNguHanhHoTheSkill(int width, int height);
void CastNhqNguHanhHoTheSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateNhqNguHanhHoTheSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNhqNguHanhHoTheSkill(void);
void UnloadNhqNguHanhHoTheSkill(void);
bool IsNhqNguHanhHoTheSkillCoiling(void);
struct SkillProjectile;
int  GetNhqNguHanhHoTheSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateNhqNguHanhHoTheProjectile(int index);

#endif /* NHQ_NGU_HANH_HO_THE_SKILL_H */
