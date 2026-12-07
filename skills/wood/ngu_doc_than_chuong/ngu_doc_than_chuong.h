#ifndef NGU_DOC_THAN_CHUONG_H
#define NGU_DOC_THAN_CHUONG_H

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
    NDTC_XA_ANH = 0,       /* 1. Xà Ảnh Độc Chưởng — Snake fast melee poke (Tier 1) */
    NDTC_NGO_CONG,         /* 2. Ngô Công Liên Chưởng — Centipede flying palm seal (Tier 2) */
    NDTC_HAT_VI,           /* 3. Hạt Vĩ Quét Độc Chưởng — Scorpion crescent sweep (Tier 2) */
    NDTC_TRI_CHU,          /* 4. Tri Chu Độc Chướng Chưởng — Spider miasma eruption (Tier 3) */
    NDTC_THIEM_THU,        /* 5. Thiềm Thừ Phệ Tâm Chưởng — Toad twin-palm finisher (Tier 3) */
    NDTC_BICH_DOC,         /* 6. Bích Độc Hộ Thân Chưởng — Jade-venom guard & deflect (Tier 1) */
    NDTC_THANH_LINH,       /* 7. Thanh Linh Tán Độc Trận — Purified ground sanctuary (Tier 1) */
    NDTC_MOVE_COUNT
} NdtcMove;

#define NDTC_VENOM_MARK_STACKS       3
#define NDTC_VENOM_MARK_SILENCE_SECS 0.50f

void Ndtc_Init(NdtcMove move);
void Ndtc_Cast(NdtcMove move, int agentId, Vector3 start, Vector3 target);
void Ndtc_Update(NdtcMove move, float dt);
void Ndtc_Draw(NdtcMove move);
void Ndtc_Unload(NdtcMove move);
bool Ndtc_IsProjectileCoiling(void);
int  Ndtc_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void Ndtc_DeactivateProjectile(int index);
void Ndtc_RegisterSelfTest(void);

#define NDTC_SKILL_CALLBACKS(name, move)                                             \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Ndtc_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Ndtc_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Ndtc_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Ndtc_Draw(move); }                                \
    void Unload##name##Skill(void) { Ndtc_Unload(move); }                            \
    SKILL_EMPTY_PROJECTILE_API(name)

#define NDTC_PROJECTILE_CALLBACKS(name, move)                                        \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Ndtc_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Ndtc_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Ndtc_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Ndtc_Draw(move); }                                \
    void Unload##name##Skill(void) { Ndtc_Unload(move); }                            \
    bool Is##name##SkillCoiling(void) { return Ndtc_IsProjectileCoiling(); }         \
    int  Get##name##SkillProjectiles(SkillProjectile *out, int max) {                \
        return Ndtc_GetProjectiles(out, max);                                        \
    }                                                                                \
    void Deactivate##name##Projectile(int index) {                                   \
        Ndtc_DeactivateProjectile(index);                                            \
    }

#endif /* NGU_DOC_THAN_CHUONG_H */
