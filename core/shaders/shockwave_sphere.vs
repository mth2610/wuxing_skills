#version 330
#include "core/shaders/common/vs_header.glsl"
#include "core/shaders/common/noise.glsl"

#ifdef GL_ES
precision highp int;
#endif

uniform vec4 u_wave; // age, seed, swirl, current radius
uniform int u_variant;
out vec3 fragSphereDir;

void main()
{
    vec3 n = normalize(vertexNormal);
    vec3 field = n * 4.1 + vec3(u_wave.y, -u_wave.x, u_wave.y * 0.71);
    float roughness = u_variant == 2 || u_variant == 4 ? 0.17 : 0.10;
    float relief = (vnoise3(field) - 0.5) * roughness + 0.023 * sin(n.y * 10.0 + u_wave.y);
    vec3 p = vertexPosition + n * (relief * u_wave.w * (1.0 - u_wave.x * 0.4));
    fragSphereDir = n;
    VS_FinalOutput(p);
}
