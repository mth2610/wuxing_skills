#ifndef HBCP_BAO_NGUYET_SKILL_H
#define HBCP_BAO_NGUYET_SKILL_H

#include "skills/skill_manager.h"

void InitHbcpBaoNguyetSkill(int width, int height);
void CastHbcpBaoNguyetSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateHbcpBaoNguyetSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawHbcpBaoNguyetSkill(void);
void UnloadHbcpBaoNguyetSkill(void);
bool IsHbcpBaoNguyetSkillCoiling(void);
struct SkillProjectile;
int GetHbcpBaoNguyetSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateHbcpBaoNguyetProjectile(int index);

#endif
