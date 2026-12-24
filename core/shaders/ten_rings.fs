#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

// Pure 0-sampler analytical shader for VFX_TenRings (Thập Hoàn Vũ Điệu):
//   u_pass == 0 : 3D energy rings (dark forged carrier + Gaussian corona + hot core)
//   u_pass == 1 : jagged energy chain arcs & twin gale spiral ribbons
//   u_pass == 2 : velocity-stretched spark streaks & burst flashes
// Zero multi-sampler hazard under rlvk; zero sin-hash (Mali safe);
// premultiplied output with bright-background darkening carrier.

in vec4 v_color;

uniform int  u_pass;
uniform vec4 u_phase; // x = t01, y = timeSec, z = intensity, w = bloomBoost
uniform vec3 u_body;  // dark gunmetal / bronze-iron carrier (bright-bg darken%)
uniform vec3 u_mid;   // saturated lam-ngan / hoang-kim / han-thiet glow
uniform vec3 u_core;  // incandescent inner spine

void main()
{
    float age = u_phase.y;
    float intensity = max(0.0, u_phase.z);
    float bloomScale = mix(0.75, 1.35, clamp(u_phase.w * 0.5, 0.0, 1.0));
    vec2 uv = clamp(fragTexCoord, 0.0, 1.0);
    float alphaIn = clamp(v_color.a, 0.0, 1.0);
    if (alphaIn <= 0.002) discard;

    // Cross-section coordinate: 0 at ribbon center, 1 at outer edge
    float d = abs(uv.y - 0.5) * 2.0;

    if (u_pass == 0) {
        // Primary & harmonic jitter rings — v_color.r marks jitter filament (1.0) vs main ring (0.0)
        float isJitter = v_color.r;
        float shimmer = 0.82 + 0.18 * sin(uv.x * 37.6991 - age * 11.0 + v_color.g * 12.566);
        float bodyBand = 1.0 - smoothstep(mix(0.42, 0.30, isJitter), 0.98, d);
        float gauss    = exp(-d * d * mix(5.2, 8.5, isJitter));
        float wideHalo = 0.30 * exp(-d * d * 2.4) * (1.0 - d);
        float core     = pow(max(0.0, 1.0 - d * mix(2.35, 1.90, isJitter)), 2.2);

        // Dark forged carrier wraps the bright center so snow/daylight backgrounds darken cleanly
        float cov = clamp((bodyBand * mix(0.86, 0.56, isJitter) + gauss * 0.22) * alphaIn, 0.0, 0.92);
        vec3 bodyCol = mix(u_body, u_mid * 0.36, clamp(core * 0.55 + gauss * 0.22, 0.0, 0.62));
        float emitScale = mix(1.0, 0.78, isJitter) * shimmer;
        vec3 radiance = (u_mid * (gauss * 0.95 + wideHalo * 0.85) * emitScale
                       + u_core * (core * mix(1.65, 1.15, isJitter))) * (intensity * alphaIn);
        vec3 glow = VFX_TonemapSafeEmission(radiance, bloomScale, 1.0);
        finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, cov, glow, 1.0, 1.0);
        return;
    }

    if (u_pass == 1) {
        // Chain lightning arcs (v_color.r = 0) & twin gale spiral ribbons (v_color.r = 1)
        float isSpiral = v_color.r;
        float endFade = mix(sin(uv.x * 3.14159265), pow(max(0.0, 1.0 - uv.x), 0.85) * smoothstep(0.0, 0.12, uv.x), isSpiral);
        float wDist = d / max(0.25, mix(0.88, 1.0, isSpiral));
        if (wDist >= 1.25) discard;

        float crackle = mix(0.70 + 0.30 * sin(uv.x * 26.0 - age * 28.0 + v_color.g * 19.0),
                            0.78 + 0.22 * sin(uv.x * 16.0 - age * 14.0), isSpiral);
        float core = exp(-wDist * wDist * mix(11.0, 7.5, isSpiral));
        float halo = exp(-wDist * wDist * 2.8);
        float cov = clamp((halo * 0.62 + core * 0.34) * endFade * alphaIn, 0.0, 0.82);
        vec3 bodyCol = mix(u_body, u_mid * 0.38, clamp(core * 0.45, 0.0, 0.55));
        vec3 radiance = (u_mid * halo * 1.15 + u_core * core * 1.85) * (crackle * endFade * intensity * alphaIn);
        vec3 glow = VFX_TonemapSafeEmission(radiance, bloomScale, 1.0);
        finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, cov, glow, 1.0, 1.0);
        return;
    }

    // u_pass == 2 : Velocity-stretched spark streaks (uv.x = 0 head -> 1 tail)
    float along = 1.0 - uv.x;
    float taper = pow(max(0.0, along), 0.90);
    float core = exp(-d * d * 7.0);
    float rim  = 1.0 - smoothstep(0.45, 1.0, d);
    float cov = clamp((rim * 0.68 + core * 0.28) * taper * alphaIn, 0.0, 0.85);
    vec3 bodyCol = mix(u_body, u_mid * 0.45, clamp(core * 0.60, 0.0, 0.68));
    vec3 radiance = (u_mid * rim * 1.05 + u_core * core * 2.15) * (taper * intensity * alphaIn);
    vec3 glow = VFX_TonemapSafeEmission(radiance, bloomScale, 1.0);
    finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, cov, glow, 1.0, 1.0);
}
