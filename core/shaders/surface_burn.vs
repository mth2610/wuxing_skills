#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;
out vec4 v_fire;
out vec3 v_eye;

void main()
{
    // The immediate-mode batch has already transformed positions to view space.
    v_eye = vertexPosition;
    v_fire = vertexColor;
    VS_FinalOutput(vertexPosition);
}
