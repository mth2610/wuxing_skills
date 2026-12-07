#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/shockwave_disc.glsl"
#include "core/shaders/common/vfx_composite.glsl"

#ifdef GL_ES
precision highp int;
#endif

uniform vec4 u_wave;    // age, seed, front rotation, angular coverage in turns
uniform vec4 u_profile; // crest width, lagged crest distance, wake reach, lead reach
uniform vec4 u_optics;  // life and intensity, bloom boost, thickness, partial arc flag
uniform int u_variant;
uniform vec3 u_primary;
uniform vec3 u_highlight;
uniform vec3 u_shadow;

void main()
{
    float t = u_wave.x;
    float u = (fragTexCoord.x - 0.5) * u_wave.w;
    float d = fragTexCoord.y;
    float w = u_profile.x;
    float seed = u_wave.y;
    float angle = u * 6.283185307 + seed + u_wave.z;
    float phase = u_wave.z * 4.5;
    float du = fwidth(u);
    float pixel = min(fwidth(d) * 0.55, 0.12);
    float arc = mix(1.0, 1.0 - smoothstep(0.35, 0.5, abs(fragTexCoord.x - 0.5)), u_optics.w);
    float limits = smoothstep(-u_profile.z, -0.78 * u_profile.z, d) *
                   (1.0 - smoothstep(0.52 * u_profile.w, u_profile.w, d));

    float eddy = ShockwavePolar(vec2(u * 18.0 + phase, d * 8.5 + seed), 18.0);
    float grain = ShockwavePolar(vec2(u * 56.0 - phase * 2.4 - d * 10.0, d * 19.0 + seed + eddy), 56.0);
    grain = mix(grain, 0.5, smoothstep(0.22, 0.72, du * 56.0));
    float rolls = ShockwavePolar(vec2(u * 9.0 + phase * 0.6 - d * 7.0, d * 6.5 + seed), 9.0);
    float flow = smoothstep(0.2, 0.82, eddy * 0.62 + grain * 0.23 + rolls * 0.15);
    float behind = (1.0 - smoothstep(-w * 0.8, w, d)) * exp2(min(d, 0.0) * 5.5);

    float amplitude = 1.0;
    float detail = 0.0;
    float flash = 0.0;
    float wakeWeight = 1.0;
    if (u_variant == 0) {
        // Two blades, with a tapered cut running along their trailing edges.
        float blade = pow(0.5 + 0.5 * cos(angle * 2.0), 2.5);
        amplitude = mix(0.12, 1.23, blade);
        detail = blade * pow(flow, 1.8);
        flash = blade * grain * 0.34;
        wakeWeight = 0.55;
    } else if (u_variant == 1) {
        // Dense amber compression and broad rolled vortices.
        amplitude = mix(0.73, 1.07, eddy);
        detail = rolls * (0.44 + grain * 0.56);
        flash = smoothstep(0.57, 0.9, eddy * 0.65 + grain * 0.35) * 0.7;
    } else if (u_variant == 2) {
        // A torn crimson wake with stretched filaments.
        float lobe = 0.5 + 0.5 * cos(angle * 3.0);
        amplitude = mix(0.35, 1.15, lobe * (0.65 + 0.35 * eddy));
        detail = (1.0 - smoothstep(0.04, 0.21, abs(eddy - 0.47))) * lobe;
        flash = detail * detail * 0.4;
        wakeWeight = 1.4;
    } else if (u_variant == 3) {
        // Fine frost splinters keep their energy when projected below a pixel.
        float facet = ShockwavePolar(vec2(u * 92.0 + d * 2.0, d * 5.5 + seed), 92.0);
        facet = mix(facet, 0.5, smoothstep(0.2, 0.65, du * 92.0));
        detail = pow(facet, 4.5) * 2.0;
        amplitude = 0.67 + detail * 0.56;
        flash = grain * 0.38 + detail * 0.85;
    } else if (u_variant == 4) {
        // Thin braided tendrils around a broken electrical front.
        float field = ShockwavePolar(vec2(u * 20.0 + phase * 0.9, d * 15.0 + seed), 20.0);
        float branch = ShockwavePolar(vec2(u * 40.0 - phase, d * 22.0 + seed * 0.7), 40.0);
        detail = 1.0 - smoothstep(0.025, 0.17 + 0.45 * du * 20.0, abs(field - 0.50));
        flash = detail * (0.35 + 0.8 * branch);
        amplitude = 0.34 + 0.65 * eddy;
        wakeWeight = 0.7;
    } else {
        // Eight raised pressure lobes separated by soft gaps.
        float petal = pow(0.5 + 0.5 * cos(angle * 8.0), 2.1);
        amplitude = 0.28 + petal;
        detail = petal * (0.42 + rolls * 0.58);
        flash = petal * grain * 0.4;
    }

    vec3 normal = normalize(fragNormal);
    vec3 eye = normalize(-fragPosition + vec3(0.0, 0.0, 1e-6));
    float rim = pow(1.0 - clamp(abs(dot(normal, eye)), 0.0, 1.0), 1.7);
    float crest = ShockwaveBand(d, w * 0.82, pixel) * amplitude;
    float fold = ShockwaveBand(d + w * (1.72 + 1.28 * eddy), w * 0.72, pixel) *
                 mix(0.18, 1.0, flow);
    float echo = ShockwaveBand(d + u_profile.y, w * 0.68, pixel) *
                 smoothstep(0.13, 0.25, t) * mix(0.28, 1.0, flow) * amplitude;
    float sheet = behind * (0.12 + 0.88 * flow * flow) * wakeWeight;
    float filigree = 1.0 - smoothstep(0.08, 0.25, abs(rolls - grain));
    float wisps = behind * detail * (0.28 + 0.72 * rim) * (0.44 + 0.56 * filigree);
    float compression = ShockwaveBand(d - w * (0.20 + 0.27 * grain), w * 0.34, pixel);
    float density = crest + (0.37 + 0.66 * rim) * sheet + 0.65 * fold + 0.45 * echo + 0.67 * wisps;
    float life = u_optics.x * arc * limits;
    float coverage = 1.0 - exp2(-2.2 * density * life);

    vec3 body = mix(u_shadow * 0.50, u_primary * 0.50,
                    clamp(0.17 * flow + 0.37 * crest + 0.26 * rim + 0.16 * detail, 0.0, 1.0));
    vec3 light = u_primary * (crest * 0.33 + fold * 0.20 + echo * 0.30 + wisps * 0.44)
               + u_highlight * (compression * amplitude * (0.25 + 0.39 * grain)
                              + flash * (0.28 * crest + 0.23 * behind));
    vec3 glow = VFX_TonemapSafeEmission(light, 1.0 + 1.45 * u_optics.y, life);
    finalColor = VFX_ResolvePremultiplied(body, 1.0, coverage, glow, 1.0, 1.0);
}
