#version 330

// Đợt E / E2 — VFX point lights.
#include "core/shaders/common/vfx_lights.glsl"
// Sharp C1 B-spline PCF & sin(theta) normal offset eliminate acne and blocky edges on terrain.
#define MAP_DYNAMIC_SHADOW_RADIUS 1.0
#define MAP_SHADOW_NORMAL_OFFSET_TEXELS 0.85

#include "maps/toolkit/shaders/map_shadow.glsl"
#include "environment/shaders/cloud_shadow.glsl"
#include "environment/shaders/hemisphere_lighting.glsl"
#include "maps/toolkit/shaders/meadow_palette.glsl"
#include "core/shaders/common/noise.glsl"
#include "maps/toolkit/shaders/terrain_surface.glsl"
#include "maps/toolkit/shaders/terrain_layers.glsl"

// ---- Look knobs (tinh chỉnh hài hòa màu cỏ & nền đất cho song_quao) ----
#define GS_DISTANT_CANOPY_GAIN 1.04
#define GS_CREST_COOL vec3(0.92, 0.99, 0.94)
#define GS_CREST_WARM vec3(1.04, 1.03, 0.95)
#define GS_GRASS_CHROMA 0.96
#define GS_NEAR_DETAIL_BOOST 0.22

uniform sampler2D u_cloudNoise;
#include "maps/toolkit/shaders/terrain_relief.glsl"
uniform int u_groundDetail;
uniform sampler2D u_groundRelief;
uniform int u_groundReliefEnabled;
uniform sampler2D u_groundDebris;
uniform int u_groundDebrisEnabled;

in vec2 fragTexCoord;
in vec3 fragPosition;
in vec3 fragNormal;
in vec3 fragWorldPos;
in vec3 fragWorldNormal;
in vec4 v_lightSpace;
in vec4 v_staticLightSpace;
in vec2 v_macroPatchAndField;

uniform vec4 colDiffuse;
uniform sampler2D texture0;           // Splatmap
uniform sampler2D texGrass;           // Meadow substrate detail
uniform sampler2D texPath;            // Soil / dirt detail
uniform sampler2D texGrassMaterial;   // packed normal RGB, roughness A
uniform sampler2D texSoilMaterial;    // packed normal RGB, roughness A
uniform sampler2D u_groundRock;       // High-res rock/cliff diffuse
uniform sampler2D u_groundRockNormal; // High-res rock/cliff normal map
uniform int u_groundRockEnabled;      // 1 if dedicated rock maps are active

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
uniform float u_strataStrength;
uniform vec3 u_aridGrusColor;
uniform vec3 u_aridHardpanColor;
uniform vec3 u_aridLichenColor;
uniform float u_volcanicBiomeFactor;
uniform float u_magmaGlowStrength;
uniform vec3 u_volcanicAshColor;
uniform vec3 u_volcanicScoriaColor;
uniform vec3 u_volcanicSulfurColor;
uniform float u_alpineBiomeFactor;
uniform float u_snowSparkleStrength;
uniform vec3 u_alpineSnowColor;
uniform vec3 u_alpinePermafrostColor;
uniform vec3 u_alpineGlacialIceColor;
uniform float u_metallicBiomeFactor;
uniform float u_oreVeinStrength;
uniform vec3 u_goldVeinColor;
uniform vec3 u_silverVeinColor;
uniform vec3 u_ironSlateColor;

out vec4 finalColor;

#define LAYER_EPS 0.003
#define PATH_INFLUENCE 3.55

// Vectorized 4-corner value noise (half the ALU of 4 scalar vec3 hashes)
float GroundValueNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    vec4 ix = i.xxxx + vec4(0.0, 1.0, 0.0, 1.0);
    vec4 iy = i.yyyy + vec4(0.0, 0.0, 1.0, 1.0);
    vec4 h = fract(ix * 0.1031 + iy * 0.1030);
    h = fract(h * (h + 33.33) * (ix * 0.1030 + iy * 0.0973 + h));
    vec2 m = mix(h.xz, h.yw, u.x);
    return mix(m.x, m.y, u.y);
}

