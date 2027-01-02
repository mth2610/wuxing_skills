#version 330

#ifndef GROUND_BIOME_MASK
#define GROUND_BIOME_MASK 15
#endif
#ifndef GROUND_BIOME_FULL_MASK
#define GROUND_BIOME_FULL_MASK 0
#endif
#if (GROUND_BIOME_FULL_MASK & 1) != 0
#define U_ARID_BIOME 1.0
#elif (GROUND_BIOME_MASK & 1) != 0
#define U_ARID_BIOME u_aridBiomeFactor
#else
#define U_ARID_BIOME 0.0
#endif
#if (GROUND_BIOME_FULL_MASK & 2) != 0
#define U_VOLCANIC_BIOME 1.0
#elif (GROUND_BIOME_MASK & 2) != 0
#define U_VOLCANIC_BIOME u_volcanicBiomeFactor
#else
#define U_VOLCANIC_BIOME 0.0
#endif
#if (GROUND_BIOME_FULL_MASK & 4) != 0
#define U_ALPINE_BIOME 1.0
#elif (GROUND_BIOME_MASK & 4) != 0
#define U_ALPINE_BIOME u_alpineBiomeFactor
#else
#define U_ALPINE_BIOME 0.0
#endif
#if (GROUND_BIOME_FULL_MASK & 8) != 0
#define U_METALLIC_BIOME 1.0
#elif (GROUND_BIOME_MASK & 8) != 0
#define U_METALLIC_BIOME u_metallicBiomeFactor
#else
#define U_METALLIC_BIOME 0.0
#endif

#include "core/shaders/common/vfx_lights.glsl"
#define MAP_DYNAMIC_SHADOW_RADIUS 1.25
#ifndef MAP_SHADOW_FILTER_QUALITY
#define MAP_SHADOW_FILTER_QUALITY 0
#endif

#include "maps/toolkit/shaders/map_shadow.glsl"
#include "environment/shaders/cloud_shadow.glsl"
#include "environment/shaders/hemisphere_lighting.glsl"
#include "maps/toolkit/shaders/meadow_palette.glsl"
#include "core/shaders/common/noise.glsl"
#include "maps/toolkit/shaders/terrain_surface.glsl"
#include "maps/toolkit/shaders/terrain_layers.glsl"

#define GS_DISTANT_CANOPY_GAIN 1.02
#define GS_GRASS_CHROMA 0.96

uniform sampler2D u_cloudNoise;

in vec2 fragTexCoord;
in vec3 fragPosition;
in vec3 fragNormal;
in vec3 fragWorldPos;
in vec3 fragWorldNormal;
in vec4 v_lightSpace;
in vec4 v_staticLightSpace;
in vec2 v_macroPatchAndField;

uniform vec4 colDiffuse;
uniform sampler2D texture0;
uniform sampler2D texGrass;
uniform sampler2D texPath;
uniform sampler2D u_groundRock;
uniform int u_groundRockEnabled;

uniform vec2 tiling;
uniform sampler2D u_ecology;
uniform sampler2D u_ecologyDistance;
uniform vec4 u_ecologyRect;
uniform int u_ecologyEnabled;

uniform vec3 lightDir;
uniform vec4 lightColor;
uniform vec4 ambientColor;
uniform vec3 viewPos;
uniform float u_time;
uniform float u_groundWetness;
uniform vec4 u_islandRect, u_islandShape;
#include "maps/toolkit/shaders/map_island_boundary.glsl"

#define MAX_PATH_SEGS 16
uniform vec4 u_pathSegs[MAX_PATH_SEGS];
uniform int u_pathSegCount;
uniform vec4 u_lakeParams;

uniform float u_aridBiomeFactor;
uniform vec3 u_aridGrusColor;
uniform vec3 u_aridHardpanColor;
uniform float u_volcanicBiomeFactor;
uniform float u_magmaGlowStrength;
uniform vec3 u_volcanicAshColor;
uniform vec3 u_volcanicScoriaColor;
uniform float u_alpineBiomeFactor;
uniform vec3 u_alpineSnowColor;
uniform vec3 u_alpinePermafrostColor;
uniform vec3 u_alpineGlacialIceColor;
uniform float u_metallicBiomeFactor;
uniform vec3 u_ironSlateColor;

