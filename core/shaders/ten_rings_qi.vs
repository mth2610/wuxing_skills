#version 330
#include "core/shaders/common/vs_header.glsl"

// ============================================================================
// ten_rings_qi.vs — View-space immediate-mode VS for Ten Rings WebGL2 Qi layers
// ============================================================================
// Immediate-mode rlVertex3f / rlNormal3f inside MyBeginMode3D arrive already
// pre-transformed into VIEW space (see core/trails/shaders/trail_volume.vs).
// Passing them through untouched avoids double-rotating normals so
// abs(dot(N, V)) with V = normalize(-fragPosition) is exact at every angle.
// ============================================================================

in vec4 vertexColor;

out vec4 v_color;

void main()
{
    v_color      = vertexColor;
    fragPosition = vertexPosition;
    fragNormal   = normalize(vertexNormal);
    fragTexCoord = vertexTexCoord;
    gl_Position  = mvp * vec4(vertexPosition, 1.0);
}
