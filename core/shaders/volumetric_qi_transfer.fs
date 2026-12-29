#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"
#include "core/shaders/common/volumetric_raymarch.glsl"

// ============================================================================
// volumetric_qi_transfer.fs — Pure Full-Res 3D Raymarched A->B Qi Stream/Wave
// ============================================================================
// Pure generalized 3D volumetric A->B energy transfer VFX (endpoints decoupled
// into standalone VOLUMETRIC ARCANE NODE so streams attach cleanly anywhere):
//   - 5 styles:
//       0: SINUOUS     — undulating 3D S-curve striated silk stream (Ma Khi)
//       1: DIRECT_BEAM — taut high-pressure channeled energy stream
//       2: TWIN_HELIX  — counter-rotating dual helical streams (Yin-Yang / Twin Qi)
//       3: ARC_SIPHON  — high sweeping overhead soul/leyline siphon arch
//       4: QI_WAVE     — non-continuous traveling Chưởng Khí palm blast A -> B
//   - Dual-endpoint A -> Mid -> B chromatic gradient + bright-bg adaptive carrier
//   - Counter-twisting striated aurora silk veils + braided Lorentzian silk ribbons
//     + rotating hair-thin outer sheath threads + traveling surge pulses
//   - Tight oriented bounding box (OBB) ray clipping + adaptive empty-space stride
// ============================================================================

in vec3 v_viewPos;

uniform sampler2D texture0;       // 528x528 packed 64^3 seamless RGBA8 3D noise atlas
uniform sampler2D u_sceneTex;     // Pre-VFX scene snapshot or 80x45 background luma
uniform sampler2D u_depthTex;     // Linear view-axis scene depth (R32F)

uniform vec4 u_originLen;         // xyz: world Point A (m), w: distance |B - A| (m)
uniform vec4 u_phaseParams;       // x: animTime (s), y: frameIndex, z: maxSteps, w: adaptiveFlag
uniform vec4 u_styleParams;       // x: exposure, y: smokeDensity, z: turbulence, w: refractionStrength
uniform vec4 u_streamParams;      // x: baseRadius (m), y: bendAmp (m), z: styleId (0..4), w: unused
uniform vec4 u_flowParams;        // x: front (A->B launch progress), y: pulseHead, z: lifeEnv, w: intensity
uniform vec4 u_boxMin;            // xyz: local OBB min (m), w: unused
uniform vec4 u_boxMax;            // xyz: local OBB max (m), w: flowSpeed
uniform vec4 u_envParams;         // x: hasScene, y: targetResX, z: targetResY, w: hasDepth
uniform vec4 u_seedParams;        // xyz: noise phase offset, w: inlineRefractFlag

uniform vec3 u_camPos;
uniform vec3 u_camR;
uniform vec3 u_camU;
uniform vec3 u_camF;

uniform vec3 u_dirR;              // Conduit local +X (right)
uniform vec3 u_dirU;              // Conduit local +Y (up / arch normal)
uniform vec3 u_dirF;              // Conduit local +Z (unit vector A -> B)

uniform vec3 u_colA;              // Source endpoint A chromatic hue
uniform vec3 u_colMid;            // Mid-stream chromatic hue
uniform vec3 u_colB;              // Receiver endpoint B chromatic hue
uniform vec3 u_colCore;           // Narrow incandescent filament & focal core color
uniform vec3 u_colSmoke;          // Dark absorptive miasma / ink carrier albedo

const float VQT_PI     = 3.14159265;
const float VQT_TWO_PI = 6.28318530;

struct VQT_Frame {
    int   style;
    float dist;
    float invDist;
    float animT;
    float flowSpeed;
    float baseRadius;
    float bendAmp;
    float smokeMul;
    bool  hasSmoke;
    float turb;
    float front;
    float head;
    float lifeGain;
    float w1;
    float w2;
    float shift;
    float energyExtWeight;
    float smokeExtWeight;
    float brightBg;
    vec3  seedOff;
};

float vqt_ridge(float dSq, float k)
{
    return 1.0 / (1.0 + k * dSq);
}

