#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;

uniform mat4 u_worldFromShaderSpace;

out vec3 v_worldPos;
out vec3 v_worldNormal;
out vec4 v_data;      // r = foam (or uvScaleU/10 for kind 7), g = kind/15, b = fade, a = coverage/weight
out vec4 v_sheetData; // For kind 7 (Lagrangian sheet): x=ageRatio, y=stock, z=fingerL, w=rawAge

void main()
{
    v_data = vertexColor;
    VS_FinalOutput(vertexPosition);
    // Immediate-mode rlVertex3f/rlNormal3f bake the view transform on CPU.
    // Invert once to recover true world space for 3D flow, Fresnel, and lighting.
    v_worldPos = (u_worldFromShaderSpace * vec4(vertexPosition, 1.0)).xyz;
    int kind = int(vertexColor.g * 15.0 + 0.5);
    if (kind == 7) {
        // Lagrangian sheet computes geometric face normal via screen-space dFdx/dFdy cross product,
        // freeing vertexNormal to carry exact untransformed (ageRatio, stock, fingerL).
        v_sheetData = vec4(vertexNormal, 1.0);
        v_worldNormal = vec3(0.0, 1.0, 0.0);
    } else {
        v_sheetData = vec4(0.0);
        vec3 wn = mat3(u_worldFromShaderSpace) * vertexNormal;
        float wnLen = length(wn);
        v_worldNormal = (wnLen > 0.0001) ? (wn / wnLen) : vec3(0.0, 1.0, 0.0);
    }
}
