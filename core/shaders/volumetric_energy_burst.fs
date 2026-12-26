#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"
#include "core/shaders/common/volumetric_raymarch.glsl"

// ============================================================================
// volumetric_energy_burst.fs — Volumetric Raymarched Energy Burst (Detonation)
// ============================================================================
// Dedicated Phase-2 anisotropic detonation raymarcher adapted from WebGL2 VFX:
//   - Hollow interior empty-space skip once ignition core cools
//   - Vorticity-swirled directional lobes & erupting radial plasma ejecta spikes
//   - 3D domain-warped billowing shell with shredded dark smoke cavities
//   - Torn inner plasma fissures, noise-carved ignition ember core
//   - Shattered turbulent tilted equatorial Mach shockwave ring (zero extra taps)
//   - Outward turbulent heat-haze shockwave air refraction over real 3D scene
//   - Adaptive empty-space acceleration + IGN jitter + Beer-Lambert early exit
//   - Exact linear scene-depth occlusion & bright-background optical adaptation
// ============================================================================

in vec3 v_viewPos;

uniform sampler2D texture0;       // 528x528 packed 64^3 seamless RGBA8 3D noise atlas
uniform sampler2D u_sceneTex;     // Sample-safe full-scene HDR snapshot (for shock refraction + bg luma)
uniform sampler2D u_depthTex;     // Full-resolution linear view-axis scene depth (R32F)

uniform vec4 u_centerScale;       // xyz: world center (m), w: uniform volume scale (m)
uniform vec4 u_phaseParams;       // x: phaseT [0..1], y: frameIndex, z: maxSteps, w: adaptiveFlag
uniform vec4 u_styleParams;       // x: exposure, y: smokeDensity, z: chaos, w: refractionStrength
uniform vec4 u_burstParams;       // x: blastR, y: shellThick, z: invShellDenom, w: burstIntensity
uniform vec4 u_animParams;        // x: ringR, y: corePower, z: swirlAngle, w: maxRadius
uniform vec4 u_envParams;         // x: hasScene, y: sceneResX, z: sceneResY, w: hasDepth
uniform vec4 u_seedParams;        // xyz: noise phase offset, w: unused

uniform vec3 u_camPos;            // World-space camera position
uniform vec3 u_camR;              // Camera basis right
uniform vec3 u_camU;              // Camera basis up
uniform vec3 u_camF;              // Camera basis forward

uniform vec3 u_colCore;           // Incandescent plasma core / jet tip color
uniform vec3 u_colPrimary;        // Primary flame / energy fissure color
uniform vec3 u_colSecondary;      // Deep inner-glow / smoke-scatter color
uniform vec3 u_colSmoke;          // Dark charcoal / obsidian smoke albedo

