#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor;
uniform vec3 u_bodyColor;
uniform vec3 u_glowColor;
uniform vec4 u_motion; // t01, ageSec, spinRad, mode (0=projectile, 1=stamp)
uniform vec4 u_params; // density, emissionGain, seed, erode01
uniform vec4 u_render; // emissionPass, mirrorX, rimWeight, pad

float ps_smin(float a, float b, float k)
{
    float h = clamp(0.5 + 0.5 * (b - a) / max(k, 1e-4), 0.0, 1.0);
    return mix(b, a, h) - k * h * (1.0 - h);
}

float ps_sdCapsule(vec2 p, vec2 a, vec2 b, float rA, float rB)
{
    vec2 pa = p - a;
    vec2 ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-5), 0.0, 1.0);
    return length(pa - ba * h) - mix(rA, rB, h);
}

float ps_sdSegment(vec2 p, vec2 a, vec2 b)
{
    vec2 pa = p - a;
    vec2 ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-5), 0.0, 1.0);
    return length(pa - ba * h);
}

// Analytic open martial palm SDF in normalized [-1, 1] local space (+Y = fingertips).
// Returns vec2(signedDist, meridianDist) where meridianDist tracks the Lao Gong core
// and 5 finger qi channels.
vec2 ps_palmField(vec2 p)
{
    // Palm heel + metacarpal base (slightly broader across knuckles)
    float heel = ps_sdCapsule(p, vec2(-0.02, -0.34), vec2(0.01, -0.02), 0.21, 0.27);
    float padL = ps_sdCapsule(p, vec2(-0.14, -0.18), vec2(-0.18, 0.06), 0.14, 0.13);
    float padR = ps_sdCapsule(p, vec2( 0.13, -0.16), vec2( 0.17, 0.04), 0.14, 0.12);
    float palm = ps_smin(heel, ps_smin(padL, padR, 0.09), 0.10);

    // 5 splayed martial fingers (thumb on -X, index..pinky fanning across +Y)
    vec2 core = vec2(-0.01, -0.14);
    vec2 thumbA = vec2(-0.20, -0.15), thumbB = vec2(-0.48,  0.07);
    vec2 idxA   = vec2(-0.19,  0.08), idxB   = vec2(-0.27,  0.54);
    vec2 midA   = vec2(-0.04,  0.11), midB   = vec2(-0.04,  0.64);
    vec2 rngA   = vec2( 0.11,  0.09), rngB   = vec2( 0.17,  0.56);
    vec2 pnkA   = vec2( 0.23,  0.02), pnkB   = vec2( 0.36,  0.39);

    float dThumb = ps_sdCapsule(p, thumbA, thumbB, 0.078, 0.048);
    float dIdx   = ps_sdCapsule(p, idxA,   idxB,   0.064, 0.040);
    float dMid   = ps_sdCapsule(p, midA,   midB,   0.068, 0.042);
    float dRng   = ps_sdCapsule(p, rngA,   rngB,   0.062, 0.038);
    float dPnk   = ps_sdCapsule(p, pnkA,   pnkB,   0.054, 0.034);

    float fingers = min(dThumb, min(min(dIdx, dMid), min(dRng, dPnk)));
    float dPalm = ps_smin(palm, fingers, 0.055);

    // Meridian qi veins from Lao Gong core through all 5 fingertips
    float v0 = ps_sdSegment(p, core, thumbB);
    float v1 = ps_sdSegment(p, core, idxB);
    float v2 = ps_sdSegment(p, core, midB);
    float v3 = ps_sdSegment(p, core, rngB);
    float v4 = ps_sdSegment(p, core, pnkB);
    float veins = min(v0, min(min(v1, v2), min(v3, v4)));

    return vec2(dPalm, veins);
}

