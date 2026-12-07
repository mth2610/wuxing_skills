#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor;
uniform vec3 u_bodyColor;
uniform vec3 u_glowColor;
uniform vec4 u_motion; // t01, ageSec, spinRad, bladeTeeth
uniform vec4 u_params; // density, emissionGain, seed, pad
uniform vec4 u_render; // emissionPass, fadeAlpha, pad, pad

void main()
{
    // fragTexCoord.x = azimuth [0..1], fragTexCoord.y = radial rNorm [0=inner hollow .. 1=outer sawtooth edge]
    float u = fragTexCoord.x;
    float r = clamp(fragTexCoord.y, 0.0, 1.0);

    float t          = clamp(u_motion.x, 0.0, 1.0);
    float ageSec     = u_motion.y;
    float spinRad    = u_motion.z;
    float teeth      = max(u_motion.w, 3.0);

    float densityMul   = clamp(u_params.x, 0.1, 2.4);
    float emissionGain = max(u_params.y, 0.0);
    float seed         = u_params.z;

    int   emissionPass = int(u_render.x + 0.5);
    float fadeAlpha    = clamp(u_render.y, 0.0, 1.0);

    float ang = u * 6.2831853 + spinRad;
    vec2 dir2 = vec2(cos(ang), sin(ang));

    // Swirling fiery sawtooth blade silhouette
    vec2 nUv = dir2 * (1.8 + r * 1.4) + vec2(seed, -ageSec * 2.4);
    float n1 = fbm2(nUv);
    float n2 = fbm2(nUv * 2.1 + vec2(n1 * 1.2, ageSec * 1.9));

    // Asymmetric curved chakram scythe teeth along outer edge (r -> 1.0)
    float toothWave = pow(0.5 + 0.5 * sin(ang * teeth - r * 3.8 + (n1 - 0.5) * 1.1), 1.6);
    float outerLimit = 0.78 + 0.20 * toothWave + (n2 - 0.5) * 0.07;
    float innerEdge  = smoothstep(0.02, 0.18, r);
    float outerEdge  = 1.0 - smoothstep(outerLimit - 0.08, outerLimit + 0.03, r);
    float bladeMask  = innerEdge * outerEdge;

    float life = smoothstep(0.0, 0.08, t) * (1.0 - smoothstep(0.86, 1.0, t)) * fadeAlpha;
    float env  = bladeMask * life;
    if (env < 0.004) discard;

    // Hot leading cutting rim near outerLimit + fiery inner meridian ring
    float cutRim   = exp(-pow((r - (outerLimit - 0.06)) / 0.095, 2.0)) * (0.65 + 0.55 * toothWave);
    float innerRim = exp(-pow((r - 0.24) / 0.065, 2.0)) * (0.55 + 0.45 * n2);
    float flameSparks = pow(clamp(n2 * toothWave, 0.0, 1.0), 2.2) * smoothstep(0.35, 0.95, r);

    if (emissionPass != 0) {
        if (emissionGain <= 0.001) discard;
        float glowMask = (cutRim * 1.25 + innerRim * 0.62 + flameSparks * 0.90) * env * densityMul;
        if (glowMask < 0.004) discard;
        float heat = clamp(cutRim * 0.95 + flameSparks * 0.65 + innerRim * 0.35, 0.0, 1.0);
        vec3 col = mix(u_bodyColor, u_glowColor, smoothstep(0.15, 0.80, heat));
        col = mix(col, vec3(1.0, 0.96, 0.85), clamp(cutRim * 0.62, 0.0, 0.85));
        vec3 glow = VFX_TonemapSafeEmission(col, emissionGain, glowMask);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
        return;
    }

    // BODY pass: dense charred-obsidian chakram core + burnt vermilion bevel for strong bright-bg darken%
    float coreBand = smoothstep(0.06, 0.26, r) * (1.0 - smoothstep(outerLimit - 0.14, outerLimit, r));
    float bodyCov  = clamp((coreBand * 0.95 + cutRim * 0.55 + n1 * 0.35) * env * densityMul, 0.0, 0.95);
    if (bodyCov < 0.004) discard;
    vec3 bodyCol = mix(u_shadowColor, u_bodyColor, clamp(cutRim * 0.72 + n1 * 0.25, 0.0, 0.88));
    finalColor = VFX_ResolveBody(bodyCol, 1.0, bodyCov);
}
