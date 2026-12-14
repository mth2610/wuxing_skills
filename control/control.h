// control/control.h
// Player controller (MODULES_ROADMAP.md Module 4) — the INPUT (device) layer
// is separated from the INTENT (gameplay) layer so touch/gamepad/network can
// later replace Control_ReadIntent without touching Control_Apply (net/ will
// serialize PlayerIntent as-is). CONTROL_API.md will document the contract.
//
// Owns: movement (khinh công), jump, dash, thiền định, and casting the 4
// equipped skills through core/skill_manager (cooldown gate here, mana gate
// inside CastSkill). Does NOT own: basic attack + camera + all rendering —
// those stay in game/ (they drive character animation and VFX, which pure
// logic must not touch).
#ifndef CONTROL_H
#define CONTROL_H

#include "raylib.h"
#include <stdbool.h>

typedef struct {
    Vector2 moveDir;       // camera-relative XZ move direction (unnormalized ok)
    bool    jump;
    bool    glideHeld;     // Hold SPACE while descending -> Khinh Công Lướt Gió
    bool    dash;
    bool    meditate;
    bool    parry;         // F key / touch deflect-guard
    int     castSkillSlot; // -1 = none; 0..4 = Agent.equippedSkills slot
    // Basic attack (đấm/đá/chưởng): 0 = none, else BasicAttackType + 1
    // (offset so a zeroed intent means "no attack"). Carried in the intent
    // so net/ replicates melee; the EXECUTION stays outside control —
    // game/ runs it locally, the net host runs it for remote players.
    int     basicAttack;
    Vector3 aimPoint;      // ground point being aimed at (mouse ray / auto-target)
    // Optional client-authoritative kinematic pose for zero-rubberband P2P:
    bool    hasClientPose;
    bool    clientInAir;
    bool    clientDashing;
    Vector3 clientPos;
    float   clientYaw;
} PlayerIntent;

// Attach the controller to an agent in the entities pool.
void Control_Init(int agentId);
int  Control_GetAgentId(void);

// Keyboard mapping needs the isometric camera yaw to turn WASD into world
// XZ; the camera pointer (optional, may be NULL) enables the mouse-ray
// aimPoint. Call every frame before Control_ReadIntent.
void Control_SetCamera(float yawRadians, const Camera3D *camera);

// Device → intent. Keyboard/mouse today: WASD move, SPACE jump, LEFT SHIFT
// dash, G meditate, keys 1-4 cast equipped slots 0-3.
PlayerIntent Control_ReadIntent(void);

// Intent → entities/skill_manager calls. Movement respects
// Entity_GetSpeedMult and is skipped while airborne/crowd-controlled (the
// entities module owns position during those). Casting checks
// SkillManager_CanCast, then CastSkill (which spends mana), then triggers
// the cooldown.
void Control_Apply(const PlayerIntent *in, float dt);

// Facing yaw (radians) — updated while moving, held otherwise. For the
// rendering side (character model orientation).
float Control_GetYaw(void);

// Snap facing toward a world point (e.g. game/'s basic attack turning the
// character toward its auto-found target).
void Control_FaceTowards(Vector3 point);
void Control_UpdateFacingFromIntent(const PlayerIntent *in);

// Zone-rule hook (game/ computes the rule, control just consumes a number):
// multiplies the cooldown armed after a successful cast. 1.0 = normal;
// e.g. Thủy trong Sông → 0.5. Reset it every frame from game/.
void Control_SetCastCooldownMult(float mult);

// Cast feedback for the render side: returns the skillIndex of the cast
// that actually fired since the last call (mana+cooldown gates passed),
// or -1. game/ consumes it to play the character's cast animation —
// control is pure logic and cannot touch character/VFX itself.
int Control_ConsumeCastFired(void);
int Control_ConsumeJumpFired(void);

// Temporary movement damping (game/ sets it per frame): scales walk speed,
// e.g. 0.35 while an attack/cast swing plays so the feet stop sliding
// through the animation. 1.0 = normal; reset every frame like the cooldown
// mult.
void Control_SetMoveSpeedMult(float mult);

// Skill level provider hook (game/ sets it: PvE returns 1..10 from
// PlayerProfile, PvP returns 1 for 100% fair-play normalization).
typedef int (*ControlSkillLevelFn)(int skillIndex);
void Control_SetSkillLevelProvider(ControlSkillLevelFn fn);

// Full skill scaling provider (level, milestone, quantity, sizeScale, dmgMult, cdMult).
typedef void (*ControlSkillScalingFn)(int skillIndex, int *outLevel, int *outMilestone,
                                      int *outQuantity, float *outSizeScale,
                                      float *outDamageMult, float *outCooldownMult);
void Control_SetSkillScalingProvider(ControlSkillScalingFn fn);

#endif // CONTROL_H
