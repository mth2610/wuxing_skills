#version 330

#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_APPROACH) || defined(MAP_SURFACE_REGION)
// Terrain is a receiver only. Keep the sample tight to contact edges with true sin(theta) offset.
#define MAP_SHADOW_NORMAL_OFFSET_TEXELS 0.35
#define MAP_DYNAMIC_SHADOW_RADIUS 1.0
#else
// Architectural roofs/walls use tight sin(theta) normal offset (1.20 texels) and C1 B-spline
// static shadow filtering so roof eaves stay tightly attached with smooth penumbrae.
#define MAP_SHADOW_NORMAL_OFFSET_TEXELS 1.20
#define MAP_DYNAMIC_SHADOW_RADIUS 1.0
#define MAP_STATIC_SHADOW_FILTER_CAP 2
#endif
#define MAP_SHADOW_NEAR_PRIORITY 1
#include "maps/toolkit/shaders/map_shadow.glsl"

#include "environment/shaders/cloud_shadow.glsl"
#include "environment/shaders/aerial_perspective.glsl"
#include "core/shaders/common/pbr_wuxia.glsl"
#ifndef MAP_SURFACE_NO_CLUSTERED
#include "core/shaders/common/clustered_lights.glsl"
#endif
#include "core/shaders/common/specular_aa.glsl"
uniform sampler2D u_cloudNoise;
uniform mat4 u_worldFromView;
uniform float u_iblEnabled;
uniform vec4  u_iblSH[9];
uniform int u_surfaceDebug;
uniform int u_gfxDebugView;
uniform int u_gfxDebugFlags;
uniform float u_surfaceNight;
uniform vec3 u_surfaceHaze;
uniform float u_surfaceAerialSkip;
#ifdef MAP_SURFACE_REGION
uniform sampler2D u_regionMacroTex;
uniform vec4 u_regionMacroBounds; // xy = minXZ, zw = invSpanXZ
uniform float u_hasRegionMacro;
uniform float u_regionWaterY;
#endif
#if defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
uniform vec4 u_lamp;
#ifndef MAP_SURFACE_NO_STONE_WEATHER
uniform float u_stoneWeather; // 0 off, <1 fired brick, 1 dressed stone; set per baked bucket / textured prim
#endif
#endif
in vec3 surfaceWorld;
in vec2 fragUV;
#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_REGION) || defined(MAP_SURFACE_TREE) || defined(MAP_SURFACE_APPROACH) || defined(MAP_CART_ROAD) || defined(MAP_SURFACE_BATCH) || (defined(MAP_SURFACE_VILLAGE) && (!defined(VILLAGE_SURFACE_GRAIN_LUT) || !defined(MAP_SURFACE_NO_STONE_WEATHER)))
#include "core/shaders/common/noise.glsl"
#endif
#ifdef MAP_SURFACE_TREE
#include "maps/toolkit/shaders/tree_bark.glsl"
#endif
#ifdef MAP_SURFACE_TERRAIN
in vec2 fragSurfaceData;
#endif
#if defined(MAP_SURFACE_REGION) || defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_TREE)
in vec3 terrainNormal;
#endif
in vec4 fragColor;
in vec3 fragPosition;
in vec4 fragLightSpace;
in vec4 fragStaticLightSpace;

uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 u_surfaceLightDir;
uniform float u_surfaceShadowStrength;
uniform vec3 u_surfaceSunColor;
uniform vec3 u_surfaceSkyAmbient;
uniform vec3 u_surfaceGroundAmbient;
uniform vec3 u_surfaceUpView;

out vec4 finalColor;

#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_REGION) || defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE) || defined(MAP_SURFACE_TREE) || defined(MAP_SURFACE_APPROACH) || defined(MAP_CART_ROAD)
#include "maps/toolkit/shaders/terrain_relief.glsl"
#endif
#if (defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)) && !defined(MAP_SURFACE_NO_STONE_WEATHER)
// Same world-space weathering field as prop_lit rocks (no new sampler: see maps/docs/LANDMINES.md cloud-sampler trap).
#include "maps/toolkit/shaders/rock_weathering.glsl"
#endif

#if defined(MAP_SURFACE_VILLAGE) && defined(VILLAGE_SURFACE_GRAIN_LUT)
uniform sampler2D u_surfaceGrain;
#endif

#if defined(MAP_SURFACE_TERRAIN) && defined(TERRAIN_SURFACE_GRAIN_LUT)
uniform sampler2D u_surfaceGrain;
uniform float u_hasSurfaceGrain;

// LUT-backed hillside relief for MAP_SURFACE_TERRAIN when u_surfaceGrain.gr is guaranteed bound,
// eliminating all procedural vnoise() code from the hot terrain SPIR-V (keeps SIMD16 occupancy).
vec3 MapSurfaceHillsideLod(vec2 p, float pxSize, out float relief)
{
    vec2 q = mat2(0.80, -0.60, 0.60, 0.80) * p;
    float macroRidge = texture(u_surfaceGrain, q * (0.016 / 16.0)).g;
    float stand = (pxSize < 1.5)
        ? texture(u_surfaceGrain, q * (0.053 / 16.0)).g
        : (0.500 * texture(u_surfaceGrain, q * (0.053 / 14.0)).r + 0.1875);
    float canopyBump = (pxSize < 2.4)
        ? (texture(u_surfaceGrain, (q * 0.14 + vec2(macroRidge * 2.5)) * (1.0 / 14.0)).r - 0.5)
        : 0.0;
    float brushVis = 1.0 - smoothstep(0.45, 1.6, pxSize);
    float brush = 0.4375;
    if (brushVis > 0.005) {
        vec2 bp = q * 0.38 + stand * 2.0;
        float bRaw = 0.500 * texture(u_surfaceGrain, bp * (1.0 / 14.0)).r + 0.1875;
        brush = mix(0.4375, bRaw, brushVis);
    }
    float clump = smoothstep(0.22, 0.68, stand * 0.52 + brush * 0.22 + macroRidge * 0.26);
    float macroWeight = 1.0 - smoothstep(6.0, 18.0, pxSize);
    float standWeight = 1.0 - smoothstep(2.0, 8.0, pxSize);
    relief = macroRidge * 16.5 * macroWeight + stand * 6.4 * standWeight
           + canopyBump * 1.10 * standWeight + brush * 0.34;
    vec3 sunlitSlope = vec3(1.16, 1.10, 0.88);
    vec3 shadedGroves = vec3(0.46, 0.68, 0.60);
    return mix(sunlitSlope, shadedGroves, clump)
         * (0.74 + 0.28 * macroRidge + 0.32 * brush + 0.16 * canopyBump);
}
#elif defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_REGION)
float MapSurfaceFbm2Oct(vec2 p)
{
    float v = 0.500 * vnoise(p);
    p = WUXING_FBM_ROT * p * 2.0;
    v += 0.250 * vnoise(p);
    return v + 0.0625;
}

// Shared hillside relief keeps near grid and regional tiles seamless at their border.
// Fades subpixel brush/fine octaves to their exact analytical mean as world footprint grows,
// while giving distant peaks realistic forested ridge/gully relief and canopy texture.
vec3 MapSurfaceHillsideLod(vec2 p, float pxSize, out float relief)
{
    vec2 q = mat2(0.80, -0.60, 0.60, 0.80) * p;
    float macroRidge = MapSurfaceFbm2Oct(q * 0.016);
    float stand = (pxSize < 1.5)
        ? MapSurfaceFbm2Oct(q * 0.053)
        : (0.500 * vnoise(q * 0.053) + 0.1875);
    float canopyBump = (pxSize < 2.4) ? (vnoise(q * 0.14 + macroRidge * 2.5) - 0.5) : 0.0;
    float brushVis = 1.0 - smoothstep(0.45, 1.6, pxSize);
    float brush = 0.4375;
    if (brushVis > 0.005) {
        vec2 bp = q * 0.38 + stand * 2.0;
        float bRaw = 0.500 * vnoise(bp) + 0.1875;
        brush = mix(0.4375, bRaw, brushVis);
    }
    float clump = smoothstep(0.22, 0.68, stand * 0.52 + brush * 0.22 + macroRidge * 0.26);
    // Physical world-meter macro ridge & forested-canopy bump so distant cones catch real directional relief
    float macroWeight = 1.0 - smoothstep(6.0, 18.0, pxSize);
    float standWeight = 1.0 - smoothstep(2.0, 8.0, pxSize);
    relief = macroRidge * 16.5 * macroWeight + stand * 6.4 * standWeight
           + canopyBump * 1.10 * standWeight + brush * 0.34;
    vec3 sunlitSlope = vec3(1.16, 1.10, 0.88);
    vec3 shadedGroves = vec3(0.46, 0.68, 0.60);
    return mix(sunlitSlope, shadedGroves, clump)
         * (0.74 + 0.28 * macroRidge + 0.32 * brush + 0.16 * canopyBump);
}

vec3 MapSurfaceHillside(vec2 p, out float relief)
{
    return MapSurfaceHillsideLod(p, 0.0, relief);
}
#endif

#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_REGION)
#include "maps/toolkit/shaders/meadow_palette.glsl"
#endif

#ifdef MAP_SURFACE_TERRAIN

