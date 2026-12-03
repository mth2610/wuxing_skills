#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;

out vec3 v_viewNormal;
out float v_layerWeight;

void main()
{
    vec3 worldN = vertexColor.rgb * 2.0 - 1.0;
    float nLen = length(worldN);
    vec3 safeN = (nLen > 0.05) ? (worldN / nLen) : vec3(0.0, 1.0, 0.0);
    v_viewNormal = normalize(vec3(matModel * vec4(safeN, 0.0)));
    v_layerWeight = vertexColor.a;
    VS_FinalOutput(vertexPosition);
}
