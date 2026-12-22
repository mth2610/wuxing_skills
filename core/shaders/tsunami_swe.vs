#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;
uniform mat4 u_worldFromShaderSpace;

out vec3 v_worldPos;
out vec4 fragColor;

void main() {
    fragColor = vertexColor;
    VS_FinalOutput(vertexPosition);
    // rlVertex3f and rlNormal3f both apply the current transform on the CPU.
    // Undo it once for world-space lighting and ripples, keeping clip position intact.
    v_worldPos = (u_worldFromShaderSpace * vec4(vertexPosition, 1.0)).xyz;
    fragNormal = mat3(u_worldFromShaderSpace) * vertexNormal;
}
