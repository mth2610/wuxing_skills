#ifndef HBCP_HOI_PHONG_NHIEP_TUYET_SKILL_H
#define HBCP_HOI_PHONG_NHIEP_TUYET_SKILL_H

#include "skills/skill_manager.h"

void InitHbcpHoiPhongNhiepTuyetSkill(int width, int height);
void CastHbcpHoiPhongNhiepTuyetSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateHbcpHoiPhongNhiepTuyetSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawHbcpHoiPhongNhiepTuyetSkill(void);
void UnloadHbcpHoiPhongNhiepTuyetSkill(void);
bool IsHbcpHoiPhongNhiepTuyetSkillCoiling(void);
struct SkillProjectile;
int GetHbcpHoiPhongNhiepTuyetSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateHbcpHoiPhongNhiepTuyetProjectile(int index);

#endif
