// Shared directional-shadow receiver for opaque map and foliage materials.
// The Environment module owns capture/projection; map shaders only sample it.
//
// Optional compile-time switches (all optional, safe defaults):
//   MAP_DYNAMIC_SHADOW_RADIUS  PCF radius scale of the dynamic map (default 1.0).
//   MAP_SHADOW_USE_GATHER      1/0 forces the textureGather path on/off. By default it
//                              is enabled for GLSL ES >= 3.10 and desktop/Vulkan GLSL >= 4.00.
//                              Keep 0 on #version 330 / MoltenVK (ENGINE_LANDMINES.md #27).
//   MAP_SHADOW_FILTER_QUALITY  0/1/2 bakes the filter tier into the shader. Dead taps are
//                              compiled out, which also lowers register pressure (and thus
//                              raises occupancy on mobile GPUs). If undefined, the tier is
//                              read from u_shadowFilterQuality at runtime as before.
//   MAP_STATIC_SHADOW_FILTER_CAP
//                              Highest filter tier the WORLD-FIXED static layer may use
//                              (default 1 = smooth bilinear).
//   MAP_SHADOW_NORMAL_OFFSET_TEXELS
//                              OPT-IN (undefined = off). Pushes the receiver position along
//                              its outward normal by this many shadow texels * sin(theta)
//                              before the light-space lookup.
#ifndef MAP_DYNAMIC_SHADOW_RADIUS
#define MAP_DYNAMIC_SHADOW_RADIUS 1.0
#endif

#ifndef MAP_STATIC_SHADOW_FILTER_CAP
#define MAP_STATIC_SHADOW_FILTER_CAP 1
#endif

#ifndef MAP_SHADOW_USE_GATHER
  #if defined(GL_ES)
    #if __VERSION__ >= 310
      #define MAP_SHADOW_USE_GATHER 1
    #else
      #define MAP_SHADOW_USE_GATHER 0
    #endif
  #elif __VERSION__ >= 400
    #define MAP_SHADOW_USE_GATHER 1
  #else
    #define MAP_SHADOW_USE_GATHER 0
  #endif
#endif

#ifdef MAP_SHADOW_FILTER_QUALITY
  #define MAP_SHADOW_QUALITY float(MAP_SHADOW_FILTER_QUALITY)
#else
  #define MAP_SHADOW_QUALITY u_shadowFilterQuality
#endif

// Samplers are explicitly highp: in GLSL ES the implicit sampler2D precision is lowp,
// which is not acceptable for R32F depth compares.
uniform highp sampler2D shadowMap;
uniform mat4 u_lightVP;
uniform float u_shadowEnabled;
uniform float u_shadowTexel;
uniform float u_shadowFilterQuality;
uniform float u_shadowThinFeatureBoost;
uniform highp sampler2D staticShadowMap;
uniform mat4 u_staticLightVP;
uniform float u_staticShadowEnabled;
uniform float u_staticShadowTexel;
// Precomputed per draw by MapShadow_UpdateShader: (dynTexelM, dynDepthPerM, statTexelM, statDepthPerM).
uniform vec4 u_shadowMetrics;
// Shared radial meadow shadow caster fade: (focusX, focusZ, fadeStart, fadeEnd).
uniform vec4 u_meadowShadowFade;

// Exact world-space size of one orthographic shadow texel (metres), invariant to
// view-transform folding because the upper 3x3 view rotation is orthonormal.
float MapShadowWorldTexelSize(mat4 lightVP, float texelSize)
{
    vec3 row0 = vec3(lightVP[0][0], lightVP[1][0], lightVP[2][0]);
    float rowLenSq = max(dot(row0, row0), 1e-12);
    return texelSize * 2.0 * inversesqrt(rowLenSq);
}

// Converts a physical depth bias in metres along the light axis into [0..1] shadow-map Z.
float MapShadowDepthPerMeter(mat4 lightVP)
{
    vec3 row2 = vec3(lightVP[0][2], lightVP[1][2], lightVP[2][2]);
    return 0.5 * sqrt(max(dot(row2, row2), 1e-12));
}

