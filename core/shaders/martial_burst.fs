#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec4 burstColor;
in vec3 burstPosition;

void main()
{
    float crossFlow = fragTexCoord.y;
    float phase = fragTexCoord.x;
    vec2 p = vec2(burstPosition.x + burstPosition.y * 0.62,
                  burstPosition.z + burstPosition.y * 1.28);
    float billow = vnoise(p * 2.25 + vec2(phase * 1.9, -phase * 1.1));
    float streak = vnoise(p * 6.2 + vec2(billow * 1.4 + crossFlow * 3.1, phase));
    float breakup = mix(billow, streak, 0.37);

    // Broad colored body, broken like dust rolling off the pressure front.
    float edges = smoothstep(0.015, 0.27 + 0.23 * billow, crossFlow) *
                  (1.0 - smoothstep(0.65 + 0.17 * streak, 0.995, crossFlow));
    float body = edges * smoothstep(0.30, 0.73, breakup + edges * 0.12);
    float coverage = body * burstColor.a * 0.82;

    // The compressed leading edge and a quieter, ragged layer behind it.
    float fold = crossFlow - 0.69 + (billow - 0.5) * 0.27 + (streak - 0.5) * 0.07;
    float aa = clamp(fwidth(fold), 0.006, 0.10);
    float crest = (1.0 - smoothstep(0.009, 0.045 + aa, abs(fold))) *
                  smoothstep(0.43, 0.75, streak + 0.16 * billow);
    float wake = (1.0 - smoothstep(0.02, 0.095 + aa, abs(fold + 0.22))) *
                 smoothstep(0.41, 0.75, billow);
    float emission = (crest * 1.13 + wake * 0.25) * edges * burstColor.a;
    vec3 tint = burstColor.rgb;
    vec3 carrier = tint * (0.17 + 0.52 * breakup + 0.11 * wake);
    vec3 light = mix(tint, vec3(1.0), 0.32);
    finalColor = VFX_ResolvePremultiplied(carrier, 1.0, coverage, light, emission, 1.12);
}
