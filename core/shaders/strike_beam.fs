#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor;
uniform vec3 u_bodyColor;
uniform vec3 u_coreColor;
uniform vec4 u_motion;   // t01, ageSec, strikeHead, seed
uniform vec4 u_render;   // intensity, emission, premultiply, boltJitter

void main()
{
    float u = clamp(fragTexCoord.x, 0.0, 1.0);
    float v = clamp(fragTexCoord.y, 0.0, 1.0);
    float t = clamp(u_motion.x, 0.0, 1.0);
    float ageSec = u_motion.y;
    float strikeHead = clamp(u_motion.z, 0.0, 1.05);
    float seed = u_motion.w;

    float intensity = clamp(u_render.x, 0.0, 2.5);
    float emissionGain = max(u_render.y, 0.0);
    float premul = u_render.z;
    float boltJitter = max(u_render.w, 0.0);

    // Top-to-bottom strike descent matching HTML lines 914-935
    float verticalMask = smoothstep(1.0 - strikeHead - 0.08, 1.0 - strikeHead + 0.06, v);
    float fadeOut = 1.0 - smoothstep(0.32, 0.88, t);
    float life = verticalMask * fadeOut;

    float x = (u - 0.5) * 2.0;
    float absX = abs(x);
    float edgeMask = 1.0 - smoothstep(0.45, 0.96, absX);

    // Continuous downward scrolling jagged lightning filament
    float n1r = vnoise(vec2(v * 11.5 - ageSec * 4.6 + seed, 1.25));
    float n1g = vnoise(vec2(v * 9.5 - ageSec * 4.2 + seed + 3.1, 2.5));
    float n2b = vnoise(vec2(v * 25.0 - ageSec * 7.4 + seed * 1.7, 4.71));
    float boltOffset = ((n1r - 0.5) * 0.34 + (n2b - 0.5) * 0.16) * boltJitter;

    // Sharp HTML exponential profiles (exp(-d*26), exp(-|x|*7), exp(-|x|*2.8))
    float bolt = exp(-abs(x - boltOffset) * 26.0);
    float shaftCore = exp(-absX * 7.5) * 0.62;
    float outerAura = (exp(-absX * 2.8) * 0.45 + exp(-absX * 1.5) * 0.12) * smoothstep(0.0, 0.14, v);

    float vEnv = smoothstep(0.0, 0.04, v) * (1.0 - smoothstep(0.72, 1.0, v));
    float groundFlare = 1.0 + exp(-v * 9.0) * exp(-absX * 4.5) * 0.95;

    float lum = (bolt * 1.35 + shaftCore + outerAura) * vEnv * groundFlare * life * edgeMask * (0.85 + 0.25 * n1g) * intensity;

    if (premul > 0.5) {
        vec3 col = mix(u_bodyColor, u_coreColor, clamp(bolt + shaftCore, 0.0, 1.0));
        vec3 glow = VFX_TonemapSafeEmission(col, emissionGain * 0.74, lum);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
    } else {
        float wideSheath = exp(-absX * 1.9) * smoothstep(0.0, 0.12, v);
        float wideBolt = exp(-abs(x - boltOffset) * 11.5);
        float cov = clamp((wideBolt * 0.85 + shaftCore * 0.82 + wideSheath * 0.72)
                          * vEnv * groundFlare * life * edgeMask * intensity, 0.0, 0.94);
        if (cov < 0.004) discard;
        vec3 carrier = mix(u_shadowColor * 0.55, u_bodyColor * 0.75, clamp(bolt * 0.45 + shaftCore * 0.35, 0.0, 1.0));
        finalColor = VFX_ResolveBody(carrier, 1.0, cov);
    }
}
