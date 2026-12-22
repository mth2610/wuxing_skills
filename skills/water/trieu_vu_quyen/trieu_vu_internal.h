#ifndef TRIEU_VU_INTERNAL_H
#define TRIEU_VU_INTERNAL_H

#include "skills/skill_manager.h"

typedef enum {
    TVQ_DAN_LUU, TVQ_HOI_LAN, TVQ_TAO_TRIEU, TVQ_XUYEN_HA,
    TVQ_HAI_TRIEU, TVQ_HU_THUY, TVQ_LOC_VU, TVQ_COUNT
} TVQMove;

void TVQ_Init(TVQMove move, const char *name, void (*abortFn)(int), bool (*activeFn)(int));
void TVQ_Cast(TVQMove move, int id, Vector3 start, Vector3 target, SkillParams params);
void TVQ_Update(TVQMove move, float dt);
void TVQ_Draw(TVQMove move);
void TVQ_Abort(TVQMove move, int id);
bool TVQ_Active(TVQMove move, int id);

/* All strikes are tethered to the motion of a limb. There are no detached
 * projectiles for the clash registry. */
#define TVQ_SKILL_CALLBACKS(Prefix, Move)                                                   \
    static void AbortCast(int id) { TVQ_Abort(Move, id); }                                  \
    static bool Active(int id) { return TVQ_Active(Move, id); }                             \
    void Init##Prefix##Skill(int w, int h) {                                                \
        (void)w; (void)h; TVQ_Init(Move, #Move, AbortCast, Active);                         \
    }                                                                                       \
    void Cast##Prefix##Skill(int id, Vector3 s, Vector3 t, SkillParams params) {             \
        TVQ_Cast(Move, id, s, t, params);                                                   \
    }                                                                                       \
    void Update##Prefix##Skill(float dt, Vector3 e, float r) {                              \
        (void)e; (void)r; TVQ_Update(Move, dt);                                             \
    }                                                                                       \
    void Draw##Prefix##Skill(void) { TVQ_Draw(Move); }                                      \
    void Unload##Prefix##Skill(void) { TVQ_Abort(Move, -1); }                               \
    bool Is##Prefix##SkillCoiling(void) { return TVQ_Active(Move, -1); }                    \
    int Get##Prefix##SkillProjectiles(struct SkillProjectile *out, int max) {                \
        (void)out; (void)max; return 0;                                                     \
    }                                                                                       \
    void Deactivate##Prefix##Projectile(int index) { (void)index; }

#endif
