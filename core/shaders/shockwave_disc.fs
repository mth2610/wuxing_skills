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
uniform vec4 u_echo;    // extra echo 2 (lag, amp), extra echo 3 (lag, amp); amp 0 = off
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
    float cut = d;
    float taper = 1.0;
    float stroke = 1.0;
    float sweep = angle * 3.0;
    float trailing = max(-d, 0.0);
    if (u_variant == 0) {
        // Two blades, with a tapered cut running along their trailing edges.
        sweep = angle * 2.0;
        float blade = smoothstep(-0.64, 0.94, cos(sweep - 5.0 * trailing));
        taper = mix(0.18, 1.0, blade);
        cut += w * (1.0 - blade) * (1.15 + sin(sweep));
        amplitude = 0.035 + 1.25 * blade;
        stroke = 0.07 + 0.93 * smoothstep(-0.87, -0.05, cos(sweep + 0.26 - trailing * 4.0));
        detail = blade * flow;
        flash = blade * grain * 0.30;
        wakeWeight = 0.22 + 0.58 * blade;
    } else if (u_variant == 1) {
        // Dense amber compression and broad rolled vortices.
        sweep = angle * 5.0 + rolls;
        amplitude = mix(0.65, 1.12, eddy);
        cut += w * 0.34 * sin(sweep);
        detail = rolls * (0.44 + grain * 0.56);
        flash = smoothstep(0.57, 0.9, eddy * 0.65 + grain * 0.35) * 0.7;
    } else if (u_variant == 2) {
        // A torn crimson wake with stretched filaments.
        float lobe = 0.5 + 0.5 * cos(angle * 3.0);
        amplitude = mix(0.35, 1.15, lobe * (0.65 + 0.35 * eddy));
        detail = (1.0 - smoothstep(0.04, 0.21, abs(eddy - 0.47))) * lobe;
        cut += w * (1.0 - lobe) * (eddy * 2.4 - 0.5);
        taper = 0.3 + 0.7 * lobe;
        flash = detail * detail * 0.4;
        wakeWeight = 1.4;
    } else if (u_variant == 3) {
        // Fine frost splinters keep their energy when projected below a pixel.
        float facet = ShockwavePolar(vec2(u * 92.0 + d * 2.0, d * 5.5 + seed), 92.0);
        facet = mix(facet, 0.5, smoothstep(0.2, 0.65, du * 92.0));
        sweep = 12.0 * angle;
        cut -= w * 1.5 * facet * facet;
        taper = 0.45 + 0.42 * facet;
        detail = pow(facet, 4.5) * 2.0;
        amplitude = 0.67 + detail * 0.56;
        flash = grain * 0.38 + detail * 0.85;
    } else if (u_variant == 4) {
        // Thin braided tendrils around a broken electrical front.
        float field = ShockwavePolar(vec2(u * 20.0 + phase * 0.9, d * 15.0 + seed), 20.0);
        float branch = ShockwavePolar(vec2(u * 40.0 - phase, d * 22.0 + seed * 0.7), 40.0);
        detail = 1.0 - smoothstep(0.025, 0.17 + 0.45 * du * 20.0, abs(field - 0.50));
        sweep = angle * 7.0;
        cut += w * 1.8 * (field - 0.5);
        taper = 0.46;
        flash = detail * (0.35 + 0.8 * branch);
        amplitude = 0.34 + 0.65 * eddy;
        wakeWeight = 0.7;
    } else if (u_variant == 5) {
        // Eight raised pressure lobes separated by soft gaps.
        float petal = pow(0.5 + 0.5 * cos(angle * 8.0), 2.1);
        sweep = angle * 8.0;
        cut += w * (1.0 - petal);
        taper = 0.32 + 0.68 * petal;
        amplitude = 0.19 + petal;
        detail = petal * (0.42 + rolls * 0.58);
        flash = petal * grain * 0.4;
    } else {
        // Solar Inferno: dark gaps under a wind-sheared corona.
        sweep = angle * 5.0 - t * 2.0;
        float plume = smoothstep(0.38, 0.82, rolls * 0.7 + grain * 0.3);
        cut -= w * (1.18 * plume - 0.38 * eddy);
        amplitude = 0.55 + 0.74 * plume;
        detail = smoothstep(0.38, 0.72, eddy + trailing * 0.6) * plume;
        flash = detail * 1.35;
        wakeWeight = 1.45;
    }

    vec3 normal = normalize(fragNormal);
    vec3 eye = normalize(-fragPosition + vec3(0.0, 0.0, 1e-6));
    float rim = pow(1.0 - clamp(abs(dot(normal, eye)), 0.0, 1.0), 1.7);
    // Sweep narrow, interrupted brush marks back from the lip. The phase
    // closes on integer turns. The signed distance also works for implosions.
    float curl = sin(sweep - 0.7 + 1.7 * t);
    float pressure = 0.5 + 0.5 * cos(sweep + 0.9);
    float pen = d + w * (2.2 + 1.6 * curl + 0.45 * (eddy - 0.5));
    float bristle = ShockwaveBand(pen, w * (0.12 + 0.34 * pressure), pixel)
                  + 0.62 * ShockwaveBand(pen + w * (0.82 + 0.52 * rolls), w * 0.16, pixel);
    float ink = bristle * (0.18 + 0.82 * pressure) * (0.36 + 0.64 * flow);
    float crest = ShockwaveBand(cut, w * 0.68 * taper, pixel) * amplitude;
    float fold = ShockwaveBand(d + w * (1.8 + eddy), w * 0.67, pixel) * flow;
    float echo = ShockwaveBand(d + u_profile.y * (0.88 + 0.11 * curl), w * 0.35, pixel)
               * smoothstep(0.13, 0.25, t) * smoothstep(0.21, 0.76, rolls) * amplitude;
    // Optional trailing echoes: narrower and later than the legacy band, so the
    // wake reads as successive pressure phases instead of one blurred skirt.
    float echo2 = ShockwaveBand(d + u_echo.x * (0.92 + 0.08 * curl), w * 0.28, pixel)
                * u_echo.y * smoothstep(0.24, 0.38, t) * (1.0 - smoothstep(0.72, 1.0, t))
                * smoothstep(0.2, 0.7, rolls) * amplitude;
    float echo3 = ShockwaveBand(d + u_echo.z * (0.95 + 0.05 * curl), w * 0.22, pixel)
                * u_echo.w * smoothstep(0.36, 0.52, t) * (1.0 - smoothstep(0.8, 1.0, t))
                * smoothstep(0.2, 0.7, rolls) * amplitude;
    float wash = behind * wakeWeight * (0.08 + 0.92 * flow * flow);
    float fibers = 1.0 - smoothstep(0.08, 0.32, abs(rolls - grain));
    float wisps = behind * detail * (0.4 + 0.6 * rim) * (0.24 + 0.76 * fibers);
    float compression = ShockwaveBand(cut - w * 0.27 * taper, w * 0.21 * taper, pixel);
    // Follow the front with short, slanted fragments of the cut. Each
    // angular cell has a different release time. Its tips vanish before
    // crossing either boundary, including the wrap at the back of the ring.
    float cell = 48.0 * u + seed + phase * 1.32;
    float salt = hash2(vec2(mod(floor(cell), 48.0), seed));
    float local = fract(cell) - 0.5;
    float age = clamp((t - salt * 0.52) * 2.55, 0.0, 1.0);
    float shard = ShockwaveBand(d + w * (1.15 + 4.9 * age + local * 1.8), w * 0.21, pixel);
    shard *= (1.0 - smoothstep(0.03, 0.38, abs(local))) * (4.0 * age * (1.0 - age))
           * (1.0 - smoothstep(0.32, 0.83, du * 48.0));
    float release = smoothstep(0.33, 0.96, t);
    float life = u_optics.x * arc * limits * stroke * (1.0 - release * (1.0 - flow) * 0.83);
    float density = 1.25 * crest + (0.73 + 0.66 * rim) * wash + 0.78 * fold
                  + 0.94 * echo + 0.80 * echo2 + 0.62 * echo3 + wisps + 1.38 * ink + 1.23 * shard;
    float coverage = 1.0 - exp2(-2.55 * density * life);
    vec3 body = mix(u_shadow * 0.31, u_primary * 0.48,
                    clamp(0.15 * flow + 0.34 * crest + 0.18 * rim + 0.12 * detail, 0.0, 1.0));
    vec3 light = u_primary * (crest * 0.27 + ink * 0.52 + echo * 0.47 + echo2 * 0.40 + echo3 * 0.30 + wisps * 0.46)
               + u_highlight * (compression * amplitude * (0.53 + 0.55 * grain)
                              + 0.52 * ink + 1.17 * shard + flash * (0.32 * crest + 0.38 * behind));
    vec3 glow = VFX_TonemapSafeEmission(light, 1.0 + 1.45 * u_optics.y, life);
    finalColor = VFX_ResolvePremultiplied(body, 1.0, coverage, glow, 1.0, 1.0);
}
