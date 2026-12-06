#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;
out vec4 burstColor;
out vec3 burstPosition;

void main()
{
    burstColor = vertexColor;
    burstPosition = vertexPosition;
    VS_FinalOutput(vertexPosition);
}
