#version 330
#include "core/shaders/common/vs_header.glsl"

uniform vec4 u_motion; // t01, ageSec, swirl, waveAmp

void main()
{
    float u = vertexTexCoord.x;
    float env = sin(clamp(u, 0.0, 1.0) * 3.14159265);
    float ageSec = u_motion.y;
    float swirl = u_motion.z;
    float waveAmp = u_motion.w;

    vec3 pos = vertexPosition;
    float wave  = sin(u * 9.0 - ageSec * (3.2 * swirl) + pos.x * 0.7);
    float wave2 = cos(u * 5.0 - ageSec * (1.9 * swirl) + pos.z * 0.6);

    pos.y += (wave * 0.09 + wave2 * 0.05) * env * waveAmp;
    pos.xz += vec2(wave2, -wave) * 0.07 * env * waveAmp;

    VS_FinalOutput(pos);
}
