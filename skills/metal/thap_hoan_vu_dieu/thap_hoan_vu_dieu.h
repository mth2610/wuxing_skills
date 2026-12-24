#ifndef THAP_HOAN_VU_DIEU_H
#define THAP_HOAN_VU_DIEU_H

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
    THVD_THIET_TY = 0,  /* 1. Thiết Tý Trấn Hoàn — 2-beat forearm ring punch (Tier 1) */
    THVD_LONG_TIEN,     /* 2. Long Tiên Thập Hoàn — 10-ring elastic dragon whip pull (Tier 2) */
    THVD_LIEN_HOAN,     /* 3. Liên Hoàn Phóng Nhật — 5-ring alternating helical barrage (Tier 2) */
    THVD_CHAN_DIA,      /* 4. Thập Hoàn Chấn Địa — 0.65s overhead stack -> 10 floor rings slam (Tier 3) */
    THVD_BAO_PHA,       /* 5. Thập Hoàn Bạo Phá — 360° radial scatter finisher consuming Hoàn Ấn (Tier 3) */
    THVD_HO_THUAN,      /* 6. Thập Hoàn Hộ Thuẫn — 9+1 vertical ring parry guard + deflect (Tier 1) */
    THVD_NGU_PHONG,     /* 7. Toàn Hoàn Ngự Phong — 5+5 counter-rotating torso gale aura (Tier 1) */
    THVD_MOVE_COUNT
} ThvdMove;

/* Hoàn Ấn (Metal Mark, element 4): 3 stacks -> 6.0 HP Bleed over 3.0s (1.60 UL/stack) */
#define THVD_RING_MARK_STACKS    3
#define THVD_RING_MARK_BLEED_HP  6.0f
#define THVD_RING_MARK_DURATION  4.5f

void Thvd_Init(ThvdMove move);
void Thvd_Cast(ThvdMove move, int agentId, Vector3 start, Vector3 target);
void Thvd_Update(ThvdMove move, float dt);
void Thvd_Draw(ThvdMove move);
void Thvd_Unload(ThvdMove move);
bool Thvd_IsProjectileCoiling(void);
int  Thvd_GetProjectiles(SkillProjectile *outProjectiles, int maxProjectiles);
void Thvd_DeactivateProjectile(int index);

/* Worn wrist-weapon lifecycle: rings stay worn on both wrists whenever any THVD skill
 * is equipped (or selected in sandbox), and hide normal hand weapons via hideWeapons. */
bool Thvd_IsActive(int agentId);
bool Thvd_HasEquippedSkill(int agentId);
bool Thvd_ShouldWearRings(int agentId);
void Thvd_SyncWornRings(int agentId);
void Thvd_SyncWornRingsEx(int agentId, bool forceWear);

#define THVD_SKILL_CALLBACKS(name, move)                                             \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Thvd_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Thvd_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Thvd_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Thvd_Draw(move); }                                \
    void Unload##name##Skill(void) { Thvd_Unload(move); }                            \
    SKILL_EMPTY_PROJECTILE_API(name)

#define THVD_PROJECTILE_CALLBACKS(name, move)                                        \
    void Init##name##Skill(int width, int height) {                                  \
        (void)width; (void)height; Thvd_Init(move);                                  \
    }                                                                                \
    void Cast##name##Skill(int agentId, Vector3 start, Vector3 target,               \
                           SkillParams params) {                                     \
        (void)params; Thvd_Cast(move, agentId, start, target);                       \
    }                                                                                \
    void Update##name##Skill(float dt, Vector3 enemyPos, float enemyRadius) {        \
        (void)enemyPos; (void)enemyRadius; Thvd_Update(move, dt);                    \
    }                                                                                \
    void Draw##name##Skill(void) { Thvd_Draw(move); }                                \
    void Unload##name##Skill(void) { Thvd_Unload(move); }                            \
    bool Is##name##SkillCoiling(void) { return Thvd_IsProjectileCoiling(); }         \
    int  Get##name##SkillProjectiles(SkillProjectile *out, int max) {                \
        return Thvd_GetProjectiles(out, max);                                        \
    }                                                                                \
    void Deactivate##name##Projectile(int index) {                                   \
        Thvd_DeactivateProjectile(index);                                            \
    }

#endif /* THAP_HOAN_VU_DIEU_H */
