// core/gfx_debug.h
// Unified graphics debug views and A/B pass-isolation flags across maps,
// environment, and post-processing modules. Pure C99, zero GPU dependencies.
#ifndef CORE_GFX_DEBUG_H
#define CORE_GFX_DEBUG_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    GFX_DEBUG_NONE             = 0,
    GFX_DEBUG_SOLID_WHITE      = 1,  // Geometry / alpha coverage mask (white on black/sky)
    GFX_DEBUG_ALBEDO           = 2,  // Unlit base color / texture albedo
    GFX_DEBUG_WORLD_NORMAL     = 3,  // Normal visualization (N * 0.5 + 0.5)
    GFX_DEBUG_DIRECT_DIFFUSE   = 4,  // Direct diffuse lighting only
    GFX_DEBUG_INDIRECT_DIFFUSE = 5,  // Indirect / hemisphere ambient lighting only
    GFX_DEBUG_SPECULAR         = 6,  // Specular + sheen + backlit rim only
    GFX_DEBUG_SHADOW           = 7,  // Shadow visibility factor (0..1)
    GFX_DEBUG_CASCADE_LOD      = 8,  // LOD / shadow cascade / coverage diagnostic
    GFX_DEBUG_AO_BUFFER        = 9,  // Material AO (surfaces) / GTAO visibility (postFX)
    GFX_DEBUG_CLUMP_TIER       = 10, // Vegetation clump / tier / variant color
    GFX_DEBUG_VELOCITY         = 11, // Screen-space motion vector (TAA velocity)
    GFX_DEBUG_REPROJ_HISTORY   = 12, // TAA reprojection / history weight / disocclusion
    GFX_DEBUG_WATER_DEPTH      = 13, // Water linear depth / shore distance
    GFX_DEBUG_WATER_FRESNEL    = 14, // Water Fresnel reflectance
    GFX_DEBUG_WATER_REFLECTION = 15, // Water reflection color
    GFX_DEBUG_HDR_PRE_TONEMAP  = 16, // Pre-tonemap linear HDR
    GFX_DEBUG_GRAYBOX          = 17, // Uniform neutral grey (0.5) albedo with real lighting
    GFX_DEBUG_COUNT
} GfxDebugView;

// Bitmask passed to shaders as u_gfxDebugFlags (bit indices match GLSL checks).
enum {
    GFX_DEBUG_FLAG_NO_MAT_AO        = 1u << 0,
    GFX_DEBUG_FLAG_INDIRECT_ONLY    = 1u << 1,
    GFX_DEBUG_FLAG_FLAT_WATER_NORM  = 1u << 2,
    GFX_DEBUG_FLAG_FREEZE_WIND      = 1u << 3,
};

typedef struct {
    GfxDebugView view;
    bool noGtao;
    bool noMatAo;
    bool noGrassShadow;
    bool indirectOnly;
    bool noGrade;
    bool noTonemap;
    bool freezeWind;
    bool flatWaterNormal;
    bool noSharpen;
    int  lockGrassLod; // -1 = unlocked, 0/1/2 = forced grass LOD
} GfxDebugState;

// Lazily initializes from WUXING_DEBUG_* environment variables on first access.
const GfxDebugState *GfxDebug_Get(void);
GfxDebugView         GfxDebug_GetView(void);
uint32_t             GfxDebug_GetShaderFlags(void);
void                 GfxDebug_SetView(GfxDebugView view);
void                 GfxDebug_CycleView(int delta);
const char          *GfxDebug_GetViewName(GfxDebugView view);

// True when the active debug view should bypass tonemap/color-grade/bloom/GTAO
// so raw shader diagnostic outputs arrive unmodified on screen.
bool GfxDebug_BypassPostGrading(void);

#endif // CORE_GFX_DEBUG_H
