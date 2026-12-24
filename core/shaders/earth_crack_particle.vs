#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;
out vec4 partColor;

void main()
{
    partColor = vertexColor;
    VS_FinalOutput(vertexPosition);
}
