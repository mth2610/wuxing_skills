#ifndef ENVIRONMENT_ATMOSPHERE_LUT_H
#define ENVIRONMENT_ATMOSPHERE_LUT_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 6 — Hillaire (EGSR 2020) Physical Sky-Atmosphere LUT System.
// Computes 4 real-time atmospheric scattering LUTs via Vulkan compute shaders:
//   1. Transmittance LUT (256x64 RGBA16F) — Rayleigh + Mie + Ozone optical depth
//   2. Multi-Scattering LUT (32x32 RGBA16F) — isotropic infinite-order sky bounce
//   3. Sky-View LUT (192x108 RGBA16F) — full panoramic sky dome (feeds sky_dome.fs & IBL)
//   4. Aerial Perspective 3D LUT (32x32x32 RGBA16F) — distant horizon/mountain scattering

void      AtmosphereLUT_Init(void);
void      AtmosphereLUT_Shutdown(void);

// Recomputes transmittance/multi-scatter when atmosphere params change, and updates
// Sky-View + Aerial Perspective LUTs when sun/camera elevation or camera pose changes.
void      AtmosphereLUT_Update(Camera3D camera);
void      AtmosphereLUT_ForceRebuild(void);

// Registers the active MapSkyDome panorama for the current frame so the unified
// full-screen Aerial Perspective pass matches sky_dome.fs bit-for-bit at the horizon.
void      AtmosphereLUT_SetActiveSkyDome(Texture2D bakedSkyTex, bool hasBakedSky,
                                         float nightFloor, float moonVisibility);
void      AtmosphereLUT_PreFrame(void);
void      AtmosphereLUT_RenderAerialPerspective(Camera3D camera);
bool      AtmosphereLUT_IsAerialPassActive(void);

bool      AtmosphereLUT_IsReady(void);
Texture2D AtmosphereLUT_GetTransmittanceLUT(void);
Texture2D AtmosphereLUT_GetMultiScatterLUT(void);
Texture2D AtmosphereLUT_GetSkyViewLUT(void);
Texture2D AtmosphereLUT_GetAerialPerspective3D(void);

#endif // ENVIRONMENT_ATMOSPHERE_LUT_H
