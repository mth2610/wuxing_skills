#version 330
#include "core/shaders/common/vfx_lights.glsl"
#include "maps/toolkit/shaders/map_shadow.glsl"
#include "maps/toolkit/shaders/nature_surface.glsl"

in vec3 v_color;
in vec2 v_strandUV;
in float v_plumeFade;
flat in float v_isStrand;
in float v_distToCam;
in vec3 v_worldPos;
in vec3 v_normal;
in vec4 v_lightSpace;
in vec4 v_staticLightSpace;

out vec4 finalColor;

void main()
{
    float edgeDist = abs(v_strandUV.x);
    float along = v_strandUV.y;
    // Along-strand geometry and view-distance fade are separate quantities.
    // Keep a small attached base on the fibers and preserve solid stem coverage.
    float longitudinal = mix(0.45, 1.0, smoothstep(0.0, 0.16, along));
    float edgeCoverage = 1.0 - smoothstep(0.38, 0.98, edgeDist);
    float alpha = v_isStrand > 0.5
        ? min(1.0, 1.75 * longitudinal * edgeCoverage * v_plumeFade)
        : v_plumeFade;
    if (alpha < 0.26)
        discard;

    // Shadow receiver
    vec3 N = v_normal * inversesqrt(max(dot(v_normal, v_normal), 1e-8));
    float lightLenSq = dot(u_lightDir, u_lightDir);
    vec3 L = lightLenSq > 1e-8 ? u_lightDir * inversesqrt(lightLenSq) : vec3(0.0, 1.0, 0.0);
    float shadowVis = FoliageShadowVisibility(
        v_lightSpace, v_staticLightSpace, N, L, v_worldPos, v_distToCam);

    // Cloud shadow
    float distSq = v_distToCam * v_distToCam;
    if (shadowVis > 0.001 && distSq < 900.0) {
        float cloudDistFade = FastRamp(576.0, 900.0, distSq);
        float cloudVis = mix(Environment_CloudVisibility(u_cloudNoise, v_worldPos), 0.92, cloudDistFade);
        shadowVis *= cloudVis;
    }

    // Mie backlit golden-hour silk rim on Cỏ Lau plumes (V points from fragment toward camera)
    vec3 toCam = u_viewPos - v_worldPos;
    vec3 V = toCam * inversesqrt(max(dot(toCam, toCam), 1e-8));
    float mieDot = max(dot(V, -L), 0.0);
    float mie2 = mieDot * mieDot;
    float silkRim = (1.0 - edgeDist * 0.42) * (0.38 + 0.62 * v_strandUV.y);
    vec3 backlitSilk = u_lightColor * ((mie2 * mie2 * 0.82 + mieDot * 0.26) * silkRim * v_isStrand);

    vec3 plumeTone = mix(v_color * 0.92, v_color * 1.08, mix(1.0, along, v_isStrand));
    vec3 lit = plumeTone * mix(0.68, 1.06, shadowVis) + backlitSilk * mix(0.46, 1.0, shadowVis);
    if (distSq < 900.0) {
        lit += VFXLights_Accumulate(v_worldPos, N, lit * 0.4);
    }
    if (u_aerialHaze.a > 0.001 && distSq > 1156.0 && u_gfxDebugView != 17) {
        lit = Environment_ApplyAerialPerspective(
            lit, v_distToCam, v_worldPos.y, u_aerialHaze.rgb, u_aerialHaze.a * 0.76, 0.0);
    }

    if (u_gfxDebugView != 0 && u_gfxDebugView != 16) {
        if (u_gfxDebugView == 1) lit = vec3(1.0);
        else if (u_gfxDebugView == 2) lit = v_color;
        else if (u_gfxDebugView == 3) lit = N * 0.5 + 0.5;
        else if (u_gfxDebugView == 7) lit = vec3(shadowVis);
        else if (u_gfxDebugView == 10) {
            vec2 cell = floor(v_worldPos.xz * 2.0);
            float idHash = fract(52.9829189 * fract(dot(cell, vec2(0.06711056, 0.00583715))));
            lit = vec3(idHash, fract(idHash * 3.7), 1.0 - idHash);
        } else if (u_gfxDebugView == 17) {
            lit = vec3(0.5) * mix(0.68, 1.06, shadowVis);
        }
    }
    finalColor = vec4(lit, 1.0);
}
