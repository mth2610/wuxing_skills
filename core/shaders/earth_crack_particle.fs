#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec4 partColor;

uniform int   u_partKind;     // 0: faceted rock chip, 1: dust puff, 2: ember spark
uniform float u_glowStrength;
uniform vec3  u_hotColor;
uniform vec3  u_coreColor;

void main()
{
    vec2 q = fragTexCoord;
    float r2 = dot(q, q);
    float alpha = clamp(partColor.a, 0.0, 1.0);
    if (alpha <= 0.003) discard;

    if (u_partKind == 0) {
        // Irregular angular rock chip shard silhouette (not round/octagonal).
        vec2 p = vec2(q.x * 1.15, q.y * 0.85);
        float dPoly = max(abs(p.x) + abs(p.y) * 0.72, max(abs(p.x - p.y * 0.28), abs(p.y + p.x * 0.18)));
        if (dPoly > 0.92) discard;
        float bevel = smoothstep(-0.14, 0.16, q.y - q.x * 0.55);
        vec3 base = partColor.rgb;
        vec3 col = mix(base * 0.36 + u_hotColor * u_glowStrength * 0.14, base * 1.48, bevel);
        finalColor = VFX_ResolveBody(col, 1.0, alpha);
    } else if (u_partKind == 1) {
        // Soft volumetric dust puff with gentle value-noise breakup.
        if (r2 >= 1.0) discard;
        float grain = 0.72 + 0.50 * vnoise(q * 2.6 + partColor.rg * 5.3);
        float fall = pow(max(0.0, 1.0 - r2), 2.0) * grain;
        float a = clamp(alpha * fall, 0.0, 1.0);
        if (a <= 0.003) discard;
        finalColor = VFX_ResolveBody(partColor.rgb, 1.0, a);
    } else {
        // Incandescent drifting ember spark (additive HDR pass).
        if (r2 >= 1.0) discard;
        float g = (exp(-r2 * 14.0) + exp(-r2 * 3.0) * 0.25) * alpha * max(u_glowStrength, 0.2);
        vec3 col = u_hotColor * 1.45 + u_coreColor * (g * 0.55);
        finalColor = VFX_ResolveEmission(col, g, 1.0, 1.0);
    }
}
