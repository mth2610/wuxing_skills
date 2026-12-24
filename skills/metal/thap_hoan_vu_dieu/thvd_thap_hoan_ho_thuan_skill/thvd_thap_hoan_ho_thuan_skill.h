#ifndef THVD_THAP_HOAN_HO_THUAN_SKILL_H
#define THVD_THAP_HOAN_HO_THUAN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/thap_hoan_vu_dieu/thap_hoan_vu_dieu.h"

void InitThvdThapHoanHoThuanSkill(int screenWidth, int screenHeight);
void CastThvdThapHoanHoThuanSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateThvdThapHoanHoThuanSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawThvdThapHoanHoThuanSkill(void);
void UnloadThvdThapHoanHoThuanSkill(void);
bool IsThvdThapHoanHoThuanSkillCoiling(void);
int  GetThvdThapHoanHoThuanSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateThvdThapHoanHoThuanProjectile(int index);

#endif
