#include "maps/toolkit/map_shadow_world.h"

#include "core/gfx_quality.h"
#include "environment/env_shadow.h"
#include "raymath.h"
#include "rlgl.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <math.h>

#define MAP_SHADOW_CACHE_CAPACITY 16

typedef struct MapShadowLocCache
{
    unsigned int shaderId;
    uintptr_t locsKey;
    int locShadowMap;
    int locStaticShadowMap;
    int locShadowEnabled;
    int locShadowFilterQuality;
    int locShadowThinFeatureBoost;
    int locStaticShadowEnabled;
    int locLightVP;
    int locShadowTexel;
    int locStaticLightVP;
    int locStaticShadowTexel;
    int locShadowMetrics;
    int locMeadowShadowFade;
} MapShadowLocCache;

static MapShadowLocCache s_shadowLocCache[MAP_SHADOW_CACHE_CAPACITY];
static int s_shadowLocCacheCount = 0;
static unsigned int s_shadowNextVictim = 0;

static const MapShadowLocCache *MapShadowGetOrPopulateCache(Shader shader)
{
    if (shader.id == 0 || !shader.locs || shader.id == rlGetShaderIdDefault())
        return NULL;

    int slot = -1;
    for (int i = 0; i < s_shadowLocCacheCount; ++i)
    {
        if (s_shadowLocCache[i].shaderId != shader.id) continue;
        if (s_shadowLocCache[i].locsKey == (uintptr_t)shader.locs)
            return &s_shadowLocCache[i];
        slot = i; // Reused backend ID, new location table.
        break;
    }
    if (slot < 0)
        slot = s_shadowLocCacheCount < MAP_SHADOW_CACHE_CAPACITY
             ? s_shadowLocCacheCount++ : (int)(s_shadowNextVictim++ % MAP_SHADOW_CACHE_CAPACITY);

    MapShadowLocCache *entry = &s_shadowLocCache[slot];
    entry->shaderId = shader.id;
    entry->locsKey = (uintptr_t)shader.locs;
    entry->locShadowMap = GetShaderLocation(shader, "shadowMap");
    entry->locStaticShadowMap = GetShaderLocation(shader, "staticShadowMap");
    entry->locShadowEnabled = GetShaderLocation(shader, "u_shadowEnabled");
    entry->locShadowFilterQuality = GetShaderLocation(shader, "u_shadowFilterQuality");
    entry->locShadowThinFeatureBoost = GetShaderLocation(shader, "u_shadowThinFeatureBoost");
    entry->locStaticShadowEnabled = GetShaderLocation(shader, "u_staticShadowEnabled");
    entry->locLightVP = GetShaderLocation(shader, "u_lightVP");
    entry->locShadowTexel = GetShaderLocation(shader, "u_shadowTexel");
    entry->locStaticLightVP = GetShaderLocation(shader, "u_staticLightVP");
    entry->locStaticShadowTexel = GetShaderLocation(shader, "u_staticShadowTexel");
    entry->locShadowMetrics = GetShaderLocation(shader, "u_shadowMetrics");
    entry->locMeadowShadowFade = GetShaderLocation(shader, "u_meadowShadowFade");
    return entry;
}

static inline void MapShadowSetFloatLoc(Shader shader, int loc, float value)
{
    if (loc >= 0)
        SetShaderValue(shader, loc, &value, SHADER_UNIFORM_FLOAT);
}

static inline void MapShadowSetMatrixLoc(Shader shader, int loc, Matrix value)
{
    if (loc >= 0)
        SetShaderValueMatrix(shader, loc, value);
}

void MapShadow_ConfigureShader(Shader shader)
{
    if (shader.id == 0 || shader.locs == NULL)
        return;

    const MapShadowLocCache *cache = MapShadowGetOrPopulateCache(shader);
    if (cache != NULL)
    {
        shader.locs[SHADER_LOC_MAP_OCCLUSION] = cache->locShadowMap;
        shader.locs[SHADER_LOC_MAP_HEIGHT] = cache->locStaticShadowMap;
    }
}