float MapShadowDynWorldTexel(void)
{
    return u_shadowMetrics.x > 0.0 ? u_shadowMetrics.x : MapShadowWorldTexelSize(u_lightVP, u_shadowTexel);
}
float MapShadowDynDepthPerMeter(void)
{
    return u_shadowMetrics.y > 0.0 ? u_shadowMetrics.y : MapShadowDepthPerMeter(u_lightVP);
}
float MapShadowStatWorldTexel(void)
{
    return u_shadowMetrics.z > 0.0 ? u_shadowMetrics.z : MapShadowWorldTexelSize(u_staticLightVP, u_staticShadowTexel);
}
float MapShadowStatDepthPerMeter(void)
{
    return u_shadowMetrics.w > 0.0 ? u_shadowMetrics.w : MapShadowDepthPerMeter(u_staticLightVP);
}

float MapShadowCompare(highp sampler2D mapTexture, vec2 uv, float compareDepth)
{
    return step(compareDepth, textureLod(mapTexture, uv, 0.0).r);
}

#if MAP_SHADOW_USE_GATHER
float MapShadowGatherBox4(highp sampler2D mapTexture, vec2 uv, float compareDepth)
{
    vec4 s = step(vec4(compareDepth), textureGather(mapTexture, uv));
    return dot(s, vec4(0.25));
}
#endif

float MapShadowCompareBilinearTexel(highp sampler2D mapTexture, vec2 texelPos,
                                    float compareDepth, float texelSize)
{
    vec2 base = floor(texelPos);
    vec2 fraction = texelPos - base;
#if MAP_SHADOW_USE_GATHER
    vec4 s = step(vec4(compareDepth),
                  textureGather(mapTexture, (base + 1.0) * texelSize));
    return mix(mix(s.w, s.z, fraction.x),
               mix(s.x, s.y, fraction.x), fraction.y);
#else
    vec2 uv = (base + 0.5) * texelSize;
    float s00 = MapShadowCompare(mapTexture, uv, compareDepth);
    float s10 = MapShadowCompare(mapTexture, uv + vec2(texelSize, 0.0), compareDepth);
    float s01 = MapShadowCompare(mapTexture, uv + vec2(0.0, texelSize), compareDepth);
    float s11 = MapShadowCompare(mapTexture, uv + vec2(texelSize), compareDepth);
    return mix(mix(s00, s10, fraction.x),
               mix(s01, s11, fraction.x), fraction.y);
#endif
}

float MapShadowCompareBilinear(highp sampler2D mapTexture, vec2 uv,
                               float compareDepth, float texelSize)
{
    // A missing/invalid resolution cannot define a bilinear texel footprint.
    // Foliage uses this helper directly; keep a valid single-depth comparison
    // instead of generating bogus coordinates from zero or non-finite texels.
    if (!(texelSize > 0.0 && texelSize <= 1.0))
        return MapShadowCompare(mapTexture, uv, compareDepth);
    float resolution = 1.0 / max(texelSize, 0.0000001);
    return MapShadowCompareBilinearTexel(
        mapTexture, uv * resolution - 0.5, compareDepth, texelSize);
}

// Adaptive early-out 3x3 C1 quadratic B-spline PCF.
// Probes the 4 closest texels (0,0), (sx,0), (0,sy), (sx,sy) first (only 4 taps — identical
// fetch count to 2x2 bilinear, zero mix ALU on early-out). ~93% interior lit/shadowed pixels
// exit immediately; ONLY ~7% silhouette edge pixels fetch the remaining 5 texels (zero
// duplicates) to complete the exact separable C1 quadratic B-spline kernel.
float MapShadowCompareBSpline3x3(highp sampler2D mapTexture, vec2 uv,
                                 float compareDepth, float texelSize,
                                 float thinFeatureBoost)
{
    float resolution = 1.0 / max(texelSize, 0.0000001);
    vec2 p = uv * resolution;
    vec2 base = floor(p);
    vec2 cUV = (base + 0.5) * texelSize;
    vec2 t = (p - base) - 0.5;
    float sx = (t.x >= 0.0) ? 1.0 : -1.0;
    float sy = (t.y >= 0.0) ? 1.0 : -1.0;
    vec2 stepNear = vec2(sx, sy) * texelSize;

    float s00 = MapShadowCompare(mapTexture, cUV, compareDepth);
    float sN0 = MapShadowCompare(mapTexture, cUV + vec2(stepNear.x, 0.0), compareDepth);
    float s0N = MapShadowCompare(mapTexture, cUV + vec2(0.0, stepNear.y), compareDepth);
    float sNN = MapShadowCompare(mapTexture, cUV + stepNear, compareDepth);

    float earlySum = s00 + sN0 + s0N + sNN;
    if (earlySum <= 0.001)
        return 0.0;
    if (earlySum >= 3.999)
        return 1.0;

    vec2 stepFar = -stepNear;
    float sF0 = MapShadowCompare(mapTexture, cUV + vec2(stepFar.x, 0.0), compareDepth);
    float s0F = MapShadowCompare(mapTexture, cUV + vec2(0.0, stepFar.y), compareDepth);
    float sNF = MapShadowCompare(mapTexture, cUV + vec2(stepNear.x, stepFar.y), compareDepth);
    float sFN = MapShadowCompare(mapTexture, cUV + vec2(stepFar.x, stepNear.y), compareDepth);
    float sFF = MapShadowCompare(mapTexture, cUV + stepFar, compareDepth);

    // Express 1D B-spline weights symmetrically along the signed near/far axis (|t| in [0, 0.5]).
    vec2 a = abs(t);
    vec2 wf = 0.5 * (0.5 - a) * (0.5 - a);
    vec2 w0 = 0.75 - a * a;
    vec2 wn = 0.5 * (0.5 + a) * (0.5 + a);

    float rowF = wf.x * sFF + w0.x * s0F + wn.x * sNF;
    float row0 = wf.x * sF0 + w0.x * s00 + wn.x * sN0;
    float rowN = wf.x * sFN + w0.x * s0N + wn.x * sNN;
    float smoothVis = wf.y * rowF + w0.y * row0 + wn.y * rowN;
    return mix(smoothVis, min(smoothVis, s00), thinFeatureBoost * 0.22);
}

