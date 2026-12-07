#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor;
uniform vec3 u_bodyColor;
uniform vec3 u_glowColor;
uniform vec4 u_motion; // t01, ageSec, swirlSpeed, pulseBoost
uniform vec4 u_params; // density, emissionGain, seed, pad
uniform vec4 u_render; // emissionPass, fadeAlpha, pad, pad

void main()
{
    // fragTexCoord.x = azimuth [0..1], fragTexCoord.y = axial s [0=nose tip .. 1=trailing skirt]
    float u = fragTexCoord.x;
    float s = clamp(fragTexCoord.y, 0.0, 1.0);

    float t          = clamp(u_motion.x, 0.0, 1.0);
    float ageSec     = u_motion.y;
    float swirlSpeed = max(u_motion.z, 0.1);
    float pulseBoost = clamp(u_motion.w, 0.0, 1.5);

    float densityMul   = clamp(u_params.x, 0.1, 2.4);
    float emissionGain = max(u_params.y, 0.0);
    float seed         = u_params.z;

    int   emissionPass = int(u_render.x + 0.5);
    float fadeAlpha    = clamp(u_render.y, 0.0, 1.0);

    // Seamless periodic azimuth coordinates (no seam at u=0/1)
    float ang = u * 6.2831853;
    float swirlAng = ang + s * 3.8 - ageSec * swirlSpeed * 1.45;
    vec2 periodic = vec2(cos(swirlAng), sin(swirlAng));

    // Domain-warped supersonic slipstream & soot turbulence rushing nose -> tail
    vec2 flowUv = vec2(periodic.x * 1.85 + seed, s * 4.4 - ageSec * swirlSpeed * 2.6 + periodic.y * 0.65);
    float n1 = fbm2(flowUv);
    float n2 = fbm2(flowUv * 2.15 + vec2(n1 * 1.1, -ageSec * swirlSpeed * 1.7));

    // Fluted Mach compression ribs + trailing flame/soot tongues
    float ribs = pow(0.5 + 0.5 * cos(swirlAng * 5.0 + (n1 - 0.5) * 2.4), 2.4);
    float machRing1 = exp(-pow((s - 0.14 - 0.04 * sin(ageSec * 14.0)) / 0.065, 2.0));
    float machRing2 = exp(-pow((s - 0.42 - 0.05 * fract(ageSec * 2.8)) / 0.080, 2.0)) * (0.55 + 0.45 * n2);

    // Leading bow-shock cap (compressed hottest zone at s = 0..0.28)
    float bowCap = exp(-s * 4.6) * (0.85 + 0.35 * n1);

    // Ragged trailing edge erosion along skirt (s -> 1.0)
    float skirtCut = smoothstep(0.98 - n2 * 0.34, 0.52 - n1 * 0.18, s);
    float noseSmooth = smoothstep(0.0, 0.045, s);
    float lifeEnv = smoothstep(0.0, 0.09, t) * (1.0 - smoothstep(0.86, 1.0, t)) * fadeAlpha;

    float envelope = skirtCut * lifeEnv;
    if (envelope < 0.004) discard;

    if (emissionPass != 0) {
        if (emissionGain <= 0.001) discard;
        // Concentrate HDR emission on bow-shock nose, helical ribs, and Mach shock rings (~25-30% peak area)
        float streakCore = pow(clamp(ribs * (0.45 + 0.75 * n2), 0.0, 1.0), 1.65) * (1.0 - s * 0.65);
        float glowMask = (bowCap * (1.15 + 0.65 * pulseBoost) +
                          machRing1 * (0.85 + 0.75 * pulseBoost) +
                          machRing2 * 0.50 +
                          streakCore * 0.90) * envelope * densityMul;
        if (glowMask < 0.004) discard;

        float heat = clamp(bowCap * 1.1 + machRing1 * 0.7 + streakCore * 0.55 + pulseBoost * 0.35, 0.0, 1.0);
        vec3 hotCol = mix(u_bodyColor, u_glowColor, smoothstep(0.18, 0.82, heat));
        vec3 whiteCore = mix(u_glowColor, vec3(1.0), 0.78);
        hotCol = mix(hotCol, whiteCore, clamp((bowCap + machRing1 * 0.6) * (0.52 + 0.38 * pulseBoost), 0.0, 0.92));

        vec3 glow = VFX_TonemapSafeEmission(hotCol, emissionGain, glowMask);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
        return;
    }

    // BODY pass: dense charred-soot / burnt-crimson atmospheric wake so dive spearhead reads crisply on bright daylight
    float wakeMass = (bowCap * 0.78 + ribs * 0.58 * (0.55 + 0.45 * n1) + n2 * 0.52 * noseSmooth + machRing1 * 0.48) * envelope;
    float bodyCov = clamp(wakeMass * densityMul * 0.88, 0.0, 0.92);
    if (bodyCov < 0.004) discard;

    float colorMix = clamp(bowCap * 0.55 + ribs * 0.32 * (1.0 - s * 0.55) + n1 * 0.22, 0.0, 1.0);
    vec3 bodyCol = mix(u_shadowColor, u_bodyColor, colorMix);
    bodyCol = mix(bodyCol, u_shadowColor * 0.60, smoothstep(0.45, 0.95, s) * 0.65);
    finalColor = VFX_ResolveBody(bodyCol, 1.0, bodyCov);
}
