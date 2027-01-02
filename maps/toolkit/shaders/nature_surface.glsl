#include "environment/shaders/cloud_shadow.glsl"
#include "environment/shaders/hemisphere_lighting.glsl"
#include "environment/shaders/aerial_perspective.glsl"
#include "maps/toolkit/shaders/grass_blade_state.glsl"

uniform sampler2D u_cloudNoise;
uniform vec3 u_lightDir;
uniform vec3 u_lightColor;
uniform vec3 u_ambientColor;
uniform vec3 u_groundBounceTint;
uniform vec4 u_aerialHaze;
uniform vec3 u_viewPos;
uniform vec4 u_sssParams;
uniform vec4 colDiffuse;
uniform int  u_gfxDebugView;
uniform int  u_gfxDebugFlags;

// ============================================================================
// FAST MATH HELPERS (ALU Optimized for Foliage Shading)
// ============================================================================
float FastPow2(float x) { return x * x; }
float FastPow4(float x) { float x2 = x * x; return x2 * x2; }
float FastPow8(float x) { float x2 = x * x; float x4 = x2 * x2; return x4 * x4; }
float FastPow16(float x) { float x8 = FastPow8(x); return x8 * x8; }
float FastPow32(float x) { float x16 = FastPow16(x); return x16 * x16; }

// Rational approximation for pow(x, 1.4) on [0, 1]: x / (1.4 - 0.4 * x)
float FastPow1_4(float x) { return x / (1.4 - 0.4 * x); }

// Fast linear saturate ramp (compiles to a single MAD_SAT instruction on GPU)
float FastRamp(float edge0, float edge1, float x)
{
    return clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
}

// ============================================================================
// SHADOW MAPPING (Self-Shadow Acne Free & Bandwidth-Optimized on Foliage)
// ============================================================================
float NatureShadowCompare(sampler2D mapTexture, vec2 uv, float depth,
                          float texelSize)
{
    return MapShadowCompareBilinear(mapTexture, uv, depth, texelSize);
}

float FoliageShadowVisibility(vec4 lightSpace, vec4 staticLightSpace,
                              vec3 normal, vec3 lightDir, vec3 worldPosition,
                              float distToCam)
{
    // Uniform early-out when both cascades are disabled
    if (u_shadowEnabled <= 0.5 && u_staticShadowEnabled <= 0.5)
        return 1.0;

    // Measure distance from camera OR active shadow focus so zoomed-out top-down views
    // retain full tree/building shadows on visible grass without sampling distant horizon grass.
    float shadowMetricDist = distToCam;
    if (u_meadowShadowFade.w > 0.001) {
        vec2 df = worldPosition.xz - u_meadowShadowFade.xy;
        shadowMetricDist = min(distToCam, sqrt(dot(df, df)));
    }
    float shadowFade = 1.0 - clamp((shadowMetricDist - 22.0) * 0.1, 0.0, 1.0);
    if (shadowFade <= 0.0)
        return 1.0;

    // Stabilize receiver normal toward canopy up so per-blade twist never causes salt-and-pepper bias flicker.
    vec3 canopyN = normalize(mix(normal, vec3(0.0, 1.0, 0.0), 0.78));
    float slope = 1.0 - clamp(dot(canopyN, lightDir), 0.0, 1.0);

    float rawDyn = 1.0;
    float dynEdgeFade = 0.0;
    if (u_shadowEnabled > 0.5 && lightSpace.w > 0.001) {
        float invW = 1.0 / lightSpace.w;
        vec3 projected = (lightSpace.xyz * invW) * 0.5 + 0.5;
        if (all(greaterThan(projected, vec3(0.0))) && all(lessThan(projected, vec3(1.0)))) {
            float edgeFade = MapShadowCoverageFadeWidth(projected.xy, 0.20);
            if (edgeFade > 0.0) {
                dynEdgeFade = edgeFade;
                // World-meter bias scaled to actual dynamic shadow texel & depth range (eliminates
                // both near-field acne speckles and wide-frustum peter-panning across all maps).
                // Reject grass-on-grass self-speckling (~0.38 m along light ray) while preserving
                // full crisp shadows cast onto grass by trees, buildings, rocks, shrubs & characters.
                // Ground shaders keep tight 1-3 cm bias so grass casts crisp shadows onto soil.
                float dynTexel = MapShadowDynWorldTexel();
                float dynBiasM = max(0.38, dynTexel * mix(2.5, 4.0, slope));
                float bias = clamp(dynBiasM * MapShadowDynDepthPerMeter(), 0.0018, 0.0140);
                // 1-tap lookup on slender 1.5 cm grass blades (2.6 cm shadow texels + TAA 4-sample
                // jitter already smooths edges; cuts 3M+ R32F shadow reads on dense grass carpets).
                float sampleDyn = MapShadowCompare(shadowMap, projected.xy, projected.z - bias);
                rawDyn = mix(1.0, sampleDyn, edgeFade);
            }
        }
    }

    float rawCombined = rawDyn;
    // Dynamic shadow cascade already contains all nearby static casters; match
    // MAP_SHADOW_NEAR_PRIORITY and skip the static shadow fetch when coverage is full.
    if (u_staticShadowEnabled > 0.5 && staticLightSpace.w > 0.001 && rawDyn > 0.02 && dynEdgeFade < 1.0) {
        float invW = 1.0 / staticLightSpace.w;
        vec3 projected = (staticLightSpace.xyz * invW) * 0.5 + 0.5;
        if (all(greaterThan(projected, vec3(0.0))) && all(lessThan(projected, vec3(1.0)))) {
            float edgeFade = MapShadowCoverageFadeWidth(projected.xy, 0.10);
            if (edgeFade > 0.0) {
                float statTexel = MapShadowStatWorldTexel();
                float statBiasM = max(0.14, statTexel * mix(1.5, 2.6, slope));
                float bias = clamp(statBiasM * MapShadowStatDepthPerMeter(), 0.00050, 0.0045);
                // Static shadow texels are 10-15 cm wide; 1-tap compare on slender 1.5 cm blades
                // is visually indistinguishable and saves 3 texture fetches per sunlit grass fragment.
                float sampleStatic = MapShadowCompare(staticShadowMap, projected.xy, projected.z - bias);
                rawCombined = min(rawDyn, mix(1.0, sampleStatic, edgeFade));
            }
        }
    }

    // Physical botanical shadow floor: crisp sunlit-vs-shaded contrast with sky fill (no black crush)
    float translucentVis = mix(0.46, 1.0, rawCombined);
    return mix(1.0, translucentVis, shadowFade);
}

