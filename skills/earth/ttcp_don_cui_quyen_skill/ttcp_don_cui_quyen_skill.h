#ifndef TTCP_DON_CUI_QUYEN_SKILL_H
#define TTCP_DON_CUI_QUYEN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/earth/tho_thien_cong_phu/tho_thien_cong_phu.h"

void InitTtcpDonCuiQuyenSkill(int width, int height);
void CastTtcpDonCuiQuyenSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTtcpDonCuiQuyenSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcpDonCuiQuyenSkill(void);
void UnloadTtcpDonCuiQuyenSkill(void);

#endif /* TTCP_DON_CUI_QUYEN_SKILL_H */
