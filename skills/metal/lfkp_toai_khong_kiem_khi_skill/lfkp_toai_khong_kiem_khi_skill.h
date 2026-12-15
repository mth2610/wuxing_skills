#ifndef LFKP_TOAI_KHONG_KIEM_KHI_SKILL_H
#define LFKP_TOAI_KHONG_KIEM_KHI_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/metal/lang_phong_kiem_phap/lang_phong_kiem_phap.h"

void InitLfkpToaiKhongKiemKhiSkill(int width, int height);
void CastLfkpToaiKhongKiemKhiSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateLfkpToaiKhongKiemKhiSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawLfkpToaiKhongKiemKhiSkill(void);
void UnloadLfkpToaiKhongKiemKhiSkill(void);
bool IsLfkpToaiKhongKiemKhiSkillCoiling(void);
int  GetLfkpToaiKhongKiemKhiSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateLfkpToaiKhongKiemKhiProjectile(int index);

#endif /* LFKP_TOAI_KHONG_KIEM_KHI_SKILL_H */