// Parameterized terrain mask uniforms (configured per-world in C; zero-span disables optional features).
uniform vec4 u_surfaceBounds;   // (minX, minZ, invSpanX, invSpanZ)
uniform vec4 u_streamWave;      // (centerZ, ampZ, phaseX, freqX)
uniform vec4 u_streamRange;     // (xIn0, xIn1, xOut0, xOut1); xOut1 <= xIn0 disables stream
uniform vec4 u_paddyRect;       // (minX, maxX, minZ, maxZ); maxX <= minX disables field
uniform vec4 u_paddyGrid;       // (furrowOriginX, furrowFreq, dikeOriginZ, dikePitch)
uniform vec4 u_paddyGridNS;     // (dikeOriginX, dikePitchX, 0, 0); pitch <= 0.01 disables N-S dike mask
uniform vec4 u_clayGradient;    // (zStart, zEnd, 0, 0)
uniform vec3 u_clayColorA;
uniform vec3 u_clayColorB;

float MapSurfaceStreamMask(vec2 p)
{
    if (u_streamRange.w <= u_streamRange.x) return 0.0;
    float center = u_streamWave.x + u_streamWave.y * sin((p.x + u_streamWave.z) * u_streamWave.w);
    return (1.0 - smoothstep(0.6, 3.1, abs(p.y - center)))
         * smoothstep(u_streamRange.x, u_streamRange.y, p.x)
         * (1.0 - smoothstep(u_streamRange.z, u_streamRange.w, p.x));
}
#endif

#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_APPROACH)
#include "maps/toolkit/shaders/terrain_surface.glsl"
// Shared corridor shading parameters (set via MapSurface_SetRoadParams).
uniform vec4 u_roadStyle;       // (gravelExposure, shoulderGravel, gravelTintMix, dampContrast)
uniform vec4 u_roadDetail;      // (looseStrength, rutDepth, wetBase, reliefScale)
uniform vec4 u_roadEdge;        // (rutStrength, edgeBreakup, vergeMix, alphaFeather)
uniform vec3 u_roadGravelDark;
uniform vec3 u_roadGravelLight;
uniform vec3 u_roadVergeTint;
#endif
#ifdef MAP_SURFACE_TERRAIN
#ifndef TERRAIN_SURFACE_GRAIN_LUT
uniform sampler2D u_surfaceGrain;
uniform float u_hasSurfaceGrain;
#endif
#ifdef TERRAIN_EARTH_TEXTURE
uniform sampler2D u_earthGrain;
#endif
#endif