float MapShadowIGN(vec2 px)
{
    return fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715))));
}

vec2 MapShadowVogelDisk(int idx, int count, float phi)
{
    float r = sqrt((float(idx) + 0.5) / float(count));
    float theta = float(idx) * 2.39996323 + phi;
    return vec2(cos(theta), sin(theta)) * r;
}

// AAA Phase 4 — PCSS Contact-Hardening Shadow Filter (GFX_ULTRA).
// Center texel + 4 corner depth early-out (recycled into blocker search) prevents
// 1-texel grass blades and slender stems from falling between diagonal probes,
// then tightens contact penumbra while preserving soft canopy penumbrae.
float MapShadowComparePCSS(highp sampler2D mapTexture, vec2 uv,
                           float compareDepth, float texelSize,
                           float radiusScale, float thinFeatureBoost)
{
    float dC = textureLod(mapTexture, clamp(uv, vec2(0.001), vec2(0.999)), 0.0).r;
    float eOff = texelSize * 1.0;
    float d0 = textureLod(mapTexture, clamp(uv + vec2(-eOff, -eOff), vec2(0.001), vec2(0.999)), 0.0).r;
    float d1 = textureLod(mapTexture, clamp(uv + vec2( eOff, -eOff), vec2(0.001), vec2(0.999)), 0.0).r;
    float d2 = textureLod(mapTexture, clamp(uv + vec2(-eOff,  eOff), vec2(0.001), vec2(0.999)), 0.0).r;
    float d3 = textureLod(mapTexture, clamp(uv + vec2( eOff,  eOff), vec2(0.001), vec2(0.999)), 0.0).r;
    float sC = step(compareDepth, dC);
    float s0 = step(compareDepth, d0);
    float s1 = step(compareDepth, d1);
    float s2 = step(compareDepth, d2);
    float s3 = step(compareDepth, d3);
    float pSum = sC + s0 + s1 + s2 + s3;
    if (pSum <= 0.001) return 0.0;
    if (pSum >= 4.999) return 1.0;

    float blockerSum = dC * (1.0 - sC) + d0 * (1.0 - s0) + d1 * (1.0 - s1)
                     + d2 * (1.0 - s2) + d3 * (1.0 - s3);
    float blockerCount = 5.0 - pSum;
    float avgBlocker = blockerSum / max(blockerCount, 1.0);
    float penumbraRatio = clamp((compareDepth - avgBlocker) * 42.0, 0.0, 1.0);
    float filterRadius = mix(texelSize * 1.45, texelSize * 3.8 * max(radiusScale, 0.85), penumbraRatio);

    // Adaptive IGN-rotated Vogel disk PCF on shadow-edge pixels (zero local array
    // indexing to avoid register spills on Intel Gen8/MoltenVK):
    // Tight contact shadows (penumbraRatio < 0.22) use 4 taps anchored by the 5-tap probe;
    // wider overhead canopy penumbrae use all 8 taps.
    float phi = MapShadowIGN(gl_FragCoord.xy) * 6.2831853;
    vec2 rotDir = vec2(cos(phi), sin(phi));
    const float cosGA = -0.73736888;
    const float sinGA =  0.67549029;
    bool contactTight = (penumbraRatio < 0.22);
    int taps = contactTight ? 4 : 8;
    float invTaps = contactTight ? 0.25 : 0.125;
    float vis = 0.0;
    for (int i = 0; i < 8; ++i) {
        if (i >= taps) break;
        float r = sqrt((float(i) + 0.5) * invTaps);
        vec2 off = rotDir * (r * filterRadius);
        vis += MapShadowCompare(mapTexture, clamp(uv + off, vec2(0.001), vec2(0.999)), compareDepth);
        rotDir = vec2(rotDir.x * cosGA - rotDir.y * sinGA, rotDir.x * sinGA + rotDir.y * cosGA);
    }
    vis = contactTight ? ((vis + pSum * 0.25) * (1.0 / 5.25)) : (vis * 0.125);
    // Gentle center-texel anchor gated by thinFeatureBoost so slender casters stay grounded
    // without freezing single-texel low-sun grass streaks into hard barcode stripes.
    float contactAnchor = (1.0 - smoothstep(0.02, 0.24, penumbraRatio)) * (0.04 + 0.10 * clamp(thinFeatureBoost, 0.0, 1.0));
    return mix(vis, min(vis, sC), contactAnchor);
}

