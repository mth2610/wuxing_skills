#ifndef POST_PROCESS_SMAA_H
#define POST_PROCESS_SMAA_H

#include "raylib.h"
#include <stdbool.h>

// Analytical SMAA 1x (Enhanced Subpixel Morphological Antialiasing):
// 3 lightweight LDR passes (Color/Luma Edge Detection -> Analytical Jimenez
// Trapezoid Weight Search -> Neighborhood Blending) with zero external LUT
// assets, zero temporal jitter/ghosting, and bit-exact preservation of
// interior surface textures (thatch, brick, bark, cloth, foliage).
void SMAA_Init(int width, int height);
void SMAA_Resize(int width, int height);
void SMAA_Shutdown(void);
void SMAA_SetEnabled(bool enabled);
bool SMAA_IsEnabled(void);
bool SMAA_IsAvailable(void);

// Resolves tone-mapped LDR texture `ldrTex` (width x height, bilinear-filtered)
// into the currently bound framebuffer (swapchain) at `outW x outH`.
// `subNativeSharpen` is >0 only when renderScale < 1.0 (0.0 at native scale).
bool SMAA_Resolve(Texture2D ldrTex, int outW, int outH, float subNativeSharpen);

#endif // POST_PROCESS_SMAA_H
