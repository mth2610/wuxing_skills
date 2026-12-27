#ifndef HBCP_PHAT_TUYET_SKILL_H
#define HBCP_PHAT_TUYET_SKILL_H

#include "skills/skill_manager.h"

void InitHbcpPhatTuyetSkill(int width, int height);
void CastHbcpPhatTuyetSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateHbcpPhatTuyetSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawHbcpPhatTuyetSkill(void);
void UnloadHbcpPhatTuyetSkill(void);
bool IsHbcpPhatTuyetSkillCoiling(void);
struct SkillProjectile;
int GetHbcpPhatTuyetSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateHbcpPhatTuyetProjectile(int index);

#endif