out vec4 finalColor;

#define LAYER_EPS 0.005
#define PATH_INFLUENCE 3.55

void main()
{
    // ---- 0. Uniform Derivatives (before any early-out or branch) ----
    vec2 tiledUV = fragTexCoord * tiling;
    vec2 uvDx = dFdx(tiledUV), uvDy = dFdy(tiledUV);
    vec3 wpDx3 = dFdx(fragWorldPos), wpDy3 = dFdy(fragWorldPos);
    vec2 wpDx = wpDx3.xz, wpDy = wpDy3.xz;

    // Uniform biome flags (zero warp divergence for inactive biomes)
    bool hasArid = (U_ARID_BIOME > 0.005);
    bool hasVolcanic = (U_VOLCANIC_BIOME > 0.005);
    bool hasAlpine = (U_ALPINE_BIOME > 0.005);
    bool hasMetallic = (U_METALLIC_BIOME > 0.005);
    float nonLushBiome = max(max(U_ARID_BIOME, U_VOLCANIC_BIOME), U_METALLIC_BIOME);

    float mineralGround = max(nonLushBiome, U_ALPINE_BIOME);
    vec2 macroUV = tiledUV;
    vec2 macroDx = uvDx, macroDy = uvDy;
    if (mineralGround > 0.001) {
        tiledUV = TerrainDetailUV(macroUV, fragWorldPos.xz, mineralGround);
        uvDx = dFdx(tiledUV);
        uvDy = dFdy(tiledUV);
    }

    float lightLenSq = dot(lightDir, lightDir);
    vec3 light = (lightLenSq > 0.01) ? (-lightDir * inversesqrt(lightLenSq)) : vec3(0.0, 1.0, 0.0);
    vec3 actualAmbient = (ambientColor.a == 0.0) ? vec3(0.4) : ambientColor.rgb;
    vec3 actualLight   = (lightColor.a == 0.0)   ? vec3(1.0) : lightColor.rgb;
    actualLight *= 1.0 / (1.0 + max(light.y - 0.32, 0.0) * 1.18);

    // ---- 1. Cloud Veil Early Out ----
    float veil = 0.0;
    vec3 cloudVeilColor = vec3(0.0);
    if (fragWorldPos.y < 0.1 && u_islandRect.z > 0.0 && u_islandRect.w > 0.0) {
        float edge = MapIslandDistance(fragWorldPos.xz, u_islandRect, u_islandShape.x);
        veil = smoothstep(-max(u_islandShape.y, 0.1), 0.0, edge + max(u_islandShape.z, 0.0))
             * (1.0 - smoothstep(-2.0, 0.1, fragWorldPos.y));
        if (veil > 0.001) {
            vec3 cloudLight = clamp(actualAmbient + actualLight * max((light.y + 0.4) * 0.7142857, 0.0) * 0.55, 0.0, 1.05);
            cloudVeilColor = vec3(0.88, 0.91, 0.96) * cloudLight;
            if (veil >= 0.995) {
                finalColor = vec4(cloudVeilColor, 1.0);
                return;
            }
        }
    }

    TerrainTiles tiles = TerrainProject(fragWorldPos.xz);
    float footprint = sqrt(max(dot(wpDx, wpDx), dot(wpDy, wpDy)));
    float grainFade = 1.0 - smoothstep(0.020, 0.095, footprint);
    vec2 bed = TerrainSedimentLod(fragWorldPos.xz, grainFade > 0.0);
    vec3 viewVec = viewPos - fragWorldPos;
    float camDistSqXZ = dot(viewVec.xz, viewVec.xz);

    // ---- 2. Path & Shoreline Distance ----
    float meadowRoots = 0.0;
    float colony = 0.0;
    float distToPath = 1000.0;
    float shoreFactor = 0.0;
    float lakeDepthFactor = 0.0;
    float smoothSignedShore = 1000.0;
    if (u_ecologyEnabled != 0) {
        vec2 ecoUV = clamp((fragWorldPos.xz - u_ecologyRect.xy) / max(u_ecologyRect.zw, vec2(0.0001)), vec2(0.0), vec2(1.0));
        vec3 decodedDist = textureLod(u_ecologyDistance, ecoUV, 0.0).rgb;
        if (u_ecologyEnabled == 2) {
            meadowRoots = decodedDist.b;
            if (meadowRoots != 0.0)
                colony = textureLod(u_ecology, ecoUV, 0.0).r * meadowRoots;
        }
        distToPath = decodedDist.r * 5.1 - 0.5;
        smoothSignedShore = decodedDist.g * 5.5 - 3.1;
        if (smoothSignedShore < 0.0) {
            lakeDepthFactor = clamp(-smoothSignedShore * (1.0 / 2.6), 0.0, 1.0);
            shoreFactor = 1.0;
        } else {
            shoreFactor = max(1.0 - smoothstep(0.0, 0.25, smoothSignedShore),
                              (1.0 - smoothstep(0.05, 0.95, smoothSignedShore)) * 0.50);
        }
    } else if (u_pathSegCount > 0) {
        float minDistSq = 1000000.0;
        int count = clamp(u_pathSegCount, 0, MAX_PATH_SEGS);
        for (int i = 0; i < count; i++) {
            vec4 seg = u_pathSegs[i];
            vec2 pa = fragWorldPos.xz - seg.xy;
            vec2 ba = seg.zw - seg.xy;
            float h = clamp(dot(pa, ba) / max(dot(ba, ba), 0.0001), 0.0, 1.0);
            vec2 d = pa - ba * h;
            minDistSq = min(minDistSq, dot(d, d));
        }
        distToPath = sqrt(minDistSq);
    }

    if (u_lakeParams.z > 0.0 && u_lakeParams.w > 0.0) {
        vec2 lakeDelta = (fragWorldPos.xz - u_lakeParams.xy) / max(u_lakeParams.zw, vec2(0.0001));
        float lakeDistSq = dot(lakeDelta, lakeDelta);
        if (lakeDistSq < 1.5625) {
            float lakeDist = lakeDistSq * inversesqrt(max(lakeDistSq, 1e-8));
            shoreFactor = max(shoreFactor, 1.0 - smoothstep(0.96, 1.25, lakeDist));
            if (lakeDist < 1.0)
                lakeDepthFactor = max(lakeDepthFactor, 1.0 - lakeDist);
        }
    }

    // Keep deep riverbeds wet down to -2.20m while cutting outer cloud abyss at -0.45m (LANDMINES §340)
    float inWetChannel = 1.0 - smoothstep(-0.10, 0.35, smoothSignedShore);
    float waterElevationMask = mix(smoothstep(-0.45, -0.15, fragWorldPos.y),
                                   smoothstep(-2.20, -1.60, fragWorldPos.y),
                                   inWetChannel);
    lakeDepthFactor *= waterElevationMask;
    shoreFactor *= waterElevationMask;

    // ---- 3. Normal, Slope & Splat Fetch (lazy splat when ecology covers flat grass) ----
    vec3 geomNormal = fragWorldNormal * inversesqrt(max(dot(fragWorldNormal, fragWorldNormal), 1e-8));
    float slope = clamp(1.0 - geomNormal.y, 0.0, 1.0);
    float nonShoreCliff = 1.0 - smoothstep(0.02, 0.38, shoreFactor);
    float outerCliffElev = (1.0 - smoothstep(-1.80, -0.18, fragWorldPos.y)) * nonShoreCliff;

    float streamWet = 0.0;
    float rockScree = 0.0;
    if (u_ecologyEnabled == 0 || hasAlpine || slope > 0.12 || outerCliffElev > 0.05) {
        vec4 splatSample = textureLod(texture0, fragTexCoord, 0.0);
        streamWet = (u_ecologyEnabled != 0) ? 0.0 : splatSample.a;
        rockScree = splatSample.g;
    }

    // ---- 4. Four-Layer Weights ----
    float frostScree = TerrainFrostScree(rockScree, slope, bed.x) * U_ALPINE_BIOME;
    bool soilPossible = distToPath < PATH_INFLUENCE
                     || shoreFactor > 0.015
                     || (smoothSignedShore < 1.45 && fragWorldPos.y >= -0.45)
                     || streamWet > 0.80
                     || slope > 0.35 || frostScree > 0.0
                     || rockScree > 0.48
                     || outerCliffElev > 0.05
                     || fragWorldPos.y < -0.15
                     || nonLushBiome > 0.05;

    float wPath = 0.0;
    float wWetSoil = 0.0;
    float wCliff = 0.0;
    float wDrySoil = 0.0;
    float wGrass = 1.0;
    vec3 dirtDetail = vec3(0.5);

    if (soilPossible) {
        dirtDetail = TerrainSample(texPath, tiles, tiledUV * 0.85, uvDx * 0.85, uvDy * 0.85).rgb;
        if (mineralGround > 0.001) {
            vec3 broad = textureGrad(texPath, macroUV * 0.85, macroDx * 0.85, macroDy * 0.85).rgb;
            // Reject isolated bright seams in the broad mineral albedo.
            dirtDetail = mix(dirtDetail, min(broad, dirtDetail + 0.08), 0.18 * mineralGround);
        }
        wPath = 1.0 - smoothstep(1.10, 1.95, distToPath);
        float wPathMargin = smoothstep(0.95, 1.65, distToPath) * (1.0 - smoothstep(1.65, 3.1, distToPath));
        float streamShoreMask = (u_ecologyEnabled != 0) ? 0.0 : smoothstep(0.74, 0.96, streamWet);
        wWetSoil = max(shoreFactor * 0.85, streamShoreMask);
        if (lakeDepthFactor > 0.0)
            wWetSoil = mix(wWetSoil, 1.0, clamp(lakeDepthFactor * 2.0, 0.0, 1.0));

        float rimMask = outerCliffElev * (1.0 - smoothstep(0.0, 0.45, shoreFactor));
        float wSlope = max(smoothstep(0.42, 0.66, slope) * nonShoreCliff, rimMask * smoothstep(0.18, 0.38, slope));
        float outerAbyssMask = outerCliffElev * smoothstep(0.12, 0.30, slope);
        float rockCliff = max(smoothstep(0.48, 0.82, rockScree) * (1.0 - U_ALPINE_BIOME)
                            + frostScree, outerAbyssMask);
        if (hasArid) {
            rockCliff = mix(rockCliff, max(smoothstep(0.65, 0.92, rockScree) * smoothstep(0.18, 0.40, slope), outerAbyssMask), U_ARID_BIOME);
        }
        wCliff = clamp(max(wSlope, rockCliff), 0.0, 1.0) * (1.0 - shoreFactor * 0.99);

        if (u_ecologyEnabled != 0) {
            wGrass *= smoothstep(-0.04, 0.32, smoothSignedShore);
            wWetSoil = max(wWetSoil, (1.0 - smoothstep(-0.05, 0.36, smoothSignedShore)) * 0.92);
        }

        // Break up path shoulders without shifting the centre of the trail.
        float edge = wPath * (1.0 - wPath);
        wPath = clamp(wPath + edge * (bed.y - 0.5) * 1.45 * grainFade, 0.0, 1.0);
        vec4 layers = TerrainLayerWeights(wGrass, wWetSoil, wPath, wPathMargin * 0.78,
                                          wCliff, nonLushBiome);
        wGrass = layers.x; wDrySoil = layers.y; wWetSoil = layers.z; wPath = layers.w;
    }

    // ---- 5. Grass / Alpine Snowpack Layer ----
    vec3 blendedAlbedo = vec3(0.0);
    if (wGrass > LAYER_EPS) {
        vec3 colorGrass = TerrainSample(texGrass, tiles, tiledUV, uvDx, uvDy).rgb;
        float turfDetail = dot(colorGrass, vec3(0.2126, 0.7152, 0.0722));
        float detailContrast = clamp((turfDetail - 0.22) * 1.65, -0.26, 0.30);
        detailContrast = mix(detailContrast, clamp((turfDetail - 0.86) * 0.54, -0.09, 0.07), U_ALPINE_BIOME);

        vec3 turfBase = vec3(0.155, 0.228, 0.086);
        if (hasArid)   turfBase = mix(turfBase, u_aridGrusColor, U_ARID_BIOME);
        if (hasAlpine) turfBase = mix(turfBase, u_alpineSnowColor * (0.94 + 0.10 * turfDetail), U_ALPINE_BIOME);
        float tintLuma = dot(colDiffuse.rgb, vec3(0.299, 0.587, 0.114));
        if (tintLuma > 0.05) {
            turfBase *= mix(vec3(1.0), clamp(colDiffuse.rgb / tintLuma, vec3(0.78), vec3(1.22)), 0.30);
        }

        vec3 litterChroma = clamp(colorGrass / max(turfDetail, 0.06), vec3(0.75), vec3(1.30));
        vec3 grassAlbedo = turfBase * mix(vec3(1.0), litterChroma, 0.45 * (1.0 - U_ALPINE_BIOME * 0.7))
                         * (1.0 + detailContrast * (1.0 - U_ALPINE_BIOME * 0.55));

        float habitatVal = MeadowHabitat(fragWorldPos.xz);
        vec3 targetCanopyColor = MeadowCanopyColor(habitatVal);
        if (hasAlpine) {
            targetCanopyColor = mix(targetCanopyColor, u_alpineSnowColor * mix(0.95, 1.02, habitatVal), U_ALPINE_BIOME);
        }
        vec3 nearCanopy = mix(vec3(0.092, 0.156, 0.054), targetCanopyColor * 0.52, 0.52);
        if (hasAlpine) {
            nearCanopy = mix(nearCanopy, u_alpineSnowColor * (0.94 + 0.08 * detailContrast), U_ALPINE_BIOME);
        }
        grassAlbedo = mix(grassAlbedo, nearCanopy * (1.0 + detailContrast * 0.65 * (1.0 - U_ALPINE_BIOME * 0.6)), 0.45);

        if (camDistSqXZ > 144.0) {
            float camDist = camDistSqXZ * inversesqrt(camDistSqXZ);
            float distantBlend = smoothstep(12.0, 36.0, camDist) * wGrass * (1.0 - wCliff);
            grassAlbedo = mix(grassAlbedo, targetCanopyColor * GS_DISTANT_CANOPY_GAIN, distantBlend * 0.90);
        }
        if (u_ecologyEnabled == 2) {
            float eligible = 1.0 - max(nonLushBiome, U_ALPINE_BIOME);
            grassAlbedo = MeadowGround(grassAlbedo, targetCanopyColor, meadowRoots,
                                       colony, eligible, length(viewVec));
        }
        float gluma = dot(grassAlbedo, vec3(0.2126, 0.7152, 0.0722));
        grassAlbedo = mix(vec3(gluma), grassAlbedo, GS_GRASS_CHROMA);
        blendedAlbedo += grassAlbedo * wGrass;
    }

    // ---- 6. Soil, Biome Substrate, 1-Tap Dominant-Axis Cliff & Riverbed ----
    float isRiparian = clamp(shoreFactor * 1.25 + streamWet * 1.50 + lakeDepthFactor * 2.0, 0.0, 1.0);
    if (wDrySoil + wWetSoil + wPath > LAYER_EPS) {
        float pebbleRelief = smoothstep(0.26, 0.72, dirtDetail.r);
        vec3 loamColor = mix(vec3(0.10, 0.08, 0.05), vec3(0.18, 0.14, 0.09), pebbleRelief) * (0.86 + 0.28 * dirtDetail);
        if (hasArid) {
            vec2 dP = fragWorldPos.xz * 0.06;
            float dMacro = sin(dP.x * 1.7 + dP.y * 1.1) * 0.5 + 0.5;
            vec3 desertSand = mix(u_aridHardpanColor * 1.06, u_aridGrusColor * 1.18, dMacro) * (0.88 + 0.24 * dirtDetail);
            loamColor = mix(loamColor, desertSand, U_ARID_BIOME);
        }
        if (hasVolcanic) {
            float scoriaSlope = smoothstep(0.16, 0.44, slope);
            vec3 volcBase = mix(u_volcanicAshColor * (0.72 + 1.40 * dirtDetail),
                                u_volcanicScoriaColor * (0.76 + 1.10 * dirtDetail),
                                scoriaSlope * 0.65);
            loamColor = mix(loamColor, volcBase, U_VOLCANIC_BIOME * 0.96);
        }
        if (hasAlpine) {
            loamColor = mix(loamColor, u_alpinePermafrostColor * (0.92 + 0.26 * dirtDetail), U_ALPINE_BIOME);
        }
        if (hasMetallic) {
            float slateSlope = smoothstep(0.16, 0.45, slope);
            vec3 quartzBench = mix(vec3(0.46, 0.44, 0.40), vec3(0.62, 0.59, 0.53), pebbleRelief) * (0.82 + 0.36 * dirtDetail);
            loamColor = mix(loamColor, mix(quartzBench, u_ironSlateColor * (0.85 + 0.65 * dirtDetail), slateSlope * 0.72), U_METALLIC_BIOME * 0.92);
        }
        float exposure = max(U_VOLCANIC_BIOME, U_METALLIC_BIOME) * wDrySoil
                       * (1.0 - wCliff) * smoothstep(0.32, 0.80, bed.x);
        if (exposure > 0.001)
            loamColor = TerrainCrust(loamColor, TerrainSample(texGrass, tiles, tiledUV, uvDx, uvDy).rgb, exposure * 0.68);
        loamColor *= 1.0 + (bed.y - 0.5) * 0.22 * grainFade;
        if (wCliff > 0.02) {
            vec3 rockCol = loamColor * 1.1;
            if (u_groundRockEnabled != 0) {
                // Single-tap dominant-axis projection: zero vertical cliff stretching, same bandwidth as planar
                vec3 absWN = abs(geomNormal);
                vec2 rockUV, rockDx, rockDy;
                if (absWN.y >= absWN.x && absWN.y >= absWN.z) {
                    rockUV = fragWorldPos.xz * 0.35; rockDx = wpDx * 0.35; rockDy = wpDy * 0.35;
                } else if (absWN.x >= absWN.z) {
                    rockUV = fragWorldPos.zy * 0.35; rockDx = wpDx3.zy * 0.35; rockDy = wpDy3.zy * 0.35;
                } else {
                    rockUV = fragWorldPos.xy * 0.35; rockDx = wpDx3.xy * 0.35; rockDy = wpDy3.xy * 0.35;
                }
                vec3 rockTint = vec3(0.55, 0.54, 0.50);
                if (hasArid)     rockTint = mix(rockTint, vec3(0.68, 0.56, 0.45), U_ARID_BIOME);
                if (hasVolcanic) rockTint = mix(rockTint, vec3(0.24, 0.20, 0.20), U_VOLCANIC_BIOME);
                if (hasAlpine)   rockTint = mix(rockTint, vec3(0.66, 0.72, 0.80), U_ALPINE_BIOME);
                rockCol = textureGrad(u_groundRock, rockUV, rockDx, rockDy).rgb * rockTint;
            }
            loamColor = mix(loamColor, rockCol, smoothstep(0.05, 0.55, wCliff));
        }

        vec3 sandColor;
        if (hasVolcanic && U_VOLCANIC_BIOME > 0.5) {
            sandColor = mix(u_volcanicAshColor * (0.62 + 1.05 * dirtDetail),
                            u_volcanicScoriaColor * (0.78 + 0.90 * dirtDetail),
                            clamp(shoreFactor * 0.8 + pebbleRelief * 0.3, 0.0, 1.0));
        } else if (hasAlpine && U_ALPINE_BIOME > 0.5) {
            sandColor = mix(u_alpinePermafrostColor * (0.64 + 0.72 * dirtDetail),
                            u_alpineGlacialIceColor * 0.88,
                            clamp((1.0 - lakeDepthFactor) * 0.65, 0.0, 1.0));
        } else {
            sandColor = mix(vec3(0.50, 0.46, 0.37), vec3(0.34, 0.31, 0.25), clamp(shoreFactor * 0.85, 0.0, 1.0)) * (0.86 + 0.28 * dirtDetail);
        }
        vec3 pathColor = mix(vec3(0.34, 0.28, 0.19), vec3(0.42, 0.36, 0.26), dirtDetail.r);
        blendedAlbedo += loamColor * wDrySoil + sandColor * wWetSoil + pathColor * wPath;
    }

    float rootedSoil = meadowRoots * (1.0 - wPath) * (1.0 - smoothstep(0.30, 0.85, wCliff));

    // ---- 7. Lighting, Analytic-AA Arid Ripples & 1-Tap Shadow ----
    vec3 surfNormal = geomNormal;
    if (hasArid && camDistSqXZ < 484.0) {
        const vec2 wDir = vec2(0.873, 0.487);
        float along = dot(fragWorldPos.xz, wDir);
        float across = dot(fragWorldPos.xz, vec2(-0.487, 0.873));
        float warp = sin(fragWorldPos.x * 0.21 + fragWorldPos.z * 0.17) * 1.15 + sin(across * 0.72) * 0.38;
        float rPhase = along * 17.5 + warp * 1.8;
        float fwR = (abs(dot(wpDx, wDir)) + abs(dot(wpDy, wDir))) * 17.5;
        float rippleAA = 1.0 - smoothstep(1.6, 3.4, fwR);
        float windPatch = 0.25 + 0.75 * smoothstep(-0.20, 0.45, sin(fragWorldPos.x * 0.16 - fragWorldPos.z * 0.13));
        float rGate = (1.0 - smoothstep(0.24, 0.50, slope)) * (1.0 - wCliff * 0.80) * (1.0 - isRiparian)
                    * (1.0 - smoothstep(196.0, 484.0, camDistSqXZ)) * rippleAA * windPatch * U_ARID_BIOME;
        vec3 nRaw = geomNormal + vec3(wDir.x, 0.0, wDir.y) * (cos(rPhase) * 0.13 * rGate);
        surfNormal = nRaw * inversesqrt(max(dot(nRaw, nRaw), 1e-8));
        blendedAlbedo *= (1.0 - (0.5 - 0.5 * sin(rPhase)) * 0.045 * rGate);
    }

    float rawNdotL = dot(surfNormal, light);
    float wrapNdotL = max((rawNdotL + 0.38) * 0.7246, 0.0);
    float horizonEnv = smoothstep(0.02, 0.38, max(light.y, 0.0)) * 0.66 + 0.34;
    float effectiveNdotL = wrapNdotL * horizonEnv;

    float dynShadowCov;
    float rawShadow = MapShadowVisibilityCovLS(v_lightSpace, v_staticLightSpace, surfNormal, light, dynShadowCov);

    // Soften aliased thin-grass shadows on wet creek sand
    float wetSandMask = clamp(max(lakeDepthFactor * 4.0, isRiparian * 0.90), 0.0, 1.0);
    float softShadow = mix(rawShadow, mix(sqrt(max(rawShadow, 0.0)), 1.0, 0.55), max(wetSandMask, rootedSoil));
    float shadow = mix(mix(0.24, 0.44, max(wGrass * 0.4, wetSandMask)), 1.0, softShadow);
    float sunVisibility = (shadow > 0.001) ? shadow * Environment_CloudVisibility(u_cloudNoise, fragWorldPos) : 0.0;

    vec3 ambient = Environment_HemisphereIrradiance(surfNormal, actualAmbient) * mix(0.92, 1.0, softShadow);
    vec3 groundLit = blendedAlbedo * (ambient + actualLight * effectiveNdotL * sunVisibility);

    // Lightweight rain wetness darkening & flat puddle specular
    if (u_groundWetness > 0.01 && waterElevationMask > 0.05) {
        float w = clamp(u_groundWetness, 0.0, 1.0);
        float porosity = clamp(wPath + wDrySoil * 0.7 + wCliff * 0.5 + wGrass * 0.25, 0.0, 1.0);
        groundLit *= mix(1.0, 0.66, porosity * w * 0.65);

        float flatMask = smoothstep(0.88, 0.96, geomNormal.y);
        float puddleNoise = sin(fragWorldPos.x * 0.45 + cos(fragWorldPos.z * 0.38)) * 0.5 + 0.5;
        float puddleMask = flatMask * smoothstep(0.45 - w * 0.25, 0.75, puddleNoise) * w;
        if (puddleMask > 0.01) {
            vec3 viewDir = viewVec * inversesqrt(max(dot(viewVec, viewVec), 0.0001));
            float om = 1.0 - max(dot(geomNormal, viewDir), 0.0);
            float om2 = om * om;
            float fresnelPuddle = 0.04 + 0.96 * (om2 * om2 * om);
            groundLit = mix(groundLit, actualAmbient * vec3(0.85, 0.95, 1.12), puddleMask * fresnelPuddle * 0.50);
        }
    }

    groundLit += VFXLights_AccumulateFlat(fragPosition, blendedAlbedo);

    if (hasVolcanic && waterElevationMask > 0.05) {
        float magmaFalloff = exp(-max(smoothSignedShore, 0.0) * 0.42) * waterElevationMask;
        float wallBounce = 0.35 + 0.65 * (1.0 - max(surfNormal.y, 0.0));
        vec3 magmaLight = vec3(1.15, 0.32, 0.06) * (magmaFalloff * wallBounce * U_VOLCANIC_BIOME * u_magmaGlowStrength * 0.40);
        groundLit += blendedAlbedo * magmaLight + magmaLight * 0.08;
    }

    if (veil > 0.001)
        groundLit = mix(groundLit, cloudVeilColor, veil);

    if (camDistSqXZ > 1225.0) {
        float aerialEndSq = mix(21025.0, 102400.0, U_ARID_BIOME);
        float aerialFactor = smoothstep(1225.0, aerialEndSq, camDistSqXZ) * (1.0 - smoothstep(2.5, 11.5, fragWorldPos.y) * 0.35);
        vec3 warmAerial = actualAmbient * vec3(0.88, 0.84, 0.78) + actualLight * vec3(0.28, 0.22, 0.16);
        vec3 horizonAerial = hasAlpine
            ? mix(warmAerial, actualAmbient * vec3(0.94, 1.02, 1.18) + actualLight * vec3(0.24, 0.25, 0.27), U_ALPINE_BIOME)
            : warmAerial;
        groundLit = mix(groundLit, horizonAerial, aerialFactor * mix(0.28, 0.36, max(U_ARID_BIOME, U_ALPINE_BIOME)));
    }

    if (U_ARID_BIOME < 0.5 && fragWorldPos.y < -1.80) {
        float cloudImmersion = 1.0 - smoothstep(-4.80, -1.80, fragWorldPos.y);
        vec3 warmCloudBase = mix(vec3(0.56, 0.62, 0.72), vec3(0.95, 0.92, 0.86), 0.55);
        vec3 cloudBaseTone = hasAlpine
            ? mix(warmCloudBase, mix(vec3(0.68, 0.76, 0.88), vec3(0.94, 0.96, 1.00), 0.65), U_ALPINE_BIOME)
            : warmCloudBase;
        vec3 cloudHazeLight = actualAmbient * 0.85 + actualLight * (0.42 * max(light.y + 0.35, 0.25));
        groundLit = mix(groundLit, cloudBaseTone * cloudHazeLight, cloudImmersion * 0.92);
    }

    finalColor = vec4(groundLit, 1.0);
}
