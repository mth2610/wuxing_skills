#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;
out vec3 stonePosition;
out float stoneValue;

void main()
{
    float localY = dot(vertexColor.rg, vec2(65280.0, 255.0)) * (16.0 / 65535.0) - 8.0;
    stonePosition = vec3(vertexTexCoord.x, localY, vertexTexCoord.y);
    stoneValue = vertexColor.b;
    VS_FinalOutput(vertexPosition); // immediate-mode vertices and normals are already in view space
}