float MapShadowFilteredVisibilityTier(highp sampler2D mapTexture, vec2 uv,
                                      float compareDepth, float texelSize,
                                      float radiusScale, float thinFeatureBoost,
                                      float quality)
{
    if (!(texelSize > 0.0 && texelSize <= 1.0))
        return MapShadowCompare(mapTexture, uv, compareDepth);

    float resolution = 1.0 / max(texelSize, 0.0000001);
    vec2 centerPos = uv * resolution - 0.5;

    // LOW (0) and MED / static cap (1): smooth 2x2 bilinear comparison (4 point taps)
    if (quality < 1.5)
        return MapShadowCompareBilinearTexel(mapTexture, centerPos, compareDepth, texelSize);

    // ULTRA (3): PCSS contact-hardening shadows with IGN-rotated Vogel disk PCF
    if (quality >= 2.5)
        return MapShadowComparePCSS(mapTexture, uv, compareDepth, texelSize, radiusScale, thinFeatureBoost);

#if MAP_SHADOW_USE_GATHER
    float diagonal = radiusScale * 0.707;
    vec2 base = floor(centerPos);
    vec2 fraction = centerPos - base;
    vec4 sc = step(vec4(compareDepth), textureGather(mapTexture, (base + 1.0) * texelSize));
    float cSum = sc.x + sc.y + sc.z + sc.w;
    if (cSum <= 0.001)
        return 0.0;
    if (cSum >= 3.999 && thinFeatureBoost <= 0.01)
        return 1.0;

    vec2 offA = vec2(diagonal * 0.894, diagonal * 0.447) * texelSize;
    vec2 offB = vec2(-diagonal * 0.447, diagonal * 0.894) * texelSize;
    float downLeft = MapShadowGatherBox4(mapTexture, uv - offA, compareDepth);
    if (cSum >= 3.999 && downLeft >= 0.999)
        return 1.0;
    float upRight  = MapShadowGatherBox4(mapTexture, uv + offA, compareDepth);
    float earlySum = cSum + (downLeft + upRight) * 4.0;
    if (earlySum <= 0.001) return 0.0;
    if (earlySum >= 11.999) return 1.0;

    float center = mix(mix(sc.w, sc.z, fraction.x), mix(sc.x, sc.y, fraction.x), fraction.y);
    float downRight = MapShadowGatherBox4(mapTexture, uv + offB, compareDepth);
    float upLeft    = MapShadowGatherBox4(mapTexture, uv - offB, compareDepth);
    float smoothVisibility = center * 0.34 + (downLeft + downRight + upLeft + upRight) * 0.165;
    float darkestVisibility = min(center, min(min(downLeft, downRight), min(upLeft, upRight)));
    return mix(smoothVisibility, darkestVisibility, thinFeatureBoost * 0.18);
#else
    return MapShadowCompareBSpline3x3(mapTexture, uv, compareDepth, texelSize, thinFeatureBoost);
#endif
}

