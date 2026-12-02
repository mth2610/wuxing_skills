#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;

uniform float u_progress;

out vec4 vColor;
out vec3 vViewNormal;
out vec3 vViewDir;
out vec4 v_clipPos;

void main()
{
    vColor = vertexColor;
    vec3 pos = vertexPosition + vertexNormal * (smoothstep(0.0, 1.0, u_progress) * 0.08 * (1.0 - vertexTexCoord.y * 0.5));
    vec4 mvPos = matModel * vec4(pos, 1.0);
    vViewNormal = normalize(vec3(matModel * vec4(vertexNormal, 0.0)));
    vViewDir = normalize(-mvPos.xyz);
    VS_FinalOutput(pos);
    v_clipPos = gl_Position;
}
