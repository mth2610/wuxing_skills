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
// True if AO is enabled and the horizon shader/config are available. Does
// not require allocated AO targets, so it can drive depth snapshot requests.
bool GTAO_IsEnabled(void);
bool GTAO_IsExplicitlyEnabled(void);

// At 2D time after SceneTargets_SnapshotDepth(): input is CURRENT positive
// linear view-Z at ceil(sceneWidth/2) x ceil(sceneHeight/2), not raw depth.
// Use the same perspective camera as the scene. Returns borrowed texture
// (RGB visibility 0.25..1, alpha 1), raw AO if denoise unavailable, or {0}
// if disabled/unavailable. Valid until the next render/resize/shutdown.
Texture2D GTAO_Render(Texture2D linearDepth, Camera3D camera);

#endif // POST_PROCESS_GTAO_H
