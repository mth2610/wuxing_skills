#ifndef SKILLS_TAIJI_NGU_HANH_INTERNAL_H
#define SKILLS_TAIJI_NGU_HANH_INTERNAL_H

#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_quyen.h"
#include "core/composition/visual_composer.h"
#include "entities/entities.h"
#include "raymath.h"
#include "skills/skill_manager.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include <stdbool.h>

typedef enum {
    NHQ_KIND_METAL_PIERCE = 0, /* Đốn Củi Quyền (punching) + Kim Khí */
    NHQ_KIND_WATER_WAVE,       /* Đẩy Mái Chèo Chưởng (hook_punch) + Thủy Khí */
    NHQ_KIND_WOOD_VINE,        /* Đá Gốc Dâu Cước (mma_kick) + Mộc Khí */
    NHQ_KIND_FIRE_BURST,       /* Phong Trần Bộ (flip_kick + dash) + Hỏa Khí */
    NHQ_KIND_EARTH_STOMP,      /* Tảo Địa Quét Cước (leg_sweep) + Thổ Khí */
    NHQ_KIND_DUONG_KHI,        /* Dưỡng Tức Khinh Thân (spell_casting) + Mộc/Khí */
    NHQ_KIND_HO_THE            /* Thủ Tấn Bãi Dâu (wide_arm_spell_casting) + Thổ/Hộ Thể */
} NHQMoveKind;

typedef struct {
    float   age;
    float   scale;
    Vector3 origin;
    Vector3 forward;
    int     vfxHandle;
    bool    active;
    bool    replay;
    bool    released;
    bool    windupFxDone;
} NHQCast;

typedef struct {
    const VoHocSkillDef *def;
    const char          *clip;
    NHQMoveKind          kind;
    int                  index;
    int                  count;
    float                reach;
    float                halfAngle;
    float                halfWidth;
    float                height;
    int                  maxTargets;
    float                recovery;
    float                dashSpeed;
    NHQCast              casts[MAX_AGENTS];
} NHQMove;

typedef struct {
    Vector3 origin;
    Vector3 forward;
    Vector3 right;
    float   age;
    float   windup;
    float   recovery;
    float   load;
    float   snap;
    float   recoil;
    float   reach;
    float   yaw;
    int     caster;
} NHQPose;

void    NHQ_Init(NHQMove *m, const char *name, const char *clip, NHQMoveKind kind,
                 float reach, float angleDeg, float halfWidth, float height,
                 int maxTargets, float recovery, float dashSpeed,
                 void (*abortCast)(int), bool (*active)(int));
void    NHQ_Cast(NHQMove *m, int id, Vector3 start, Vector3 aim, SkillParams params);
void    NHQ_Update(NHQMove *m, float dt);
void    NHQ_Draw(const NHQMove *m, void (*draw)(const NHQPose *));
void    NHQ_Abort(NHQMove *m, int id);
Vector3 NHQ_Point(const NHQPose *p, float forward, float side, float height);

#define NHQ_MOVE(Prefix, Name, Clip, Kind, Reach, Angle, Width, Height, Targets, Recov, Dash) \
    static NHQMove s_move;                                                                    \
    static void DrawPose(const NHQPose *p);                                                   \
    static void AbortCast(int id) { NHQ_Abort(&s_move, id); }                                 \
    static bool Active(int id) {                                                              \
        return id >= 0 && id < MAX_AGENTS && s_move.casts[id].active;                         \
    }                                                                                         \
    void Init##Prefix##Skill(int w, int h) {                                                  \
        (void)w; (void)h;                                                                     \
        NHQ_Init(&s_move, Name, Clip, Kind, Reach, Angle, Width, Height,                      \
                 Targets, Recov, Dash, AbortCast, Active);                                    \
    }                                                                                         \
    void Cast##Prefix##Skill(int id, Vector3 s, Vector3 t, SkillParams p) {                   \
        NHQ_Cast(&s_move, id, s, t, p);                                                       \
    }                                                                                         \
    void Update##Prefix##Skill(float dt, Vector3 e, float r) {                                \
        (void)e; (void)r; NHQ_Update(&s_move, dt);                                            \
    }                                                                                         \
    void Draw##Prefix##Skill(void) { NHQ_Draw(&s_move, DrawPose); }                           \
    void Unload##Prefix##Skill(void) { NHQ_Abort(&s_move, -1); }                              \
    bool Is##Prefix##SkillCoiling(void) { return s_move.count > 0; }                          \
    int  Get##Prefix##SkillProjectiles(struct SkillProjectile *out, int max) {                \
        (void)out; (void)max; return 0;                                                       \
    }                                                                                         \
    void Deactivate##Prefix##Projectile(int i) { (void)i; }

#endif /* SKILLS_TAIJI_NGU_HANH_INTERNAL_H */
