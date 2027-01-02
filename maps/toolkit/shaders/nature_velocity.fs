#version 330

#ifdef GL_ES
precision highp float;
#endif

in vec4 v_currClip;
in vec4 v_prevClip;
in float v_reactive;

layout(location = 0) out vec4 outVelocity;
layout(location = 1) out vec4 outFlags;

void main()
{
    // A point behind the previous eye has no valid screen history.
    if (!(v_prevClip.w > 1e-5 && v_currClip.w > 1e-5)) {
        outVelocity = vec4(0.0, 0.0, 0.0, 1.0);
        outFlags = vec4(0.0, 1.0, 0.0, 1.0);
        return;
    }
    vec2 vel = (v_currClip.xy / v_currClip.w - v_prevClip.xy / v_prevClip.w) * 0.5;
    outVelocity = vec4(vel, 0.0, 1.0);
    outFlags    = vec4(0.0, clamp(v_reactive, 0.0, 1.0), 0.0, 1.0);
}
