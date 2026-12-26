#ifndef POST_PROCESS_SSGI_H
#define POST_PROCESS_SSGI_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 5 — Half-Resolution 1-Bounce Screen-Space Global Illumination (GFX_ULTRA).
// Captures colored indirect diffuse bounce (fireballs lighting nearby walls, warm courtyard stone,
// emerald bamboo bounce onto robes) via Hi-Z cosine-hemisphere marching + A-Trous temporal denoise.

void      SSGI_Init(int width, int height);
void      SSGI_Resize(int width, int height);
void      SSGI_InvalidateHistory(void);
void      SSGI_Shutdown(void);

// Safe no-op below GFX_ULTRA or without Vulkan compute.
void      SSGI_Render(Texture2D sceneColorTex, Texture2D linearDepthTex,
                      Texture2D gbufferNormalTex, Texture2D velocityTex,
                      Camera3D camera);

void      SSGI_SetEnabled(bool enabled);
bool      SSGI_IsEnabled(void);
Texture2D SSGI_GetTexture(void);
bool      SSGI_IsActive(void);
bool      SSGI_HasValidHistory(void);
void      SSGI_KeepActiveFromHistory(void);

#endif // POST_PROCESS_SSGI_H
