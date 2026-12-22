#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;

flat out vec3 v_radiance;
flat out float v_bend;

void main()
{
    // rlvk rotates vertexNormal by the camera view matrix, so store only the
    // rotation-invariant HDR peak in length(vertexNormal) and un-rotated linear
    // chromaticity in vertexColor.rgb.
    float peak = length(vertexNormal);
    v_radiance = vertexColor.rgb * peak;
    v_bend = vertexColor.a * 2.0 - 1.0;
    VS_FinalOutput(vertexPosition);
}
