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

/* Khô Mộc Kiếm Pháp (Hệ Mộc — Vô Ảnh kiếm quang + lá khô rơi từ mũi kiếm).
 * New martial-arts set entry; full 5+2 VoHoc codex validation is added once
 * the remaining 4 Strikes and 2 Supports are authored (see VO_HOC_BALANCE.md C7). */
typedef enum {
    KMKP_LAC_DIEP_TRUY_THIEN = 0, /* Lạc Diệp Trụy Thiên — Leap -> inverted flurry dive -> sword-plant backflip (Tier 3) */
    KMKP_MOVE_COUNT
} KmkpMove;

void Kmkp_Init(KmkpMove move);
void Kmkp_Cast(KmkpMove move, int agentId, Vector3 start, Vector3 target);
void Kmkp_Update(KmkpMove move, float dt);
void Kmkp_Draw(KmkpMove move);
void Kmkp_Unload(KmkpMove move);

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

#endif /* KHO_MOC_KIEM_PHAP_H */
