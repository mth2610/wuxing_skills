#ifndef TUYET_VUC_KIEM_PHAP_H
#define TUYET_VUC_KIEM_PHAP_H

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
    TVKP_SO_TUYET = 0,    /* 1. Sơ Tuyết Điểm Kiếm — fast 3-beat slash->thrust probe (Tier 1) */
    TVKP_HAN_MANG,        /* 2. Hàn Mang Tiệt Ảnh — piercing flying frost crescent wave (Tier 2) */
    TVKP_TAP_TUYET,       /* 3. Tạp Tuyết Lược Ảnh — black-ice skate dash + frost echo + 270° sweep (Tier 2) */
    TVKP_BANG_LUAN,       /* 4. Băng Luân Tỏa Địa — C9 0.66s physical frost telegraph + ice blade cage (Tier 3) */
    TVKP_THIEN_SUONG,     /* 5. Thiên Sương Toái Vực — floating ice-sword canopy + sever + domain shatter (Tier 3) */
    TVKP_TUYET_KINH,      /* 6. Tuyết Kính Hoàn Kiếm — frost-mirror ward, projectile deflect & cleanse (Tier 1) */
    TVKP_TINH_TAM,        /* 7. Tuyết Vực Tĩnh Tâm — C11 ground-level frost sanctuary (Tier 1) */
    TVKP_MOVE_COUNT
} TvkpMove;

#define TVKP_FROST_MARK_STACKS      3
#define TVKP_FROST_MARK_FREEZE_SECS 0.40f
#define TVKP_FROST_MARK_DURATION    4.5f

void Tvkp_Init(TvkpMove move);
void Tvkp_Cast(TvkpMove move, int agentId, Vector3 start, Vector3 target);
void Tvkp_Update(TvkpMove move, float dt);
void Tvkp_Draw(TvkpMove move);
void Tvkp_Unload(TvkpMove move);
bool Tvkp_IsProjectileCoiling(void);
int  Tvkp_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void Tvkp_DeactivateProjectile(int index);
void Tvkp_RegisterSelfTest(void);

#define TVKP_SKILL_CALLBACKS(name, move)                                             \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Tvkp_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Tvkp_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Tvkp_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Tvkp_Draw(move); }                                \
    void Unload##name##Skill(void) { Tvkp_Unload(move); }                            \
    SKILL_EMPTY_PROJECTILE_API(name)

#define TVKP_PROJECTILE_CALLBACKS(name, move)                                        \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Tvkp_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Tvkp_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Tvkp_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Tvkp_Draw(move); }                                \
    void Unload##name##Skill(void) { Tvkp_Unload(move); }                            \
    bool Is##name##SkillCoiling(void) { return Tvkp_IsProjectileCoiling(); }         \
    int  Get##name##SkillProjectiles(SkillProjectile *out, int max) {                \
        return Tvkp_GetProjectiles(out, max);                                        \
    }                                                                                \
    void Deactivate##name##Projectile(int index) {                                   \
        Tvkp_DeactivateProjectile(index);                                            \
    }

#endif /* TUYET_VUC_KIEM_PHAP_H */
