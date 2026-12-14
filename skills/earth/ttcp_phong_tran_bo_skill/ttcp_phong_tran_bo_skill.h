#ifndef TTCP_PHONG_TRAN_BO_SKILL_H
#define TTCP_PHONG_TRAN_BO_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/earth/tho_thien_cong_phu/tho_thien_cong_phu.h"

void InitTtcpPhongTranBoSkill(int width, int height);
void CastTtcpPhongTranBoSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTtcpPhongTranBoSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcpPhongTranBoSkill(void);
void UnloadTtcpPhongTranBoSkill(void);

#endif /* TTCP_PHONG_TRAN_BO_SKILL_H */
