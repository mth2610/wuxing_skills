#ifndef KHO_MOC_KIEM_PHAP_H
#define KHO_MOC_KIEM_PHAP_H

#include "raylib.h"
#include "skills/skill_manager.h"
#include "skills/skill_boilerplate.h"

#ifndef SKILL_PROJECTILE_DEF
#define SKILL_PROJECTILE_DEF
typedef struct {
    Vector3 position;
    float radius;
    bool active;
} SkillProjectile;
#endif

/* Khô Mộc Kiếm Pháp (Hệ Mộc — 5 Đả + 2 Trợ, Vô Ảnh + Lá Khô + Bụi Đất). */
typedef enum {
    KMKP_LAC_DIEP_TRUY_THIEN = 0, /* 5. Lạc Diệp Trụy Thiên — Leap -> inverted flurry dive -> sword-plant backflip (Tier 3) */
    KMKP_TAO_DIEP_HOI_PHONG,      /* 2. Tảo Diệp Hồi Phong — Low dirt-drag -> 270° sweep -> lean-back S-curve -> dead-stop cut */
    KMKP_LAO_CHI_XUYEN_TAM,       /* 1. Lão Chi Xuyên Tâm — Crane-bow coil -> corkscrew arrow pierce -> branch-shake flick */
    KMKP_KHO_MOC_PHAN_DIEN,       /* 3. Khô Mộc Phản Diện — Backhand wind-blade crescent wave trailing dry leaves & dust */
    KMKP_LAC_DIEP_TU_PHUONG,      /* 4. Lạc Diệp Tứ Phương — Rising corkscrew cyclone pulling enemies & rooting them */
    KMKP_KHO_DANG_HO_THAN,        /* 6. Khô Đằng Hộ Thân — Pine-root parry guard, deflect, shield & cleanse */
    KMKP_THU_PHONG_BO,            /* 7. Thu Phong Bộ — Autumn-breeze pivot granting team haste, mana & CDR */
    KMKP_MOVE_COUNT
} KmkpMove;

void Kmkp_Init(KmkpMove move);
void Kmkp_Cast(KmkpMove move, int agentId, Vector3 start, Vector3 target);
void Kmkp_Update(KmkpMove move, float dt);
void Kmkp_Draw(KmkpMove move);
void Kmkp_Unload(KmkpMove move);
bool Kmkp_IsProjectileCoiling(void);
int  Kmkp_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void Kmkp_DeactivateProjectile(int index);

#define KMKP_SKILL_CALLBACKS(name, move)                                             \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Kmkp_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Kmkp_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Kmkp_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Kmkp_Draw(move); }                                \
    void Unload##name##Skill(void) { Kmkp_Unload(move); }                            \
    SKILL_EMPTY_PROJECTILE_API(name)

#define KMKP_PROJECTILE_CALLBACKS(name, move)                                        \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Kmkp_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Kmkp_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Kmkp_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Kmkp_Draw(move); }                                \
    void Unload##name##Skill(void) { Kmkp_Unload(move); }                            \
    bool Is##name##SkillCoiling(void) { return Kmkp_IsProjectileCoiling(); }         \
    int  Get##name##SkillProjectiles(SkillProjectile *out, int max) {                \
        return Kmkp_GetProjectiles(out, max);                                        \
    }                                                                                \
    void Deactivate##name##Projectile(int index) {                                   \
        Kmkp_DeactivateProjectile(index);                                            \
    }

#endif /* KHO_MOC_KIEM_PHAP_H */
