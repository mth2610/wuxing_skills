#ifndef TTCP_THU_TAN_BAI_DAU_SKILL_H
#define TTCP_THU_TAN_BAI_DAU_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/earth/tho_thien_cong_phu/tho_thien_cong_phu.h"

void InitTtcpThuTanBaiDauSkill(int width, int height);
void CastTtcpThuTanBaiDauSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTtcpThuTanBaiDauSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcpThuTanBaiDauSkill(void);
void UnloadTtcpThuTanBaiDauSkill(void);

#endif /* TTCP_THU_TAN_BAI_DAU_SKILL_H */
