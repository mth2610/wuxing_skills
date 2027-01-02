#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;

uniform mat4 u_worldFromShaderSpace;

out vec3 v_worldPos;
out vec3 v_worldNormal;
out vec4 v_data;      // r = foam (or finger profile for kind 7), g = kind/15, b = fade, a = encoded diameter or sheet weight
out vec2 v_sheetData; // age ratio, stock per texture period

void main()
{
    v_data = vertexColor;
    VS_FinalOutput(vertexPosition);
    // Immediate-mode rlVertex3f/rlNormal3f bake the view transform on CPU.
    // Invert once to recover true world space for 3D flow, Fresnel, and lighting.
    v_worldPos = (u_worldFromShaderSpace * vec4(vertexPosition, 1.0)).xyz;
    int kind = int(vertexColor.g * 15.0 + 0.5);
    if (kind == 7) {
        // Undo both the CPU rotation and any normalization of rlNormal3f.
        // The homogeneous coordinate from LmEmitVert is always one.
        vec3 meta = mat3(u_worldFromShaderSpace) * vertexNormal;
        v_sheetData = vec2(meta.x, meta.y * 0.01) / max(meta.z, 1e-6);
        v_worldNormal = vec3(0.0, 1.0, 0.0);
    } else {
        v_sheetData = vec2(0.0);
        vec3 wn = mat3(u_worldFromShaderSpace) * vertexNormal;
        float wnLen = length(wn);
        v_worldNormal = (wnLen > 0.0001) ? (wn / wnLen) : vec3(0.0, 1.0, 0.0);
    }
}