void main()
{
#ifdef MAP_SURFACE_TERRAIN
    vec2 p = fragUV;
    vec2 uv = clamp((p - u_surfaceBounds.xy) * u_surfaceBounds.zw, vec2(0.002), vec2(0.998));
    vec3 masks = texture(texture0, uv).rgb;
    float rooted = masks.b;
    masks.b = MapSurfaceStreamMask(p);
    // Sample compact native-res tiling grain+noise LUT (1 MB vs 16.8 MB mask) when bound:
    //   surfFine (.a = grain, .r = speckle) + surfMacro (.g = cover FBM, .b = sediment bed.x)
    // replaces 6 procedural vnoise() calls with just 2 hardware-filtered fetches total!
    vec2 pDx = dFdx(p), pDy = dFdy(p);
    float axX = length(pDx), axY = length(pDy);
    float footprint = max(axX, axY);
    float fine = 1.0 - smoothstep(0.06, 0.22, footprint);
#ifdef TERRAIN_SURFACE_GRAIN_LUT
    vec2 surfFine = texture(u_surfaceGrain, p / vec2(4.8, 3.6)).ar;
    float grain = surfFine.x - 0.765;
    float speckle = (fine > 0.005) ? (surfFine.y - 0.5) : 0.0;
    vec2 macroUV = (mat2(0.80, 0.60, -0.60, 0.80) * p) * (1.0 / 120.0);
    vec2 surfMacro = texture(u_surfaceGrain, macroUV).gb;
    float cover = surfMacro.x - 0.5;
    vec2 bed = vec2(surfMacro.y, (fine > 0.005 || masks.b > 0.001) ? surfFine.y : 0.5);
#else
    float grain;
    float cover;
    float speckle;
    vec2 bed;
    if (u_hasSurfaceGrain > 0.5) {
        vec2 surfFine = texture(u_surfaceGrain, p / vec2(4.8, 3.6)).ar;
        grain = surfFine.x - 0.765;
        speckle = (fine > 0.005) ? (surfFine.y - 0.5) : 0.0;
        vec2 macroUV = (mat2(0.80, 0.60, -0.60, 0.80) * p) * (1.0 / 120.0);
        vec2 surfMacro = texture(u_surfaceGrain, macroUV).gb;
        cover = surfMacro.x - 0.5;
        bed = vec2(surfMacro.y, (fine > 0.005 || masks.b > 0.001) ? surfFine.y : 0.5);
    } else {
        grain = texture(texture0, p / vec2(4.8, 3.6)).a - 0.765;
        cover = MapSurfaceFbm2Oct(p * 0.13) - 0.5;
        speckle = (fine > 0.005) ? (vnoise(p * 3.4) - 0.5) : 0.0;
        bed = TerrainSedimentLod(p, fine > 0.005 || masks.b > 0.001);
    }
#endif
    float field = 0.0;
    if (u_paddyRect.y > u_paddyRect.x && u_paddyRect.w > u_paddyRect.z) {
        float pWarp = 0.55 * cover + 0.32 * (bed.x - 0.5);
        field = smoothstep(u_paddyRect.x, u_paddyRect.x + 1.8, p.x + pWarp)
              * (1.0 - smoothstep(u_paddyRect.y - 1.4, u_paddyRect.y, p.x + pWarp))
              * smoothstep(u_paddyRect.z, u_paddyRect.z + 1.4, p.y + pWarp)
              * (1.0 - smoothstep(u_paddyRect.w - 2.0, u_paddyRect.w, p.y + pWarp));
    }
    float dirt = 0.0;
#ifdef TERRAIN_EARTH_TEXTURE
    {
        float grains = 1.0 - smoothstep(0.019, 0.069, max(0.25 * footprint, min(axX, axY)));
        // Dense rooted turf away from roads/streams/paddies has near-zero exposed soil;
        // skip the multi-tap TEX_EARTH micro-grain fetch there while keeping 100% fidelity on exposed earth.
        if (grains > 0.005 && (masks.r > 0.001 || masks.b > 0.001 || field > 0.001 || rooted < 0.90)) {
#ifdef TERRAIN_PACKED_EARTH_GRAVEL
            float packedClods = bed.y;
            dirt = TerrainGrainPacked(u_earthGrain, p * (1.0 / 2.4), pDx * (1.0 / 2.4), pDy * (1.0 / 2.4),
                                      smoothstep(0.32, 0.68, bed.x), packedClods) * grains;
            if (u_hasSurfaceGrain > 0.5 && (fine > 0.005 || masks.b > 0.001)) bed.y = packedClods;
#else
            dirt = TerrainGrain(u_earthGrain, p * (1.0 / 2.4), pDx * (1.0 / 2.4), pDy * (1.0 / 2.4),
                                smoothstep(0.32, 0.68, bed.x)) * grains;
#endif
        }
    }
#endif
    float stream = 0.0;
    float road = 0.0;
    if (masks.r > 0.001 || masks.b > 0.001) {
        float breakup = 0.42 * cover + 0.26 * speckle * fine + 0.16 * grain
                      + 0.28 * (bed.y - 0.5) * fine + 0.30 * dirt;
        if (masks.b > 0.001)
            stream = smoothstep(0.09, 0.84, masks.b + breakup * smoothstep(0.0, 0.18, masks.b));
        if (masks.r > 0.001)
            road = smoothstep(0.10, 0.86, masks.r + breakup * smoothstep(0.0, 0.18, masks.r));
    }
    float rut = masks.g * smoothstep(0.12, 0.76, bed.x + cover * 0.65) * (1.0 - stream);
    float wet = 0.0;
    float flooded = 0.0;
    float parcel = field * (1.0 - road);
    float relief = 0.0;
    {
        float bank = fragSurfaceData.x;
        float shoreNoise = cover * 0.22 + (bed.x - 0.5) * 0.18;
        wet = bank * (1.0 - smoothstep(-0.22, 0.22, surfaceWorld.y + shoreNoise));
        float bankDamp = bank * (1.0 - smoothstep(0.06, 0.52, surfaceWorld.y + shoreNoise));
        float furrow = 0.5;
        if (field > 0.0001 && u_paddyGrid.w > 0.01) {
            furrow = 0.5 + 0.5 * cos((p.x - u_paddyGrid.x) * u_paddyGrid.y + cover * 1.08 + speckle * 0.36);
            float row = mix(0.5, furrow, fine);
            float pitch = u_paddyGrid.w;
            float ridge = floor((p.y - u_paddyGrid.z + pitch * 0.5) / pitch);
            float dike = abs(p.y - u_paddyGrid.z - ridge * pitch - 0.13 * sin(p.x * 0.53 + ridge));
            float dikeNS = 1.0;
            if (u_paddyGridNS.y > 0.01) {
                float pitchX = u_paddyGridNS.y;
                float ridgeX = floor((p.x - u_paddyGridNS.x + pitchX * 0.5) / pitchX);
                float distX = abs(p.x - u_paddyGridNS.x - ridgeX * pitchX - 0.10 * sin(p.y * 0.36 + ridgeX * 2.1));
                dikeNS = smoothstep(0.28, 0.86, distX);
            }
            flooded = parcel * smoothstep(0.28, 0.86, dike) * dikeNS
                    * smoothstep(0.18, 0.62, 0.81 - 0.59 * row - cover + 0.48 * (bed.x - 0.5) + 0.12 * speckle * fine);
        }
        wet = max(wet, parcel * 0.32 + flooded * 0.65);
        relief = 0.023 * furrow * field * (1.0 - masks.r);
        // Fold bankDamp immediately into soil below via wet/damp multiplier
        masks.g = bankDamp;
    }
    float regional = fragSurfaceData.y;
    vec3 soil = fragColor.rgb * (1.0 + grain * 0.68 + cover * 0.31);
    float loose = max(parcel, (1.0 - rooted) * 0.48) * (1.0 - 0.75 * flooded) * (1.0 - 0.48 * rut);
    soil *= 1.0 - wet * 0.36 - masks.g * 0.12;
    soil = mix(soil, vec3(0.28, 0.25, 0.20) * (0.90 + 0.20 * bed.x), wet * 0.32);
    soil *= 1.0 + loose * (1.48 * dirt + (bed.y - 0.5) * 0.24 * fine + (bed.x - 0.5) * 0.30);
    soil = mix(soil, vec3(0.32, 0.245, 0.155) * (0.94 + 0.14 * bed.x), parcel * 0.56);

    float nonCorridor = 1.0 - max(road, stream);
    relief += (bed.x - 0.5) * 0.024 * loose * nonCorridor;
    float micro = (0.009 * grain + 0.014 * speckle) * (1.0 - flooded) * nonCorridor
                + loose * nonCorridor * (0.013 * dirt + 0.012 * (bed.y - 0.5));
    float chipDetail = 1.0 - smoothstep(0.018, 0.068, footprint);
    {
        float roadW = road * (1.0 - regional);
        float streamW = stream * (1.0 - regional);
        if (roadW > 0.001 || streamW > 0.001) {
            float shoulder = 4.0 * road * (1.0 - road);
            bool needRoadRock = (roadW > 0.025 && u_roadDetail.w > 0.001 && chipDetail > 0.01 &&
                                 max(u_roadStyle.x, shoulder * u_roadStyle.y) > 0.005);
            bool needStreamRock = (streamW > 0.025 && chipDetail > 0.01);
#if defined(TERRAIN_EARTH_TEXTURE) && defined(TERRAIN_PACKED_EARTH_GRAVEL)
            vec2 rock = (needRoadRock || needStreamRock) ? TerrainGravelPacked(u_earthGrain, p) : vec2(0.0);
#else
            vec2 rock = (needRoadRock || needStreamRock) ? TerrainGravel(p) : vec2(0.0);
#endif
            if (roadW > 0.001) {
                float clayBlend = (u_clayGradient.y > u_clayGradient.x)
                    ? smoothstep(u_clayGradient.x, u_clayGradient.y, p.y) : 0.0;
                vec3 clay = mix(u_clayColorA, u_clayColorB, clayBlend);
                clay *= 0.99 + grain * 0.56 + cover * 0.24 + speckle * 0.15 * fine - rut * 0.24;
                if (u_roadDetail.w > 0.001) {
                    float roadChips = 0.0, rMac = 0.0, rMic = 0.0;
                    clay = TerrainShadeCorridorWithRock(
                        clay, grain, bed, dirt, cover, speckle, fine,
                        needRoadRock ? chipDetail : 0.0, 1.0, rut, shoulder, max(0.85, wet),
                        u_roadStyle, u_roadDetail, u_roadGravelDark, u_roadGravelLight,
                        rock, roadChips, rMac, rMic);
                    float rwScale = roadW * (1.0 - stream);
                    relief += rMac * rwScale;
                    micro += rMic * rwScale;
                }
                soil = mix(soil, clay, roadW);
            }
            if (streamW > 0.001) {
                float streamChips = 0.0, sMac = 0.0, sMic = 0.0;
                float streamWet = max(wet, smoothstep(0.12, 0.33, -cover) * 0.48);
                vec3 streamBed = TerrainShadeCorridorWithRock(
                    soil, grain, bed, dirt, cover, speckle, fine, needStreamRock ? chipDetail : 0.0,
                    1.0, 0.0, 0.0, streamWet,
                    vec4(1.0, 0.0, 1.0, 0.21), vec4(1.0, 0.0, 1.0, 1.0),
                    vec3(0.43, 0.37, 0.31), vec3(0.69, 0.61, 0.50),
                    rock, streamChips, sMac, sMic);
                relief += sMac * streamW;
                micro += sMic * streamW;
                soil = mix(soil, streamBed, streamW);
                wet = max(wet, stream * streamWet);
            }
        }
    }

    float eligible = (1.0 - road) * (1.0 - stream) * (1.0 - parcel);
    float colony = 0.0;
    if (eligible > 0.001) {
        colony = textureLod(texture0, uv, 2.0).b;
        soil = MeadowGround(soil, MeadowCanopyColor(fragColor.a), rooted, colony,
                            eligible, length(fragPosition));
    }
    vec3 terrainGeomN = normalize(terrainNormal);
    if (regional > 0.0) {
        float hillsideHeight = 0.0;
        vec3 hillside = MapSurfaceHillsideLod(p, footprint, hillsideHeight);
#ifdef TERRAIN_SURFACE_GRAIN_LUT
        float hillGrain = textureGrad(u_surfaceGrain, p * 0.2, pDx * 0.2, pDy * 0.2).a;
#else
        float hillGrain = textureGrad(texture0, p * 0.2, pDx * 0.2, pDy * 0.2).a;
#endif
        float regFine = 1.0 - smoothstep(0.08, 0.35, footprint);
        vec3 farSoil = fragColor.rgb * hillside * (1.0 + (hillGrain - 0.765) * 0.80 + cover * 0.22 * regFine);
        // Match MAP_SURFACE_REGION's MeadowGround handoff so s_terrain -> s_region has zero border seam.
        float farSlopeOk = smoothstep(0.58, 0.86, terrainGeomN.y);
        vec3 farCanopy = MeadowCanopyColor(MeadowHabitat(p));
        float farColony = clamp(0.66 + 0.34 * cover, 0.32, 1.0);
        vec3 farMeadow = MeadowGround(farSoil, farCanopy, farColony, farColony, farSlopeOk, length(fragPosition));
        farSoil = mix(farSoil, farMeadow, farSlopeOk * 0.88);
        soil = mix(soil, farSoil, regional);
        relief = mix(relief, hillsideHeight, regional);
        micro = mix(micro, (0.009 * (hillGrain - 0.765) + 0.014 * speckle) * regFine, regional);
    }
    // Precompute scalar turf occlusion weight and foothill strata albedo factors now so
    // grain/cover/bed/colony/eligible/p die BEFORE TerrainRelief, Shadows, Cloud, and SH9.
    float terrainReliefWeight = chipDetail * (1.0 - regional);
    float terrainUpDot = dot(terrainGeomN, u_surfaceUpView);
    float terrainTurfWeight = mix(colony * eligible,
                                  smoothstep(0.50, 0.78, terrainUpDot) * 0.65,
                                  regional)
                            * clamp(0.86 + 0.30 * (grain + 0.235) + 0.16 * cover, 0.70, 1.15);
    vec4 color = vec4(soil * colDiffuse.rgb, 1.0);
    float hillElev = smoothstep(1.8, 7.5, surfaceWorld.y);
    if (hillElev > 0.001) {
        float hillUp = clamp(terrainUpDot, -1.0, 1.0);
        float steep = 1.0 - smoothstep(0.52, 0.90, hillUp);
        float hillFlow = smoothstep(0.15, 0.72, -cover + 0.45 * (bed.x - 0.5)) * hillElev;
        color.rgb = mix(color.rgb, vec3(0.24, 0.34, 0.23) * (0.90 + 0.18 * bed.x), hillFlow * (1.0 - steep * 0.5) * 0.46);
        float strataLine = 0.5 + 0.5 * sin(surfaceWorld.y * 1.85 + cover * 4.2 + p.x * 0.08);
        vec3 strataCol = mix(vec3(0.32, 0.36, 0.34), vec3(0.52, 0.50, 0.44), clamp(0.45 + cover * 0.7 + strataLine * 0.28, 0.0, 1.0));
        color.rgb = mix(color.rgb, strataCol * (0.90 + 0.18 * bed.x), steep * hillElev * 0.76);
    }
#elif defined(MAP_SURFACE_REGION)
    vec2 regP = surfaceWorld.xz;
    vec2 grainUV = fragUV * 1.08;
    vec2 grainDx = dFdx(grainUV), grainDy = dFdy(grainUV);
    vec2 grainWidth = abs(grainDx) + abs(grainDy);
    float detail = (1.0 - smoothstep(0.30, 1.40, max(grainWidth.x, grainWidth.y))) * 0.80;
    float grain = (detail > 0.001) ? textureGrad(texture0, grainUV, grainDx, grainDy).a : 0.765;
    float pxSize = max(length(dFdx(regP)), length(dFdy(regP)));
    float regFine = 1.0 - smoothstep(0.08, 0.35, pxSize);
    // Medium-scale (2..20m) band-limited terrain detail tier: bridges near grass & far hillsides
    float regMedBand  = 1.0 - smoothstep(0.55, 4.2, pxSize);
    float regTuftBand = 1.0 - smoothstep(0.22, 1.8, pxSize);
    float regMediumPatch = (regMedBand > 0.005) ? MapSurfaceFbm2Oct(regP * 0.095 + vec2(4.3, -2.7)) : 0.4375;
    float regCover = (regMediumPatch - 0.4375) * (1.15 * regMedBand);
    float regTuftGrain = (regTuftBand > 0.005) ? (vnoise(regP * 0.58) - 0.5) * regTuftBand : 0.0;
    float regSpeckle = (regFine > 0.005) ? (vnoise(regP * 3.4) - 0.5) : 0.0;
    float relief;
    vec3 hillside = MapSurfaceHillsideLod(regP, pxSize, relief);
    float regMicro = (0.009 * (grain - 0.765) + 0.014 * regSpeckle) * regFine + regTuftGrain * 0.018;
    float regWet = 0.0;
    vec3 regBaseSoil = fragColor.rgb * hillside *
                       (1.0 + (grain - 0.765) * detail + regCover * 0.24 + regTuftGrain * 0.18);
    vec4 color = vec4(regBaseSoil * colDiffuse.rgb, 1.0);
#elif defined(MAP_SURFACE_TREE)
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb, 1.0);
    vec2 barkDx = dFdx(fragUV), barkDy = dFdy(fragUV);
    vec2 footprint = abs(barkDx) + abs(barkDy);
    bool blade = fragUV.x >= 0.0;
    float height = 0.0;
    if (blade) {
        float side = abs(fragUV.x - 0.5);
        color.rgb *= 1.08 - side * 0.29;
        // Subtle world-space botanical hue/value diversity across landmark foliage pillows
        float crownVar = vnoise(surfaceWorld.xz * 0.48 + vec2(surfaceWorld.y * 0.24));
        color.rgb *= mix(vec3(0.88, 1.04, 0.96), vec3(1.14, 1.06, 0.78), crownVar);
        float nearLeaf = 1.0 - smoothstep(0.025, 0.13, max(footprint.x, footprint.y));
        if (nearLeaf > 0.0) {
            float t = fragUV.y;
            float rib = 1.0 - smoothstep(0.005, 0.025, side);
            float v = (t - side * (0.34 + 0.39 * side)) * 8.0;
            float vein = (1.0 - smoothstep(0.012, 0.105, abs(fract(v + 0.5) - 0.5)))
                       * (1.0 - smoothstep(0.12, 0.43, side));
            float ribs = (rib * 0.36 + vein * 0.19) * nearLeaf;
            color.rgb += fragColor.rgb * colDiffuse.rgb * ribs * vec3(1.13, 1.0, 0.53);
            height = ribs * 0.004;
        }
    }
