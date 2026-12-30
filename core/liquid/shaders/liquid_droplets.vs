#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;

out vec4 v_props; // r = style/4, g = alpha, b = brightness, a = 1

void main()
{
    v_props = vertexColor;
    VS_FinalOutput(vertexPosition);
}
