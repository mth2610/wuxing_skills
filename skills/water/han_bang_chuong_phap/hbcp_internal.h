#ifndef HBCP_INTERNAL_H
#define HBCP_INTERNAL_H

#include "skills/skill_manager.h"

typedef enum {
    HBCP_DIEM_SUONG,
    HBCP_PHAT_TUYET,
    HBCP_HAN_LUU_SONG_CHUONG,
    HBCP_HOI_PHONG_NHIEP_TUYET,
    HBCP_BANG_HA_HOP_AN,
    HBCP_BAO_NGUYET,
    HBCP_TUYET_TAN_HOI_XUAN,
    HBCP_COUNT
} HBCPMove;

void HBCP_Init(HBCPMove move, const char *name, void (*abortFn)(int), bool (*activeFn)(int));
void HBCP_Cast(HBCPMove move, int id, Vector3 start, Vector3 target, SkillParams params);
void HBCP_Update(HBCPMove move, float dt);
void HBCP_Abort(HBCPMove move, int id);
bool HBCP_Active(HBCPMove move, int id);

/* The travelling frost is a ground effect. There are no detached
 * projectiles for the clash registry. */
#define HBCP_SKILL_CALLBACKS(Prefix, Move)                                                 \
    static void AbortCast(int id) { HBCP_Abort(Move, id); }                                \
    static bool Active(int id) { return HBCP_Active(Move, id); }                           \
    void Init##Prefix##Skill(int w, int h) {                                               \
        (void)w; (void)h; HBCP_Init(Move, #Move, AbortCast, Active);                       \
    }                                                                                      \
    void Cast##Prefix##Skill(int id, Vector3 s, Vector3 t, SkillParams params) {           \
        HBCP_Cast(Move, id, s, t, params);                                                 \
    }                                                                                      \
    void Update##Prefix##Skill(float dt, Vector3 e, float r) {                             \
        (void)e; (void)r; HBCP_Update(Move, dt);                                           \
    }                                                                                      \
    void Draw##Prefix##Skill(void) { }                                                     \
    void Unload##Prefix##Skill(void) { HBCP_Abort(Move, -1); }                             \
    bool Is##Prefix##SkillCoiling(void) { return HBCP_Active(Move, -1); }                  \
    int Get##Prefix##SkillProjectiles(struct SkillProjectile *out, int max) {              \
        (void)out; (void)max; return 0;                                                    \
    }                                                                                      \
    void Deactivate##Prefix##Projectile(int index) { (void)index; }

#endif