// Optimized 1-tap early reject, 2-3 taps inside active detonation shell/jets/ring.
void vr_sampleBurst(vec3 p, float t, float smokeMul, float chaos, float brightBg,
                    out vec3 outSmokeLit, out vec3 outEmission, out float outExt)
{
    outSmokeLit = vec3(0.0);
    outEmission = vec3(0.0);
    outExt = 0.0;

    float rSq = dot(p, p);
    float r = sqrt(rSq);
    float invR = 1.0 / max(r, 1e-4);
    vec3 dir = p * invR;

    float blastR = u_burstParams.x;
    float shellThick = u_burstParams.y;
    float invShellDenom = u_burstParams.z;
    float ringR = u_animParams.x;

    // Cheap tilted equatorial ring proximity test (zero trig, zero texture taps)
    vec3 rp = p;
    rp.yz = VR_RING_TILT * rp.yz;
    float ringXZ = length(rp.xz);
    bool nearRing = (abs(rp.y) < 0.72) && (abs(ringXZ - ringR) < 0.88) && (t < 0.94);

    // Hollow interior empty-space skip once initial core ember cools
    if (t > 0.34 && r < blastR * 0.34 - 0.32 && !nearRing) {
        return;
    }

    // Swirl coordinates around Y axis for turbulent vorticity
    vec3 swirlP = p;
    swirlP.xz = vr_rot2(u_animParams.z * (0.85 - 0.15 * r)) * swirlP.xz;
    vec3 swirlDir = swirlP * invR;

    // Tap 1: Directional lobes & ejecta spikes
    vec4 nDir = vr_sampleNoise3D(texture0, swirlDir * 0.52 + vec3(0.17, 0.39, 0.71) + u_seedParams.xyz - dir * (t * 0.18));

    float lobe = (nDir.r - 0.48) * 1.65 * chaos;
    float sp = clamp(nDir.a * 1.24 - 0.20, 0.0, 1.0);
    float spikeMask = (sp * sp * sp) * smoothstep(0.30, 0.84, nDir.g);
    float jetReach = spikeMask * (0.95 + 1.55 * min(1.0, t * 1.65)) * chaos;
    float localR = max(0.20, blastR * (0.80 + 0.62 * lobe) + jetReach * 0.34);

    // Fast anisotropic outer empty-space reject after 1 tap
    float maxReach = localR + shellThick * 1.85 + jetReach * 1.35 + 0.38;
    if (r > maxReach && !nearRing) {
        return;
    }

    // Tap 2: Coarse 3D volume + 3D Domain Warping
    vec4 n1 = vr_sampleNoise3D(texture0, swirlP * 0.26 - dir * (t * 0.88) + u_seedParams.yzx);
    float pGrow = min(1.0, t * 1.65);
    vec3 warpVec = (vec3(n1.b, n1.g, n1.r) - 0.5) * (0.95 + 0.75 * pGrow) * chaos;
    vec3 wp = swirlP + warpVec;
    float wr = length(wp);

    float coarseDisp = (n1.r - 0.48) * (0.75 + 0.65 * pGrow) * chaos;
    float approxDist = abs(wr - (localR + coarseDisp));

    // Skip detail Tap 3 if clearly outside shell, jets, ring, and core ember
    if (approxDist > shellThick * 1.95 && spikeMask < 0.04 && !nearRing && rSq > 1.1) {
        return;
    }

    // Tap 3: Warped high-detail ridges & torn cavities
    vec4 n2 = vr_sampleNoise3D(texture0, wp * 0.52 - dir * (t * 1.32) + u_seedParams.zxy);

    float billowDisp = (n1.r * 0.55 + n2.r * 0.45 - 0.48) * (0.75 + 0.65 * pGrow) * chaos;
    float distToShell = wr - (localR + billowDisp);
    float shellEnv = exp(-(distToShell * distToShell) * invShellDenom);

    // 1) Shredded dark smoke plumes with deep cavities
    float cavityMask = smoothstep(0.36, 0.80, n1.r * 0.52 + n2.g * 0.48 + (nDir.r - 0.46) * 0.38);
    float outerBias = smoothstep(-shellThick * 0.55, shellThick * 0.40, distToShell);
    float smokeLife = smoothstep(0.0, 0.08, t) * (1.0 - smoothstep(0.72, 1.0, t));
    float smokeDensity = shellEnv * cavityMask * (0.40 + 0.95 * outerBias) * smokeLife * 2.55;

    // 2) Erupting radial jets & inner torn plasma fissures
    float plasmaLife = 1.0 - smoothstep(0.36, 0.86, t);
    float jetStart = blastR * 0.22;
    float jetEnd = localR + jetReach * 1.45 + 0.22;
    float jetAlong = smoothstep(jetStart, jetStart + 0.45, r) * smoothstep(jetEnd, localR * 0.65, r);
    float jetCore = spikeMask * jetAlong * (0.45 + 0.95 * n2.a) * plasmaLife;

    smokeDensity += spikeMask * jetAlong * n1.r * smokeLife * 1.15;

    float innerBias = 1.0 - outerBias;
    float v2 = n2.a * n2.a;
    float veins = (v2 * sqrt(max(n2.a, 0.0))) * smoothstep(0.36, 0.84, n1.g);
    float energyDensity = shellEnv * veins * (0.35 + 1.25 * innerBias) * plasmaLife * 2.75;
    energyDensity += jetCore * 3.4;

    // Irregular, noise-carved ignition core ember
    float coreFade = exp(-t * 6.4);
    float pinpoint = exp(-(wr * wr) * 4.2) * (0.45 + 0.95 * n2.a) * coreFade;
    energyDensity += pinpoint * 1.45;
    float coreHeat = max(pinpoint * 1.35, max(jetCore * 1.15, veins * innerBias * plasmaLife * 0.85));

    // 3) Shattered, turbulent equatorial shockwave arcs (reuses n1/n2 -> zero extra taps)
    if (nearRing) {
        float ringLife = smoothstep(0.0, 0.06, t) * (1.0 - smoothstep(0.48, 0.94, t));
        float warpedRingR = ringR + (n1.r - 0.5) * 0.85 * chaos;
        float ringDist = length(vec2(ringXZ - warpedRingR, (rp.y + (n1.b - 0.5) * 0.26) * 2.55));
        float ringThick = mix(0.14, 0.38, t);
        float ringEnv = exp(-(ringDist * ringDist) / (ringThick * ringThick));
        float ringBreak = smoothstep(0.30, 0.78, n2.g);

        smokeDensity += ringEnv * ringBreak * n1.r * ringLife * 1.55;
        float ringEdge = v2 * ringBreak * ringEnv * ringLife * (1.0 - t * 0.72);
        energyDensity += ringEdge * 1.80;
        coreHeat = max(coreHeat, ringEdge * 0.95);
    }

    smokeDensity *= smokeMul;
    float brightExtBoost = mix(1.0, 1.36, brightBg);
    float totalExt = smokeDensity * 2.35 * brightExtBoost + energyDensity * mix(0.55, 0.78, brightBg);
    if (totalExt <= 0.002 && energyDensity <= 0.002) {
        return;
    }

    // Zero-extra-tap directional self-shadowing
    float shadowProxy = clamp(n1.r * 0.65 + outerBias * 0.45 - n2.r * 0.20, 0.0, 1.2);
    float radialAtten = 1.0 / (0.65 + rSq * 0.90);
    float selfShadow = exp(-shadowProxy * smokeMul * 1.85);
    vec3 smokeScatterCol = mix(u_colSecondary, u_colPrimary, 0.35);
    vec3 smokeLit = (u_colSmoke * 0.55 + smokeScatterCol * u_animParams.y * radialAtten * selfShadow * 0.85) * smokeDensity;

    float coolFactor = smoothstep(0.22, 0.90, t);
    float temp = clamp(energyDensity * mix(0.88, 0.28, coolFactor) + coreHeat * 0.55, 0.0, 1.5);
    vec3 plasmaCol = mix(u_colSecondary, u_colPrimary, smoothstep(0.12, 0.62, temp));
    plasmaCol = mix(plasmaCol, u_colCore, smoothstep(0.88, 1.42, temp));

    outSmokeLit = smokeLit;
    outEmission = plasmaCol * min(energyDensity * 2.1, 3.2);
    outExt = totalExt;
}

