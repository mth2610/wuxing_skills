#ifndef VC_SURFACE_BURN_H
#define VC_SURFACE_BURN_H

#include "raylib.h"
#include "core/composition/common/vc_params.h"

typedef enum VFX_SurfaceBurnMode {
    VFX_SURFACE_BURN_MODE_RADIAL = 0,
    VFX_SURFACE_BURN_MODE_PATH_AB,
    VFX_SURFACE_BURN_MODE_COUNT
} VFX_SurfaceBurnMode;

typedef struct VFX_SurfaceBurnConfig {
    VFX_SurfaceBurnMode mode;
    Vector3 source, target;          // XZ anchors, Y fallback when terrain is unavailable
    float radius, pathWidth;         // metres, pathWidth is the corridor half-width
    float spreadDuration, holdDuration, fadeDuration;
    float climbHeight, climbSpeed;   // metres above ground and m/s, zero height confines fire to ground
    float intensity, flameHeight;    // heat multiplier and typical flame height in metres
    int seed;                        // zero selects a fresh pattern on each cast
} VFX_SurfaceBurnConfig;

VFX_SurfaceBurnConfig VFX_SurfaceBurn_DefaultConfig(void);
VFX_SurfaceBurnConfig *VFX_SurfaceBurn_GetLiveConfig(void);
const char *VFX_SurfaceBurnMode_Name(VFX_SurfaceBurnMode mode);
int VFX_SurfaceBurn_GetParams(VFX_SurfaceBurnConfig *cfg, VFX_ParamDef *out, int max);
int VFX_ComposeSurfaceBurn(const VFX_SurfaceBurnConfig *cfg);
int VFX_ComposeSurfaceBurnRadial(Vector3 center, float radius, const VFX_SurfaceBurnConfig *cfg);
int VFX_ComposeSurfaceBurnPath(Vector3 a, Vector3 b, float halfWidth, const VFX_SurfaceBurnConfig *cfg);
void VFX_KillSurfaceBurn(int handle);
void VFX_SurfaceBurn_KillAll(void);
int VC_SurfaceBurn_GetActiveCount(void);
void VC_SurfaceBurn_Update(float dt);

#endif
