#version 330
#include "core/shaders/common/vs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/shockwave_disc.glsl"

uniform vec3 u_axisA;
uniform vec3 u_axisB;

void main()
{
    vec3 p = vertexPosition;
    if (vertexTexCoord.y < 0.0) {
        float u = vertexTexCoord.x;
        float angle = u * SHOCKWAVE_TAU;
        float v = -1.0 - vertexTexCoord.y;
        vec3 radial = cos(angle) * u_axisA + sin(angle) * u_axisB;
        float flex = 1.0 + 0.04 * sin(angle * 7.0 + u_motion.x * 12.0) * abs(v * 2.0 - 1.0);
        p += radial * ShockwaveFrontOffset(u, ShockwaveWarp(u)) * u_shape.x * flex;
    }
    VS_FinalOutput(p);
}
