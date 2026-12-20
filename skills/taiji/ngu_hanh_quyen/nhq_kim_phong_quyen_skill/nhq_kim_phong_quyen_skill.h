#ifndef NHQ_KIM_PHONG_QUYEN_SKILL_H
#define NHQ_KIM_PHONG_QUYEN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"

void InitNhqKimPhongQuyenSkill(int width, int height);
void CastNhqKimPhongQuyenSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateNhqKimPhongQuyenSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNhqKimPhongQuyenSkill(void);
void UnloadNhqKimPhongQuyenSkill(void);
bool IsNhqKimPhongQuyenSkillCoiling(void);
struct SkillProjectile;
int  GetNhqKimPhongQuyenSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateNhqKimPhongQuyenProjectile(int index);

#endif /* NHQ_KIM_PHONG_QUYEN_SKILL_H */
