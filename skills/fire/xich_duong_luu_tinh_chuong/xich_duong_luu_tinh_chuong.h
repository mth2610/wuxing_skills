#ifndef XICH_DUONG_LUU_TINH_CHUONG_H
#define XICH_DUONG_LUU_TINH_CHUONG_H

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

typedef enum {
    XDLC_DIEM_CHUONG = 0,   /* 1. Xích Dương Điểm Chưởng — fast melee thermal jab (Tier 1) */
    XDLC_XUNG_THIEN,        /* 2. Liệt Hỏa Xung Thiên Chưởng — flying 3D fire palm seal (Tier 2) */
    XDLC_PHAN_CHUONG,       /* 3. Hỏa Vân Phản Chưởng — 76° flame wave + recoil step (Tier 2) */
    XDLC_LIET_DIEM,         /* 4. Phần Địa Liệt Diễm Chưởng — C9 0.66s thermal eruption (Tier 3) */
    XDLC_LUU_TINH,          /* 5. Lưu Tinh Giáng Thế Chưởng — sky-leap headfirst 5-palm dive (Tier 3) */
    XDLC_HO_TAM,            /* 6. Xích Viêm Hộ Tâm Chưởng — flame guard & projectile deflect (Tier 1) */
    XDLC_TU_KHI,            /* 7. Dương Viêm Tụ Khí Trận — C11 ground thermal sanctuary (Tier 1) */
    XDLC_MOVE_COUNT
} XdlcMove;

#define XDLC_SOLAR_MARK_STACKS    3
#define XDLC_SOLAR_MARK_BURN_HP   6.0f
#define XDLC_SOLAR_MARK_BURN_SECS 3.0f

void Xdlc_Init(XdlcMove move);
void Xdlc_Cast(XdlcMove move, int agentId, Vector3 start, Vector3 target);
void Xdlc_Update(XdlcMove move, float dt);
void Xdlc_Draw(XdlcMove move);
void Xdlc_Unload(XdlcMove move);
bool Xdlc_IsProjectileCoiling(void);
int  Xdlc_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void Xdlc_DeactivateProjectile(int index);

#define XDLC_SKILL_CALLBACKS(name, move)                                             \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Xdlc_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Xdlc_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Xdlc_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Xdlc_Draw(move); }                                \
    void Unload##name##Skill(void) { Xdlc_Unload(move); }                            \
    SKILL_EMPTY_PROJECTILE_API(name)

#define XDLC_PROJECTILE_CALLBACKS(name, move)                                        \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Xdlc_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Xdlc_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Xdlc_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Xdlc_Draw(move); }                                \
    void Unload##name##Skill(void) { Xdlc_Unload(move); }                            \
    bool Is##name##SkillCoiling(void) { return Xdlc_IsProjectileCoiling(); }         \
    int  Get##name##SkillProjectiles(SkillProjectile *out, int max) {                \
        return Xdlc_GetProjectiles(out, max);                                        \
    }                                                                                \
    void Deactivate##name##Projectile(int index) {                                   \
        Xdlc_DeactivateProjectile(index);                                            \
    }

#endif /* XICH_DUONG_LUU_TINH_CHUONG_H */
