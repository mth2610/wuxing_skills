#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;
out vec4 fractureColor;

void main()
{
    fractureColor = vertexColor;
    VS_FinalOutput(vertexPosition);
}
