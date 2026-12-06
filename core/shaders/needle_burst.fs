#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor;
uniform vec3 u_bodyColor;
uniform vec3 u_coreColor;
uniform vec4 u_motion;   // t01, ageSec, rayScale, seed
uniform vec4 u_render;   // intensity, emission, premultiply, coreGlow

void main()
{
    vec2 p = (fragTexCoord - 0.5) * 2.0;
    float r = length(p);
    if (r > 1.0) discard;

    float t = clamp(u_motion.x, 0.0, 1.0);
    float ageSec = u_motion.y;
    float rayScale = max(u_motion.z, 0.25);
    float seed = u_motion.w;

    float intensity = clamp(u_render.x, 0.0, 2.5);
    float emissionGain = max(u_render.y, 0.0);
    float premul = u_render.z;
    float coreGain = max(u_render.w, 0.0);

    vec2 dir = (r > 0.0005) ? (p / r) : vec2(1.0, 0.0);
    float angle = atan(dir.y, dir.x);

    // Periodic noise along unit circle so 360-degree needle spikes have zero seam
    float nr = vnoise(dir * 3.8 + vec2(seed, 0.35 + ageSec * 0.15));
    float ng = vnoise(dir * 5.2 + vec2(-seed * 0.7, 0.35 + ageSec * 0.15));
    float nb = vnoise(dir * 7.6 + vec2(seed * 1.3, 0.52));

    // Fast squaring chain for crisp 360-degree needle spikes (pow 16 & pow 24)
    float b1 = abs(sin(angle * (22.0 * rayScale) + nr * 1.4));
    float b1_4 = b1 * b1 * b1 * b1;               // wider pow 4 silhouette for ink border
    float s1 = b1_4 * b1_4 * b1_4 * b1_4;          // pow 16 crisp emission needle

    float b2 = abs(sin(angle * (41.0 * rayScale) - ng * 2.1));
    float b2_4 = b2 * b2 * b2 * b2;               // wider pow 4
    float s2_8 = b2_4 * b2_4;                      // pow 8
    float needle2 = s2_8 * s2_8 * s2_8 * 0.72;     // pow 24

    float rayLen = 0.42 + 0.58 * nb;
    float radialFade = (1.0 - smoothstep(0.18 * rayLen, rayLen, r))
                     * smoothstep(0.03, 0.16, r)
                     * (1.0 - smoothstep(0.90, 0.995, r));
    float centerGlow = exp(-r * 4.8) * 0.42 * coreGain;

    float life = smoothstep(0.03, 0.10, t) * (1.0 - smoothstep(0.38, 0.90, t));
    float energy = (s1 + needle2) * radialFade * 1.25 + centerGlow;
    float mask = clamp(energy * life * intensity, 0.0, 1.4);

    if (premul > 0.5) {
        vec3 col = mix(u_bodyColor, u_coreColor, clamp((s1 + needle2) * 0.7 + centerGlow, 0.0, 1.0));
        vec3 glow = VFX_TonemapSafeEmission(col, emissionGain, mask * 0.82);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
    } else {
        float wideNeedles = max(b1_4 * b1 * b1, b2_4 * b2_4 * 0.65);
        float inkBacking = (wideNeedles * radialFade * 0.92 + exp(-r * 3.5) * 0.55 * coreGain) * life * intensity;
        float cov = clamp(inkBacking, 0.0, 0.94);
        if (cov < 0.004) discard;
        vec3 carrier = mix(u_shadowColor * 0.60, u_bodyColor * 0.75, clamp((s1 + needle2) * 0.55 + centerGlow * 0.4, 0.0, 1.0));
        finalColor = VFX_ResolveBody(carrier, 1.0, cov);
    }
}
