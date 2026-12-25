#ifndef ENVIRONMENT_VOLUMETRIC_FROXEL_FOG_H
#define ENVIRONMENT_VOLUMETRIC_FROXEL_FOG_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 6 — 3D Frustum-Aligned Froxel Volumetric Fog (160x90x64 RGBA16F).
// Unifies height/sigmoid fog, local fog volumes, carvers, directional sun shafts,
// and Clustered Forward+ point/spot light scattering into a single 3D texture
// sampled cleanly by opaques, water, and transparent VFX with zero depth-ordering seam.
// Automatically falls back to legacy volumetric_fog.fs below GFX_HIGH or without Vulkan compute.

#define FROXEL_GRID_X 160
#define FROXEL_GRID_Y 90
#define FROXEL_GRID_Z 64

void      FroxelFog_Init(void);
void      FroxelFog_InvalidateHistory(void);
void      FroxelFog_Shutdown(void);

// Run 3-pass compute pipeline: Inject -> Temporal Reproject -> Front-to-Back Scatter Raymarch.
void      FroxelFog_Update(Camera3D camera, float nearPlane, float farPlane);

void      FroxelFog_SetEnabled(bool enabled);
bool      FroxelFog_IsEnabled(void);
bool      FroxelFog_IsActive(void);
Texture2D FroxelFog_GetScatterVolume3D(void);
Vector4   FroxelFog_GetDepthParams(void); // (nearP, farP, zScale, zBias)

// Bind u_froxelFogTex, u_froxelFogEnabled, u_froxelDepthParams to any shader.
void      FroxelFog_BindToShader(Shader sh);

#endif // ENVIRONMENT_VOLUMETRIC_FROXEL_FOG_H
