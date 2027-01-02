#version 330

#ifdef GL_ES
precision highp float;
#endif

in vec4 v_currClip;
in vec4 v_prevClip;
in vec2 fragTexCoord;
in float v_lodVis;
in vec3 v_cameraDelta;
in float v_reactive;

uniform sampler2D u_treeFoliageAtlas;

layout(location = 0) out vec4 outVelocity;
layout(location = 1) out vec4 outFlags;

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
        float distSq = max(dot(v_cameraDelta, v_cameraDelta), 1e-6);
        float cutoff = mix(0.42, 0.34, clamp(distSq * (1.0 / 4900.0), 0.0, 1.0));
        float nearFade = 1.0 - smoothstep(0.20, 1.90, distSq);
        if (alpha < cutoff + nearFade * 0.56)
            discard;
    }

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
