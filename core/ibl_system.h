#ifndef CORE_IBL_SYSTEM_H
#define CORE_IBL_SYSTEM_H

#include "raylib.h"
#include <stdbool.h>

// AAA Phase 3 — Real-Time Dynamic Sky IBL & Local Parallax Reflection Probes.
// - Precomputes 128x128 2D Split-Sum GGX + Charlie Sheen BRDF LUT once at init.
// - Bakes active sky + ground-bounce into a 64x64 RGBA16F cubemap (5 mips),
//   prefilters GGX specular roughness mips via compute, and reduces mip 0 into
//   9 L2 Spherical Harmonic RGB irradiance coefficients.
// - Supports up to 16 map-authored box-projected local reflection probes.

#define IBL_MAX_LOCAL_PROBES 16
#define IBL_SH_COEFF_COUNT   9

typedef struct {
    Vector3 center;
    Vector3 halfExtents;
    float   blendDistance;
    float   intensity;
    unsigned int cubemapTexId; // 0 = tint/ambient override only
    Color   ambientTint;
    bool    active;
} IBLReflectionProbe;

void      IBL_Init(void);
void      IBL_Shutdown(void);

// Call once per frame before Forward+ lighting pass. Only re-bakes sky cubemap
// and SH irradiance when Environment lighting/sun/ground bounce changes (or forced).
void      IBL_Update(void);
void      IBL_ForceRebuild(void);
void      IBL_SetSkyViewLutTexture(unsigned int texId);

bool      IBL_IsReady(void);
Texture2D IBL_GetBrdfLut(void);
Texture2D IBL_GetSpecularCubemap(void);
void      IBL_GetIrradianceSH9(Vector4 outCoeffs[IBL_SH_COEFF_COUNT]);

// Bind BRDF LUT, prefiltered specular cubemap, and L2 SH coefficients to a shader
// inside BeginShaderMode(sh) or per-frame shader setup. Uses SetShaderValueTexture
// so rlvk tracks descriptor sampler slots automatically.
void      IBL_BindToShader(Shader sh, int brdfSlot, int specCubeSlot);

// Bind only u_iblEnabled + u_iblSH[9] (zero texture sampler bindings; safe for
// fixed-sampler-layout map shaders like map_surface.fs and tree_foliage.fs).
void      IBL_BindSHOnly(Shader sh);

// Local Reflection Probe pool (map interiors, pavilions, caves, courtyards)
int       IBL_AddLocalProbe(const IBLReflectionProbe *probe);
void      IBL_ClearLocalProbes(void);
int       IBL_GetLocalProbeCount(void);
const IBLReflectionProbe *IBL_GetLocalProbe(int index);

#endif // CORE_IBL_SYSTEM_H