// ============================================================================
// GENERAL FOLIAGE, STEMS, REEDS & 3D WILDFLOWER BLOOMS SHADING
// Dual-Sided Botanical SSS, Vein Translucency, Calyx Self-Shadow & Real-Time PCF
// ============================================================================
vec3 NatureShade(vec3 baseColor, vec3 worldPosition, vec3 worldNormal,
                 float heightAlongPlant, float uTransverse,
                 vec4 lightSpace, vec4 staticLightSpace)
{
    vec3 toCam = u_viewPos - worldPosition;
    float distSq = dot(toCam, toCam);
    float invDist = inversesqrt(max(distSq, 1e-6));
    vec3 viewDir = toCam * invDist;
    float distToCam = distSq * invDist;

    float lLenSq = dot(u_lightDir, u_lightDir);
    vec3 lightDir = (lLenSq > 1e-8) ? (u_lightDir * inversesqrt(lLenSq)) : vec3(0.0, 1.0, 0.0);

    float hNorm = clamp(heightAlongPlant, 0.0, 1.0);
    float bloomMask = smoothstep(0.58, 0.84, hNorm);
    float u = clamp(uTransverse, -1.0, 1.0);
    float absU = abs(u);

    // Lật pháp tuyến mặt lưng duy nhất 1 lần tại đây, giữ thành phần Y không bị sập tối
    vec3 geometricNormal = worldNormal * inversesqrt(max(dot(worldNormal, worldNormal), 1e-8));
    vec3 faceNormal = gl_FrontFacing
        ? geometricNormal
        : vec3(-geometricNormal.x, max(abs(geometricNormal.y), 0.22), -geometricNormal.z);

    // Giữ độ khum 3D của cánh hoa đồng thời nâng nhẹ pháp tuyến cuống hoa
    faceNormal.y = max(faceNormal.y, -0.18) + (1.0 - bloomMask) * 0.26;
    faceNormal *= inversesqrt(max(dot(faceNormal, faceNormal), 1e-8));

    // Uốn cong pháp tuyến ngang cho cả lá/cuống (0.48) và cánh hoa 3D (0.28)
    vec3 bladeSide = vec3(-faceNormal.z, 0.0, faceNormal.x);
    float sideLenSq = dot(bladeSide, bladeSide);
    if (sideLenSq > 1e-6) {
        bladeSide *= inversesqrt(sideLenSq);
        float curveStrength = mix(0.48, 0.28, bloomMask);
        vec3 tiltedN = faceNormal + bladeSide * (u * curveStrength);
        faceNormal = tiltedN * inversesqrt(max(dot(tiltedN, tiltedN), 1e-8));
    }

    float sssStrength   = (u_sssParams.x > 0.01) ? (u_sssParams.x * (1.0 / 1.45)) : 1.0;
    float normalDistort = (u_sssParams.y > 0.01) ? u_sssParams.y : 0.36;
    float rimScale      = (u_sssParams.z > 0.01) ? (u_sssParams.z * (1.0 / 0.78)) : 1.0;
    float veinContrast  = (u_sssParams.w > 0.01) ? (u_sssParams.w * (1.0 / 0.85)) : 1.0;

    // Bản đồ gân cánh hoa & độ mỏng màng sinh học
    float centerRib = exp(-absU * 5.8) * (1.0 - FastRamp(0.75, 1.0, hNorm) * 0.55);
    float sideVeins = (distSq < 324.0) ? (abs(sin(u * 18.84955 - hNorm * 9.0)) * 0.16 * bloomMask) : 0.0;
    float veinMask  = clamp((centerRib * 0.45 + sideVeins) * veinContrast, 0.0, 0.65);

    baseColor *= 1.0 - veinMask * mix(0.06, 0.16, bloomMask);

    float antiShimmer = FastRamp(14.0, 42.0, distToCam) * (1.0 - bloomMask);
    float flattenFactor = antiShimmer * 0.85;
    float groundBlend = (1.0 - FastRamp(0.0, 0.25, hNorm)) * 0.38;
    float totalTerrainBlend = 1.0 - (1.0 - flattenFactor) * (1.0 - groundBlend);
    vec3 mixedN = mix(faceNormal, vec3(0.0, 1.0, 0.0), totalTerrainBlend);
    vec3 n = mixedN * inversesqrt(max(dot(mixedN, mixedN), 1e-8));

    const vec3 turfRootTone = vec3(0.15, 0.22, 0.08);
    float stemRootBlend = (1.0 - FastRamp(0.0, 0.24, hNorm)) * (1.0 - bloomMask) * 0.55;
    baseColor = mix(baseColor, turfRootTone, stemRootBlend);

    vec3 effectiveLightColor = u_lightColor * (1.0 / (1.0 + max(lightDir.y - 0.38, 0.0) * 0.78));

    vec3 rawModelL = vec3(lightDir.x + 0.30 * lightDir.y, lightDir.y * 0.78, lightDir.z - 0.22 * lightDir.y);
    vec3 modelLightDir = rawModelL * inversesqrt(max(dot(rawModelL, rawModelL), 1e-8));

    float rawNdotL = dot(faceNormal, modelLightDir);
    float wrap = mix(0.32, 0.42, bloomMask);
    float wrapped = clamp((rawNdotL + wrap) / (1.0 + wrap), 0.0, 1.0);
    float calyxSelfShadow = mix(1.0, smoothstep(-0.35, 0.25, rawNdotL) * 0.55 + 0.45, bloomMask);
    float directDiffuse = (wrapped * (0.55 + 0.45 * wrapped)) * calyxSelfShadow;

    // Botanical Dual-Lobe SSS
    float backfaceSun = clamp((dot(-faceNormal, lightDir) + 0.22) * 0.8196, 0.0, 1.0);
    vec3 rawDistortedSun = lightDir + faceNormal * normalDistort;
    float viewSunAlign = clamp(-dot(viewDir, rawDistortedSun) * inversesqrt(max(dot(rawDistortedSun, rawDistortedSun), 1e-8)), 0.0, 1.0);
    float forwardMie = FastPow4(viewSunAlign) * 1.85 + FastPow2(viewSunAlign) * 0.55;

    float edgeThinness = mix(0.35, 1.0, FastRamp(0.08, 0.72, hNorm)) * (0.72 + 0.28 * absU);
    float membraneThinness = edgeThinness * (1.0 - veinMask * mix(0.25, 0.62, bloomMask));
    float transmission = (backfaceSun * 0.82 + forwardMie * (0.35 + 0.65 * backfaceSun)) *
                         membraneThinness * sssStrength;

    vec3 foliageSSS = baseColor * vec3(1.15, 1.35, 0.45) + vec3(0.02, 0.04, 0.01) * membraneThinness;
    vec3 petalSSS   = baseColor * vec3(1.18, 1.10, 0.95) + vec3(0.04, 0.03, 0.02) * membraneThinness;
    vec3 subsurfaceColor = mix(foliageSSS, petalSSS, bloomMask);

    float shadow = FoliageShadowVisibility(lightSpace, staticLightSpace, n, lightDir, worldPosition, distToCam);
    float cloudVis = Environment_CloudVisibility(u_cloudNoise, worldPosition);

    float invH = 1.0 - hNorm;
    float canopyExtinction = clamp(1.0 / (1.0 + 0.95 * invH + 0.50 * invH * invH), 0.62, 1.0);

    float skyWeight = n.y * 0.5 + 0.5;
    vec3 skyAmbient = clamp(u_ambientColor * vec3(1.25, 1.25, 1.35), 0.0, 1.0);
    vec3 groundBounce = clamp(u_ambientColor * u_groundBounceTint, 0.0, 1.0);

    float cupCavity = mix(0.54, 1.0, FastRamp(0.58, 0.94, hNorm)) * (1.0 - centerRib * 0.18 * bloomMask);
    vec3 ambientFloor = mix(groundBounce, skyAmbient, skyWeight) * mix(1.0, cupCavity, bloomMask);

    float horizon = 0.76 + 0.24 * max(n.y, 0.0);
    vec3 lit = baseColor * ambientFloor * horizon;
    lit *= mix(0.60, 1.0, shadow) * mix(0.78, 1.0, calyxSelfShadow);

    float sunFactor = canopyExtinction * cloudVis * shadow;
    if (sunFactor > 0.001) {
        vec3 halfSum = lightDir + viewDir;
        vec3 halfDir = halfSum * inversesqrt(max(dot(halfSum, halfSum), 1e-6));
        float NdotH = max(dot(faceNormal, halfDir), 0.0);
        float specLobeBloom = FastPow16(NdotH);
        float specLobeStem = specLobeBloom * specLobeBloom; // FastPow32 reusing FastPow16
        float specIntensity = mix(0.50 * (1.0 - antiShimmer * 0.75), 0.38, bloomMask) * canopyExtinction * calyxSelfShadow;
        float spec = mix(specLobeStem, specLobeBloom, bloomMask) * specIntensity;

        float oneMinusNV = clamp(1.0 - max(dot(faceNormal, viewDir), 0.0), 0.0, 1.0);
        float rimAlign = 0.30 + 0.70 * viewSunAlign;
        float rim = (oneMinusNV * oneMinusNV * sqrt(max(oneMinusNV, 0.0))) * mix(0.24, 0.40, bloomMask) * rimAlign * rimScale;

        float directWeight = mix(1.12, 0.68, bloomMask);
        float sssWeight = mix(0.92, 0.48, bloomMask);
        vec3 directSunTerms = baseColor * (directDiffuse * directWeight)
                            + subsurfaceColor * (transmission * sssWeight + rim * 0.42)
                            + vec3(spec, spec, spec * 0.94);
        lit += directSunTerms * (effectiveLightColor * sunFactor);
    }

    lit += subsurfaceColor * (transmission * mix(0.16, 0.28, bloomMask)) * skyAmbient * mix(0.35, 1.0, shadow);

    float hCurve = hNorm / (0.68 + 0.32 * hNorm);
    float rootAO = clamp(0.66 + 0.34 * hCurve, 0.66, 1.0);
    lit *= mix(rootAO, 1.0, bloomMask);

#ifndef NATURE_NO_VFX_LIGHTS
    if (distSq < 1225.0 && (u_vfxLightCount > 0 || u_vfxLightDebug > 0.5)) {
        lit += VFXLights_Accumulate(worldPosition, n, baseColor);
    }
#endif
    return lit;
}

