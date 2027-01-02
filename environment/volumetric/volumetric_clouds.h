#ifndef ENVIRONMENT_VOLUMETRIC_CLOUDS_H
#define ENVIRONMENT_VOLUMETRIC_CLOUDS_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 6 — Quarter-resolution cached volumetric cloud layer (GFX_ULTRA).
// Renders layered value noise with dual-lobe Henyey-Greenstein scattering.
// GetShadowMap is retained for compatibility; no cloud-shadow target is produced here.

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
