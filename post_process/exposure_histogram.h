#ifndef POST_PROCESS_EXPOSURE_HISTOGRAM_H
#define POST_PROCESS_EXPOSURE_HISTOGRAM_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 7 — 256-Bin Compute Log-Luminance Histogram Auto-Exposure.
// Strictly meters pre-VFX background HDR luminance so glowing spells cannot pump
// scene exposure (BRIGHT_BACKGROUND_VFX_SPEC.md §7.5), rejecting bottom 10% and top 2% outliers.

void      ExposureHistogram_Init(void);
void      ExposureHistogram_Shutdown(void);

// Update histogram & temporally adapted exposure multiplier from pre-VFX background HDR texture.
void      ExposureHistogram_Update(Texture2D bgHdrTex, float dt, float targetKey,
                                   float speedUp, float speedDown);

bool      ExposureHistogram_IsReady(void);
float     ExposureHistogram_GetAdaptedExposure(void);
Texture2D ExposureHistogram_GetExposureTexture(void);

#endif // POST_PROCESS_EXPOSURE_HISTOGRAM_H