// ============================================================================
// AAA BLADE GRASS SHADING (Ghost of Tsushima & Where Winds Meet Inspired)
// Velvety Canopy Normal Cohesion, Sunlit Golden-Chartreuse Tips & Luminous SSS
// ============================================================================
vec3 GrassShade(vec3 baseColor, vec3 worldPosition, vec3 worldNormal,
                float heightAlongPlant, float uTransverse,
                vec4 lightSpace, vec4 staticLightSpace, float macroPatch)
{
    float h = clamp(heightAlongPlant, 0.0, 1.0);
    float u = clamp(uTransverse, -1.0, 1.0);
    float absU = abs(u);

    // Screen-space derivatives evaluated first in uniform control flow
    float fwU = fwidth(u);
    float fwH = fwidth(h);

    vec3 toCam = u_viewPos - worldPosition;
    float distSq = dot(toCam, toCam);
    float invDist = inversesqrt(max(distSq, 1e-6));
    vec3 viewDir = toCam * invDist;
    float distToCam = distSq * invDist;

    float lLenSq = dot(u_lightDir, u_lightDir);
    vec3 lightDir = (lLenSq > 1e-8) ? (u_lightDir * inversesqrt(lLenSq)) : vec3(0.0, 1.0, 0.0);

    float unresolved = max(FastRamp(0.34, 1.05, fwU), FastRamp(0.12, 0.34, fwH));
    float tipConvergence = FastRamp(0.68, 0.96, h);
    float antiShimmer = max(max(unresolved, FastRamp(8.0, 22.0, distToCam)), tipConvergence * 0.88);

    vec3 faceNormal;
    vec3 n;
    vec3 farFaceN = vec3(worldNormal.x * 0.55, 0.835, worldNormal.z * 0.55);
    vec3 farCanopyN = vec3(worldNormal.x * 0.055, 0.998, worldNormal.z * 0.055);
    if (distToCam < 34.0) {
        vec3 rawFaceN = vec3(worldNormal.x * 0.68, max(abs(worldNormal.y), 0.52), worldNormal.z * 0.68);
        faceNormal = rawFaceN * inversesqrt(max(dot(rawFaceN, rawFaceN), 1e-8));
        // Use the actual horizontal length; 1-y*y loses precision near vertical.
        float sideLenSq = dot(faceNormal.xz, faceNormal.xz);
        if (sideLenSq > 1e-6 && distToCam < 22.0) {
            float nearCurvatureFade = 1.0 - FastRamp(10.0, 22.0, distToCam);
            vec3 bladeSide = vec3(-faceNormal.z, 0.0, faceNormal.x) * inversesqrt(sideLenSq);
            float curvature = u * 0.14 * (1.0 - antiShimmer * 0.90) * nearCurvatureFade;
            vec3 curvedN = faceNormal + bladeSide * curvature;
            faceNormal = curvedN * inversesqrt(1.0 + curvature * curvature);
        }
        // Blend blade normals ~38..54% toward terrain up (calm cohesive canopy, zero plastic sparkle)
        float groundBlend = (1.0 - FastRamp(0.0, 0.38, h)) * 0.36;
        float baseCanopySmooth = mix(0.42, 0.78, antiShimmer);
        float terrainBlend = 1.0 - (1.0 - baseCanopySmooth) * (1.0 - groundBlend);
        vec3 rawCanopyN = mix(faceNormal, vec3(0.0, 1.0, 0.0), terrainBlend);
        n = rawCanopyN * inversesqrt(max(dot(rawCanopyN, rawCanopyN), 1e-8));
        // Soften faceNormal slightly toward terrain up so foreground blades don't pop harshly
        vec3 softFaceN = mix(faceNormal, vec3(0.0, 1.0, 0.0), 0.22);
        faceNormal = softFaceN * inversesqrt(max(dot(softFaceN, softFaceN), 1e-8));
        // Smooth transition into far-canopy normals across 22..34m (no discontinuity at 28m)
        float farBlend = FastRamp(22.0, 34.0, distToCam);
        if (farBlend > 0.0) {
            faceNormal = mix(faceNormal, farFaceN, farBlend);
            n = mix(n, farCanopyN, farBlend);
        }
    } else {
        faceNormal = farFaceN;
        n = farCanopyN;
    }

    float archWindow = (distToCam < 28.0) ? (FastRamp(0.14, 0.42, h) * (1.0 - FastRamp(0.76, 0.96, h))) : 0.0;

    float warmShift = clamp(macroPatch * 0.5 + 0.5, 0.0, 1.0);
    float tipHeightMask = FastRamp(0.20, 0.88, h);
    // Preserve cold desaturated frost-sedge / silver-reed tones (where blue >= green) across all distances
    float frostNeutral = smoothstep(0.0, 0.035, baseColor.b - baseColor.g);
    vec3 macroTone = mix(vec3(0.93, 0.98, 0.90),
                         mix(vec3(0.92, 0.99, 0.88), vec3(1.08, 1.03, 0.86), warmShift),
                         tipHeightMask);
    baseColor *= mix(vec3(1.0), macroTone, FastRamp(0.10, 0.86, h) * (1.0 - frostNeutral));

#ifdef NATURE_NO_GRASS_STATE
    const vec2 grassState = vec2(0.0);
#else
    vec2 grassState = ((u_grassStateParams.x + u_grassStateParams.y) > 0.0001 || u_grassBurnZoneCount > 0)
        ? GrassEvaluateLocalState(worldPosition)
        : vec2(0.0);
#endif
    float dryness = grassState.x;
    float scorch  = grassState.y;
    float specScale = 1.0;
    float sssScale  = 1.0;
    vec3 emberGlow  = vec3(0.0);
    // Keep the authored root colour. Snow reflects diffuse sky into the
    // lower leaf while dry stems retain their warm straw gradient.
    vec3 rootSubstrateTone = mix(baseColor, vec3(0.53, 0.62, 0.73), frostNeutral);

    if (distSq < 100.0 && antiShimmer < 1.0) {
        float closeDetail = (1.0 - distSq * 0.01) * (1.0 - antiShimmer);
        float ribFalloff = 1.0 - absU;
        float rib2 = ribFalloff * ribFalloff;
        float midrib = 1.0 - 0.070 * (rib2 * rib2) * (1.0 - h * 0.45) * closeDetail;
        float veinWave = abs(fract(u * 1.5 + 0.5) * 2.0 - 1.0);
        float vein = 1.0 - 0.045 * veinWave * closeDetail;
        float marginLift = 1.0 + 0.050 * (u * u) * smoothstep(0.15, 0.78, h) * closeDetail;
        baseColor *= midrib * vein * marginLift;
    }

#ifndef NATURE_NO_GRASS_STATE
    if (dryness > 0.001 || scorch > 0.001) {
        float wiltWeight = clamp(dryness * 1.85, 0.0, 1.0);
        float senescenceMask = clamp(wiltWeight * (0.58 + 0.52 * h + 0.22 * absU), 0.0, 1.0);
        vec3 witheredCol = mix(vec3(0.22, 0.24, 0.09), vec3(0.72, 0.56, 0.17), smoothstep(0.08, 0.82, h));
        baseColor = mix(baseColor, witheredCol, senescenceMask);
        rootSubstrateTone = mix(rootSubstrateTone, vec3(0.26, 0.25, 0.12), wiltWeight);

        float dryWeight = clamp((dryness - 0.45) * 1.818, 0.0, 1.0);
        if (dryWeight > 0.001) {
            vec3 strawCol = (h < 0.5)
                ? mix(vec3(0.28, 0.22, 0.13), vec3(0.66, 0.55, 0.33), h * 2.0)
                : mix(vec3(0.66, 0.55, 0.33), vec3(0.78, 0.68, 0.44), (h - 0.5) * 2.0);
            baseColor = mix(baseColor, strawCol, dryWeight);
            rootSubstrateTone = mix(rootSubstrateTone, vec3(0.38, 0.30, 0.18), dryWeight);
        }

        specScale = mix(1.0, 0.42, dryness);
        sssScale  = mix(1.0, 0.58, dryness);

        if (scorch > 0.001) {
            float charMask = clamp(scorch * (0.88 + 0.35 * h + 0.15 * absU), 0.0, 1.0);
            vec3 carbonBlack = vec3(0.042, 0.039, 0.038);
            float ashTipMask = smoothstep(0.68, 0.96, h) * smoothstep(0.45, 0.95, scorch);
            vec3 charCol = mix(carbonBlack, vec3(0.21, 0.20, 0.19), ashTipMask * 0.65);

            baseColor = mix(baseColor, charCol, charMask);
            rootSubstrateTone = mix(rootSubstrateTone, carbonBlack, scorch);
            specScale *= (1.0 - charMask * 0.85);
            sssScale  *= (1.0 - charMask * 0.95);

            float emberStrength = u_grassStateParams.z;
            if (emberStrength > 0.001) {
                float frontierBand = smoothstep(0.12, 0.55, scorch) * (1.0 - smoothstep(0.62, 0.96, scorch));
                float singedTipEmber = smoothstep(0.58, 0.92, h) * smoothstep(0.35, 0.95, scorch);
                emberGlow = vec3(2.45, 0.52, 0.07) * (max(frontierBand * 1.15, singedTipEmber * 0.75) * emberStrength);
            }
        }
    }

    // P4.3: Localized timed frost & wet surface-state zones (zero cost when u_grassZoneKindMask == 0)
    if (u_grassZoneKindMask != 0 && u_grassBurnZoneCount > 0) {
        vec2 frostWet = GrassEvaluateFrostWet(worldPosition);
        float frostAmt = frostWet.x;
        float wetAmt   = frostWet.y;
        if (frostAmt > 0.001) {
            float rimeMask = clamp(frostAmt * (0.55 + 0.45 * h), 0.0, 1.0);
            baseColor = mix(baseColor, vec3(0.68, 0.80, 0.90), rimeMask * 0.72);
            rootSubstrateTone = mix(rootSubstrateTone, vec3(0.24, 0.30, 0.38), frostAmt * 0.65);
            specScale *= (1.0 + 0.55 * frostAmt);
            sssScale  *= (1.0 - 0.35 * frostAmt);
        }
        if (wetAmt > 0.001) {
            baseColor *= mix(1.0, 0.72, wetAmt);
            specScale *= (1.0 + 0.85 * wetAmt);
        }
    }
#endif

    // Lift root darkness smoothly across near-to-far so camera movement never shifts grass value
    float distRootLift = FastRamp(12.0, 42.0, distToCam);
    float rootBlend = (1.0 - FastRamp(0.0, 0.28, h)) * mix(0.24, 0.12, distRootLift);
    baseColor = mix(baseColor, rootSubstrateTone, rootBlend);
    // Keep natural earthy-jade vibrancy without over-muting into flat olive-grey.
    float bladeLuma = dot(baseColor, vec3(0.2126, 0.7152, 0.0722));
    float lush = (1.0 - frostNeutral) * (1.0 - max(dryness, scorch));
    baseColor = mix(baseColor, vec3(bladeLuma), lush * (0.045 + 0.03 * distRootLift));

    vec3 skyAmbient = clamp(u_ambientColor * vec3(1.18, 1.24, 1.10), 0.0, 1.0);
    vec3 groundBounce = clamp(u_ambientColor * mix(u_groundBounceTint, vec3(0.66, 0.72, 0.80), frostNeutral), 0.0, 1.0);
    vec3 bounceOffset = mix(mix(vec3(0.026, 0.044, 0.016), vec3(0.042, 0.036, 0.020), dryness),
                            vec3(0.036, 0.042, 0.052), frostNeutral);
    vec3 greenBounce = baseColor * (u_ambientColor * 1.10 + bounceOffset);
    float reflected = max(frostNeutral, dryness) * (1.0 - scorch);
    vec3 ambientGround = mix(groundBounce, greenBounce, mix(0.68, 0.22, reflected));
    // Lower turf cavities sit inside the green canopy and receive green inter-reflection
    // instead of open blue sky (even when canopy normals blend upward for cohesion).
    float skyExposure = (n.y * 0.5 + 0.5) * mix(0.34, 0.92, smoothstep(0.04, 0.76, h));
    vec3 ambient = mix(ambientGround, skyAmbient, skyExposure);

    // Soft botanical root AO (~0.87 floor) keeps lush jade troughs while preserving real cast shadows.
    float rootAO = mix(mix(mix(0.87, 0.93, reflected), 0.93, distRootLift), 1.0, smoothstep(0.0, 0.34, h));
#ifndef NATURE_NO_DEBUG
    if ((u_gfxDebugFlags & 1) != 0) rootAO = 1.0;
    if (u_gfxDebugView == 17) baseColor = vec3(0.5);
#endif
    ambient *= 1.0 - lush * (0.02 + 0.04 * (1.0 - h) * (1.0 - distRootLift * 0.65));
    vec3 indirectLit = baseColor * ambient * rootAO;
    vec3 lit = indirectLit;

    if (distToCam < 24.0 && archWindow > 0.005 && specScale > 0.01) {
        float nv = max(dot(faceNormal, viewDir), 0.0);
        float waxFresnel = FastPow4(1.0 - nv);
        lit += skyAmbient * (waxFresnel * 0.022 * archWindow * specScale * (1.0 - antiShimmer * 0.85) * rootAO);
    }

    float shadow = FoliageShadowVisibility(lightSpace, staticLightSpace, n, lightDir, worldPosition, distToCam);
    vec3 dbgDirectDiffuse = vec3(0.0);
    vec3 dbgSpecular = vec3(0.0);
    if (shadow > 0.001 && (u_gfxDebugFlags & 2) == 0) {
        float cloudVis = (distToCam < 28.0)
            ? Environment_CloudVisibility(u_cloudNoise, worldPosition)
            : Environment_CloudVisibilityFast(u_cloudNoise, worldPosition);
        float sunVis = shadow * cloudVis;
        if (sunVis > 0.001) {
            float lightSunY = max(lightDir.y, 0.0);
            float horizonEnv = smoothstep(0.02, 0.38, lightSunY) * 0.66 + 0.34;
            vec3 effectiveSunColor = u_lightColor * (horizonEnv / (1.0 + max(lightDir.y - 0.32, 0.0) * 1.05));

            float lowSunMacroBlend = 1.0 - smoothstep(0.08, 0.36, lightSunY);
            vec3 shadingN = n;
            if (distToCam < 26.0) {
                vec3 rawShadingN = mix(faceNormal, n, mix(0.60, 0.84, lowSunMacroBlend));
                shadingN = rawShadingN * inversesqrt(max(dot(rawShadingN, rawShadingN), 1e-8));
            }
            vec3 rawModelL = vec3(lightDir.x + 0.32 * lightDir.y, lightDir.y * 0.76, lightDir.z - 0.24 * lightDir.y);
            vec3 modelLightDir = rawModelL * inversesqrt(max(dot(rawModelL, rawModelL), 1e-8));
            float wrappedFace  = clamp((dot(shadingN, lightDir) + 0.38) * 0.7246, 0.0, 1.0);
            float wrappedModel = clamp((dot(shadingN, modelLightDir) + 0.38) * 0.7246, 0.0, 1.0);
            float wrapped = mix(wrappedFace, wrappedModel, clamp((lightDir.y - 0.50) * 1.5, 0.0, 0.60));

            float canopyDepth = 0.26 * (1.0 - h) * (1.0 - distRootLift * 0.62);
            float opticalDepth = canopyDepth * 0.62 / max(lightDir.y, 0.28);
            float expCanopy = 1.0 / (1.0 + opticalDepth + 0.35 * opticalDepth * opticalDepth);
            float verticalSelfShadow = mix(mix(0.84, 0.93, distRootLift), 1.0, clamp(h * 1.95, 0.0, 1.0));
            float canopy = (mix(0.82, 0.92, distRootLift) + mix(0.18, 0.08, distRootLift) * expCanopy) * verticalSelfShadow;

            vec3 specHighlight = vec3(0.0);
            // Matte-roughness botanical specular (0.78..0.90 roughness -> broad subdued sheen, never plastic)
            if (archWindow > 0.005 && distToCam < 18.0 && specScale > 0.01 && antiShimmer < 1.0) {
                vec3 halfSum = modelLightDir + viewDir;
                vec3 halfDir = halfSum * inversesqrt(max(dot(halfSum, halfSum), 1e-6));
                float signedNdotH = dot(faceNormal, halfDir);
                float NdotH = max(signedNdotH, 0.0);
                float tDotHUnnorm = halfDir.y - faceNormal.y * signedNdotH;
                float shiftedTH = tDotHUnnorm - (h - 0.48) * 0.10;
                float invTangentLenSq = 1.0 / max(dot(faceNormal.xz, faceNormal.xz), 1e-4);
                float sinTHSq = clamp(1.0 - (shiftedTH * shiftedTH) * invTangentLenSq, 0.0, 1.0);
                float specAA = (1.0 - antiShimmer) * archWindow * specScale * (1.0 - FastRamp(7.0, 18.0, distToCam));
                float sinTH4 = sinTHSq * sinTHSq;
                vec3 anisoSpec = mix(baseColor, vec3(0.92, 0.91, 0.82), 0.36) * (sinTH4 * 0.042 * specAA * max(NdotH + 0.18, 0.0));
                float waxySpec = FastPow8(NdotH) * (0.012 * h) * specAA;
                specHighlight = anisoSpec + vec3(waxySpec * 0.25) * baseColor;
            }

            // Continuous Mie backlit chlorophyll SSS from foreground through midground (restrained natural olive)
            vec3 jadeTrans = vec3(0.0);
            float sssDistFade = 1.0 - FastRamp(64.0, 96.0, distToCam);
            float sssWindow = FastRamp(0.18, 0.58, h) * (1.0 - FastRamp(0.84, 1.0, h) * 0.30) * sssDistFade;
            if (sssWindow > 0.001 && sssScale > 0.01) {
                float viewForward = max(-dot(lightDir, viewDir), 0.0);
                float farCanopyTrans = (viewForward * viewForward * 0.48 + 0.18) * (0.36 + 0.64 * h);
                float nearDetailWeight = 1.0 - FastRamp(16.0, 34.0, distToCam);
                float transmission = farCanopyTrans;
                if (nearDetailWeight > 0.001) {
                    vec3 rawDistortedSun = lightDir + faceNormal * 0.34;
                    float forwardScatter = max(-dot(rawDistortedSun, viewDir) * inversesqrt(max(dot(rawDistortedSun, rawDistortedSun), 1e-8)), 0.0);
                    float backLight = max(-dot(faceNormal, modelLightDir), 0.0);
                    float forwardLobe = forwardScatter * forwardScatter * (0.70 + 0.40 * forwardScatter);
                    float backLobe = FastPow2(backLight) * (0.35 + 0.45 * forwardScatter);
                    float upperCrownGlow = FastRamp(0.52, 0.96, h) * (0.04 + 0.06 * warmShift);
                    float edgeThinness = 0.72 + 0.28 * absU;
                    float nearTrans = (backLobe * 0.42 + forwardLobe * 0.62 * (0.34 + 0.66 * h) + upperCrownGlow) * edgeThinness;
                    transmission = mix(farCanopyTrans, nearTrans, nearDetailWeight);
                }
                transmission *= sssWindow * sssScale;
                vec3 sssTint = mix(mix(vec3(0.94, 1.04, 0.48), vec3(1.04, 0.94, 0.60), dryness),
                                   vec3(0.92, 1.06, 1.22), frostNeutral);
                vec3 sssOffset = mix(vec3(0.012, 0.018, 0.006), vec3(0.012, 0.010, 0.006), dryness);
                jadeTrans = (baseColor * sssTint + sssOffset * sssScale) * (transmission * 0.62);
            }

            float diffuseLobe = wrapped * (0.52 + 0.48 * wrapped);
            float crestLift = 1.0 + (warmShift - 0.5) * 0.11 * tipHeightMask * lush;
            vec3 directDiffuse = baseColor * (diffuseLobe * 1.02 * crestLift);
            dbgDirectDiffuse = (directDiffuse * canopy) * (sunVis * effectiveSunColor);
            dbgSpecular = (jadeTrans * canopy + specHighlight) * (sunVis * effectiveSunColor);
            vec3 directSun = ((directDiffuse + jadeTrans) * canopy + specHighlight) * sunVis;
            lit += directSun * effectiveSunColor;
        }
    }

    lit += emberGlow;
#ifndef NATURE_NO_VFX_LIGHTS
    if (distSq < 1225.0 && (u_vfxLightCount > 0 || u_vfxLightDebug > 0.5)) {
        lit += VFXLights_Accumulate(worldPosition, n, baseColor);
    }
#endif
#ifdef NATURE_NO_DEBUG
    if (u_aerialHaze.a > 0.001 && distSq > 3136.0) {
        lit = Environment_ApplyAerialPerspective(
            lit, distToCam, worldPosition.y, u_aerialHaze.rgb, u_aerialHaze.a * 0.78, 0.0);
    }
#else
    if (u_aerialHaze.a > 0.001 && distSq > 3136.0 && u_gfxDebugView != 17) {
        lit = Environment_ApplyAerialPerspective(
            lit, distToCam, worldPosition.y, u_aerialHaze.rgb, u_aerialHaze.a * 0.78, 0.0);
    }
    if (u_gfxDebugView != 0 && u_gfxDebugView != 17 && u_gfxDebugView != 16) {
        if (u_gfxDebugView == 1) return vec3(1.0);
        if (u_gfxDebugView == 2) return baseColor;
        if (u_gfxDebugView == 3) return n * 0.5 + 0.5;
        if (u_gfxDebugView == 4) return dbgDirectDiffuse;
        if (u_gfxDebugView == 5) return indirectLit;
        if (u_gfxDebugView == 6) return dbgSpecular;
        if (u_gfxDebugView == 7) return vec3(shadow);
        if (u_gfxDebugView == 9) return vec3(rootAO);
        if (u_gfxDebugView == 10) return vec3(warmShift, h, clamp(macroPatch * 0.5 + 0.5, 0.0, 1.0));
    }
#endif
    return lit;
}
