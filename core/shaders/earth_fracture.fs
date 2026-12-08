#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec4 fractureColor;

void main()
{
    float edge = abs(fragTexCoord.x);
    float rock = vnoise(vec2(fragTexCoord.y * 7.0, fragTexCoord.x * 4.4));
    float splinter = vnoise(vec2(fragTexCoord.y * 21.0 + fragTexCoord.x * 2.8,
                                fragTexCoord.x * 7.0));
    splinter = mix(splinter, 0.5, smoothstep(0.012, 0.065, fwidth(fragTexCoord.y)));
    float flake = smoothstep(0.35, 0.72, rock * 0.65 + splinter * 0.35);
    float shelf = smoothstep(0.32, 0.62, edge) * (1.0 - smoothstep(0.67, 0.99, edge));
    vec3 rgb = fractureColor.rgb * (0.64 + rock * 0.53 + splinter * 0.24);
    rgb += fractureColor.rgb * shelf * flake * 0.32;
    float coverage = fractureColor.a * mix(1.0, 0.46 + 0.54 * flake, smoothstep(0.58, 1.0, edge));
    finalColor = VFX_ResolveBody(rgb, 1.0, coverage);
}
