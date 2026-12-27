#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"
#include "core/shaders/common/volumetric_raymarch.glsl"

// ============================================================================
// volumetric_energy_burst.fs — Volumetric Raymarched Energy Burst (Detonation)
// ============================================================================
// Dedicated Phase-2 anisotropic detonation raymarcher:
//   - Zero-smoke fast path (default smokeDensity = 0 skips all smoke/shadow ALU)
//   - Analytic hollow-interior sphere jump once ignition core cools
//   - Precomputed per-frame phase scalars & zero-trig differential swirl rotation
//   - Physical uniform step size + single-call-site adaptive empty-space stride
//   - Tight volumetric bounding sphere decoupled from outer refraction shockR
//   - Half-res pure-volume mode (u_seedParams.w < 0.5) + full-res fallback mode
//   - Exact linear scene-depth occlusion & bright-background optical adaptation
// ============================================================================

in vec3 v_viewPos;

uniform sampler2D texture0;       // 528x528 packed 64^3 seamless RGBA8 3D noise atlas
uniform sampler2D u_sceneTex;     // Pre-burst scene snapshot or 80x45 background luma texture
uniform sampler2D u_depthTex;     // Linear view-axis scene depth (R32F, half-res native match)

uniform vec4 u_centerScale;       // xyz: world center (m), w: uniform volume scale (m)
uniform vec4 u_phaseParams;       // x: phaseT [0..1], y: frameIndex, z: maxSteps, w: adaptiveFlag
uniform vec4 u_styleParams;       // x: exposure, y: smokeDensity, z: chaos, w: refractionStrength
uniform vec4 u_burstParams;       // x: blastR, y: shellThick, z: invShellDenom, w: burstIntensity
uniform vec4 u_animParams;        // x: ringR, y: corePower, z: swirlAngle, w: volRadius
uniform vec4 u_envParams;         // x: hasScene, y: targetResX, z: targetResY, w: hasDepth
uniform vec4 u_seedParams;        // xyz: noise phase offset, w: inlineRefractFlag (0=half-res vol only, 1=inline)

uniform vec3 u_camPos;            // World-space camera position
uniform vec3 u_camR;              // Camera basis right
uniform vec3 u_camU;              // Camera basis up
uniform vec3 u_camF;              // Camera basis forward

uniform vec3 u_colCore;           // Incandescent plasma core / jet tip color
uniform vec3 u_colPrimary;        // Primary flame / energy fissure color
uniform vec3 u_colSecondary;      // Deep inner-glow / smoke-scatter color
uniform vec3 u_colSmoke;          // Dark charcoal / obsidian smoke albedo

// Frame-constant burst coefficients precomputed once per fragment (not per step)
struct VR_BurstFrame {
    float t;
    float smokeMul;
    bool  hasSmoke;
    float chaos;
    float blastR;
    float shellThick;
    float invShellDenom;
    float ringR;
    float corePower;
    float swirlSlope;
    float plasmaLife;
    float smokeLife;
    float coreFade;
    float ringLife;
    float invRingThickSq;
    float warpAmp;
    float dispAmp;
    float jetReachScale;
    float jetStart;
    float tempScale;
    float smokeExtWeight;
    float energyExtWeight;
    float shellRejectMul;
    bool  checkCore;
    vec3  smokeScatterCol;
    vec3  dirShift;
};

