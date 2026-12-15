#ifndef CHARACTER_WEAPON_TRAIL_H
#define CHARACTER_WEAPON_TRAIL_H

#include "raylib.h"
#include <stdbool.h>

#define WEAPON_TRAIL_MAX_POINTS 48

typedef struct {
    Vector3 base;
    Vector3 tip;
    float   age;
    float   alpha;
} WeaponTrailPoint;

typedef struct {
    WeaponTrailPoint points[WEAPON_TRAIL_MAX_POINTS]; // newest first; do not reorder
    int              count;
    Vector3          prevBase;       // previous sampled frame, not last emitted node
    Vector3          prevTip;
    bool             hasPrev;
    float            minSpeed;       // Speed in m/s to trigger trail (e.g. 2.0f)
    float            maxAge;         // Trail duration in seconds (e.g. 0.22f)
    Color            glowColor;      // Element/weapon glow aura tint (legacy fallback)
    Color            coreColor;      // Hot razor cutting edge tint (legacy fallback)
    int              slashPreset;    // VFX_SlashPreset (0..count-1), or -1 for legacy quad path
    float            widthScale;     // Outward blade-tip scale multiplier (default 1.0f)
    float            glowScale;      // Shader glow multiplier (default 1.0f)
    bool             overrideActive; // Temporary skill override active
    int              overridePreset;
    float            overrideWidthScale;
    float            overrideGlowScale;
    float            overrideTimer;
    bool             enabled;
} WeaponTrail;

// Initializes default weapon trail settings
void WeaponTrail_Init(WeaponTrail *trail);

// Resets/clears active trail points
void WeaponTrail_Reset(WeaponTrail *trail);

// Sets custom element colors (aura glow & razor core for legacy fallback)
void WeaponTrail_SetColors(WeaponTrail *trail, Color glowColor, Color coreColor);

// Sets the GPU slash shader preset (VFX_SlashPreset, or -1 for legacy quad trail)
void WeaponTrail_SetPreset(WeaponTrail *trail, int slashPreset);

// Sets outward blade-width multiplier (1.0f = physical blade length)
void WeaponTrail_SetWidthScale(WeaponTrail *trail, float widthScale);

// Temporarily overrides trail preset/width/glow during a skill swing (auto-expires)
void WeaponTrail_PushSkillOverride(WeaponTrail *trail, int slashPreset,
                                   float widthScale, float glowScale, float duration);

// Immediately clears any active temporary skill override
void WeaponTrail_ClearSkillOverride(WeaponTrail *trail);

// Updates and samples new blade ribbon points if moving or attacking
void WeaponTrail_Sample(WeaponTrail *trail, Matrix weaponWorldMat, Vector3 localBase, Vector3 localTip, float dt, bool forceEmit);

// Fades remaining points when weapon is idle or unequipped
void WeaponTrail_Fade(WeaponTrail *trail, float dt);

// Release shared GPU texture on the render thread before graphics shutdown.
// Safe to call repeatedly; recreated lazily on the next Draw.
void WeaponTrail_ReleaseResources(void);

// Renders the blade ribbon using sweep slash emission shader & texture
void WeaponTrail_Draw(const WeaponTrail *trail);

#endif // CHARACTER_WEAPON_TRAIL_H