float MapShadowFilteredVisibility(highp sampler2D mapTexture, vec2 uv,
                                  float compareDepth, float texelSize,
                                  float radiusScale, float thinFeatureBoost)
{
#ifdef MAP_SHADOW_FILTER_QUALITY
    if (!(texelSize > 0.0 && texelSize <= 1.0))
        return MapShadowCompare(mapTexture, uv, compareDepth);
#if MAP_SHADOW_FILTER_QUALITY < 2
    float resolution = 1.0 / max(texelSize, 0.0000001);
    return MapShadowCompareBilinearTexel(mapTexture, uv * resolution - 0.5, compareDepth, texelSize);
#elif MAP_SHADOW_FILTER_QUALITY >= 3
    return MapShadowComparePCSS(mapTexture, uv, compareDepth, texelSize, radiusScale, thinFeatureBoost);
#else
    return MapShadowFilteredVisibilityTier(mapTexture, uv, compareDepth, texelSize,
                                           radiusScale, thinFeatureBoost, 2.0);
#endif
#else
    return MapShadowFilteredVisibilityTier(mapTexture, uv, compareDepth, texelSize,
                                           radiusScale, thinFeatureBoost,
                                           MAP_SHADOW_QUALITY);
#endif
}

float MapShadowCoverageFadeWidth(vec2 uv, float width)
{
    float edgeDistance = min(min(uv.x, 1.0 - uv.x),
                             min(uv.y, 1.0 - uv.y));
    return smoothstep(0.0, width, edgeDistance);
}

float MapShadowCoverageFade(vec2 uv)
{
    return MapShadowCoverageFadeWidth(uv, 0.035);
}

float MapShadowContrast(float visibility)
{
    visibility = clamp(visibility, 0.0, 1.0);
    float sCurve = visibility * visibility * (3.0 - 2.0 * visibility);
    return mix(visibility, sCurve, 0.10);
}

// Compute physically scaled depth bias in [0..1] shadow Z from lightVP so bias stays
// tight and acne-free across every dynamic/static frustum size (18 m .. 150 m).
float MapShadowComputeBiasNDC(mat4 lightVP, float texelSize, float slope,
                              float minTexels, float maxTexels,
                              float minNDC, float maxNDC)
{
    float worldTexel = MapShadowWorldTexelSize(lightVP, texelSize);
    float biasMeters = worldTexel * mix(minTexels, maxTexels, slope);
    return clamp(biasMeters * MapShadowDepthPerMeter(lightVP), minNDC, maxNDC);
}

float MapDynamicShadowVisibilityCovLS(vec4 lightSpace, float slope, out float coverage)
{
    coverage = 0.0;
    if (u_shadowEnabled < 0.5 || lightSpace.w <= 0.0001)
        return 1.0;

    vec3 projected = lightSpace.xyz * (0.5 / lightSpace.w) + 0.5;
    if (projected.z <= 0.0 || projected.z >= 1.0 ||
        projected.x <= 0.0 || projected.x >= 1.0 ||
        projected.y <= 0.0 || projected.y >= 1.0)
        return 1.0;

    float edgeFade = MapShadowCoverageFadeWidth(projected.xy, 0.18);
    if (edgeFade <= 0.0)
        return 1.0;
    coverage = edgeFade;

    float bias = clamp(MapShadowDynWorldTexel() * mix(0.42, 1.18, slope) * MapShadowDynDepthPerMeter(),
                       0.00009, 0.0020);
    float compareDepth = projected.z - bias;
    float visibility = MapShadowFilteredVisibility(
        shadowMap, projected.xy, compareDepth, u_shadowTexel, MAP_DYNAMIC_SHADOW_RADIUS,
        u_shadowThinFeatureBoost);
    return MapShadowContrast(mix(1.0, visibility, edgeFade));
}

float MapDynamicShadowVisibilityCov(vec3 worldPos, float slope, out float coverage)
{
    return MapDynamicShadowVisibilityCovLS(u_lightVP * vec4(worldPos, 1.0), slope, coverage);
}

float MapDynamicShadowVisibility(vec3 worldPos, float slope)
{
    float coverage;
    return MapDynamicShadowVisibilityCov(worldPos, slope, coverage);
}

