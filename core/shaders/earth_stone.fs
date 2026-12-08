#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec3 stonePosition;
in float stoneValue;
uniform vec4 u_stoneColor;
uniform vec4 u_mineralColor;
uniform vec4 u_response; // ambient, polish, mineral intensity, layering
uniform vec3 u_sunView;

void main()
{
    vec3 p = stonePosition;
    vec3 n = normalize(fragNormal);
    vec3 v = normalize(-fragPosition);
    vec3 l = normalize(u_sunView);
    float pixel = length(fwidth(p));

    float broad = vnoise3(p * 2.6);
    float chips = mix(vnoise3(p * 8.5 + 13.0), 0.5, smoothstep(0.025, 0.11, pixel));
    float grain = mix(vnoise3(p * 31.0 + 6.0), 0.5, smoothstep(0.008, 0.035, pixel));
    float seamPhase = dot(p, vec3(1.8, 5.9, 1.45)) + broad * 3.1 + chips * 0.44;
    float seamDistance = abs(fract(seamPhase) - 0.5);
    float seam = (1.0 - smoothstep(0.025, 0.095 + fwidth(seamPhase) * 0.4, seamDistance))
                 * smoothstep(0.38, 0.66, broad) * (1.0 - smoothstep(0.08, 0.16, pixel));
    float shelf = (smoothstep(0.21, 0.74, fract(seamPhase)) - 0.5)
                * smoothstep(0.27, 0.68, chips)
                * (1.0 - smoothstep(0.06, 0.14, pixel));

    float mineral = seam * clamp(u_response.z, 0.0, 2.0);
    vec3 albedo = u_stoneColor.rgb * (0.66 + 0.49 * broad + 0.30 * chips + 0.14 * grain);
    albedo *= 1.0 + u_response.w * (0.21 * shelf - 0.32 * seam);
    albedo = mix(albedo, u_mineralColor.rgb * 0.67, clamp(mineral * 0.74, 0.0, 0.82));
    float sun = max(dot(n, l), 0.0);
    float sky = clamp(u_response.x, 0.22, 0.72);
    float wrap = clamp((dot(n, l) + 0.23) / 1.23, 0.0, 1.0);
    float spec = pow(max(dot(n, normalize(l + v)), 0.0),
                     mix(11.0, 34.0, clamp(u_response.y, 0.0, 1.0)));
    float rim = pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 3.0);
    vec3 rgb = albedo * (sky + (1.0 - sky) * wrap) * mix(0.50, 1.12, stoneValue);
    rgb += vec3(0.78, 0.86, 1.0) * spec * sun * clamp(u_response.y, 0.0, 1.0) * 0.16;
    rgb += albedo * rim * (0.09 + 0.16 * sun);
    rgb += u_mineralColor.rgb * mineral * (0.12 + 0.20 * chips);
    finalColor = VFX_ResolveBody(rgb, 1.0, u_stoneColor.a);
}
