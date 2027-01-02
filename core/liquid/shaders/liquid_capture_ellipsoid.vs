#version 330
#ifdef GL_ES
precision highp float;
#endif

layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec2 vertexTexCoord;
layout(location = 4) in vec4 vertexTangent;

out vec2 v_ndc;
flat out vec3 v_centerView;
flat out vec3 v_radii;
flat out float v_material;

void main() {
    v_ndc = vertexTexCoord;
    v_centerView = vertexPosition;
    v_radii = vertexTangent.xyz;
    v_material = vertexTangent.w;
    // The fragment shader reconstructs the exact roots and writes depth.
    gl_Position = vec4(vertexTexCoord, 0.0, 1.0);
}
