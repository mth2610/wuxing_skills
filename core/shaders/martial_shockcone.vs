#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;

out vec3 v_viewNormal;
out float v_weight;
flat out int v_surface;

void main()
{
    v_viewNormal = vec3(matModel * vec4(vertexColor.rgb * 2.0 - 1.0, 0.0));
    v_weight = vertexColor.a;
    v_surface = int(vertexTexCoord.x);
    VS_FinalOutput(vertexPosition);
}
