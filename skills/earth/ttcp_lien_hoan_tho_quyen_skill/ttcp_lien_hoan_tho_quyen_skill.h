#ifndef TTCP_LIEN_HOAN_THO_QUYEN_SKILL_H
#define TTCP_LIEN_HOAN_THO_QUYEN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/earth/tho_thien_cong_phu/tho_thien_cong_phu.h"

void InitTtcpLienHoanThoQuyenSkill(int width, int height);
void CastTtcpLienHoanThoQuyenSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTtcpLienHoanThoQuyenSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcpLienHoanThoQuyenSkill(void);
void UnloadTtcpLienHoanThoQuyenSkill(void);

#endif /* TTCP_LIEN_HOAN_THO_QUYEN_SKILL_H */
