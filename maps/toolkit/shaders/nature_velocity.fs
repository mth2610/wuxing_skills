#version 330

#ifdef GL_ES
precision highp float;
#endif

in vec4 v_currClip;
in vec4 v_prevClip;
in float v_reactive;

layout(location = 0) out vec4 outNormalRM;
layout(location = 1) out vec4 outVelocity;
layout(location = 2) out vec4 outFlags;

void main()
{
    vec2 currUV = (v_currClip.xy / max(abs(v_currClip.w), 1e-5)) * 0.5 + 0.5;
    vec2 prevUV = (v_prevClip.xy / max(abs(v_prevClip.w), 1e-5)) * 0.5 + 0.5;
    vec2 vel = currUV - prevUV;
    outNormalRM = vec4(0.5, 0.5, 0.72, 0.0);
    outVelocity = vec4(vel, 0.0, 1.0);
    outFlags    = vec4(0.0, clamp(v_reactive, 0.0, 1.0), 0.0, 1.0);
}
