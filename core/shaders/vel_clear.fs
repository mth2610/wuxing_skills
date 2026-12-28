#version 330

#ifdef GL_ES
precision mediump float;
#endif

layout(location = 0) out vec4 outNormalRM;
layout(location = 1) out vec4 outVelocity;
layout(location = 2) out vec4 outFlags;

void main()
{
    outNormalRM = vec4(0.5, 0.5, 0.8, 0.0);
    outVelocity = vec4(0.0);
    outFlags    = vec4(0.0);
}
