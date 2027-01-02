#version 330
#ifndef SHRUB_NO_VFX_LIGHTS
#include "core/shaders/common/vfx_lights.glsl"
#endif
// Dense undergrowth canopies receive clean bilinear foliage shadows without PCSS overhead.
#define MAP_SHADOW_FILTER_QUALITY 1
#define MAP_SHADOW_NEAR_PRIORITY 1
#include "maps/toolkit/shaders/map_shadow.glsl"
#include "environment/shaders/cloud_shadow.glsl"
#include "environment/shaders/hemisphere_lighting.glsl"

in vec3 fragPosition;
in vec3 fragNormal;
in vec4 fragColor;     // rgb = albedo, a = part mask (0=bark, 0.5=accent/thorn, 1.0=foliage)
in vec4 v_shrubParams; // x = rootHeight, y = dryness, z = scorch, w = frost
in vec4 v_lightSpace;
in vec4 v_staticLightSpace;

uniform sampler2D u_cloudNoise;
uniform vec3 u_lightDir;
uniform vec3 u_lightColor;
uniform vec3 u_ambientColor;
uniform vec3 u_groundBounceTint;
uniform vec4 u_aerialHaze;
uniform vec3 u_viewPos;

out vec4 finalColor;

void main()
{
    vec3 albedo = fragColor.rgb;
    float foliageMask = smoothstep(0.45, 0.95, fragColor.a);
    float rootHeight = v_shrubParams.x;
    float dryness = v_shrubParams.y;
    float scorch = v_shrubParams.z;
    float frost = v_shrubParams.w;

    // Preserve outward canopy-dome normal on thin foliage back-faces; true flip on woody stems.
    vec3 foliageBack = mix(fragNormal, vec3(0.0, 0.42, 0.0), 0.16);
    vec3 rawN = gl_FrontFacing
        ? fragNormal
        : mix(-fragNormal, foliageBack, foliageMask);
    vec3 N = rawN * inversesqrt(max(dot(rawN, rawN), 1e-8));

    vec3 toCam = u_viewPos - fragPosition;
    float distSq = max(dot(toCam, toCam), 1e-6);
    vec3 L = u_lightDir * inversesqrt(max(dot(u_lightDir, u_lightDir), 1e-8));

    // Physiological dryness, scorch, and alpine frost modulation
    if (dryness > 0.01 && foliageMask > 0.01) {
        albedo = mix(albedo, albedo * vec3(1.06, 0.98, 0.78), dryness * foliageMask * 0.45);
    }
    vec3 emberGlow = vec3(0.0);
    if (scorch > 0.01) {
        albedo = mix(albedo, vec3(0.06, 0.055, 0.05), scorch * (0.55 + 0.35 * rootHeight));
        if (scorch > 0.45 && rootHeight > 0.65) {
            float tipEmber = smoothstep(0.65, 0.98, rootHeight) * smoothstep(0.45, 0.95, scorch);
            emberGlow = vec3(1.65, 0.38, 0.06) * (tipEmber * 0.55);
        }
    }
    if (frost > 0.01 && N.y > 0.18 && rootHeight > 0.20) {
        float snowSlope = smoothstep(0.18, 0.72, N.y) * smoothstep(0.20, 0.85, rootHeight);
        albedo = mix(albedo, vec3(0.84, 0.91, 0.97), snowSlope * frost * 0.72);
    }

    float dynCov = 0.0;
    float shadow = (v_lightSpace.w > 0.0 || v_staticLightSpace.w > 0.0)
        ? MapShadowVisibilityCovLS(v_lightSpace, v_staticLightSpace, N, L, dynCov)
        : 1.0;
    float directVis = (shadow > 0.001)
        ? (shadow * Environment_CloudVisibility(u_cloudNoise, fragPosition))
        : 0.0;

    // Wrap diffuse for foliage volume; crisp Lambert for woody stems/thorns
    float ndlRaw = dot(N, L);
    float ndl = mix(max(ndlRaw, 0.0), clamp((ndlRaw + 0.42) * 0.7042, 0.0, 1.0), foliageMask);

    // Waxy cuticle Fresnel sheen & backlit Mie SSS (skipped on woody stems and shadowed/charred parts)
    vec3 foliageAcc = vec3(0.0);
    if (foliageMask > 0.01) {
        vec3 V = toCam * inversesqrt(distSq);
        float oneMinusNV = clamp(1.0 - max(dot(N, V), 0.0), 0.0, 1.0);
        float om2 = oneMinusNV * oneMinusNV;
        float sageSheen = (om2 * om2) * mix(0.14, 0.32, dryness) * foliageMask * (1.0 - scorch * 0.8);
        foliageAcc += u_lightColor * (sageSheen * mix(0.45, 1.0, directVis));

        if (directVis > 0.005 && scorch < 0.99) {
            float backLit = max(dot(V, -L), 0.0);
            float backScatter = (backLit * backLit * backLit) * foliageMask * (1.0 - scorch * 0.9);
            if (backScatter > 0.001) {
                vec3 sssTint = mix(vec3(1.20, 1.38, 0.65), vec3(1.18, 1.02, 0.68), dryness);
                foliageAcc += u_lightColor * (albedo * sssTint * (backScatter * 0.38 * directVis));
            }
        }
    }

    // Ground root contact AO + interior bush-core darkening + subtle leaf-sprig rim separation
    float rootAO = mix(0.38, 1.0, smoothstep(0.0, 0.42, rootHeight));
    float coreAO = mix(0.68, 1.04, smoothstep(0.10, 0.88, rootHeight));
    float leafTipBoost = mix(1.0, mix(0.90, 1.14, smoothstep(0.35, 0.95, rootHeight)), foliageMask);

    vec3 bounceTint = (frost > 0.01)
        ? mix(u_groundBounceTint, vec3(0.82, 0.89, 1.00), frost * 0.75)
        : u_groundBounceTint;
    vec3 hemi = Environment_HemisphereIrradianceTinted(N, u_ambientColor, bounceTint);
    vec3 lit = albedo * leafTipBoost * (hemi + u_lightColor * (ndl * directVis)) * (rootAO * coreAO)
             + foliageAcc + emberGlow;

#ifndef SHRUB_NO_VFX_LIGHTS
    if (distSq < 1225.0) {
        lit += VFXLights_Accumulate(fragPosition, N, albedo);
    }
#endif

    if (u_aerialHaze.a > 0.001 && distSq > 4225.0) {
        float camDist = sqrt(distSq);
        float air = 1.0 - exp(-max(camDist - 65.0, 0.0) * 0.00155);
        lit = mix(lit, u_aerialHaze.rgb, air * u_aerialHaze.a);
    }

    finalColor = vec4(lit, 1.0);
}
