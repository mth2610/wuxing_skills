#ifndef TTCP_DAY_MAI_CHEO_CHUONG_SKILL_H
#define TTCP_DAY_MAI_CHEO_CHUONG_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/earth/tho_thien_cong_phu/tho_thien_cong_phu.h"

void InitTtcpDayMaiCheoChuongSkill(int width, int height);
void CastTtcpDayMaiCheoChuongSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTtcpDayMaiCheoChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcpDayMaiCheoChuongSkill(void);
void UnloadTtcpDayMaiCheoChuongSkill(void);

#endif /* TTCP_DAY_MAI_CHEO_CHUONG_SKILL_H */
