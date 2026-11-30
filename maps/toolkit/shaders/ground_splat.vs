#version 330
#include "maps/toolkit/shaders/seismic_displacement.glsl"

// Đợt E / E2 — added so ground_splat.fs can be lit by VFX point lights.
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;

uniform mat4 mvp;
uniform mat4 matModel;
uniform vec3 u_groundOffset;
uniform mat4 u_lightVP;
uniform mat4 u_staticLightVP;

out vec2 fragTexCoord;
out vec3 fragPosition;
out vec3 fragNormal;
out vec3 fragWorldPos;
out vec3 fragWorldNormal;
out vec4 v_lightSpace;
out vec4 v_staticLightSpace;
out vec2 v_macroPatchAndField;

void main()
{
    fragTexCoord = vertexTexCoord;

    vec3 localPos = vertexPosition;
    vec3 wp = localPos + u_groundOffset;
    vec3 displacedNormal = vertexNormal;

    // Evaluate physical seismic wave deformation & exact normal tilt at this world position
    vec2 seismicSlope = vec2(0.0);
    float seismicDY = EvaluateSeismicDisplacement(wp.xz, seismicSlope);
    if (abs(seismicDY) > 1e-5 || dot(seismicSlope, seismicSlope) > 1e-8) {
        localPos.y += seismicDY;
        wp.y += seismicDY;
        vec3 tiltedN = displacedNormal - vec3(seismicSlope.x, 0.0, seismicSlope.y) * max(displacedNormal.y, 0.0);
        displacedNormal = tiltedN * inversesqrt(max(dot(tiltedN, tiltedN), 1e-8));
    }

    vec4 worldVertex = vec4(localPos, 1.0);
    vec4 shaderPos = matModel * worldVertex;
    fragPosition = shaderPos.xyz;

    fragNormal = displacedNormal;
    fragWorldNormal = displacedNormal;
    fragWorldPos = wp;

    v_lightSpace = u_lightVP * shaderPos;
    v_staticLightSpace = u_staticLightVP * shaderPos;

    // Single 4-wide vectorized trig for both macroPatch and macroField
    vec4 macroWaves = sin(
        wp.x * vec4(0.12, -0.07, 0.042, -0.022) +
        wp.z * vec4(0.08,  0.16, 0.028,  0.048) +
        vec4(0.0, 1.5707963, 0.0, 1.35));
    v_macroPatchAndField = vec2(
        macroWaves.x * 0.55 + macroWaves.y * 0.45,
        0.50 + macroWaves.z * 0.32 + macroWaves.w * 0.18);

    gl_Position = mvp * worldVertex;
}