#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor; // Dark obsidian-emerald viscous meniscus
uniform vec3 u_bodyColor;   // Translucent Five-Venom malachite bubble film
uniform vec3 u_glowColor;   // Iridescent chartreuse-jade highlight & pop burst
uniform vec4 u_motion;      // t01, ageSec, wobbleAmp, unused
uniform vec4 u_params;      // density, emissionGain, seed, emissionPass

void main()
{
    // Unpack bubble index from U (idx*2.0 + localU) and per-bubble localT*100 from V (bucket*2.0 + localV)
    float bIdx = floor((fragTexCoord.x + 0.25) * 0.5);
    float localU = fragTexCoord.x - bIdx * 2.0;
    float lifeBucket = floor((fragTexCoord.y + 0.25) * 0.5);
    float localV = fragTexCoord.y - lifeBucket * 2.0;
    float localT = clamp(lifeBucket * 0.01, 0.0, 1.0);

    vec2 p = (vec2(localU, localV) - 0.5) * 2.0;
    float ageSec = u_motion.y;
    float wobbleAmp = u_motion.z;
    float densityMul = clamp(u_params.x, 0.15, 2.2);
    float emissionGain = max(u_params.y, 0.0);
    float seed = u_params.z + bIdx * 2.39;
    int emissionPass = int(u_params.w + 0.5);

    // Organic liquid surface wobble before pop
    float ang = atan(p.y, p.x);
    float popStart = 0.80;
    float pop01 = clamp((localT - popStart) / (1.0 - popStart), 0.0, 1.0);
    float wobble = (1.0 - pop01) * wobbleAmp * (
        0.048 * sin(ang * 2.0 + ageSec * 5.2 + seed) +
        0.032 * cos(ang * 3.0 - ageSec * 6.8 + seed * 1.7)
    );

    float r = length(p) + wobble;
    if (r >= 0.995) discard;

    // Lifecycle envelope: quick inflate -> buoyant float -> crisp pop burst ring
    float inflate = smoothstep(0.0, 0.14, localT);
    float intactMask = (1.0 - smoothstep(0.76, 0.84, r)) * (1.0 - smoothstep(0.0, 0.38, pop01));

    // Popping burst ring + splashing toxin droplets when pop01 > 0
    float ringR = mix(0.66, 0.95, pop01);
    float popRing = exp(-pow((r - ringR) / 0.055, 2.0)) * smoothstep(0.0, 0.15, pop01) * (1.0 - smoothstep(0.45, 1.0, pop01));
    float sprayNoise = smoothstep(0.56, 0.86, fbm2(vec2(ang * 3.2 + seed, r * 5.5 - pop01 * 3.0)));
    float popBurst = popRing * (0.55 + 0.75 * sprayNoise);

    // Pseudo-3D spherical thin-film optics for intact bubble
    float rNorm = clamp(r / 0.80, 0.0, 1.0);
    float sphereZ = sqrt(max(1.0 - rNorm * rNorm, 0.01));
    float fresnel = pow(clamp(1.0 - sphereZ, 0.0, 1.0), 2.15);

    // Viscous toxin pool settled at bottom of bubble + thin swirling oil-slick film
    float meniscus = (1.0 - smoothstep(-0.78, 0.25, p.y)) * (1.0 - smoothstep(0.25, 0.84, r));
    float filmNoise = fbm2(p * 2.8 + vec2(seed, -ageSec * 1.15));

    // Sharp glossy upper-left specular crescent + subtle bottom bounce dot
    vec2 specP = p - vec2(-0.28, 0.30);
    float specCrescent = exp(-dot(specP * vec2(1.45, 2.35), specP * vec2(1.45, 2.35)) * 18.0) * intactMask;
    vec2 spec2P = p - vec2(0.24, -0.30);
    float specBounce = exp(-dot(spec2P, spec2P) * 42.0) * intactMask * 0.45;

    // Subtle toxic violet-to-chartreuse thin-film iridescence on the rim
    vec3 violetTint = vec3(0.46, 0.24, 0.68);
    vec3 iridCol = mix(u_glowColor, violetTint, clamp(0.22 + 0.32 * sin(ang * 2.0 + filmNoise * 4.5 + seed), 0.0, 0.46));

    if (emissionPass != 0) {
        if (emissionGain <= 0.001) discard;
        float rimGlow = fresnel * intactMask * (0.72 + 0.35 * filmNoise);
        float glowMask = (rimGlow * 0.88 + specCrescent * 1.15 + specBounce * 0.55 + popBurst * 1.25) * inflate * densityMul;
        if (glowMask < 0.004) discard;
        vec3 hotCol = mix(iridCol, u_glowColor, clamp(popBurst * 0.9 + rimGlow * 0.4, 0.0, 1.0));
        hotCol = mix(hotCol, vec3(0.92, 1.00, 0.88), clamp(specCrescent * 0.85, 0.0, 0.85));
        vec3 glow = VFX_TonemapSafeEmission(hotCol, emissionGain, glowMask);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
        return;
    }

    // BODY pass: translucent dark-emerald shell + dark outer rim + dense lower meniscus
    // Guarantees strong bright-background visibility & darken% without looking like a flat solid ball
    float shellOutline = smoothstep(0.56, 0.80, rNorm) * intactMask;
    float centerTint   = (1.0 - smoothstep(0.0, 0.78, rNorm)) * intactMask * 0.28;
    float bodyCov = clamp((shellOutline * 0.82 + meniscus * 0.58 + centerTint + popBurst * 0.62)
                          * inflate * densityMul, 0.0, 0.92);
    if (bodyCov < 0.004) discard;

    vec3 bodyCol = mix(u_bodyColor * 0.85, u_shadowColor * 0.82, clamp(shellOutline * 0.72 + meniscus * 0.62, 0.0, 1.0));
    bodyCol = mix(bodyCol, u_bodyColor * 1.15, clamp(filmNoise * 0.35 * (1.0 - shellOutline), 0.0, 0.40));
    finalColor = VFX_ResolveBody(bodyCol, 1.0, bodyCov);
}
