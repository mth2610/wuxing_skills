#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/shockwave_disc.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_primary;
uniform vec3 u_highlight;
uniform vec3 u_shadow;
uniform vec3 u_intensity; // effect strength, planar width, authored seconds
uniform float u_bloomBoost;
uniform int u_emissionPass;

float Crest(float d, float w, float pixel)
{
    float ratio = d / (w + pixel);
    return pow(1.0 / (1.0 + ratio * ratio), 1.7) * (w / (w + pixel * 0.5));
}

vec4 DiscOutput(vec3 body, float coverage, vec3 energy, float life)
{
    if (u_emissionPass != 0) {
        float gain = 2.65 * max(u_bloomBoost, 0.1);
        vec3 glow = VFX_TonemapSafeEmission(energy, gain, life);
        return VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
    }
    return VFX_ResolveBody(body, 1.0, coverage * life);
}

vec4 AerodynamicRim(float u, float v, float life, float phase)
{
    float t = u_motion.x;
    float sw = u_motion.w * t * 0.14;
    float coarse = ShockwavePfbm(vec2((u + sw) * 24.0, v * 3.0 - phase * 3.0 + u_motion.z), 24.0);
    float fine = ShockwavePolar(vec2((u - sw * 0.5) * 56.0, v * 6.0 - phase * 5.0 + u_motion.z), 56.0);
    float filtered = mix(fine, 0.5, smoothstep(0.22, 0.73, fwidth(u) * 56.0));
    float turbulence = smoothstep(0.21, 0.83, coarse * 0.68 + filtered * 0.32);
    vec3 n = normalize(fragNormal);
    vec3 view = normalize(-fragPosition + vec3(0.0, 0.0, 1e-5));
    float grazing = pow(1.0 - clamp(abs(dot(n, view)), 0.0, 1.0), 1.75);
    float profile = pow(max(sin(v * 3.14159265), 0.0), 1.65);
    float field = profile * (0.13 + turbulence * 0.87) * (0.35 + grazing * 0.65);
    vec3 body = mix(u_shadow * 0.45, u_primary * 0.75, turbulence * 0.64 + grazing * 0.20);
    vec3 energy = u_primary * (field * 0.60) + u_highlight * (pow(field, 2.0) * 0.62);
    return DiscOutput(body, field * 0.63, energy, life);
}

