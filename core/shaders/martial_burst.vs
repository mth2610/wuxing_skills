#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;
out vec4 burstColor;

void main()
{
    burstColor = vertexColor;
    VS_FinalOutput(vertexPosition);
}
