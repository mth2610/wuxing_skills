#ifndef POST_PROCESS_HIZ_PYRAMID_H
#define POST_PROCESS_HIZ_PYRAMID_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 2 — Compute Hierarchical-Z (Hi-Z) Min/Max Linear Depth Pyramid.
// Ping-pong pair of mipmapped R16G16F textures (.r = minZ, .g = maxZ in view-space metres).
// Current frame's pyramid drives GTAO, SSR, SSGI, and Clustered Light culling;
// previous frame's pyramid drives Phase 7 GPU occlusion culling before the Pre-Pass.
// Zero dynamic runtime allocations; safe no-op on non-Vulkan / low tiers.

void      HiZ_Init(int width, int height);
void      HiZ_Resize(int width, int height);
void      HiZ_Shutdown(void);

// Build current frame's min/max pyramid from linear view-Z depth (after Pre-Pass or SnapshotDepth).
// Swaps current <-> previous ping-pong slots cleanly at build time.
bool      HiZ_Build(Texture2D linearDepth);
// Build at most maxMips levels (e.g. 4 for quarter-res SSR, saving 2 compute dispatches).
bool      HiZ_BuildMaxMips(Texture2D linearDepth, int maxMips);
void      HiZ_InvalidateHistory(void);

bool      HiZ_IsReady(void);
bool      HiZ_HasPrevious(void);
Texture2D HiZ_GetCurrentTexture(void);
Texture2D HiZ_GetPreviousTexture(void);
int       HiZ_GetMipCount(void);
int       HiZ_GetWidth(void);
int       HiZ_GetHeight(void);

#endif // POST_PROCESS_HIZ_PYRAMID_H
