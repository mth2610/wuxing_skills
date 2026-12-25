#ifndef POST_PROCESS_MOTION_BLUR_H
#define POST_PROCESS_MOTION_BLUR_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 7 — McGuire Tile-Max Per-Object & Camera Motion Blur.
// Uses Phase 2 G-Buffer UV velocity + linear depth for depth-aware reconstruction blur
// so dashing characters & sweeping blades streak cleanly without bleeding over static UI/scenery.

void      MotionBlur_Init(int width, int height);
void      MotionBlur_Resize(int width, int height);
void      MotionBlur_Shutdown(void);

void      MotionBlur_SetEnabled(bool enabled);
void      MotionBlur_SetStrength(float strength); // [0.0 .. 1.0], default 0.5
bool      MotionBlur_IsEnabled(void);

Texture2D MotionBlur_Apply(Texture2D sceneTex, Texture2D velocityTex, Texture2D linearDepthTex);

#endif // POST_PROCESS_MOTION_BLUR_H
