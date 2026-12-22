#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

#ifdef GL_ES
precision highp int;
#endif

// Single sampler bound per draw via rlSetTexture():
//   - layer 0, preset 1 (earth fracture): pre-baked radial marks texture (CLAMP)
//   - all other draws: shared 512x512 periodic multi-octave noise texture (REPEAT)
uniform sampler2D texture0;

in vec4 v_attr;
in float v_ripple;

uniform int u_layer;      // 0 ground disc, 1 concentric bands, 2 splash/rock bits
uniform int u_preset;     // 0 water (Thủy chấn), 1 earth (Địa liệt)
uniform vec4 u_clock;     // age seconds, phase q, radius, gain
uniform vec4 u_wave;      // front position, envelope, bloomBoost, unused
uniform vec3 u_primary;   // mint / amber
uniform vec3 u_highlight; // ice / gold
uniform vec3 u_accent;    // sea / flame
uniform vec3 u_shadow;    // deep sea / ember
uniform vec3 u_carrier;   // sub-1.0 saturated carrier tint

float gp_sq(float x) { return x * x; }
float gp_bell(float x, float k) { return exp2(-gp_sq(x * k)); }

float gp_line(float x, float k)
{
    float r = inversesqrt(1.0 + gp_sq(fwidth(x) * k * 0.56));
    return r * gp_bell(x, k * r);
}

vec3 gp_waterGround(vec2 p, float r)
{
    float t = u_clock.x;
    float q = u_clock.y;
    float lead = u_wave.x;
    vec3 n = texture(texture0, p * 0.673 + vec2(0.117, -0.18) * t).rgb;
    float d = lead - r;
    vec2 drift = p * (1.09 + 0.13 * t) + 0.108 * n.xy;
    vec3 f = texture(texture0, drift).rgb;
    float s = d + 0.032 * (f.x - 0.52) + 0.015 * (n.g - 0.5);
    float w = smoothstep(-0.021, 0.01, d) * (1.0 - smoothstep(0.07, 0.43, d));
    float lace = gp_line(f.g + 0.43 * n.r - 0.75, 32.0);
    float shine = gp_bell(s - 0.095, 12.0);
    vec3 c = u_shadow * (0.22 + 0.68 * f.g + 0.61 * lace) * shine;
    c += u_primary * (0.041 + 0.14 * lace) * smoothstep(0.31, 0.73, f.r) * w;
    c += u_highlight * gp_sq(f.x) * 0.18 * lace * w;
    c += u_primary * gp_line(s - 0.173, 132.0) * (0.06 + 0.44 * f.x) * w;
    c += u_primary * (0.047 + 0.23 * n.r) * gp_bell(r, 6.3) * gp_bell(q - 0.08, 6.0);
    return c;
}

vec3 gp_earthGround(vec2 p, float r)
{
    float t = u_clock.x;
    float q = u_clock.y;
    float lead = u_wave.x;
    vec2 uv = clamp(p * 0.5 + 0.5, vec2(0.0), vec2(1.0));
    vec2 mask = texture(texture0, uv).rg;
    float rim = textureLod(texture0, uv, 3.0).r;
    float haze = textureLod(texture0, uv, 5.0).r;
    float nx = fbm2(p * 3.4 + vec2(0.35, -0.54) * t);
    float d = lead - r + 0.089 * (nx - 0.53);
    float arrive = smoothstep(-0.02, 0.032, d);
    float rush = gp_bell(d - 0.044, 10.0);
    float ash = vnoise(p * 9.8 + vec2(nx * 1.4, -nx * 0.9));
    float temp = (1.0 - smoothstep(0.46, 1.01, q)) * (0.58 + 0.85 * rush + 0.13 * gp_bell(r, 4.0));
    float cracks = mask.x * (0.43 + 1.2 * ash);
    float pulse = gp_bell(q - 0.27 - 0.36 * r, 6.0);
    vec3 core = mix(u_accent * 0.78, u_highlight * 1.55, (0.39 + 0.63 * pulse) * (0.18 + 0.84 * ash));
    vec3 c = (core * (0.76 + 0.58 * pulse) * cracks + u_accent * 0.78 * (0.52 * rim + 0.32 * haze)) * temp;
    c += u_shadow * (0.05 + 1.1 * ash) * mask.y * (0.23 + 2.6 * rush);
    c += mix(u_accent, u_primary, 0.25) * 0.58 * (0.18 + 0.93 * haze) * rush * gp_sq(nx) * smoothstep(0.12, 0.76, ash);
    c += u_shadow * 0.61 * gp_bell(r, 2.13) * gp_sq(ash) * (0.09 + 0.37 * temp);
    c += u_highlight * gp_bell(r, 9.0) * gp_bell(q - 0.089, 8.0);
    return c * arrive * (1.0 - smoothstep(0.89, 1.0, r));
}

