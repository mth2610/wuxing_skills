#ifndef POST_PROCESS_GTAO_H
#define POST_PROCESS_GTAO_H

#include "raylib.h"
#include <stdbool.h>

// Render-thread only. Init/Resize use FULL scene dimensions; allocate AO
// targets lazily on the first valid render. Call at a frame boundary.
void GTAO_Init(int width, int height);
void GTAO_Resize(int width, int height);
void GTAO_Shutdown(void);

void GTAO_SetEnabled(bool enabled);
// User override from Graphics Settings: -1 = follow tier/map default, 0 = force OFF, 1 = force ON.
void GTAO_SetUserOverride(int overrideMode);
int  GTAO_GetUserOverride(void);
// True if AO is enabled and the horizon shader/config are available. Does
// not require allocated AO targets, so it can drive depth snapshot requests.
bool GTAO_IsEnabled(void);
bool GTAO_IsExplicitlyEnabled(void);

// At 2D time after SceneTargets_SnapshotDepth(): input is CURRENT positive
// linear view-Z at full scene size or half size rounded up.
// Use the scene's perspective camera. Returns a depth-sized borrowed texture
// (RGB visibility 0.25..1, alpha 1), raw AO if denoise unavailable, or {0}
// if disabled/unavailable. Valid until the next render/resize/shutdown.
Texture2D GTAO_Render(Texture2D linearDepth, Camera3D camera);
// Same contract. A positive outer radius in metres adds a short-range contact lobe.
Texture2D GTAO_RenderWithRadius(Texture2D linearDepth, Camera3D camera, float radiusMeters);
// AAA Phase 2: G-Buffer Normal + Bent Normal variant (outputs .r=AO, .gb=Oct World Bent Normal).
Texture2D GTAO_RenderEx(Texture2D linearDepth, Texture2D gbufferNormalRM, Camera3D camera, float radiusMeters);
// Cached AO+BentNormal texture from this frame's pre-lighting or post pass.
Texture2D GTAO_GetCurrentTexture(void);
void      GTAO_SetAmbientOnlyMode(bool enabled);
bool      GTAO_IsAmbientOnlyMode(void);

#endif // POST_PROCESS_GTAO_H
