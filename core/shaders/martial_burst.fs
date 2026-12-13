#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/shockwave_disc.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec4 burstColor;

void main()
{
    float u = fragTexCoord.x;
    float v = fragTexCoord.y;
    float opacity = burstColor.a;
    vec3 tint = burstColor.rgb;
    vec3 light = mix(tint, vec3(1.0), 0.38);
    if (v > 3.5) {
        // A short tapered glint, softer at the trailing end.
        float grain = smoothstep(0.0, 0.65, u) * (1.0 - smoothstep(0.73, 1.0, u))
                    * (1.0 - smoothstep(0.0, 0.49, abs(v - 4.5)));
        finalColor = VFX_ResolvePremultiplied(tint * 0.15, 1.0, opacity * grain,
                                              light, grain * grain * opacity, 2.8);
        return;
    }
    if (v > 1.5) {
        float edge = abs(v - 2.5);
        float filament = 1.0 - smoothstep(0.0, 0.49, edge);
        float fiber = 1.0 - smoothstep(0.0, 0.17, edge);
        finalColor = VFX_ResolvePremultiplied(tint * 0.20, 1.0, filament * opacity,
                                              light, (fiber + 0.20 * filament) * opacity, 1.6);
        return;
    }

    // Follow the curling surface in material space. Integer angular periods
    // close the ground ring and keep the pressure front free of world-space crawl.
    float billow = ShockwavePolar(vec2(u * 9.0 - v * 0.82, v * 2.3), 9.0);
    float roll = ShockwavePolar(vec2(u * 21.0 + billow, v * 3.6 + billow), 21.0);
    float rake = v + 0.21 * (billow - 0.5) + 0.08 * (roll - 0.5);
    float streak = ShockwavePolar(vec2(u * 38.0 + roll, rake * 10.0), 38.0);
    streak = mix(streak, 0.5, smoothstep(0.25, 0.75, fwidth(u) * 38.0));
    float breakup = 0.48 * billow + 0.33 * roll + 0.19 * streak;
    float edges = smoothstep(0.0, 0.39, v) * (1.0 - smoothstep(0.72, 1.0, v));
    // Break up the skirt more than the nose, so the terrain shows
    // through in pockets between the rolling clumps.
    float dust = ShockwavePolar(vec2(73.0 * u + 2.9 * roll, rake * 14.0 + 2.6 * streak), 73.0);
    dust = mix(dust, 0.5, smoothstep(0.28, 0.84, fwidth(u) * 73.0));
    float cloud = 0.65 * breakup + 0.35 * dust;
    float body = edges * smoothstep(0.38, 0.68, cloud + 0.03 * edges);
    float aa = clamp(fwidth(rake) * 0.50, 0.002, 0.11);
    float crest = ShockwaveBand(rake - 0.72, 0.039, aa);
    float fold = ShockwaveBand(rake - 0.54 + 0.11 * roll, 0.026, aa);
    float whorl = ShockwaveBand(rake - 0.32 + 0.18 * (streak - 0.5), 0.051, aa);
    float wake = (0.73 * fold + 0.45 * whorl) * smoothstep(0.24, 0.73, roll);
    float line = crest * (0.14 + 0.86 * smoothstep(0.34, 0.70, cloud));
    float fringe = edges * smoothstep(0.51, 0.84, streak) * dust;
    float density = 1.58 * body + edges * (0.74 * line + wake);
    float coverage = 1.0 - exp2(-1.32 * opacity * density);
    float emission = (1.62 * line + wake * 0.94 + 0.58 * fringe) * edges * opacity;
    vec3 carrier = mix(tint * tint, tint, dust) * (0.04 + 0.38 * cloud + 0.13 * v);
    finalColor = VFX_ResolvePremultiplied(carrier, 1.0, coverage, light, emission, 1.0);
}