vec3 gp_band(float u, float h)
{
    float t = u_clock.x;
    float q = u_clock.y;
    int bandId = int(v_attr.r * 255.0 + 0.5);
    float bandStyle = v_attr.g * 255.0;
    float weight = v_attr.a;
    float fi = float(bandId);
    vec3 c;
    if (u_preset == 0) {
        vec3 n = texture(texture0, vec2(5.0 * u + 0.24 * t, 0.137 * h - 0.47 * t + fi * 0.26)).rgb;
        float f = n.g + 0.25 * n.r;
        float slip = smoothstep(0.28, 0.71, f + 0.84 * v_ripple);
        float lace = gp_line(h + 0.55 * (f - 0.55), 12.0);
        if (bandStyle < 0.5) {
            c = (u_primary * gp_bell(h, 2.3) * 0.42 + u_shadow * gp_bell(h, 1.3) * 0.5) * (0.17 + slip);
            c += u_highlight * 0.32 * lace * gp_sq(slip);
        } else if (bandStyle < 1.5) {
            c = (u_highlight * gp_line(h, 4.9) * 1.83 + u_primary * 0.23 * gp_bell(h, 1.92)) * (0.18 + 0.89 * slip);
        } else {
            float foam = smoothstep(0.46, 0.74, f + 0.22 * v_ripple - 0.13 * abs(h));
            c = mix(u_primary, u_highlight, n.x) * (0.26 * gp_bell(h + 0.14, 2.0) + 0.72 * lace) * foam;
        }
    } else {
        vec3 g = texture(texture0, vec2(5.0 * u + 0.037 * t, 0.21 * h - 0.17 * t + fi * 0.28)).rgb;
        float activeFront = smoothstep(0.20, 0.73, g.r + 0.76 * (g.b - 0.44) + 0.84 * v_ripple);
        if (bandId - (bandId / 2) * 2 == 0) {
            c = u_shadow * 0.87 * gp_bell(h + 0.18 * g.g, 1.98) * gp_sq(activeFront) * 0.62;
        } else {
            c = (u_accent * gp_bell(h, 2.47) + u_highlight * gp_line(h, 5.0) * 0.76) *
                gp_sq(activeFront) * (0.06 + 1.6 * smoothstep(0.4, 0.71, g.b));
        }
        c *= 1.0 - smoothstep(0.27, 0.67, q);
    }
    return c * weight * smoothstep(0.0, 0.235, 1.0 - abs(h));
}

vec3 gp_bit(vec2 uv)
{
    float av = v_attr.r;
    float az = v_attr.g;
    float ak = v_attr.b;
    float weight = v_attr.a;
    float d = dot(uv, uv);
    vec3 c;
    if (u_preset == 0) {
        c = mix(u_primary, u_highlight, az) * (gp_bell(d, 2.48) + 0.38 * gp_bell(d - 0.51, 5.3)) * av * 1.85;
    } else {
        float wall = max(abs(uv.x + 0.28 * uv.y), abs(uv.y - 0.13 * uv.x));
        float f = max(wall, abs(uv.x * 0.68 - uv.y * 0.66 + 0.32 * (az - 0.5)));
        float face = step(0.12 * uv.x + 0.24 * ak, uv.y);
        float gleam = smoothstep(0.57, 0.85, f) * smoothstep(-0.35, 0.42, uv.y);
        vec3 rock = u_shadow * 0.44 * (0.14 + 0.74 * face);
        c = (rock + u_accent * 0.66 * gleam + u_primary * 0.43 * step(0.34, uv.x) * face) * (1.0 - smoothstep(0.73, 0.95, f));
        c *= 0.24 + av;
        if (ak < 0.39) c = u_accent * gp_bell(d, 2.02) * (0.22 + 0.95 * av);
    }
    return c * weight;
}

void main()
{
    vec3 c;
    if (u_layer == 0) {
        vec2 p = fragTexCoord;
        float r = length(p);
        c = u_preset == 0 ? gp_waterGround(p, r) : gp_earthGround(p, r);
    } else if (u_layer == 1) {
        c = gp_band(fragTexCoord.x, fragTexCoord.y);
    } else {
        c = gp_bit(fragTexCoord);
    }

    vec3 radiance = max(vec3(0.0), c) * (u_wave.y * u_clock.w);
    float peak = max(radiance.r, max(radiance.g, radiance.b));
    if (peak <= 0.0002) discard;

    float coverage = clamp(1.0 - exp2(-1.45 * peak), 0.0, 0.86);
    float glowGain = mix(0.78, 1.30, clamp(u_wave.z * 0.5, 0.0, 1.0));
    vec3 bodyCol = mix(u_carrier * 0.55, clamp(u_primary, 0.0, 1.0) * 0.46, clamp(0.35 * peak, 0.0, 0.65));
    vec3 glow = VFX_TonemapSafeEmission(radiance, glowGain, 1.0);
    finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, coverage, glow, 1.0, 1.0);
}
