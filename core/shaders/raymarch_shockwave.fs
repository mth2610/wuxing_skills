#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"
#include "core/shaders/common/volumetric_raymarch.glsl"

// ============================================================================
// raymarch_shockwave.fs — Volumetric 3D Raymarched Mach Shockwave
// ============================================================================
// High-performance 3D volumetric shockwave raymarcher supporting 4 shapes:
//   0: GROUND_RING  — asymmetric toroidal Mach pressure lip + vortex wake + echo ring
//   1: SPHERE_DOME  — translucent hollow 3D shock shell + torn fissures + eq belt
//   2: SONIC_RINGS  — 3 staggered hollow directional Mach pressure rings + subtle slipstream
//   3: DOUBLE_PULSE — dual counter-swirling resonant shockwave rings
//
// Register-lean design:
//   - Single shared noise fetch site (1 trilinear + 1 fast-1tap = 3 textureLod)
//     across all 4 shapes to prevent VGPR spilling on mobile/Intel GPUs
//   - Analytic Y-slab / cylinder / sphere clipping + hollow-interior jump
//   - 3-zone Carrier -> Chromatic Wave -> Narrow Incandescent Mach Crest (<=25%)
// ============================================================================

in vec3 v_viewPos;

uniform sampler2D texture0;       // 528x528 packed 64^3 seamless RGBA8 3D noise atlas
uniform sampler2D u_sceneTex;     // Pre-shockwave scene snapshot or 80x45 background luma
uniform sampler2D u_depthTex;     // Linear view-axis scene depth (R32F, half-res native match)

uniform vec4 u_centerScale;       // xyz: world origin (m), w: uniform scale (m)
uniform vec4 u_phaseParams;       // x: phaseT [0..1], y: frameIndex, z: maxSteps, w: adaptiveFlag
uniform vec4 u_styleParams;       // x: exposure, y: smokeDensity, z: turbulence, w: refractionStrength
uniform vec4 u_waveParams;        // x: waveR, y: ringThick, z: ringHeight, w: shapeId (0..3)
uniform vec4 u_boundParams;       // x: outerR, y: innerHoleR, z: yMin, w: yMax
uniform vec4 u_extraParams;       // x: secondaryR (or ring1Y), y: swirlAngle (or axialSpan), z: lifeEnv, w: taperRatio (or echoLife)
uniform vec4 u_envParams;         // x: hasScene, y: targetResX, z: targetResY, w: hasDepth
uniform vec4 u_seedParams;        // xyz: noise phase offset, w: inlineRefractFlag

uniform vec3 u_camPos;
uniform vec3 u_camR;
uniform vec3 u_camU;
uniform vec3 u_camF;

uniform vec3 u_waveR;
uniform vec3 u_waveU;
uniform vec3 u_waveF;

uniform vec3 u_colCore;           // Incandescent leading Mach crest color
uniform vec3 u_colPrimary;        // Primary turbulent shockwave plasma/vapor color
uniform vec3 u_colSecondary;      // Deep chromatic carrier / trailing wake color
uniform vec3 u_colSmoke;          // Optional dust/soot entrainment albedo

vec2 rsw_intersectCylXZ(vec2 ro, vec2 rd, float r)
{
    float a = dot(rd, rd);
    if (a < 1e-7) return (dot(ro, ro) <= r * r) ? vec2(-1e5, 1e5) : vec2(1.0, -1.0);
    float b = dot(ro, rd);
    float c = dot(ro, ro) - r * r;
    float disc = b * b - a * c;
    if (disc < 0.0) return vec2(1.0, -1.0);
    float sq = sqrt(disc);
    float invA = 1.0 / a;
    return vec2((-b - sq) * invA, (-b + sq) * invA);
}

vec2 rsw_intersectSlabY(float roY, float rdY, float yMin, float yMax)
{
    if (abs(rdY) < 1e-6) return (roY >= yMin && roY <= yMax) ? vec2(-1e5, 1e5) : vec2(1.0, -1.0);
    float invD = 1.0 / rdY;
    float t0 = (yMin - roY) * invD;
    float t1 = (yMax - roY) * invD;
    return vec2(min(t0, t1), max(t0, t1));
}

