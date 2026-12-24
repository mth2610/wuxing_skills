#ifndef THVD_TOAN_HOAN_NGU_PHONG_SKILL_H
#define THVD_TOAN_HOAN_NGU_PHONG_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/thap_hoan_vu_dieu/thap_hoan_vu_dieu.h"

void InitThvdToanHoanNguPhongSkill(int screenWidth, int screenHeight);
void CastThvdToanHoanNguPhongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateThvdToanHoanNguPhongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawThvdToanHoanNguPhongSkill(void);
void UnloadThvdToanHoanNguPhongSkill(void);
bool IsThvdToanHoanNguPhongSkillCoiling(void);
int  GetThvdToanHoanNguPhongSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateThvdToanHoanNguPhongProjectile(int index);

#endif
