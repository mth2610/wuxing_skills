#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor;
uniform vec3 u_bodyColor;
uniform vec3 u_glowColor;
uniform vec4 u_motion;    // t01, ageSec, swirl, seed
uniform vec4 u_render;    // intensity, emission, premultiply, unused

float qs_ridgeNoise(vec2 p)
{
    float n = fbm2(p);
    float r = 1.0 - abs(n * 2.0 - 1.0);
    return r * r;
}

void main()
{
    float u = clamp(fragTexCoord.x, 0.0, 1.0);
    float v = clamp(fragTexCoord.y, 0.0, 1.0);
    float t = clamp(u_motion.x, 0.0, 1.0);
    float ageSec = u_motion.y;
    float swirl = u_motion.z;
    float seed = u_motion.w;

    float intensity = clamp(u_render.x, 0.0, 2.5);
    float emissionGain = max(u_render.y, 0.0);
    float premul = u_render.z;

    // Fluid-advected UV matching HTML qiVeilMaterial with silk-fold ridges
    vec2 fUv = vec2(u * 6.2 - ageSec * (1.55 * swirl) + seed, v * 2.6 + ageSec * 0.25);
    float qx = fbm2(fUv);
    float qy = fbm2(fUv + vec2(3.7, 1.9));
    float fluidR = fbm2(fUv + vec2(qx, qy) * 0.70);
    float fluidB = fbm2(fUv * 1.9 + vec2(2.3, 4.1));
    float ridgeRaw = qs_ridgeNoise(fUv * 1.55 + (vec2(qx, qy) - 0.5) * 0.90);
    float fluidA = ridgeRaw * ridgeRaw;

    // Off-center spine (0.32) + asymmetric trailing vapor mist matching HTML lines 843-855
    float spinePos = 0.32 + (fluidR - 0.5) * 0.24;
    float distFromSpine = v - spinePos;
    float absDist = abs(distFromSpine);

    float thickStrand = exp(-absDist * 10.5);
    float bloomHalo = exp(-absDist * 4.2) * 0.38;
    float trailingMist = smoothstep(-0.10, 0.06, distFromSpine)
                       * exp(-max(0.0, distFromSpine) * 3.8)
                       * (0.42 + 0.58 * fluidA);

    float headTail = smoothstep(0.0, 0.16, u) * (1.0 - smoothstep(0.76, 1.0, u));
    float breakMod = smoothstep(0.14, 0.72, fluidA * 0.75 + fluidB * 0.45);
    float life = smoothstep(0.03, 0.15, t) * (1.0 - smoothstep(0.60, 0.94, t));

    float energy = (thickStrand * 1.12 + bloomHalo + trailingMist * 0.44) * headTail * breakMod;
    float mask = clamp(energy * life * intensity, 0.0, 1.2);

    if (premul > 0.5) {
        vec3 col = mix(u_glowColor, vec3(1.0), clamp(thickStrand, 0.0, 1.0));
        vec3 glow = VFX_TonemapSafeEmission(col, emissionGain, mask * 0.65);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
    } else {
        // Wider sumi-e ink border framing the white Qi spine so it stays crisp on white snow
        float wideSheath = exp(-absDist * 2.9) * 0.85;
        float cov = clamp((thickStrand * 0.90 + wideSheath + trailingMist * 0.78)
                          * headTail * breakMod * life * intensity, 0.0, 0.94);
        if (cov < 0.004) discard;
        vec3 carrier = mix(u_shadowColor * 0.55, u_bodyColor * 0.72, clamp(thickStrand * 0.55 + fluidA * 0.30, 0.0, 1.0));
        finalColor = VFX_ResolveBody(carrier, 1.0, cov);
    }
}
