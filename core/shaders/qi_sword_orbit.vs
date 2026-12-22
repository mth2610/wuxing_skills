#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;

out vec4 v_color;

void main()
{
    v_color = vertexColor;
    VS_FinalOutput(vertexPosition);
}