// Optimized 0-tap/1-tap early reject, 2-3 taps inside active detonation shell/jets/ring.
void vr_sampleBurst(vec3 p, vec2 basePxz, VR_BurstFrame bf,
                    out vec3 outSmokeLit, out vec3 outEmission, out float outExt)
{
    outSmokeLit = vec3(0.0);
    outEmission = vec3(0.0);
    outExt = 0.0;

    float rSq = dot(p, p);
    float r = sqrt(rSq);
    float invR = 1.0 / max(r, 1e-4);
    vec3 dir = p * invR;

    // Cheap tilted equatorial ring proximity test (zero trig, zero texture taps)
    vec3 rp = p;
    rp.yz = VR_RING_TILT * rp.yz;
    float ringXZ = length(rp.xz);
    bool nearRing = (bf.ringLife > 0.002) && (abs(rp.y) < 0.72) && (abs(ringXZ - bf.ringR) < 0.88);

    // Zero-tap reject when plasma & ignition core have faded and smoke is disabled
    if (!bf.hasSmoke && bf.plasmaLife <= 0.001 && !bf.checkCore && !nearRing) {
        return;
    }

    // Hollow interior empty-space skip once initial core ember cools
    if (bf.t > 0.34 && r < bf.blastR * 0.34 - 0.32 && !nearRing) {
        return;
    }

    // Zero-trig differential vorticity swirl around Y axis (exact base rotation pre-applied)
    float da = clamp(bf.swirlSlope * (r - bf.blastR), -1.1, 1.1);
    float da2 = da * da;
    float ca = 1.0 - 0.5 * da2 + (da2 * da2) * 0.0416667;
    float sa = da * (1.0 - da2 * 0.1666667);
    vec3 swirlP = vec3(ca * basePxz.x + sa * basePxz.y, p.y, -sa * basePxz.x + ca * basePxz.y);
    vec3 swirlDir = swirlP * invR;

    // Tap 1: Directional lobes & ejecta spikes
    vec4 nDir = vr_sampleNoise3D(texture0, swirlDir * 0.52 + bf.dirShift - dir * (bf.t * 0.18));

    float lobe = (nDir.r - 0.48) * 1.65 * bf.chaos;
    float sp = clamp(nDir.a * 1.24 - 0.20, 0.0, 1.0);
    float spikeMask = (sp * sp * sp) * smoothstep(0.30, 0.84, nDir.g);
    float jetReach = spikeMask * bf.jetReachScale;
    float localR = max(0.20, bf.blastR * (0.80 + 0.62 * lobe) + jetReach * 0.34);

    // Fast anisotropic outer empty-space reject after 1 tap
    float maxReach = localR + bf.shellThick * bf.shellRejectMul + jetReach * 1.35 + 0.32;
    if (r > maxReach && !nearRing) {
        return;
    }

    // Tap 2: Coarse 3D volume + 3D Domain Warping
    vec4 n1 = vr_sampleNoise3D(texture0, swirlP * 0.26 - dir * (bf.t * 0.88) + u_seedParams.yzx);
    vec3 warpVec = (vec3(n1.b, n1.g, n1.r) - 0.5) * bf.warpAmp;
    vec3 wp = swirlP + warpVec;
    float wr = length(wp);

    float coarseDisp = (n1.r - 0.48) * bf.dispAmp;
    float approxDist = abs(wr - (localR + coarseDisp));

    // Skip detail Tap 3 if clearly outside shell, jets, ring, and ignition core
    if (approxDist > bf.shellThick * bf.shellRejectMul && spikeMask < 0.04 && !nearRing && (!bf.checkCore || rSq > 0.85)) {
        return;
    }

    // Tap 3: Warped high-detail ridges & torn cavities (1-tap nearest-Z; ray is IGN-jittered + bilinearly upsampled)
    vec4 n2 = vr_sampleNoise3DFast(texture0, wp * 0.52 - dir * (bf.t * 1.32) + u_seedParams.zxy);

    float billowDisp = (n1.r * 0.55 + n2.r * 0.45 - 0.48) * bf.dispAmp;
    float distToShell = wr - (localR + billowDisp);
    float shellEnv = exp(-(distToShell * distToShell) * bf.invShellDenom);

    float outerBias = smoothstep(-bf.shellThick * 0.55, bf.shellThick * 0.40, distToShell);
    float innerBias = 1.0 - outerBias;

    // 1) Optional shredded dark smoke plumes (completely skipped when smokeDensity == 0)
    float smokeDensity = 0.0;
    if (bf.hasSmoke) {
        float cavityMask = smoothstep(0.36, 0.80, n1.r * 0.52 + n2.g * 0.48 + (nDir.r - 0.46) * 0.38);
        smokeDensity = shellEnv * cavityMask * (0.40 + 0.95 * outerBias) * bf.smokeLife * 2.55;
    }

    // 2) Erupting radial jets & inner torn plasma fissures
    float jetCore = 0.0;
    if (spikeMask >= 0.005) {
        float jetEnd = localR + jetReach * 1.45 + 0.22;
        float jetAlong = smoothstep(bf.jetStart, bf.jetStart + 0.45, r) * smoothstep(jetEnd, localR * 0.65, r);
        jetCore = spikeMask * jetAlong * (0.45 + 0.95 * n2.a) * bf.plasmaLife;
        if (bf.hasSmoke) {
            smokeDensity += spikeMask * jetAlong * n1.r * bf.smokeLife * 1.15;
        }
    }

    float n2a = max(n2.a, 0.0);
    float v2 = n2a * n2a;
    float veins = (v2 * sqrt(n2a)) * smoothstep(0.36, 0.84, n1.g);
    float energyDensity = shellEnv * veins * (0.35 + 1.25 * innerBias) * bf.plasmaLife * 2.75 + jetCore * 3.4;

    // Irregular, noise-carved ignition core ember
    float pinpoint = 0.0;
    if (bf.checkCore) {
        pinpoint = exp(-(wr * wr) * 3.8) * (0.45 + 0.95 * n2a) * bf.coreFade;
        energyDensity += pinpoint * 1.85;
    }
    float coreHeat = max(pinpoint * 1.45, max(jetCore * 1.15, veins * innerBias * bf.plasmaLife * 0.85));

    // 3) Shattered, turbulent equatorial shockwave arcs (reuses n1/n2 -> zero extra taps)
    if (nearRing) {
        float warpedRingR = bf.ringR + (n1.r - 0.5) * 0.85 * bf.chaos;
        float ringDist = length(vec2(ringXZ - warpedRingR, (rp.y + (n1.b - 0.5) * 0.26) * 2.55));
        float ringEnv = exp(-(ringDist * ringDist) * bf.invRingThickSq);
        float ringBreak = smoothstep(0.30, 0.78, n2.g);

        if (bf.hasSmoke) {
            smokeDensity += ringEnv * ringBreak * n1.r * bf.ringLife * 1.55;
        }
        float ringEdge = v2 * ringBreak * ringEnv * bf.ringLife * (1.0 - bf.t * 0.72);
        energyDensity += ringEdge * 1.80;
        coreHeat = max(coreHeat, ringEdge * 0.95);
    }

    float totalExt = energyDensity * bf.energyExtWeight;
    if (bf.hasSmoke) {
        smokeDensity *= bf.smokeMul;
        totalExt += smokeDensity * bf.smokeExtWeight;
    }
    if (totalExt <= 0.002 && energyDensity <= 0.002) {
        return;
    }

    if (bf.hasSmoke && smokeDensity > 0.001) {
        // Zero-extra-tap directional self-shadowing (only evaluated when smoke is enabled)
        float shadowProxy = clamp(n1.r * 0.65 + outerBias * 0.45 - n2.r * 0.20, 0.0, 1.2);
        float radialAtten = 1.0 / (0.65 + rSq * 0.90);
        float selfShadow = exp(-shadowProxy * bf.smokeMul * 1.85);
        outSmokeLit = (u_colSmoke * 0.55 + bf.smokeScatterCol * bf.corePower * radialAtten * selfShadow * 0.85) * smokeDensity;
    }

    float temp = clamp(energyDensity * bf.tempScale + coreHeat * 0.55, 0.0, 1.5);
    vec3 plasmaCol = mix(u_colSecondary, u_colPrimary, smoothstep(0.12, 0.62, temp));
    plasmaCol = mix(plasmaCol, u_colCore, smoothstep(0.88, 1.42, temp));

    outEmission = plasmaCol * min(energyDensity * 2.1, 3.2);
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

    vec3 center = u_centerScale.xyz;
    float scale = max(u_centerScale.w, 0.05);
    float invScale = 1.0 / scale;
    vec3 roLocal = (u_camPos - center) * invScale;

    float t = clamp(u_phaseParams.x, 0.0, 1.0);
    float frameIdx = u_phaseParams.y;
    int steps = clamp(int(u_phaseParams.z + 0.5), 16, 72);
    bool adaptive = (u_phaseParams.w > 0.5);

    float exposure = clamp(u_styleParams.x, 0.15, 2.5);
    float smokeMul = clamp(u_styleParams.y, 0.0, 3.0);
    float chaos = clamp(u_styleParams.z, 0.20, 2.5);
    float refrStrength = clamp(u_styleParams.w, 0.0, 2.0);
    float volRadius = max(u_animParams.w, 0.5);

    // Scene linear depth converted to ray distance in normalized local volume space
    float tSceneLocal = 1e6;
    if (hasDepth) {
        float sceneZ = textureLod(u_depthTex, sceneUV, 0.0).r;
        if (sceneZ > 0.06 && sceneZ < 450.0) {
            float fragViewZ = max(-v_viewPos.z, 1e-4);
            float tSceneWorld = sceneZ * (camToFragLen / fragViewZ);
            tSceneLocal = tSceneWorld * invScale;
        }
    }

    // Analytic tight volume bounding sphere ray clipping
    vec2 bounds = vr_intersectSphere(roLocal, rd, volRadius);
    bool hitVol = (bounds.y > 0.0);
    float tMin = hitVol ? max(0.0, bounds.x) : 0.0;
    float tMax = hitVol ? min(bounds.y, tSceneLocal) : 0.0;
    if (!inlineRefract && tMax <= tMin) discard;

    // Background brightness probe for bright-daylight optical adaptation (1 cheap tap)
    vec3 bgOrig = vec3(0.0);
    float brightBg = 0.0;
    if (hasScene) {
        bgOrig = min(textureLod(u_sceneTex, sceneUV, 0.0).rgb, vec3(4.0));
        brightBg = smoothstep(0.24, 0.85, vr_luma(bgOrig));
    }

    // Optional inline refraction (only in direct full-res fallback mode; half-res uses full-res refract pass)
    vec3 bgRefr = bgOrig;
    float refractMask = 0.0;
    if (inlineRefract && hasScene && refrStrength > 0.005) {
        float shockR = 0.45 + 3.85 * sqrt(t);
        vec2 hitShock = vr_intersectSphere(roLocal, rd, shockR);
        if (hitShock.y > 0.0 && max(0.0, hitShock.x) < tSceneLocal) {
            float tHit = max(0.0, hitShock.x);
            vec3 sp = roLocal + rd * tHit;
            vec3 n = normalize(sp);
            vec3 turb = vr_sampleNoise3D(texture0, sp * 0.38 - n * (t * 1.4) + u_seedParams.xyz).rgb - 0.5;
            float om = 1.0 - abs(dot(n, -rd));
            float grazing = (om * om) * (0.4 + 1.15 * length(turb));
            float shockStrength = 0.075 * exp(-t * 2.8) * (1.0 - smoothstep(0.72, 1.0, t)) * refrStrength;
            vec3 dRd = (n * 0.48 + turb * 1.25) * grazing * shockStrength;
            vec2 uvOff = vec2(dot(dRd, u_camR), dot(dRd, u_camU)) * 0.75;
            vec2 refrUV = clamp(sceneUV + uvOff, vec2(0.002), vec2(0.998));
            bgRefr = min(textureLod(u_sceneTex, refrUV, 0.0).rgb, vec3(4.0));
            float edgeFade = smoothstep(0.0, 0.14, hitShock.y - tHit);
            refractMask = clamp(grazing * abs(shockStrength) * 10.5 * edgeFade, 0.0, 0.72);
        }
    }

    vec3 accumSmoke = vec3(0.0);
    vec3 accumEmission = vec3(0.0);
    float transmittance = 1.0;

    if (tMax > tMin) {
        // Precompute all frame-constant phase scalars once before marching
        float pGrow = min(1.0, t * 1.65);
        float ringThick = mix(0.14, 0.38, t);
        float coolFactor = smoothstep(0.22, 0.90, t);

        VR_BurstFrame bf;
        bf.t               = t;
        bf.smokeMul        = smokeMul;
        bf.hasSmoke        = (smokeMul > 0.001);
        bf.chaos           = chaos;
        bf.blastR          = u_burstParams.x;
        bf.shellThick      = u_burstParams.y;
        bf.invShellDenom   = u_burstParams.z;
        bf.ringR           = u_animParams.x;
        bf.corePower       = u_animParams.y;
        bf.swirlSlope      = -0.15 * u_animParams.z;
        bf.plasmaLife      = 1.0 - smoothstep(0.36, 0.86, t);
        bf.smokeLife       = bf.hasSmoke ? (smoothstep(0.0, 0.08, t) * (1.0 - smoothstep(0.72, 1.0, t))) : 0.0;
        bf.coreFade        = exp(-t * 5.2);
        bf.ringLife        = smoothstep(0.0, 0.06, t) * (1.0 - smoothstep(0.48, 0.94, t));
        bf.invRingThickSq  = 1.0 / max(ringThick * ringThick, 1e-4);
        bf.warpAmp         = (0.95 + 0.75 * pGrow) * chaos;
        bf.dispAmp         = (0.75 + 0.65 * pGrow) * chaos;
        bf.jetReachScale   = (0.95 + 1.55 * pGrow) * chaos;
        bf.jetStart        = bf.blastR * 0.22;
        bf.tempScale       = mix(0.88, 0.28, coolFactor);
        bf.smokeExtWeight  = 2.35 * mix(1.0, 1.06, brightBg);
        bf.energyExtWeight = mix(0.55, 0.65, brightBg);
        bf.shellRejectMul  = bf.hasSmoke ? 1.95 : 1.48;
        bf.checkCore       = (bf.coreFade > 0.012);
        bf.smokeScatterCol = mix(u_colSecondary, u_colPrimary, 0.35);
        bf.dirShift        = vec3(0.17, 0.39, 0.71) + u_seedParams.xyz;

        // Pre-apply base swirl rotation at r = blastR once before the raymarch loop
        float baseAngle = u_animParams.z * (0.85 - 0.15 * bf.blastR);
        mat2 baseSwirl = vr_rot2(baseAngle);
        vec2 roSwirlXZ = baseSwirl * roLocal.xz;
        vec2 rdSwirlXZ = baseSwirl * rd.xz;

        // Analytic hollow interior sphere intersection (strictly inside ring hole for all t > 0.34)
        float innerHoleR = (t > 0.34) ? (bf.blastR * 0.34 - 0.32) : 0.0;
        vec2 hole = (innerHoleR > 0.08) ? vr_intersectSphere(roLocal, rd, innerHoleR) : vec2(-1.0);
        bool hasHole = (hole.y > tMin && hole.x < tMax);

        // Uniform physical step size prevents oversampling grazing edges & depth-clipped slivers
        float baseDt = (2.0 * volRadius) / float(steps);
        float dt = max((tMax - tMin) / float(steps), baseDt * 0.65);
        float jitter = vr_ign(gl_FragCoord.xy, frameIdx);
        float rayT = tMin + dt * jitter;
        float stepScale = 1.0;
        int maxIter = min(72, steps + (adaptive ? 8 : 0));

        // Single-call-site raymarch loop (halves register pressure vs dual-call step-back)
        for (int i = 0; i < 72; i++) {
            if (i >= maxIter || rayT >= tMax || transmittance < 0.02) break;

            if (hasHole && rayT >= hole.x && rayT < hole.y) {
                rayT = hole.y + dt * jitter;
                stepScale = 1.0;
                if (rayT >= tMax) break;
            }

            vec3 pos = roLocal + rd * rayT;
            vec2 basePxz = roSwirlXZ + rdSwirlXZ * rayT;
            vec3 smokeLit;
            vec3 emission;
            float ext;
            vr_sampleBurst(pos, basePxz, bf, smokeLit, emission, ext);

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
                stepScale = min(stepScale * 1.42, 2.30);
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
