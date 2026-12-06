#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"

#ifdef GL_ES
precision highp int;
#endif
#include "core/shaders/common/vfx_composite.glsl"

in vec3 fragSphereDir;
uniform vec4 u_wave;    // age, seed, swirl, current radius
uniform int u_variant;
uniform int u_layer;    // 0=BODY, 1=EMISSION shell, 2=EMISSION core flash
uniform vec3 u_primary;
uniform vec3 u_highlight;
uniform vec3 u_shadow;
uniform vec3 u_detail;  // intensity, authored seconds, bloomBoost

vec4 SphereEmission(vec3 color, float life)
{
    float gain = 2.65 * max(u_detail.z, 0.05);
    vec3 glow = VFX_TonemapSafeEmission(color, gain, life);
    return VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
}

void main()
{
    float t = u_wave.x;
    float seed = u_wave.y;
    float phase = t * u_detail.y;
    float viewDot = clamp(abs(dot(normalize(fragNormal),
                         normalize(-fragPosition + vec3(0.0, 0.0, 1e-5)))), 0.0, 1.0);
    float grazing = 1.0 - viewDot;
    float arrival = smoothstep(0.0, 0.042, t);
    if (u_layer == 2) {
        float flash = pow(1.0 - clamp(t / 0.26, 0.0, 1.0), 2.2) * arrival;
        float core = pow(viewDot, 1.18) * 0.93 + pow(grazing, 2.0) * 0.61;
        finalColor = SphereEmission(mix(u_primary, u_highlight, 0.78) * core * 1.25,
                                    flash * u_detail.x);
        return;
    }

    vec3 p = normalize(fragSphereDir);
    float spin = u_wave.z * t * 0.40;
    vec2 turn = mat2(cos(spin), -sin(spin), sin(spin), cos(spin)) * p.xz;
    vec3 q = vec3(turn.x, p.y, turn.y);
    vec3 advect = vec3(seed + phase * 1.2, seed * 0.52 - phase * 2.3, phase * 0.90);
    float warp = fbm3(q * 3.8 + advect);
    float detail = fbm3(q * 7.5 + vec3(warp * 1.65, seed - phase * 3.0, warp));
    float filtered = mix(detail, 0.5, smoothstep(0.14, 0.38, length(fwidth(q)) * 7.5));
    float ripples = pow(0.5 + 0.5 * sin(p.y * 14.0 - phase * 11.0 + warp * 5.4), 3.0);
    float film = smoothstep(0.22, 0.80, filtered * 0.82 + ripples * 0.18);
    float extra = 0.0;
    if (u_variant == 0) {
        extra = film * pow(0.5 + 0.5 * cos(p.x * 8.0 + phase * 3.4 - warp * 4.2), 4.0);
    } else if (u_variant == 1) {
        extra = pow(film, 1.7) * 0.76;
    } else if (u_variant == 2) {
        extra = pow(clamp(1.0 - abs(warp * 2.0 - 1.0), 0.0, 1.0), 8.0) * film * 1.25;
    } else if (u_variant == 3) {
        extra = pow(smoothstep(0.38, 0.80, filtered), 1.8) * 0.95;
    } else if (u_variant == 4) {
        float field = fbm3(q * 5.2 + advect * 2.55);
        extra = pow(clamp(1.0 - abs(field * 2.0 - 1.0), 0.0, 1.0), 14.0) * 1.35;
    } else {
        extra = pow(0.5 + 0.5 * sin(length(q.xz) * 16.0 - phase * 9.0), 3.5) * 0.72;
    }

    // Softly feather bottom perimeter on volumetric dome (fragTexCoord.y in [0,1] when arch, constant on sphere)
    float archMask = (fragTexCoord.y < 0.08) ? smoothstep(0.0, 0.08, fragTexCoord.y) : 1.0;

    float rim = pow(grazing, 2.25);
    float crestRim = pow(grazing, 3.65);
    vec3 spectral = vec3(pow(grazing, 3.1), crestRim, pow(grazing, 4.1));
    float life = arrival * pow(1.0 - t, 1.42) * u_detail.x * archMask;
    float sheet = (film * 0.86 + ripples * 0.24) * (0.14 + rim * 0.86);
    extra *= mix(0.36, 1.0, pow(grazing, 0.75));
    if (u_layer == 1) {
        // Focus additive HDR bloom on the sharp rim crest and shock veins so
        // the wider volumetric BODY rim keeps dark ink/slate contrast on bright snow.
        float crestExtra = pow(clamp(extra, 0.0, 1.5), 1.35);
        float crestSheet = pow(clamp(sheet, 0.0, 1.2), 1.85) * 0.32;
        vec3 glow = u_primary * (spectral * 0.92 + crestSheet + crestExtra * 0.42)
                  + u_highlight * (spectral * (0.48 + film * 0.40) + crestExtra * 0.58);
        finalColor = SphereEmission(glow, life);
    } else {
        float body = clamp(0.18 + rim * 0.74 + sheet * 0.54 + extra * 0.24, 0.0, 0.94);
        vec3 color = mix(u_shadow * 0.34, u_primary * 0.52, clamp(film * 0.52 + rim * 0.28, 0.0, 1.0));
        finalColor = VFX_ResolveBody(color, 1.0, body * life);
    }
}