void main()
{
    vec2 sceneRes = max(u_envParams.yz, vec2(1.0));
    bool hasScene = (u_envParams.x > 0.5);
    bool hasDepth = (u_envParams.w > 0.5);

    vec2 sceneUV = gl_FragCoord.xy / sceneRes;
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
    float smokeMul = clamp(u_styleParams.y, 0.10, 3.0);
    float chaos = clamp(u_styleParams.z, 0.20, 2.5);
    float refrStrength = clamp(u_styleParams.w, 0.0, 2.0);

    float maxRadius = u_animParams.w;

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

    // Analytic tight bounding sphere ray clipping
    vec2 bounds = vr_intersectSphere(roLocal, rd, maxRadius);
    if (bounds.y <= 0.0) discard;

    float tMin = max(0.0, bounds.x);
    float tMax = min(bounds.y, tSceneLocal);
    if (tMax <= tMin) discard;

    // Background brightness probe for bright-daylight optical adaptation
    vec3 bgOrig = vec3(0.0);
    float brightBg = 0.0;
    if (hasScene) {
        bgOrig = min(textureLod(u_sceneTex, sceneUV, 0.0).rgb, vec3(4.0));
        brightBg = smoothstep(0.24, 0.85, vr_luma(bgOrig));
    }

    // Outward turbulent heat-haze shockwave air refraction over real 3D scene snapshot
    vec3 bgRefr = bgOrig;
    float refractMask = 0.0;
    if (hasScene && refrStrength > 0.005) {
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

    // Adaptive empty-space volumetric raymarching + IGN jitter + Beer-Lambert early exit
    float dt = (tMax - tMin) / float(steps);
    float jitter = vr_ign(gl_FragCoord.xy, frameIdx);
    float rayT = tMin + dt * jitter;

    vec3 accumSmoke = vec3(0.0);
    vec3 accumEmission = vec3(0.0);
    float transmittance = 1.0;
    float stepScale = 1.0;

    for (int i = 0; i < 72; i++) {
        if (i >= steps || rayT >= tMax || transmittance < 0.02) break;

        vec3 pos = roLocal + rd * rayT;
        vec3 smokeLit;
        vec3 emission;
        float ext;
        vr_sampleBurst(pos, t, smokeMul, chaos, brightBg, smokeLit, emission, ext);

        if (ext > 0.002) {
            if (adaptive && stepScale > 1.08) {
                rayT = max(tMin, rayT - dt * (stepScale * 0.5));
                stepScale = 1.0;
                pos = roLocal + rd * rayT;
                vr_sampleBurst(pos, t, smokeMul, chaos, brightBg, smokeLit, emission, ext);
            }
            if (ext > 0.002) {
                float curDt = min(dt * stepScale, tMax - rayT);
                float stepTrans = exp(-ext * curDt);
                float integ = (1.0 - stepTrans) / max(ext, 1e-4);
                accumSmoke    += transmittance * smokeLit * integ;
                accumEmission += transmittance * emission * integ;
                transmittance *= stepTrans;
            }
            stepScale = 1.0;
        } else if (adaptive) {
            stepScale = min(stepScale * 1.38, 2.35);
        }

        rayT += dt * stepScale;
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
