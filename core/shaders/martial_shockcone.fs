#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec3 v_viewNormal;
in float v_layerWeight;

uniform vec4 u_bodyColor;
uniform vec4 u_glowColor;
uniform vec4 u_coreColor;
uniform float u_opacity;
uniform float u_emission;
uniform float u_t01;
uniform float u_seed;
uniform float u_premultiply;
uniform float u_swirl;
uniform int u_layer;
uniform int u_preset;

// Periodic polar value noise with integer cells per turn so there is no UV seam.
float MSC_PolarNoise(vec2 p, float period)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 w = f * f * (3.0 - 2.0 * f);
    float x0 = mod(i.x, period);
    float x1 = mod(i.x + 1.0, period);
    return mix(mix(hash2(vec2(x0, i.y)), hash2(vec2(x1, i.y)), w.x),
               mix(hash2(vec2(x0, i.y + 1.0)), hash2(vec2(x1, i.y + 1.0)), w.x), w.y);
}

float MSC_Band(float dist, float width, float pixel)
{
    return (1.0 - smoothstep(0.0, width + pixel, abs(dist))) *
           (width / (width + pixel * 0.5));
}

void main()
{
    float u = fragTexCoord.x;
    float v = fragTexCoord.y;
    float px = clamp(fwidth(v) * 0.70, 0.002, 0.14);
    float angularPx = max(fwidth(u), 0.00005);
    float t = clamp(u_t01, 0.0, 1.0);

    vec3 N = normalize(v_viewNormal);
    vec3 V = normalize(-fragPosition);
    float ndotv = abs(dot(N, V));

    float density = 0.0;
    float light = 0.0;
    float heat = 0.0;
    float hotCore = 0.0;
    float vapour = 0.18;

    if (u_layer == 0) {
        // Layer 0: Outer sculpted parabolic Mach / pressure dome & swirling wake.
        float swirlAmt = (u_preset == 1) ? (0.72 * u_swirl) : ((u_preset == 2) ? (0.24 * u_swirl) : (0.44 * u_swirl));
        float twist = u + v * (0.28 + 0.55 * v) * swirlAmt - t * (0.48 + 0.36 * swirlAmt);

        float macro = MSC_PolarNoise(vec2(u * 7.0 - t * 0.40, v * 2.4 - t * 1.6 + u_seed), 7.0);
        float ribbons = MSC_PolarNoise(vec2(twist * 15.0, v * 3.8 - t * 4.4 + u_seed * 2.3), 15.0);
        ribbons = mix(ribbons, 0.5, smoothstep(0.24, 0.68, angularPx * 15.0));
        float wisps = MSC_PolarNoise(vec2((twist + (macro - 0.5) * 0.09) * 34.0,
                                          v * 8.5 - t * 7.0 + u_seed * 5.1), 34.0);
        wisps = mix(wisps, 0.5, smoothstep(0.22, 0.65, angularPx * 34.0));

        // Softly feather the extreme grazing edge while building a rich volumetric pressure wall.
        float edgeFeather = smoothstep(0.01, 0.18, ndotv);
        float rimCondense = mix(1.05, 0.52, pow(ndotv, 1.25));

        // Organic ragged trailing wake (breaks up the rear silhouette into wind tongues).
        float trailReach = mix(0.54, 0.98, macro * 0.50 + ribbons * 0.50) * (1.0 - t * 0.10);
        float noseFade = smoothstep(0.0, 0.04, v);
        float rearCarve = 1.0 - smoothstep(trailReach * 0.44, trailReach, v);
        float boundary = noseFade * rearCarve * (1.0 - smoothstep(0.92, 1.0, v));

        // Broad pressurized bow crest + flowing longitudinal wind sheets + trailing ripple.
        float bowCenter = (u_preset == 2) ? 0.19 : 0.15;
        float bowWidth  = (u_preset == 2) ? 0.18 : 0.14;
        float bowWave = MSC_Band(v - (bowCenter + (macro - 0.5) * 0.055), bowWidth, px);
        float midRipple = MSC_Band(v - (0.44 + (macro - 0.5) * 0.09 + t * 0.10), 0.11, px) *
                          smoothstep(0.20, 0.78, ribbons);

        float sheetBody = smoothstep(0.18, 0.76, ribbons * 0.58 + macro * 0.28 + wisps * 0.14);
        float fineThreads = pow(smoothstep(0.46, 0.88, ribbons * 0.55 + wisps * 0.45), 1.8);
        float flash = 1.0 - smoothstep(0.18, 0.86, t);

        if (u_preset == 1) {
            // Qi Vortex: rich elemental pressure veil + vivid spiraling energy ribbons.
            vapour = 0.06;
            density = boundary * edgeFeather * rimCondense *
                      (bowWave * 0.95 + sheetBody * 0.82 + midRipple * 0.42);
            light = bowWave * 0.78 + fineThreads * 0.76 + midRipple * 0.36;
            heat = boundary * edgeFeather * (bowWave * (0.42 + 0.58 * ribbons) + fineThreads * 0.84) * (0.35 + 0.65 * flash);
            hotCore = bowWave * fineThreads * flash;
        } else if (u_preset == 2) {
            // Concussive Breaker: heavy billowing shock bell + dark pigmented carrier.
            vapour = 0.16;
            float billow = smoothstep(0.16, 0.76, macro * 0.58 + wisps * 0.42);
            density = boundary * edgeFeather * rimCondense *
                      (bowWave * 1.05 + billow * 0.92 + midRipple * 0.52);
            light = bowWave * 0.62 + billow * 0.32 + midRipple * 0.40;
            heat = boundary * edgeFeather * (bowWave * (0.32 + 0.48 * billow) + midRipple * 0.36) * (0.28 + 0.72 * flash);
            hotCore = bowWave * smoothstep(0.55, 0.88, macro) * flash * 0.70;
        } else {
            // Mach Punch: cohesive pressurized vapor dome + glowing bow arc + wind shear sheets.
            vapour = 0.24;
            density = boundary * edgeFeather * rimCondense *
                      (bowWave * 0.98 + sheetBody * 0.76 + midRipple * 0.48);
            light = bowWave * 0.76 + fineThreads * 0.54 + midRipple * 0.44;
            heat = boundary * edgeFeather * (bowWave * (0.48 + 0.52 * ribbons) + fineThreads * 0.48 + midRipple * 0.26) * (0.32 + 0.68 * flash);
            hotCore = bowWave * (0.48 + 0.52 * fineThreads) * flash;
        }
    } else if (u_layer == 1) {
        // Layer 1: Inner high-velocity qi core funnel (focused incandescent spine & bow arc).
        float twist = u - v * (0.58 + 0.48 * u_swirl) + t * (0.88 + 0.42 * u_swirl);
        float streams = MSC_PolarNoise(vec2(twist * 13.0, v * 5.0 - t * 6.2 + u_seed * 4.7), 13.0);
        float fine = MSC_PolarNoise(vec2(twist * 27.0, v * 9.5 - t * 8.8 + u_seed * 9.1), 27.0);
        fine = mix(fine, 0.5, smoothstep(0.24, 0.65, angularPx * 27.0));

        float edgeFeather = smoothstep(0.04, 0.26, ndotv);
        float noseFade = smoothstep(0.0, 0.06, v);
        float tailFade = 1.0 - smoothstep(0.26, 0.88, v);
        float threads = pow(smoothstep(0.38, 0.86, streams * 0.64 + fine * 0.36), 1.8);
        float noseArc = MSC_Band(v - 0.16, 0.13, px);
        float flash = 1.0 - smoothstep(0.14, 0.80, t);

        vapour = 0.04;
        density = noseFade * tailFade * edgeFeather * (noseArc * 0.78 + threads * 0.68);
        light = noseArc * 0.88 + threads * 0.80;
        heat = noseFade * tailFade * edgeFeather * (noseArc * 0.90 + threads * 0.85) * (0.40 + 0.60 * flash);
        hotCore = (noseArc * 0.85 + threads * 0.48) * flash;
    } else if (u_layer == 2) {
        // Layer 2: Trailing Mach condensation rings / pressure collars (broad feathered vapor skirt).
        float macro = MSC_PolarNoise(vec2(u * 9.0 + t * 0.45, u_seed * 1.9 + 5.0), 9.0);
        float rolls = MSC_PolarNoise(vec2(u * 21.0 - t * 1.7, v * 4.2 + u_seed * 3.7), 21.0);
        rolls = mix(rolls, 0.5, smoothstep(0.24, 0.66, angularPx * 21.0));

        float crestShift = (macro - 0.5) * 0.12;
        float distFromCrest = v - (0.30 + crestShift);
        float lip = MSC_Band(distFromCrest, 0.19, px);
        float wake = smoothstep(0.06, 0.28, v) * (1.0 - smoothstep(0.38, 0.96, v)) *
                     smoothstep(0.18, 0.76, rolls * 0.62 + macro * 0.38);
        float edgeMask = smoothstep(0.0, 0.08, v) * (1.0 - smoothstep(0.88, 1.0, v));
        float flash = 1.0 - smoothstep(0.20, 0.88, t);

        vapour = (u_preset == 1) ? 0.10 : 0.30;
        density = edgeMask * (lip * (0.68 + 0.32 * macro) + wake * 0.64);
        light = lip * 0.76 + wake * 0.32;
        heat = edgeMask * (lip * (0.40 + 0.45 * rolls) + wake * 0.16) * (0.30 + 0.70 * flash);
        hotCore = lip * smoothstep(0.48, 0.86, macro) * flash * 0.60;
    } else {
        // Layer 3: Organic tapered qi wisps / velocity sparks hugging the wake.
        float across = abs(u - 0.5) * 2.0;
        float needle = (1.0 - smoothstep(0.0, 0.88, across)) *
                       smoothstep(0.0, 0.18, v) * (1.0 - smoothstep(0.22, 1.0, v));
        float coreLine = (1.0 - smoothstep(0.0, 0.36, across)) *
                         smoothstep(0.0, 0.12, v) * (1.0 - smoothstep(0.18, 0.68, v));
        vapour = 0.06;
        density = needle * 0.72;
        light = 0.62 + 0.38 * coreLine;
        heat = needle * 0.78 + coreLine * 0.88;
        hotCore = coreLine;
    }

    float envelope = clamp(u_opacity * v_layerWeight, 0.0, 1.0);
    if (u_premultiply > 0.5) {
        vec3 baseGlow = mix(u_glowColor.rgb, vec3(0.84, 0.94, 1.0), vapour * 0.55);
        vec3 hot = mix(baseGlow, u_coreColor.rgb, clamp(hotCore, 0.0, 1.0));
        vec3 glow = VFX_TonemapSafeEmission(hot, u_emission, heat * envelope);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
    } else {
        // Deep pigmented pressure carrier so bright daylight/snow backgrounds are genuinely attenuated.
        vec3 deepCarrier = mix(u_bodyColor.rgb * 0.22, vec3(0.11, 0.17, 0.25), vapour * 0.75);
        vec3 litCarrier = mix(u_bodyColor.rgb * 0.62 + u_glowColor.rgb * 0.22,
                              vec3(0.46, 0.60, 0.74), vapour * 0.55);
        vec3 body = mix(deepCarrier, litCarrier, clamp(light, 0.0, 1.0));
        finalColor = VFX_ResolveBody(body, 1.0, clamp(density * envelope * 1.18, 0.0, 0.94));
    }
}