void main()
{
    vec2 pLocal = (fragTexCoord - 0.5) * 2.0;
    float rNorm = length(pLocal);
    if (rNorm > 1.0) discard;

    float t = clamp(u_motion.x, 0.0, 1.0);
    float ageSec = u_motion.y;
    float spin = u_motion.z;
    bool isStamp = (u_motion.w > 0.5);

    float densityMul = clamp(u_params.x, 0.1, 2.2);
    float emissionGain = max(u_params.y, 0.0);
    float seed = u_params.z;
    float erode = clamp(u_params.w, 0.0, 1.0);

    int emissionPass = int(u_render.x + 0.5);
    float mirrorX = (u_render.y > 0.5) ? -1.0 : 1.0;
    float rimWeight = clamp(u_render.z, 0.0, 2.0);

    // Subtle rotation for projectile/spinning cast; upright for stamp
    float cS = cos(spin), sS = sin(spin);
    vec2 p = vec2(pLocal.x * cS - pLocal.y * sS, pLocal.x * sS + pLocal.y * cS);
    p.x *= mirrorX;

    // 2-stage organic domain warp so the palm reads as living calligraphic qi/venom ink
    vec2 nUv = p * 2.6 + vec2(seed, seed * 0.61) - vec2(0.0, ageSec * 0.65);
    float n1 = fbm2(nUv);
    float n2 = fbm2(nUv * 1.9 + vec2(n1 * 1.35, -ageSec * 0.85));
    vec2 pWarped = p * 1.08 + (vec2(n1, n2) - 0.5) * 0.065;

    vec2 field = ps_palmField(pWarped);
    float dPalm = field.x;
    float dVein = field.y;

    float aa = clamp(fwidth(dPalm) * 1.15, 0.008, 0.045);

    // Core solid palm body + ragged wispy outer ink skirt
    float palmMask = 1.0 - smoothstep(-aa, aa + 0.025, dPalm);
    float skirtNoise = smoothstep(0.32, 0.78, n2 * 0.65 + n1 * 0.45);
    float inkSkirt = (1.0 - smoothstep(0.0, 0.24, max(dPalm, 0.0))) * skirtNoise * 0.68;

    // Asymmetric outer pressure shock-crescent framing the palm
    float ang = atan(p.y, p.x);
    float ringR = 0.78 + (n1 - 0.5) * 0.08;
    float ringBand = exp(-pow((rNorm - ringR) / 0.075, 2.0));
    float ringBreak = smoothstep(0.24, 0.76, fbm2(vec2(ang * 2.4 + ageSec * 1.1, rNorm * 4.0 + seed)));
    float outerRing = ringBand * ringBreak * rimWeight;

    // Lao Gong palm-heart vortex + pulsing meridian veins racing toward fingertips
    float coreDist = length(pWarped - vec2(-0.01, -0.14));
    float laoGong = exp(-coreDist * coreDist * 26.0);
    float pulseWave = 0.65 + 0.35 * sin(coreDist * 14.0 - ageSec * 11.0);
    float veinLine = exp(-pow(dVein / 0.024, 2.0)) * palmMask * pulseWave;
    float palmEdgeGlow = exp(-pow(dPalm / 0.036, 2.0)) * (0.55 + 0.45 * n2);

    // Smooth lifecycle envelope + organic erosion from fingertips/rim inward
    float fadeIn  = isStamp ? smoothstep(0.0, 0.08, t) : smoothstep(0.0, 0.16, t);
    float fadeOut = 1.0 - smoothstep(isStamp ? 0.58 : 0.72, 1.0, t);
    float life = fadeIn * fadeOut;

    float erodeField = n2 * 0.62 + (1.0 - clamp(rNorm, 0.0, 1.0)) * 0.48;
    float erodeMask = smoothstep(erode * 0.92 - 0.14, erode * 0.92 + 0.18, erodeField);
    float outerSafety = 1.0 - smoothstep(0.88, 0.995, rNorm);

    float totalMask = life * mix(1.0, erodeMask, erode) * outerSafety;
    if (totalMask < 0.004) discard;

    if (emissionPass != 0) {
        if (emissionGain <= 0.001) discard;
        // Keep HDR emission concentrated (~25% area): meridian veins, Lao Gong heart, crisp rim
        float impactFlash = isStamp ? (1.0 + 1.15 * exp(-t * 14.0)) : 1.0;
        float glowMask = (veinLine * 1.15 + laoGong * 0.95 + palmEdgeGlow * 0.62 + outerRing * 0.58)
                       * totalMask * densityMul * impactFlash;
        if (glowMask < 0.004) discard;
        vec3 hotCol = mix(u_bodyColor, u_glowColor, clamp(veinLine * 0.85 + laoGong * 0.95 + palmEdgeGlow * 0.45, 0.0, 1.0));
        vec3 coreApex = mix(u_glowColor, vec3(1.0), 0.72);
        hotCol = mix(hotCol, coreApex, clamp(laoGong * 0.65 * (isStamp ? exp(-t * 10.0) : 0.35), 0.0, 1.0));
        vec3 glow = VFX_TonemapSafeEmission(hotCol, emissionGain, glowMask);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
        return;
    }

    // BODY pass: dense abyssal carrier so the palm silhouette darkens bright daylight/snow
    float bodyCov = clamp((palmMask * 0.92 + inkSkirt * 0.62 + outerRing * 0.48) * totalMask * densityMul, 0.0, 0.95);
    if (bodyCov < 0.004) discard;
    vec3 bodyCol = mix(u_shadowColor, u_bodyColor, clamp(palmMask * 0.48 + n1 * 0.32 + laoGong * 0.35, 0.0, 1.0));
    bodyCol = mix(bodyCol, u_shadowColor * 0.65, clamp(inkSkirt * 0.85, 0.0, 1.0));
    finalColor = VFX_ResolveBody(bodyCol, 1.0, bodyCov);
}
