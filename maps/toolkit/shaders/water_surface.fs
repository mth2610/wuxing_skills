#version 330
#include "core/shaders/common/vfx_lights.glsl"
#include "core/shaders/common/specular_aa.glsl"
#include "maps/toolkit/shaders/map_shadow.glsl"

// Must match WATER_FIELD_SIZE in maps/toolkit/map_props.h (CPU wake field resolution).
#define WATER_FIELD_SIZE_F 128.0

in vec3 fragPosition;
in vec2 fragLakeCoord;
in vec2 fragWorldXZ;
in float fragShoreFade;
in float fragWaterDepth;
in float fragOceanCrest;
in vec3 fragOceanNormal;

uniform sampler2D texture0;         // Noise / microdetail texture
uniform sampler2D u_causticTex;     // Dual-phase caustics texture
uniform sampler2D u_cameraDepthTex; // Linear scene depth texture (if available)
uniform sampler2D u_ssrTex;         // AAA Phase 5 — Hi-Z SSR reflection radiance + confidence
uniform float     u_ssrEnabled;
uniform sampler2D u_waveFieldTex;
uniform int u_waveFieldEnabled;
uniform vec4 u_sweBounds;           // xy = global SWE centerXZ, zw = invHalfSizeXZ (0 = legacy local coord)
uniform sampler2D u_flowFieldTex;   // SWE velocity field: RG = 0.5 + v * 0.25, A = wet
uniform int u_flowFieldEnabled;
uniform sampler2D u_waveNormalTex;  // Procedural 6-octave tileable wave normal/height/hash map
uniform vec4 u_reflectionUV; // zero when sampler 4 carries velocity or shore distances

// Static geometry on the bank is visible even when the camera looks away
// from the actual buildings. Keep the short steps near pilings and hulls.
vec4 traceWaterfront(vec3 dir)
{
    vec2 start = (fragWorldXZ - u_reflectionUV.xy) * u_reflectionUV.zw;
    vec2 delta = dir.xz * u_reflectionUV.zw;
    for (int i = 0; i < 10; ++i) {
        float f = float(i) * 4.8;
        float t = 0.12 + f * (0.17 + f * 0.023);
        vec2 uv = start + t * delta;
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) break;
        vec4 col = textureLod(u_flowFieldTex, uv, 0.0);
        vec2 heights = col.rg * (255.0 / 12.0);
        float y = t * dir.y;
        float pad = 0.16 + abs(dir.y) * (0.20 + f * 0.042);
        if (heights.y > 0.0 && y >= heights.x - pad && y < heights.y + pad) {
            vec3 albedo = col.b * vec3(1.11, 0.87, 0.68);
            return vec4(albedo, 1.0 - smoothstep(24.0, 52.0, t));
        }
    }
    return vec4(0.0);
}
uniform float u_rain;               // 0..2 smoothed rain intensity

uniform int u_hasDepthTex;          // Flag: 1 if hardware scene depth is bound
uniform vec2 u_resolution;          // Viewport resolution for depth sampling
uniform float u_time;
uniform float u_waveHeight;
uniform float u_waveScale;
uniform float u_waveSpeed;
uniform float u_detailScale;
uniform float u_detailStrength;
uniform vec2 u_flowVelocity;        // Directional stream flow (x, z)
uniform int u_waterShape;           // 0 = Radial, 1 = Rect, 2 = Strip, 3 = Terrain
uniform float u_oceanMode;           // 0 = inland waves, 1 = Gerstner swells
uniform float u_surfStrength;        // 0 = inland meniscus/riffles, 1 = coastal surf rollers
uniform float u_shoreFieldIsSdf;     // 0 = u_flowFieldTex is SWE velocity, 1 = coastal shore SDF
uniform float u_horizonFade;         // 0 = inland, 1 = patch-edge horizon haze fade
uniform float u_minAlpha;            // minimum opacity (0.0 transparent inland, ~0.28 sea)
uniform float u_opacityScale;        // Beer-Lambert depth -> alpha multiplier
uniform float u_reflectScale;        // Fresnel reflection multiplier
uniform float u_uniformDepth;        // >0 overrides edge-distance depth (e.g. flooded rice paddies)
uniform float u_bankReflect;         // 0..1 shoreline foliage reflection band
uniform vec3 u_modelPos;
uniform vec2 u_lakeRadii;
uniform int u_lakeSeed;

// Lighting uniforms
uniform vec3 u_lightDir;
uniform vec3 u_lightColor;
uniform vec3 u_ambientColor;
uniform vec3 u_viewPos;
uniform vec3 u_hazeColor;
uniform float u_nightFactor;

// Shallow Water Optical Parameters (Depth <= 1.5m)
uniform float u_maxDepth;           // Max optical depth in meters
uniform vec3 u_absorption;          // Beer-Lambert beta_e(R, G, B) (m^-1)
uniform vec3 u_deepColor;
uniform vec3 u_shallowColor;
uniform vec3 u_foamColor;
uniform vec3 u_scatterColor;        // Single-layer water SSS tint
uniform float u_scatterCoeff;       // SSS intensity
uniform float u_causticsStrength;   // Caustic intensity
uniform float u_causticsScale;      // Caustic spatial frequency
uniform float u_foamThreshold;      // Depth threshold for shoreline foam

// Dynamic Water Interaction Uniforms
uniform vec3 u_waterInteractor;
uniform vec3 u_waterVelocity;
uniform float u_waterRadius;
uniform float u_waterSubmerged;

uniform vec4 u_rippleRings[8];
uniform vec4 u_rippleParams[8];
uniform vec4 u_waterShadowSpots[4];
uniform vec4 u_obstacle0;
uniform vec4 u_obstacle1;
uniform vec4 u_obstacle2;
uniform vec4 u_obstacle3;
uniform vec4 u_obstacle4;
uniform vec4 u_obstacle5;
uniform vec4 u_obstacle6;
uniform vec4 u_obstacle7;
uniform vec4 u_obstacle8;
uniform vec4 u_obstacle9;
uniform vec4 u_obstacle10;
uniform vec4 u_obstacle11;
uniform int  u_gfxDebugView;
uniform int  u_gfxDebugFlags;

out vec4 finalColor;

// Gaussian ring profile and elliptical soft contact spot (Thuy-Long-Tram WebGL2 lake shader)
float WaterGaussianRing(float d, float r, float width)
{
    float x = (d - r) / max(width, 0.02);
    return exp2(-x * x);
}

float WaterContactSpot(vec2 delta, vec2 radii)
{
    vec2 q = delta / max(radii, vec2(0.05));
    return exp(-dot(q, q));
}

// Expanding rain-drop ring on a jittered lattice: x = ring height, yz = radial slope direction * ring
vec3 RainSplash(vec2 xz, float t)
{
    vec2 p = xz * 1.48;
    vec2 id = floor(p);
    vec2 f = fract(p) - 0.5;
    vec2 p2 = fract(id * vec2(0.1031, 0.1030));
    p2 += dot(p2, p2.yx + 33.33);
    float h = fract((p2.x + p2.y) * p2.x);
    float phase = fract(t * 1.95 + h * 6.2831853);
    float dSq = dot(f, f);
    float invD = (dSq > 1e-8) ? inversesqrt(dSq) : 0.0;
    float d = dSq * invD;
    float ring = smoothstep(0.085, 0.0, abs(d - phase * 0.48)) * (1.0 - phase);
    return vec3(ring, (f * invD) * ring);
}

void EvaluateObstacleWake(vec4 obs, vec2 worldXZ, vec2 flowDir, float flowSpeed, float time,
                          inout vec2 ioSlope)
{
    if (obs.z <= 0.01) return;
    vec2 toFrag = worldXZ - obs.xy;
    float d2 = dot(toFrag, toFrag);
    float obsRad = max(obs.z, 0.25);
    float maxReach = obsRad * 3.2;
    if (d2 >= maxReach * maxReach || d2 < 1e-6) return;

    float d = sqrt(d2);
    float invObsRad = 1.0 / obsRad;
    float alongFlow = dot(toFrag, flowDir); // negative = upstream, positive = downstream
    vec2 perpFlow = vec2(-flowDir.y, flowDir.x);
    float signedAcross = dot(toFrag, perpFlow);
    float acrossFlow = abs(signedAcross);
    float sideSign = (signedAcross >= 0.0) ? 1.0 : -1.0;
    float strength = clamp(obs.w, 0.35, 1.0);
    float slopeGate = smoothstep(0.08, 0.45, flowSpeed);
    vec2 flankOutward = perpFlow * sideSign;

    // 1. Upstream Bow Cushion
    if (alongFlow < 0.15 && alongFlow > -obsRad * 1.5) {
        float bowReach = length(vec2(max(-alongFlow, 0.0) * 1.25, acrossFlow));
        float bowCushion = exp(-bowReach * 2.4 * invObsRad) * smoothstep(obsRad * 0.5, obsRad * 1.05, d);
        ioSlope -= flowDir * (bowCushion * 0.14 * strength * slopeGate);
    }

    // 2. Lateral Stream Acceleration
    if (abs(alongFlow) < obsRad * 1.1 && acrossFlow < obsRad * 1.8) {
        float flank = smoothstep(obsRad * 0.75, obsRad * 1.05, d) * (1.0 - smoothstep(obsRad * 1.05, obsRad * 1.75, d));
        ioSlope += (flankOutward * 0.85 + flowDir * 0.35) * (flank * 0.12 * strength * slopeGate);
    }

    // 3. Downstream Directional Kelvin V-Wake
    if (alongFlow > 0.05 && alongFlow < obsRad * 3.0) {
        float vWidth = alongFlow * 0.38 + obsRad * 0.45;
        float vDist = abs(acrossFlow - vWidth);
        float vFade = 1.0 - smoothstep(obsRad * 0.3, obsRad * 2.9, alongFlow);
        float vOsc = cos(alongFlow * 9.5 - time * 5.5) * 0.5 + 0.5;
        float kelvinWake = exp(-vDist * 3.6 * invObsRad) * vOsc * vFade;

        // Pre-normalized combination of orthonormal (flankOutward, flowDir): 1/sqrt(0.85^2 + 0.35^2) = 1.0878566
        vec2 wakeNormal = flankOutward * 0.9246781 - flowDir * 0.3807498;
        ioSlope += wakeNormal * (kelvinWake * 0.14 * strength * slopeGate);
    }
}