struct RSW_Frame {
    int   shape;
    float t;
    float smokeMul;
    bool  hasSmoke;
    float turb;
    float waveR;
    float ringThick;
    float invLeadSq;
    float invWakeSq;
    float ringHeight;
    float invHeightSq;
    float secR;
    float swirlOrLen;
    float lifeEnv;
    float extraW;
    float energyExtWeight;
    float smokeExtWeight;
    vec3  smokeScatterCol;
    vec3  seedOff;
};

// Zero-tap asymmetric swept toroidal sonic pressure ring evaluator (reuses shared n1/n2 samples)
void rsw_accumSonicRing(float rXZ, float py, float ringR, float ringY,
                        float rScale, float weight, float warpR, float warpY,
                        float carve, float cavity, float ridge, float n1g,
                        RSW_Frame f,
                        inout float energyDensity, inout float crestHeat, inout float smokeDensity)
{
    if (weight <= 0.01) return;
    float dRaw = rXZ - ringR;
    float d = dRaw + warpR * rScale;
    // Slight swept-back Mach bow profile: outer edge sweeps backward like a supersonic shock lip
    float bowShift = max(dRaw, 0.0) * 0.38;
    float dy = (py - ringY) + bowShift + warpY * rScale;
    float invScaleSq = 1.0 / max(rScale * rScale, 0.35);
    // Sharp outer Mach rim, crisp inward drop keeping central corridor 100% hollow
    float invRSq = ((d >= 0.0) ? f.invLeadSq : (f.invWakeSq * 1.40)) * invScaleSq;
    // Razor-sharp forward pressure face (+y), longer feathery aerodynamic tail (-y)
    float invYSq = ((dy >= 0.0) ? (f.invHeightSq * 2.85) : (f.invHeightSq * 0.28)) * invScaleSq;
    float env = exp(-(d * d) * invRSq - (dy * dy) * invYSq) * weight;
    if (env <= 0.008) return;

    // Trailing tail breaks into torn aerodynamic shear streaks as dy goes negative
    float tailBreak = (dy < 0.0) ? mix(1.0, 0.22 + 0.95 * ridge * cavity, clamp(-dy / max(f.ringHeight * 1.6, 0.15), 0.0, 1.0)) : 1.0;
    float wakeMod = (0.34 + 0.96 * carve * (0.45 + 0.72 * cavity)) * tailBreak;
    // Crisp incandescent leading rim strictly on the forward-outer Mach lip
    float crestBand = exp(-(d * d) * invRSq * 3.0 - (dy * dy) * (f.invHeightSq * 3.2 * invScaleSq)) * weight;
    float crest = crestBand * (0.42 + 1.20 * ridge) * (0.45 + 0.65 * n1g);

    energyDensity += env * wakeMod * 1.55 + crest * 2.25;
    crestHeat = max(crestHeat, crest * 1.45 + env * ridge * 0.42);
    if (f.hasSmoke) {
        float wakeBias = smoothstep(f.ringHeight * 0.15, -f.ringHeight * 1.25, dy);
        smokeDensity += env * (0.22 + 0.85 * wakeBias) * cavity * 1.45;
    }
}

