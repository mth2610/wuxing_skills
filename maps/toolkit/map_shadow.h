#ifndef MAP_SHADOW_H
#define MAP_SHADOW_H

#include "raylib.h"
#include <stdbool.h>

// Connects a map-owned material shader to Environment's directional shadow.
// Configure once after loading the shader. Refresh material attachments before
// drawing: quality changes can replace targets while models remain loaded.
// Push the shared matrix/enable state within the active receiving shader.
void MapShadow_ConfigureShader(Shader shader);
void MapShadow_AttachMaterial(Material *material);
void MapShadow_UpdateShader(Shader shader);

// Shared radial fade window [fadeStart, fadeEnd] (world metres around dynamic shadow focus)
// used by both meadow shadow casters (smooth per-blade taper, zero chunk seams) and terrain
// receivers (luminance-matched analytical turf canopy occlusion beyond caster fade).
static inline void MapShadow_ComputeMeadowFade(bool highTier, float halfExtent,
                                               float meadowShadowDist,
                                               float *outFadeStart, float *outFadeEnd)
{
    const float cap = highTier ? 16.5f : 10.5f;
    const float distScale = highTier ? 1.0f : 0.65f;
    float endDist = (meadowShadowDist > 0.0f) ? (meadowShadowDist * distScale) : cap;
    if (endDist > cap) endDist = cap;
    const float cascadeLimit = (halfExtent > 2.0f) ? (halfExtent - 1.0f) : 1.0f;
    if (endDist > cascadeLimit) endDist = cascadeLimit;
    if (endDist < 0.0f) endDist = 0.0f;
    if (outFadeEnd) *outFadeEnd = endDist;
    if (outFadeStart) *outFadeStart = endDist * 0.58f;
}

#endif // MAP_SHADOW_H
