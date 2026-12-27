#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"
#include "core/shaders/common/volumetric_raymarch.glsl"

// ============================================================================
// volumetric_qi_charge.fs — Volumetric Raymarched Qi Charge (Implosion / Spiral)
// ============================================================================
// Dedicated Phase-1 implosion raymarcher adapted from WebGL2 volumetric energy VFX:
//   - Violent 3D dual-axis spiral vortex pulling qi inward toward singularity
//   - Asymmetric dark swirling mist arms with radial self-shadowing
//   - Jagged inward ridged plasma tendrils & tilted equatorial accretion inflow disc
//   - Compressing unstable focal singularity + pre-detonation compression pulse
//   - Inward gravitational lensing air refraction over real 3D scene snapshot
//   - Adaptive empty-space acceleration + IGN jitter + Beer-Lambert early exit
//   - Exact linear scene-depth occlusion & bright-background optical adaptation
// ============================================================================

in vec3 v_viewPos;

uniform sampler2D texture0;       // 528x528 packed 64^3 seamless RGBA8 3D noise atlas
uniform sampler2D u_sceneTex;     // Sample-safe full-scene HDR snapshot (for lensing + bg luma)
uniform sampler2D u_depthTex;     // Full-resolution linear view-axis scene depth (R32F)

uniform vec4 u_centerScale;       // xyz: world center (m), w: uniform volume scale (m)
uniform vec4 u_phaseParams;       // x: phaseT [0..1], y: frameIndex, z: maxSteps, w: adaptiveFlag
uniform vec4 u_styleParams;       // x: exposure, y: smokeDensity, z: chaos, w: refractionStrength
uniform vec4 u_burstParams;       // x: pullR, y: unused, z: unused, w: burstIntensity
uniform vec4 u_animParams;        // x: unused, y: corePower, z: swirlAngle, w: maxRadius
uniform vec4 u_envParams;         // x: hasScene, y: sceneResX, z: sceneResY, w: hasDepth
uniform vec4 u_seedParams;        // xyz: noise phase offset, w: radialFadeMul

uniform vec3 u_camPos;            // World-space camera position
uniform vec3 u_camR;              // Camera basis right
uniform vec3 u_camU;              // Camera basis up
uniform vec3 u_camF;              // Camera basis forward

uniform vec3 u_colCore;           // Incandescent singularity core color
uniform vec3 u_colPrimary;        // Primary plasma filament color
uniform vec3 u_colSecondary;      // Deep outer energy / scatter color
uniform vec3 u_colSmoke;          // Dark absorptive ink/ash mist color

