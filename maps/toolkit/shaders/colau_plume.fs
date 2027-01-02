#version 330
#include "core/shaders/common/vfx_lights.glsl"
#include "maps/toolkit/shaders/map_shadow.glsl"
#include "maps/toolkit/shaders/nature_surface.glsl"

uniform sampler2D u_coLauSilkAtlas;

in vec3 v_color;
in vec2 v_st;
flat in float v_isPlume;
in float v_plumeFade;
in float v_distToCam;
in vec3 v_worldPos;
in vec3 v_normal;
in vec4 v_lightSpace;
in vec4 v_staticLightSpace;

out vec4 finalColor;

void main()
{
    vec2 dx = dFdx(v_st), dy = dFdy(v_st);
    vec4 texel = vec4(1.0);
    if (v_isPlume > 0.5)
        texel = textureGrad(u_coLauSilkAtlas, v_st, dx, dy);
    float a = (v_isPlume > 0.5)
        ? smoothstep(0.14, 0.68, texel.a) * v_plumeFade
        : v_plumeFade;
    if (a < 0.42)
        discard;

    // Soft volumetric barbule shading from atlas R (recessed spine -> luminous silk tips) and B (radial core).
    float radialAO = mix(1.0, 0.84, texel.b);
    float fiberShade = mix(1.0, (0.56 + 0.56 * texel.r) * radialAO, v_isPlume);

    vec3 N = v_normal * inversesqrt(max(dot(v_normal, v_normal), 1e-8));
    float lightLenSq = dot(u_lightDir, u_lightDir);
    vec3 L = lightLenSq > 1e-8 ? u_lightDir * inversesqrt(lightLenSq) : vec3(0.0, 1.0, 0.0);
    float shadowVis = FoliageShadowVisibility(
        v_lightSpace, v_staticLightSpace, N, L, v_worldPos, v_distToCam);

    float distSq = v_distToCam * v_distToCam;
    if (shadowVis > 0.001 && distSq < 900.0) {
        float cloudDistFade = FastRamp(576.0, 900.0, distSq);
        float cloudVis = mix(Environment_CloudVisibility(u_cloudNoise, v_worldPos), 0.92, cloudDistFade);
        shadowVis *= cloudVis;
    }

    // Silky backlit Mie halo on feathered plumes (V points from fragment toward camera).
    vec3 backlitSilk = vec3(0.0);
    if (v_isPlume > 0.5) {
        vec3 toCam = u_viewPos - v_worldPos;
        vec3 V = toCam * inversesqrt(max(dot(toCam, toCam), 1e-8));
        float mieDot = max(dot(V, -L), 0.0);
        float mie2 = mieDot * mieDot;
        float edgeFeather = 1.0 - abs(v_st.x - 0.5) * 0.72;
        backlitSilk = u_lightColor * ((mie2 * mie2 * 0.78 + mieDot * 0.24) * edgeFeather * v_isPlume);
    }

    vec3 lit = v_color * fiberShade * mix(0.68, 1.06, shadowVis)
             + backlitSilk * mix(0.46, 1.0, shadowVis);
    if (distSq < 900.0) {
        lit += VFXLights_Accumulate(v_worldPos, N, lit * 0.4);
    }
    if (u_aerialHaze.a > 0.001 && distSq > 1156.0 && u_gfxDebugView != 17) {
        lit = Environment_ApplyAerialPerspective(
            lit, v_distToCam, v_worldPos.y, u_aerialHaze.rgb, u_aerialHaze.a * 0.76, 0.0);
    }

    if (u_gfxDebugView != 0 && u_gfxDebugView != 16) {
        if (u_gfxDebugView == 1) lit = vec3(1.0);
        else if (u_gfxDebugView == 2) lit = v_color * fiberShade;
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
