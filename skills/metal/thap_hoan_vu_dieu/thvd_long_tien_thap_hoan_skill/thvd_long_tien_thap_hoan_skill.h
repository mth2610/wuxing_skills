#ifndef THVD_LONG_TIEN_THAP_HOAN_SKILL_H
#define THVD_LONG_TIEN_THAP_HOAN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/thap_hoan_vu_dieu/thap_hoan_vu_dieu.h"

void InitThvdLongTienThapHoanSkill(int screenWidth, int screenHeight);
void CastThvdLongTienThapHoanSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateThvdLongTienThapHoanSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawThvdLongTienThapHoanSkill(void);
void UnloadThvdLongTienThapHoanSkill(void);
bool IsThvdLongTienThapHoanSkillCoiling(void);
int  GetThvdLongTienThapHoanSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateThvdLongTienThapHoanProjectile(int index);

#endif
