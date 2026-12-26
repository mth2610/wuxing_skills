// core/gfx_settings.h
// Persistent player-facing graphics settings (presets + fine-grained AAA overrides).
// Pure C99 state + atomic JSON persistence (zero malloc, zero raylib/GPU dependency).
#ifndef CORE_GFX_SETTINGS_H
#define CORE_GFX_SETTINGS_H

#include "core/gfx_quality.h"
#include <stdbool.h>
#include <stdint.h>

#define GFX_SETTINGS_VERSION      1
#define GFX_SETTINGS_DEFAULT_PATH "assets/saves/gfx_settings.json"
#define GFX_RENDER_SCALE_COUNT    6
#define GFX_FPS_CAP_COUNT         5

typedef enum {
    GFX_PRESET_AUTO   = 0,  // Platform default + dynamic auto-downgrade + adaptive scale
    GFX_PRESET_LOW    = 1,  // GFX_LOW  (68% scale, basic shadows, FXAA, height fog)
    GFX_PRESET_MED    = 2,  // GFX_MED  (78% scale, med shadows, FXAA, height fog)
    GFX_PRESET_HIGH   = 3,  // GFX_HIGH (100% scale, CSM, Contact Shadows, GTAO, SSR, Froxel, TAA)
    GFX_PRESET_ULTRA  = 4,  // GFX_ULTRA (100% scale, CSM+PCSS, GTAO, SSR, SSGI, Froxel, Clouds, TAA)
    GFX_PRESET_CUSTOM = 5   // User-customized combination
} GfxPreset;

typedef enum {
    GFX_AA_OFF  = 0,
    GFX_AA_FXAA = 1,
    GFX_AA_TAA  = 2,
    GFX_AA_SMAA = 3
} GfxAAMode;

typedef enum {
    GFX_SHADOW_OFF   = 0,
    GFX_SHADOW_LOW   = 1,
    GFX_SHADOW_MED   = 2,
    GFX_SHADOW_HIGH  = 3,
    GFX_SHADOW_ULTRA = 4
} GfxShadowLevel;

typedef enum {
    GFX_FOG_OFF        = 0,
    GFX_FOG_HEIGHT     = 1,
    GFX_FOG_VOLUMETRIC = 2
} GfxFogLevel;

typedef struct {
    int            version;
    GfxPreset      preset;
    GfxQuality     baseQuality;       // GFX_LOW..GFX_ULTRA (material/world LOD tier)
    bool           autoQuality;       // Dynamic GfxQuality_UpdateAuto

    // Display & Performance
    float          renderScale;       // 0.68, 0.72, 0.78, 0.85, 0.92, 1.00
    bool           adaptiveScale;     // Dynamic render scale down/up within budget
    int            fpsCap;            // 30, 45, 60, 120, or 0 (unlimited)

    // Lighting, Shadows & Reflections
    GfxShadowLevel shadowQuality;     // OFF, LOW, MED, HIGH, ULTRA
    bool           contactShadows;    // Screen-space micro contact shadows (Vulkan compute)
    bool           gtaoEnabled;       // Ground-Truth Ambient Occlusion
    bool           ssrEnabled;        // Hi-Z Stochastic SSR (Vulkan compute)
    bool           ssgiEnabled;       // Half-res 1-Bounce SSGI (Vulkan compute)

    // Atmosphere & Volumetrics
    GfxFogLevel    fogQuality;        // OFF, HEIGHT, VOLUMETRIC (+ 3D Froxel on Vulkan)
    bool           volumetricClouds;  // Temporal Volumetric Clouds (Vulkan compute)

    // Post-Processing & Anti-Aliasing
    GfxAAMode      aaMode;            // OFF, FXAA, TAA, SMAA
    int            tonemapMode;       // 0=ACES, 1=AgX, 2=ACES 2.0
    bool           bloomEnabled;      // HDR Dual-Filter Bloom
    bool           dofEnabled;        // Physical Thin-Lens Bokeh DoF
    bool           motionBlurEnabled; // Tile-Max Per-Object Motion Blur
} GfxSettings;

// Persistence control: call with false BEFORE InitGlobal for headless / capture / autotest
// sessions so automated runs never read or mutate the player's saved config on disk.
void GfxSettings_SetPersistenceEnabled(bool enabled);
bool GfxSettings_IsPersistenceEnabled(void);

// Initialize global graphics settings: populates platform defaults, optionally loads JSON,
// honors WUXING_GFX_QUALITY env override without clobbering disk, and updates GfxQuality.
void GfxSettings_InitGlobal(const char *savePath);

// Read-only view of current active settings + monotonic revision bumped on every change.
const GfxSettings *GfxSettings_Get(void);
uint32_t           GfxSettings_GetRevision(void);
uint32_t           GfxSettings_GetSaveCount(void);

// Populate a struct with canonical values for a preset (AUTO, LOW, MED, HIGH, ULTRA).
void      GfxSettings_FillPreset(GfxSettings *out, GfxPreset preset);
GfxPreset GfxSettings_DefaultPreset(void);
GfxPreset GfxSettings_DetectPreset(const GfxSettings *s);

// Apply a preset (preserves user's chosen fpsCap), update GfxQuality, and persist if enabled.
void GfxSettings_ApplyPreset(GfxPreset preset);

// Apply customized settings (clamps invalid values, auto-detects preset vs CUSTOM),
// updates GfxQuality, and persists if enabled.
void GfxSettings_UpdateCustom(const GfxSettings *next);

// Convenience setters (preserve other fields, bump revision, persist if enabled).
void GfxSettings_SetFpsCap(int fpsCap);
void GfxSettings_SetTonemapMode(int tonemapMode);
void GfxSettings_SetDoFEnabled(bool enabled);
void GfxSettings_SetMotionBlurEnabled(bool enabled);

// Reset everything (including fpsCap) to platform default preset and persist.
void GfxSettings_ResetDefaults(void);

// Called by main loop when GfxQuality_UpdateAuto downgrades the resolved tier under load
// (only adjusts derived renderScale/shadow tier while preset == GFX_PRESET_AUTO; never writes disk).
void GfxSettings_SyncFromAutoQuality(GfxQuality resolvedTier);

// Called when debug hotkey [L] cycles GfxQuality directly (updates in-memory view, never writes disk).
void GfxSettings_SyncFromExternalQuality(GfxQuality externalTier);

// Dependency queries so Hi-Z pyramid & Thin G-Buffer activate when custom toggles need them
// even on LOW/MED base quality tiers.
bool GfxSettings_NeedsHiZ(void);
bool GfxSettings_NeedsGBuffer(void);

// True when compiled with Vulkan compute backend support.
bool GfxSettings_HasVulkanCompute(void);

// Discrete ladder helpers shared between core and UI.
float GfxSettings_GetRenderScaleRung(int index);
int   GfxSettings_GetRenderScaleIndex(float scale);
float GfxSettings_SnapRenderScale(float scale);
int   GfxSettings_GetFpsCapOption(int index);
int   GfxSettings_GetFpsCapIndex(int fpsCap);
int   GfxSettings_SanitizeFpsCap(int fpsCap);

// Normalized [0..1] estimated GPU workload heuristic for UI load indicator.
float GfxSettings_EstimateGpuLoad01(const GfxSettings *s);

// Direct file load/save (atomic temp-file rename; pure C99).
bool GfxSettings_LoadFromFile(GfxSettings *out, const char *filePath);
bool GfxSettings_SaveToFile(const GfxSettings *s, const char *filePath);
bool GfxSettings_SaveGlobal(void);

#endif // CORE_GFX_SETTINGS_H
