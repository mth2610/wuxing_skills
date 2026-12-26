#ifndef POST_PROCESS_CONTACT_SHADOWS_H
#define POST_PROCESS_CONTACT_SHADOWS_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 4 — Screen-Space Contact Shadows (Micro-Occlusion along Sun Ray).
// Marches 10 steps in view/screen space against linear scene depth to ground boots,
// stone steps, hair braids, props, and foliage crevices where shadow-map bias would peter-pan.

void      ContactShadows_Init(int width, int height);
void      ContactShadows_Resize(int width, int height);
void      ContactShadows_Shutdown(void);

// Run compute raymarch against linear depth. Safe no-op below GFX_HIGH or without Vulkan compute.
void      ContactShadows_Build(Texture2D linearDepthTex, Camera3D camera, Vector3 sunToLightWorld);

void      ContactShadows_SetEnabled(bool enabled);
bool      ContactShadows_IsEnabled(void);
Texture2D ContactShadows_GetTexture(void);
bool      ContactShadows_IsActive(void);
bool      ContactShadows_HasValidResult(void);
void      ContactShadows_KeepActiveFromHistory(void);

#endif // POST_PROCESS_CONTACT_SHADOWS_H
