#ifndef NDTC_NGO_CONG_LIEN_CHUONG_SKILL_H
#define NDTC_NGO_CONG_LIEN_CHUONG_SKILL_H

#include "raylib.h"
#include "skills/skill_manager.h"

#ifndef SKILL_PROJECTILE_DEF
#define SKILL_PROJECTILE_DEF
typedef struct {
    Vector3 position;
    float radius;
    bool active;
} SkillProjectile;
#endif

void InitNdtcNgoCongLienChuongSkill(int screenWidth, int screenHeight);
void CastNdtcNgoCongLienChuongSkill(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
void UpdateNdtcNgoCongLienChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawNdtcNgoCongLienChuongSkill(void);
void UnloadNdtcNgoCongLienChuongSkill(void);
bool IsNdtcNgoCongLienChuongSkillCoiling(void);
int  GetNdtcNgoCongLienChuongSkillProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void DeactivateNdtcNgoCongLienChuongProjectile(int index);

#endif