// Unified low-register volumetric shockwave sampler (0 taps outside rough band, 3 textureLod inside)
void rsw_sampleWave(vec3 p, vec2 pSwirlXZ, RSW_Frame f,
                    out vec3 outSmokeLit, out vec3 outEmission, out float outExt)
{
    outSmokeLit = vec3(0.0);
    outEmission = vec3(0.0);
    outExt = 0.0;

    float rXZ = length(p.xz);
    float invRXZ = 1.0 / max(rXZ, 1e-4);
    vec2 dirXZ = p.xz * invRXZ;

    // 1) Cheap zero-tap geometric reject + unified noise UV computation
    float dr1 = 0.0;
    float dr2 = 0.0;
    float sNorm = 0.0;
    bool nearPrimary = false;
    bool nearSecond = false;
    vec3 flowUVW;
    vec3 ribUVW;
    vec3 sphereDir = vec3(0.0, 1.0, 0.0);

    if (f.shape == 1) {
        float r = length(p);
        float invR = 1.0 / max(r, 1e-4);
        sphereDir = p * invR;
        dr1 = r - f.waveR;
        if (dr1 < -f.ringThick * 1.95 || dr1 > f.ringThick * 1.35) return;
        nearPrimary = true;
        vec3 sp = vec3(pSwirlXZ.x, p.y, pSwirlXZ.y);
        flowUVW = sp * 0.44 - sphereDir * (f.t * 1.45) + f.seedOff;
        ribUVW  = (sp * invR) * 1.18 + sp * 0.28 - sphereDir * (f.t * 0.90) + f.seedOff.yzx;
    } else if (f.shape == 2) {
        float y1 = f.secR;
        float span = max(f.swirlOrLen, 0.40);
        float y2 = y1 + span * 0.48;
        float y3 = y1 + span;
        float r1 = f.waveR;
        float r3 = f.waveR * f.extraW;
        float r2 = mix(r1, r3, 0.48);

        float rPad = f.ringThick * (1.75 + 0.30 * f.turb);
        float yPad = f.ringHeight * (2.25 + 0.35 * f.turb);
        bool n1Hit = (abs(p.y - y1) < yPad) && (rXZ > r1 - rPad * 1.25) && (rXZ < r1 + rPad);
        bool n2Hit = (abs(p.y - y2) < yPad * 0.92) && (rXZ > r2 - rPad * 1.15) && (rXZ < r2 + rPad * 0.92);
        bool n3Hit = (abs(p.y - y3) < yPad * 0.85) && (rXZ > r3 - rPad * 1.10) && (rXZ < r3 + rPad * 0.85);

        sNorm = clamp((p.y - (y1 - f.ringHeight * 1.35)) / (span + f.ringHeight * 1.95), 0.0, 1.0);
        float slipR = mix(r1 * 0.98, r3 * 0.98, sNorm);
        dr1 = rXZ - slipR;
        bool nearSlip = (p.y > y1 - f.ringHeight * 1.55) && (p.y < y3 + f.ringHeight * 0.65) &&
                        (abs(dr1) < f.ringThick * 0.95);

        if (!n1Hit && !n2Hit && !n3Hit && !nearSlip) return;
        nearPrimary = (n1Hit || n2Hit || n3Hit);
        nearSecond  = nearSlip;
        flowUVW = vec3(pSwirlXZ * 0.52, p.y * 0.56 - f.t * 2.55) + f.seedOff;
        ribUVW  = vec3(dirXZ * 1.55 + pSwirlXZ * 0.28, p.y * 0.96 - f.t * 3.35) + f.seedOff.yzx;
    } else {
        dr1 = rXZ - f.waveR;
        nearPrimary = (dr1 > -f.ringThick * 2.30) && (dr1 < f.ringThick * 1.35);
        if (f.extraW > 0.01) {
            dr2 = rXZ - f.secR;
            nearSecond = (f.shape == 3)
                ? ((dr2 > -f.ringThick * 2.05) && (dr2 < f.ringThick * 1.25))
                : (abs(dr2) < f.ringThick * 1.05);
        }
        if (!nearPrimary && !nearSecond) return;
        flowUVW = vec3(pSwirlXZ * 0.46 - dirXZ * (f.t * 1.55), p.y * 0.72 - f.t * 0.42) + f.seedOff;
        ribUVW  = vec3(dirXZ * 1.38 + pSwirlXZ * 0.32, p.y * 1.12 - f.t * 1.15) + f.seedOff.yzx;
    }

    // 2) Single shared noise fetch site (2-tap trilinear warp + 1-tap sharp ribs = 3 textureLod)
    vec4 n1 = vr_sampleNoise3D(texture0, flowUVW);
    vec4 n2 = vr_sampleNoise3DFast(texture0, ribUVW);
    float n2a = max(n2.a, 0.0);
    float ridge = n2a * n2a;
    float carve = smoothstep(0.30, 0.86, n2.a * 0.58 + n1.g * 0.42);
    float cavity = smoothstep(0.28, 0.82, n1.r * 0.52 + n2.g * 0.48);

    float energyDensity = 0.0;
    float crestHeat = 0.0;
    float smokeDensity = 0.0;

    // 3) Sculpted 3D volumetric cross-section per shape
    if (f.shape == 1) {
        // SPHERE_DOME: Translucent hollow shock shell with jagged plasma cracks + equatorial Mach belt
        float warpR = (n1.r - 0.48) * f.ringThick * 0.82 * f.turb;
        float d = dr1 + warpR;
        float invRSq = (d >= 0.0) ? f.invLeadSq : f.invWakeSq;
        float shellEnv = exp(-(d * d) * invRSq);
        if (shellEnv <= 0.01) return;

        float fissures = (ridge * n2a) * smoothstep(0.34, 0.84, n1.g * 0.55 + n2.g * 0.45);
        float eqBelt = exp(-sphereDir.y * sphereDir.y * 11.0) * (0.28 + 0.85 * ridge);
        // Low translucent carrier (0.14) so hollow 3D rim naturally thickens at silhouette
        float carrier = shellEnv * (0.14 + 0.42 * cavity);
        float hotCracks = exp(-(d * d) * f.invLeadSq * 3.0) * (fissures * 1.85 + eqBelt * 0.95);

        energyDensity = carrier * 0.85 + hotCracks * 1.55;
        crestHeat = hotCracks * 1.25 + eqBelt * shellEnv * 0.45;
        if (f.hasSmoke) {
            float innerFade = smoothstep(f.ringThick * 0.15, -f.ringThick * 0.95, d);
            smokeDensity = shellEnv * innerFade * cavity * 1.45;
        }
    } else if (f.shape == 2) {
        // SONIC RINGS (MACH_CONE): 3 staggered hollow Mach pressure rings + subtle outer slipstream
        float y1 = f.secR;
        float span = max(f.swirlOrLen, 0.40);
        float y2 = y1 + span * 0.48;
        float y3 = y1 + span;
        float r1 = f.waveR;
        float r3 = f.waveR * f.extraW;
        float r2 = mix(r1, r3, 0.48);

        float warpR = (n1.r - 0.48) * f.ringThick * 0.72 * f.turb;
        float warpY = (n1.b - 0.50) * f.ringHeight * 0.58 * f.turb;

        if (nearPrimary) {
            float w1 = 1.0;
            float w2 = smoothstep(0.03, 0.13, f.t) * 0.92;
            float w3 = smoothstep(0.09, 0.22, f.t) * 0.78;
            rsw_accumSonicRing(rXZ, p.y, r1, y1, 1.00, w1, warpR, warpY,
                               carve, cavity, ridge, n1.g, f, energyDensity, crestHeat, smokeDensity);
            rsw_accumSonicRing(rXZ, p.y, r2, y2, 0.86, w2, -warpR * 0.85, warpY * 0.85,
                               carve, cavity, ridge, n1.g, f, energyDensity, crestHeat, smokeDensity);
            rsw_accumSonicRing(rXZ, p.y, r3, y3, 0.72, w3, warpR * 0.70, -warpY * 0.75,
                               carve, cavity, ridge, n1.g, f, energyDensity, crestHeat, smokeDensity);
        }

        // Subtle hollow outer slipstream wisps linking the 3 rings (torn wind ribbons, no solid wall)
        if (nearSecond) {
            float dSlip = dr1 + warpR * 0.65;
            float slipThick = max(f.ringThick * 0.46, 0.06);
            float wallEnv = exp(-(dSlip * dSlip) / (slipThick * slipThick));
            float axialEnv = smoothstep(0.0, 0.14, sNorm) * (1.0 - smoothstep(0.84, 1.0, sNorm));
            float streak = ridge * smoothstep(0.30, 0.82, n1.g * 0.55 + n2.g * 0.45);
            float slip = wallEnv * axialEnv * streak;
            energyDensity += slip * 1.15;
            crestHeat = max(crestHeat, slip * 0.65);
        }
    } else {
        // GROUND_RING (0) & DOUBLE_PULSE (3): Sculpted toroidal Mach lip + torn aerodynamic wake
        float warpR = (n1.r - 0.48) * f.ringThick * 0.90 * f.turb;
        float warpY = (n1.b - 0.50) * f.ringHeight * 0.62 * f.turb;

        if (nearPrimary) {
            float d = dr1 + warpR;
            float invRSq = (d >= 0.0) ? f.invLeadSq : f.invWakeSq;
            float radEnv = exp(-(d * d) * invRSq);
            float crestRise = f.ringHeight * (0.20 + 0.36 * exp(-(d * d) * f.invLeadSq * 0.70));
            float dy = (p.y - crestRise) + warpY;
            float vEnv = exp(-(dy * dy) * f.invHeightSq);
            float torusEnv = radEnv * vEnv;

            if (torusEnv > 0.01) {
                // Carved turbulent wake body (deep chromatic carrier, not blown-out white)
                float wakeMod = 0.22 + 0.95 * carve * (0.45 + 0.70 * cavity);
                // Narrow blazing incandescent Mach crest strictly on the leading lip (~20% of width)
                float crestBand = exp(-(d * d) * f.invLeadSq * 3.4) * vEnv;
                float crest = crestBand * (0.32 + 1.15 * ridge) * (0.45 + 0.65 * n1.g);

                energyDensity += torusEnv * wakeMod * 1.05 + crest * 1.85;
                crestHeat = max(crestHeat, crest * 1.35 + torusEnv * ridge * 0.32);

                if (f.hasSmoke) {
                    float wakeBias = smoothstep(f.ringThick * 0.12, -f.ringThick * 1.05, d);
                    smokeDensity += torusEnv * (0.25 + 0.85 * wakeBias) * cavity * 1.65;
                }
            }
        }

        if (nearSecond) {
            float d2 = dr2 - warpR * 0.75;
            float invSq2 = (d2 >= 0.0) ? (f.invLeadSq * 1.45) : (f.invWakeSq * 1.55);
            float rad2 = exp(-(d2 * d2) * invSq2);
            float hScale = (f.shape == 3) ? 1.22 : 0.72;
            float dy2 = (p.y - f.ringHeight * 0.32 * hScale) - warpY * 0.7;
            float v2 = exp(-(dy2 * dy2) * (f.invHeightSq / max(hScale * hScale, 0.25)));
            float env2 = rad2 * v2 * f.extraW;
            if (env2 > 0.008) {
                float strength = (f.shape == 3) ? 1.15 : 0.65;
                float crest2 = exp(-(d2 * d2) * f.invLeadSq * 3.8) * v2 * f.extraW * (0.28 + 1.05 * ridge);
                energyDensity += env2 * (0.24 + 0.85 * carve) * strength + crest2 * ((f.shape == 3) ? 1.75 : 0.85);
                crestHeat = max(crestHeat, crest2 * 1.25);
                if (f.hasSmoke) {
                    smokeDensity += env2 * n1.r * ((f.shape == 3) ? 1.0 : 0.5);
                }
            }
        }
    }

    energyDensity *= f.lifeEnv;
    crestHeat *= f.lifeEnv;
    if (f.hasSmoke) {
        smokeDensity *= f.lifeEnv * f.smokeMul;
    }

    float totalExt = energyDensity * f.energyExtWeight;
    if (f.hasSmoke) {
        totalExt += smokeDensity * f.smokeExtWeight;
    }
    if (totalExt <= 0.002 && energyDensity <= 0.002) {
        return;
    }

    if (f.hasSmoke && smokeDensity > 0.001) {
        float selfShadow = exp(-smokeDensity * 0.65);
        outSmokeLit = (u_colSmoke * 0.55 + f.smokeScatterCol * f.lifeEnv * selfShadow * 0.72) * smokeDensity;
    }

    // 3-zone color ramp: Deep chromatic wake -> Vibrant primary -> Narrow incandescent Mach crest
    float temp = clamp(energyDensity * 0.44 + crestHeat * 0.78, 0.0, 1.5);
    vec3 col = mix(u_colSecondary, u_colPrimary, smoothstep(0.16, 0.68, temp));
    col = mix(col, u_colCore, smoothstep(0.92, 1.42, temp));

    outEmission = col * min(energyDensity * 1.65, 2.9);
    outExt = totalExt;
}

