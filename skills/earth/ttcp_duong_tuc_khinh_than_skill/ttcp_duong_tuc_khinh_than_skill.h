#ifndef TTCP_DUONG_TUC_KHINH_THAN_SKILL_H
#define TTCP_DUONG_TUC_KHINH_THAN_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/earth/tho_thien_cong_phu/tho_thien_cong_phu.h"

void InitTtcpDuongTucKhinhThanSkill(int width, int height);
void CastTtcpDuongTucKhinhThanSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTtcpDuongTucKhinhThanSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcpDuongTucKhinhThanSkill(void);
void UnloadTtcpDuongTucKhinhThanSkill(void);

#endif /* TTCP_DUONG_TUC_KHINH_THAN_SKILL_H */
