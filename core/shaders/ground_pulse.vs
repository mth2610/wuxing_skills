#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;

out vec4 v_attr;
out float v_ripple;

void main()
{
    // vertexColor is untouched by rlvk's view-matrix transform:
    //   layer 1 (band): (id, style, unused, weight)
    //   layer 2 (bit):  (v, z, k, weight)
    // length(vertexNormal) carries (1.0 + ripple) rotation-invariantly for bands.
    v_attr = vertexColor;
    v_ripple = length(vertexNormal) - 1.0;
    VS_FinalOutput(vertexPosition);
}
