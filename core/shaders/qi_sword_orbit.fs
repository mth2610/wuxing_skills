#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

// Pure analytical 0-sampler shader for VFX_QiSwordOrbit (Phi Kiếm Quy Hoàn):
//   u_pass == 0 : translucent glowing pure-qi Jian sword geometry
//   u_pass == 1 : curved spiral qi-ribbon comet tail + crackling edge streaks
//   u_pass == 2 : convergence absorption aura halo at center
// Zero multi-sampler hazard under rlvk; zero rlNormal3f non-spatial packing.

in vec4 v_color;

uniform int  u_pass;
uniform vec4 u_phase; // x = t01, y = timeSec, z = intensity, w = bloomBoost
uniform vec3 u_body;  // deep ink-cobalt carrier (bright-bg darkening)
uniform vec3 u_mid;   // electric cyan-azure qi glow
uniform vec3 u_core;  // blazing pure-white qi spine

void main()
{
    float t = clamp(u_phase.x, 0.0, 1.0);
    float age = u_phase.y;
    float intensity = max(0.0, u_phase.z);
    float bloomScale = mix(0.80, 1.40, clamp(u_phase.w * 0.5, 0.0, 1.0));
    vec2 uv = clamp(fragTexCoord, 0.0, 1.0);
    float alphaIn = v_color.a;
    if (alphaIn <= 0.002) discard;

    if (u_pass == 0) {
        // Translucent pure-qi spirit Jian:
        // uv.x = across blade width (0..1, 0.5 = central blazing spine)
        // uv.y = along sword length (0 = hilt, 1 = needle tip)
        float centerD = abs(uv.x - 0.5) * 2.0; // 0 at spine, 1 at razor edge
        float spine = exp(-pow(centerD / 0.30, 2.0));
        float edgeGlow = exp(-pow((1.0 - centerD) / 0.28, 2.0));
        float tipHot = smoothstep(0.55, 1.0, uv.y);
        float flow = 0.5 + 0.5 * sin(uv.y * 18.0 - age * 22.0);

        float cov = clamp((0.42 + 0.45 * spine + 0.25 * edgeGlow) * alphaIn, 0.0, 0.90);
        vec3 bodyCol = mix(u_body, u_mid * 0.52, clamp(spine * 0.55 + tipHot * 0.25, 0.0, 0.78));
        vec3 radiance = (u_mid * (0.95 + 0.65 * edgeGlow + 0.35 * flow)
                       + u_core * (spine * 2.15 + tipHot * 0.90)) * (intensity * alphaIn);
        vec3 glow = VFX_TonemapSafeEmission(radiance, bloomScale, 1.0);
        finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, cov, glow, 1.0, 1.0);
        return;
    }

    if (u_pass == 1) {
        // Curved spiral qi-ribbon comet tail:
        // uv.x = 0 at sword hilt -> 1 at distant tail tip
        // uv.y = 0..1 across ribbon width (0.5 = center core)
        float along = 1.0 - uv.x; // 1 near sword, 0 at far tail
        float taper = pow(along, 1.35);
        float halfW = max(0.08, 0.85 * along);
        float wDist = abs(uv.y - 0.5) * 2.0 / halfW;
        if (wDist >= 1.35) discard;

        float core = exp(-pow(wDist / 0.34, 2.0));
        float halo = exp(-pow(wDist / 0.92, 2.0));
        // Subtle crackling electric wave modulation along the curved tail
        float crackle = 0.65 + 0.35 * sin(uv.x * 28.0 - age * 26.0 + v_color.r * 19.0);
        float wisp = (core * 1.15 + halo * 0.42) * taper * crackle * alphaIn;
        if (wisp <= 0.004) discard;

        float cov = clamp((halo * 0.44 + core * 0.38) * taper * alphaIn, 0.0, 0.76);
        vec3 bodyCol = mix(u_body, u_mid * 0.42, clamp(core * 0.55, 0.0, 0.65));
        vec3 radiance = (u_mid * halo * 1.15 + u_core * core * 1.95) * (taper * crackle * intensity * alphaIn);
        vec3 glow = VFX_TonemapSafeEmission(radiance, bloomScale, 1.0);
        finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, cov, glow, 1.0, 1.0);
        return;
    }

    // u_pass == 2 : Convergence absorption halo ring around caster
    vec2 p = uv * 2.0 - 1.0;
    float r = length(p);
    if (r > 1.0) discard;
    float ang = atan(p.y, p.x);
    float swirl = 0.5 + 0.5 * sin(ang * 5.0 - age * 14.0 + r * 6.0);
    float ring = exp(-pow((r - 0.68) / 0.16, 2.0));
    float coreBloom = exp(-pow(r / 0.42, 2.0)) * 0.75;
    float mask = (ring * (0.75 + 0.45 * swirl) + coreBloom) * (1.0 - smoothstep(0.86, 1.0, r)) * alphaIn;
    if (mask <= 0.003) discard;

    float cov = clamp(mask * 0.68, 0.0, 0.80);
    vec3 bodyCol = mix(u_body, u_mid * 0.48, clamp(coreBloom, 0.0, 0.65));
    vec3 radiance = (u_mid * (ring * 1.45 + coreBloom * 0.85) + u_core * (ring * 0.95 + coreBloom * 1.35)) * (intensity * alphaIn);
    vec3 glow = VFX_TonemapSafeEmission(radiance, bloomScale, 1.0);
    finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, cov, glow, 1.0, 1.0);
}