float MapShadowStaticFilter(highp sampler2D mapTexture, vec2 uv,
                            float compareDepth, float texelSize)
{
    if (!(texelSize > 0.0 && texelSize <= 1.0))
        return MapShadowCompare(mapTexture, uv, compareDepth);
#if MAP_STATIC_SHADOW_FILTER_CAP <= 1
    return MapShadowCompareBilinear(mapTexture, uv, compareDepth, texelSize);
#elif defined(MAP_SHADOW_FILTER_QUALITY) && MAP_SHADOW_FILTER_QUALITY >= 2
    return MapShadowCompareBSpline3x3(mapTexture, uv, compareDepth, texelSize, 0.0);
#elif defined(MAP_SHADOW_FILTER_QUALITY) && MAP_SHADOW_FILTER_QUALITY < 2
    return MapShadowCompareBilinear(mapTexture, uv, compareDepth, texelSize);
#else
    if (MAP_SHADOW_QUALITY < 1.5)
        return MapShadowCompareBilinear(mapTexture, uv, compareDepth, texelSize);
    return MapShadowCompareBSpline3x3(mapTexture, uv, compareDepth, texelSize, 0.0);
#endif
}

float MapStaticShadowVisibilityLSDist(vec4 lightSpace, float slope, float camDistSqXZ)
{
    if (u_staticShadowEnabled < 0.5 || lightSpace.w <= 0.0001)
        return 1.0;
    vec3 projected = lightSpace.xyz * (0.5 / lightSpace.w) + 0.5;
    if (projected.z <= 0.0 || projected.z >= 1.0 ||
        projected.x <= 0.0 || projected.x >= 1.0 ||
        projected.y <= 0.0 || projected.y >= 1.0)
        return 1.0;
    float fade = MapShadowCoverageFade(projected.xy);
    if (fade <= 0.0)
        return 1.0;
    float bias = clamp(MapShadowStatWorldTexel() * mix(0.55, 1.45, slope) * MapShadowStatDepthPerMeter(),
                       0.00022, 0.0028);
    float compareDepth = projected.z - bias;
    float visibility = (camDistSqXZ > 10000.0)
        ? MapShadowCompare(staticShadowMap, projected.xy, compareDepth)
        : MapShadowStaticFilter(staticShadowMap, projected.xy, compareDepth, u_staticShadowTexel);
    return mix(1.0, visibility, fade);
}

float MapStaticShadowVisibilityLS(vec4 lightSpace, float slope)
{
    return MapStaticShadowVisibilityLSDist(lightSpace, slope, 0.0);
}

float MapStaticShadowVisibility(vec3 worldPos, float slope)
{
    return MapStaticShadowVisibilityLS(u_staticLightVP * vec4(worldPos, 1.0), slope);
}

float MapShadowVisibilityCovLSFar(vec4 lightSpace, vec4 staticLightSpace, vec3 normal, vec3 lightDir, float camDistSq, out float dynamicCoverage)
{
    dynamicCoverage = 0.0;
    if (u_shadowEnabled < 0.5 && u_staticShadowEnabled < 0.5)
        return 1.0;

    bool inDyn = (u_shadowEnabled >= 0.5 && lightSpace.w > 0.0001 &&
                  abs(lightSpace.x) <= lightSpace.w && abs(lightSpace.y) <= lightSpace.w &&
                  abs(lightSpace.z) <= lightSpace.w);
    bool inStat = (u_staticShadowEnabled >= 0.5 && staticLightSpace.w > 0.0001 &&
                   abs(staticLightSpace.x) <= staticLightSpace.w && abs(staticLightSpace.y) <= staticLightSpace.w &&
                   abs(staticLightSpace.z) <= staticLightSpace.w);
    if (!inDyn && !inStat)
        return 1.0;

    float nLenSq = max(dot(normal, normal), 1e-12);
    float lLenSq = max(dot(lightDir, lightDir), 1e-12);
    float cosTheta = clamp(dot(normal, lightDir) * inversesqrt(nLenSq * lLenSq), 0.0, 1.0);
    float slope = 1.0 - cosTheta;

    vec4 dynLS = lightSpace;
    vec4 statLS = staticLightSpace;
#ifdef MAP_SHADOW_NORMAL_OFFSET_TEXELS
    float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    if (sinTheta > 0.001) {
        vec3 nUnit = normal * inversesqrt(nLenSq);
        vec3 pushOffset = nUnit * (float(MAP_SHADOW_NORMAL_OFFSET_TEXELS) * sinTheta);
        if (inDyn && u_shadowTexel > 0.0) {
            float dynTexel = MapShadowDynWorldTexel();
            dynLS.xyz += (u_lightVP * vec4(pushOffset * dynTexel, 0.0)).xyz;
        }
        if (inStat && u_staticShadowTexel > 0.0) {
            float statTexel = MapShadowStatWorldTexel();
            statLS.xyz += (u_staticLightVP * vec4(pushOffset * statTexel, 0.0)).xyz;
        }
    }
#endif

    float dynamicShadow = inDyn ? MapDynamicShadowVisibilityCovLS(dynLS, slope, dynamicCoverage) : 1.0;
    if (dynamicShadow <= 0.001)
        return 0.0;

#ifdef MAP_SHADOW_NEAR_PRIORITY
    if (dynamicCoverage >= 1.0 || !inStat) return dynamicShadow;
    // Keep filtered static shadows across the whole village sightline (<=100m) so roof eaves
    // never degrade into 1-tap staircase sawteeth; fall back to 1-tap only on far hills (>100m).
    float farVisibility = MapStaticShadowVisibilityLSDist(statLS, slope, camDistSq);
    return clamp(dynamicShadow + (farVisibility - 1.0) * (1.0 - dynamicCoverage), 0.0, 1.0);
#else
    if (!inStat) return dynamicShadow;
    float farVisibility = MapStaticShadowVisibilityLSDist(statLS, slope, camDistSq);
    return min(dynamicShadow, farVisibility);
#endif
}

