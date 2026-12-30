#version 330
#include "core/shaders/common/lighting.glsl"
#include "core/shaders/common/noise.glsl"
#include "maps/toolkit/shaders/rock_weathering.glsl"
// Đợt E / E2 — spell/effect point lights. Same shared block as the ground and
// the character so a fireball agrees with every surface it stands on.
#include "core/shaders/common/vfx_lights.glsl"
#include "core/shaders/common/pbr_wuxia.glsl"
#include "core/shaders/common/clustered_lights.glsl"
#include "core/shaders/common/specular_aa.glsl"
#define MAP_SHADOW_NORMAL_OFFSET_TEXELS 1.8
#include "maps/toolkit/shaders/map_shadow.glsl"
#include "environment/shaders/cloud_shadow.glsl"
#include "environment/shaders/hemisphere_lighting.glsl"

// ============================================================
// WUXING — prop_lit Fragment Shader (CORE_ISSUES.md Item 36)
// ============================================================

#ifdef GL_ES
precision highp float;
#endif

in vec3 fragPosition;
in vec3 fragNormal;
in float fragLocalY;

uniform sampler2D texture0;   // diffuse/albedo (raylib MATERIAL_MAP_DIFFUSE convention)
uniform sampler2D texture2;   // tangent-space normal map (MATERIAL_MAP_NORMAL convention)
uniform sampler2D texture3;   // roughness, single channel .r (MATERIAL_MAP_ROUGHNESS convention)

uniform vec4 colDiffuse;      // raylib standard tint uniform (DrawModelEx's tint param)

uniform vec3 u_lightDir;      // surface -> light, shader/view space (PropLit_UpdateLighting)
uniform vec3 u_lightColor;    // sun color, normalized 0..1
uniform vec3 u_ambientColor;  // ambient floor color, normalized 0..1
uniform vec3 u_viewPos;       // camera position in the same shader/view space
uniform float u_rockAridMode; // 0.0 = lush moss/woodland, 1.0 = arid earth/Ninh Thuan granite
uniform float u_rockVolcanicMode; // 0.0 = normal, 1.0 = volcanic basalt/obsidian/sulfur
uniform float u_rockAlpineMode; // 0.0 = normal, 1.0 = snow-capped slate/granite & glacial ice spires
uniform float u_rockMetallicMode; // 0.0 = normal, 1.0 = gold/silver mineral-veined slate & quartz
uniform sampler2D u_cloudNoise;
uniform mat4 u_cloudWorldFromShader;
uniform float u_iblEnabled;
uniform vec4  u_iblSH[9];
uniform int   u_gfxDebugView;

out vec4 finalColor;

// Samples only projections with nonzero weight. UV derivatives come from
// continuous world coordinates before the normal-dependent branch.
void PropSampleRockPlane(vec2 uv, vec2 dx, vec2 dy, float weight,
                         vec3 uAxis, vec3 vAxis, inout vec4 albedo,
                         inout vec3 relief, inout float roughness, inout float variance) {
    if (weight > 0.0) {
        vec3 detail = textureGrad(texture2, uv, dx, dy).rgb * 2.0 - 1.0;
        albedo += textureGrad(texture0, uv, dx, dy) * weight;
        relief += (uAxis * detail.x + vAxis * detail.y) * weight;
        // Mip averaging reduces normal length where grains are unresolved.
        // Broaden reflections there to keep wet cobbles and ore stable in motion.
        roughness += textureGrad(texture3, uv, dx, dy).r * weight;
        variance += max(0.0, 1.0 - dot(detail, detail)) * weight;
    }
}