// Returns smokeLit, emission, and total extinction separately for exact HDR + bright-bg control.
void vr_sampleCharge(vec3 p, float t, float smokeMul, float chaos, float brightBg,
                     out vec3 outSmokeLit, out vec3 outEmission, out float outExt)
{
    outSmokeLit = vec3(0.0);
    outEmission = vec3(0.0);
    outExt = 0.0;

    float rSq = dot(p, p);
    float r = sqrt(rSq);
    float invR = 1.0 / max(r, 1e-4);
    vec3 dir = p * invR;

    // Violent 3D spiral vortex pulling energy inward
    float twist = u_animParams.z;
    vec3 q = p;
    q.xz = vr_rot2(r * 2.15 - twist) * q.xz;
    q.xy = vr_rot2(r * 1.10 + twist * 0.62) * q.xy;
    vec3 qDir = q * invR;

    // Tap 1: Directional spiral streams
    vec4 nDir = vr_sampleNoise3D(texture0, qDir * 0.52 + vec3(t * 0.65, -t * 0.42, 0.21) + u_seedParams.xyz);
    float pullR = u_burstParams.x * (0.58 + 0.86 * nDir.r * (0.75 + 0.35 * chaos));

    // Early empty-space reject after 1 tap
    if (r > pullR + 0.18) return;

    // Tap 2: Inward advected filament & dark mist volume
    vec4 nIn = vr_sampleNoise3D(texture0, q * 0.38 + dir * (t * 2.85) + u_seedParams.yzx);

    float env = smoothstep(pullR, 0.08, r);
    float armMask = smoothstep(0.24, 0.78, nDir.a);

    // Dark swirling mist drawn along asymmetric spiral arms
    float smokeDensity = env * nIn.r * (0.28 + 1.55 * armMask) * smokeMul;

    // Jagged inward plasma tendrils + compressing accretion vortex
    float ridge = nIn.a * nIn.a;
    float tendrils = ridge * env * (0.26 + 1.55 * armMask) * smoothstep(0.05, 0.44, r);

    // Tilted equatorial inflow vortex disc forming as pressure climbs
    vec3 rp = p;
    rp.yz = VR_RING_TILT * rp.yz;
    float discEnv = exp(-rp.y * rp.y * 12.0) * smoothstep(pullR * 1.05, 0.12, r);
    float disc = discEnv * nIn.g * nIn.a * smoothstep(0.18, 0.85, t);

    // Unstable compressing singularity core (sharpens dramatically as t -> 1.0)
    float t2 = t * t;
    float coreTight = mix(2.2, 16.5, t2);
    float focal = exp(-rSq * coreTight) * (0.32 + 1.55 * t2) * (0.55 + 0.85 * nIn.a);

    // Pre-detonation compression pulse right before peak condensation
    float critPulse = smoothstep(0.80, 1.0, t) * exp(-rSq * 6.5) * nIn.a * 0.85;

    // Smooth entry/exit fade envelope at extreme ends so looping or one-shots never pop
    float lifeEnv = smoothstep(0.0, 0.05, t) * (1.0 - smoothstep(0.975, 1.0, t) * u_seedParams.w);
    smokeDensity *= lifeEnv;

    float energyDensity = (tendrils * 1.30 + focal * 0.95 + disc * 0.85 + critPulse) * lifeEnv;
    float brightExtBoost = mix(1.0, 1.10, brightBg);
    float totalExt = smokeDensity * 2.15 * brightExtBoost + energyDensity * mix(0.55, 0.68, brightBg);
    if (totalExt <= 0.002) return;

    // Zero-extra-tap radial self-shadowing
    float radialAtten = 1.0 / (0.45 + rSq * 1.05);
    float selfShadow = exp(-nIn.r * smokeMul * 1.65);
    vec3 smokeScatter = mix(u_colSecondary, u_colPrimary, 0.35 + 0.25 * t);
    vec3 smokeLit = (u_colSmoke * 0.55 + smokeScatter * u_animParams.y * radialAtten * selfShadow * 0.90) * smokeDensity;

    float coreHeat = focal * (0.55 + 0.95 * t) + critPulse * 1.4 + tendrils * 0.45 * t;
    float temp = clamp(energyDensity * (0.55 + 0.45 * t) + coreHeat * 0.55, 0.0, 1.5);
    vec3 plasmaCol = mix(u_colSecondary, u_colPrimary, smoothstep(0.12, 0.62, temp));
    plasmaCol = mix(plasmaCol, u_colCore, smoothstep(0.86, 1.40, temp));

    outSmokeLit = smokeLit;
    outEmission = plasmaCol * min(energyDensity * 2.15, 3.2);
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

    float refRadius = u_burstParams.x;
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

    // Background brightness probe for bright-daylight optical adaptation (1 cheap tap)
    vec3 bgOrig = vec3(0.0);
    float brightBg = 0.0;
    if (hasScene) {
        bgOrig = min(textureLod(u_sceneTex, sceneUV, 0.0).rgb, vec3(4.0));
        brightBg = smoothstep(0.24, 0.85, vr_luma(bgOrig));
    }

    // Inward gravitational lensing air refraction over real 3D scene snapshot
    vec3 bgRefr = bgOrig;
    float refractMask = 0.0;
    if (hasScene && refrStrength > 0.005) {
        float shockR = max(0.55, refRadius * 0.92);
        vec2 hitShock = vr_intersectSphere(roLocal, rd, shockR);
        if (hitShock.y > 0.0 && max(0.0, hitShock.x) < tSceneLocal) {
            float tHit = max(0.0, hitShock.x);
            vec3 sp = roLocal + rd * tHit;
            vec3 n = normalize(sp);
            vec3 turb = vr_sampleNoise3D(texture0, sp * 0.38 - n * (t * 1.4) + u_seedParams.xyz).rgb - 0.5;
            float om = 1.0 - abs(dot(n, -rd));
            float grazing = (om * om) * (0.4 + 1.15 * length(turb));
            float shockStrength = -0.065 * (0.25 + 0.75 * t) * refrStrength;
            vec3 dRd = (n * 0.48 + turb * 1.25) * grazing * shockStrength;
            vec2 uvOff = vec2(dot(dRd, u_camR), dot(dRd, u_camU)) * 0.75;
            vec2 refrUV = clamp(sceneUV + uvOff, vec2(0.002), vec2(0.998));
            bgRefr = min(textureLod(u_sceneTex, refrUV, 0.0).rgb, vec3(4.0));
            // Smooth feathered lensing edge; zero halo over flat solid calibration backgrounds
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
        vr_sampleCharge(pos, t, smokeMul, chaos, brightBg, smokeLit, emission, ext);

        if (ext > 0.002) {
            if (adaptive && stepScale > 1.06) {
                rayT = max(tMin, rayT - dt * (stepScale * 0.65));
                stepScale = 1.0;
                pos = roLocal + rd * rayT;
                vr_sampleCharge(pos, t, smokeMul, chaos, brightBg, smokeLit, emission, ext);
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
            stepScale = min(stepScale * 1.28, 1.85);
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
