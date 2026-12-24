#ifndef THVD_THAP_HOAN_CHAN_DIA_SKILL_H
#define THVD_THAP_HOAN_CHAN_DIA_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/thap_hoan_vu_dieu/thap_hoan_vu_dieu.h"

void InitThvdThapHoanChanDiaSkill(int screenWidth, int screenHeight);
void CastThvdThapHoanChanDiaSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateThvdThapHoanChanDiaSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawThvdThapHoanChanDiaSkill(void);
void UnloadThvdThapHoanChanDiaSkill(void);
bool IsThvdThapHoanChanDiaSkillCoiling(void);
int  GetThvdThapHoanChanDiaSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateThvdThapHoanChanDiaProjectile(int index);

#endif