void main()
{
    float u = fragTexCoord.x;
    float v = fragTexCoord.y;
    float t = u_motion.x;
    float phase = t * u_intensity.z;
    float angle = u * SHOCKWAVE_TAU;
    float arcDistance = abs(fract(u - u_shape.z + 0.5) - 0.5);
    float arcMask = u_shape.w >= 0.499 ? 1.0 :
                    1.0 - smoothstep(u_shape.w * 0.67, u_shape.w, arcDistance);
    float life = pow(1.0 - t, 1.27) * smoothstep(0.0, 0.037, t) * arcMask * u_intensity.x;
    if (v < 0.0) {
        finalColor = AerodynamicRim(u, -1.0 - v, life, phase);
        return;
    }

    float warp = ShockwaveWarp(u);
    float r = v;
    float front = u_motion.y + ShockwaveFrontOffset(u, warp);
    float d = (r - front) * u_shape.y;
    float pixel = min(fwidth(d) * 0.58, 0.11);
    float width = mix(0.032, 0.013, t) * u_intensity.y;
    float dispersion = mix(0.010, 0.004, t);
    float mainCrest = Crest(d, width, pixel);
    vec3 split = vec3(Crest(d - dispersion, width, pixel),
                      mainCrest, Crest(d + dispersion, width, pixel));
    float behind = (1.0 - smoothstep(-0.025, 0.035, d)) * exp(min(d, 0.0) * mix(8.6, 5.2, t));
    if (u_shape.w < 0.499)
        behind *= smoothstep(u_motion.y * 0.25, u_motion.y * 0.54, r);
    if (u_shape.y < 0.0) {
        float outer = min(u_motion.y + 0.23, 1.17);
        life *= 1.0 - smoothstep(outer - 0.085, outer, r);
    }
    float swirl = u_motion.w * t * 0.19;
    float flow = ShockwavePfbm(vec2((u + swirl) * 29.0 + warp * 1.13,
                              r * 8.5 - phase * 3.0 + u_motion.z), 29.0);
    float wake = smoothstep(0.22, 0.82, flow) * behind;
    float streakNoise = ShockwavePolar(vec2(u * 72.0 + swirl, r * 4.0 - phase * 3.5 + u_motion.z), 72.0);
    streakNoise = mix(streakNoise, 0.5, smoothstep(0.22, 0.74, fwidth(u) * 72.0));
    float streak = pow(smoothstep(0.38, 0.89, streakNoise), 1.5) * behind;

    float echoRadius = u_shape.y > 0.0 ? u_motion.y * 0.66 : mix(u_motion.y, 1.0, 0.47);
    float echo = Crest(r - echoRadius - (warp - 0.5) * 0.039, mix(0.023, 0.010, t), pixel)
               * smoothstep(0.09, 0.27, t) * mix(0.52, 1.0, warp);
    float extra = 0.0;
    float flare = 0.0;
    float accent = 1.0;
    if (u_variant == 0) {
        float crescent = pow(0.5 + 0.5 * cos(angle * 2.0 + t * 8.0), 3.2);
        accent = mix(0.35, 1.0, crescent);
        extra = streak * 0.86;
        flare = crescent * mainCrest * 0.55;
    } else if (u_variant == 1) {
        extra = pow(wake, 1.45) * 0.95 + streak * 0.65;
        flare = pow(smoothstep(0.53, 0.91, flow), 2.5) * behind * 0.68;
    } else if (u_variant == 2) {
        float tear = ShockwavePfbm(vec2((u - t * 0.55) * 20.0,
                                   r * 6.5 + u_motion.z), 20.0);
        float filament = pow(clamp(1.0 - abs(tear * 2.0 - 1.0), 0.0, 1.0), 8.0) * behind;
        extra = filament * 1.13 + streak * 0.52;
        flare = filament * filament * 0.77;
    } else if (u_variant == 3) {
        float ice = ShockwavePolar(vec2(u * 91.0, r * 20.0 - phase * 2.8 + u_motion.z), 91.0);
        ice = mix(ice, 0.5, smoothstep(0.16, 0.62, fwidth(u) * 91.0));
        extra = pow(ice, 5.8) * behind * 0.95 + streak * 0.45;
        flare = extra * mainCrest * 0.52;
    } else if (u_variant == 4) {
        float field = ShockwavePfbm(vec2(u * 14.0 + phase * 3.8, r * 6.5 - phase * 1.5 + u_motion.z), 14.0);
        float fork = ShockwavePolar(vec2(u * 28.0 - phase * 6.5, r * 12.0 + u_motion.z), 28.0);
        float arc = pow(clamp(1.0 - abs(field * 2.0 - 1.0), 0.0, 1.0), 14.0) * behind;
        float branches = pow(clamp(1.0 - abs(fork * 2.0 - 1.0), 0.0, 1.0), 19.0)
                       * exp(-abs(d) * 17.0);
        extra = arc * 0.94 + branches * 0.74;
        flare = extra * 0.58;
    } else {
        float lobes = pow(0.5 + 0.5 * cos(angle * 8.0 + t * 2.2), 4.0);
        extra = (lobes * behind + streak) * 0.58;
        flare = lobes * mainCrest * 0.21;
    }

    float flash = exp(-r * 14.0) * (1.0 - smoothstep(0.02, 0.31, t))
                * (u_shape.y > 0.0 && u_shape.w >= 0.499 ? 1.0 : 0.0);
    float core = mainCrest * accent;
    float density = core * 0.72 + wake * 0.52 + echo * 0.24 + extra * 0.27 + flash * 0.23;
    vec3 body = mix(u_shadow * 0.61, u_primary * 0.87, clamp(core * 0.78 + wake * 0.66 + extra * 0.28, 0.0, 1.0));
    vec3 glow = u_primary * (split * accent * 0.82 + wake * 0.45 + extra * 0.45 + echo * 0.34)
              + u_highlight * (split * accent * 0.62 + flare * 0.48 + flash * 0.77 + echo * 0.16);
    finalColor = DiscOutput(body, 1.0 - exp2(-2.24 * density), glow, life);
}
