#ifndef THVD_THIET_TY_TRAN_HOAN_SKILL_H
#define THVD_THIET_TY_TRAN_HOAN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/thap_hoan_vu_dieu/thap_hoan_vu_dieu.h"

void InitThvdThietTyTranHoanSkill(int screenWidth, int screenHeight);
void CastThvdThietTyTranHoanSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateThvdThietTyTranHoanSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawThvdThietTyTranHoanSkill(void);
void UnloadThvdThietTyTranHoanSkill(void);
bool IsThvdThietTyTranHoanSkillCoiling(void);
int  GetThvdThietTyTranHoanSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateThvdThietTyTranHoanProjectile(int index);

#endif