void main()
{
    // ---- 0. Uniform Derivatives (computed once before any early-out or branch) ----
    vec2 baseUvDx = dFdx(fragTexCoord), baseUvDy = dFdy(fragTexCoord);
    vec2 tiledUV = fragTexCoord * tiling;
    vec2 uvDx = baseUvDx * tiling, uvDy = baseUvDy * tiling;
    vec3 wpDx3 = dFdx(fragWorldPos), wpDy3 = dFdy(fragWorldPos);
    vec2 wpDx = wpDx3.xz, wpDy = wpDy3.xz;
    float pixelMetersSq = max(dot(wpDx, wpDx), dot(wpDy, wpDy));
    // Giữ chi tiết vi mô lên tới ~45m để địa hình trung/hậu cảnh không bị bệt phẳng
    float detailResolve = 1.0 - smoothstep(0.0004, 0.0160, pixelMetersSq);
    bool highDetailGround = u_groundDetail != 0;

    // Uniform biome flags: zero warp divergence when skipping inactive biomes
    bool hasArid = (u_aridBiomeFactor > 0.005);
    bool hasVolcanic = (u_volcanicBiomeFactor > 0.005);
    bool hasAlpine = (u_alpineBiomeFactor > 0.005);
    bool hasMetallic = (u_metallicBiomeFactor > 0.005);
    float nonLushBiome = max(max(u_aridBiomeFactor, u_volcanicBiomeFactor), u_metallicBiomeFactor);
    float anySpecialBiome = max(nonLushBiome, u_alpineBiomeFactor);

    // ---- 1. Splat Fetch & Lighting Basis ----
    vec4 splatSample = textureLod(texture0, fragTexCoord, 0.0);
    float streamWet = (u_ecologyEnabled != 0) ? 0.0 : splatSample.a;
    float rockScree = splatSample.g;

    float mineralGround = max(nonLushBiome, u_alpineBiomeFactor);
    vec2 macroUV = tiledUV;
    vec2 macroDx = uvDx, macroDy = uvDy;
    tiledUV = TerrainDetailUV(macroUV, fragWorldPos.xz, mineralGround);
    uvDx = dFdx(tiledUV);
    uvDy = dFdy(tiledUV);
    TerrainTiles tiles = TerrainProject(fragWorldPos.xz);
    vec2 bed = TerrainSediment(fragWorldPos.xz);
    float footprint = max(length(wpDx), length(wpDy));
    float grainFade = 1.0 - smoothstep(0.020, 0.095, footprint);

    float lightLenSq = dot(lightDir, lightDir);
    vec3 light = (lightLenSq > 0.01) ? (-lightDir * inversesqrt(lightLenSq)) : vec3(0.0, 1.0, 0.0);
    vec3 actualAmbient = (ambientColor.a == 0.0) ? vec3(0.4) : ambientColor.rgb;
    vec3 actualLight   = (lightColor.a == 0.0)   ? vec3(1.0) : lightColor.rgb;
    actualLight *= 1.0 / (1.0 + max(light.y - 0.32, 0.0) * 1.18);

    // ---- 2. Cloud veil (keep neighbouring fragments active for surface gradients) ----
    float veil = 0.0;
    vec3 cloudVeilColor = vec3(0.0);
    if (fragWorldPos.y < 0.1 && u_islandRect.z > 0.0 && u_islandRect.w > 0.0) {
        float edge = MapIslandDistance(fragWorldPos.xz, u_islandRect, u_islandShape.x);
        veil = smoothstep(-max(u_islandShape.y, 0.1), 0.0, edge + max(u_islandShape.z, 0.0))
             * (1.0 - smoothstep(-2.0, 0.1, fragWorldPos.y));
        if (veil > 0.001) {
            vec3 cloudLight = clamp(actualAmbient + actualLight * max((light.y + 0.4) * 0.7142857, 0.0) * 0.55, 0.0, 1.05);
            cloudVeilColor = vec3(0.88, 0.91, 0.96) * cloudLight;
        }
    }

    vec3 viewVec = viewPos - fragWorldPos;
    float camDistSqXZ = dot(viewVec.xz, viewVec.xz);
    bool nearDualScale = highDetailGround && (camDistSqXZ < 144.0);
    float dualScaleFade = 1.0 - smoothstep(81.0, 144.0, camDistSqXZ);

    // ---- 3. Distance to Path & Continuous 16-bit Shoreline ----
    float meadowRoots = 0.0;
    vec4 ecology = vec4(1.0, 0.6, 0.0, 0.5);
    float distToPath = 1000.0;
    float shoreFactor = 0.0;
    float lakeDepthFactor = 0.0;
    float smoothSignedShore = 1000.0;
    float variableShore = 1000.0;
    if (u_ecologyEnabled != 0) {
        vec2 ecoUV = clamp((fragWorldPos.xz - u_ecologyRect.xy) / max(u_ecologyRect.zw, vec2(0.0001)), vec2(0.0), vec2(1.0));
        ecology = textureLod(u_ecology, ecoUV, 0.0);

        vec3 decodedDist = textureLod(u_ecologyDistance, ecoUV, 0.0).rgb;
        if (u_ecologyEnabled == 2) meadowRoots = decodedDist.b;
        distToPath = decodedDist.r * 5.1 - 0.5;
        float signedShore = decodedDist.g * 5.5 - 3.1;

        // With the maximum 0.18 m warp, distances past 1.64 m stay beyond
        // the 1.45 m wet fringe. Magma bounce uses the full warped distance.
        smoothSignedShore = signedShore;
        if (hasVolcanic || signedShore < 1.64) {
            float shoreWarp = sin(fragWorldPos.x * 0.34 + fragWorldPos.z * 0.27) * 0.10
                            + cos(fragWorldPos.z * 0.76 - fragWorldPos.x * 0.58) * 0.05
                            + sin(fragWorldPos.x * 1.85 + fragWorldPos.z * 1.55) * 0.03;
            smoothSignedShore += shoreWarp;
        }
        if (smoothSignedShore < 0.0) {
            lakeDepthFactor = clamp(-smoothSignedShore * (1.0 / 2.6), 0.0, 1.0);
            shoreFactor = 1.0;
        } else {
            float wetCore = 1.0 - smoothstep(0.0, 0.20, smoothSignedShore);
            float dampFringe = 1.0 - smoothstep(0.05, 0.85, smoothSignedShore);
            float riparianInfluence = 1.0 - smoothstep(0.10, 1.45, smoothSignedShore);
            shoreFactor = max(wetCore, max(dampFringe * 0.50, riparianInfluence * 0.20));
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

    // ---- 4. Shoreline Wetness & Lake Basin ----
    if (u_lakeParams.z > 0.0 && u_lakeParams.w > 0.0) {
        vec2 lakeDelta = (fragWorldPos.xz - u_lakeParams.xy) / max(u_lakeParams.zw, vec2(0.0001));
        float lakeDistSq = dot(lakeDelta, lakeDelta);
        if (lakeDistSq < 1.5625) {
            float lakeDist = lakeDistSq * inversesqrt(max(lakeDistSq, 1e-8));
            shoreFactor = max(shoreFactor, 1.0 - smoothstep(0.96, 1.25, lakeDist));
            if (lakeDist < 1.0) {
                lakeDepthFactor = max(lakeDepthFactor, 1.0 - lakeDist * mix(1.0, lakeDist, 0.6));
            }
        }
    }

    // Gate river/lake water phenomena to real water elevation (LANDMINES §340)
    float inWetChannel = 1.0 - smoothstep(-0.10, 0.35, smoothSignedShore);
    float waterElevationMask = mix(smoothstep(-0.45, -0.15, fragWorldPos.y),
                                   smoothstep(-2.20, -1.60, fragWorldPos.y),
                                   inWetChannel);
    lakeDepthFactor *= waterElevationMask;
    shoreFactor *= waterElevationMask;

    // ---- 5. Geometry Normal & Slope (reuses uniform wpDx3/wpDy3 from section 0) ----
    vec3 geomNormal = fragNormal * inversesqrt(max(dot(fragNormal, fragNormal), 1e-8));
    vec3 geomWorldNormal = fragWorldNormal * inversesqrt(max(dot(fragWorldNormal, fragWorldNormal), 1e-8));
    vec3 faceCross = cross(wpDx3, wpDy3);
    float faceLenSq = dot(faceCross, faceCross);
    float geoSlope = (faceLenSq > 1e-10)
        ? clamp(1.0 - abs(faceCross.y) * inversesqrt(faceLenSq), 0.0, 1.0)
        : 0.0;
    float smoothSlope = clamp(1.0 - geomWorldNormal.y, 0.0, 1.0);
    float slope = mix(max(smoothSlope, geoSlope), smoothSlope, u_alpineBiomeFactor);

    // Plateau rim drops into the abyss strictly below -0.55m (LANDMINES.md §135, §398)
    float nonShoreCliff = 1.0 - smoothstep(0.02, 0.38, shoreFactor);
    float outerCliffElev = clamp(
        ((1.0 - smoothstep(-1.10, -0.18, fragWorldPos.y)) + (1.0 - smoothstep(-1.60, -0.75, fragWorldPos.y)))
        * nonShoreCliff, 0.0, 1.0);
    if (hasArid) {
        slope = mix(slope, max(smoothSlope, geoSlope * 0.55), u_aridBiomeFactor * (1.0 - outerCliffElev));
    }

    // ---- 6. Soil Detail (explicit textureGrad preserves hardware 8x AF) ----
    float frostScree = TerrainFrostScree(rockScree, slope, bed.x) * u_alpineBiomeFactor;
    bool soilPossible = distToPath < PATH_INFLUENCE
                     || shoreFactor > 0.015
                     || (smoothSignedShore < 1.45 && fragWorldPos.y >= -0.45)
                     || streamWet > 0.80
                     || slope > 0.35 || frostScree > 0.0
                     || outerCliffElev > 0.05
                     || fragWorldPos.y < -0.15
                     || nonLushBiome > 0.05;
    vec4 colorDirt = vec4(0.5, 0.5, 0.5, 1.0);
    vec3 dirtDetail = vec3(0.5);
    vec2 dirtUvDx = uvDx * 0.85;
    vec2 dirtUvDy = uvDy * 0.85;
    if (soilPossible) {
        colorDirt = TerrainSample(texPath, tiles, tiledUV * 0.85, dirtUvDx, dirtUvDy);
        if (nearDualScale) {
            vec2 broadDirtUV = vec2(-tiledUV.y * 0.31 + 8.5, tiledUV.x * 0.31 + 14.2);
            vec2 broadDirtDx = vec2(-uvDx.y, uvDx.x) * 0.31;
            vec2 broadDirtDy = vec2(-uvDy.y, uvDy.x) * 0.31;
            vec3 broadDirt = textureGrad(texPath, broadDirtUV, broadDirtDx, broadDirtDy).rgb;
            vec3 broadMod = clamp(broadDirt / max(dot(broadDirt, vec3(0.3333)), 0.18), vec3(0.80), vec3(1.22));
            float broadWeight = mix(0.45, 0.32, u_aridBiomeFactor);
            dirtDetail = clamp(colorDirt.rgb * mix(vec3(1.0), broadMod, broadWeight * dualScaleFade), vec3(0.0), vec3(1.0));
        } else {
            dirtDetail = colorDirt.rgb;
        }
    }

    float wPath = 0.0;
    float wWetSoil = 0.0;
    float wCliff = 0.0;
    float wDrySoil = 0.0;
    float wGrass = 1.0;

    if (soilPossible) {
        if (mineralGround > 0.001) {
            vec3 broad = textureGrad(texPath, macroUV * 0.85, macroDx * 0.85, macroDy * 0.85).rgb;
            // Reject isolated bright seams in the broad mineral albedo.
            dirtDetail = mix(dirtDetail, min(broad, dirtDetail + 0.08), 0.18 * mineralGround);
        }
        if (distToPath < PATH_INFLUENCE) {
            float pathMeander = sin(fragWorldPos.x * 0.85 + fragWorldPos.z * 1.15) * 0.22
                              + sin(fragWorldPos.x * 2.30 - fragWorldPos.z * 1.70) * 0.11;
            distToPath += pathMeander;
            if (u_ecologyEnabled != 0)
                distToPath += (dirtDetail.r - 0.5) * 0.18;
        }

        // ---- 7. Four-Layer Weights & Height-Based Relief Blending ----
        wPath = 1.0 - smoothstep(1.10, 1.95, distToPath);
        float wPathMargin = smoothstep(0.95, 1.65, distToPath) * (1.0 - smoothstep(1.65, 3.1, distToPath));
        float streamShoreMask = (u_ecologyEnabled != 0) ? smoothstep(0.86, 0.98, streamWet) : smoothstep(0.74, 0.96, streamWet);
        wWetSoil = max(shoreFactor * 0.85, streamShoreMask);
        if (lakeDepthFactor > 0.0) {
            wWetSoil = mix(wWetSoil, 1.0, clamp(lakeDepthFactor * 2.0, 0.0, 1.0));
        }

        float rimMask = outerCliffElev * (1.0 - smoothstep(0.0, 0.45, shoreFactor));
        float cliffSlopeGate = smoothstep(0.36, 0.60, slope) * (1.0 - smoothstep(0.02, 0.40, shoreFactor));
        float wSlope = max(cliffSlopeGate, rimMask * smoothstep(0.18, 0.38, slope));
        float outerAbyssMask = outerCliffElev * smoothstep(0.12, 0.30, slope);
        float rockCliff = max(smoothstep(0.48, 0.82, rockScree) * (1.0 - u_alpineBiomeFactor)
                            + frostScree, outerAbyssMask);
        if (hasArid) {
            float aridRockCliff = max(smoothstep(0.65, 0.92, rockScree) * smoothstep(0.18, 0.40, slope), outerAbyssMask);
            rockCliff = mix(rockCliff, aridRockCliff, u_aridBiomeFactor);
        }
        wCliff = clamp(max(wSlope, max(rockCliff, outerAbyssMask)), 0.0, 1.0) * (1.0 - shoreFactor * 0.99);

        // The bank noise spans ±0.75 m. Past 1.50 m, the resulting distance
        // remains beyond every bank blend, including the 0.75 m alpine band.
        if (u_ecologyEnabled != 0 && smoothSignedShore < 1.50) {
            vec2 warpXZ = fragWorldPos.xz + vec2(
                sin(fragWorldPos.z * 0.41 + fragWorldPos.x * 0.19) * 0.35,
                cos(fragWorldPos.x * 0.37 - fragWorldPos.z * 0.23) * 0.35);
            float bankNoiseMacro = sin(warpXZ.x * 0.31 + warpXZ.y * 0.24) * 0.22
                                 + cos(warpXZ.y * 0.53 - warpXZ.x * 0.39) * 0.14;
            float bankNoiseMed   = sin(warpXZ.x * 1.27 - warpXZ.y * 0.91) * 0.08
                                 + cos(warpXZ.y * 1.73 + warpXZ.x * 1.19) * 0.05;
            float bankNoiseMicro = sin(warpXZ.x * 3.70 + warpXZ.y * 2.50) * 0.03
                                 + cos(warpXZ.y * 4.90 - warpXZ.x * 3.30) * 0.02;
            variableShore = smoothSignedShore + bankNoiseMacro + bankNoiseMed + bankNoiseMicro;

            variableShore += (bed.x - 0.5) * 0.31 + (bed.y - 0.5) * 0.11 * grainFade;
            float grassTaper = smoothstep(-0.02, 0.42, variableShore);
            float rosetteFringe = smoothstep(0.02, 0.34, variableShore + bankNoiseMicro * 0.75);
            wGrass *= mix(grassTaper, rosetteFringe, 0.46);

            float riparianFringe = 1.0 - smoothstep(-0.04, 0.44, variableShore);
            wWetSoil = max(wWetSoil, riparianFringe * 0.94);
        }

        // Break up path shoulders without shifting the centre of the trail.
        float edge = wPath * (1.0 - wPath);
        wPath = clamp(wPath + edge * (bed.y - 0.5) * 1.45 * grainFade, 0.0, 1.0);
        vec4 layers = TerrainLayerWeights(wGrass, wWetSoil, wPath, wPathMargin * 0.78,
                                          wCliff, nonLushBiome);
        wGrass = layers.x; wDrySoil = layers.y; wWetSoil = layers.z; wPath = layers.w;
    }

    vec4 weights = vec4(wGrass, wDrySoil, wWetSoil, wPath);
    vec4 resolved = weights;
    vec2 litterClasses = vec2(0.5);
    float reliefShadow = 1.0;

    vec4 substrateRelief = vec4(0.5);
    float reliefFade = detailResolve * (1.0 - smoothstep(324.0, 784.0, camDistSqXZ));
    if (highDetailGround && u_groundReliefEnabled != 0 && reliefFade > 0.0) {
        vec4 sampleBed = TerrainSample(u_groundRelief, tiles, tiledUV, uvDx, uvDy);
        sampleBed.g = TerrainSample(u_groundRelief, tiles, tiledUV * 0.85, dirtUvDx, dirtUvDy).g;
        // The mineral companion is periodic analytic relief. Preserve
        // the wind-shaped features and suppress the cross-hatched carrier.
        sampleBed.rg = mix(sampleBed.rg, 0.5 + 0.34 * (sampleBed.rg - 0.5)
                         + 0.26 * (bed.y - 0.5), mineralGround);
        substrateRelief = mix(substrateRelief, sampleBed, reliefFade);
        litterClasses = substrateRelief.ba;
        float combinedSoil = weights.y + weights.w;
        float dominantWeight = max(max(weights.x, combinedSoil), weights.z);
        float boundaryBlend = 1.0 - smoothstep(0.84, 0.97, dominantWeight);
        if (boundaryBlend > 0.005) {
            float soilHeight = substrateRelief.g;
            vec3 groupWeights = vec3(weights.x, combinedSoil, weights.z);
            vec3 groupRelief  = vec3(substrateRelief.r, soilHeight, soilHeight);
            vec3 heights = groupWeights + (groupRelief - 0.5) * 0.28;
            float peak = max(max(heights.x, heights.y), heights.z);
            vec3 candidates = max(heights - vec3(peak - 0.34), vec3(0.0)) * groupWeights;
            candidates /= max(dot(candidates, vec3(1.0)), 0.0001);
            float pathRatio = weights.w / max(combinedSoil, 0.0001);
            vec4 groupedResolved = vec4(candidates.x, candidates.y * (1.0 - pathRatio), candidates.z, candidates.y * pathRatio);
            resolved = mix(resolved, groupedResolved, reliefFade * 0.52 * boundaryBlend);

            float heightDelta = (substrateRelief.r - soilHeight) * (resolved.x - (1.0 - resolved.x));
            reliefShadow = clamp(1.0 + heightDelta * 0.28 * detailResolve * boundaryBlend, 0.85, 1.05);
        }
    }
    wGrass = resolved.x; wDrySoil = resolved.y;
    wWetSoil = resolved.z; wPath = resolved.w;

    float soilWeight = clamp(wDrySoil + wWetSoil + wPath, 0.0, 1.0);
    bool hasGrass = wGrass > LAYER_EPS;
    bool hasSoil  = soilWeight > LAYER_EPS;

    // ---- 8. Grass Layer & Distant 3D Faux-Canopy Relief ----
    vec3 grassAlbedo = vec3(0.0);
    float fineGrassLuma = 0.5;
    vec4 grassMaterial = vec4(0.5, 0.5, 1.0, 0.82);
    float distantTuftRelief = 0.0;
    vec2 distantTuftNormal = vec2(0.0);

    if (hasGrass) {
        vec4 colorGrass = TerrainSample(texGrass, tiles, tiledUV, uvDx, uvDy);
        vec3 blendedGrass = colorGrass.rgb;
        if (nearDualScale) {
            vec2 broadGrassUV = vec2(tiledUV.y * 0.38 + 17.0, -tiledUV.x * 0.38 + 9.0);
            vec2 broadGrassDx = vec2(uvDx.y, -uvDx.x) * 0.38;
            vec2 broadGrassDy = vec2(uvDy.y, -uvDy.x) * 0.38;
            vec3 broadGrass = textureGrad(texGrass, broadGrassUV, broadGrassDx, broadGrassDy).rgb;
            blendedGrass = mix(colorGrass.rgb, broadGrass, 0.28 * dualScaleFade);
        }
        if (highDetailGround && camDistSqXZ < 400.0) {
            float grassMatFade = 1.0 - smoothstep(225.0, 400.0, camDistSqXZ);
            vec4 sampledGrassMat = TerrainSample(texGrassMaterial, tiles, tiledUV, uvDx, uvDy);
            grassMaterial = mix(grassMaterial, sampledGrassMat, grassMatFade);
        }
        fineGrassLuma = dot(colorGrass.rgb, vec3(0.2126, 0.7152, 0.0722));

        if (highDetailGround && camDistSqXZ < 144.0 && u_aridBiomeFactor < 0.5) {
            float closeWeight = (1.0 - camDistSqXZ * (1.0 / 144.0)) * detailResolve * (1.0 - u_alpineBiomeFactor);
            float microFiber = 0.0;
            if (closeWeight != 0.0) {
                float fiberA = sin(fragWorldPos.x * 26.0 + fragWorldPos.z * 19.0)
                             * cos(fragWorldPos.x * -17.0 + fragWorldPos.z * 29.0);
                float fiberB = sin(fragWorldPos.x * 54.0 - fragWorldPos.z * 48.0);
                microFiber = (fiberA * 0.65 + fiberB * 0.35) * closeWeight;
                blendedGrass *= 1.0 + microFiber * 0.14;
            }
            fineGrassLuma = clamp(fineGrassLuma + microFiber * 0.08, 0.05, 0.95);
        }

        float turfDetail = dot(blendedGrass, vec3(0.2126, 0.7152, 0.0722));
        float detailContrast = clamp((turfDetail - 0.22) * 1.65, -0.26, 0.30);
        // Snow already contains its own high-key albedo. Applying grass
        // exposure to it clips away the soft variations in the snowpack.
        detailContrast = mix(detailContrast, clamp((turfDetail - 0.86) * 0.54, -0.09, 0.07), u_alpineBiomeFactor);

        vec3 turfBase = vec3(0.138, 0.212, 0.078);
        if (hasArid)   turfBase = mix(turfBase, u_aridGrusColor, u_aridBiomeFactor);
        if (hasAlpine) turfBase = mix(turfBase, u_alpineSnowColor * (0.94 + 0.12 * turfDetail), u_alpineBiomeFactor);
        float tintLuma = dot(colDiffuse.rgb, vec3(0.299, 0.587, 0.114));
        if (tintLuma > 0.05) {
            vec3 normalizedTint = clamp(colDiffuse.rgb / tintLuma, vec3(0.78), vec3(1.22));
            turfBase *= mix(vec3(1.0), normalizedTint, 0.30);
        }

        vec3 humusPocketTone = hasArid ? mix(vec3(0.152, 0.168, 0.088), u_aridHardpanColor, u_aridBiomeFactor)
                                       : vec3(0.152, 0.168, 0.088);
        float humusPocketMask = (1.0 - smoothstep(0.14, 0.28, turfDetail)) * detailResolve * mix(0.28, 0.62, u_aridBiomeFactor);
        turfBase = mix(turfBase, humusPocketTone, humusPocketMask);

        vec3 litterChroma = clamp(blendedGrass / max(turfDetail, 0.06), vec3(0.72), vec3(1.34));
        float chromaStrength = mix(0.34, 0.56, detailResolve) * (1.0 - u_aridBiomeFactor * 0.65);
        grassAlbedo = turfBase * mix(vec3(1.0), litterChroma, chromaStrength) * (1.0 + detailContrast * mix(1.0, 1.85, u_aridBiomeFactor));

        if (!hasAlpine || u_alpineBiomeFactor < 0.99) {
            vec3 litterTint = mix(vec3(1.0), vec3(1.06, 1.02, 0.92), litterClasses.x);
            litterTint *= mix(vec3(1.0), mix(vec3(0.93, 1.04, 0.93), vec3(1.04, 0.96, 0.86), u_aridBiomeFactor), litterClasses.y);
            grassAlbedo *= mix(vec3(1.0), litterTint, detailResolve * 0.32 * (1.0 - u_alpineBiomeFactor));
        }

        float habitatVal = MeadowHabitat(fragWorldPos.xz);
        vec3 targetCanopyColor = MeadowCanopyColor(habitatVal);
        if (hasArid) {
            vec3 aridCanopy = mix(u_aridHardpanColor * 1.12, u_aridGrusColor * 1.06, habitatVal);
            targetCanopyColor = mix(targetCanopyColor, aridCanopy, u_aridBiomeFactor);
        }
        if (hasAlpine) {
            vec3 alpineCanopy = mix(u_alpineSnowColor * vec3(0.88, 0.93, 0.99), u_alpineSnowColor * 1.02, habitatVal);
            targetCanopyColor = mix(targetCanopyColor, alpineCanopy, u_alpineBiomeFactor);
        }

        vec3 nearCanopySubstrate = mix(vec3(0.086, 0.148, 0.050), targetCanopyColor * 0.50, 0.54);
        if (hasArid) {
            vec3 aridSubstrate = mix(u_aridHardpanColor, u_aridGrusColor, 0.45 + 0.25 * detailContrast);
            nearCanopySubstrate = mix(nearCanopySubstrate, aridSubstrate, u_aridBiomeFactor);
        }
        if (hasAlpine) {
            nearCanopySubstrate = mix(nearCanopySubstrate, u_alpineSnowColor * (0.92 + 0.12 * detailContrast), u_alpineBiomeFactor);
        }
        grassAlbedo = mix(grassAlbedo,
                          nearCanopySubstrate * (1.0 + detailContrast * (0.58 + GS_NEAR_DETAIL_BOOST * detailResolve)),
                          0.56 - GS_NEAR_DETAIL_BOOST * 0.42 * detailResolve);

        if (u_ecologyEnabled != 0 && u_alpineBiomeFactor < 0.99) {
            grassAlbedo *= mix(vec3(1.0), mix(vec3(0.90, 0.99, 0.92), vec3(1.04, 0.98, 0.90), u_aridBiomeFactor), ecology.b * (1.0 - u_alpineBiomeFactor));
        }

        if (camDistSqXZ > 324.0) {
            float camDist = camDistSqXZ * inversesqrt(camDistSqXZ);
            float distantCanopyBlend = smoothstep(18.0, 54.0, camDist) * wGrass;
            if (u_ecologyEnabled != 0)
                distantCanopyBlend *= mix(0.76, 1.0, smoothstep(0.04, 0.48, ecology.r)) * (1.0 - wCliff);
            if (distantCanopyBlend > 0.002) {
                vec3 canopyColor = targetCanopyColor * GS_DISTANT_CANOPY_GAIN;

                vec2 pMacro = fragWorldPos.xz * 0.048;
                vec2 pWarp = vec2(sin(pMacro.y * 1.6 + pMacro.x * 0.5), cos(pMacro.x * 1.4 - pMacro.y * 0.8)) * 0.42;
                vec2 pRot = mat2(0.80, -0.60, 0.60, 0.80) * (pMacro + pWarp) * 1.65;
                float macroA = sin((pMacro.x + pWarp.x) * 1.9 + (pMacro.y + pWarp.y) * 1.2) * 0.5 + 0.5;
                float macroB = cos(pRot.x * 1.7 - pRot.y * 1.3) * 0.5 + 0.5;
                float hillCrestNoise = macroA * 0.60 + macroB * 0.40;

                vec2 tp1 = mat2(0.866, -0.5, 0.5, 0.866) * (fragWorldPos.xz * 1.35);
                vec2 tp2 = mat2(0.60, 0.80, -0.80, 0.60) * (fragWorldPos.xz * 3.10);
                float n1 = GroundValueNoise(tp1) * 2.0 - 1.0;
                float n2 = GroundValueNoise(tp2) * 2.0 - 1.0;
                float velvetGrain = n1 * 0.65 + n2 * 0.35;
                float tuftGrain = clamp(mix(hillCrestNoise, 0.5 + (turfDetail - 0.22) * 0.65, 0.45), 0.0, 1.0);
                float tuftScale = distantCanopyBlend * (1.0 - u_aridBiomeFactor);
                distantTuftRelief = velvetGrain * 0.14 * tuftScale;
                distantTuftNormal = vec2(n1, n2) * (0.12 * tuftScale);

                canopyColor *= mix(0.90, 1.06, tuftGrain);

                float hillCrestMask = smoothstep(0.20, 0.72, hillCrestNoise);
                vec3 coolCrestMul = hasAlpine ? mix(vec3(0.94, 1.01, 0.96), vec3(0.94, 0.97, 1.02), u_alpineBiomeFactor) : vec3(0.94, 1.01, 0.96);
                vec3 warmCrestMul = hasAlpine ? mix(vec3(1.06, 1.03, 0.90), vec3(1.02, 1.00, 0.97), u_alpineBiomeFactor) : vec3(1.06, 1.03, 0.90);
                canopyColor = mix(canopyColor * coolCrestMul, canopyColor * warmCrestMul, hillCrestMask * 0.35);

                float warmShift = clamp(v_macroPatchAndField.x * 0.5 + 0.5, 0.0, 1.0);
                vec3 macroCoolMul = hasAlpine ? mix(vec3(0.96, 1.02, 0.94), vec3(0.95, 0.97, 1.02), u_alpineBiomeFactor) : vec3(0.96, 1.02, 0.94);
                vec3 macroWarmMul = hasAlpine ? mix(vec3(1.04, 1.03, 0.92), vec3(1.02, 1.00, 0.98), u_alpineBiomeFactor) : vec3(1.04, 1.03, 0.92);
                canopyColor *= mix(macroCoolMul, macroWarmMul, warmShift * 0.40);

                grassAlbedo = mix(grassAlbedo, canopyColor, distantCanopyBlend * 0.92);
            }
        }

        if (u_ecologyEnabled == 2) {
            float eligible = 1.0 - max(nonLushBiome, u_alpineBiomeFactor);
            grassAlbedo = MeadowGround(grassAlbedo, targetCanopyColor, meadowRoots,
                                       ecology.r * meadowRoots, eligible, length(viewVec));
        }
        float grassAlbedoLuma = dot(grassAlbedo, vec3(0.2126, 0.7152, 0.0722));
        grassAlbedo = mix(vec3(grassAlbedoLuma), grassAlbedo, GS_GRASS_CHROMA);
    }

    // ---- 9. Cliff Strata, Woodland Loam & River Shingle ----
    float pebbleRelief = 0.0;
    vec2 proceduralPebbleNormal = vec2(0.0);
    float isRiparian = clamp(shoreFactor * 1.25 + streamWet * 1.50 + lakeDepthFactor * 2.0, 0.0, 1.0);
    vec3 blendedAlbedo = grassAlbedo * wGrass;
    vec3 cliffTriNormal = geomNormal;
    float cliffOcclusion = 1.0;
    float cliffRoughnessMod = 0.0;
    float exposure = max(u_volcanicBiomeFactor, u_metallicBiomeFactor) * wDrySoil
                   * (1.0 - wCliff) * smoothstep(0.32, 0.80, bed.x + 0.34 * (substrateRelief.r - 0.5));

    if (hasSoil) {
        float porousDarkening = smoothstep(0.0, 0.45, wWetSoil) * (1.0 - wWetSoil * 0.35);
        vec3 soilDetailTex = dirtDetail;
        float soilLuma = dot(soilDetailTex, vec3(0.299, 0.587, 0.114));
        pebbleRelief = smoothstep(0.26, 0.72, soilLuma);
        vec3 loamDark  = hasArid ? mix(vec3(0.10, 0.08, 0.05), u_aridHardpanColor * 0.74, u_aridBiomeFactor) : vec3(0.10, 0.08, 0.05);
        vec3 loamLight = hasArid ? mix(vec3(0.18, 0.14, 0.09), u_aridGrusColor * 1.12, u_aridBiomeFactor) : vec3(0.18, 0.14, 0.09);
        vec3 warmLoamColor = mix(loamDark, loamLight, pebbleRelief) * (0.86 + 0.28 * soilDetailTex) * (1.0 - porousDarkening * 0.32);

        if (hasArid) {
            vec2 dP = fragWorldPos.xz * 0.042;
            vec2 dWarp = vec2(sin(dP.y * 1.4 + dP.x * 0.6), cos(dP.x * 1.3 - dP.y * 0.7)) * 0.45;
            float dMacro = sin((dP.x + dWarp.x) * 1.5 + (dP.y + dWarp.y) * 1.0) * 0.5 + 0.5;
            vec3 paleQuartz = u_aridGrusColor * vec3(1.16, 1.12, 1.02);
            vec3 warmBuff   = u_aridGrusColor * vec3(1.06, 0.96, 0.82);
            vec3 desertSand = mix(warmBuff, paleQuartz, dMacro);
            warmLoamColor = mix(warmLoamColor, desertSand * (0.93 + 0.14 * soilDetailTex), u_aridBiomeFactor * 0.88);
        }
        if (hasVolcanic) {
            float scoriaSlope = max(smoothstep(0.16, 0.44, slope), 0.56 * smoothstep(0.46, 0.86, bed.x));
            vec3 basaltAsh = u_volcanicAshColor * (0.72 + 1.45 * soilDetailTex);
            vec3 redScoria = u_volcanicScoriaColor * (0.76 + 1.15 * soilDetailTex);
            warmLoamColor = mix(warmLoamColor, mix(basaltAsh, redScoria, scoriaSlope * 0.65), u_volcanicBiomeFactor * 0.96);
        }
        if (hasAlpine) {
            float frostSlope = smoothstep(0.18, 0.48, slope);
            vec3 frostSlate = u_alpinePermafrostColor * (0.78 + 0.72 * soilDetailTex);
            vec3 rimeDust   = mix(frostSlate, u_alpineSnowColor * 0.88, (1.0 - frostSlope) * 0.42);
            warmLoamColor = mix(warmLoamColor, rimeDust, u_alpineBiomeFactor * 0.94);
        }
        if (hasMetallic) {
            float slateSlope = max(smoothstep(0.16, 0.45, slope), 0.48 * smoothstep(0.40, 0.85, bed.x));
            vec3 quartzBench = mix(vec3(0.46, 0.44, 0.40), vec3(0.62, 0.59, 0.53), pebbleRelief) * (0.82 + 0.36 * soilDetailTex);
            vec3 ironSlate = u_ironSlateColor * (0.85 + 0.65 * soilDetailTex);
            warmLoamColor = mix(warmLoamColor, mix(quartzBench, ironSlate, slateSlope * 0.72), u_metallicBiomeFactor * 0.92);
        }

        if (exposure > 0.001) {
            vec3 crust = TerrainSample(texGrass, tiles, tiledUV, uvDx, uvDy).rgb;
            warmLoamColor = TerrainCrust(warmLoamColor, crust, exposure * 0.68);
        }

        vec3 cliffAlbedo = warmLoamColor;
        if (wCliff > 0.04) {
            vec2 triUVx = fragWorldPos.zy * 0.35;
            vec2 triUVy = fragWorldPos.xz * 0.35;
            vec2 triUVz = fragWorldPos.xy * 0.35;
            vec2 triDxX = wpDx3.zy * 0.35, triDyX = wpDy3.zy * 0.35;
            vec2 triDxY = wpDx * 0.35,     triDyY = wpDy * 0.35;
            vec2 triDxZ = wpDx3.xy * 0.35, triDyZ = wpDy3.xy * 0.35;

            vec3 absWN = abs(geomWorldNormal);
            vec3 absWN2 = absWN * absWN;
            vec3 triWeights = absWN2 * absWN2;
            triWeights /= max(triWeights.x + triWeights.y + triWeights.z, 0.0001);

            vec3 rockTexX = vec3(0.0), rockTexY = vec3(0.0), rockTexZ = vec3(0.0);
            vec3 rockNormX = vec3(0.0, 0.0, 1.0);
            vec3 rockNormY = vec3(0.0, 0.0, 1.0);
            vec3 rockNormZ = vec3(0.0, 0.0, 1.0);

            float triThresh = highDetailGround ? 0.15 : 0.18;
            vec3 keptW = triWeights * step(vec3(triThresh), triWeights);
            triWeights = keptW / max(keptW.x + keptW.y + keptW.z, 0.0001);
            bool nearRockDetail = nearDualScale && (camDistSqXZ < 100.0);
            if (u_groundRockEnabled != 0) {
                if (triWeights.x > 0.0) {
                    rockTexX  = textureGrad(u_groundRock, triUVx, triDxX, triDyX).rgb;
                    rockNormX = textureGrad(u_groundRockNormal, triUVx, triDxX, triDyX).rgb * 2.0 - 1.0;
                    if (nearRockDetail && triWeights.x > 0.35) {
                        vec2 dUV = triUVx * 3.2;
                        rockTexX  = mix(rockTexX,  textureGrad(u_groundRock, dUV, triDxX * 3.2, triDyX * 3.2).rgb * 1.08, 0.35 * dualScaleFade);
                        rockNormX = mix(rockNormX, textureGrad(u_groundRockNormal, dUV, triDxX * 3.2, triDyX * 3.2).rgb * 2.0 - 1.0, 0.42 * dualScaleFade);
                    }
                }
                if (triWeights.y > 0.0) {
                    rockTexY  = textureGrad(u_groundRock, triUVy, triDxY, triDyY).rgb;
                    rockNormY = textureGrad(u_groundRockNormal, triUVy, triDxY, triDyY).rgb * 2.0 - 1.0;
                    if (nearRockDetail && triWeights.y > 0.35) {
                        vec2 dUV = triUVy * 3.2;
                        rockTexY  = mix(rockTexY,  textureGrad(u_groundRock, dUV, triDxY * 3.2, triDyY * 3.2).rgb * 1.08, 0.35 * dualScaleFade);
                        rockNormY = mix(rockNormY, textureGrad(u_groundRockNormal, dUV, triDxY * 3.2, triDyY * 3.2).rgb * 2.0 - 1.0, 0.42 * dualScaleFade);
                    }
                }
                if (triWeights.z > 0.0) {
                    rockTexZ  = textureGrad(u_groundRock, triUVz, triDxZ, triDyZ).rgb;
                    rockNormZ = textureGrad(u_groundRockNormal, triUVz, triDxZ, triDyZ).rgb * 2.0 - 1.0;
                    if (nearRockDetail && triWeights.z > 0.35) {
                        vec2 dUV = triUVz * 3.2;
                        rockTexZ  = mix(rockTexZ,  textureGrad(u_groundRock, dUV, triDxZ * 3.2, triDyZ * 3.2).rgb * 1.08, 0.35 * dualScaleFade);
                        rockNormZ = mix(rockNormZ, textureGrad(u_groundRockNormal, dUV, triDxZ * 3.2, triDyZ * 3.2).rgb * 2.0 - 1.0, 0.42 * dualScaleFade);
                    }
                }
            } else {
                if (triWeights.x > 0.0) {
                    rockTexX = textureGrad(texPath, triUVx, triDxX, triDyX).rgb;
                    if (nearRockDetail && triWeights.x > 0.35) rockTexX = mix(rockTexX, textureGrad(texPath, triUVx * 2.8, triDxX * 2.8, triDyX * 2.8).rgb, 0.32 * dualScaleFade);
                }
                if (triWeights.y > 0.0) {
                    rockTexY = textureGrad(texPath, triUVy, triDxY, triDyY).rgb;
                    if (nearRockDetail && triWeights.y > 0.35) rockTexY = mix(rockTexY, textureGrad(texPath, triUVy * 2.8, triDxY * 2.8, triDyY * 2.8).rgb, 0.32 * dualScaleFade);
                }
                if (triWeights.z > 0.0) {
                    rockTexZ = textureGrad(texPath, triUVz, triDxZ, triDyZ).rgb;
                    if (nearRockDetail && triWeights.z > 0.35) rockTexZ = mix(rockTexZ, textureGrad(texPath, triUVz * 2.8, triDxZ * 2.8, triDyZ * 2.8).rgb, 0.32 * dualScaleFade);
                }
            }
            vec3 triRock = rockTexX * triWeights.x + rockTexY * triWeights.y + rockTexZ * triWeights.z;

            // Mountain slate-granite strata synchronized with cliff_rock.fs
            const vec2 strikeDir = vec2(0.8480481, 0.5299193); // cos(32 deg), sin(32 deg)
            float strikeCoord = dot(fragWorldPos.xz, strikeDir);
            float strataCoord = fragWorldPos.y * 0.42 + strikeCoord * 0.16;
            float strataWarp = sin(fragWorldPos.x * 0.14 - fragWorldPos.z * 0.18) * 1.25;
            float strataMacro = sin(strataCoord * 2.40 + strataWarp) * 0.5 + 0.5;
            float strataFine  = sin(strataCoord * 6.80 + strataWarp * 1.8) * 0.5 + 0.5;
            float combinedStrata = strataMacro * 0.65 + strataFine * 0.35;

            float aridOrVolc = max(u_aridBiomeFactor, u_volcanicBiomeFactor);
            float fissure = smoothstep(0.0, mix(0.28, 0.65, aridOrVolc), abs(sin(strikeCoord * 1.45 + strataWarp * 0.90)));
            vec3 slateBedrock = vec3(0.45, 0.46, 0.50);
            vec3 feldsparVein = vec3(0.64, 0.59, 0.52);
            if (hasArid) {
                slateBedrock = mix(slateBedrock, vec3(0.56, 0.47, 0.38), u_aridBiomeFactor);
                feldsparVein = mix(feldsparVein, vec3(0.76, 0.64, 0.50), u_aridBiomeFactor);
            }
            if (hasVolcanic) {
                slateBedrock = mix(slateBedrock, vec3(0.16, 0.15, 0.17), u_volcanicBiomeFactor);
                feldsparVein = mix(feldsparVein, vec3(0.32, 0.15, 0.11), u_volcanicBiomeFactor);
            }
            vec3 stoneTint = mix(slateBedrock, feldsparVein, combinedStrata * mix(0.42, 0.72, aridOrVolc)) * mix(1.32, 1.45, u_volcanicBiomeFactor);
            vec3 rockBase = triRock * stoneTint * mix(mix(0.76, 0.92, u_aridBiomeFactor), 1.04, fissure);

            float ledgeFacing = smoothstep(0.76, 0.94, geomWorldNormal.y);
            vec3 ledgeMoss = mix(vec3(0.09, 0.14, 0.05), vec3(0.12, 0.18, 0.07), triRock.g);
            if (hasArid) {
                ledgeMoss = mix(ledgeMoss, mix(rockBase * 1.05, u_aridGrusColor * (0.88 + 0.24 * triRock.g), 0.45), u_aridBiomeFactor);
            }
            if (hasVolcanic) {
                vec3 volcanicLedgeAsh = mix(u_volcanicAshColor * (0.90 + 0.30 * triRock.g), u_volcanicSulfurColor * 0.72, smoothstep(0.60, 0.90, combinedStrata) * 0.35);
                ledgeMoss = mix(ledgeMoss, volcanicLedgeAsh, u_volcanicBiomeFactor);
            }
            if (hasAlpine) {
                ledgeMoss = mix(ledgeMoss, u_alpineSnowColor * (0.90 + 0.14 * triRock.g), u_alpineBiomeFactor);
            }
            cliffAlbedo = mix(rockBase, ledgeMoss, ledgeFacing * mix(0.36, 0.68, max(aridOrVolc, u_alpineBiomeFactor)));

            float normCrevice = clamp(rockNormX.z * triWeights.x + rockNormY.z * triWeights.y + rockNormZ.z * triWeights.z, 0.32, 1.0);
            rockNormX.xy *= 2.6;
            rockNormY.xy *= 2.6;
            rockNormZ.xy *= 2.6;

            // Strict +/-1 sign (avoids GLSL sign(0.0) == 0.0 collapsing axis-aligned normals)
            vec3 sgnN = mix(vec3(-1.0), vec3(1.0), step(vec3(0.0), geomWorldNormal));
            vec3 worldNx = vec3(rockNormX.z * sgnN.x, rockNormX.y, rockNormX.x * sgnN.x);
            vec3 worldNy = vec3(rockNormY.x, rockNormY.z * sgnN.y, rockNormY.y);
            vec3 worldNz = vec3(rockNormZ.x * sgnN.z, rockNormZ.y, rockNormZ.z * sgnN.z);
            vec3 rawCliffN = worldNx * triWeights.x + worldNy * triWeights.y + worldNz * triWeights.z;

            // GPU Gems 3 Ch. 1 Pre-Warped Stepped Horizontal Fracture Ledges & Exfoliation Shelves
            float shelfPhase = fragWorldPos.y * 2.80 + strikeCoord * 0.25 + strataWarp * 0.65;
            float shelfNormMod = (sin(shelfPhase) * 0.28 + sin(shelfPhase * 2.4) * 0.12 * u_strataStrength) * (1.0 + u_strataStrength * 1.15);
            if (hasMetallic) {
                float shelfFootprint = abs(wpDx3.y * 2.80 + dot(wpDx, strikeDir) * 0.25)
                                     + abs(wpDy3.y * 2.80 + dot(wpDy, strikeDir) * 0.25);
                shelfNormMod *= mix(1.0, 0.38 * (1.0 - smoothstep(0.22, 0.85, shelfFootprint)), u_metallicBiomeFactor);
            }
            rawCliffN.y += shelfNormMod * (1.0 - absWN.y);
            cliffTriNormal = rawCliffN * inversesqrt(max(dot(rawCliffN, rawCliffN), 1e-8));

            cliffOcclusion = mix(0.58, 1.0, normCrevice * mix(0.78, 1.0, fissure));
            cliffRoughnessMod = (1.0 - normCrevice) * 0.14;
        }

        float cliffMix = smoothstep(0.02, mix(0.14, 0.55, u_aridBiomeFactor), wCliff);
        vec3 drySoilColor = mix(warmLoamColor, cliffAlbedo, cliffMix);

        // ---- AAA Alluvial Riverbed Sand & Natural Fine River Gravel ----
        vec3 wetSoilColor = vec3(0.0);
        if (isRiparian > 0.01 && u_volcanicBiomeFactor > 0.5) {
            vec3 slagDark = u_volcanicAshColor * (0.62 + 1.10 * soilDetailTex);
            vec3 slagWarm = u_volcanicScoriaColor * (0.78 + 0.95 * soilDetailTex);
            wetSoilColor = mix(slagDark, slagWarm, clamp(shoreFactor * 0.8 + pebbleRelief * 0.3, 0.0, 1.0));
        } else if (isRiparian > 0.01 && u_alpineBiomeFactor > 0.5) {
            vec3 slateBed = u_alpinePermafrostColor * (0.64 + 0.72 * soilDetailTex);
            vec3 iceRime  = mix(u_alpineGlacialIceColor * 0.85, u_alpineSnowColor * 0.92, clamp(pebbleRelief * 0.65, 0.0, 1.0));
            float posShore = max(variableShore, 0.0);
            float rimeBand = smoothstep(0.02, 0.38, posShore) * (1.0 - smoothstep(0.35, 0.75, posShore));
            wetSoilColor = mix(slateBed, iceRime, clamp(rimeBand * 0.90 + (1.0 - lakeDepthFactor) * 0.25, 0.0, 1.0));
        } else if (isRiparian > 0.01) {
            float warpSand = sin(fragWorldPos.x * 0.75 + fragWorldPos.z * 0.55) * 2.2
                           + cos(fragWorldPos.z * 1.15 - fragWorldPos.x * 0.85) * 1.4;
            float sandPhase1 = (fragWorldPos.z + fragWorldPos.x * 0.65) * 2.1 + warpSand;
            float sandPhase2 = (fragWorldPos.x - fragWorldPos.z * 0.55) * 3.2 - warpSand * 0.8;
            float sandRipple = (sin(sandPhase1) * 0.60 + sin(sandPhase2) * 0.40) * 0.5 + 0.5;

            vec3 drySand       = mix(vec3(0.42, 0.40, 0.34), vec3(0.50, 0.47, 0.40), sandRipple * 0.09);
            vec3 wetSand       = mix(vec3(0.35, 0.33, 0.28), vec3(0.42, 0.39, 0.34), sandRipple * 0.09);
            vec3 submergedSand = mix(vec3(0.36, 0.42, 0.38), vec3(0.44, 0.50, 0.44), sandRipple * 0.09);

            float wetLevel = clamp(shoreFactor * 0.85 + streamWet * 0.50, 0.0, 1.0);
            vec3 sandBase = mix(drySand, wetSand, wetLevel);
            sandBase = mix(sandBase, submergedSand, clamp(lakeDepthFactor * 1.35, 0.0, 1.0));

            vec3 microSediment = (camDistSqXZ < 400.0)
                ? textureGrad(texPath, fragWorldPos.xz * 1.85, wpDx * 1.85, wpDy * 1.85).rgb
                : colorDirt.rgb;
            float bankCutSlope = clamp((1.0 - geomWorldNormal.y) * 2.8, 0.0, 1.0);
            if (highDetailGround && bankCutSlope > 0.15 && camDistSqXZ < 225.0) {
                bool xMajor = abs(geomWorldNormal.x) > abs(geomWorldNormal.z);
                vec2 sideUV = (xMajor ? fragWorldPos.zy : fragWorldPos.xy) * 1.85;
                vec2 sideDx = (xMajor ? wpDx3.zy : wpDx3.xy) * 1.85;
                vec2 sideDy = (xMajor ? wpDy3.zy : wpDy3.xy) * 1.85;
                vec3 sideSediment = textureGrad(texPath, sideUV, sideDx, sideDy).rgb;
                microSediment = mix(microSediment, sideSediment, bankCutSlope * 0.65);
            }
            vec3 dirtMod = 0.88 + 0.28 * colorDirt.rgb;
            sandBase *= (0.84 + 0.36 * microSediment.r) * dirtMod;

            float beachDryMix = clamp(shoreFactor * 0.35, 0.0, 1.0) * (1.0 - smoothstep(0.04, 0.35, wCliff));
            drySoilColor = mix(drySoilColor, drySand * dirtMod, beachDryMix);

            vec2 gravelUV = tiledUV * 1.65;
            vec2 gravelDx = uvDx * 1.65;
            vec2 gravelDy = uvDy * 1.65;
            vec3 fineGravelTex = (camDistSqXZ < 400.0)
                ? textureGrad(texPath, gravelUV, gravelDx, gravelDy).rgb
                : colorDirt.rgb;

            float barNoise = sin(fragWorldPos.x * 0.65 + fragWorldPos.z * 0.50)
                           * cos(fragWorldPos.z * 0.85 - fragWorldPos.x * 0.40);
            float shingleBar = 0.35 + 0.65 * smoothstep(-0.20, 0.25, barNoise);

            float pebbleLuma = dot(fineGravelTex, vec3(0.299, 0.587, 0.114));
            float gravelHighlight = smoothstep(0.38, 0.70, pebbleLuma);
            float pebbleCrevice = 1.0 - smoothstep(0.24, 0.48, pebbleLuma);

            vec3 pebbleMineral = mix(vec3(0.44, 0.42, 0.37), vec3(0.62, 0.58, 0.50), gravelHighlight);
            pebbleMineral = mix(pebbleMineral, vec3(0.40, 0.45, 0.36), fineGravelTex.g);

            float gravelAO = 1.0 - pebbleCrevice * 0.22 * shingleBar;
            vec3 riverbedBed = mix(sandBase, pebbleMineral, gravelHighlight * 0.38 * shingleBar) * gravelAO;

            if (highDetailGround && camDistSqXZ < 144.0 && detailResolve > 0.0) {
                float cosP1 = cos(sandPhase1);
                float cosP2 = cos(sandPhase2);
                vec2 rippleNorm = clamp(vec2(cosP1 + cosP2 * 0.6, cosP1 - cosP2 * 0.5) * 0.048, vec2(-0.22), vec2(0.22));
                vec2 gNorm = textureGrad(texSoilMaterial, gravelUV, gravelDx, gravelDy).rg * 2.0 - 1.0;
                proceduralPebbleNormal = (gNorm * (0.44 * shingleBar + 0.20) + rippleNorm * (1.0 - shingleBar * 0.45)) * detailResolve;
            }

            vec3 exposedSandBar = mix(sandBase, pebbleMineral, gravelHighlight * 0.68 * shingleBar) * gravelAO;
            vec3 bankMossTone = mix(vec3(0.15, 0.25, 0.09), vec3(0.23, 0.35, 0.13), dirtDetail.r);
            vec3 bankLoamTone = mix(vec3(0.24, 0.20, 0.15), vec3(0.33, 0.28, 0.21), dirtDetail.g);
            if (hasArid) {
                bankMossTone = mix(bankMossTone, vec3(0.24, 0.34, 0.14), u_aridBiomeFactor);
                bankLoamTone = mix(bankLoamTone, u_aridGrusColor * 0.96, u_aridBiomeFactor);
            }
            vec3 upperBankFringe = mix(bankLoamTone, bankMossTone, 0.52 + 0.35 * microSediment.g) * (0.90 + 0.25 * colorDirt.rgb);

            float bankDist = max(variableShore, 0.0);
            vec3 exposedBankSoil = mix(riverbedBed, exposedSandBar, smoothstep(0.01, 0.22, bankDist));
            exposedBankSoil = mix(exposedBankSoil, upperBankFringe, smoothstep(0.12, 0.44, bankDist));

            wetSoilColor = mix(exposedBankSoil, riverbedBed, clamp(lakeDepthFactor * 2.5, 0.0, 1.0));
        } else {
            wetSoilColor = vec3(0.32, 0.30, 0.24) * (0.85 + 0.35 * dirtDetail.g);
        }

        vec3 trailCore = mix(vec3(0.27, 0.20, 0.13), vec3(0.49, 0.38, 0.26), pebbleRelief) * (0.86 + 0.28 * colorDirt.rgb);
        vec3 pathMarginColor = mix(warmLoamColor, trailCore, wPath);

        blendedAlbedo += drySoilColor * wDrySoil
                       + wetSoilColor * wWetSoil
                       + pathMarginColor * wPath;
    }

    float rootedSoil = meadowRoots * (1.0 - wPath) * (1.0 - smoothstep(0.30, 0.85, wCliff));

    // Physically based capillary darkening on narrow contact band
    float wetCapillaryDarken = (1.0 - smoothstep(0.00, 0.06, abs(variableShore))) * 0.08 * (1.0 - wGrass * 0.85);
    blendedAlbedo *= (1.0 - wetCapillaryDarken);

    if (lakeDepthFactor > 0.0) {
        float depthT = smoothstep(0.10, 1.00, lakeDepthFactor);
        vec3 bedWaterTint = mix(vec3(0.20, 0.54, 0.48), vec3(0.06, 0.28, 0.34), depthT);
        blendedAlbedo = mix(blendedAlbedo, bedWaterTint * 0.86, depthT * 0.34);
    }

    float rockContactAO = 1.0;
    float debrisMaxDistSq = mix(1024.0, 3600.0, anySpecialBiome);
    float volcanicEmberGlow = 0.0;
    float metallicVeinMask = 0.0;
    vec3 metallicVeinF0 = vec3(0.04);
    if (highDetailGround && u_groundDebrisEnabled != 0 && camDistSqXZ < debrisMaxDistSq) {
        float debrisDistFade = 1.0 - smoothstep(debrisMaxDistSq * 0.56, debrisMaxDistSq, camDistSqXZ);
        vec4 debris = textureLod(u_groundDebris, fragTexCoord, 0.0);
        float fineGrain = soilPossible ? dirtDetail.r : fineGrassLuma;
        float grassDebrisAtten = 1.0 - wGrass * 0.72;

        if (debris.b > 0.02) {
            float rawRockAO = 1.0 - smoothstep(0.18, 0.90, debris.b) * mix(0.68, 0.36, max(u_aridBiomeFactor, u_alpineBiomeFactor)) * debrisDistFade;
            rockContactAO = mix(rawRockAO, 1.0, clamp(lakeDepthFactor * 2.0, 0.0, 1.0));
        }

        float dryWoodlandMask = (1.0 - clamp(shoreFactor + streamWet, 0.0, 1.0)) * debrisDistFade * grassDebrisAtten;
        if (hasMetallic) {
            float facets = smoothstep(0.19, 0.73, mix(bed.x, bed.y, 0.74 * grainFade));
            float veinGate = u_metallicBiomeFactor * debrisDistFade * (1.0 - wGrass * 0.78) * facets;
            float goldSeam = smoothstep(0.42, 0.88, debris.r) * veinGate;
            float silverSeam = smoothstep(0.42, 0.88, debris.a) * veinGate;
            if (goldSeam > 0.01) {
                blendedAlbedo = mix(blendedAlbedo, u_goldVeinColor * 0.92, goldSeam * 0.82);
                metallicVeinMask = max(metallicVeinMask, goldSeam);
                metallicVeinF0 = mix(metallicVeinF0, u_goldVeinColor, goldSeam);
            }
            if (silverSeam > 0.01) {
                blendedAlbedo = mix(blendedAlbedo, u_silverVeinColor * 0.90, silverSeam * 0.78);
                metallicVeinMask = max(metallicVeinMask, silverSeam);
                metallicVeinF0 = mix(metallicVeinF0, u_silverVeinColor, silverSeam * 0.85);
            }
        } else if (hasVolcanic && debris.r > 0.06 && slope < 0.32) {
            float pulse = 0.80 + 0.20 * sin(u_time * 1.9 + fragWorldPos.x * 0.45 + fragWorldPos.z * 0.38);
            float flatShelfGate = 1.0 - smoothstep(0.14, 0.32, slope);
            volcanicEmberGlow = smoothstep(0.62, 0.94, debris.r) * flatShelfGate * u_volcanicBiomeFactor * u_magmaGlowStrength * pulse * debrisDistFade;
        } else if (!hasVolcanic && debris.r > 0.04 && dryWoodlandMask > 0.05) {
            vec3 debrisRCol = mix(vec3(0.25, 0.18, 0.09), vec3(0.42, 0.29, 0.14), fineGrain);
            if (hasArid) {
                vec3 redLateriteCol = mix(vec3(0.56, 0.34, 0.20), vec3(0.68, 0.42, 0.26), fineGrain);
                debrisRCol = mix(debrisRCol, redLateriteCol, u_aridBiomeFactor);
            }
            if (hasAlpine) {
                debrisRCol = mix(debrisRCol, u_alpineSnowColor * (0.94 + 0.12 * fineGrain), u_alpineBiomeFactor);
            }
            float leafMask = smoothstep(0.10, 0.58, debris.r) * (0.40 + 0.60 * fineGrain) * dryWoodlandMask;
            blendedAlbedo = mix(blendedAlbedo, debrisRCol, leafMask * mix(0.36, 0.34, u_aridBiomeFactor));
        }

        float gravelSlopeMin = mix(0.42, 0.24, 1.0 - smoothstep(-1.10, 0.15, fragWorldPos.y));
        float slopeGate = mix(smoothstep(gravelSlopeMin, gravelSlopeMin + 0.16, slope), 1.0, anySpecialBiome);
        if (debris.g > 0.04 && slopeGate > 0.01) {
            vec3 gravelColor = mix(vec3(0.30, 0.28, 0.24), vec3(0.40, 0.38, 0.32), fineGrain);
            if (hasArid)     gravelColor = mix(gravelColor, u_aridGrusColor * (0.88 + 0.22 * fineGrain), u_aridBiomeFactor);
            if (hasVolcanic) gravelColor = mix(gravelColor, u_volcanicAshColor * (1.25 + 0.25 * fineGrain), u_volcanicBiomeFactor);
            if (hasAlpine)   gravelColor = mix(gravelColor, u_alpinePermafrostColor * (1.08 + 0.24 * fineGrain), u_alpineBiomeFactor);
            if (hasMetallic) gravelColor = mix(gravelColor, mix(u_ironSlateColor * 1.45, vec3(0.68, 0.64, 0.56), fineGrain), u_metallicBiomeFactor);
            float gravelMask = smoothstep(0.16, 0.68, debris.g) * slopeGate * grassDebrisAtten * debrisDistFade;
            blendedAlbedo = mix(blendedAlbedo, gravelColor, gravelMask * mix(0.40, 0.38, anySpecialBiome));
        }

        if (!hasMetallic && debris.a > 0.04) {
            vec3 mossColor = mix(vec3(0.18, 0.30, 0.10), vec3(0.28, 0.42, 0.14), fineGrain);
            if (hasArid)     mossColor = mix(mossColor, u_aridHardpanColor * (1.16 + 0.20 * fineGrain), u_aridBiomeFactor);
            if (hasVolcanic) mossColor = mix(mossColor, u_volcanicSulfurColor * (0.90 + 0.25 * fineGrain), u_volcanicBiomeFactor);
            if (hasAlpine)   mossColor = mix(mossColor, u_alpineGlacialIceColor * (0.92 + 0.20 * fineGrain), u_alpineBiomeFactor);
            float mossMask = smoothstep(0.12, 0.60, debris.a) * debrisDistFade * grassDebrisAtten;
            blendedAlbedo = mix(blendedAlbedo, mossColor, mossMask * mix(0.28, 0.42, u_volcanicBiomeFactor));
        }
    }

    float heightInfluence = clamp((fragWorldPos.y - 1.2) * 0.08, -0.20, 0.30);
    float crestWarmth = clamp(v_macroPatchAndField.y + heightInfluence, 0.0, 1.0);
    vec3 crestCoolTone = hasAlpine ? mix(GS_CREST_COOL, vec3(0.93, 0.96, 1.03), u_alpineBiomeFactor) : GS_CREST_COOL;
    vec3 crestWarmTone = hasAlpine ? mix(GS_CREST_WARM, vec3(1.02, 1.00, 0.97), u_alpineBiomeFactor) : GS_CREST_WARM;
    blendedAlbedo *= mix(crestCoolTone, crestWarmTone, crestWarmth);

    if (hasAlpine && wCliff > 0.05) {
        float ledgeSnow = smoothstep(0.46, 0.80, geomWorldNormal.y) * smoothstep(0.10, 0.55, wCliff);
        float rimeNoise = sin(fragWorldPos.x * 1.4 + fragWorldPos.z * 1.1 + sin(fragWorldPos.y * 1.8) * 0.9) * 0.5 + 0.5;
        float windRime = smoothstep(0.35, 0.85, rimeNoise) * (1.0 - geomWorldNormal.y) * 0.34;
        vec3 frostCol = mix(vec3(0.72, 0.78, 0.88), u_alpineSnowColor * 1.02, ledgeSnow);
        blendedAlbedo = mix(blendedAlbedo, frostCol, clamp((ledgeSnow * 0.72 + windRime) * u_alpineBiomeFactor, 0.0, 0.82));
    }

    if (u_volcanicBiomeFactor < 0.5 && camDistSqXZ > 1600.0 && fragWorldPos.y > 5.5) {
        float ridgeOutcrop = smoothstep(5.5, 11.5, fragWorldPos.y) * smoothstep(0.22, 0.52, slope);
        blendedAlbedo = mix(blendedAlbedo, vec3(0.35, 0.34, 0.30), ridgeOutcrop * 0.55);
    }

    // ---- 10. Tangent Frame, Analytic-AA Micro-Ripples & Specular AA ----
    vec4 soilMaterial = vec4(0.5, 0.5, 1.0, 0.8);
    if (highDetailGround && hasSoil && camDistSqXZ < 225.0) {
        float soilMatFade = 1.0 - smoothstep(100.0, 225.0, camDistSqXZ);
        vec4 sampledSoilMat = TerrainSample(texSoilMaterial, tiles, tiledUV * 0.85, dirtUvDx, dirtUvDy);
        if (exposure > 0.001) {
            vec4 crustMat = TerrainSample(texGrassMaterial, tiles, tiledUV, uvDx, uvDy);
            sampledSoilMat = mix(sampledSoilMat, crustMat, exposure * 0.68);
        }
        soilMaterial = mix(soilMaterial, sampledSoilMat, soilMatFade);
    }

    vec3 normal = geomNormal;
    if (camDistSqXZ < 3600.0 || soilWeight > 0.01 || wCliff > 0.01 || isRiparian > 0.01) {
        vec3 rawMicro = mix(grassMaterial.rgb, soilMaterial.rgb, soilWeight) * 2.0 - 1.0;
        vec3 microNormal = rawMicro * inversesqrt(max(dot(rawMicro, rawMicro), 1e-8));
        vec3 refAxis = (abs(geomNormal.z) < 0.999) ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
        // Increasing DEM UV follows +X and +Z on level ground.
        vec3 tRaw = cross(geomNormal, refAxis);
        vec3 tangent = tRaw * inversesqrt(max(dot(tRaw, tRaw), 1e-8));
        vec3 bitangent = cross(tangent, geomNormal);

        float puddleFlatten = 1.0 - smoothstep(0.60, 0.95, wWetSoil) * 0.45;
        float microStrength = mix(0.48, 0.82, max(soilWeight, wCliff)) * puddleFlatten * (0.45 + 0.55 * detailResolve);
        vec3 nRaw = geomNormal * (0.66 + 0.34 * microNormal.z)
                  + (tangent * microNormal.x + bitangent * microNormal.y) * microStrength;
        if (wGrass > 0.05) {
            nRaw += (tangent * distantTuftNormal.x + bitangent * distantTuftNormal.y) * wGrass;
        }
        if (isRiparian > 0.01) {
            float underwaterAtten = 1.0 - clamp(lakeDepthFactor * 1.4, 0.0, 0.75);
            nRaw += (tangent * proceduralPebbleNormal.x + bitangent * proceduralPebbleNormal.y) * (isRiparian * 0.58 * puddleFlatten * underwaterAtten);
        }
        if (wCliff > 0.01) {
            nRaw = mix(nRaw, cliffTriNormal, smoothstep(0.04, 0.40, wCliff));
        }
        // Asymmetrical aeolian sand ripples (analytic screen-space AA, zero divergent fwidth)
        if (hasArid && camDistSqXZ < 900.0) {
            const vec2 wDir  = vec2(0.873, 0.487);
            const vec2 wPerp = vec2(-0.487, 0.873);
            const vec2 wDir2 = vec2(0.715, 0.699);
            float along  = dot(fragWorldPos.xz, wDir);
            float across = dot(fragWorldPos.xz, wPerp);
            float along2 = dot(fragWorldPos.xz, wDir2);

            float warpA = sin(fragWorldPos.x * 0.21 + fragWorldPos.z * 0.17) * 1.15
                        + cos(fragWorldPos.z * 0.43 - fragWorldPos.x * 0.31) * 0.55;
            float warpB = sin(across * 0.72 + warpA * 0.65) * 0.38;
            float rPhase1 = along * 17.5 + (warpA + warpB) * 1.8;
            float rPhase2 = along2 * 23.0 - warpA * 1.4;

            float fwR = (abs(dot(wpDx, wDir)) + abs(dot(wpDy, wDir))) * 17.5;
            float rippleAA = 1.0 - smoothstep(1.6, 3.4, fwR);
            float rippleDist = 1.0 - smoothstep(400.0, 900.0, camDistSqXZ);

            float windPatch = sin(fragWorldPos.x * 0.16 - fragWorldPos.z * 0.13 + warpA * 0.4)
                            * cos(fragWorldPos.z * 0.21 + fragWorldPos.x * 0.11);
            float patchMask = 0.25 + 0.75 * smoothstep(-0.20, 0.45, windPatch);
            float crossBlend = smoothstep(-0.35, 0.35, sin(fragWorldPos.x * 0.19 + fragWorldPos.z * 0.23));

            float rippleGate = (1.0 - smoothstep(0.24, 0.50, slope)) * (1.0 - wCliff * 0.80) * (1.0 - wGrass * 0.75) * (1.0 - isRiparian)
                             * rippleAA * rippleDist * patchMask * u_aridBiomeFactor;

            float s1 = cos(rPhase1) * 0.72 + cos(2.0 * rPhase1 - 0.55) * 0.28;
            float s2 = cos(rPhase2) * 0.72 + cos(2.0 * rPhase2 - 0.55) * 0.28;
            float t1 = 0.5 - 0.5 * (sin(rPhase1) * 0.76 + sin(2.0 * rPhase1 - 0.55) * 0.24);
            float t2 = 0.5 - 0.5 * (sin(rPhase2) * 0.76 + sin(2.0 * rPhase2 - 0.55) * 0.24);

            float waveSlope = mix(s1, s2, crossBlend * 0.45);
            float waveTrough = mix(t1, t2, crossBlend * 0.45);
            vec2 gradDir = normalize(mix(wDir, wDir2, crossBlend * 0.45));

            nRaw += vec3(gradDir.x, 0.0, gradDir.y) * (waveSlope * 0.15 * rippleGate);
            blendedAlbedo *= (1.0 - waveTrough * 0.048 * rippleGate);

            if (camDistSqXZ < 144.0) {
                float sandFade = (1.0 - camDistSqXZ * (1.0 / 144.0)) * detailResolve * u_aridBiomeFactor;
                vec2 gCell = floor(fragWorldPos.xz * 48.0);
                vec2 gH = fract(gCell * vec2(0.1031, 0.1030));
                gH += dot(gH, gH.yx + 33.33);
                float g0 = fract((gH.x + gH.y) * gH.x) - 0.5;
                blendedAlbedo *= (1.0 + g0 * 0.032 * sandFade);
            }
        }
        // Wind-sculpted alpine sastrugi snow drifts (analytic screen-space AA, zero divergent fwidth)
        if (hasAlpine && camDistSqXZ < 2025.0) {
            const vec2 sDir  = vec2(-0.853, 0.521);
            const vec2 sPerp = vec2(-0.521, -0.853);
            float alongS  = dot(fragWorldPos.xz, sDir);
            float acrossS = dot(fragWorldPos.xz, sPerp);

            float sWarp = sin(fragWorldPos.x * 0.14 + fragWorldPos.z * 0.19) * 1.45
                        + cos(fragWorldPos.z * 0.31 - fragWorldPos.x * 0.23) * 0.65;
            float sPhase1 = alongS * 2.40 + acrossS * 0.45 + sWarp * 1.55;
            float sPhase2 = alongS * 6.80 - acrossS * 1.15 - sWarp * 1.10;

            float dAlongX = dot(wpDx, sDir), dAcrossX = dot(wpDx, sPerp);
            float dAlongY = dot(wpDy, sDir), dAcrossY = dot(wpDy, sPerp);
            float fwS1 = abs(dAlongX * 2.40 + dAcrossX * 0.45) + abs(dAlongY * 2.40 + dAcrossY * 0.45);
            float fwS2 = abs(dAlongX * 6.80 - dAcrossX * 1.15) + abs(dAlongY * 6.80 - dAcrossY * 1.15);
            float aaS1 = 1.0 - smoothstep(1.4, 3.0, fwS1);
            float aaS2 = 1.0 - smoothstep(1.4, 3.0, fwS2);
            float distS = 1.0 - smoothstep(900.0, 2025.0, camDistSqXZ);

            float sGate = wGrass * (1.0 - smoothstep(0.28, 0.56, slope)) * (1.0 - wCliff * 0.85)
                        * (1.0 - isRiparian * 0.65) * distS * u_alpineBiomeFactor;

            float slope1 = (cos(sPhase1) * 0.72 + cos(2.0 * sPhase1 - 0.60) * 0.28) * aaS1;
            float slope2 = (cos(sPhase2) * 0.68 + cos(2.0 * sPhase2 - 0.45) * 0.32) * aaS2;
            float trough = (0.5 - 0.5 * sin(sPhase1)) * aaS1;

            vec2 sGrad = sDir * (slope1 * 0.18 + slope2 * 0.085) + sPerp * (slope2 * 0.045);
            nRaw += vec3(sGrad.x, 0.0, sGrad.y) * sGate;
            blendedAlbedo *= mix(vec3(1.0), vec3(0.955, 0.972, 1.015), trough * 0.55 * sGate);
        }
        normal = nRaw * inversesqrt(max(dot(nRaw, nRaw), 1e-8));
    }

    if (highDetailGround) {
        // The same local height drives mineral colour, grain and lighting.
        // Evaluate derivatives outside texture/material branches.
        float surface = (1.0 - wCliff) * (1.0 - 0.60 * wWetSoil);
        float snow = wGrass * u_alpineBiomeFactor;
        float gravel = clamp(wDrySoil * (0.78 - u_aridBiomeFactor * 0.49)
                           + 0.58 * wPath + 0.36 * wWetSoil, 0.0, 1.0);
        float deposit = gravel * smoothstep(0.28, 0.75, bed.x + 0.18 * (bed.y - 0.5));
        float grit = 0.0;
        vec2 chips = vec2(0.0);
        if (grainFade > 0.001 && surface > 0.001) {
            if (wGrass > 0.001)
                grit += wGrass * TerrainGrain(texGrass, fragWorldPos.xz / 2.1, wpDx / 2.1, wpDy / 2.1, bed.x);
            if (soilWeight > 0.001)
                grit += soilWeight * TerrainGrain(texPath, fragWorldPos.xz / 2.1, wpDx / 2.1, wpDy / 2.1, bed.x);
            if (deposit > 0.001) chips = TerrainGravel(fragWorldPos.xz);
        }
        float height = mix(substrateRelief.g, substrateRelief.r, wGrass + exposure * 0.68) - 0.5;
        float aggregate = (bed.y - 0.5) * (0.12 + 0.16 * soilWeight) + grit * 1.10 + chips.x * deposit;
        float response = surface * mix(1.0, 0.34, snow);
        blendedAlbedo *= 1.0 + response * (aggregate * grainFade + height * 0.27
                       + (bed.x - 0.5) * (0.09 + 0.19 * soilWeight) * detailResolve);
        vec2 relief = vec2(height * 0.014, (bed.y - 0.5) * 0.011 + 0.012 * grit + chips.y * deposit);
        normal = TerrainRelief(fragWorldPos, normal, relief * response, grainFade, 0.42);
    }

    float roughness = mix(grassMaterial.a, soilMaterial.a, soilWeight);
    roughness = mix(roughness, 0.78, (wDrySoil + wPath) * 0.80);
    roughness = mix(roughness, clamp(0.72 + cliffRoughnessMod, 0.45, 0.92), wCliff * 0.85);
    float riparianRoughness = mix(0.78, 0.20, smoothstep(0.10, 0.85, max(shoreFactor, wWetSoil)));
    roughness = mix(roughness, riparianRoughness, max(isRiparian, wWetSoil) * 0.85);

    float wetMeniscus = (1.0 - smoothstep(-0.04, 0.25, smoothSignedShore)) * waterElevationMask * (1.0 - wCliff);
    blendedAlbedo *= mix(1.0, 0.66, wetMeniscus * 0.75);
    roughness = mix(roughness, 0.16, wetMeniscus * 0.85);
    if (metallicVeinMask > 0.01) {
        roughness = mix(roughness, 0.18, metallicVeinMask * 0.85);
    }
    // Distance-adaptive Specular AA: prevents subpixel rock/gravel fireflies without dulling close wet highlights
    float specAAVar = clamp(pixelMetersSq * 1.15, 0.0, 0.16) * (1.0 - wetMeniscus * 0.85);
    roughness = clamp(sqrt(roughness * roughness + specAAVar), 0.16, 0.98);

    float cliffCreviceAO = mix(1.0, cliffOcclusion, smoothstep(0.04, 0.35, wCliff));
    float cavityAO = mix(0.86 + 0.14 * fineGrassLuma + distantTuftRelief * 0.35,
                         0.74 + 0.26 * pebbleRelief, soilWeight) * reliefShadow * cliffCreviceAO;
    cavityAO = clamp(cavityAO * rockContactAO, 0.45, 1.08);

    // ---- 11. Physically Based Lighting & Soft Grass/Soil Shadows ----
    float rawNdotL = dot(normal, light);
    float soilWrapNdotL = max((rawNdotL + 0.34) * (1.0 / 1.34), 0.0);
    float grassWrapNdotL = max((rawNdotL + 0.42) * (1.0 / 1.42), 0.0);
    float horizonEnvelope = smoothstep(0.02, 0.38, max(light.y, 0.0)) * 0.66 + 0.34;
    float effectiveNdotL = mix(soilWrapNdotL, grassWrapNdotL, wGrass * 0.76) * horizonEnvelope * (0.85 + 0.15 * cavityAO);

    float dynShadowCoverage;
    float rawShadow = MapShadowVisibilityCovLSDist(v_lightSpace, v_staticLightSpace, normal, light, camDistSqXZ, dynShadowCoverage);

    float wetSandMask = clamp(max(lakeDepthFactor * 4.0, isRiparian * 0.92), 0.0, 1.0);
    float softBlend = max(max(wGrass * (1.0 - u_aridBiomeFactor), wetSandMask), rootedSoil);
    // Keep shadows crisp on both dirt and meadow turf; soften only over wet riparian sand.
    float resolvedShadow = mix(rawShadow, mix(rawShadow, 1.0, 0.32), wetSandMask);
    float shadow = mix(mix(0.24, 0.34, softBlend), 1.0, resolvedShadow);
    float sunVisibility = (shadow > 0.001) ? shadow * Environment_CloudVisibility(u_cloudNoise, fragWorldPos) : 0.0;

    float ambientShadowMod = mix(mix(0.90, 0.95, wGrass), 1.0, resolvedShadow);
    vec3 snowBounceTint = hasAlpine ? mix(vec3(0.55, 0.45, 0.40), vec3(0.84, 0.90, 1.02), u_alpineBiomeFactor) : vec3(0.55, 0.45, 0.40);
    vec3 ambient = Environment_HemisphereIrradianceTinted(normal, actualAmbient, snowBounceTint) * (cavityAO * ambientShadowMod);

    // Metallic ore veins conserve energy by reducing diffuse albedo proportionally to conductor reflectance
    vec3 diffuseAlbedo = blendedAlbedo * (1.0 - metallicVeinMask * 0.45);
    vec3 groundLit = diffuseAlbedo * (ambient + actualLight * effectiveNdotL * sunVisibility);

    vec3 viewDir = viewVec * inversesqrt(max(dot(viewVec, viewVec), 0.0001));
    vec3 halfSum = light + viewDir;
    vec3 halfDir = halfSum * inversesqrt(max(dot(halfSum, halfSum), 1e-6));
    float NdotH = max(dot(normal, halfDir), 0.0);

    if (wGrass > 0.05 && sunVisibility > 0.01) {
        float backScatter = max(dot(viewDir, -light), 0.0);
        float sssFactor = (backScatter * backScatter * backScatter) * wGrass * sunVisibility * horizonEnvelope * 0.16;
        vec3 sssTint = hasAlpine ? mix(vec3(1.16, 1.06, 0.52), vec3(0.56, 0.82, 1.12), u_alpineBiomeFactor) : vec3(1.16, 1.06, 0.52);
        groundLit += grassAlbedo * actualLight * sssTint * sssFactor;
    }
    if (hasAlpine && wGrass > 0.05) {
        float invNL = max(1.0 - rawNdotL, 0.0);
        float snowShadowScatter = (invNL * invNL) * wGrass * u_alpineBiomeFactor * 0.18;
        groundLit += actualAmbient * vec3(0.42, 0.68, 0.98) * snowShadowScatter;
    }

    // Cook-Torrance GGX Microfacet Specular
    float NdotV = max(dot(normal, viewDir), 0.001);
    float NdotL_clamped = max(rawNdotL, 0.001);
    if (sunVisibility > 0.001 && rawNdotL > 0.0) {
        float alpha = roughness * roughness;
        float alpha2 = max(alpha * alpha, 0.0004);
        float denomD = NdotH * NdotH * (alpha2 - 1.0) + 1.0;
        float D_GGX = alpha2 / (3.14159265 * denomD * denomD);
        float k_direct = (roughness + 1.0);
        k_direct = (k_direct * k_direct) * 0.125;
        float G_Smith = (NdotV / (NdotV * (1.0 - k_direct) + k_direct)) *
                        (NdotL_clamped / (NdotL_clamped * (1.0 - k_direct) + k_direct));
        float VdotH = clamp(dot(viewDir, halfDir), 0.0, 1.0);
        float omvh = 1.0 - VdotH;
        float omvh2 = omvh * omvh;
        vec3 F0_ground = mix(vec3(0.04), metallicVeinF0, metallicVeinMask);
        vec3 F_Schlick = F0_ground + (vec3(1.0) - F0_ground) * (omvh2 * omvh2 * omvh);
        vec3 specGGX = (D_GGX * G_Smith * F_Schlick) / (4.0 * NdotV * NdotL_clamped + 0.001);
        float grassSpecAtten = mix(0.85 - wGrass * 0.65, 0.85 - wGrass * 0.25, u_alpineBiomeFactor);
        groundLit += actualLight * specGGX * (NdotL_clamped * sunVisibility * grassSpecAtten);
    }
    if (hasAlpine && wGrass > 0.05) {
        float omv = 1.0 - NdotV;
        float omv2 = omv * omv;
        float snowGlaze = (omv2 * omv2) * wGrass * u_alpineBiomeFactor;
        groundLit += (actualAmbient * vec3(0.75, 0.86, 1.04) + actualLight * (0.28 * sunVisibility)) * (snowGlaze * 0.24);
    }

    // Quartz / snow-crystal / ore sparkle (analytic pixel footprint AA, zero divergent fwidth)
    float sparkleActive = max(max(u_aridBiomeFactor, u_alpineBiomeFactor * u_snowSparkleStrength), u_metallicBiomeFactor * u_oreVeinStrength);
    if (sparkleActive > 0.05 && sunVisibility > 0.01) {
        float glintMaxDistSq = mix(484.0, 1764.0, u_alpineBiomeFactor);
        float glintMinNdotH = mix(0.68, 0.35, u_alpineBiomeFactor);
        if (camDistSqXZ < glintMaxDistSq && NdotH > glintMinNdotH) {
            float glintScale = mix(26.0, 22.0, u_alpineBiomeFactor);
            vec2 glintUV = fragWorldPos.xz * glintScale;
            vec2 cell = floor(glintUV);
            vec2 cellFrac = fract(glintUV);
            vec3 q3 = fract(cell.xyx * vec3(0.1031, 0.1030, 0.0973));
            q3 += dot(q3, q3.yzx + 33.33);
            vec2 cellRand = fract((q3.xx + q3.yz) * q3.zy);
            vec2 jitterCenter = 0.18 + 0.64 * cellRand;
            float grainRadius = 0.12 + 0.14 * fract(cellRand.x * 17.3 + cellRand.y * 31.7);
            float distToGrain = length(cellFrac - jitterCenter);
            float grainMask = 1.0 - smoothstep(grainRadius * 0.35, grainRadius, distToGrain);

            float quartzHash = fract((q3.x + q3.z) * q3.y);
            if (hasAlpine) {
                vec2 vHash = floor(viewDir.xz * 7.0) * u_alpineBiomeFactor;
                vec3 vq = fract((cell.xyx + vHash.xyx) * vec3(0.1031, 0.1030, 0.0973));
                vq += dot(vq, vq.yzx + 33.33);
                quartzHash = mix(quartzHash, fract((vq.x + vq.z) * vq.y), u_alpineBiomeFactor * 0.65);
            }
            vec2 fw = (abs(wpDx) + abs(wpDy)) * glintScale;
            float aaFade = 1.0 - smoothstep(0.35, 0.92, max(fw.x, fw.y));
            float distFade = 1.0 - smoothstep(glintMaxDistSq * 0.22, glintMaxDistSq, camDistSqXZ);
            float glintPow = mix(48.0, 22.0, u_alpineBiomeFactor);
            float glintThresh = mix(0.91, 0.87, u_alpineBiomeFactor);
            float crystalGlint = pow(NdotH, glintPow) * smoothstep(glintThresh, 0.992, quartzHash) * grainMask * aaFade * distFade;
            vec3 glintTint = hasAlpine ? mix(vec3(1.0), vec3(0.92, 0.97, 1.08), u_alpineBiomeFactor) : vec3(1.0);
            if (hasMetallic) {
                glintTint = mix(glintTint, mix(u_goldVeinColor, u_silverVeinColor, step(0.5, fract(quartzHash * 13.7))), u_metallicBiomeFactor);
            }
            groundLit += actualLight * glintTint * (crystalGlint * sunVisibility * sparkleActive * mix(0.55, 0.72, u_alpineBiomeFactor));
        }
    }

    // ---- 12. Capillary Wetness Mechanics ----
    if ((wWetSoil > 0.04 || isRiparian > 0.04) && lakeDepthFactor < 0.45) {
        float waterlineBand = (1.0 - smoothstep(0.0, 0.36, abs(smoothSignedShore - 0.04)))
                            * (1.0 - smoothstep(0.05, 0.38, lakeDepthFactor));
        float om = 1.0 - max(dot(normal, viewDir), 0.0);
        float om2 = om * om;
        float fresnelWet = 0.04 + 0.96 * (om2 * om2 * om);

        float h2 = NdotH * NdotH;
        float h4 = h2 * h2;
        float h8 = h4 * h4;
        float h16 = h8 * h8;
        float h32 = h16 * h16;
        vec3 wetSheen = actualLight * ((h32 * h32) * 0.82 + (h8 * h4) * 0.42 * detailResolve) * (0.38 + fresnelWet * 0.62);
        vec3 skySheen = actualAmbient * (fresnelWet * 0.44) * cavityAO;
        groundLit += (wetSheen * sunVisibility + skySheen) * waterlineBand;
    }

    if (lakeDepthFactor > 0.0) {
        groundLit += vec3(0.015, 0.035, 0.028) * actualAmbient * (1.0 - lakeDepthFactor);
    }

    // ---- 12b. Dynamic Rain Wetness & Puddle Specular ----
    if (u_groundWetness > 0.01 && waterElevationMask > 0.05) {
        float w = clamp(u_groundWetness, 0.0, 1.0);
        float porosity = clamp(wPath + wDrySoil * 0.7 + wCliff * 0.5 + wGrass * 0.25, 0.0, 1.0);
        groundLit *= mix(1.0, 0.62, porosity * w * 0.65);

        float flatMask = smoothstep(0.88, 0.96, geomWorldNormal.y);
        float puddleNoise = sin(fragWorldPos.x * 0.45 + cos(fragWorldPos.z * 0.38)) * 0.5 + 0.5;
        float puddleMask = flatMask * smoothstep(0.45 - w * 0.25, 0.75, puddleNoise) * w;
        if (puddleMask > 0.01) {
            float om = 1.0 - max(dot(geomWorldNormal, viewDir), 0.0);
            float om2 = om * om;
            float fresnelPuddle = 0.04 + 0.96 * (om2 * om2 * om);
            vec3 skyRefl = actualAmbient * vec3(0.85, 0.95, 1.12);
            float ph = max(dot(geomWorldNormal, halfDir), 0.0);
            float ph2 = ph * ph;
            float ph4 = ph2 * ph2;
            float ph16 = (ph4 * ph4) * (ph4 * ph4);
            float rainSpec = ph16 * ph16 * ph16; // ph^48 without pow()
            groundLit = mix(groundLit, skyRefl, puddleMask * fresnelPuddle * 0.55)
                      + actualLight * (rainSpec * sunVisibility * puddleMask * 0.45);
        }
    }

    groundLit += VFXLights_AccumulateFlat(fragPosition, blendedAlbedo);
    if (hasVolcanic && waterElevationMask > 0.05) {
        float distFromMagma = max(smoothSignedShore, 0.0);
        float magmaFalloff = exp(-distFromMagma * 0.42) * waterElevationMask;
        float wallBounceFacing = 0.35 + 0.65 * (1.0 - max(normal.y, 0.0));
        float pulseBounce = 0.90 + 0.10 * sin(u_time * 1.6 + fragWorldPos.x * 0.25 - fragWorldPos.z * 0.22);
        vec3 magmaBounceLight = vec3(1.15, 0.32, 0.06) * (magmaFalloff * wallBounceFacing * u_volcanicBiomeFactor * u_magmaGlowStrength * 0.42 * pulseBounce);
        groundLit += blendedAlbedo * magmaBounceLight + magmaBounceLight * 0.10;
    }
    if (volcanicEmberGlow > 0.001) {
        groundLit += vec3(1.85, 0.48, 0.08) * volcanicEmberGlow;
    }

    if (u_aridBiomeFactor < 0.5 && wCliff > 0.02 && fragWorldPos.y < 0.6) {
        float lowerSkirt = 1.0 - smoothstep(-5.50, 0.40, fragWorldPos.y);
        float cloudBounceFactor = max(-normal.y * 0.65 + 0.32, 0.0) * lowerSkirt;
        vec3 cloudBounce = (actualAmbient * vec3(0.94, 0.95, 0.98) + actualLight * vec3(0.42, 0.38, 0.30)) * (cloudBounceFactor * 1.35);
        groundLit += blendedAlbedo * cloudBounce;
    }

    if (veil > 0.001) {
        groundLit = mix(groundLit, cloudVeilColor, veil);
    }

    if (camDistSqXZ > 1225.0) {
        float aerialEndSq = mix(21025.0, 102400.0, u_aridBiomeFactor);
        float aerialFactor = smoothstep(1225.0, aerialEndSq, camDistSqXZ) * (1.0 - smoothstep(2.5, 11.5, fragWorldPos.y) * 0.35);
        vec3 warmAerial = actualAmbient * vec3(0.88, 0.84, 0.78) + actualLight * vec3(0.28, 0.22, 0.16);
        vec3 horizonAerial = hasAlpine
            ? mix(warmAerial, actualAmbient * vec3(0.94, 1.02, 1.18) + actualLight * vec3(0.24, 0.25, 0.27), u_alpineBiomeFactor)
            : warmAerial;
        groundLit = mix(groundLit, horizonAerial, aerialFactor * mix(0.28, 0.36, max(u_aridBiomeFactor, u_alpineBiomeFactor)));
    }

    if (u_aridBiomeFactor < 0.5 && fragWorldPos.y < -1.80) {
        float cloudImmersion = 1.0 - smoothstep(-4.80, -1.80, fragWorldPos.y);
        vec3 warmCloudBase = mix(vec3(0.56, 0.62, 0.72), vec3(0.95, 0.92, 0.86), 0.55);
        vec3 cloudBaseTone = hasAlpine
            ? mix(warmCloudBase, mix(vec3(0.68, 0.76, 0.88), vec3(0.94, 0.96, 1.00), 0.65), u_alpineBiomeFactor)
            : warmCloudBase;
        vec3 cloudHazeLight = actualAmbient * 0.85 + actualLight * (0.42 * max(light.y + 0.35, 0.25));
        groundLit = mix(groundLit, cloudBaseTone * cloudHazeLight, cloudImmersion * 0.92);
    }

    finalColor = vec4(groundLit, 1.0);
}
