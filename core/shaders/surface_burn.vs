#version 330
#include "core/shaders/common/vs_header.glsl"

out vec3 v_eye;

void main()
{
    // The immediate-mode batch has already transformed positions to view space.
    v_eye = vertexPosition;
    VS_FinalOutput(vertexPosition);
}
