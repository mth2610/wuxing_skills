#ifndef THVD_THAP_HOAN_BAO_PHA_SKILL_H
#define THVD_THAP_HOAN_BAO_PHA_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/thap_hoan_vu_dieu/thap_hoan_vu_dieu.h"

void InitThvdThapHoanBaoPhaSkill(int screenWidth, int screenHeight);
void CastThvdThapHoanBaoPhaSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateThvdThapHoanBaoPhaSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawThvdThapHoanBaoPhaSkill(void);
void UnloadThvdThapHoanBaoPhaSkill(void);
bool IsThvdThapHoanBaoPhaSkillCoiling(void);
int  GetThvdThapHoanBaoPhaSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateThvdThapHoanBaoPhaProjectile(int index);

#endif