// Binds the Environment-owned shadow targets into the material's OCCLUSION / HEIGHT slots.
// The textures are BORROWED: never UnloadMaterial()/UnloadTexture() them from the map side.
// Call again whenever the Environment recreates a target (for example after
// EnvShadow_NeedsStaticCapture() turns true); a missing target (id 0) falls back to rlgl's
// default 1x1 texture so Vulkan descriptors never sample an unbound slot.
void MapShadow_AttachMaterial(Material *material)
{
    if (material == NULL || material->maps == NULL)
        return;

    Texture2D shadowMap = EnvShadow_GetShadowMap();
    Texture2D staticShadowMap = EnvShadow_GetStaticShadowMap();
    // Refresh metadata even when an ID is reused for a resized render target.
    // A missing target must also overwrite a previously valid borrowed ID.
    if (!shadowMap.id || !staticShadowMap.id)
    {
        const Texture2D fallback = {rlGetTextureIdDefault(), 1, 1, 1,
                                    PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        if (!shadowMap.id) shadowMap = fallback;
        if (!staticShadowMap.id) staticShadowMap = fallback;
    }
    material->maps[MATERIAL_MAP_OCCLUSION].texture = shadowMap;
    material->maps[MATERIAL_MAP_HEIGHT].texture = staticShadowMap;
}

// Must run inside the shader's active scope (BeginShaderMode ... EndShaderMode), like every
// other custom-uniform upload in this toolkit.
static void MapShadow_UpdateInternal(Shader shader, bool worldSpace)
{
    if (shader.id == 0)
        return;

    const MapShadowLocCache *cache = MapShadowGetOrPopulateCache(shader);
    if (cache == NULL)
        return;

    // A layer is only advertised to the shader when its target texture really exists.
    const Texture2D shadowMap = EnvShadow_GetShadowMap();
    const Texture2D staticMap = EnvShadow_GetStaticShadowMap();
    const int quality = (int)GfxQuality_Get();
    const bool unlit = (quality <= (int)GFX_UNLIT);
    const bool dynamicEnabled = !unlit && EnvShadow_IsEnabled() && shadowMap.id != 0;
    const bool staticEnabled = !unlit && EnvShadow_HasStaticCache() && staticMap.id != 0;
    const bool ultra = quality >= (int)GFX_ULTRA;
    const bool high = quality >= (int)GFX_HIGH;
    const bool med = quality >= (int)GFX_MED;

    MapShadowSetFloatLoc(shader, cache->locShadowEnabled, dynamicEnabled ? 1.0f : 0.0f);
    // ULTRA uses PCSS contact-hardening (quality=3.0); HIGH uses adaptive 3x3 C1 B-spline PCF (2.0);
    // MED uses smooth bilinear (1.0); LOW uses fast bilinear (0.0).
    MapShadowSetFloatLoc(shader, cache->locShadowFilterQuality,
                         ultra ? 3.0f : high ? 2.0f : med ? 1.0f : 0.0f);
    MapShadowSetFloatLoc(shader, cache->locShadowThinFeatureBoost, high ? 0.10f : med ? 0.05f
                                                                                      : 0.0f);
    MapShadowSetFloatLoc(shader, cache->locStaticShadowEnabled, staticEnabled ? 1.0f : 0.0f);

    if (cache->locMeadowShadowFade >= 0)
    {
#ifdef __ANDROID__
        const bool meadowCastersActive = dynamicEnabled && high;
#else
        const bool meadowCastersActive = dynamicEnabled && med;
#endif
        float fadeVec[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        if (meadowCastersActive)
        {
            const Vector3 focus = EnvShadow_GetFocus();
            const float halfExtent = EnvShadow_GetHalfExtent();
            float fadeStart = 0.0f, fadeEnd = 0.0f;
            MapShadow_ComputeMeadowFade(high, halfExtent, 0.0f, &fadeStart, &fadeEnd);
            fadeVec[0] = focus.x;
            fadeVec[1] = focus.z;
            fadeVec[2] = fadeStart;
            fadeVec[3] = fadeEnd;
        }
        SetShaderValue(shader, cache->locMeadowShadowFade, fadeVec, SHADER_UNIFORM_VEC4);
    }

    const bool needMetrics = cache->locShadowMetrics >= 0;
    const bool needDynamicVP = dynamicEnabled && (needMetrics || cache->locLightVP >= 0);
    const bool needStaticVP = staticEnabled && (needMetrics || cache->locStaticLightVP >= 0);
    const float dynTexel = shadowMap.width > 0 ? 1.0f / (float)shadowMap.width : 1.0f / 1024.0f;
    const float statTexel = staticMap.width > 0 ? 1.0f / (float)staticMap.width : 1.0f / 512.0f;
    if (dynamicEnabled) MapShadowSetFloatLoc(shader, cache->locShadowTexel, dynTexel);
    if (staticEnabled) MapShadowSetFloatLoc(shader, cache->locStaticShadowTexel, statTexel);
    if (!needDynamicVP && !needStaticVP)
        return;

    // This project's custom MyBeginMode3D stores the view transform in rlgl's
    // transform matrix. DrawMesh consequently supplies material shaders with
    // `matModel = model * view`, so their `fragPosition` varying is in that
    // shader/view space despite its historical world-space name. Fold the
    // inverse view into both light matrices, exactly like ground_shadow.c does
    // for immediate geometry.
    // Instanced nature shaders already construct positions in absolute world space.
    const Matrix worldFromShaderSpace = worldSpace ? (Matrix){0} : MatrixInvert(rlGetMatrixTransform());

    float shadowMetrics[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    if (needDynamicVP)
    {
        const Matrix dynVP = worldSpace ? EnvShadow_GetLightVP() : MatrixMultiply(worldFromShaderSpace, EnvShadow_GetLightVP());
        if (needMetrics)
        {
            const float r0Sq = fmaxf(dynVP.m0 * dynVP.m0 + dynVP.m4 * dynVP.m4 + dynVP.m8 * dynVP.m8, 1e-12f);
            const float r2Sq = fmaxf(dynVP.m2 * dynVP.m2 + dynVP.m6 * dynVP.m6 + dynVP.m10 * dynVP.m10, 1e-12f);
            shadowMetrics[0] = dynTexel * 2.0f / sqrtf(r0Sq);
            shadowMetrics[1] = 0.5f * sqrtf(r2Sq);
        }
        MapShadowSetMatrixLoc(shader, cache->locLightVP, dynVP);
    }

    if (needStaticVP)
    {
        const Matrix statVP = worldSpace ? EnvShadow_GetStaticLightVP() : MatrixMultiply(worldFromShaderSpace, EnvShadow_GetStaticLightVP());
        if (needMetrics)
        {
            const float r0Sq = fmaxf(statVP.m0 * statVP.m0 + statVP.m4 * statVP.m4 + statVP.m8 * statVP.m8, 1e-12f);
            const float r2Sq = fmaxf(statVP.m2 * statVP.m2 + statVP.m6 * statVP.m6 + statVP.m10 * statVP.m10, 1e-12f);
            shadowMetrics[2] = statTexel * 2.0f / sqrtf(r0Sq);
            shadowMetrics[3] = 0.5f * sqrtf(r2Sq);
        }
        MapShadowSetMatrixLoc(shader, cache->locStaticLightVP, statVP);
    }
    if (cache->locShadowMetrics >= 0)
        SetShaderValue(shader, cache->locShadowMetrics, shadowMetrics, SHADER_UNIFORM_VEC4);
}

void MapShadow_UpdateShader(Shader shader)
{
    MapShadow_UpdateInternal(shader, false);
}

void MapShadow_UpdateWorldShader(Shader shader)
{
    MapShadow_UpdateInternal(shader, true);
}