void main() {
    vec3 toCam = u_viewPos - fragPosition;
    float camDistSq = max(dot(toCam, toCam), 1e-8);
    vec3 viewDir = toCam * inversesqrt(camDistSq);
    float camDist = length(u_viewPos - fragPosition);
    mat3 worldRot = mat3(u_cloudWorldFromShader);
    vec3 worldPosition = vec3(u_cloudWorldFromShader * vec4(fragPosition, 1.0));
    vec3 smoothN = fragNormal * inversesqrt(max(dot(fragNormal, fragNormal), 1e-8));
    vec3 worldSmoothN = worldRot * smoothN;
    float geomNormVar = SpecAA_NormalVariance(worldSmoothN, 0.35, 0.28);
    float isRiverStone = (colDiffuse.a < 0.985) ? 1.0 : smoothstep(0.01, 0.05, colDiffuse.b - colDiffuse.r);

    // Drop inactive axes smoothly and blend around diagonals. The projected
    // relief is expressed in the same world frame as each texture's UV axes.
    vec3 weights = max(abs(worldSmoothN) - vec3(0.32), vec3(0.0));
    weights *= weights;
    weights *= weights;
    weights /= max(dot(weights, vec3(1.0)), 1e-6);
    vec3 worldDx = dFdx(worldPosition);
    vec3 worldDy = dFdy(worldPosition);
    float uvScale = mix(0.38, 0.82, isRiverStone);
    vec3 rockUV = worldPosition * uvScale;
    vec3 dx = worldDx * uvScale;
    vec3 dy = worldDy * uvScale;
    const vec3 axisX = vec3(1.0, 0.0, 0.0);
    const vec3 axisY = vec3(0.0, 1.0, 0.0);
    const vec3 axisZ = vec3(0.0, 0.0, 1.0);
    vec4 albedo = vec4(0.0);
    vec3 relief = vec3(0.0);
    float roughness = 0.0;
    float variance = 0.0;
    PropSampleRockPlane(rockUV.zy, dx.zy, dy.zy, weights.x, axisZ, axisY, albedo, relief, roughness, variance);
    PropSampleRockPlane(rockUV.xz, dx.xz, dy.xz, weights.y, axisX, axisZ, albedo, relief, roughness, variance);
    PropSampleRockPlane(rockUV.xy, dx.xy, dy.xy, weights.z, axisX, axisY, albedo, relief, roughness, variance);

    relief -= worldSmoothN * dot(worldSmoothN, relief);
    vec3 worldNormal = normalize(worldSmoothN + relief * mix(1.20, 0.72, isRiverStone));
    vec3 normal = transpose(worldRot) * worldNormal;
    float reliefFacing = clamp(dot(worldSmoothN, worldNormal), 0.0, 1.0);
    float detailLuma = dot(albedo.rgb, vec3(0.3333333));
    roughness = clamp(roughness, 0.08, 0.98);

    // The source maps carry the actual fractures. Vary mineral colour over
    // metres, reserving cavity shading for relief in the sampled normal map.
    const float weatherScale = 0.62;
    RockWeather stone = RockSampleWeather(worldPosition * weatherScale,
                                           worldDx * weatherScale, worldDy * weatherScale);
    float mineralMix = smoothstep(0.12, 0.88, stone.mineral * 0.68 + stone.wear * 0.32);
    albedo.rgb = mix(albedo.rgb, vec3(detailLuma), 0.08) * 0.96 * colDiffuse.rgb;
    if (u_rockAridMode > 0.5) {
        float texGrain = dot(albedo.rgb, vec3(0.3333333));
        vec3 feldsparBase = mix(vec3(0.68, 0.56, 0.44), vec3(0.86, 0.74, 0.58), stone.wear * 0.62 + 0.20);
        // Darken only natural texture crevices for warm biotite mineral flecks
        float biotiteMask = (1.0 - smoothstep(0.22, 0.46, texGrain)) * 0.42;
        vec3 procGranite = mix(feldsparBase, vec3(0.32, 0.25, 0.20), biotiteMask);
        albedo.rgb = mix(albedo.rgb, procGranite * (0.76 + 0.48 * texGrain), u_rockAridMode * 0.38);
    }

    // Safe fallback if a map forgot to push PropLit_UpdateLighting()
    float lightLenSq = dot(u_lightDir, u_lightDir);
    vec3 lightDir = (lightLenSq > 0.001) ? (u_lightDir * inversesqrt(lightLenSq)) : vec3(0.2923, 0.8770, -0.3812);
    vec3 worldLightDir = worldRot * lightDir;
    vec3 actualLight = (dot(u_lightColor, u_lightColor) > 0.001) ? u_lightColor : vec3(1.0, 0.92, 0.80);
    actualLight *= 1.0 / (1.0 + max(worldLightDir.y - 0.36, 0.0) * 0.82);
    vec3 actualAmbient = (dot(u_ambientColor, u_ambientColor) > 0.001) ? u_ambientColor : vec3(0.36, 0.42, 0.50);

    vec3 rockAlbedo = albedo.rgb * mix(vec3(0.86, 0.83, 0.80), vec3(1.10, 1.06, 1.00), mineralMix);

    // Broken lichen patches prefer rough, sheltered ledges. Keep the stone
    // grain visible through the patina instead of painting opaque green bands.
    float crevice = smoothstep(0.015, 0.24, 1.0 - reliefFacing);
    float mossPatch = clamp(0.36 * stone.wear + 0.64 * (1.0 - stone.mineral)
                          + (roughness - 0.65) * 0.32 + crevice * 0.14, 0.0, 1.0);
    float altitudeMoss = (1.0 - smoothstep(9.5, 13.5, worldPosition.y)) * 0.40 + 0.60;
    float topMossMask = smoothstep(0.62, 0.88, worldNormal.y + crevice * 0.05)
                      * smoothstep(0.08, 0.38, fragLocalY)
                      * smoothstep(0.48, 0.78, mossPatch + (0.48 - detailLuma) * 0.72)
                      * mix(altitudeMoss, 1.0, u_rockAridMode);
    topMossMask *= (1.0 - isRiverStone * 0.92);
    vec3 lushCrownMoss = mix(vec3(0.15, 0.21, 0.10), vec3(0.24, 0.30, 0.14), mossPatch * 0.7 + detailLuma * 0.3);
    vec3 lichenTone = vec3(0.46, 0.45, 0.24);
    lushCrownMoss = mix(lushCrownMoss, lichenTone, smoothstep(0.56, 0.88, albedo.r) * 0.50);
    vec3 aridCrownVarnish = mix(vec3(0.54, 0.44, 0.33), vec3(0.65, 0.53, 0.38), smoothstep(0.40, 0.80, mossPatch * 0.65 + detailLuma * 0.35));
    vec3 crownMossAlbedo = mix(lushCrownMoss, aridCrownVarnish, u_rockAridMode);
    if (u_rockVolcanicMode > 0.5) {
        vec3 volcanicAshSulfur = mix(vec3(0.20, 0.19, 0.21), vec3(0.46, 0.38, 0.16), smoothstep(0.55, 0.90, mossPatch * 0.60 + detailLuma * 0.40));
        crownMossAlbedo = mix(crownMossAlbedo, volcanicAshSulfur, u_rockVolcanicMode);
        // Preserve crisp charcoal basalt relief instead of crushing into pitch-black silhouettes
        rockAlbedo *= mix(vec3(1.0), vec3(0.84, 0.82, 0.85), u_rockVolcanicMode);
    }
    if (u_rockAlpineMode > 0.5) {
        // Thick wind-packed snow cap on upward-facing rock surfaces + cool slate bedrock contrast
        vec3 snowCapAlbedo = mix(vec3(0.80, 0.87, 0.95), vec3(0.92, 0.95, 0.99), smoothstep(0.35, 0.85, mossPatch * 0.5 + detailLuma * 0.5));
        crownMossAlbedo = mix(crownMossAlbedo, snowCapAlbedo, u_rockAlpineMode);
        float snowCapMask = smoothstep(0.46, 0.78, worldNormal.y + crevice * 0.04) * smoothstep(0.02, 0.30, fragLocalY);
        rockAlbedo = mix(rockAlbedo * vec3(0.84, 0.89, 0.96), snowCapAlbedo, snowCapMask * 0.86 * u_rockAlpineMode);
    }
    if (u_rockMetallicMode > 0.5) {
        float veinMask = RockOreSeam(stone, detailLuma, worldPosition) * u_rockMetallicMode;
        vec3 veinTone = mix(vec3(1.00, 0.78, 0.24), vec3(0.92, 0.95, 0.99), smoothstep(0.56, 0.72, stone.mineral));
        rockAlbedo = mix(rockAlbedo * vec3(0.88, 0.90, 0.94), veinTone, veinMask * 0.85);
        roughness = mix(roughness, 0.18, veinMask * 0.85);
    }
    rockAlbedo = mix(rockAlbedo, crownMossAlbedo, topMossMask * mix(0.64, 0.36, max(u_rockAridMode, u_rockVolcanicMode)));
    if (u_rockAridMode > 0.5) {
        // Desert varnish on flanks + pale windblown sand dusting on ledges
        float varnish = smoothstep(0.28, 0.72, mineralMix);
        float flankMask = (1.0 - abs(worldNormal.y)) * smoothstep(-0.1, 0.4, fragLocalY);
        rockAlbedo = mix(rockAlbedo, rockAlbedo * vec3(0.80, 0.74, 0.68), varnish * flankMask * 0.22 * u_rockAridMode);
        float sandDustMask = smoothstep(0.68, 0.92, worldNormal.y) * smoothstep(0.05, 0.35, fragLocalY);
        rockAlbedo = mix(rockAlbedo, vec3(0.72, 0.62, 0.48), sandDustMask * 0.45 * u_rockAridMode);
    }

    // Tight basal soil & root-humus collar grounding (or windblown ochre grus / volcanic ash / alpine snow-drift skirt)
    float skirtTop = mix(mix(-0.04, 0.08, max(u_rockAridMode, u_rockVolcanicMode)), 0.12, u_rockAlpineMode);
    float skirtMask = (1.0 - smoothstep(-0.42, skirtTop, fragLocalY)) * (1.0 - isRiverStone * 0.85);
    vec3 skirtLoam = mix(vec3(0.13, 0.11, 0.08), vec3(0.44, 0.33, 0.22), u_rockAridMode);
    skirtLoam = mix(skirtLoam, vec3(0.16, 0.15, 0.16), u_rockVolcanicMode);
    vec3 lushSkirtMoss = mix(skirtLoam, vec3(0.15, 0.24, 0.09), clamp(worldNormal.y * 0.85 + crevice * 0.35, 0.0, 1.0));
    vec3 aridSkirtSand = mix(skirtLoam, vec3(0.56, 0.44, 0.30), clamp(worldNormal.y * 0.85 + detailLuma * 0.35, 0.0, 1.0));
    vec3 skirtMossAlbedo = mix(lushSkirtMoss, aridSkirtSand, u_rockAridMode);
    skirtMossAlbedo = mix(skirtMossAlbedo, vec3(0.18, 0.17, 0.18), u_rockVolcanicMode);
    skirtMossAlbedo = mix(skirtMossAlbedo, vec3(0.86, 0.90, 0.96), u_rockAlpineMode);
    // Keep alpine granite/slate crag flanks richly dark & weathered so rocks contrast boldly against white snow
    if (u_rockAlpineMode > 0.5) {
        float flankDark = 1.0 - smoothstep(0.52, 0.82, worldNormal.y);
        rockAlbedo *= mix(vec3(1.0), vec3(0.54, 0.58, 0.66), flankDark * u_rockAlpineMode);
    }
    rockAlbedo = mix(rockAlbedo, skirtMossAlbedo, skirtMask * mix(0.68, 0.78, u_rockAlpineMode));
    rockAlbedo *= mix(mix(0.68, 0.86, u_rockAlpineMode), 1.0, smoothstep(-0.36, 0.02, fragLocalY));

    // Subtle windward hoarfrost & crystalline rime in deep alpine fracture crevices (preserves dark slate contrast!)
    if (u_rockAlpineMode > 0.5) {
        vec3 windward = normalize(vec3(0.82, 0.24, -0.52));
        float windFace = smoothstep(0.15, 0.85, dot(worldNormal, windward));
        float rimeMask = clamp((windFace * 0.35 + crevice * 0.30) * (0.40 + 0.60 * stone.wear), 0.0, 0.45) * u_rockAlpineMode;
        rockAlbedo = mix(rockAlbedo, vec3(0.84, 0.89, 0.96), rimeMask * 0.32);
    }

    // Authentic water-tumbled river boulder biofilm, diatom patina & wet waterline meniscus
    float wetBase = 0.0;
    float splashHalo = 0.0;
    if (isRiverStone > 0.5) {
        float riverWetGate = 1.0 - u_rockAridMode;
        wetBase = (1.0 - smoothstep(0.08, 0.38, fragLocalY)) * riverWetGate;
        splashHalo = smoothstep(0.06, 0.36, fragLocalY) * (1.0 - smoothstep(0.34, 0.52, fragLocalY)) * riverWetGate;

        // Darken porous wet stone by 38%
        rockAlbedo *= mix(1.0, 0.62, wetBase * 0.88);

        // Diatom algae patina: velvety greenish-gold biofilm in the damp splash zone (suppressed in arid mode)
        float diatomMask = smoothstep(0.18, 0.75, worldNormal.y) * (splashHalo * 0.85 + wetBase * 0.35) * riverWetGate;
        vec3 diatomPatina = mix(vec3(0.22, 0.32, 0.14), vec3(0.36, 0.42, 0.18), albedo.g);
        rockAlbedo = mix(rockAlbedo, diatomPatina, diatomMask * 0.68);

        // High gloss wet specular reflection on wet areas
        roughness = mix(roughness, 0.08, wetBase * 0.92);
        roughness = mix(roughness, 0.22, splashHalo * 0.70);
    }

    // Ground & sand contact darkening at the base of every rock (lifted in arid/alpine modes for sand/snow bounce)
    float highBounceMode = max(u_rockAridMode, u_rockAlpineMode);
    // Grounded shells sit partly below grade. Feather the visible lower
    // flank into hillside moss/soil so boulders weld into slopes instead of reading pasted on.
    float contactHeight = fragLocalY + (stone.wear - 0.5) * 0.16;
    float skirtContact = 1.0 - smoothstep(-0.04, 0.58, contactHeight);
    vec3 hillsideBlendCol = mix(vec3(0.20, 0.25, 0.16), vec3(0.46, 0.37, 0.26), u_rockAridMode);
    if (isRiverStone <= 0.5 && u_rockAlpineMode < 0.5 && u_rockVolcanicMode < 0.5) {
        rockAlbedo = mix(rockAlbedo, hillsideBlendCol, skirtContact * 0.44);
    }
    rockAlbedo *= mix(1.0, mix(0.56, 0.86, highBounceMode), skirtContact * (isRiverStone > 0.5 ? 0.45 : 0.62));
    float contactAO = mix(mix(0.54, 0.80, highBounceMode), 1.0, smoothstep(-0.10, 0.44, contactHeight));

    roughness = mix(roughness, 0.88, max(topMossMask, skirtMask) * 0.82);
    if (isRiverStone <= 0.5) {
        roughness = clamp(roughness, 0.25, 0.95);
    }

    roughness = min(0.98, sqrt(roughness * roughness + variance * 0.24 + geomNormVar));

    // Soft micro-wrap diffuse (0.15) brings out chiseled granite facets on the shaded side
    vec3 rawModelL = lightDir + vec3(0.32, -0.18, -0.26) * max(worldLightDir.y - 0.50, 0.0);
    vec3 modelLightDir = rawModelL * inversesqrt(max(dot(rawModelL, rawModelL), 1e-8));
    float diff = calcDiffuse(normal, modelLightDir, 0.15);

    float shadow = MapShadowVisibility(fragPosition, normal, lightDir);
    shadow = mix(0.42, 1.0, shadow);
    if (shadow > 0.001) {
        shadow *= Environment_CloudVisibility(u_cloudNoise, worldPosition);
    }

    float spec = 0.0;
    if (diff > 0.0 && shadow > 0.001) {
        float shininess    = mix(48.0, 6.0, roughness);
        float specStrength = mix(0.04, 0.18, 1.0 - roughness);
        if (isRiverStone > 0.5) {
            specStrength = mix(specStrength, 0.48, wetBase * 0.85 + splashHalo * 0.45);
        }
        spec = calcSpecular(normal, modelLightDir, viewDir, shininess) * specStrength;
    }

    vec3 rockHemiBounce = mix(vec3(0.55, 0.45, 0.40), vec3(0.84, 0.90, 1.02), u_rockAlpineMode);
    vec3 ambient = Environment_HemisphereIrradianceTinted(worldNormal, actualAmbient, rockHemiBounce);
    if (u_iblEnabled > 0.5) {
        vec3 shIrr = WuxiaPBR_EvalSH9(worldNormal, u_iblSH);
        ambient = mix(ambient, max(ambient * 0.65, shIrr), 0.42);
    }
    // Warm meadow turf bounce (or desert sand / volcanic magma / high-albedo alpine snow bounce) into lower rock facets
    vec3 bounceTint = mix(vec3(0.20, 0.32, 0.12), vec3(0.62, 0.46, 0.28), u_rockAridMode);
    bounceTint = mix(bounceTint, vec3(1.25, 0.42, 0.12), u_rockVolcanicMode);
    bounceTint = mix(bounceTint, vec3(0.76, 0.85, 0.98), u_rockAlpineMode);
    float bounceStrength = mix(0.45, 0.78, max(max(u_rockAridMode, u_rockVolcanicMode), u_rockAlpineMode));
    vec3 turfBounce = bounceTint * max(actualAmbient, vec3(0.24)) * max(-worldNormal.y * 0.5 + 0.5, 0.0) * bounceStrength;
    ambient = (ambient + turfBounce) * contactAO;
    if (isRiverStone > 0.5) {
        vec3 streamBounce = actualAmbient * vec3(0.85, 1.12, 1.20) + vec3(0.04, 0.10, 0.12);
        ambient = mix(ambient, streamBounce, 0.42 * wetBase);
    }
    float groundAO = clamp(worldPosition.y * 0.35 + mix(0.75, 0.90, highBounceMode), mix(0.40, 0.78, highBounceMode), 1.0);
    float skirtAO = clamp(mix(0.54, 0.82, highBounceMode) + mix(0.46, 0.18, highBounceMode) * smoothstep(-0.50, 0.12, fragLocalY), 0.54, 1.0);
    float creviceAO = clamp(reliefFacing * 1.30 - 0.22, mix(0.42, 0.74, highBounceMode), 1.0);
    float mossSSS = pow(max(dot(viewDir, -modelLightDir), 0.0), 3.0) * topMossMask * shadow * 0.22 * (1.0 - max(u_rockAridMode, u_rockVolcanicMode));
    if (u_gfxDebugView == 17) rockAlbedo = vec3(0.5);
    vec3 lit = rockAlbedo * (ambient * groundAO * skirtAO * creviceAO + diff * actualLight * shadow)
             + crownMossAlbedo * actualLight * mossSSS
             + spec * actualLight * shadow;
    if (u_rockVolcanicMode > 0.5) {
        // Cool slate-sky Fresnel edge rim so hexagonal basalt & obsidian edges stay crisp even in shadow
        float rimNdotV = max(dot(normal, viewDir), 0.0);
        float slateRim = pow(1.0 - rimNdotV, 3.2) * (0.35 + 0.65 * max(worldNormal.y, 0.0));
        lit += actualAmbient * vec3(0.75, 0.88, 1.15) * (slateRim * 0.42 * u_rockVolcanicMode);
    }
    if (u_rockAlpineMode > 0.5) {
        // Crisp glacial cyan-white ice Fresnel rim on frost-covered crags
        float rimNdotV = max(dot(normal, viewDir), 0.0);
        float iceRim = pow(1.0 - rimNdotV, 3.0) * (0.40 + 0.60 * max(worldNormal.y, 0.0));
        lit += actualAmbient * vec3(0.68, 0.88, 1.12) * (iceRim * 0.36 * u_rockAlpineMode);
    }
    if (u_rockMetallicMode > 0.5) {
        // Crisp champagne-gold & silver metallic Fresnel edge rim
        float rimNdotV = max(dot(normal, viewDir), 0.0);
        float metalRim = pow(1.0 - rimNdotV, 3.0) * (0.35 + 0.65 * max(worldNormal.y, 0.0));
        lit += (actualAmbient * vec3(0.82, 0.86, 0.96) + actualLight * vec3(0.32, 0.26, 0.12)) * (metalRim * 0.34 * u_rockMetallicMode);
    }

    if (u_clusteredEnabled > 0.5) {
        WuxiaMaterial rockMat = WuxiaPBR_DefaultMaterial(rockAlbedo, worldNormal);
        rockMat.roughness = roughness;
        rockMat.metallic = (u_rockMetallicMode > 0.5) ? 0.55 : 0.0;
        rockMat.clearcoat = (isRiverStone > 0.5) ? (wetBase * 0.70) : 0.0;
        vec3 worldViewDir = worldRot * viewDir;
        lit += ClusteredLights_AccumulatePBR(worldPosition, camDist, gl_FragCoord.xy, rockMat, worldViewDir, vec3(0.5, 0.04, 0.2));
    } else {
        lit += VFXLights_Accumulate(fragPosition, normal, albedo.rgb);
    }

    // Atmospheric aerial haze for distant mountain crags
    float hazeStart = mix(38.0, 42.0, max(u_rockAridMode, u_rockAlpineMode));
    float hazeEnd = mix(115.0, 260.0, max(u_rockAridMode, u_rockAlpineMode));
    float haze = smoothstep(hazeStart, hazeEnd, camDist) * mix(0.30, 0.36, max(u_rockAridMode, u_rockAlpineMode));
    vec3 hazeColor = mix(actualAmbient * 1.35, actualAmbient * vec3(0.88, 0.84, 0.78) + actualLight * vec3(0.28, 0.22, 0.16), u_rockAridMode);
    hazeColor = mix(hazeColor, actualAmbient * vec3(0.94, 1.02, 1.18) + actualLight * vec3(0.24, 0.25, 0.27), u_rockAlpineMode);
    if (u_gfxDebugView != 17) {
        lit = mix(lit, hazeColor, haze);
    }

    if (u_gfxDebugView != 0 && u_gfxDebugView != 17 && u_gfxDebugView != 16) {
        if (u_gfxDebugView == 1) lit = vec3(1.0);
        else if (u_gfxDebugView == 2) lit = rockAlbedo;
        else if (u_gfxDebugView == 3) lit = worldNormal * 0.5 + 0.5;
        else if (u_gfxDebugView == 4) lit = rockAlbedo * (diff * actualLight * shadow);
        else if (u_gfxDebugView == 5) lit = rockAlbedo * (ambient * groundAO * skirtAO * creviceAO);
        else if (u_gfxDebugView == 6) lit = spec * actualLight * shadow;
        else if (u_gfxDebugView == 7) lit = vec3(shadow);
        else if (u_gfxDebugView == 9) lit = vec3(contactAO * skirtAO * creviceAO);
    }

    // Tint alpha identifies wet cobbles. The rock pass is opaque.
    finalColor = vec4(lit, 1.0);
}