#elif defined(MAP_SURFACE_APPROACH)
    // Unified parameter-driven corridor shader: road ribbons (rut/edge/alpha active)
    // and paddy dikes (u_roadEdge = 0 disables ruts/breakup/feather) share TerrainShadeCorridor.
    vec2 p = surfaceWorld.xz;
    vec2 axes = vec2(length(dFdx(p)), length(dFdy(p)));
    float footprint = max(axes.x, axes.y);
    float fine = 1.0 - smoothstep(0.08, 0.32, footprint);
    float chipDetail = 1.0 - smoothstep(0.018, 0.068, footprint);
    float wear = 1.0 - smoothstep(0.14, 0.48, footprint);
    float grains = 1.0 - smoothstep(0.019, 0.069, max(0.25 * footprint, min(axes.x, axes.y)));
    vec2 earthUV = p / 2.4;
    vec2 earthDx = dFdx(earthUV), earthDy = dFdy(earthUV);
    vec2 bed = TerrainSedimentLod(p, fine > 0.001 || chipDetail > 0.001);
    float dirt = 0.0;
    if (grains > 0.0)
        dirt = TerrainGrain(texture0, earthUV, earthDx, earthDy,
                            smoothstep(0.23, 0.77, bed.x)) * grains;
    float baseTexLuma = dot(TerrainGrainSample(texture0, earthUV, earthDx, earthDy),
                            vec3(0.2126, 0.7152, 0.0722));
    float cover = fbm2(p * 0.16) - 0.5;
    float patchiness = fbm2(p * 0.61) - 0.5;
    float speckle = (fine > 0.001) ? (vnoise(p * 3.4) - 0.5) : 0.0;
    float texGrain = (dirt * 0.48) + 0.14 * (bed.x - 0.5);

    float drift = (vnoise(vec2(fragUV.y * 0.43, 3.2)) - 0.5)
                + 0.45 * (vnoise(vec2(fragUV.y * 1.37, 9.4)) - 0.5);
    float side = abs(fragUV.x + drift * 0.30);
    float tread = abs(side - 0.47 - patchiness * 0.065);
    float rut = (u_roadEdge.x > 0.001)
        ? (1.0 - smoothstep(0.025, 0.145, tread)) * wear * u_roadEdge.x
        : 0.0;
    float shoulderMask = (u_roadEdge.x > 0.001 || u_roadEdge.y > 0.001)
        ? smoothstep(0.55, 1.35, side + patchiness * 0.35) * (1.0 - smoothstep(1.35, 1.95, side))
        : 0.0;
    float edgeWarp = (fbm2(p * 0.21) - 0.5) * 0.85 + (vnoise(p * 1.85) - 0.5) * 0.30;
    float edgeBreakup = u_roadEdge.y * (0.42 * cover + 0.30 * (bed.x - 0.5)
                                      + 0.24 * (bed.y - 0.5) * fine + 0.28 * dirt + edgeWarp);
    float edge = (u_roadEdge.y > 0.001 || u_roadEdge.w > 0.001)
        ? smoothstep(0.68, 1.56, side + edgeBreakup + patchiness * 0.52)
        : 0.0;
    float roadMask = (u_roadEdge.y > 0.001) ? (1.0 - edge) : 1.0;
    float outerFade = (u_roadEdge.w > 0.001)
        ? (1.0 - smoothstep(1.16, 1.86, side + edgeBreakup * 0.72))
          * (1.0 - smoothstep(1.70, 2.08, abs(fragUV.x)))
        : 1.0;
    float startFade = fragColor.a;
    if (u_roadEdge.w > 0.001 && startFade < 0.995) {
        startFade = smoothstep(0.0, 1.0, startFade + (cover + 0.5 * (bed.x - 0.5)) * 0.55);
    }
    vec3 baseEarth = fragColor.rgb * (0.86 + 0.28 * baseTexLuma + 0.26 * (bed.x - 0.5) + 0.18 * cover);

    float roadChips = 0.0, roadMacroH = 0.0, roadMicroH = 0.0;
    vec3 earth = TerrainShadeCorridor(
        baseEarth, p, texGrain, bed, dirt, cover, speckle, fine, chipDetail,
        roadMask, rut, shoulderMask, max(0.45, 0.35 + 0.65 * rut),
        u_roadStyle, u_roadDetail, u_roadGravelDark, u_roadGravelLight,
        roadChips, roadMacroH, roadMicroH);
    earth = mix(earth, u_roadVergeTint * (0.94 + 0.24 * cover + 0.18 * dirt), edge * u_roadEdge.z);
    float outAlpha = startFade * colDiffuse.a * outerFade * (1.0 - edge * u_roadEdge.w);
    if (u_roadEdge.w > 0.001 && outAlpha < 0.008) discard;
    vec4 color = vec4(earth * colDiffuse.rgb, outAlpha);
#else
    vec4 material = texture(texture0, fragUV);
    vec4 color = material * fragColor * colDiffuse;
#endif
#if !defined(MAP_SURFACE_TERRAIN) && !defined(MAP_SURFACE_REGION)
    vec3 px = dFdx(fragPosition), py = dFdy(fragPosition);
    vec3 face = cross(px, py);
    float area2 = dot(face, face);
    vec3 normal = area2 > 1e-24 ? face * inversesqrt(area2) : u_surfaceUpView;
#endif
    vec3 toCam = normalize(-fragPosition);
#if defined(MAP_SURFACE_TERRAIN)
    vec3 litNormal = terrainGeomN;
#elif defined(MAP_SURFACE_REGION)
    vec3 regionGeomN = normalize(terrainNormal);
    vec3 litNormal = regionGeomN;
#elif defined(MAP_SURFACE_TREE)
    vec3 litNormal = normalize(terrainNormal);
    if (dot(litNormal, toCam) < 0.0) litNormal = -litNormal;
    litNormal = TerrainRelief(fragPosition, litNormal, vec2(height, 0.0), 0.0, 0.52);
    float barkRoughness = 1.0;
    if (fragUV.x < -2.5)
        litNormal = TreeBarkSurface(texture0, color.rgb, fragUV, barkDx, barkDy,
                                    px, py, litNormal, barkRoughness);
#else
    vec3 litNormal = dot(normal, toCam) < 0.0 ? -normal : normal;
#endif
#if defined(MAP_SURFACE_TERRAIN)
    litNormal = TerrainRelief(fragPosition, litNormal, vec2(relief, micro), terrainReliefWeight, 0.42);
