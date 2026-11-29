#version 330
#ifdef INSTANCED
#include "core/shaders/common/vs_instanced_header.glsl"
#else
#include "core/shaders/common/vs_header.glsl"
#endif
#include "core/shaders/common/wood_fx.glsl"

uniform float u_growth;
uniform float u_birth;
uniform float u_span;
uniform float u_tipLen;
uniform float u_swayAmp;

void main() {
    // The CPU supplies the same deformed spine to body, attachments and shadows.
    vec3 localDisplaced = vertexPosition;

    fragPosition = localDisplaced;
    fragNormal   = vertexNormal;
    fragTexCoord = vertexTexCoord;
    gl_Position  = mvp * vec4(localDisplaced, 1.0);
}
