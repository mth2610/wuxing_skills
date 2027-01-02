#version 330
#ifdef GL_ES
precision highp float;
#endif

// Unified Sky-Matched Full-Screen Aerial Perspective Pass (JX3 / Hillaire EGSR 2020)
// Runs once over sceneColor using full-res linearized sceneDepth with premultiplied alpha
// (out = L_in + C * T) so terrain, mountains, trees, architecture, and distant rivers share
// identical directional sky-matched scattering and melt seamlessly into the sky dome.

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;      // Linearized scene depth (world meters, view-Z)

#include "environment/shaders/aerial_perspective_common.glsl"

void main()
{
    float rawDepth = textureLod(texture0, fragTexCoord, 0.0).r;
    finalColor = EvalAerialPerspectiveFromDepth(fragTexCoord, rawDepth);
}
