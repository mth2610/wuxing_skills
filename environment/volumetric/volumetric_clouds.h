#ifndef ENVIRONMENT_VOLUMETRIC_CLOUDS_H
#define ENVIRONMENT_VOLUMETRIC_CLOUDS_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 6 — Temporal Volumetric Cloud Layer + Dynamic Cloud Shadow Map (GFX_ULTRA).
// Renders a quarter-res temporally reconstructed Worley-Perlin cloud layer with dual-lobe
// Henyey-Greenstein silver-lining scattering, plus a 512x512 world-space cloud shadow map.

void      VolumetricClouds_Init(int width, int height);
void      VolumetricClouds_Resize(int width, int height);
void      VolumetricClouds_Shutdown(void);

void      VolumetricClouds_Update(Camera3D camera);

void      VolumetricClouds_SetEnabled(bool enabled);
bool      VolumetricClouds_IsEnabled(void);
bool      VolumetricClouds_IsActive(void);
Texture2D VolumetricClouds_GetCloudTexture(void);
Texture2D VolumetricClouds_GetShadowMap(void);

#endif // ENVIRONMENT_VOLUMETRIC_CLOUDS_H
