#ifndef DOC_CO_CUU_KIEM_H
#define DOC_CO_CUU_KIEM_H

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

/* Độc Cô Cửu Kiếm (Hệ Kim — Vô Chiêu Thắng Hữu Chiêu, kiếm khí lam mặc).
 * New martial arts set entry; full 5+2 VoHoc codex validation is added once
 * the remaining 4 Strikes and 2 Supports are authored (see VO_HOC_BALANCE.md C7). */
typedef enum {
    DCCK_TONG_QUYET_THUC = 0, /* Tổng Quyết Thức — 7-phantom star-chord weave + convergence burst (Tier 3) */
    DCCK_MOVE_COUNT
} DcckMove;

void Dcck_Init(DcckMove move);
void Dcck_Cast(DcckMove move, int agentId, Vector3 start, Vector3 target);
void Dcck_Update(DcckMove move, float dt);
void Dcck_Draw(DcckMove move);
void Dcck_Unload(DcckMove move);

#define DCCK_SKILL_CALLBACKS(name, move)                                             \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Dcck_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Dcck_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Dcck_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Dcck_Draw(move); }                                \
    void Unload##name##Skill(void) { Dcck_Unload(move); }                            \
    SKILL_EMPTY_PROJECTILE_API(name)

#endif /* DOC_CO_CUU_KIEM_H */
