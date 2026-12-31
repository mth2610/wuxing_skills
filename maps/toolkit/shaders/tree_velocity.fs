#version 330

#ifdef GL_ES
precision highp float;
#endif

in vec4 v_currClip;
in vec4 v_prevClip;
in vec2 fragTexCoord;
in float v_lodVis;
in float v_distSq;
in float v_reactive;

uniform sampler2D u_treeFoliageAtlas;

layout(location = 0) out vec4 outNormalRM;
layout(location = 1) out vec4 outVelocity;
layout(location = 2) out vec4 outFlags;

float TreeVel_IGN(vec2 fragXY)
{
    return fract(52.9829189 * fract(dot(fragXY, vec2(0.06711056, 0.00583715))));
}

void main()
{
    // Compute derivatives in uniform control flow before any discard.
    vec2 uvDx = dFdx(fragTexCoord);
    vec2 uvDy = dFdy(fragTexCoord);

    if (v_lodVis < 0.995) {
        float dither = TreeVel_IGN(gl_FragCoord.xy);
        if (v_lodVis < 0.0) {
            float vis = -v_lodVis;
            if (vis <= 0.005 || (1.0 - vis) >= dither)
                discard;
        } else if (v_lodVis <= 0.005 || v_lodVis < dither) {
            discard;
        }
    }

    if (fragTexCoord.x >= 0.0) {
        float alpha = textureGrad(u_treeFoliageAtlas, fragTexCoord, uvDx, uvDy).a;
        float cutoff = mix(0.42, 0.34, clamp(v_distSq * (1.0 / 4900.0), 0.0, 1.0));
        if (alpha < cutoff)
            discard;
    }

    vec2 currUV = (v_currClip.xy / max(abs(v_currClip.w), 1e-5)) * 0.5 + 0.5;
    vec2 prevUV = (v_prevClip.xy / max(abs(v_prevClip.w), 1e-5)) * 0.5 + 0.5;
    vec2 vel = currUV - prevUV;
    outNormalRM = vec4(0.5, 0.5, 0.72, 0.0);
    outVelocity = vec4(vel, 0.0, 1.0);
    outFlags    = vec4(0.0, clamp(v_reactive, 0.0, 1.0), 0.0, 1.0);
}
