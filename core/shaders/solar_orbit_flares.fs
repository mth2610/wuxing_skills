#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor;
uniform vec3 u_bodyColor;
uniform vec3 u_glowColor;
uniform vec4 u_motion; // t01, ageSec, interceptBoost, pad
uniform vec4 u_params; // density, emissionGain, seed, pad
uniform vec4 u_render; // emissionPass, fadeAlpha, pad, pad

void main()
{
    // fragTexCoord.x = arc s [0=leading comet head .. 1=trailing flame tail]
    // fragTexCoord.y = ribbon width v [0..1], 0.5 = spine center
    float s = clamp(fragTexCoord.x, 0.0, 1.0);
    float v = fragTexCoord.y * 2.0 - 1.0;

    float t      = clamp(u_motion.x, 0.0, 1.0);
    float ageSec = u_motion.y;
    float boost  = clamp(u_motion.z, 0.0, 1.5);

    float densityMul   = clamp(u_params.x, 0.1, 2.4);
    float emissionGain = max(u_params.y, 0.0);
    float seed         = u_params.z;

    int   emissionPass = int(u_render.x + 0.5);
    float fadeAlpha    = clamp(u_render.y, 0.0, 1.0);

    vec2 nUv = vec2(s * 5.2 - ageSec * 5.4 + seed, v * 2.1);
    float n1 = fbm2(nUv);
    float n2 = fbm2(nUv * 2.0 + vec2(n1 * 1.1, -ageSec * 2.8));

    // Comet nucleus at s = 0, smoothly tapering wispy plasma ribbon tail along s = 0..1
    float taperWidth = mix(0.95, 0.18, pow(s, 0.65));
    float absV = abs(v + (n1 - 0.5) * 0.24 * s) / max(taperWidth, 0.08);
    float acrossMask = 1.0 - smoothstep(0.45, 1.0, absV);

    // Rounded solar comet head at s = 0..0.18
    float headDist = length(vec2((s - 0.07) * 5.8, v * 1.25));
    float headCore = exp(-headDist * headDist * 2.4);

    float tailFade = smoothstep(0.0, 0.04, s) * (1.0 - smoothstep(0.68 - n2 * 0.22, 1.0, s));
    float life     = smoothstep(0.0, 0.08, t) * (1.0 - smoothstep(0.90, 1.0, t)) * fadeAlpha;
    float shape    = max(headCore, acrossMask * tailFade * (0.65 + 0.55 * n2));
    float env      = shape * life;
    if (env < 0.004) discard;

    float spineHot = exp(-absV * absV * 5.0) * (1.0 - s * 0.72) * (0.60 + 0.50 * n1);

    if (emissionPass != 0) {
        if (emissionGain <= 0.001) discard;
        float glowMask = (headCore * (1.35 + 0.75 * boost) + spineHot * 0.95) * life * densityMul;
        if (glowMask < 0.004) discard;
        float heat = clamp(headCore * 1.15 + spineHot * 0.65 + boost * 0.35, 0.0, 1.0);
        vec3 col = mix(u_bodyColor, u_glowColor, smoothstep(0.15, 0.80, heat));
        col = mix(col, vec3(1.0, 0.97, 0.86), clamp(headCore * 0.75, 0.0, 0.92));
        vec3 glow = VFX_TonemapSafeEmission(col, emissionGain, glowMask);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
        return;
    }

    // BODY pass: dark charred-soot comet wake + crimson mantle -> bold contrast on daylight without any dome!
    float bodyCov = clamp((acrossMask * tailFade * (0.78 + 0.32 * n1) + headCore * 0.88) * life * densityMul, 0.0, 0.94);
    if (bodyCov < 0.004) discard;
    vec3 bodyCol = mix(u_shadowColor, u_bodyColor, clamp(headCore * 0.65 + spineHot * 0.45, 0.0, 0.85));
    finalColor = VFX_ResolveBody(bodyCol, 1.0, bodyCov);
}
