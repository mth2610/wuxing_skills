#version 330
#include "core/shaders/common/vs_header.glsl"

// View-space immediate-mode VS for Volumetric Qi Transfer arcane sigils, flares & 3D helical motes
in vec4 vertexColor;

out vec4  v_color;
out float v_viewZ;

void main()
{
    v_color      = vertexColor;
    v_viewZ      = -vertexPosition.z;
    fragPosition = vertexPosition;
    fragNormal   = normalize(vertexNormal);
    fragTexCoord = vertexTexCoord;
    gl_Position  = mvp * vec4(vertexPosition, 1.0);
}
