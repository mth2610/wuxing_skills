#ifndef POST_PROCESS_DOF_H
#define POST_PROCESS_DOF_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 7 — Physical Thin-Lens Bokeh Depth of Field (Character Creator / Portraits / Cutscenes).
// Computes signed Circle of Confusion (CoC), runs Golden-Angle bokeh gather at half-res,
// and composites smoothly without foreground halo bleed.

typedef struct {
    bool  enabled;
    float focusDistance; // Metres to focal plane
    float focalLengthMm; // e.g. 50.0 mm
    float apertureFStop; // e.g. 2.8 (smaller = stronger bokeh)
    float maxBlurPx;     // Max disc radius in pixels (e.g. 12.0)
} DoFConfig;

void      DoF_Init(int width, int height);
void      DoF_Resize(int width, int height);
void      DoF_Shutdown(void);

void      DoF_SetConfig(DoFConfig config);
DoFConfig DoF_GetConfig(void);
bool      DoF_IsEnabled(void);

// Applies Bokeh DoF to sceneTex using linearDepthTex, returning either the filtered texture
// or sceneTex directly when disabled/unavailable.
Texture2D DoF_Apply(Texture2D sceneTex, Texture2D linearDepthTex);

#endif // POST_PROCESS_DOF_H
