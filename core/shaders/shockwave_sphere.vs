#version 330
#include "core/shaders/common/vs_header.glsl"
#include "core/shaders/common/noise.glsl"

#ifdef GL_ES
precision highp int;
#endif

uniform vec4 u_wave;   // age, seed, swirl, current radius
uniform int u_variant;
uniform int u_layer;
out vec3 fragSphereDir;

void main()
{
    vec3 direction = normalize(vertexNormal);
    vec3 p = vertexPosition;
    if (u_layer < 2) {
        float t = u_wave.x;
        vec3 field = direction * 3.2 + vec3(u_wave.y, -t * 4.4, t * 2.8 + u_wave.y * 0.71);
        float relief = vnoise3(field) * 0.68 + vnoise3(field * 2.07 + vec3(3.1, 2.4, 7.2)) * 0.32;
        float amplitude = u_variant == 2 ? 0.14 : (u_variant == 4 ? 0.11 : 0.088);
        p += direction * (relief - 0.5) * amplitude * (1.0 - t * 0.45) * max(u_wave.w, 0.35);
    }
    fragSphereDir = direction;
    VS_FinalOutput(p);
}
