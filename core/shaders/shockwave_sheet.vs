#version 330
#include "core/shaders/common/vs_header.glsl"

uniform vec3 u_axisX;
uniform vec3 u_axisY;
uniform vec3 u_axisZ;

out vec3 v_unitDir;

void main()
{
    // vertexNormal carries the un-displaced local unitDir/pointOn coordinate so
    // triplanar noise and polar clipping stay locked to the wave while
    // fragNormal is transformed into view space for Fresnel.
    v_unitDir = vertexNormal;
    vec3 worldDir = u_axisX * vertexNormal.x +
                    u_axisY * vertexNormal.y +
                    u_axisZ * vertexNormal.z;
    fragPosition = vec3(matModel * vec4(vertexPosition, 1.0));
    fragNormal = vec3(matModel * vec4(worldDir, 0.0));
    fragTexCoord = vertexTexCoord;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