void main()
{
    vec2 targetRes = max(u_envParams.yz, vec2(1.0));
    bool hasScene = (u_envParams.x > 0.5);
    bool hasDepth = (u_envParams.w > 0.5);
    bool inlineRefract = (u_seedParams.w > 0.5);

    vec2 sceneUV = gl_FragCoord.xy / targetRes;
    vec3 camToFrag = u_camR * v_viewPos.x + u_camU * v_viewPos.y - u_camF * v_viewPos.z;
    float camToFragLen = length(camToFrag);
    vec3 rd = camToFrag / max(camToFragLen, 1e-5);

    float scale = max(u_centerScale.w, 0.05);
    float invScale = 1.0 / scale;
    vec3 roLocal = (u_camPos - u_centerScale.xyz) * invScale;

    vec3 roW = vec3(dot(roLocal, u_waveR), dot(roLocal, u_waveU), dot(roLocal, u_waveF));
    vec3 rdW = vec3(dot(rd,      u_waveR), dot(rd,      u_waveU), dot(rd,      u_waveF));

    float t = clamp(u_phaseParams.x, 0.0, 1.0);
    float frameIdx = u_phaseParams.y;
    int steps = clamp(int(u_phaseParams.z + 0.5), 14, 64);
    bool adaptive = (u_phaseParams.w > 0.5);

    float exposure = clamp(u_styleParams.x, 0.15, 2.5);
    float smokeMul = clamp(u_styleParams.y, 0.0, 3.0);
    float turb = clamp(u_styleParams.z, 0.20, 2.5);
    float refrStrength = clamp(u_styleParams.w, 0.0, 2.0);

    int shape = int(u_waveParams.w + 0.5);
    float outerR = max(u_boundParams.x, 0.4);
    float innerHoleR = u_boundParams.y;
    float yMin = u_boundParams.z;
    float yMax = u_boundParams.w;

    float tSceneLocal = 1e6;
    if (hasDepth) {
        float sceneZ = textureLod(u_depthTex, sceneUV, 0.0).r;
        if (sceneZ > 0.06 && sceneZ < 450.0) {
            float fragViewZ = max(-v_viewPos.z, 1e-4);
            tSceneLocal = sceneZ * (camToFragLen / fragViewZ) * invScale;
        }
    }

    float tMin = 0.0;
    float tMax = tSceneLocal;
    vec2 hole = vec2(-1.0);
    bool hasHole = false;

    if (shape == 1) {
        vec2 sph = vr_intersectSphere(roW, rdW, outerR);
        if (sph.y <= 0.0) discard;
        tMin = max(0.0, sph.x);
        tMax = min(sph.y, tSceneLocal);
        if (innerHoleR > 0.15) {
            hole = vr_intersectSphere(roW, rdW, innerHoleR);
            hasHole = (hole.y > tMin && hole.x < tMax);
        }
    } else {
        vec2 slab = rsw_intersectSlabY(roW.y, rdW.y, yMin, yMax);
        vec2 cyl  = rsw_intersectCylXZ(roW.xz, rdW.xz, outerR);
        tMin = max(0.0, max(slab.x, cyl.x));
        tMax = min(tSceneLocal, min(slab.y, cyl.y));
        if (innerHoleR > 0.20) {
            hole = rsw_intersectCylXZ(roW.xz, rdW.xz, innerHoleR);
            hasHole = (hole.y > tMin && hole.x < tMax);
        }
    }
    if (!inlineRefract && tMax <= tMin) discard;

    vec3 bgOrig = vec3(0.0);
    float brightBg = 0.0;
    if (hasScene) {
        bgOrig = min(textureLod(u_sceneTex, sceneUV, 0.0).rgb, vec3(4.0));
        brightBg = smoothstep(0.24, 0.85, vr_luma(bgOrig));
    }

    vec3 bgRefr = bgOrig;
    float refractMask = 0.0;
    if (inlineRefract && hasScene && refrStrength > 0.005 && tMax > tMin) {
        float tHit = tMin;
        vec3 sp = roW + rdW * tHit;
        vec3 n = normalize(vec3(sp.x, (shape == 1) ? sp.y : sp.y * 0.35, sp.z) + vec3(1e-4, 0.0, 0.0));
        vec3 nWorld = u_waveR * n.x + u_waveU * n.y + u_waveF * n.z;
        vec3 tNoise = vr_sampleNoise3DFast(texture0, sp * 0.42 - n * (t * 1.4) + u_seedParams.xyz).rgb - 0.5;
        float strength = 0.065 * u_extraParams.z * refrStrength;
        vec3 dRd = (nWorld * 0.55 + tNoise * 1.10) * strength;
        vec2 uvOff = vec2(dot(dRd, u_camR), dot(dRd, u_camU)) * 0.75;
        vec2 refrUV = clamp(sceneUV + uvOff, vec2(0.002), vec2(0.998));
        bgRefr = min(textureLod(u_sceneTex, refrUV, 0.0).rgb, vec3(4.0));
        float edgeFade = smoothstep(0.0, 0.25, tMax - tMin);
        refractMask = clamp(abs(strength) * 8.5 * edgeFade, 0.0, 0.55);
    }

    vec3 accumSmoke = vec3(0.0);
    vec3 accumEmission = vec3(0.0);
    float transmittance = 1.0;

    if (tMax > tMin) {
        float ringThick = max(u_waveParams.y, 0.08);
        float ringHeight = max(u_waveParams.z, 0.08);
        float leadSig = ringThick * 0.45;
        float wakeSig = ringThick * 1.45;

        RSW_Frame bf;
        bf.shape           = shape;
        bf.t               = t;
        bf.smokeMul        = smokeMul;
        bf.hasSmoke        = (smokeMul > 0.001);
        bf.turb            = turb;
        bf.waveR           = u_waveParams.x;
        bf.ringThick       = ringThick;
        bf.invLeadSq       = 1.0 / max(leadSig * leadSig, 0.004);
        bf.invWakeSq       = 1.0 / max(wakeSig * wakeSig, 0.01);
        bf.ringHeight      = ringHeight;
        bf.invHeightSq     = 1.0 / max(ringHeight * ringHeight * 0.56, 0.008);
        bf.secR            = u_extraParams.x;
        bf.swirlOrLen      = u_extraParams.y;
        bf.lifeEnv         = u_extraParams.z;
        bf.extraW          = u_extraParams.w;
        // Thin sonic rings (shape == 2) have ~2.5x shorter ray chord than ground tori; boost
        // optical extinction inside the thin band so bright daylight/white plates stay crisp.
        bf.energyExtWeight = (shape == 2) ? mix(1.25, 2.35, brightBg) : mix(0.68, 0.92, brightBg);
        bf.smokeExtWeight  = 2.20 * mix(1.0, 1.08, brightBg);
        bf.smokeScatterCol = mix(u_colSecondary, u_colPrimary, 0.35);
        bf.seedOff         = u_seedParams.xyz;

        float swirlA = (shape == 2) ? (t * 2.4) : bf.swirlOrLen;
        mat2 swirlM = vr_rot2(swirlA);
        vec2 roSwirlXZ = swirlM * roW.xz;
        vec2 rdSwirlXZ = swirlM * rdW.xz;

        float maxChord = (shape == 1) ? (2.0 * outerR)
                       : ((shape == 2) ? min(2.0 * outerR, (yMax - yMin) * 1.35)
                                       : min(2.0 * outerR, (yMax - yMin) * 2.4 + ringThick * 2.0));
        float baseDt = maxChord / float(steps);
        float activeLen = (tMax - tMin) - (hasHole ? max(0.0, min(tMax, hole.y) - max(tMin, hole.x)) : 0.0);
        float minScale = (shape == 2) ? 0.50 : 0.72;
        float dt = max(activeLen / float(steps), baseDt * minScale);
        float jitter = vr_ign(gl_FragCoord.xy, frameIdx);
        float rayT = tMin + dt * jitter;
        float stepScale = 1.0;
        int maxIter = min(64, steps + (adaptive ? 6 : 0));

        for (int i = 0; i < 64; i++) {
            if (i >= maxIter || rayT >= tMax || transmittance < 0.025) break;

            if (hasHole && rayT >= hole.x && rayT < hole.y) {
                rayT = hole.y + dt * jitter;
                stepScale = 1.0;
                if (rayT >= tMax) break;
            }

            vec3 pos = roW + rdW * rayT;
            vec2 pSwirlXZ = roSwirlXZ + rdSwirlXZ * rayT;
            vec3 smokeLit;
            vec3 emission;
            float ext;
            rsw_sampleWave(pos, pSwirlXZ, bf, smokeLit, emission, ext);

            if (ext > 0.002) {
                if (adaptive && stepScale > 1.06) {
                    rayT = max(tMin, rayT - dt * (stepScale * 0.65));
                    stepScale = 1.0;
                    continue;
                }
                float curDt = min(dt * stepScale, tMax - rayT);
                float stepTrans = exp(-ext * curDt);
                float integ = (1.0 - stepTrans) / max(ext, 1e-4);
                accumSmoke    += transmittance * smokeLit * integ;
                accumEmission += transmittance * emission * integ;
                transmittance *= stepTrans;
                stepScale = 1.0;
            } else if (adaptive) {
                stepScale = min(stepScale * 1.48, 2.45);
            }

            rayT += dt * stepScale;
        }
    }

    float coverage = 1.0 - transmittance;
    if (coverage <= 0.002 && refractMask <= 0.003) discard;

    vec3 bodyStraight;
    float outAlpha;
    vec3 emitLin;
    vr_prepareVolumeOutputs(accumSmoke, accumEmission, transmittance,
                            bgRefr, refractMask, exposure, brightBg,
                            bodyStraight, outAlpha, emitLin);
    finalColor = VFX_ResolvePremultiplied(bodyStraight, 1.0, outAlpha, emitLin, 1.0, 1.0);
}
