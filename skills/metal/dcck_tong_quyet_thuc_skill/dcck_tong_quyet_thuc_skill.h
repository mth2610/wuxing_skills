#ifndef DCCK_TONG_QUYET_THUC_SKILL_H
#define DCCK_TONG_QUYET_THUC_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/doc_co_cuu_kiem/doc_co_cuu_kiem.h"

void InitDcckTongQuyetThucSkill(int width, int height);
void CastDcckTongQuyetThucSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateDcckTongQuyetThucSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawDcckTongQuyetThucSkill(void);
void UnloadDcckTongQuyetThucSkill(void);
bool IsDcckTongQuyetThucSkillCoiling(void);
int  GetDcckTongQuyetThucSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateDcckTongQuyetThucProjectile(int index);

#endif /* DCCK_TONG_QUYET_THUC_SKILL_H */