void main()
{
    // Uniform screen-space derivatives computed before any branch or discard (Vulkan/SPIR-V compliant)
    vec2 xzDx = dFdx(fragWorldXZ);
    vec2 xzDy = dFdy(fragWorldXZ);
    vec2 lakeDx = dFdx(fragLakeCoord) * 0.5;
    vec2 lakeDy = dFdy(fragLakeCoord) * 0.5;

    float t = mod(u_time * u_waveSpeed, 6283.185307);
    float oceanMode = clamp(u_oceanMode, 0.0, 1.0);
    float surfWeight = clamp(u_surfStrength, 0.0, 1.0);
    float horizonWeight = clamp(u_horizonFade, 0.0, 1.0);
    float reflectScale = clamp(u_reflectScale, 0.0, 1.5);
    bool oceanWaves = (oceanMode > 0.5);
    bool hasShoreSdf = (u_shoreFieldIsSdf > 0.5);
    bool coastalSurf = (surfWeight > 0.001 && hasShoreSdf);

    // Skip wave evaluation off the water, but keep the quad alive until
    // the specular AA derivatives have been computed at the water edge.
    bool outsideWater = false;
    float terrainShoreEdgeFade = 1.0;
    float terrainMeniscusDepth = fragWaterDepth;
    if (u_waterShape == 3 && fragWaterDepth < 0.28) {
        float edgeMacro = textureGrad(texture0, fragWorldXZ * 0.14 + vec2(1.7, 3.1), xzDx * 0.14, xzDy * 0.14).r;
        float edgeMed   = textureGrad(texture0, fragWorldXZ * 0.65 - vec2(2.4, 1.3), xzDx * 0.65, xzDy * 0.65).r;
        float edgeMicro = textureGrad(texture0, fragWorldXZ * 2.40 - vec2(4.2, 0.9), xzDx * 2.40, xzDy * 2.40).r;
        float shoreWarp = (edgeMacro - 0.5) * 0.085 + (edgeMed - 0.5) * 0.028 + (edgeMicro - 0.5) * 0.012 + 0.012;
        terrainMeniscusDepth = max(fragWaterDepth - shoreWarp, 0.0);
        terrainShoreEdgeFade = smoothstep(0.002, 0.16, terrainMeniscusDepth);
        outsideWater = outsideWater || (terrainShoreEdgeFade < 0.002);
    }

    // Local current from DEM-bound SWE velocity field (when flowFieldTex holds velocity, not shore SDF)
    vec2 flowVel = u_flowVelocity;
    if (u_flowFieldEnabled > 0 && !hasShoreSdf && u_waterShape == 3) {
        vec2 fEdge = smoothstep(vec2(0.68), vec2(0.92), abs(fragLakeCoord));
        float flowGridFade = (1.0 - fEdge.x) * (1.0 - fEdge.y);
        if (flowGridFade > 0.001) {
            vec4 fl = textureGrad(u_flowFieldTex, fragLakeCoord * 0.5 + 0.5, lakeDx, lakeDy);
            vec2 simV = (fl.rg - 0.5) * 4.0;
            float simSp = length(simV);
            float w = flowGridFade * smoothstep(0.02, 0.10, simSp) * smoothstep(0.2, 0.8, fl.a);
            vec2 simFlow = simV * 3.0;
            float m = length(simFlow);
            simFlow *= clamp(m, 0.15, 1.5) / max(m, 1e-4);
            flowVel = mix(u_flowVelocity, simFlow, w);
        }
    }

    // Continuous analytical radial bathymetry and shoreline damping
    float radial = 0.0;
    float shoreFade = fragShoreFade;
    float radialEdgeFade = 1.0;
    if (u_waterShape == 0) {
        vec2 delta = (fragWorldXZ - u_modelPos.xz) / max(u_lakeRadii, vec2(0.001));
        float angle = dot(delta, delta) > 1e-16 ? atan(delta.y, delta.x) : 0.0;
        float seedPhase = float(u_lakeSeed & 1023) * 0.0173;
        float shorelineNoise = sin(angle * 2.0 + seedPhase) * 0.095
                             + cos(angle * 3.0 - seedPhase * 0.70) * 0.065
                             + sin(angle * 5.0 + 1.2) * 0.038
                             + sin(angle * 11.0 - seedPhase * 0.40) * 0.018;
        radial = clamp(length(delta) / max(1.0 + shorelineNoise, 0.001), 0.0, 1.0);
        if (radial > 0.84) {
            float shoreNoise = textureGrad(texture0, fragWorldXZ * 0.72, xzDx * 0.72, xzDy * 0.72).r;
            float shoreFine  = textureGrad(texture0, fragWorldXZ * 2.1,  xzDx * 2.1,  xzDy * 2.1).r;
            float shoreBreakup = (shoreNoise - 0.5) * 0.045 + (shoreFine - 0.5) * 0.012;
            radialEdgeFade = 1.0 - smoothstep(0.91 + shoreBreakup, 1.0, radial);
            outsideWater = outsideWater || (radialEdgeFade < 0.002);
        }
        shoreFade = 1.0 - smoothstep(0.75, 0.98, radial);
    }

    // ── 1. WAVE NORMALS & MULTI-PHASE FLOW ───────────────────────────────────
    vec3 viewVec = u_viewPos - fragPosition;
    float distSq = dot(viewVec, viewVec);
    float invDist = inversesqrt(max(distSq, 1e-8));
    float distToCam = distSq * invDist;
    vec3 viewDir = viewVec * invDist;

    float detailDistFade = 1.0 / (1.0 + distSq * mix(0.0038, 0.00018, oceanMode));
    float dualDetailFade = 1.0 - smoothstep(mix(256.0, 1600.0, oceanMode),
                                            mix(576.0, 6400.0, oceanMode), distSq);

    float effFlowLenSq = dot(flowVel, flowVel);
    vec2 normFlowDir = (effFlowLenSq > 1e-6) ? (flowVel * inversesqrt(effFlowLenSq)) : vec2(0.55, 0.83);
    vec2 perpFlow = vec2(-normFlowDir.y, normFlowDir.x);
    float flowSpeed = sqrt(effFlowLenSq);

    vec2 slope = vec2(0.0);
    float waveFacet = 0.0;
    float oceanShoreDist = 24.0;
    float fineOceanShore = 0.0;
    vec2 oceanShoreDir = vec2(0.0);
    float oceanSurfCrest = 0.0;

    if (hasShoreSdf && u_flowFieldEnabled > 0) {
        float owShoreScale = max(1.0, u_lakeRadii.x * (1.0 / 420.0));
        vec4 shoreData = textureGrad(u_flowFieldTex, fragLakeCoord * 0.5 + 0.5, lakeDx, lakeDy);
        outsideWater = outsideWater || (shoreData.b <= 0.0015);
        float shoreResolution = max(float(textureSize(u_flowFieldTex, 0).x), 1.0);
        fineOceanShore = step(1024.0, shoreResolution);
        float cellCorrection = mix(1.2, 0.45, fineOceanShore) * owShoreScale * (512.0 / shoreResolution);
        oceanShoreDist = max(0.0, shoreData.b * (24.0 * owShoreScale) - cellCorrection);
        vec2 rawToShore = shoreData.rg * 2.0 - 1.0;
        float sLenSq = dot(rawToShore, rawToShore);
        oceanShoreDir = (sLenSq > 0.0025) ? (rawToShore * inversesqrt(sLenSq)) : vec2(0.0);
    }

    float silkWaveFalloff = 1.0 - smoothstep(14.0, 56.0, distToCam);
    vec2 interactSlope = vec2(0.0);
    float sweHeight = 0.0;
    float waveCurvature = 0.0;
    float wakeCrestHighlight = 0.0;
    float dynamicWakeFoam = 0.0;
    float rippleCrestGlow = 0.0;
    float rippleBoilFoam = 0.0;
    vec3 wB = vec3(0.0);
    vec4 wBRaw = vec4(0.0);
    vec2 silkWave = vec2(0.0);
    if (!outsideWater) {
        // Dual-layer domain-warped multi-octave wave normal/height (Thuy-Long-Tram WebGL2 lake)
        vec2 waveWind = vec2(cos(t * 0.42), sin(t * 0.42));
        vec2 wUvA0 = fragWorldXZ * vec2(0.25, 0.095) + fract(waveWind * 0.056);
        vec2 wUvB0 = fragWorldXZ * vec2(0.61, 0.25) - fract(waveWind * 0.17);
        vec2 wDxA = xzDx * vec2(0.25, 0.095), wDyA = xzDy * vec2(0.25, 0.095);
        vec2 wDxB = xzDx * vec2(0.61, 0.25),  wDyB = xzDy * vec2(0.61, 0.25);
        vec3 wA;
        if (effFlowLenSq > 1e-4) {
            // Two-phase flow advection (as the WebGL river does): each wave layer is scrolled along the
            // current by two sawtooth offsets half a cycle apart and cross-faded where each one is
            // mid-cycle. The old single fract() offset snapped the whole pattern back once per cycle.
            float flowPh = t * 0.18 + dot(fragWorldXZ, vec2(0.041, -0.056));
            float fa = fract(flowPh), fb = fract(flowPh + 0.5);
            float fw = abs(2.0 * fa - 1.0);
            float fwBoost = 1.0 + fw * (1.0 - fw) * 1.25;   // restores contrast lost mid-blend
            vec2 offA = -flowVel * (fa - 0.5) * 0.30;
            vec2 offB = -flowVel * (fb - 0.5) * 0.30;
            vec3 a0 = textureGrad(u_waveNormalTex, wUvA0 + offA, wDxA, wDyA).xyz - 0.5;
            vec3 a1 = textureGrad(u_waveNormalTex, wUvA0 + offB + vec2(0.46, 0.375), wDxA, wDyA).xyz - 0.5;
            wA = mix(a0, a1, fw) * fwBoost;
            vec2 warpB = 0.047 * wA.xy;
            vec4 b0 = textureGrad(u_waveNormalTex, wUvB0 + offA * 1.65 + warpB, wDxB, wDyB);
            vec4 b1 = textureGrad(u_waveNormalTex, wUvB0 + offB * 1.65 + warpB + vec2(0.21, 0.58), wDxB, wDyB);
            wBRaw = mix(b0, b1, fw);
            wB = (wBRaw.xyz - 0.5) * fwBoost;
        } else {
            wA = textureGrad(u_waveNormalTex, wUvA0, wDxA, wDyA).xyz - 0.5;
            wBRaw = textureGrad(u_waveNormalTex, wUvB0 + 0.047 * wA.xy, wDxB, wDyB);
            wB = wBRaw.xyz - 0.5;
        }
        silkWave = wA.xy * 0.68 + wB.xy * 0.48;
        float silkWaveH = wA.z + 0.56 * wB.z;

        if (oceanWaves) {
            // Smooth ocean capillary ripples (wrapped time offsets avoid long-session float UV drift)
            vec2 cUV1 = fragWorldXZ * 0.135 + fract(vec2(-t * 0.052, t * 0.036));
            float cH1 = textureGrad(texture0, cUV1, xzDx * 0.135, xzDy * 0.135).r;
            vec2 g1 = vec2(
                textureGrad(texture0, cUV1 + vec2(0.035, 0.0), xzDx * 0.135, xzDy * 0.135).r - cH1,
                textureGrad(texture0, cUV1 + vec2(0.0, 0.035), xzDx * 0.135, xzDy * 0.135).r - cH1
            ) * 1.9;
            vec2 gerstnerSlope = -fragOceanNormal.xz / max(fragOceanNormal.y, 0.25);
            slope = gerstnerSlope * 0.90 + g1 * (0.65 * detailDistFade);

            if (coastalSurf && oceanShoreDist < 16.0 && dot(oceanShoreDir, oceanShoreDir) > 0.01) {
                vec2 cUV0 = fragWorldXZ * 0.042 + fract(vec2(t * 0.034, -t * 0.021));
                float cH0 = textureGrad(texture0, cUV0, xzDx * 0.042, xzDy * 0.042).r;
                float surfZone = 1.0 - smoothstep(3.0, 15.0, oceanShoreDist);
                float surfWarp = (cH0 - 0.5) * 2.4 + sin(fragWorldXZ.x * 0.14 + fragWorldXZ.y * 0.11) * 1.0;
                float surfPhase = oceanShoreDist * 0.82 - t * 1.65 + surfWarp;
                float w01 = clamp(sin(surfPhase) * 0.5 + 0.5, 0.0, 1.0);
                float wSurf = (w01 * w01) * sqrt(w01); // NaN-safe x^2.5 replacing pow(x, 2.4)
                oceanSurfCrest = clamp(wSurf * surfZone + fragOceanCrest * 0.72, 0.0, 1.6) * surfWeight;
                slope += oceanShoreDir * (cos(surfPhase) * 0.28 * surfZone * surfWeight);
            } else {
                oceanSurfCrest = clamp(fragOceanCrest * 0.85, 0.0, 1.4) * surfWeight;
            }
            waveFacet = clamp(oceanSurfCrest * 0.65, 0.0, 1.0);
        } else {
            // 3 multi-directional frequency octaves (broad slow swell, angled mid chop, distance-faded capillary ripple)
            // breaking up repetitive parallel stripes so the river reads as liquid glass instead of a tiled surface.
            const float nearEndSq = 900.0;
            if (distSq < nearEndSq) {
                vec2 d0 = normFlowDir * 0.9135455 + perpFlow * 0.4067366; // +24 deg broad swell
                vec2 d1 = normFlowDir * 0.8290376 - perpFlow * 0.5591929; // -34 deg cross mid-wave
                vec2 warp = vec2(sin(fragWorldXZ.y * 0.28 + t * 0.36), cos(fragWorldXZ.x * 0.26 - t * 0.31)) * 0.55;
                vec2 pw = fragWorldXZ + warp;
                vec2 d2 = normFlowDir * 0.5591929 + perpFlow * 0.8290376; // +56 deg angled fine ripple
                float fineFade = 1.0 - smoothstep(144.0, 625.0, distSq);
                vec3 pWave = vec3(
                    dot(pw, d0) * (u_waveScale * 0.62) - t * 1.45,
                    dot(pw, d1) * (u_waveScale * 1.28) - t * 2.35,
                    dot(pw, d2) * (u_waveScale * 2.15) - t * 3.40
                );
                vec3 cosP = cos(pWave);
                vec3 sinP = sin(pWave);
                waveFacet = sinP.x * 0.50 + sinP.y * 0.34 + sinP.z * (0.16 * fineFade);
                slope = (d0 * (cosP.x * 0.34) + d1 * (cosP.y * 0.30) + d2 * (cosP.z * 0.16 * fineFade))
                      * (u_waveScale * u_waveHeight * 1.25 * shoreFade);
            }
            // Smooth transition into non-repeating multi-scale noise wind-lanes & river swells (24m..2000m)
            // eliminating both the periodic 2-sine dot grid AND harsh specular blotches across wide rivers.
            // Finish the blend before the analytic wave contribution disappears at 30 m.
            float farWaveMix = smoothstep(576.0, nearEndSq, distSq);
            if (farWaveMix > 0.0) {
                vec2 windDrift0 = fract(normFlowDir * (-t * 0.011) + perpFlow * (t * 0.005));
                vec2 uvBroad = fragWorldXZ * 0.016 + windDrift0;
                float nBroad  = textureGrad(texture0, uvBroad, xzDx * 0.016, xzDy * 0.016).r;
                float nBroadX = textureGrad(texture0, uvBroad + vec2(0.06, 0.0), xzDx * 0.016, xzDy * 0.016).r - nBroad;
                float nBroadZ = textureGrad(texture0, uvBroad + vec2(0.0, 0.06), xzDx * 0.016, xzDy * 0.016).r - nBroad;
                float midFade = 1.0 - smoothstep(1600.0, 20000.0, distSq);
                float nMid = 0.5, nMidX = 0.0, nMidZ = 0.0;
                if (midFade > 0.0) {
                    vec2 windDrift1 = fract(normFlowDir * (-t * 0.020) - perpFlow * (t * 0.009));
                    vec2 uvMid   = fragWorldXZ * 0.048 + windDrift1;
                    nMid    = textureGrad(texture0, uvMid, xzDx * 0.048, xzDy * 0.048).r;
                    nMidX   = textureGrad(texture0, uvMid + vec2(0.06, 0.0), xzDx * 0.048, xzDy * 0.048).r - nMid;
                    nMidZ   = textureGrad(texture0, uvMid + vec2(0.0, 0.06), xzDx * 0.048, xzDy * 0.048).r - nMid;
                }
                float breezeCatspaw = smoothstep(0.24, 0.78, nBroad);
                vec2 broadSlope = vec2(nBroadX, nBroadZ) * (0.36 + 0.44 * breezeCatspaw);
                vec2 midSlope   = vec2(nMidX, nMidZ) * (0.42 * midFade * (0.40 + 0.60 * breezeCatspaw));
                vec2 farSlope = (broadSlope + midSlope) * (clamp(u_waveHeight * 7.2, 0.07, 0.26) * shoreFade);
                float farFacet = ((nBroad - 0.5) * 0.45 + (nMid - 0.5) * 0.30 * midFade) * 0.55;
                slope = mix(slope, farSlope, farWaveMix);
                waveFacet = mix(waveFacet, farFacet, farWaveMix);
            }

            if (distSq < 625.0 && (u_detailStrength * shoreFade * detailDistFade) >= 0.010) {
                const vec2 eps = vec2(0.065, 0.0);
                float detScale = u_detailScale * 0.62;
                vec2 detDx0 = xzDx * detScale;
                vec2 detDy0 = xzDy * detScale;
                vec2 detailSlope;

                if (effFlowLenSq > 0.000025) {
                    float flowProgress = mod(u_time, 3600.0) * 0.38;
                    float phase0 = fract(flowProgress);
                    float phase1 = fract(flowProgress + 0.5);
                    float flowWeight = abs(2.0 * phase0 - 1.0);

                    vec2 baseUV = fragWorldXZ * detScale;
                    vec2 flowAdvect = flowVel * 1.25;
                    vec2 uv0 = baseUV - flowAdvect * phase0;
                    float n0 = textureGrad(texture0, uv0, detDx0, detDy0).r;
                    vec2 s0 = vec2(textureGrad(texture0, uv0 + eps.xy, detDx0, detDy0).r,
                                   textureGrad(texture0, uv0 + eps.yx, detDx0, detDy0).r) - n0;

                    if (distSq < 100.0) {
                        vec2 uv1 = baseUV - flowAdvect * phase1 + vec2(3.7, 5.1);
                        float n1 = textureGrad(texture0, uv1, detDx0, detDy0).r;
                        vec2 s1 = vec2(textureGrad(texture0, uv1 + eps.xy, detDx0, detDy0).r,
                                       textureGrad(texture0, uv1 + eps.yx, detDx0, detDy0).r) - n1;
                        detailSlope = mix(s0, s1, flowWeight * dualDetailFade);
                    } else {
                        detailSlope = s0;
                    }
                } else {
                    vec2 detailUv0 = fragWorldXZ * detScale + fract(vec2(t * 0.011, -t * 0.007));
                    float d0_val = textureGrad(texture0, detailUv0, detDx0, detDy0).r;
                    detailSlope = vec2(textureGrad(texture0, detailUv0 + eps.xy, detDx0, detDy0).r,
                                       textureGrad(texture0, detailUv0 + eps.yx, detDx0, detDy0).r) - d0_val;
                }
                float nearDetFade = 1.0 - smoothstep(100.0, 625.0, distSq);
                slope += detailSlope * (u_detailStrength * 0.24 * shoreFade * detailDistFade * nearDetFade);
            }

            // Layer organic multi-octave wave-normal silk ripples on top of directional wave trains
            float silkStrength = clamp(0.065 + u_waveHeight * 2.2 + u_detailStrength * 0.14, 0.05, 0.24);
            slope += silkWave * (silkStrength * shoreFade * (0.28 + 0.72 * silkWaveFalloff));
            waveFacet = clamp(waveFacet + silkWaveH * (0.22 * silkWaveFalloff * shoreFade), -1.0, 1.0);
        }

        // Real 2D Shallow-Water Equation (SWE) wave heightfield sampling (slopes, height, advected foam)

        if (u_waveFieldEnabled > 0) {
            bool isGlobalSwe = (u_sweBounds.z > 0.0001);
            vec2 sweRel = isGlobalSwe ? ((fragWorldXZ - u_sweBounds.xy) * u_sweBounds.zw) : fragLakeCoord;
            vec2 waveUv = sweRel * 0.5 + 0.5;
            vec2 wUvDx = isGlobalSwe ? (xzDx * (u_sweBounds.zw * 0.5)) : lakeDx;
            vec2 wUvDy = isGlobalSwe ? (xzDy * (u_sweBounds.zw * 0.5)) : lakeDy;
            float gridFade = 1.0;
            if (isGlobalSwe) {
                float mRel = max(abs(sweRel.x), abs(sweRel.y));
                gridFade = 1.0 - smoothstep(0.76, 0.98, mRel);
            } else if (u_waterShape == 3) {
                vec2 edge = smoothstep(vec2(0.68), vec2(0.92), abs(fragLakeCoord));
                gridFade = (1.0 - edge.x) * (1.0 - edge.y);
            }
            if (gridFade > 0.001) {
                // C1-continuous (smoothstep-weighted) bilinear fetch: plain bilinear on the 128x128
                // 8-bit wake grid has slope kinks at every texel edge, which read as a faceted diamond
                // lattice in ripple normals at close range. Easing the fractional coordinate keeps the
                // same single fetch while making slope continuous across texels.
                vec2 waveTexel = waveUv * vec2(float(WATER_FIELD_SIZE_F)) + 0.5;
                vec2 waveCell = floor(waveTexel);
                vec2 waveFrac = waveTexel - waveCell;
                waveFrac = waveFrac * waveFrac * (3.0 - 2.0 * waveFrac);
                vec2 waveUvSmooth = (waveCell + waveFrac - 0.5) / float(WATER_FIELD_SIZE_F);
                vec4 waveField = textureGrad(u_waveFieldTex, waveUvSmooth, wUvDx, wUvDy);
                vec2 waveDev = waveField.rg - vec2(128.0 / 255.0);
                float devLen = length(waveDev);
                // Lower dead-zone so fading wake tails dissolve smoothly instead of popping out.
                float waveGate = smoothstep(0.0025, 0.016, devLen);
                // Physical dh/dx, dh/dz slopes decoded directly from the 2D SWE heightfield
                float slopeScale = isGlobalSwe ? 2.38 : 1.65;
                interactSlope += waveDev * (slopeScale * gridFade * waveGate);
                float hVal = (waveField.b - (128.0 / 255.0)) * (isGlobalSwe ? 0.645 : 0.25);
                sweHeight = hVal * gridFade;
                float waveCrest = max(0.0, sweHeight);
                if (waveCrest > 0.006) {
                    wakeCrestHighlight = max(wakeCrestHighlight, min(1.0, waveCrest * 5.2));
                    waveCurvature = clamp(sweHeight * 3.8, -0.20, 0.25);
                }
                float simFoam = smoothstep(0.10, 0.85, waveField.a) * 0.62 * gridFade;
                if (simFoam > 0.005) {
                    dynamicWakeFoam = max(dynamicWakeFoam, simFoam);
                }
            }
        }

        // Evaluate analytical multi-crest expanding ripple trains (u_rippleRings[0..7])
        for (int r = 0; r < 8; r++) {
            vec4 ring = u_rippleRings[r];
            vec4 rParam = u_rippleParams[r];
            if (ring.z > 0.05 && rParam.x > 0.001) {
                vec2 toRing = fragWorldXZ - ring.xy;
                float rDistSq = dot(toRing, toRing);
                float maxR = ring.z + 0.85;
                if (rDistSq < maxR * maxR && rDistSq > 1e-6) {
                    float invR = inversesqrt(rDistSq);
                    float rDist = rDistSq * invR;
                    vec2 radDir = toRing * invR;
                    float wl = max(rParam.y, 0.24);
                    float curRad = ring.w;
                    float amp = clamp(rParam.x, 0.0, 1.6);
                    // Organic wave-height warp breaks rigid geometric circles
                    float warpedR = rDist + 0.068 * wB.z + 0.042 * wA.z;
                    float r0 = WaterGaussianRing(warpedR, curRad, wl * 0.26);
                    float r1 = 0.60 * WaterGaussianRing(warpedR, curRad - wl * 0.58, wl * 0.16);
                    float r2 = 0.30 * WaterGaussianRing(warpedR, curRad - wl * 1.38, wl * 0.36);
                    float multiRing = r0 + r1 + r2;
                    float rippleAge = curRad / max(rParam.z, 0.5);
                    float dispersive = 0.18 * sin(16.0 * warpedR - 36.0 * rippleAge)
                                     * exp(-abs(warpedR - curRad) * 1.15);
                    float edgeFade = 1.0 - smoothstep(ring.z * 0.72, maxR, rDist);
                    float ringEnergy = multiRing * amp * edgeFade;
                    interactSlope += radDir * ((ringEnergy * 0.34 + dispersive * amp * edgeFade * 0.24));
                    wakeCrestHighlight = max(wakeCrestHighlight, ringEnergy * 0.65);
                    rippleCrestGlow += ringEnergy * (0.34 + 0.48 * wA.z + 0.58 * wB.z);
                    float boil = max(0.0, silkWaveH - 0.10) * amp * exp(-warpedR * 0.52) * edgeFade;
                    rippleBoilFoam = max(rippleBoilFoam, boil * 0.75);
                    dynamicWakeFoam = max(dynamicWakeFoam, clamp(ringEnergy * 0.52 + boil * 0.65, 0.0, 0.90));
                }
            }
        }

        // Rain splash rings (2nd octave only within 20m)
        if (u_rain > 0.01 && distSq < 1600.0) {
            float rainFade = (1.0 - smoothstep(400.0, 1600.0, distSq)) * min(1.25, u_rain);
            if (rainFade > 0.01) {
                float rt = mod(u_time, 3600.0);
                vec3 r0 = RainSplash(fragWorldXZ, rt);
                vec3 r1 = (distSq < 400.0) ? RainSplash(fragWorldXZ * 1.38 + vec2(7.3, 2.9), rt * 1.15) : vec3(0.0);
                interactSlope += (r0.yz + r1.yz) * (0.24 * rainFade);
                dynamicWakeFoam = max(dynamicWakeFoam, (r0.x + r1.x) * 0.22 * rainFade);
            }
        }

        // Evaluate river stone obstacles within 22m
        if (distSq < 484.0 && u_obstacle0.z > 0.01) {
            EvaluateObstacleWake(u_obstacle0, fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
            EvaluateObstacleWake(u_obstacle1, fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
            EvaluateObstacleWake(u_obstacle2, fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
            EvaluateObstacleWake(u_obstacle3, fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
            EvaluateObstacleWake(u_obstacle4, fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
            EvaluateObstacleWake(u_obstacle5, fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
            if (u_obstacle6.z > 0.01) {
                EvaluateObstacleWake(u_obstacle6,  fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
                EvaluateObstacleWake(u_obstacle7,  fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
                EvaluateObstacleWake(u_obstacle8,  fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
                EvaluateObstacleWake(u_obstacle9,  fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
                EvaluateObstacleWake(u_obstacle10, fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
                EvaluateObstacleWake(u_obstacle11, fragWorldXZ, normFlowDir, flowSpeed, t, interactSlope);
            }
        }
    }

    // Player/entity water wakes now come 100% from the physical 2D SWE heightfield above
    // (zero fake analytical V-wake cones or geometric contact donuts). Retain submerged for contact shadow only.
    float submerged = (u_waterSubmerged > 0.0) ? u_waterSubmerged : u_waterInteractor.y;

    // Soft-clamp accumulated interaction slope to prevent normal inversion
    float iSlopeLenSq = dot(interactSlope, interactSlope);
    if (iSlopeLenSq > 0.36) {
        interactSlope *= 0.60 * inversesqrt(iSlopeLenSq);
        iSlopeLenSq = 0.36;
    }

    slope += interactSlope * shoreFade;
    float slopeLenSq = dot(slope, slope);
    vec3 normal = vec3(-slope.x, 1.0, -slope.y) * inversesqrt(1.0 + slopeLenSq);
    if ((u_gfxDebugFlags & 4) != 0) {
        normal = vec3(0.0, 1.0, 0.0);
        slopeLenSq = 0.0;
    }

    float waterNormVar = SpecAA_NormalVariance(normal, 0.45, 0.35);
    if (outsideWater) {
        finalColor = vec4(0.0);
        return;
    }

    // ── 2. DEPTH & BATHYMETRY ESTIMATION ─────────────────────────────────────
    float waterDepth = 0.0;
    bool hasValidDepth = false;

    if (hasShoreSdf) {
        waterDepth = mix(0.18, u_maxDepth, smoothstep(0.0, 14.0, oceanShoreDist));
        hasValidDepth = true;
    } else if (u_waterShape == 3) {
        waterDepth = max(0.0, fragWaterDepth);
        hasValidDepth = true;
    } else if (u_waterShape == 0) {
        float rad16 = radial * mix(1.0, radial, 0.6);
        waterDepth = u_maxDepth * (1.0 - rad16) + 0.015;
        hasValidDepth = true;
    } else if (u_uniformDepth > 0.0) {
        waterDepth = u_uniformDepth;
        hasValidDepth = true;
    }

    // Hardware scene depth buffer refinement (never used for SDF, radial, terrain, or uniform-depth paddies)
    if (!hasShoreSdf && !oceanWaves && !(u_uniformDepth > 0.0) &&
        u_waterShape != 0 && u_waterShape != 3 &&
        u_hasDepthTex > 0 && u_resolution.x > 1.0 && u_resolution.y > 1.0) {
        vec2 screenUV = gl_FragCoord.xy / u_resolution;
        float sceneLinear = textureLod(u_cameraDepthTex, screenUV, 0.0).r;
        float ndc = gl_FragCoord.z * 2.0 - 1.0;
        float fragLinear = 2000.0 / max(1001.0 - ndc * 999.0, 0.001);

        if (sceneLinear > 1.01 && sceneLinear >= fragLinear - 0.04) {
            float hwDepth = clamp(sceneLinear - fragLinear, 0.0, u_maxDepth);
            waterDepth = hasValidDepth ? min(waterDepth, hwDepth) : hwDepth;
            hasValidDepth = true;
        }
    }

    if (!hasValidDepth) {
        if (u_waterShape == 1) {
            float edgeDist = min(1.0 - abs(fragLakeCoord.x), 1.0 - abs(fragLakeCoord.y));
            waterDepth = clamp(smoothstep(0.0, 0.35, edgeDist) * u_maxDepth, 0.0, u_maxDepth);
        } else if (u_waterShape == 2) {
            float channelDist = clamp(1.0 - abs(fragLakeCoord.y), 0.0, 1.0);
            waterDepth = clamp(sin(channelDist * 1.5707963) * u_maxDepth, 0.0, u_maxDepth);
        }
    }

    // ── 3. OPTICAL BEER-LAMBERT TRANSMITTANCE, SHADOWS & WATER COLUMN ────────
    float lLenSq = dot(u_lightDir, u_lightDir);
    vec3 L = (lLenSq > 1e-8) ? (u_lightDir * inversesqrt(lLenSq)) : vec3(0.0, 1.0, 0.0);
    float zenithDamp = 1.0 / (1.0 + max(L.y - 0.36, 0.0) * 0.85);
    vec3 effectiveLight = u_lightColor * zenithDamp;
    float bankShadow = 0.0;
    if (u_reflectionUV.z > 0.0 && L.y > 0.0) {
        vec2 shadowUV = (fragWorldXZ - u_reflectionUV.xy) * u_reflectionUV.zw;
        if (all(greaterThan(shadowUV, vec2(0.0))) && all(lessThan(shadowUV, vec2(1.0))))
            bankShadow = textureLod(u_flowFieldTex, shadowUV, 0.0).a;
        effectiveLight *= 1.0 - 0.81 * bankShadow;
    }

    // Real directional dynamic + static shadow maps projected onto the rippling water surface
    float waterDirShadow = 1.0;
    if ((u_shadowEnabled > 0.5 || u_staticShadowEnabled > 0.5) && distSq < 25600.0) {
        vec3 shadowSamplePos = fragPosition + vec3(normal.x, 0.0, normal.z) * clamp(waterDepth * 0.14, 0.02, 0.12);
        vec4 dynLS = (u_shadowEnabled > 0.5) ? (u_lightVP * vec4(shadowSamplePos, 1.0)) : vec4(0.0);
        vec4 statLS = (u_staticShadowEnabled > 0.5) ? (u_staticLightVP * vec4(shadowSamplePos, 1.0)) : vec4(0.0);
        waterDirShadow = MapShadowFoliageVisibilityLS(dynLS, statLS, vec3(0.0, 1.0, 0.0), L, distSq);
    }

    // Soft elliptical contact shadows under wading/hovering actors and active VFX (WebGL2 shade())
    float waterContactShadow = 0.0;
    if (u_waterRadius > 0.01 && submerged > 0.01) {
        vec2 toActor = fragWorldXZ - u_waterInteractor.xz;
        float rad = max(u_waterRadius, 0.35);
        waterContactShadow += 0.52 * clamp(submerged, 0.0, 1.0) * WaterContactSpot(toActor, vec2(rad * 1.15, rad * 1.45));
    }
    for (int s = 0; s < 4; s++) {
        vec4 sp = u_waterShadowSpots[s];
        if (sp.z > 0.01 && sp.w > 0.001) {
            waterContactShadow += sp.w * WaterContactSpot(fragWorldXZ - sp.xy, vec2(sp.z, sp.z * 1.18));
        }
    }
    waterContactShadow = min(1.0, waterContactShadow);

    // Directional shadow suppresses direct sunlight (glint, caustics, SSS); contact shadow grounds close objects
    effectiveLight *= waterDirShadow;
    float waterSurfaceShade = mix(0.68, 1.0, waterDirShadow) * (1.0 - 0.56 * waterContactShadow);

    float lightPeak = max(max(effectiveLight.r, effectiveLight.g), effectiveLight.b);
    if (lightPeak > 1.35) {
        effectiveLight *= (1.35 + (lightPeak - 1.35) * 0.35) / lightPeak;
    }

    float NdotV = max(dot(normal, viewDir), 0.001);

    // 3D Snell refraction raycast path
    vec3 nRefRaw = vec3(normal.x * 0.54, 1.0, normal.z * 0.54);
    vec3 N_refract = nRefRaw * inversesqrt(dot(nRefRaw, nRefRaw));
    vec3 R_refract = refract(-viewDir, N_refract, 0.75);
    if (dot(R_refract, R_refract) < 0.01) R_refract = -viewDir;
    float raySlant = max(0.35, -R_refract.y);
    float opticalPath = clamp(waterDepth / raySlant, 0.01, 5.0);

    vec3 absorptionCoeff = max(u_absorption * 0.62, vec3(0.30, 0.095, 0.055));
    vec3 transmittance = exp(-absorptionCoeff * opticalPath);

    // ── 4. WATER CAUSTICS (Strictly Shallow Refracted Photon Focusing) ───────
    float depthFadeCaustic = smoothstep(0.012, 0.14, waterDepth) * (1.0 - smoothstep(0.55, 1.35, waterDepth));
    vec3 causticLight = vec3(0.0);
    float inlandCausticWeight = 1.0 - surfWeight;
    if (inlandCausticWeight > 0.001 && distSq < 324.0 && depthFadeCaustic * u_causticsStrength > 0.001) {
        vec2 causticRefract = normal.xz * clamp(waterDepth * 0.25, 0.015, 0.18);
        vec2 causticBase = fragWorldXZ + causticRefract - normFlowDir * (t * 0.42);
        float cScale0 = u_causticsScale * 0.30;
        float cScale1 = u_causticsScale * 0.43;
        vec2 causticUv0 = causticBase * cScale0 + fract(vec2(t * 0.022, t * 0.016));
        vec2 causticUv1 = causticBase * cScale1 + fract(vec2(-t * 0.018, t * 0.028)) + vec2(2.3, 3.7);
        float c0 = textureGrad(u_causticTex, causticUv0, xzDx * cScale0, xzDy * cScale0).r;
        float c1 = textureGrad(u_causticTex, causticUv1, xzDx * cScale1, xzDy * cScale1).r;
        float causticMin = min(c0, c1) * 2.2;
        float causticWave = causticMin * sqrt(max(causticMin, 0.0));

        float causticIntensity = smoothstep(0.44, 0.84, causticWave) *
                                 u_causticsStrength * 0.30 * depthFadeCaustic * inlandCausticWeight;
        causticLight = effectiveLight * (causticIntensity * transmittance);
    }

    // ── 5. SINGLE-LAYER WATER SUBSURFACE SCATTERING ──────────────────────────
    vec3 rawScatterDir = L + vec3(normal.x, 0.0, normal.z) * 0.65;
    vec3 scatterLightDir = rawScatterDir * inversesqrt(max(dot(rawScatterDir, rawScatterDir), 1e-8));
    float backlight = max(0.0, dot(viewDir, -vec3(scatterLightDir.x, scatterLightDir.y * 0.25, scatterLightDir.z)));
    float bl2 = backlight * backlight;
    float sssFactor = (bl2 * backlight * 0.78 + 0.14) * u_scatterCoeff;
    float crestThickness = clamp((1.0 - normal.y * 0.88) + max(0.0, waveFacet) * 0.32 + wakeCrestHighlight * 0.75, 0.0, 1.0);
    vec3 sssLight = effectiveLight * u_scatterColor * (sssFactor * (1.0 - exp(-2.0 * waterDepth)) * crestThickness * 0.75);

    float sssMie = clamp(dot(viewDir, -L + normal * 0.45), 0.0, 1.0);
    float sssMie3 = sssMie * sssMie * sssMie;
    sssLight += effectiveLight * vec3(0.06, 0.36, 0.28) * (sssMie3 * 0.38 * clamp(waterDepth * 1.5, 0.0, 1.0) * u_scatterCoeff);

    // ── 6. HYBRID FRESNEL & ENVIRONMENT REFLECTION ───────────────────────────
    const float F0 = 0.02;
    float omv = 1.0 - NdotV;
    float omv2 = omv * omv;
    float fresnel = F0 + (1.0 - F0) * (omv2 * omv2 * omv);
    // Steep breaking-wave lip Fresnel boost (Thuy-Anh lakeFS L305)
    float waveLip = smoothstep(0.025, 0.30, abs(interactSlope.x) + abs(interactSlope.y));
    fresnel += waveLip * (0.155 - 0.145 * fresnel);

    vec3 reflectDir = reflect(-viewDir, normal);
    float skyAngle = clamp(reflectDir.y * 0.85 + 0.15, 0.0, 1.0);
    vec2 rXZ = reflectDir.xz * inversesqrt(max(dot(reflectDir.xz, reflectDir.xz), 1e-8));
    vec2 lXZ = L.xz * inversesqrt(max(dot(L.xz, L.xz), 1e-8));
    float sunAzimuth = clamp(dot(rXZ, lXZ) * 0.5 + 0.5, 0.0, 1.0);
    float daySkyScale = clamp(dot(u_ambientColor, vec3(0.3333)) * 2.4, 0.14, 1.0);
    float nightBlend = clamp(u_nightFactor, 0.0, 1.0);

    vec3 inlandZenith = mix(vec3(0.24, 0.46, 0.72) * daySkyScale, u_ambientColor * 1.24, 0.56);
    vec3 inlandHorizon = mix(u_ambientColor * 1.28 + vec3(0.14, 0.16, 0.19) * daySkyScale,
                             effectiveLight * 0.84, 0.24 + 0.38 * sunAzimuth * sunAzimuth);
    vec3 oceanZenith = mix(vec3(0.02, 0.04, 0.09), vec3(0.10, 0.36, 0.64), daySkyScale);
    vec3 oceanHorizon = mix(vec3(0.24, 0.50, 0.68) * daySkyScale, effectiveLight * 0.55, 0.14 * sunAzimuth);
    vec3 skyZenith = mix(inlandZenith, oceanZenith, oceanMode);
    vec3 skyHorizon = mix(inlandHorizon, oceanHorizon, oceanMode);
    if (dot(u_hazeColor, vec3(1.0)) > 0.001) {
        skyHorizon = mix(skyHorizon, u_hazeColor * (1.06 - 0.35 * nightBlend), 0.64);
    }
    skyZenith  = mix(skyZenith,  vec3(0.015, 0.032, 0.072), nightBlend * 0.75);
    skyHorizon = mix(skyHorizon, vec3(0.055, 0.095, 0.165), nightBlend * 0.55);
    vec3 reflectedSky = mix(skyHorizon, skyZenith, skyAngle);

    float bankReflectWeight = clamp(u_bankReflect, 0.0, 1.0);
    if (bankReflectWeight > 0.001) {
        // Organic opposite-bank wooded hillside reflection across broad rivers: varies gently
        // along the horizon ridge contour and blends cleanly into atmospheric haze at long range.
        float ridgeUndul = 0.5 + 0.5 * sin(fragWorldXZ.x * 0.013 + fragWorldXZ.y * 0.009)
                                     * cos(fragWorldXZ.x * 0.008 - fragWorldXZ.y * 0.016);
        float bankTop = mix(0.28, 0.42, ridgeUndul);
        float bankSilhouette = (1.0 - smoothstep(0.015, bankTop, max(reflectDir.y, 0.0)))
                             * smoothstep(-0.18, 0.04, reflectDir.y);
        float bankToneNoise = textureGrad(texture0, fragWorldXZ * 0.016, xzDx * 0.016, xzDy * 0.016).r;
        vec3 bankWoodDark = vec3(0.08, 0.17, 0.11);
        vec3 bankHillOlive = mix(vec3(0.15, 0.25, 0.14), vec3(0.25, 0.30, 0.16), sunAzimuth);
        vec3 bankColor = mix(bankWoodDark, bankHillOlive, clamp(0.32 + 0.68 * bankToneNoise, 0.0, 1.0))
                       * (0.74 + u_ambientColor * 0.42);
        if (dot(u_hazeColor, vec3(1.0)) > 0.001) {
            float farBankHaze = smoothstep(130.0, 560.0, distToCam) * 0.40;
            bankColor = mix(bankColor, u_hazeColor * (0.76 - 0.28 * nightBlend), farBankHaze);
        }
        reflectedSky = mix(reflectedSky, bankColor, bankSilhouette * bankReflectWeight);
    }
    if (u_rain > 0.01) {
        reflectedSky = mix(reflectedSky, vec3(0.24, 0.32, 0.38), min(u_rain, 1.0) * 0.32);
    }

    vec3 bankFresnelBounce = mix(reflectedSky, u_ambientColor * 1.20 + vec3(0.08, 0.14, 0.12), 0.20);
    float bankReflectMask = (1.0 - smoothstep(0.005, 0.12, waterDepth)) * (1.0 - skyAngle * 0.50);
    reflectedSky = mix(reflectedSky, bankFresnelBounce, bankReflectMask * 0.18);

    float sunReflect = max(0.0, dot(reflectDir, L));
    float sr2 = sunReflect * sunReflect;
    float sr4 = sr2 * sr2;
    float sr8 = sr4 * sr4;
    reflectedSky += effectiveLight * (sr8 * sr8 * 0.14);

    float crestFade = 1.0 - smoothstep(22.0, 75.0, distToCam);
    float crest = smoothstep(0.48, 0.92, waveFacet) * (0.042 * crestFade);
    // Sample real-time Hi-Z SSR first; only run traceWaterfront where SSR confidence
    // leaves room for off-screen bank reflections, avoiding redundant raymarching.
    vec4 ssrSample = vec4(0.0);
    float ssrWeight = 0.0;
    float ssrDepthFade = (u_waterShape == 3) ? smoothstep(0.16, 0.72, waterDepth) : 1.0;
    if (u_ssrEnabled > 0.5 && reflectScale * ssrDepthFade > 0.0 &&
        u_resolution.x > 1.0 && u_resolution.y > 1.0) {
        vec2 ssrRipple = (vec2(normal.x * 0.022, normal.z * 0.015) + silkWave * vec2(0.008, 0.022) * silkWaveFalloff) * shoreFade;
        vec2 ssrUV = clamp(gl_FragCoord.xy / u_resolution + ssrRipple, vec2(0.002), vec2(0.998));
        ssrSample = textureLod(u_ssrTex, ssrUV, 0.0);
        ssrWeight = clamp(ssrSample.a * reflectScale * ssrDepthFade, 0.0, 0.92);
    }
    if (u_reflectionUV.z > 0.0 && distSq < 2500.0 && ssrWeight < 0.80) {
        vec3 mirror = reflect(-viewDir, normalize(mix(vec3(0.0,1.0,0.0), normal, 0.65)));
        if (mirror.y > -0.05) {
            vec4 hit = traceWaterfront(mirror);
            vec3 imageColor = hit.rgb * (0.32 * u_ambientColor + 0.09 * effectiveLight);
            reflectedSky = mix(reflectedSky, imageColor, hit.a * 0.83);
        }
    }
    if (ssrWeight > 0.001) {
        reflectedSky = mix(reflectedSky, ssrSample.rgb, ssrWeight);
    }
    vec3 waveHighlight = reflectedSky * (max(waveFacet, 0.0) * 0.035 + crest + wakeCrestHighlight * 0.38);

    vec3 halfSum = L + viewDir;
    vec3 halfDir = halfSum * inversesqrt(max(dot(halfSum, halfSum), 1e-6));
    float NdotH = max(dot(normal, halfDir), 0.0);
    float nh2   = NdotH * NdotH;
    float nh4   = nh2 * nh2;
    float nh8   = nh4 * nh4;
    float nh12  = nh8 * nh4;
    float nh16  = nh8 * nh8;
    float nh32  = nh16 * nh16;
    float nh64  = nh32 * nh32;
    float nh96  = nh64 * nh32;
    float nh128 = nh64 * nh64;
    float glintSharp = nh128 * nh128; // nh256 sharp specular crest
    // Tokuyoshi/Kaplanyan slope-variance specular AA suppresses grazing river shimmer
    float sharpDamp = 1.0 / (1.0 + waterNormVar * 28.0);
    float midDamp   = 1.0 / (1.0 + waterNormVar * 12.0);
    float waveSlopeEnergy = clamp(sqrt(slopeLenSq) * 14.0, 0.14, 1.0);
    float glintMid = (nh96 * 0.24 + nh64 * 0.10) * waveSlopeEnergy * midDamp;
    float glintUltra = (nh64 * 0.35 * midDamp + glintSharp * sharpDamp * (1.2 + 2.0 * detailDistFade));

    vec3 rawGlint = effectiveLight * (glintUltra * 1.45 + glintMid * 0.52) * (0.20 + fresnel * 0.80) * (0.35 + 0.65 * detailDistFade);
    vec3 sunGlint = rawGlint / (vec3(1.0) + rawGlint * 0.45);
    float disturbance = clamp(sqrt(iSlopeLenSq) * 2.2, 0.0, 1.0);
    vec3 waveReflection = reflectedSky * (nh12 * disturbance * 0.34);

    vec2 rawAzimuth = L.xz + vec2(0.42, -0.34);
    vec2 horizAzimuth = rawAzimuth * inversesqrt(max(dot(rawAzimuth, rawAzimuth), 1e-8));
    float waveSlopeContrast = dot(normal.xz, horizAzimuth) * 1.1;
    vec3 waveLighting = effectiveLight * clamp(waveSlopeContrast + (dot(normal, L) - L.y), -0.20, 0.22) * 0.07;

    // ── 7. SHORELINE FOAM & COASTAL SURF ─────────────────────────────────────
    float brokenFoam = 0.0;
    float surfFoam = 0.0;
    if (coastalSurf) {
        // Wrapped time offsets keep coastal surf crisp over long sessions
        vec2 fUV0 = fragWorldXZ * 0.078 + fract(vec2(t * 0.028, -t * 0.012));
        vec2 fUV1 = fragWorldXZ * 0.190 - fract(vec2(t * 0.042,  t * 0.032));
        float fMacro = textureGrad(texture0, fUV0, xzDx * 0.078, xzDy * 0.078).r;
        float fMed   = textureGrad(texture0, fUV1, xzDx * 0.190, xzDy * 0.190).r;
        float bubbleWeb = smoothstep(0.28, 0.78, fMacro * 0.62 + fMed * 0.38);

        float surfWarp = (fMacro - 0.5) * 2.8 + sin(fragWorldXZ.x * 0.14 + fragWorldXZ.y * 0.11) * 1.1;
        float solidEdge = exp(-oceanShoreDist * mix(1.35, 2.2, fineOceanShore))
                        * smoothstep(0.18, 0.65, fMacro + mix(0.32, 0.16, fineOceanShore));
        float sWave = max(0.0, sin(oceanShoreDist * 0.65 - t * 2.15 + surfWarp));
        float surfRoller = (sWave * sWave * sWave) * exp(-oceanShoreDist * 0.11) * bubbleWeb; // NaN-safe cubic roller
        float crestFoam = smoothstep(0.52, 1.05, oceanSurfCrest) * bubbleWeb * 0.72;
        surfFoam = clamp(max(solidEdge * 0.95, max(surfRoller * 0.88, crestFoam)), 0.0, 0.95);
    }
    if (surfWeight < 0.999 || dynamicWakeFoam > 0.001) {
        float foamDist = clamp(u_foamThreshold, 0.04, 0.13);
        float contactMask = clamp(1.0 - waterDepth / foamDist, 0.0, 1.0) * smoothstep(0.002, 0.035, waterDepth);
        if (contactMask > 0.001 || dynamicWakeFoam > 0.001) {
            float meniscusLip = smoothstep(0.002, 0.018, waterDepth) * (1.0 - smoothstep(0.022, 0.085, waterDepth));
            vec2 foamUV  = fragWorldXZ * 0.52 - normFlowDir * fract(t * 0.045);
            vec2 foamUV2 = fragWorldXZ * 1.35 + normFlowDir * fract(t * 0.075);
            float foamNoise = textureGrad(texture0, foamUV,  xzDx * 0.52, xzDy * 0.52).r;
            float foamFine  = textureGrad(texture0, foamUV2, xzDx * 1.35, xzDy * 1.35).r;
            float foamWeb   = foamNoise * 0.62 + foamFine * 0.38;
            // Multi-frequency cellular clumped breaking whitewater (Thuy-Anh lakeFS L310-314)
            vec2 gritUV = fragWorldXZ * 1.83 + wB.xy * 0.094 + fract(vec2(-t * 0.031, t * 0.022));
            vec4 grit = textureGrad(u_waveNormalTex, gritUV, xzDx * 1.83, xzDy * 1.83);
            float clump = wBRaw.b * 0.23 + wBRaw.a * 0.18 + grit.b * 0.22 + grit.a * 0.37;
            float cellularWake = smoothstep(0.56, 0.76, clump + dynamicWakeFoam * 0.44) * min(1.0, dynamicWakeFoam * 3.8);
            float wakeFoamTex = max(cellularWake, dynamicWakeFoam * smoothstep(0.18, 0.60, foamWeb + 0.28) * 0.72);

            if (u_waterShape == 3) {
                float flowAeration = clamp(flowSpeed * 1.5, 0.0, 0.75);
                float riffleStress = flowAeration * smoothstep(0.02, 0.10, waterDepth) * (1.0 - smoothstep(0.08, 0.35, waterDepth));
                float riffleLacing = riffleStress * smoothstep(0.42, 0.72, foamWeb) * 0.22;
                // Strictly cellular clumped wake foam (zero flat solid white rings on rivers/moats)
                float wakeLacing   = max(wakeFoamTex * 0.92, dynamicWakeFoam * smoothstep(0.24, 0.74, foamWeb) * 0.42);
                brokenFoam = clamp(max(riffleLacing, wakeLacing), 0.0, 0.85);
            } else {
                float contactRipple = sin(waterDepth * 36.0 - t * 4.2) * exp(-waterDepth * 7.5);
                brokenFoam = smoothstep(0.46, 0.78, contactMask * 0.60 + (foamWeb - 0.5) * 0.72);
                brokenFoam = max(brokenFoam, meniscusLip * 0.38 * smoothstep(0.36, 0.68, foamWeb));
                brokenFoam += max(contactRipple, 0.0) * 0.14 * contactMask;
                brokenFoam = clamp(max(brokenFoam, max(wakeFoamTex, dynamicWakeFoam * smoothstep(0.22, 0.70, foamWeb) * 0.46)), 0.0, 0.95);
            }
        }
    }
    brokenFoam = mix(brokenFoam, surfFoam, surfWeight);

    // ── 8. UNIFIED BEER-LAMBERT WATER TRANSPARENCY ───────────────────────────
    float volumeInScatter = 1.0 - exp(-3.8 * waterDepth);
    float opacityScale = (u_opacityScale > 0.0) ? u_opacityScale : mix(0.62, 0.95, oceanMode);
    float effectiveDepth = waterDepth * opacityScale * ((u_waterShape == 3) ? 0.72 : 1.0);
    float waterColumnAlpha = clamp(1.0 - exp(-1.30 * effectiveDepth), 0.0, 1.0);
    float glintAlphaBoost = clamp(glintSharp * 0.38, 0.0, 0.26);
    float opticalWaterAlpha = clamp(waterColumnAlpha + (1.0 - waterColumnAlpha) * fresnel * 0.62 * reflectScale + glintAlphaBoost, 0.0, 1.0);

    float shoreEdgeFade = radialEdgeFade;
    float meniscusDepth = waterDepth;
    if (u_waterShape == 3) {
        shoreEdgeFade = terrainShoreEdgeFade;
        meniscusDepth = terrainMeniscusDepth;
    } else if (!hasShoreSdf && u_waterShape != 0 && !(u_uniformDepth > 0.0)) {
        shoreEdgeFade = smoothstep(0.001, 0.045, waterDepth);
    }

    float surfAlpha = brokenFoam * 0.96 * surfWeight;
    float inlandFoamAlpha = brokenFoam * 0.45 * smoothstep(0.002, 0.065, meniscusDepth) * (1.0 - surfWeight);
    float shoreMask = mix(shoreEdgeFade, 1.0, surfWeight);
    float baseAlpha = max(opticalWaterAlpha * shoreMask, surfAlpha) + inlandFoamAlpha * shoreEdgeFade;
    float alphaCap = mix(0.95, 1.0, horizonWeight);
    float alpha = clamp(max(baseAlpha, clamp(u_minAlpha, 0.0, 1.0)), 0.0, alphaCap);
    if (alpha < 0.002) {
        finalColor = vec4(0.0);
        return;
    }

    // ── 9. ENERGY-CONSERVING COMPOSITION (CONFIG-DRIVEN COLORS) ──────────────
    vec3 shallowTint = u_shallowColor;
    vec3 deepTint    = u_deepColor;

    vec3 waterVolumeColor;
    if (hasShoreSdf) {
        vec3 midTone = mix(deepTint, shallowTint, 0.42);
        float dFac = exp(-max(0.0, oceanShoreDist) * 0.14);
        waterVolumeColor = mix(deepTint, midTone, smoothstep(0.0, 0.45, dFac));
        waterVolumeColor = mix(waterVolumeColor, shallowTint, smoothstep(0.40, 1.0, dFac));
        if (coastalSurf && oceanShoreDist < 12.0) {
            vec2 reefUV = fragWorldXZ * 0.22 + fract(vec2(t * 0.045, -t * 0.032));
            float reefCaust = smoothstep(0.36, 0.86, textureGrad(texture0, reefUV, xzDx * 0.22, xzDy * 0.22).r);
            float caustGlow = (reefCaust * sqrt(reefCaust)) * exp(-oceanShoreDist * 0.22); // NaN-safe x^1.5
            waterVolumeColor += effectiveLight * mix(shallowTint, vec3(0.22, 0.80, 0.74), 0.5) * (caustGlow * 0.65 * surfWeight);
        }
    } else {
        float depthRange = max(u_maxDepth, 0.35);
        // Stronger Beer-Lambert shallow-shoal -> deep-channel color ramp makes river bathymetry
        // immediately readable from elevated hilltop overlooks.
        float shoalCurve = exp(-waterDepth * (1.75 / depthRange));
        vec3 depthBlend = clamp(mix(vec3(shoalCurve), transmittance, 0.58), 0.0, 1.0);
        waterVolumeColor = mix(deepTint * ((u_waterShape == 3) ? 0.82 : 1.0), shallowTint, depthBlend);
    }
    float scatterDensity = 0.42 + 0.58 * volumeInScatter;
    waterVolumeColor *= (1.0 - 0.45 * bankShadow) * waterSurfaceShade;
    waterVolumeColor *= (0.28 + u_ambientColor * 0.74 + effectiveLight * 0.42) * scatterDensity;
    // Physical SWE wave trough darkening & crest backlit translucency (Thuy-Anh lakeFS L300-305)
    waterVolumeColor *= clamp(1.0 + sweHeight * 2.8, 0.70, 1.20);
    waterVolumeColor += vec3(0.09, 0.13, 0.12) * (waveLip * 0.48 + wakeCrestHighlight * 0.40) * (0.35 + 0.65 * daySkyScale);

    float shoreFadeOptical = (u_waterShape == 3) ? smoothstep(0.005, 0.18, fragWaterDepth) : 1.0;
    float reflectWeight = clamp((fresnel * 0.80 + 0.16) * reflectScale * shoreFadeOptical,
                                0.0, mix(0.90, 0.44, oceanMode));
    vec3 surfGlow = coastalSurf ? (mix(shallowTint, vec3(0.06, 0.78, 0.68), 0.5) * (oceanSurfCrest * 0.58) * effectiveLight) : vec3(0.0);
    vec3 underwaterTerms = waterVolumeColor + causticLight * 1.42 + sssLight + waveLighting + surfGlow;
    vec3 shadedReflectedSky = reflectedSky * mix(0.74, 1.0, waterSurfaceShade);
    vec3 color = mix(underwaterTerms, shadedReflectedSky, reflectWeight);

    color += waveHighlight * waterSurfaceShade + sunGlint + waveReflection;
    color += effectiveLight * vec3(0.62, 0.76, 0.84) * clamp(waveCurvature, -0.20, 0.20);

    // Interactive luminous ripple crest & impact boil shimmer (WebGL2 lake L883-885)
    vec3 rippleTint = mix(vec3(0.42, 0.74, 0.86), vec3(0.24, 0.82, 0.98), nightBlend * 0.75 + 0.25);
    float rippleLightScale = mix(0.48, 0.88, nightBlend);
    color += rippleTint * clamp(rippleCrestGlow, 0.0, 1.4) * (rippleLightScale * (0.55 + 0.45 * waterDirShadow));
    color += mix(u_foamColor, vec3(0.55, 0.88, 0.98), 0.45) * (rippleBoilFoam * 0.48 * (0.45 + 0.55 * waterDirShadow));

    vec3 frothColor = mix(u_foamColor, vec3(0.98, 0.97, 0.94), 0.35) * (0.76 + effectiveLight * 0.24) * mix(0.72, 1.0, waterSurfaceShade);
    color = mix(color, frothColor, brokenFoam * 0.78);

    // VFX Point Light response (40m cutoff avoids point-light loop across distant ocean horizon)
    if (distSq < 1600.0) {
        vec3 vfxLight = VFXLights_Accumulate(fragPosition, normal, shallowTint);
        float rippleMod = 0.86 + clamp(silkWave.y + interactSlope.y * 1.5, -0.35, 0.55);
        color += vfxLight * (0.78 * rippleMod);
    }

    if (horizonWeight > 0.001) {
        float edgeMax = max(abs(fragLakeCoord.x), abs(fragLakeCoord.y));
        float owHorizonScale = max(1.0, u_lakeRadii.x * (1.0 / 420.0));
        float radialFog = smoothstep(0.42, 0.84, edgeMax);
        float distFog = smoothstep(140.0 * owHorizonScale, 370.0 * owHorizonScale, distToCam);
        float horizonFog = clamp(max(radialFog, distFog * 0.88), 0.0, 1.0);
        vec3 horizonBlend = mix(u_ambientColor * vec3(1.22, 1.12, 0.98) + vec3(0.22, 0.18, 0.14),
                                effectiveLight * vec3(0.52, 0.40, 0.28), 0.26 + 0.44 * sunAzimuth);
        color = mix(color, horizonBlend, horizonFog * horizonWeight);
        float coastalAlpha = mix(alpha, 1.0, horizonFog * 0.72) * (1.0 - smoothstep(0.70, 0.96, edgeMax));
        alpha = mix(alpha, coastalAlpha, horizonWeight);
    }

    if (u_gfxDebugView != 0 && u_gfxDebugView != 16) {
        if (u_gfxDebugView == 1) { finalColor = vec4(0.0, 0.0, 0.0, 1.0); return; }
        if (u_gfxDebugView == 3) { finalColor = vec4(normal * 0.5 + 0.5, 1.0); return; }
        if (u_gfxDebugView == 13) {
            float dNorm = clamp(waterDepth / max(u_maxDepth, 0.35), 0.0, 1.0);
            finalColor = vec4(dNorm, 1.0 - dNorm, shoreFade, 1.0);
            return;
        }
        if (u_gfxDebugView == 14) { finalColor = vec4(vec3(fresnel), 1.0); return; }
        if (u_gfxDebugView == 15) { finalColor = vec4(reflectedSky, 1.0); return; }
        if (u_gfxDebugView == 17) {
            finalColor = vec4(mix(vec3(0.35), reflectedSky, reflectWeight), alpha);
            return;
        }
    }
    finalColor = vec4(color, alpha);
}