#elif defined(MAP_SURFACE_REGION)
    // Baked Regional DEM Macro Map: RG=smooth Sobel normal XZ, B=6km heightmap horizon self-shadow, A=canopy carpet
    float regCamDist = length(fragPosition);
    vec4 regMacro = vec4(0.5, 0.5, 1.0, 0.0);
    if (u_hasRegionMacro > 0.5) {
        vec2 macroUV = clamp((surfaceWorld.xz - u_regionMacroBounds.xy) * u_regionMacroBounds.zw, vec2(0.002), vec2(0.998));
        regMacro = texture(u_regionMacroTex, macroUV);
        // Smoothly blend high-res Sobel DEM normal beyond 140m to erase 30m triangle facets & sharpen ridges
        float mnx = regMacro.r * 2.0 - 1.0;
        float mnz = regMacro.g * 2.0 - 1.0;
        float mny = sqrt(max(1.0 - mnx * mnx - mnz * mnz, 0.04));
        vec3 macroViewN = normalize(transpose(mat3(u_worldFromView)) * vec3(mnx, mny, mnz));
        float macroBlend = smoothstep(140.0, 380.0, regCamDist) * 0.72;
        litNormal = normalize(mix(litNormal, macroViewN, macroBlend));
    }
    // Unified mountain geological masks: height, slope, curvature/concavity, erosion flow, and moisture.
    vec3 geomUpN = normalize(litNormal);
    float regUp = clamp(dot(geomUpN, u_surfaceUpView), 0.0, 1.0);
    float slope = 1.0 - regUp;
    float slopeBand = smoothstep(0.025, 0.24, slope);
    float elevMask = smoothstep(5.0, 42.0, surfaceWorld.y);
    // Analytical erosion flow channels & ridge/gully concavity aligned with terrain relief.
    // Band-limit high-frequency procedural crag/gully waves by pixel footprint to prevent
    // distant hillside shimmering (Tokuyoshi/Kaplanyan anti-aliasing discipline).
    float gullyFreqFade = 1.0 - smoothstep(3.5, 16.0, pxSize);
    float cragFreqFade  = 1.0 - smoothstep(2.0, 11.0, pxSize);
    float regReliefFade = 1.0 - smoothstep(2.2, 12.0, pxSize);
    vec2 flowP = mat2(0.82, -0.57, 0.57, 0.82) * regP;
    float ridgeFade = 1.0 - smoothstep(6.0, 22.0, pxSize);
    float ridgeF = (ridgeFade > 0.005)
        ? mix(0.4375, MapSurfaceFbm2Oct(flowP * 0.032 + vec2(surfaceWorld.y * 0.014, -surfaceWorld.y * 0.011)), ridgeFade)
        : 0.4375;
    float gullyWave = (gullyFreqFade > 0.005)
        ? mix(0.42, abs(sin(flowP.x * 0.068 + ridgeF * 2.8) * cos(flowP.y * 0.048 - ridgeF * 2.1)), gullyFreqFade)
        : 0.42;
    float flowAccum = smoothstep(0.14, 0.66, 1.0 - gullyWave) * smoothstep(0.02, 0.22, slope);
    float concavity = clamp(flowAccum * 0.72 + (1.0 - ridgeF) * 0.36, 0.0, 1.0);
    float moisture = clamp(concavity * 0.68 + (1.0 - elevMask) * 0.32, 0.0, 1.0);

    // Phase 1 & 3: Shared Grass-Terrain MeadowGround palette + 6-layer geological/shoreline material.
    // Guarantees seamless color & luminance handoff from 3D grass (0..64m) to mid/far hillsides (65..6000m).
    float waterHeight = surfaceWorld.y - u_regionWaterY;
    bool hasRiverLevel = (u_regionWaterY > -5000.0);
    float shoreWarp = (regMediumPatch - 0.44) * 1.65 + regTuftGrain * 0.75;
    float aboveWater = hasRiverLevel ? smoothstep(0.35, 3.2, waterHeight + shoreWarp * 0.65) : 1.0;
    float meadowSlopeOk = smoothstep(0.58, 0.86, regUp);
    float meadowElevOk = 1.0 - smoothstep(42.0, 125.0, surfaceWorld.y);
    float regLiveTurf = meadowSlopeOk * meadowElevOk * aboveWater;
    bool nearRiverShore = hasRiverLevel && waterHeight < 5.5;
    vec3 regCanopy = vec3(0.24, 0.34, 0.17);
    if (regLiveTurf > 0.005 || nearRiverShore) {
        float regHabitat = MeadowHabitat(regP);
        regCanopy = MeadowCanopyColor(regHabitat);
        if (regLiveTurf > 0.005) {
            float regColony = clamp(0.62 + 0.38 * smoothstep(0.22, 0.74, regMediumPatch + moisture * 0.22), 0.28, 1.0);
            // Apply shared MeadowGround so regional soil under & past the grass fade-out matches live grass canopy!
            vec3 meadowSoil = MeadowGround(color.rgb / max(colDiffuse.rgb, vec3(0.001)),
                                           regCanopy, regColony, regColony, regLiveTurf, regCamDist) * colDiffuse.rgb;
            color.rgb = mix(color.rgb, meadowSoil, clamp(regLiveTurf * 0.88, 0.0, 0.88));
        }
    }

    // Medium-scale (2..20m) dry ridge earth & worn upland soil openings break up uniform green noise
    float dryCrest = clamp((1.0 - moisture) * (1.0 - flowAccum) * smoothstep(0.28, 0.72, ridgeF) * aboveWater, 0.0, 1.0);
    float drySoilMask = dryCrest * smoothstep(0.38, 0.76, regMediumPatch + 0.18 * regTuftGrain) * (1.0 - slopeBand * 0.45);
    vec3 dryRidgeEarth = mix(vec3(0.42, 0.36, 0.24), vec3(0.55, 0.47, 0.32), regMediumPatch) * colDiffuse.rgb;
    color.rgb = mix(color.rgb, dryRidgeEarth, drySoilMask * 0.66);

    // Moist drainage gullies & swales carry darker mossy grass and damp humus
    vec3 moistGully = mix(vec3(0.16, 0.27, 0.16), vec3(0.23, 0.35, 0.19), regMediumPatch) * colDiffuse.rgb;
    color.rgb = mix(color.rgb, moistGully, flowAccum * (0.56 + 0.28 * moisture));

    // Understory tree-grove ground footprint (leaf litter & shaded moss anchored beneath groves)
    // plus distant forested mountain canopy carpet absorbing LOD3 tree fade-out out to 6km.
    if (u_hasRegionMacro > 0.5 && regMacro.a > 0.01) {
        float understoryW = (1.0 - smoothstep(160.0, 460.0, regCamDist)) * aboveWater * (1.0 - slopeBand * 0.65);
        vec3 leafLitter = mix(vec3(0.21, 0.25, 0.14), vec3(0.29, 0.27, 0.17), regMediumPatch) * colDiffuse.rgb;
        color.rgb = mix(color.rgb, leafLitter, regMacro.a * understoryW * 0.46);

        float canopyDistW = smoothstep(180.0, 1150.0, regCamDist);
        float canopyMask = regMacro.a * canopyDistW * (1.0 - smoothstep(0.26, 0.55, slope));
        vec3 deepCanopy = mix(vec3(0.14, 0.24, 0.15), vec3(0.22, 0.32, 0.20), ridgeF) * colDiffuse.rgb;
        color.rgb = mix(color.rgb, deepCanopy, canopyMask * 0.72);
        color.rgb *= (1.0 - canopyMask * 0.12);
    }

    // Multi-band riverbank shoreline (narrow wet alluvial mud -> warm sand/silt gravel bar -> bank sedge)
    if (hasRiverLevel && waterHeight < 5.5) {
        float siltBand = (1.0 - smoothstep(0.32, 2.25, waterHeight + shoreWarp * 0.85))
                       * smoothstep(-0.8, 0.20, waterHeight + shoreWarp * 0.45);
        float mudBand  = 1.0 - smoothstep(-0.25, 0.38, waterHeight + shoreWarp * 0.35);
        float sedgeRim = smoothstep(0.75, 2.05, waterHeight + shoreWarp * 0.65)
                       * (1.0 - smoothstep(2.25, 4.80, waterHeight + shoreWarp * 0.65)) * meadowSlopeOk;
        vec3 pebbleSilt = mix(vec3(0.42, 0.38, 0.29), vec3(0.56, 0.50, 0.38),
                              clamp(regMediumPatch + regTuftGrain * 0.85, 0.0, 1.0)) * colDiffuse.rgb;
        vec3 wetMud = mix(vec3(0.22, 0.21, 0.17), vec3(0.30, 0.27, 0.21), regMediumPatch) * colDiffuse.rgb;
        vec3 bankSedge = mix(regCanopy * 0.90, vec3(0.22, 0.32, 0.16), 0.35) * colDiffuse.rgb;
        color.rgb = mix(color.rgb, bankSedge, sedgeRim * 0.42);
        color.rgb = mix(color.rgb, pebbleSilt, siltBand * 0.76);
        color.rgb = mix(color.rgb, wetMud, mudBand * 0.82);
        regWet = clamp(mudBand * 0.82 + siltBand * 0.22, 0.0, 1.0);
        relief += (siltBand * 0.50 + mudBand * 0.20) * regTuftGrain;
    }
    // Organic diagonal erosion gullies & anisotropic crag relief (never periodic horizontal stripes!)
    float karstRelief = -flowAccum * 3.2 * elevMask;
    if (slopeBand > 0.01 || elevMask > 0.05) {
        vec2 cragP = flowP * 0.046 + vec2(ridgeF * 1.65, -ridgeF * 1.15);
        float cragMacroFade = 1.0 - smoothstep(4.0, 18.0, pxSize);
        float cragMacro = (cragMacroFade > 0.005)
            ? mix(0.44, 0.500 * vnoise(cragP) + 0.1875, cragMacroFade) : 0.44;
        float cragRidged = (cragFreqFade > 0.01)
            ? mix(0.50, 1.0 - abs(2.0 * vnoise(cragP * 1.75 + vec2(0.4, 1.1)) - 1.0), cragFreqFade)
            : 0.50;
        float strata = (cragFreqFade > 0.01)
            ? mix(0.44, 0.500 * vnoise(vec2(flowP.x * 0.036 + flowP.y * 0.024, surfaceWorld.y * 0.065 + ridgeF * 1.8)) + 0.1875, cragFreqFade)
            : 0.44;
        float convexSpur = clamp(1.0 - concavity * 0.85, 0.0, 1.0);
        float rockMask = clamp(slopeBand * smoothstep(0.16, 0.60, strata * 0.58 + slope * 1.45 + convexSpur * 0.42), 0.0, 0.90);
        vec3 karstDark = vec3(0.24, 0.28, 0.27);
        vec3 karstLight = vec3(0.52, 0.51, 0.46);
        vec3 rockCol = mix(karstDark, karstLight, clamp(cragMacro * 0.55 + cragRidged * 0.45, 0.0, 1.0)) * colDiffuse.rgb;
        color.rgb = mix(color.rgb, rockCol, rockMask * (0.62 + 0.28 * elevMask));
        karstRelief += rockMask * (cragRidged * 2.8 + (cragMacro - 0.5) * 3.6) * (0.55 + 0.45 * elevMask);
    }
    if (regReliefFade > 0.005)
        litNormal = TerrainRelief(fragPosition, litNormal, vec2((relief + karstRelief) * regReliefFade, regMicro), 0.0, 0.86);