float MapShadowVisibilityCovLS(vec4 lightSpace, vec4 staticLightSpace, vec3 normal, vec3 lightDir, out float dynamicCoverage)
{
    return MapShadowVisibilityCovLSFar(lightSpace, staticLightSpace, normal, lightDir, 0.0, dynamicCoverage);
}

// Distance-tiered fast shadow receiver for high-overdraw foliage and rippling water:
// 2x2 bilinear dynamic shadow inside 24m, 1-tap dynamic beyond 24m, and 1-tap static shadow.
float MapShadowFoliageVisibilityLS(vec4 lightSpace, vec4 staticLightSpace, vec3 normal, vec3 lightDir, float distSq)
{
    if (u_shadowEnabled < 0.5 && u_staticShadowEnabled < 0.5)
        return 1.0;

    bool inDyn = (u_shadowEnabled >= 0.5 && lightSpace.w > 0.0001 &&
                  abs(lightSpace.x) <= lightSpace.w && abs(lightSpace.y) <= lightSpace.w &&
                  abs(lightSpace.z) <= lightSpace.w);
    bool inStat = (u_staticShadowEnabled >= 0.5 && staticLightSpace.w > 0.0001 &&
                   abs(staticLightSpace.x) <= staticLightSpace.w && abs(staticLightSpace.y) <= staticLightSpace.w &&
                   abs(staticLightSpace.z) <= staticLightSpace.w);
    if (!inDyn && !inStat)
        return 1.0;

    float nLenSq = max(dot(normal, normal), 1e-12);
    float lLenSq = max(dot(lightDir, lightDir), 1e-12);
    float cosTheta = clamp(dot(normal, lightDir) * inversesqrt(nLenSq * lLenSq), 0.0, 1.0);
    float slope = 1.0 - cosTheta;

    float dynShadow = 1.0;
    float dynCov = 0.0;
    if (inDyn) {
        vec3 proj = lightSpace.xyz * (0.5 / lightSpace.w) + 0.5;
        float edgeFade = MapShadowCoverageFadeWidth(proj.xy, 0.18);
        if (edgeFade > 0.0) {
            dynCov = edgeFade;
            float bias = clamp(MapShadowDynWorldTexel() * mix(0.42, 1.18, slope) * MapShadowDynDepthPerMeter(),
                               0.00009, 0.0020);
            // 2x2 bilinear PCF inside 35m kills 1-tap canopy shadow shimmering during wind sway.
            float vis = (distSq < 1225.0)
                ? MapShadowCompareBilinear(shadowMap, proj.xy, proj.z - bias, u_shadowTexel)
                : MapShadowCompare(shadowMap, proj.xy, proj.z - bias);
            dynShadow = MapShadowContrast(mix(1.0, vis, edgeFade));
        }
    }
    if (dynShadow <= 0.001)
        return 0.0;
#ifdef MAP_SHADOW_NEAR_PRIORITY
    if (dynCov >= 1.0 || !inStat)
        return dynShadow;
#else
    if (!inStat)
        return dynShadow;
#endif
    float statVis = 1.0;
    vec3 sProj = staticLightSpace.xyz * (0.5 / staticLightSpace.w) + 0.5;
    float sFade = MapShadowCoverageFade(sProj.xy);
    if (sFade > 0.0) {
        float sBias = clamp(MapShadowStatWorldTexel() * mix(0.55, 1.45, slope) * MapShadowStatDepthPerMeter(),
                            0.00022, 0.0028);
        float sComp = (distSq < 3025.0)
            ? MapShadowCompareBilinear(staticShadowMap, sProj.xy, sProj.z - sBias, u_staticShadowTexel)
            : MapShadowCompare(staticShadowMap, sProj.xy, sProj.z - sBias);
        statVis = mix(1.0, sComp, sFade);
    }
#ifdef MAP_SHADOW_NEAR_PRIORITY
    return clamp(dynShadow + (statVis - 1.0) * (1.0 - dynCov), 0.0, 1.0);
#else
    return min(dynShadow, statVis);
#endif
}

