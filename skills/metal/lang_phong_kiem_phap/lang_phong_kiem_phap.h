#ifndef LANG_PHONG_KIEM_PHAP_H
#define LANG_PHONG_KIEM_PHAP_H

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
    LFKP_TRUY_PHONG = 0,  /* 1. Truy Phong Thích — 2-beat lunge cut -> needle thrust (Tier 1) */
    LFKP_TOAI_KHONG,      /* 2. Toái Không Kiếm Khí — fast horizontal steel sword-qi crescent (Tier 2) */
    LFKP_THAP_BO,         /* 3. Thập Bộ Sát Nhân — Qinggong flash-dash + spatial sever line (Tier 2) */
    LFKP_DIEP_ANH,        /* 4. Điệp Ảnh Liên Thích — Qinggong aerial vault + 3-point thrust fan (Tier 2) */
    LFKP_QUANG_HAN,       /* 5. Nhất Kiếm Quang Hàn — Iaido coil -> Qinggong plunge cleave (Tier 3) */
    LFKP_TA_PHONG,        /* 6. Tả Phong Phản Kiếm — steel parry guard, deflect, cleanse & haste (Tier 1) */
    LFKP_NGU_PHONG,       /* 7. Ngự Phong Bộ — Qinggong wind-step haste, mana & CDR aura (Tier 1) */
    LFKP_MOVE_COUNT
} LfkpMove;

/* Kiếm Ngân (Metal Mark): 3 stacks -> Đoạn Cân (6 HP Bleed + 1.6s Armor Break) */
#define LFKP_STEEL_MARK_STACKS    3
#define LFKP_STEEL_MARK_BLEED_HP  6.0f
#define LFKP_STEEL_MARK_DURATION  4.5f

void Lfkp_Init(LfkpMove move);
void Lfkp_Cast(LfkpMove move, int agentId, Vector3 start, Vector3 target);
void Lfkp_Update(LfkpMove move, float dt);
void Lfkp_Draw(LfkpMove move);
void Lfkp_Unload(LfkpMove move);
bool Lfkp_IsProjectileCoiling(void);
int  Lfkp_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void Lfkp_DeactivateProjectile(int index);

#define LFKP_SKILL_CALLBACKS(name, move)                                             \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Lfkp_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Lfkp_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Lfkp_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Lfkp_Draw(move); }                                \
    void Unload##name##Skill(void) { Lfkp_Unload(move); }                            \
    SKILL_EMPTY_PROJECTILE_API(name)

#define LFKP_PROJECTILE_CALLBACKS(name, move)                                        \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Lfkp_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Lfkp_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Lfkp_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Lfkp_Draw(move); }                                \
    void Unload##name##Skill(void) { Lfkp_Unload(move); }                            \
    bool Is##name##SkillCoiling(void) { return Lfkp_IsProjectileCoiling(); }         \
    int  Get##name##SkillProjectiles(SkillProjectile *out, int max) {                \
        return Lfkp_GetProjectiles(out, max);                                        \
    }                                                                                \
    void Deactivate##name##Projectile(int index) {                                   \
        Lfkp_DeactivateProjectile(index);                                            \
    }

#endif /* LANG_PHONG_KIEM_PHAP_H */