vec2 vqt_intersectBox(vec3 ro, vec3 rd, vec3 bmin, vec3 bmax)
{
    vec3 safeRd = vec3(
        (abs(rd.x) < 1e-6) ? 1e-6 : rd.x,
        (abs(rd.y) < 1e-6) ? 1e-6 : rd.y,
        (abs(rd.z) < 1e-6) ? 1e-6 : rd.z
    );
    vec3 invD = 1.0 / safeRd;
    vec3 t0 = (bmin - ro) * invD;
    vec3 t1 = (bmax - ro) * invD;
    vec3 lo = min(t0, t1);
    vec3 hi = max(t0, t1);
    return vec2(max(max(lo.x, lo.y), lo.z), min(min(hi.x, hi.y), hi.z));
}

vec3 vqt_evalHue(float u)
{
    vec3 ab = mix(u_colA, u_colMid, smoothstep(0.04, 0.57, u));
    return mix(ab, u_colB, smoothstep(0.48, 0.95, u));
}

// Exact 3D curved spine offset in local conduit XY plane, pinned to (0,0) at u=0 and u=1.
vec2 vqt_spineXY(float u, VQT_Frame f)
{
    float uc = clamp(u, 0.0, 1.0);
    float edge = sin(VQT_PI * uc);
    float ang = VQT_TWO_PI * uc;
    float t = f.animT;

    if (f.style == 1) {
        float sx = f.bendAmp * 0.14 * edge * (sin(ang * 2.0 - t * 3.2) + 0.45 * sin(ang * 3.0 + t * 2.1));
        float sy = f.bendAmp * 0.11 * edge * (cos(ang * 2.0 - t * 2.7) + 0.40 * sin(ang * 3.0 - t * 1.9));
        return vec2(sx, sy);
    }
    if (f.style == 2) {
        float sx = -f.bendAmp * 0.30 * sin(ang);
        float sy = f.bendAmp * 0.24 * edge * (0.75 + 0.25 * cos(ang - t * 0.9));
        return vec2(sx, sy);
    }
    if (f.style == 3) {
        float sx = -f.bendAmp * 0.52 * edge * (sin(ang - 0.2) + 0.22 * sin(ang * 2.0 - t * 1.4));
        float sy = f.bendAmp * 1.38 * edge * (1.0 + 0.10 * sin(ang * 1.5 - t * 1.1))
                 + edge * f.baseRadius * 0.18 * sin(ang * 3.0 - t * 1.8);
        return vec2(sx, sy);
    }
    if (f.style == 4) {
        float sx = -f.bendAmp * 0.24 * edge * sin(ang * 0.5);
        float sy =  f.bendAmp * 0.20 * edge * (1.0 + 0.12 * cos(ang - t * 2.4));
        return vec2(sx, sy);
    }

    // SINUOUS (0, default): Ma-Khi sculptural S-curve in 3D
    float pathX = sin(ang)
                + (0.155 + f.w1) * edge
                + (0.08 + f.w2) * sin(ang * 1.5)
                + f.shift * sin(ang * 2.0);
    float rippleX = edge * f.baseRadius * (0.28 * sin(ang * 2.5 - 1.31 * t)
                                         + 0.15 * sin(ang * 3.5 - 0.83 * t + 1.0));
    float sx = -f.bendAmp * pathX + rippleX;
    float sy = f.bendAmp * 0.36 * edge * (0.62 + 0.28 * sin(ang - t * 0.65) + 0.16 * cos(ang * 2.0 + 0.5))
             + edge * f.baseRadius * 0.18 * cos(ang * 2.5 - 1.15 * t);
    return vec2(sx, sy);
}

