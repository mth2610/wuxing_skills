#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

// ============================================================================
// volumetric_energy_burst_composite.fs — Half-Res Premultiplied Volume Upsample
// ============================================================================
// Single bilinear tap of the half-resolution RGBA16F premultiplied volume
// target over the tight merged world AABB of active Volumetric Energy Bursts.
// Premultiplied RGB + coverage alpha bilinearly filters with zero dark halos.
// ============================================================================

uniform sampler2D texture0;       // Half-resolution RGBA16F premultiplied volume target
uniform vec4 u_envParams;         // x: unused, y: sceneResX, z: sceneResY, w: unused

void main()
{
    vec2 sceneRes = max(u_envParams.yz, vec2(1.0));
    vec2 sceneUV = gl_FragCoord.xy / sceneRes;
    vec4 vol = textureLod(texture0, sceneUV, 0.0);
    if (vol.a <= 0.002 && max(vol.r, max(vol.g, vol.b)) <= 0.002) discard;
    finalColor = vec4(VFX_Finite3(max(vol.rgb, vec3(0.0))), clamp(VFX_Finite(vol.a), 0.0, 1.0));
}
