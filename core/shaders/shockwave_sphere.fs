#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"

#ifdef GL_ES
precision highp int;
#endif
#include "core/shaders/common/vfx_composite.glsl"

in vec3 fragSphereDir;
uniform vec4 u_wave;
uniform int u_variant;
uniform int u_layer;
uniform vec3 u_primary;
uniform vec3 u_highlight;
uniform vec3 u_shadow;
uniform vec2 u_detail; // intensity and authored seconds

vec4 SphereEmission(vec3 color, float life)
{
    vec3 glow = VFX_TonemapSafeEmission(color, 2.45, life);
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
        finalColor = SphereEmission(mix(u_primary, u_highlight, 0.76) * core,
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
    float film = smoothstep(0.23, 0.80, filtered * 0.84 + ripples * 0.16);
    float extra = 0.0;
    if (u_variant == 0) {
        extra = film * pow(0.5 + 0.5 * cos(p.x * 8.0 + phase * 3.4 - warp * 4.2), 4.0);
    } else if (u_variant == 1) {
        extra = pow(film, 1.8) * 0.66;
    } else if (u_variant == 2) {
        extra = pow(clamp(1.0 - abs(warp * 2.0 - 1.0), 0.0, 1.0), 9.0) * film;
    } else if (u_variant == 3) {
        extra = pow(smoothstep(0.40, 0.80, filtered), 1.9) * 0.85;
    } else if (u_variant == 4) {
        float field = fbm3(q * 5.2 + advect * 2.55);
        extra = pow(clamp(1.0 - abs(field * 2.0 - 1.0), 0.0, 1.0), 15.0) * 1.24;
    } else {
        extra = pow(0.5 + 0.5 * sin(length(q.xz) * 16.0 - phase * 9.0), 4.0) * 0.58;
    }

    float rim = pow(grazing, 2.45);
    vec3 spectral = vec3(pow(grazing, 2.17), rim, pow(grazing, 2.90));
    float life = arrival * pow(1.0 - t, 1.46) * u_detail.x;
    float sheet = (film * 0.86 + ripples * 0.24) * (0.10 + rim * 0.90);
    extra *= mix(0.34, 1.0, pow(grazing, 0.8));
    if (u_layer == 1) {
        vec3 glow = u_primary * (spectral * 0.88 + sheet * 0.52 + extra * 0.32)
                  + u_highlight * (spectral * (0.44 + film * 0.40) + extra * 0.44);
        finalColor = SphereEmission(glow, life);
    } else {
        float body = 0.034 + rim * 0.61 + sheet * 0.30 + extra * 0.16;
        vec3 color = mix(u_shadow * 0.72, u_primary * 0.80, clamp(film * 0.61 + rim * 0.35, 0.0, 1.0));
        finalColor = VFX_ResolveBody(color, 1.0, body * life);
    }
}