// Pure 3D volumetric stream/wave sample (no forced endpoint spheres or sigils).
void vqt_sampleVolume(vec3 p, VQT_Frame f,
                      out vec3 outSmokeLit, out vec3 outEmission, out float outExt)
{
    outSmokeLit = vec3(0.0);
    outEmission = vec3(0.0);
    outExt = 0.0;

    float u = p.z * f.invDist;
    bool isWave = (f.style == 4);
    float frontMask = isWave ? 1.0 : smoothstep(-0.04, 0.05, f.front - u);
    bool inWaveWin = !isWave || ((u <= f.head + 0.05) && (u >= f.head - 0.54));
    if (u <= -0.015 || u >= 1.015 || frontMask <= 0.005 || !inWaveWin) return;

    float uc = clamp(u, 0.0, 1.0);
    float edge = sin(VQT_PI * uc);
    float env = sqrt(max(edge, 0.0));
    float u2 = 2.0 * uc - 1.0;
    float u2_2 = u2 * u2;
    float env2 = max(0.0, 1.0 - u2_2 * u2_2 * u2_2);

    float ang = VQT_TWO_PI * uc;
    float roll = ang * 1.68 - f.animT * 1.80;
    float phi  = ang * 2.14 - f.animT * 1.44;

    float duHead = uc - f.head;
    float pulse = exp(-(duHead * duHead) * 85.0);
    float duTail = f.head - uc - 0.08;
    float tail = exp(-(duTail * duTail) * 20.0);

    float radMod;
    if (isWave) {
        float duRaw = clamp(f.head - uc, 0.0, 0.50);
        float headFlare = exp(-((duRaw - 0.025) * (duRaw - 0.025)) * 120.0) * 0.45;
        float tailPinch = 1.0 - 0.72 * smoothstep(0.04, 0.46, duRaw);
        radMod = (0.96 + headFlare) * tailPinch;
    } else if (f.style == 1) {
        radMod = (0.28 + 0.72 * env2) * (1.0 + 0.16 * pulse);
    } else {
        radMod = (0.14 + 0.86 * env2 + 0.14 * env) * (1.0 + 0.10 * sin(phi) + 0.047 * sin(roll * 1.8) + 0.12 * pulse);
    }
    float localR = max(f.baseRadius * radMod, 0.055);

    vec2 spine = vqt_spineXY(uc, f);
    vec2 q = p.xy - spine;

    float helixOrbit = (f.style == 2) ? ((0.30 * f.bendAmp + 0.56 * f.baseRadius) * env) : 0.0;
    float rejectR = localR * 1.82 + helixOrbit;
    float qLenSq = dot(q, q);
    if (qLenSq >= rejectR * rejectR) return;

    float invLocalR = 1.0 / localR;
    vec2 normQ = q * invLocalR;

    // Zero-tap swept parabolic crescent bow-front clip for non-continuous QI_WAVE
    float waveWakeEnv = 1.0;
    float bowDu = 0.0;
    if (isWave) {
        float rSqCheck = dot(normQ, normQ);
        bowDu = (f.head - rSqCheck * 0.115) - uc;
        if (bowDu < -0.040 || bowDu > 0.48) return;
        float leadCut = smoothstep(-0.028, 0.014, bowDu);
        float tailCut = 1.0 - smoothstep(0.050, 0.47, bowDu);
        float endGate = smoothstep(-0.02, 0.05, f.head) * (1.0 - smoothstep(1.00, 1.30, f.head));
        waveWakeEnv = leadCut * tailCut * endGate;
        if (waveWakeEnv <= 0.004) return;
    }

    // Counter-twisting advected 3D coordinates flowing A -> B
    vec2 qA = vr_rot2(uc * 4.6 - f.animT * 1.95) * normQ;
    vec2 qB = vr_rot2(-uc * 3.4 + f.animT * 1.40) * normQ;

    // Tap 1 (trilinear 3D): Primary vapor & shear warp field
    vec3 uvw1 = vec3(qA * 0.42, p.z * 0.28 - f.animT * (1.18 * f.flowSpeed)) + f.seedOff;
    vec4 n1 = vr_sampleNoise3D(texture0, uvw1);

    // Tap 2 (fast 1-tap): Secondary counter-sheared vapor & fine ridges
    vec2 shear = (n1.gb - 0.5) * (0.44 * f.turb);
    vec3 uvw2 = vec3((qB + shear) * 0.58, p.z * 0.42 - f.animT * (0.86 * f.flowSpeed) + 0.43) + f.seedOff.yzx;
    vec4 n2 = vr_sampleNoise3DFast(texture0, uvw2);

    // Clean feathered taper at A (u=0) and B (u=1) so stream terminates gracefully without endpoint orbs
    float endTaper = isWave
        ? (smoothstep(0.0, 0.04, uc) * (1.0 - smoothstep(0.95, 1.0, uc)))
        : (smoothstep(0.0, 0.055, uc) * (1.0 - smoothstep(0.945, 1.0, uc)));
    float streamPower = isWave
        ? (1.28 * waveWakeEnv * endTaper * f.lifeGain)
        : ((0.80 + 0.14 * sin(roll * 0.82 + 0.8) + 0.09 * cos(ang * 3.1 - f.animT * 3.15)
           + 0.26 * tail + 0.30 * pulse) * endTaper * frontMask * f.lifeGain);

    float energyDensity = 0.0;
    float coreHeat = 0.0;
    float smokeDensity = 0.0;
    float strandHueBias = 0.0;

    if (isWave) {
        // QI_WAVE (Chưởng Khí): Aerodynamic swept crescent bow-shock lip + compact focused palm heart
        // + long trailing braided silk comet wake (100% detached from A!)
        float rSqN = dot(normQ, normQ);
        float rN = sqrt(rSqN);
        float radEnv = 1.0 - smoothstep(0.75, 1.55, rN);

        // Razor-sharp curved bow-shock crest sweeping backward with r^2
        float bowWarped = bowDu + (n1.r - 0.5) * 0.022 * f.turb;
        float rimRing = smoothstep(0.18, 0.65, rN);
        float bowRim = (1.65 * vqt_ridge(bowWarped * bowWarped, 1650.0)
                      + 0.45 * vqt_ridge(bowWarped * bowWarped, 240.0))
                     * exp(-rSqN * 0.95) * (0.48 + 0.65 * rimRing) * (0.55 + 0.85 * n2.a);

        // Focused compact incandescent palm heart right at leading centerline tip (not a fat round ball!)
        float dCoreU = bowDu - 0.028;
        float palmCore = exp(-(dCoreU * dCoreU) * 260.0 - rSqN * 7.2) * (0.78 + 0.52 * n1.g);

        // Longer aerodynamic braided silk slipstream trailing off the crescent lip
        float wakeFrac = clamp(bowDu / 0.45, 0.0, 1.0);
        float twW = uc * 8.5 - f.animT * 3.8;
        float wS = (normQ.x * cos(twW) + normQ.y * sin(twW)) + (n1.g - 0.5) * (0.48 * f.turb);
        float rStr = 1.0 - abs(fract(wS * 3.4 + n1.r * 1.35 - p.z * 0.22) * 2.0 - 1.0);
        float slipVeil = (0.10 + 0.78 * pow(rStr, 4.2)) * exp(-rSqN * 1.55) * (0.45 + 0.75 * n2.r);

        vec2 w1 = normQ - vec2(cos(twW), sin(twW)) * (0.52 * (0.30 + 0.70 * wakeFrac)) + (n2.gb - 0.5) * 0.22;
        vec2 w2 = normQ + vec2(cos(twW * 1.2 + 1.5), sin(twW * 1.2 + 1.5)) * (0.58 * (0.30 + 0.70 * wakeFrac)) + (n1.gb - 0.5) * 0.22;
        vec2 w3 = normQ - vec2(sin(twW * 1.6), cos(twW * 1.6)) * (0.28 * wakeFrac) + (n1.rb - 0.5) * 0.16;
        float wakeRibs = (1.12 * vqt_ridge(dot(w1, w1), 280.0)
                        + 0.96 * vqt_ridge(dot(w2, w2), 300.0)
                        + 0.75 * vqt_ridge(dot(w3, w3), 380.0)) * (0.45 + 0.85 * n2.a);

        energyDensity = (bowRim * 1.28 + palmCore * 1.35 + slipVeil * 1.05 + wakeRibs * 1.15) * radEnv * streamPower;
        coreHeat = (bowRim * 1.15 + palmCore * 1.25 + wakeRibs * 0.58) * radEnv * streamPower;

        if (f.hasSmoke) {
            float wakeBias = smoothstep(0.01, 0.14, bowDu);
            float cavity = pow(smoothstep(0.22, 0.84, n1.r * 0.52 + n2.g * 0.48), 1.5);
            smokeDensity = exp(-rSqN * 1.30) * radEnv * (0.22 + 1.15 * cavity) * (0.35 + 0.85 * wakeBias) * f.smokeMul * streamPower * 1.55;
        }
    } else if (f.style == 2) {
        // TWIN_HELIX: Two razor-silky counter-orbiting volumetric strands spiraling A -> B
        float hAng = uc * VQT_TWO_PI * 2.25 - f.animT * 2.65;
        vec2 hVec = vec2(cos(hAng), sin(hAng)) * (helixOrbit * invLocalR);
        vec2 d1 = normQ - hVec + (n1.gb - 0.5) * (0.28 * f.turb);
        vec2 d2 = normQ + hVec + (n2.gb - 0.5) * (0.28 * f.turb);
        float d1Sq = dot(d1, d1);
        float d2Sq = dot(d2, d2);

        float w1 = d1.x * cos(hAng) + d1.y * sin(hAng) + (n1.r - 0.5) * 0.35;
        float w2 = d2.x * cos(-hAng) + d2.y * sin(-hAng) + (n2.r - 0.5) * 0.35;
        float stria1 = pow(1.0 - abs(fract(w1 * 3.2 + n2.g * 0.8) * 2.0 - 1.0), 4.0) * exp(-d1Sq * 2.4);
        float stria2 = pow(1.0 - abs(fract(w2 * 3.2 + n1.g * 0.8) * 2.0 - 1.0), 4.0) * exp(-d2Sq * 2.4);

        float s1 = (1.35 * vqt_ridge(d1Sq, 165.0) + 0.52 * vqt_ridge(d1Sq, 22.0) + 0.65 * stria1) * (0.48 + 0.78 * n2.a);
        float s2 = (1.35 * vqt_ridge(d2Sq, 165.0) + 0.52 * vqt_ridge(d2Sq, 22.0) + 0.65 * stria2) * (0.48 + 0.78 * n1.g);
        float centerBridge = exp(-dot(normQ, normQ) * 3.2) * (0.16 + 0.45 * n1.r * n2.a);
        float silk = s1 + s2 + centerBridge * (0.40 + 0.65 * pulse);

        strandHueBias = clamp((s2 - s1) / max(s1 + s2 + 0.12, 0.16), -1.0, 1.0) * 0.44;
        energyDensity = silk * 1.35 * streamPower;
        coreHeat = (vqt_ridge(min(d1Sq, d2Sq), 220.0) * (1.15 + 0.65 * pulse) + (s1 + s2) * 0.25) * streamPower;

        if (f.hasSmoke) {
            float minDSq = min(d1Sq, d2Sq);
            float auraEnv = exp(-minDSq * 1.8) + exp(-dot(normQ, normQ) * 1.1) * 0.35;
            float carve = pow(smoothstep(0.24, 0.84, n1.r * 0.55 + n2.g * 0.45), 1.5);
            smokeDensity = auraEnv * carve * f.smokeMul * streamPower * 1.35;
        }
    } else {
        // SINUOUS (0), DIRECT_BEAM (1), ARC_SIPHON (3):
        // Striated translucent silk veils + 3 incandescent braided ribbons + 2 rotating outer sheath threads
        float rSqN = dot(normQ, normQ);
        float rN = sqrt(rSqN);
        float radEnv = 1.0 - smoothstep(0.68, 1.52, rN);

        float twA = ang * 1.15 - f.animT * 1.25;
        float twB = -ang * 0.95 + f.animT * 0.92 + 1.4;
        float cA = cos(twA), sA = sin(twA);
        float cB = cos(twB), sB = sin(twB);
        float wA = (normQ.x * cA + normQ.y * sA) + (n1.g - 0.5) * (0.48 * f.turb) + (n2.b - 0.5) * 0.16;
        float wB = (normQ.x * cB + normQ.y * sB) + (n2.g - 0.5) * (0.48 * f.turb) + (n1.b - 0.5) * 0.16;

        float rStrA = 1.0 - abs(fract(wA * 3.4 + n1.r * 1.35 - p.z * 0.16) * 2.0 - 1.0);
        float rStrB = 1.0 - abs(fract(wB * 3.1 + n2.r * 1.25 - p.z * 0.12 + 0.37) * 2.0 - 1.0);
        float striaA = (0.10 + 0.78 * pow(rStrA, 4.5)) * exp(-wA * wA * 4.2) * (0.42 + 0.72 * n1.r);
        float striaB = (0.08 + 0.68 * pow(rStrB, 4.5)) * exp(-wB * wB * 4.6) * (0.40 + 0.68 * n2.r);
        float sheetFil = (0.68 * vqt_ridge(wA * wA, 220.0) + 0.24 * vqt_ridge(wA * wA, 26.0)) * (0.40 + 0.75 * n1.g)
                       + (0.56 * vqt_ridge(wB * wB, 185.0) + 0.20 * vqt_ridge(wB * wB, 22.0)) * (0.38 + 0.72 * n2.g);
        float veil = (striaA + striaB + sheetFil) * exp(-rSqN * 1.35);

        float wScale = (f.style == 1) ? 0.18 : 0.42;
        float p1 = ang * 1.35 - f.animT * 2.05;
        float p2 = -ang * 1.75 + f.animT * 1.65 + 2.1;
        float p3 = ang * 2.25 - f.animT * 2.45 + 4.2;

        vec2 z1 = normQ - vec2(cos(p1), sin(p1)) * (wScale * env) + (n2.gb - 0.5) * (0.20 * f.turb);
        vec2 z2 = normQ - vec2(cos(p2), sin(p2)) * (wScale * 0.85 * env) + (n1.gb - 0.5) * (0.24 * f.turb);
        vec2 z3 = normQ - vec2(cos(p3), sin(p3)) * (wScale * 1.15 * env) + (vec2(n2.b, n1.g) - 0.5) * (0.18 * f.turb);

        float d1Sq = dot(z1, z1);
        float d2Sq = dot(z2, z2);
        float d3Sq = dot(z3, z3);

        float silk1 = (1.18 * vqt_ridge(d1Sq, 260.0) + 0.34 * vqt_ridge(d1Sq, 28.0)) * (0.42 + 0.85 * n1.g);
        float silk2 = (0.98 * vqt_ridge(d2Sq, 210.0) + 0.24 * vqt_ridge(d2Sq, 24.0)) * (0.38 + 0.82 * n2.g);
        float silk3 =  0.86 * vqt_ridge(d3Sq, 360.0) * (0.40 + 0.85 * n1.a);
        float silk = silk1 + silk2 + silk3;

        float phA = ang * 1.45 - 1.66 * f.animT + 0.32 * cos(ang * 3.0 - f.animT * 2.63);
        float phB = ang * 1.77 - 2.21 * f.animT + 0.23 * sin(ang * 4.0 - f.animT * 2.16);
        vec2 thA = normQ - vec2(cos(phA), sin(phA)) * (0.68 * env) + (n1.gb - 0.5) * 0.11;
        vec2 thB = normQ - vec2(sin(phB), cos(phB)) * (0.62 * env) + (n2.gb - 0.5) * 0.12;
        float gA = 0.22 + 0.85 * pow(0.5 + 0.5 * cos(phA * 1.4), 2.0);
        float gB = 0.20 + 0.78 * pow(0.5 + 0.5 * sin(phB), 2.0);
        float threads = gA * vqt_ridge(dot(thA, thA), 460.0) + gB * vqt_ridge(dot(thB, thB), 420.0);

        float coreRibbon = (0.20 + 0.74 * pulse + 0.24 * tail) * vqt_ridge(rSqN, (f.style == 1) ? 56.0 : 48.0);

        float rawEnergy = (veil * 0.92 + silk * 1.24 + threads * 1.22 + coreRibbon) * radEnv;
        energyDensity = rawEnergy * streamPower;

        float thinPeaks = vqt_ridge(d1Sq, 360.0) * 1.00 + vqt_ridge(d2Sq, 300.0) * 0.80
                        + threads * 1.20 + coreRibbon * (0.40 + 0.65 * pulse)
                        + sheetFil * 0.42;
        coreHeat = thinPeaks * radEnv * streamPower;

        if (f.hasSmoke) {
            float smokeEnv = exp(-rSqN * 1.25) * radEnv;
            float cavity = pow(smoothstep(0.24, 0.84, n1.r * 0.52 + n2.g * 0.48), 1.65);
            smokeDensity = smokeEnv * (0.18 + 1.15 * cavity) * f.smokeMul * streamPower * 1.45;
        }
    }

    float ext = energyDensity * f.energyExtWeight + smokeDensity * f.smokeExtWeight;
    if (ext <= 0.002 && energyDensity <= 0.002) return;

    float uCol = clamp(uc + 0.045 * sin(roll) + strandHueBias, 0.0, 1.0);
    vec3 baseHue = vqt_evalHue(uCol);

    if (f.hasSmoke && smokeDensity > 0.001) {
        float selfShadow = exp(-smokeDensity * 0.55);
        outSmokeLit = (u_colSmoke * 0.46 + baseHue * (0.20 + 0.22 * pulse) * selfShadow) * smokeDensity;
    }

    float temp = clamp(energyDensity * 0.34 + coreHeat * 0.78, 0.0, 1.85);
    vec3 plasmaCol = mix(baseHue * 0.76, baseHue * 1.08, smoothstep(0.06, 0.48, temp));
    plasmaCol = mix(plasmaCol, u_colCore, smoothstep(0.84, 1.48, temp));

    outEmission = plasmaCol * min(energyDensity * 1.85, 3.8);
    outExt = ext;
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
    vec3 rdWorld = camToFrag / max(camToFragLen, 1e-5);

    vec3 roWorld = u_camPos - u_originLen.xyz;
    vec3 ro = vec3(dot(roWorld, u_dirR), dot(roWorld, u_dirU), dot(roWorld, u_dirF));
    vec3 rd = vec3(dot(rdWorld, u_dirR), dot(rdWorld, u_dirU), dot(rdWorld, u_dirF));

    float tScene = 1e6;
    if (hasDepth) {
        float sceneZ = textureLod(u_depthTex, sceneUV, 0.0).r;
        if (sceneZ > 0.06 && sceneZ < 450.0) {
            float fragViewZ = max(-v_viewPos.z, 1e-4);
            tScene = sceneZ * (camToFragLen / fragViewZ);
        }
    }

    vec2 boxHit = vqt_intersectBox(ro, rd, u_boxMin.xyz, u_boxMax.xyz);
    if (boxHit.y <= 0.0) discard;

    float tMin = max(0.0, boxHit.x);
    float tMax = min(boxHit.y, tScene);
    if (tMax <= tMin) discard;

    vec3 bgOrig = vec3(0.0);
    float brightBg = 0.0;
    if (hasScene) {
        bgOrig = min(textureLod(u_sceneTex, sceneUV, 0.0).rgb, vec3(4.0));
        brightBg = smoothstep(0.24, 0.85, vr_luma(bgOrig));
    }

    float exposure     = clamp(u_styleParams.x, 0.15, 2.5);
    float smokeMul     = clamp(u_styleParams.y, 0.0, 3.0);
    float turb         = clamp(u_styleParams.z, 0.20, 2.5);
    float refrStrength = clamp(u_styleParams.w, 0.0, 2.0);
    int   steps        = clamp(int(u_phaseParams.z + 0.5), 14, 64);
    bool  adaptive     = (u_phaseParams.w > 0.5);

    VQT_Frame f;
    f.style           = int(u_streamParams.z + 0.5);
    f.dist            = max(u_originLen.w, 0.25);
    f.invDist         = 1.0 / f.dist;
    f.animT           = u_phaseParams.x;
    f.flowSpeed       = max(u_boxMax.w, 0.15);
    f.baseRadius      = max(u_streamParams.x, 0.06);
    f.bendAmp         = u_streamParams.y;
    f.smokeMul        = smokeMul;
    f.hasSmoke        = (smokeMul > 0.001);
    f.turb            = turb;
    f.front           = u_flowParams.x;
    f.head            = u_flowParams.y;
    f.lifeGain        = clamp(u_flowParams.z, 0.0, 1.0) * max(u_flowParams.w, 0.0);
    f.w1              = 0.08 * sin(f.animT * 0.79);
    f.w2              = 0.08 * sin(f.animT * 0.57);
    f.shift           = 0.16 * sin(f.animT * 0.92);
    f.energyExtWeight = mix(0.28, 1.55, brightBg);
    f.smokeExtWeight  = mix(0.36, 2.25, brightBg);
    f.brightBg        = brightBg;
    f.seedOff         = u_seedParams.xyz;

    vec3 bgRefr = bgOrig;
    float refractMask = 0.0;
    if (inlineRefract && hasScene && refrStrength > 0.005) {
        float tMid = 0.5 * (tMin + tMax);
        vec3 sp = ro + rd * tMid;
        float uMid = clamp(sp.z * f.invDist, 0.0, 1.0);
        vec2 dq = sp.xy - vqt_spineXY(uMid, f);
        float dTube = length(dq) / max(f.baseRadius * 1.35, 0.12);
        float waveMask = (f.style == 4)
            ? (smoothstep(-0.04, 0.03, f.head - uMid) * (1.0 - smoothstep(0.08, 0.45, f.head - uMid)))
            : smoothstep(-0.03, 0.06, f.front - uMid);
        float mask = exp(-dTube * dTube * 2.1) * f.lifeGain * waveMask;
        if (mask > 0.04) {
            vec3 nNoise = vr_sampleNoise3DFast(texture0, sp * 0.65 - vec3(0.0, 0.0, f.animT * 0.8) + f.seedOff).rgb - 0.5;
            vec2 uvOff = nNoise.xy * (0.018 * mask * refrStrength);
            vec2 refrUV = clamp(sceneUV + uvOff, vec2(0.002), vec2(0.998));
            bgRefr = min(textureLod(u_sceneTex, refrUV, 0.0).rgb, vec3(4.0));
            refractMask = clamp(mask * refrStrength * 0.30, 0.0, 0.40);
        }
    }

    vec3 accumSmoke = vec3(0.0);
    vec3 accumEmission = vec3(0.0);
    float transmittance = 1.0;

    float dt = max((tMax - tMin) / float(steps), f.baseRadius * 0.11);
    float jitter = vr_ign(gl_FragCoord.xy, u_phaseParams.y);
    float rayT = tMin + dt * jitter;
    float stepScale = 1.0;
    int maxIter = min(64, steps + (adaptive ? 8 : 0));

    for (int i = 0; i < 64; i++) {
        if (i >= maxIter || rayT >= tMax || transmittance < 0.03) break;

        vec3 pos = ro + rd * rayT;
        vec3 smokeLit;
        vec3 emission;
        float ext;
        vqt_sampleVolume(pos, f, smokeLit, emission, ext);

        if (ext > 0.002 || (emission.r + emission.g + emission.b) > 0.003) {
            if (adaptive && stepScale > 1.06) {
                rayT = max(tMin, rayT - dt * (stepScale * 0.62));
                stepScale = 1.0;
                continue;
            }
            float curDt = min(dt * stepScale, tMax - rayT);
            float safeExt = max(ext, 1e-4);
            float stepTrans = exp(-safeExt * curDt);
            float integ = (safeExt > 0.005) ? ((1.0 - stepTrans) / safeExt) : curDt;
            accumSmoke    += transmittance * smokeLit * integ;
            accumEmission += transmittance * emission * integ;
            transmittance *= stepTrans;
            stepScale = 1.0;
        } else if (adaptive) {
            stepScale = min(stepScale * 1.46, 2.35);
        }

        rayT += dt * stepScale;
    }

    float coverage = 1.0 - transmittance;
    float emitMax = max(accumEmission.r, max(accumEmission.g, accumEmission.b));
    if (coverage <= 0.002 && emitMax <= 0.002 && refractMask <= 0.003) discard;

    vec3 bodyStraight;
    float outAlpha;
    vec3 emitLin;
    vr_prepareVolumeOutputs(accumSmoke, accumEmission, transmittance,
                            bgRefr, refractMask, exposure, brightBg,
                            bodyStraight, outAlpha, emitLin);
    finalColor = VFX_ResolvePremultiplied(bodyStraight, 1.0, outAlpha, emitLin, 1.0, 1.0);
}
