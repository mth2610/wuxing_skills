#ifndef POST_PROCESS_SSR_H
#define POST_PROCESS_SSR_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 5 — Hi-Z Stochastic Screen-Space Reflections (VNDF GGX + Spatiotemporal Resolve).
// Produces half-resolution RGBA16F reflection radiance (.rgb) + confidence (.a),
// consumed by water_surface.fs and Forward+ specular surfaces (wet stone, armor, glazed roofs).

void      SSR_Init(int width, int height);
void      SSR_Resize(int width, int height);
void      SSR_InvalidateHistory(void);
void      SSR_Shutdown(void);

// Trace & resolve reflections using previous-frame/current HDR color + Hi-Z pyramid.
// Safe no-op below GFX_HIGH or without Vulkan compute.
void      SSR_Render(Texture2D sceneColorTex, Texture2D linearDepthTex,
                     Texture2D gbufferNormalTex, Texture2D velocityTex,
                     Camera3D camera);

void      SSR_SetEnabled(bool enabled);
bool      SSR_IsEnabled(void);
Texture2D SSR_GetTexture(void);
bool      SSR_IsActive(void);
bool      SSR_HasValidHistory(void);
void      SSR_KeepActiveFromHistory(void);

#endif // POST_PROCESS_SSR_H