#elif defined(MAP_SURFACE_APPROACH)
    litNormal = TerrainRelief(fragPosition, litNormal, vec2(roadMacroH, roadMicroH), chipDetail, 0.42);
#elif defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
    vec2 matUvDx = dFdx(fragUV), matUvDy = dFdy(fragUV);
    float matUvFoot = max(length(matUvDx), length(matUvDy));
    // Band-limit micro-relief before Nyquist aliasing turns thatch/tile courses into shimmer.
    float reliefBand = 1.0 - smoothstep(0.08, 0.42, matUvFoot);
    float matLuma = dot(material.rgb, vec3(0.2126, 0.7152, 0.0722));
    // Stronger directional micro-relief on thatch courses, wattle-and-daub plaster, and timber grain
    float relief = matLuma * 0.082 * reliefBand;
    if (reliefBand > 0.005)
        litNormal = TerrainRelief(fragPosition, litNormal, vec2(relief, 0.0), 0.0, 0.46);
#endif
    // Geometric Specular AA normal variance evaluated once in uniform control flow (Tokuyoshi/Kaplanyan).
    float specNormVar = SpecAA_NormalVariance(litNormal, 0.50, 0.40);
    // Keep geometric receiver normal consistently outward-facing (toward camera / terrain up).
    // Never flip a back-facing roof facet toward the sun (that pushes normal offset INWARD
    // and causes grazing curved-roof zebra acne). Back-facing facets have ndl == 0 and skip
    // shadow sampling altogether.
#if defined(MAP_SURFACE_TERRAIN)
    vec3 shadowNormal = terrainGeomN;
#elif defined(MAP_SURFACE_REGION)
    vec3 shadowNormal = regionGeomN;
#else
    vec3 shadowNormal = dot(normal, toCam) < 0.0 ? -normal : normal;
#endif
    float geomSunDot = dot(shadowNormal, u_surfaceLightDir);
    vec4 lightSpace = fragLightSpace;
    float coverage = 0.0;
    float surfDistSq = dot(fragPosition, fragPosition);
#if defined(MAP_SURFACE_TERRAIN)
    float visibility = (geomSunDot > -0.15)
        ? MapShadowVisibilityCovLSFar(lightSpace, fragStaticLightSpace, shadowNormal,
                                      u_surfaceLightDir, surfDistSq, coverage)
        : 0.0;
    // Luminance-matched analytical turf-canopy self-occlusion seamlessly replaces
    // fading per-blade dynamic shadow casters on rooted meadow ground at every zoom.
    if (u_shadowEnabled > 0.5 && visibility > 0.001) {
        float grassCasterCov = 0.0;
        if (u_meadowShadowFade.w > 0.001) {
            float dFocus = length(surfaceWorld.xz - u_meadowShadowFade.xy);
            grassCasterCov = (1.0 - smoothstep(u_meadowShadowFade.z * 0.86, u_meadowShadowFade.w * 0.92, dFocus)) * coverage;
        }
        float camDist = sqrt(surfDistSq);
        float grassBladeVis = 1.0 - smoothstep(42.0, 66.0, camDist);
        if (grassBladeVis > 0.001) {
            float sunUp = max(dot(u_surfaceLightDir, u_surfaceUpView), 0.25);
            float turfAngle = clamp(0.65 / sunUp, 0.72, 1.35);
            // Modulate analytical turf occlusion by sunlit visibility so tree shadows are never double-darkened.
            float sunlitWeight = smoothstep(0.15, 0.85, visibility);
            float turfOcc = (1.0 - grassCasterCov) * terrainTurfWeight * grassBladeVis * sunlitWeight * (0.16 * turfAngle);
            visibility *= clamp(1.0 - turfOcc, 0.84, 1.0);
        }
    }
#elif defined(MAP_SURFACE_REGION)
    float visibility = (geomSunDot > -0.15)
        ? ((surfDistSq < 16900.0)
            ? MapShadowVisibilityCovLSFar(lightSpace, fragStaticLightSpace, shadowNormal,
                                          u_surfaceLightDir, surfDistSq, coverage)
            : 1.0)
        : 0.0;
    // Seamless handoff from CSM shadow map (0..130m) to 6km DEM heightmap horizon self-shadowing
    if (u_hasRegionMacro > 0.5 && visibility > 0.001) {
        float macroShadowW = smoothstep(110.0, 215.0, regCamDist);
        visibility *= mix(1.0, regMacro.b, macroShadowW);
    }
    if (u_shadowEnabled > 0.5 && visibility > 0.001 && surfDistSq < 4356.0) {
        float grassCasterCov = 0.0;
        if (u_meadowShadowFade.w > 0.001) {
            float dFocus = length(surfaceWorld.xz - u_meadowShadowFade.xy);
            grassCasterCov = (1.0 - smoothstep(u_meadowShadowFade.z * 0.86, u_meadowShadowFade.w * 0.92, dFocus)) * coverage;
        }
        float camDist = sqrt(surfDistSq);
        float grassBladeVis = 1.0 - smoothstep(42.0, 66.0, camDist);
        if (grassBladeVis > 0.001) {
            float sunUp = max(dot(u_surfaceLightDir, u_surfaceUpView), 0.25);
            float turfAngle = clamp(0.65 / sunUp, 0.72, 1.35);
            float slopeFlat = smoothstep(0.50, 0.78, dot(shadowNormal, u_surfaceUpView));
            float sunlitWeight = smoothstep(0.15, 0.85, visibility);
            float turfOcc = (1.0 - grassCasterCov) * (slopeFlat * 0.60) * grassBladeVis * sunlitWeight * (0.20 * turfAngle);
            visibility *= clamp(1.0 - turfOcc, 0.78, 1.0);
        }
    }
#elif defined(MAP_SURFACE_TREE)
    // Use smooth crown-dome normal for leaf shadow-map bias so close individual leaves
    // never show blocky self-shadow acne squares while keeping crisp canopy shadows.
    vec3 biasNormal = blade ? litNormal : shadowNormal;
    // Only blades transmit light. Unlit wood has no direct term to shadow.
    float visibility = 0.0;
    if (blade || dot(litNormal, u_surfaceLightDir) > 0.0 || u_surfaceDebug != 0) {
        visibility = MapShadowFoliageVisibilityLS(lightSpace, fragStaticLightSpace, biasNormal,
                                                  u_surfaceLightDir, surfDistSq);
        if (blade) visibility = mix(0.36, 1.0, visibility);
    }
#else
    float visibility = (geomSunDot > 0.005)
        ? MapShadowVisibilityCovLSFar(lightSpace, fragStaticLightSpace, shadowNormal,
                                      u_surfaceLightDir, surfDistSq, coverage) * smoothstep(0.005, 0.075, geomSunDot)
        : 0.0;
#endif
#ifdef MAP_SURFACE_NO_DEBUG
    float cloud = (visibility > 0.001)
#else
    float cloud = (visibility > 0.001 || u_surfaceDebug == 7)
#endif
#if defined(MAP_SURFACE_REGION)
        ? ((surfDistSq > 25600.0)
            ? Environment_CloudVisibilityFast(u_cloudNoise, surfaceWorld)
            : Environment_CloudVisibility(u_cloudNoise, surfaceWorld))
#else
        ? Environment_CloudVisibility(u_cloudNoise, surfaceWorld)
#endif
        : 1.0;
    float shadow = visibility * cloud;
    float ndl = max(dot(litNormal, u_surfaceLightDir), 0.0);
    float up = clamp(dot(litNormal, u_surfaceUpView), -1.0, 1.0);
    vec3 worldLitN = vec3(0.0, 1.0, 0.0);
    vec3 hemi = mix(u_surfaceGroundAmbient, u_surfaceSkyAmbient, up * 0.5 + 0.5);
#if defined(MAP_SURFACE_REGION) || defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_TREE)
    // Extend physical SkyView SH9 indirect IBL out to 140m so midground tree shadows receive
    // true sky-blue ambient fill instead of crushing into opaque dark blobs beyond 45m.
    bool evalSh9 = (u_iblEnabled > 0.5 && surfDistSq < 19600.0);
#else
    bool evalSh9 = (u_iblEnabled > 0.5 && surfDistSq < 3600.0);
