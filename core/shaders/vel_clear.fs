#version 330

#ifdef GL_ES
precision mediump float;
#endif

// SceneTargets_BeginVelocityPass binds only motion and reactive flags.
layout(location = 0) out vec4 outVelocity;
layout(location = 1) out vec4 outFlags;

void main()
{
    outVelocity = vec4(0.0);
    outFlags    = vec4(0.0);
}
