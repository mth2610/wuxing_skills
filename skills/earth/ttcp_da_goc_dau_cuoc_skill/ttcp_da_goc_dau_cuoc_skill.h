#ifndef TTCP_DA_GOC_DAU_CUOC_SKILL_H
#define TTCP_DA_GOC_DAU_CUOC_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/earth/tho_thien_cong_phu/tho_thien_cong_phu.h"

void InitTtcpDaGocDauCuocSkill(int width, int height);
void CastTtcpDaGocDauCuocSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateTtcpDaGocDauCuocSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawTtcpDaGocDauCuocSkill(void);
void UnloadTtcpDaGocDauCuocSkill(void);

#endif /* TTCP_DA_GOC_DAU_CUOC_SKILL_H */
