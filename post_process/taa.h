#ifndef POST_PROCESS_TAA_H
#define POST_PROCESS_TAA_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 2: Full-Motion TAA & TSR-Lite temporal upscaler.
// Uses per-object Thin G-Buffer motion vectors + unjittered analytical camera
// depth reprojection + 5-tap Catmull-Rom bicubic history + VFX reactive mask.
void TAA_Init(int width, int height);
void TAA_Resize(int width, int height);
void TAA_SetOutputSize(int displayWidth, int displayHeight); // Optional TSR-Lite target resolution
void TAA_Shutdown(void);

void TAA_SetEnabled(bool enabled);
void TAA_InvalidateHistory(void);
void TAA_ReleaseTargets(void);
bool TAA_IsEnabled(void); // True when the current frame selected temporal AA.
bool TAA_HasValidHistory(void); // True once >= 2 consecutive frames resolved (safe to skip FXAA / enable RCAS).

// Call exactly once at the frame boundary, after setting the quality tier
// and after SceneTargets resize, before any scene framebuffer/camera is open.
// History allocation is lazy and may happen here.
// Jitter advances only when the camera has settled. Idle history is released
// after 300 inactive NextFrame calls; a short movement burst retains it.
void TAA_NextFrame(Camera3D camera, int width, int height);

// Returns current frame's subpixel jitter in pixels [-0.5, +0.5]. Zero when TAA is off.
void TAA_GetJitterPixels(float *outJitterX, float *outJitterY);

// Accumulates scene color at a stable camera pose. Call after the scene ends
// and before bloom/composite, once per frame. Falls back to currHdr when inactive.
// A repeated call with the same input in a frame returns the cached result.
// Call InvalidateHistory at frame boundaries for camera cuts/map changes.
// Requires existing compatible taa.fs (u_historySamples is required).
// Caller uses standard 2D state (depth test off, depth mask and blending on).
Texture2D TAA_Resolve(Texture2D currHdr);

#endif // POST_PROCESS_TAA_H