float MapShadowVisibilityCovLSDist(vec4 lightSpace, vec4 staticLightSpace, vec3 normal, vec3 lightDir, float camDistSqXZ, out float dynamicCoverage)
{
    dynamicCoverage = 0.0;
    if (u_shadowEnabled < 0.5 && u_staticShadowEnabled < 0.5)
        return 1.0;

    float nLenSq = max(dot(normal, normal), 1e-12);
    float lLenSq = max(dot(lightDir, lightDir), 1e-12);
    float cosTheta = clamp(dot(normal, lightDir) * inversesqrt(nLenSq * lLenSq), 0.0, 1.0);
    float slope = 1.0 - cosTheta;

    vec4 dynLS = lightSpace;
    vec4 statLS = staticLightSpace;
#ifdef MAP_SHADOW_NORMAL_OFFSET_TEXELS
    float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    if (sinTheta > 0.001) {
        vec3 nUnit = normal * inversesqrt(nLenSq);
        vec3 pushOffset = nUnit * (float(MAP_SHADOW_NORMAL_OFFSET_TEXELS) * sinTheta);
        if (u_shadowEnabled > 0.5 && u_shadowTexel > 0.0) {
            float dynTexel = MapShadowWorldTexelSize(u_lightVP, u_shadowTexel);
            dynLS.xyz += (u_lightVP * vec4(pushOffset * dynTexel, 0.0)).xyz;
        }
        if (u_staticShadowEnabled > 0.5 && u_staticShadowTexel > 0.0) {
            float statTexel = MapShadowWorldTexelSize(u_staticLightVP, u_staticShadowTexel);
            statLS.xyz += (u_staticLightVP * vec4(pushOffset * statTexel, 0.0)).xyz;
        }
    }
#endif

    float dynamicShadow = MapDynamicShadowVisibilityCovLS(dynLS, slope, dynamicCoverage);
    if (dynamicShadow <= 0.001)
        return 0.0;

    return min(dynamicShadow, MapStaticShadowVisibilityLSDist(statLS, slope, camDistSqXZ));
}

float MapShadowVisibilityCov(vec3 worldPos, vec3 normal, vec3 lightDir, out float dynamicCoverage)
{
    dynamicCoverage = 0.0;
    if (u_shadowEnabled < 0.5 && u_staticShadowEnabled < 0.5)
        return 1.0;

    float nLenSq = max(dot(normal, normal), 1e-12);
    float lLenSq = max(dot(lightDir, lightDir), 1e-12);
    float cosTheta = clamp(dot(normal, lightDir) * inversesqrt(nLenSq * lLenSq), 0.0, 1.0);
    float slope = 1.0 - cosTheta;

#ifdef MAP_SHADOW_NORMAL_OFFSET_TEXELS
    float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    vec3 pushDir = normal * (inversesqrt(nLenSq) * sinTheta
                             * float(MAP_SHADOW_NORMAL_OFFSET_TEXELS));
    vec3 dynamicPos = worldPos + pushDir * MapShadowWorldTexelSize(u_lightVP, u_shadowTexel);
#else
    vec3 dynamicPos = worldPos;
#endif

    float dynamicShadow = MapDynamicShadowVisibilityCov(dynamicPos, slope, dynamicCoverage);
    if (dynamicShadow <= 0.001)
        return 0.0;

#ifdef MAP_SHADOW_NORMAL_OFFSET_TEXELS
    vec3 staticPos = worldPos + pushDir * MapShadowWorldTexelSize(u_staticLightVP, u_staticShadowTexel);
#else
    vec3 staticPos = worldPos;
#endif
    return min(dynamicShadow, MapStaticShadowVisibility(staticPos, slope));
}

float MapShadowVisibility(vec3 worldPos, vec3 normal, vec3 lightDir)
{
    float dynamicCoverage;
    return MapShadowVisibilityCov(worldPos, normal, lightDir, dynamicCoverage);
}
