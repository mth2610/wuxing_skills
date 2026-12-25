#ifndef ENVIRONMENT_LOCAL_SHADOW_ATLAS_H
#define ENVIRONMENT_LOCAL_SHADOW_ATLAS_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 4 — Tiled Local Shadow Atlas for Clustered Spot / Point Lights.
// Allocates a single R32F 2048x2048 atlas (4x2 = 8 tiles of 512x512 on desktop,
// 1024x1024 = 256x256 tiles on MED/Android) with per-tile static caching so static
// torches/lanterns render once until invalidated.

#define LOCAL_SHADOW_MAX_TILES 8

typedef struct {
    Matrix  lightVP;
    Vector4 atlasRect; // (uOffset, vOffset, uScale, vScale)
    bool    active;
    bool    isStatic;
    bool    dirty;
} LocalShadowTile;

void      LocalShadowAtlas_Init(void);
void      LocalShadowAtlas_Shutdown(void);

// Reserve or update a tile slot [0..LOCAL_SHADOW_MAX_TILES-1].
bool      LocalShadowAtlas_SetSpotTile(int slot, Vector3 pos, Vector3 dir,
                                       float outerConeDeg, float range, bool isStatic);
void      LocalShadowAtlas_InvalidateTile(int slot);
void      LocalShadowAtlas_InvalidateAll(void);

// Begin/End capturing casters into a single dirty tile. Returns false if the tile
// is clean (cached static) or inactive so the caller skips re-rendering geometry.
bool      LocalShadowAtlas_BeginTileCapture(int slot);
void      LocalShadowAtlas_EndTileCapture(void);

Texture2D LocalShadowAtlas_GetTexture(void);
bool      LocalShadowAtlas_IsReady(void);
const LocalShadowTile *LocalShadowAtlas_GetTile(int slot);

// Bind u_localShadowAtlas, u_localShadowVPs[8], u_localShadowRects[8] to a Forward+ shader.
void      LocalShadowAtlas_BindToShader(Shader sh);

#endif // ENVIRONMENT_LOCAL_SHADOW_ATLAS_H
