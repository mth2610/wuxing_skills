#ifndef THVD_LIEN_HOAN_PHONG_NHAT_SKILL_H
#define THVD_LIEN_HOAN_PHONG_NHAT_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/thap_hoan_vu_dieu/thap_hoan_vu_dieu.h"

void InitThvdLienHoanPhongNhatSkill(int screenWidth, int screenHeight);
void CastThvdLienHoanPhongNhatSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateThvdLienHoanPhongNhatSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawThvdLienHoanPhongNhatSkill(void);
void UnloadThvdLienHoanPhongNhatSkill(void);
bool IsThvdLienHoanPhongNhatSkillCoiling(void);
int  GetThvdLienHoanPhongNhatSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateThvdLienHoanPhongNhatProjectile(int index);

#endif
