#ifndef NHQ_HOA_DIEM_QUYEN_SKILL_H
#define NHQ_HOA_DIEM_QUYEN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"

void InitNhqHoaDiemQuyenSkill(int width, int height);
void CastNhqHoaDiemQuyenSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateNhqHoaDiemQuyenSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNhqHoaDiemQuyenSkill(void);
void UnloadNhqHoaDiemQuyenSkill(void);
bool IsNhqHoaDiemQuyenSkillCoiling(void);
struct SkillProjectile;
int  GetNhqHoaDiemQuyenSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateNhqHoaDiemQuyenProjectile(int index);

#endif /* NHQ_HOA_DIEM_QUYEN_SKILL_H */
