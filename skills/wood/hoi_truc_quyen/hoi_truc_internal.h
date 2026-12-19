#ifndef HOI_TRUC_QUYEN_INTERNAL_H
#define HOI_TRUC_QUYEN_INTERNAL_H

#include "skills/wood/hoi_truc_quyen/hoi_truc_quyen.h"
#include "skills/skill_manager.h"
#include "skills/skill_boilerplate.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "core/composition/visual_composer.h"
#include "entities/entities.h"
#include "raymath.h"

/* Non-projectile adapter. No bamboo can leave its caster's grip. */
typedef struct SkillProjectile SkillProjectile;

typedef struct {
    float age, scale;
    Vector3 origin, forward;
    bool active, replay;
} HTQCast;

typedef struct {
    const VoHocSkillDef *def;
    const char *clip;
    float reach, halfAngle, height, recovery;
    int index, count;
    HTQCast casts[MAX_AGENTS];
} HTQMove;

typedef struct {
    Vector3 origin, forward, right;
    float load, snap, recoil, reach, yaw;
    int caster;
    VFX_WoodVineConfig stem;
} HTQPose;

void HTQ_Init(HTQMove *m, const char *name, const char *clip, float reach, float angle, float height,
              float recovery, void (*abortCast)(int), bool (*active)(int));
void HTQ_Cast(HTQMove *m, int id, Vector3 start, Vector3 aim, SkillParams params);
void HTQ_Update(HTQMove *m, float dt);
void HTQ_Draw(const HTQMove *m, void (*draw)(const HTQPose *));
void HTQ_Abort(HTQMove *m, int id);
Vector3 HTQ_Offset(const HTQPose *p, float forward, float side, float height);
Vector3 HTQ_Point(const HTQPose *p, float forward, float side, float height);
Vector3 HTQ_Joint(const HTQPose *p, const char *bone, Vector3 fallback);

/* Each registered move owns its casts. Only its lifecycle callbacks advance them. */
#define HTQ_MOVE(Name, Key, Clip, Range, Angle, Height, Recovery)               \
    static HTQMove move;                                                       \
    static void DrawPose(const HTQPose *p);                                    \
    static void Abort(int id) { HTQ_Abort(&move, id); }                        \
    static bool Active(int id) {                                               \
        return id >= 0 && id < MAX_AGENTS && move.casts[id].active;            \
    }                                                                          \
    void Init##Name##Skill(int w, int h) {                                     \
        (void)w; (void)h;                                                      \
        HTQ_Init(&move, Key, Clip, Range, Angle, Height, Recovery, Abort, Active); \
    }                                                                          \
    void Cast##Name##Skill(int id, Vector3 start, Vector3 aim, SkillParams s) { \
        HTQ_Cast(&move, id, start, aim, s);                                    \
    }                                                                          \
    void Update##Name##Skill(float dt, Vector3 pos, float radius) {             \
        (void)pos; (void)radius;                                               \
        HTQ_Update(&move, dt);                                                 \
    }                                                                          \
    void Draw##Name##Skill(void) { HTQ_Draw(&move, DrawPose); }                 \
    void Unload##Name##Skill(void) { HTQ_Abort(&move, -1); }                   \
    SKILL_EMPTY_PROJECTILE_API(Name)

#endif