#endif
#ifdef MAP_SURFACE_NO_CLUSTERED
    if (evalSh9) {
        vec3 rawW = mat3(u_worldFromView) * litNormal;
        worldLitN = rawW * inversesqrt(max(dot(rawW, rawW), 1e-8));
        vec3 shIrr = WuxiaPBR_EvalSH9(worldLitN, u_iblSH);
        hemi = mix(hemi, max(hemi * 0.72, shIrr), 0.44);
    }
#else
    if (evalSh9 || u_clusteredEnabled > 0.5) {
        vec3 rawW = mat3(u_worldFromView) * litNormal;
        worldLitN = rawW * inversesqrt(max(dot(rawW, rawW), 1e-8));
    }
    if (evalSh9) {
        vec3 shIrr = WuxiaPBR_EvalSH9(worldLitN, u_iblSH);
        hemi = mix(hemi, max(hemi * 0.72, shIrr), 0.44);
    }
#endif
#ifdef MAP_SURFACE_NO_DEBUG
    vec3 direct = u_surfaceSunColor * u_surfaceShadowStrength;
#else
    vec3 direct = ((u_gfxDebugFlags & 2) != 0) ? vec3(0.0) : (u_surfaceSunColor * u_surfaceShadowStrength);
    if (u_gfxDebugView == 17) color.rgb = vec3(0.5);
#endif
#if defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
    // Balanced indirect/direct lighting ratio so village facades, recessed eaves, and shaded
    // porches sculpt crisp 3D volume without crushing shaded earthen walls into dark mud.
    vec3 lightMul = hemi * (0.66 + u_surfaceNight * 0.22)
                  + u_surfaceGroundAmbient * (0.13 * (1.0 - abs(up)))
                  + direct * (ndl * shadow * 1.08);
#elif defined(MAP_SURFACE_REGION) || defined(MAP_SURFACE_TERRAIN)
    // Physically split direct sun vs sky+ground indirect lighting: regions inside tree shadows
    // keep natural sky-blue ambient fill & ground bounce (~45-55% of sunlit ground luminance)
    // so terrain texture and understory roots remain readable instead of collapsing to black.
    vec3 skyFill = hemi * (0.86 + u_surfaceNight * 0.10)
                 + u_surfaceGroundAmbient * (0.18 * (1.0 - abs(up)));
    vec3 shadowSkyTint = mix(vec3(0.86, 0.94, 1.09), vec3(1.0), shadow);
    vec3 lightMul = skyFill * shadowSkyTint + direct * (ndl * shadow * 0.88);
#else
    vec3 lightMul = hemi * (0.58 + u_surfaceNight * 0.22) + direct * (ndl * shadow * 1.04);
#endif
#if defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
    float stoneDebugMoss = 0.0;
    float stoneDebugMineral = 0.0;
#endif
#ifdef MAP_SURFACE_TREE
    if (blade) {
        float cosine = dot(litNormal, u_surfaceLightDir);
        float wrap = max(0.0, (cosine + 0.30) * 0.7692);
        // True AAA dual-lobe Mie backlit translucency + warm chlorophyll transmission
        float backView = max(dot(toCam, -u_surfaceLightDir), 0.0);
        float mieLobe = backView * backView * backView;
        float transmission = max(0.0, -cosine) * 0.58 + mieLobe * (0.48 + 0.36 * max(up, 0.0));
        float oneMinusNV = clamp(1.0 - max(dot(litNormal, toCam), 0.0), 0.0, 1.0);
        float fresnelRim = oneMinusNV * oneMinusNV * oneMinusNV * 0.16 * max(0.25 + 0.75 * up, 0.0);
        float glint = 0.0;
        if (shadow > 0.0 && footprint.x < 0.36) {
            float spec = max(0.0, dot(litNormal, normalize(toCam + u_surfaceLightDir)));
            float s2 = spec * spec, s4 = s2 * s2, s8 = s4 * s4;
            glint = s8 * s8 * s4 * s2 * (1.0 - smoothstep(0.08, 0.36, footprint.x));
        }
        vec3 canopyHemi = mix(u_surfaceGroundAmbient * 0.68, u_surfaceSkyAmbient * 1.12, clamp(up * 0.5 + 0.5, 0.0, 1.0));
        lightMul = mix(hemi, canopyHemi, 0.62) * (0.64 + u_surfaceNight * 0.18)
                 + direct * shadow * (wrap * 1.06 + vec3(1.22, 1.28, 0.44) * transmission + (0.28 * glint + fresnelRim));
    } else {
        lightMul += hemi * 0.12;
    }
#elif defined(MAP_SURFACE_TERRAIN)
    if (wet > 0.001 && shadow > 0.001) {
        vec3 halfSum = u_surfaceLightDir + toCam;
        vec3 halfVec = halfSum * inversesqrt(max(dot(halfSum, halfSum), 1e-8));
        float nh = clamp(dot(litNormal, halfVec), 0.0, 1.0);
        float a2Wet = clamp(2.0 / (38.0 + 2.0) + specNormVar, 0.0025, 1.0);
        float pWet = max(2.0 / a2Wet - 2.0, 2.0);
        float wetSpec = pow(max(nh, 1e-4), pWet) * SpecAA_EnergyRatio(38.0, pWet) * wet * 0.34;
        lightMul += direct * wetSpec * shadow;
    }
    float sheen = 0.0;
    vec3 reflectedSky = vec3(0.0);
    if (flooded > 0.001) {
        float grazing = 1.0 - clamp(dot(litNormal, toCam), 0.0, 1.0);
        float g2 = grazing * grazing;
        sheen = flooded * (0.09 + 0.61 * (g2 * g2));
        reflectedSky = u_surfaceHaze * mix(0.77, 0.26, u_surfaceNight);
    }
#elif defined(MAP_SURFACE_REGION)
    if (regWet > 0.001) {
        float grazing = 1.0 - clamp(dot(litNormal, toCam), 0.0, 1.0);
        float g2 = grazing * grazing;
        lightMul += u_surfaceSkyAmbient * (regWet * (0.04 + 0.24 * g2 * g2));
        if (shadow > 0.001) {
            vec3 halfSum = u_surfaceLightDir + toCam;
            vec3 halfVec = halfSum * inversesqrt(max(dot(halfSum, halfSum), 1e-8));
            float nh = clamp(dot(litNormal, halfVec), 0.0, 1.0);
            float a2Wet = clamp(2.0 / (34.0 + 2.0) + specNormVar, 0.003, 1.0);
            float pWet = max(2.0 / a2Wet - 2.0, 2.0);
            float wetSpec = pow(max(nh, 1e-4), pWet) * SpecAA_EnergyRatio(34.0, pWet) * regWet * 0.28;
            lightMul += direct * wetSpec * shadow;
        }
    }
#elif defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
    float vertical = 1.0 - smoothstep(0.12, 0.65, abs(up));
    float wallLuma = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));
    float damp = 0.0;
    if (vertical > 0.0) {
        // Wall patina, capillary dampness near the ground, and shade under the eaves.
#if defined(MAP_SURFACE_VILLAGE) && defined(VILLAGE_SURFACE_GRAIN_LUT)
        float wallMacro = texture(u_surfaceGrain, vec2(surfaceWorld.x * 0.42 + surfaceWorld.z * 0.37, surfaceWorld.y * 0.68) * (1.0 / 16.0)).g;
        float wallStreak = texture(u_surfaceGrain, vec2((surfaceWorld.x + surfaceWorld.z) * 1.75, surfaceWorld.y * 0.42) * (1.0 / 14.0)).r;
#else
        float wallMacro = fbm2(vec2(surfaceWorld.x * 0.42 + surfaceWorld.z * 0.37, surfaceWorld.y * 0.68));
        float wallStreak = vnoise(vec2((surfaceWorld.x + surfaceWorld.z) * 1.75, surfaceWorld.y * 0.42));
#endif
        float dampReach = 1.18 + (wallStreak - 0.5) * 0.34;
        damp = vertical * (1.0 - smoothstep(0.36, dampReach, surfaceWorld.y));
        float eaveBand = vertical * smoothstep(2.05, 2.75, surfaceWorld.y) * (1.0 - smoothstep(2.95, 3.35, surfaceWorld.y));
        float yellowExcess = clamp((color.r + color.g) * 0.5 - color.b, 0.0, 1.0);
        color.rgb = mix(color.rgb, vec3(wallLuma) * vec3(1.05, 0.98, 0.89), vertical * smoothstep(0.12, 0.34, yellowExcess) * 0.34);
        color.rgb *= mix(1.0, 0.90 + 0.20 * wallMacro, vertical * 0.72);
        color.rgb *= mix(vec3(1.0), vec3(0.70, 0.73, 0.70), damp * 0.76);
        color.rgb *= mix(1.0, 0.84, eaveBand * 0.72);
    }
    float roof = smoothstep(2.4, 3.2, surfaceWorld.y) * max(up, 0.0);
    // Roof weathering variation: only run on elevated roofs (y > 2.4m),
    // saving work on every vertical wall and ground courtyard apron pixel.
    float roofPatina = 0.4375;
    if (roof > 0.001) {
#if defined(MAP_SURFACE_VILLAGE) && defined(VILLAGE_SURFACE_GRAIN_LUT)
        roofPatina = texture(u_surfaceGrain, (surfaceWorld.xz * 0.55 + vec2(surfaceWorld.y * 0.35)) * (1.0 / 16.0)).g;
#else
        roofPatina = fbm2(surfaceWorld.xz * 0.55 + vec2(surfaceWorld.y * 0.35));
#endif
        color.rgb *= mix(1.0, 0.84 + 0.28 * roofPatina, roof * 0.68);
    }
    // Keep straw thatch matte (rough 0.86); reserve subtle ceramic sheen for darker fired clay tiles
    float isTileRoof = roof * smoothstep(0.46, 0.24, wallLuma) * smoothstep(0.02, 0.14, color.r - color.g * 0.82);
    float spec9 = 0.0;
    if (shadow > 0.001) {
        vec3 halfSum = u_surfaceLightDir + toCam;
        float spec = clamp(dot(litNormal, halfSum * inversesqrt(max(dot(halfSum, halfSum), 1e-8))), 0.0, 1.0);
        float a2Base = clamp(2.0 / (9.0 + 2.0) + specNormVar * 0.90, 0.0025, 1.0);
        float pBase = max(2.0 / a2Base - 2.0, 2.0);
        float safeSpec = max(spec, 1e-4);
        spec9 = pow(safeSpec, pBase) * SpecAA_EnergyRatio(9.0, pBase);
        float s34 = 0.0;
        if (isTileRoof > 0.001) {
            float a2Tile = clamp(2.0 / (34.0 + 2.0) + specNormVar * 1.15, 0.0025, 1.0);
            float pTile = max(2.0 / a2Tile - 2.0, 2.0);
            s34 = pow(safeSpec, pTile) * SpecAA_EnergyRatio(34.0, pTile);
        }
        float roughVar = 0.65 + 0.70 * roofPatina;
        lightMul += direct * shadow * (mix(0.018 * spec9, 0.012 * spec9, roof) * roughVar + 0.12 * s34 * isTileRoof);
    }
#ifndef MAP_SURFACE_NO_STONE_WEATHER
    if (u_stoneWeather > 0.001) {
        // Dressed stone (paving, plinths, well, lantern) shares the rock system's
        // continuous world-space field at the same scale, so moss/mineral patches
        // continue across built stone and adjacent prop_lit boulders. UV grain stays
        // the rock diffuse; only albedo weathering is applied (no normal/roughness here).
        const float weatherScale = 0.62;
        RockWeather stone = RockSampleWeather(surfaceWorld * weatherScale,
                                              dFdx(surfaceWorld) * weatherScale,
                                              dFdy(surfaceWorld) * weatherScale);
        float luma = dot(color.rgb, vec3(0.3333333));
        float mineralMix = smoothstep(0.12, 0.88, stone.mineral * 0.68 + stone.wear * 0.32);
        vec3 weathered = mix(color.rgb, vec3(luma), 0.08) * 0.96
                       * mix(vec3(0.86, 0.83, 0.80), vec3(1.10, 1.06, 1.00), mineralMix);
        float mossPatch = clamp(0.36 * stone.wear + 0.64 * (1.0 - stone.mineral), 0.0, 1.0);
        float mossMask = smoothstep(0.52, 0.82, mossPatch + (0.48 - luma) * 0.45)
                       * clamp(smoothstep(0.45, 0.82, up) * 0.85 + damp * 0.55, 0.0, 1.0);
        vec3 mossTone = mix(vec3(0.15, 0.21, 0.10), vec3(0.24, 0.30, 0.14), mossPatch * 0.7 + luma * 0.3);
        mossTone = mix(mossTone, vec3(0.46, 0.45, 0.24), smoothstep(0.56, 0.88, color.rgb.r) * 0.50);
        weathered = mix(weathered, mossTone, mossMask * 0.55);
        stoneDebugMoss = mossMask;
        stoneDebugMineral = mineralMix;
        color.rgb = mix(color.rgb, weathered, u_stoneWeather);
        lightMul += direct * shadow * spec9 * 0.06 * u_stoneWeather * damp;
    }
#endif
#endif
    finalColor = vec4(color.rgb * lightMul, color.a);
#ifndef MAP_SURFACE_NO_CLUSTERED
    if (u_clusteredEnabled > 0.5) {
        WuxiaMaterial surfMat = WuxiaPBR_DefaultMaterial(color.rgb, worldLitN);
        surfMat.roughness = 0.78;
#ifdef MAP_SURFACE_TERRAIN
        surfMat.roughness = mix(0.84, 0.14, wet);
        surfMat.clearcoat = wet * 0.65;
#elif defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
        surfMat.roughness = mix(0.82, mix(0.88, 0.38, isTileRoof), roof);
        surfMat.clearcoat = isTileRoof * 0.30;
#endif
        vec3 worldV = normalize(mat3(u_worldFromView) * toCam);
        finalColor.rgb += ClusteredLights_AccumulatePBR(surfaceWorld, length(fragPosition), gl_FragCoord.xy,
                                                        surfMat, worldV, vec3(0.5, 0.04, 0.2));
    }
#endif
#ifdef MAP_SURFACE_TREE
    if (barkRoughness < 1.0 && shadow > 0.0)
        finalColor.rgb += direct * shadow * TreeBarkSpecular(litNormal, toCam, u_surfaceLightDir, barkRoughness);
#endif
#ifdef MAP_SURFACE_TERRAIN
    finalColor.rgb = mix(finalColor.rgb, reflectedSky, sheen);
#endif
#if defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
    if (u_lamp.y > 0.0 && u_surfaceNight > 0.0) {
        vec3 delta = surfaceWorld - u_lamp.xyz;
        delta.x = min(abs(delta.x), abs(surfaceWorld.x - u_lamp.w));
        float d2 = dot(delta, delta);
        float pool = (1.0 - smoothstep(1.0, 10.5, d2)) / (0.38 + d2);
        float wick = 1.0 - smoothstep(0.017, 0.031, d2);
        finalColor.rgb += vec3(1.0, 0.49, 0.16) * u_surfaceNight *
                          (color.rgb * pool * 1.7 + wick * 1.9);
    }
#endif
#ifdef MAP_SURFACE_NO_DEBUG
    if (u_surfaceAerialSkip < 0.5 && surfDistSq > 1156.0) {
#else
    if (u_surfaceAerialSkip < 0.5 && surfDistSq > 1156.0 && u_gfxDebugView != 17) {
#endif
        float range = sqrt(surfDistSq);
        // Unified 3-layer atmospheric perspective: cool sage-slate distant mountain layering (#778B83 family)
        vec3 mountainSage = vec3(0.46, 0.55, 0.52) * max(dot(u_surfaceHaze, vec3(0.3, 0.5, 0.2)) * 1.35, 0.45);
        vec3 atmoColor = mix(u_surfaceHaze * 0.80,
                             mix(u_surfaceSkyAmbient * 0.76 + u_surfaceHaze * 0.38, mountainSage, 0.36),
                             0.54 * (1.0 - u_surfaceNight));
        float atmoStrength = 0.88;
#if defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
        atmoStrength = 0.56;
#endif
        finalColor.rgb = Environment_ApplyAerialPerspective(
            finalColor.rgb, range, surfaceWorld.y, atmoColor, atmoStrength, u_surfaceNight);
    }
#ifndef MAP_SURFACE_NO_DEBUG
    if (u_surfaceDebug != 0) {
        float slope = 1.0 - clamp(geomSunDot, 0.0, 1.0);
        if (u_surfaceDebug == 1) finalColor.rgb = color.rgb;
        if (u_surfaceDebug == 2) finalColor.rgb = litNormal * 0.5 + 0.5;
#ifdef MAP_SURFACE_TREE
        if (u_surfaceDebug == 11) finalColor.rgb = vec3(barkRoughness);
#endif
        if (u_surfaceDebug == 3) finalColor.rgb = vec3(ndl);
        if (u_surfaceDebug == 4) finalColor.rgb = hemi;
        if (u_surfaceDebug == 5) finalColor.rgb = vec3(MapDynamicShadowVisibilityCovLS(lightSpace, slope, coverage));
        if (u_surfaceDebug == 6) finalColor.rgb = vec3(MapStaticShadowVisibilityLS(fragStaticLightSpace, slope));
        if (u_surfaceDebug == 7) finalColor.rgb = vec3(cloud);
#ifdef MAP_SURFACE_TERRAIN
        if (u_surfaceDebug == 8) finalColor.rgb = masks;
        if (u_surfaceDebug == 10) finalColor.rgb = vec3(rooted, colony, eligible);
#endif
#if defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
        if (u_surfaceDebug == 12) finalColor.rgb = mix(vec3(stoneDebugMineral), vec3(0.15, 0.35, 0.12), stoneDebugMoss);
#endif
        if (u_surfaceDebug == 9) finalColor.rgb = vec3(visibility);
    } else if (u_gfxDebugView != 0) {
        if (u_gfxDebugView == 1) finalColor.rgb = vec3(0.0);
        else if (u_gfxDebugView == 2) finalColor.rgb = color.rgb;
        else if (u_gfxDebugView == 3) finalColor.rgb = litNormal * 0.5 + 0.5;
        else if (u_gfxDebugView == 4) finalColor.rgb = color.rgb * direct * (ndl * shadow * 1.04);
        else if (u_gfxDebugView == 5) finalColor.rgb = color.rgb * hemi * (0.48 + u_surfaceNight * 0.28);
        else if (u_gfxDebugView == 6) finalColor.rgb = vec3(0.0);
        else if (u_gfxDebugView == 7) finalColor.rgb = vec3(visibility);
        else if (u_gfxDebugView == 8) finalColor.rgb = mix(vec3(0.15, 0.35, 0.85), vec3(0.15, 0.85, 0.25), coverage);
    }
#endif
}
