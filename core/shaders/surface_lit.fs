#version 330

// Đợt G2 — stylized-realism surface lighting (Thiên Nhai Minh Nguyệt Đao look).
// Beauty comes from idealized material response + atmosphere, NOT physically
// correct PBR: soft half-Lambert diffuse, a Blinn "moonlight" sheen, and a cool
// Fresnel rim that traces the silhouette — the signature wuxia-night edge light.
// Writes into the HDR float scene buffer, so spec/rim can exceed 1.0 and bloom
// naturally blooms them (the G1 HDR foundation compounds here).

in vec2 fragTexCoord;
in vec4 fragColor;
in vec3 fragNormal;
in vec3 fragWorldPos;
in vec3 fragViewNormal; // view space — matcap lookup UV (P3c)
in mat3 fragTBN;        // world-space tangent basis — normal map + aniso (P5a/P5b)

uniform sampler2D texture0; // albedo (raylib binds MATERIAL_MAP_DIFFUSE here)
uniform vec4 colDiffuse;    // per-draw tint (DrawModelEx tint / team color)

// Real Shading — quality tier (0 UNLIT / 1 LOW / 2 MED / 3 HIGH). Gates every
// technique below via cheap runtime branches so ONE shader covers all tiers.
uniform int u_qualityTier;

// Lighting from environment_system (set per frame by SurfaceMaterial_UpdateFrame)
uniform vec3  u_sunToLight;   // normalized dir from surface TOWARD the sun
uniform vec3  u_sunColor;
uniform vec3  u_skyColor;     // hemispheric ambient — upper sky tint
uniform vec3  u_groundColor;  // hemispheric ambient — lower bounce tint
uniform vec3  u_viewPos;

// Stylized material controls
uniform vec3  u_rimColor;     // cool moonlight edge
uniform float u_rimPower;     // higher = thinner/sharper rim
uniform float u_rimStrength;
uniform float u_specStrength;
uniform float u_shininess;
uniform vec3  u_emissiveColor; // glowing runes/eyes/weapon energy (default 0)

// Đợt E / E2 — VFX point lights + AAA Phase 3 Stylized-Realism Wuxia PBR & Clustered Forward+.
#include "core/shaders/common/vfx_lights.glsl"
#include "core/shaders/common/pbr_wuxia.glsl"
#ifndef SURFACE_LIT_LEAN
#include "core/shaders/common/clustered_lights.glsl"
#endif

// AAA Phase 3 — Wuxia PBR, Dynamic Sky IBL & Ambient-Only GTAO uniforms
uniform float       u_pbrRoughness;
uniform float       u_pbrMetallic;
uniform float       u_pbrClearcoat;
uniform float       u_pbrSheen;
uniform float       u_pbrWrap;
uniform float       u_pbrWetness;
uniform sampler2D   u_mrTex;
uniform float       u_hasMrTex;
uniform float       u_iblEnabled;
uniform vec4        u_iblSH[9];
uniform sampler2D   u_brdfLut;
uniform samplerCube u_iblSpecCube;
uniform sampler2D   u_gtaoTex;
uniform float       u_gtaoAmbientOnly;
uniform vec2        u_gtaoScreenInv;
uniform sampler2D   u_contactShadowTex;
uniform float       u_contactShadowEnabled;
uniform vec2        u_contactShadowScreenInv;
uniform sampler2D   u_ssrTex;
uniform float       u_ssrEnabled;
uniform sampler2D   u_ssgiTex;
uniform float       u_ssgiEnabled;

#ifndef SURFACE_LIT_LEAN
// Matcap / lit-sphere material (P3c) — jade/metal/energy props. Per-material,
// set via SurfaceMaterial_SetMatcapActive/ClearMatcap right around a draw
// call (default u_hasMatcap = 0, zero cost when unused).
uniform sampler2D matcapTex;
uniform float     u_hasMatcap;
uniform float     u_matcapAmount;
#endif

// HIGH-tier upgrades (P5) — each independently flag-gated, default off/0 so
// they're free when a material doesn't opt in.
uniform sampler2D normalMap;
uniform float     u_hasNormalMap;   // P5a
uniform float     u_aniso;          // P5b — >0.5 = anisotropic sheen (hair/silk)
uniform float     u_anisoShininess;
uniform float     u_sssStrength;    // P5c — fake jade/skin back-scatter, 0 = off
uniform float     u_sssPower;
uniform vec3      u_sssColor;       // Messiah SSS tint (warm flesh or jade green)
uniform float     u_sssDistortion;  // Normal refraction weight (default ~0.35)
uniform float     u_alphaCutoff;    // >0 enables alpha-cutout discard (hair cards / eyelashes)

#ifndef SURFACE_LIT_LEAN
// Distance & Physical Height Fog (Ghost of Tsushima style)
uniform vec3  u_fogColor;
uniform float u_fogStart;
uniform float u_fogEnd;
uniform float u_fogEnabled;
uniform float u_fogHeightFalloff;   // k_e along Y axis
uniform float u_fogBaseAltitude;    // reference Y ground
uniform float u_fogSigmoidEnabled;  // >0.5 enables sigmoid inversion/cloud blanket layer
uniform vec3  u_fogSigmoidParams;   // x: layerAltitude, y: layerThickness (k_s), z: layerDensity
uniform vec3  u_rayleighLMS;        // Rayleigh LMS scattering coefficients
uniform float u_mieAnisotropy;      // g (forward scattering)
uniform float u_multipleScattAmp;   // Multiple scattering boost (~2.16)
#endif

// Real shadow map — directional PCF shadow at every lit quality tier from
// EnvShadow. Multiplies diffuse/spec only (not ambient), so shadowed areas
// stay lit by the hemispheric ambient rather than going pitch black.
uniform sampler2D shadowMap;
uniform mat4      u_lightVP;
uniform float     u_shadowEnabled;
uniform float     u_shadowTexel; // 1.0/resolution, pushed from C (map is 2048
                                 // desktop / 512 Mali) — do NOT use textureSize()
                                 // (returns 0 under rlvk -> texel INF -> NaN PCF).
uniform sampler2D staticShadowMap;
uniform mat4      u_staticLightVP;
uniform float     u_staticShadowEnabled;
uniform float     u_staticShadowTexel;
#ifndef SURFACE_LIT_LEAN
uniform int       u_gfxDebugView;
#endif

out vec4 finalColor;

// 3x3 PCF; returns 1.0 = fully lit, 0.0 = fully shadowed.
// mat*vec — TEST-PROVEN by rlvk scenario `shadow_proj` (M*v matches CPU to
// 0.002, v*M off by 0.324). Keep in lockstep with ground_shadow.fs. See
// REAL_SHADING_P6_NOTES.md; do NOT flip from in-game guessing.
float ShadowFactor(vec3 worldPos, float ndl) {
    vec4 posLS = u_lightVP * vec4(worldPos, 1.0);
    vec3 proj = posLS.xyz / posLS.w;
    proj = proj * 0.5 + 0.5;
    if (proj.z > 1.0 || proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0) return 1.0;

    vec3 row0 = vec3(u_lightVP[0][0], u_lightVP[1][0], u_lightVP[2][0]);
    vec3 row2 = vec3(u_lightVP[0][2], u_lightVP[1][2], u_lightVP[2][2]);
    float worldTexel = u_shadowTexel * 2.0 * inversesqrt(max(dot(row0, row0), 1e-12));
    float depthPerM = 0.5 * sqrt(max(dot(row2, row2), 1e-12));
    float slope = 1.0 - clamp(ndl, 0.0, 1.0);
    float bias = clamp(worldTexel * mix(0.55, 1.55, slope) * depthPerM, 0.00018, 0.0028);
    float z = proj.z - bias;

    // Fast 5-tap early-out before multi-group bilinear PCF: skips 11/16 fetches on ~90%
    // interior sunlit/shadowed character & prop pixels, and tightens offset for crisp edges.
    float dynamicShadow;
    float p00 = step(z, texture(shadowMap, proj.xy).r);
    float pMM = step(z, texture(shadowMap, proj.xy + vec2(-u_shadowTexel, -u_shadowTexel)).r);
    float pPM = step(z, texture(shadowMap, proj.xy + vec2( u_shadowTexel, -u_shadowTexel)).r);
    float pMP = step(z, texture(shadowMap, proj.xy + vec2(-u_shadowTexel,  u_shadowTexel)).r);
    float pPP = step(z, texture(shadowMap, proj.xy + vec2( u_shadowTexel,  u_shadowTexel)).r);
    float probe = p00 + pMM + pPM + pMP + pPP;
    if (probe <= 0.001) {
        dynamicShadow = 0.0;
    } else if (probe >= 4.999) {
        dynamicShadow = 1.0;
    } else if (u_qualityTier >= 4) {
        // AAA Phase 4 — PCSS Contact-Hardening Shadow Filter (GFX_ULTRA)
        float phi = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) * 6.2831853;
        const float cosGA = -0.73736888;
        const float sinGA =  0.67549029;
        vec2 bDir = vec2(cos(phi), sin(phi));
        float searchR = u_shadowTexel * 4.5;
        float bSum = 0.0, bCnt = 0.0;
        for (int i = 0; i < 8; ++i) {
            float r = sqrt((float(i) + 0.5) * 0.125);
            vec2 off = bDir * (r * searchR);
            float d = texture(shadowMap, clamp(proj.xy + off, vec2(0.001), vec2(0.999))).r;
            if (d < z) { bSum += d; bCnt += 1.0; }
            bDir = vec2(bDir.x * cosGA - bDir.y * sinGA, bDir.x * sinGA + bDir.y * cosGA);
        }
        if (bCnt < 0.5) {
            dynamicShadow = 1.0;
        } else {
            float avgB = bSum / bCnt;
            float penumbra = clamp((z - avgB) * 40.0, 0.0, 1.0);
            float filtR = mix(u_shadowTexel * 0.85, u_shadowTexel * 4.4, penumbra);
            float phiF = phi + 1.17;
            vec2 fDir = vec2(cos(phiF), sin(phiF));
            float vis = 0.0;
            for (int i = 0; i < 12; ++i) {
                float r = sqrt((float(i) + 0.5) * (1.0 / 12.0));
                vec2 off = fDir * (r * filtR);
                vis += step(z, texture(shadowMap, clamp(proj.xy + off, vec2(0.001), vec2(0.999))).r);
                fDir = vec2(fDir.x * cosGA - fDir.y * sinGA, fDir.x * sinGA + fDir.y * cosGA);
            }
            dynamicShadow = vis * (1.0 / 12.0);
        }
    } else {
        float res = 1.0 / u_shadowTexel;
        float shadow = 0.0;
        int shadowGroups = u_qualityTier >= 3 ? 2 : 1;
        for (int x = 0; x < 2; x++) {
            if (x >= shadowGroups) break;
            for (int y = 0; y < 2; y++) {
                if (y >= shadowGroups) break;
                vec2 o = shadowGroups > 1
                    ? (vec2(float(x), float(y)) * 1.1 - 0.55) * u_shadowTexel
                    : vec2(0.0);
                vec2 t = (proj.xy + o) * res - 0.5;
                vec2 f = fract(t);
                vec2 base = (floor(t) + 0.5) * u_shadowTexel;
                float s00 = step(z, texture(shadowMap, base).r);
                float s10 = step(z, texture(shadowMap, base + vec2(u_shadowTexel, 0.0)).r);
                float s01 = step(z, texture(shadowMap, base + vec2(0.0, u_shadowTexel)).r);
                float s11 = step(z, texture(shadowMap, base + vec2(u_shadowTexel, u_shadowTexel)).r);
                shadow += mix(mix(s00, s10, f.x), mix(s01, s11, f.x), f.y);
            }
        }
        dynamicShadow = shadow / float(shadowGroups * shadowGroups);
    }
    float staticShadow = 1.0;
    // Dynamic shadow cascade already captures all nearby static casters; skip redundant
    // 4-tap staticShadowMap fetch inside interior dynamic coverage (matches MAP_SHADOW_NEAR_PRIORITY).
    float dynBorder = min(min(proj.x, 1.0 - proj.x), min(proj.y, 1.0 - proj.y));
    if (u_staticShadowEnabled > 0.5 && dynamicShadow > 0.001 && dynBorder < 0.14) {
        vec4 staticPosLS = u_staticLightVP * vec4(worldPos, 1.0);
        vec3 staticProj = staticPosLS.xyz / max(staticPosLS.w, 0.00001);
        staticProj = staticProj * 0.5 + 0.5;
        if (staticProj.z > 0.0 && staticProj.z < 1.0 &&
            staticProj.x > 0.0 && staticProj.x < 1.0 &&
            staticProj.y > 0.0 && staticProj.y < 1.0) {
            vec3 sRow0 = vec3(u_staticLightVP[0][0], u_staticLightVP[1][0], u_staticLightVP[2][0]);
            vec3 sRow2 = vec3(u_staticLightVP[0][2], u_staticLightVP[1][2], u_staticLightVP[2][2]);
            float sWorldTexel = u_staticShadowTexel * 2.0 * inversesqrt(max(dot(sRow0, sRow0), 1e-12));
            float sDepthPerM = 0.5 * sqrt(max(dot(sRow2, sRow2), 1e-12));
            float staticBias = clamp(sWorldTexel * mix(0.60, 1.50, slope) * sDepthPerM, 0.00025, 0.0032);
            float staticZ = staticProj.z - staticBias;
            float sRes = 1.0 / u_staticShadowTexel;
            vec2 st = staticProj.xy * sRes - 0.5;
            vec2 sf = fract(st);
            vec2 sBase = (floor(st) + 0.5) * u_staticShadowTexel;
            float ss00 = step(staticZ, texture(staticShadowMap, sBase).r);
            float ss10 = step(staticZ, texture(staticShadowMap, sBase + vec2(u_staticShadowTexel, 0.0)).r);
            float ss01 = step(staticZ, texture(staticShadowMap, sBase + vec2(0.0, u_staticShadowTexel)).r);
            float ss11 = step(staticZ, texture(staticShadowMap, sBase + vec2(u_staticShadowTexel, u_staticShadowTexel)).r);
            staticShadow = mix(mix(ss00, ss10, sf.x), mix(ss01, ss11, sf.x), sf.y);
        }
    }
    return min(dynamicShadow, staticShadow);
}

void main() {
    vec4 tex = texture(texture0, fragTexCoord);
    vec3 albedo = tex.rgb * colDiffuse.rgb * fragColor.rgb;
    float alpha = tex.a * colDiffuse.a;
    if (u_alphaCutoff > 0.0 && alpha < u_alphaCutoff) discard;

#ifndef SURFACE_LIT_LEAN
    if (u_qualityTier == 0) { finalColor = vec4(albedo, alpha); return; } // UNLIT: cheap passthrough
#endif

    vec3 N = normalize(fragNormal);
    if (!gl_FrontFacing) N = -N; // Double-sided alpha hair-cards & cloth backfaces
    if (u_qualityTier >= 3 && u_hasNormalMap > 0.5) {
        vec3 nTex = texture(normalMap, fragTexCoord).rgb * 2.0 - 1.0;
        N = normalize(fragTBN * nTex);
    }
    // Geometric normal-derivative AA (Kaplanyan/Toksvig): attenuates 1px rim and
    // specular sparkle on high-curvature clothing hems, sleeves, folds, and trims.
    vec3 dNdx = dFdx(N);
    vec3 dNdy = dFdy(N);
    float normalVar = clamp(max(dot(dNdx, dNdx), dot(dNdy, dNdy)), 0.0, 1.0);
    vec3 L = normalize(u_sunToLight);
    vec3 V = normalize(u_viewPos - fragWorldPos);
#ifndef SURFACE_LIT_LEAN
    vec3 H = normalize(L + V);
#endif
    float ndl = dot(N, L);

    // Low keeps real occlusion with one bilinear PCF group; High uses four.
    float shadow = 1.0;
    if (u_qualityTier >= 1 && u_shadowEnabled > 0.5) {
        shadow = ShadowFactor(fragWorldPos, ndl);
    }
    if (u_contactShadowEnabled > 0.5 && u_contactShadowScreenInv.x > 0.0) {
        vec2 csUv = clamp(gl_FragCoord.xy * u_contactShadowScreenInv, vec2(0.001), vec2(0.999));
        shadow *= texture(u_contactShadowTex, csUv).r;
    }

#ifndef SURFACE_LIT_LEAN
    if (u_gfxDebugView == 17) albedo = vec3(0.5);
#endif

    vec3 color;

    // --- AAA Phase 3: Unified Stylized-Realism Wuxia PBR + Dynamic Sky IBL + Clustered Forward+ ---
#ifdef SURFACE_LIT_LEAN
    {
#else
    if (u_qualityTier >= 2 && u_iblEnabled > 0.5) {
#endif
        WuxiaMaterial mat = WuxiaPBR_DefaultMaterial(albedo, N);
        float rough = clamp(u_pbrRoughness, 0.04, 1.0);
        float metal = clamp(u_pbrMetallic, 0.0, 1.0);
        if (u_hasMrTex > 0.5) {
            vec4 mr = texture(u_mrTex, fragTexCoord);
            rough = clamp(mr.g * rough, 0.04, 1.0);
            metal = clamp(mr.b * max(metal, 1.0), 0.0, 1.0);
        }
        // Reuse normalVar computed above instead of recomputing dFdx(N)/dFdy(N) inside WuxiaPBR_GeometricRoughness.
        mat.roughness     = clamp(sqrt(rough * rough + min(normalVar, 0.5) * 0.28), 0.04, 1.0);
        mat.metallic      = metal;
        mat.clearcoat     = clamp(u_pbrClearcoat, 0.0, 1.0);
        mat.sheen         = clamp(u_pbrSheen, 0.0, 1.0);
        mat.sheenColor    = mix(vec3(0.92, 0.90, 0.86), albedo, 0.45);
        mat.aniso         = (u_qualityTier >= 3 && u_aniso > 0.5) ? 0.65 : 0.0;
        mat.tangent       = normalize(fragTBN[0]);
        mat.sssStrength   = clamp(u_sssStrength, 0.0, 1.0);
        mat.sssColor      = (length(u_sssColor) > 0.01) ? u_sssColor : vec3(1.0, 0.40, 0.20);
        mat.sssDistortion = (u_sssDistortion > 0.001) ? u_sssDistortion : 0.35;
        mat.stylizedWrap  = clamp(u_pbrWrap, 0.0, 0.65);
        mat.rimStrength   = u_rimStrength * 0.65;
        mat.rimPower      = max(u_rimPower * (1.0 - normalVar * 0.25), 1.0);
        mat.rimColor      = u_rimColor;
        mat.emissive      = u_emissiveColor;
        mat.wetness       = clamp(u_pbrWetness, 0.0, 1.0);
        WuxiaPBR_ApplyWetness(mat, 0.72);

        float NdotV = max(dot(N, V), 1e-4);
        vec3 brdfDFG = texture(u_brdfLut, vec2(NdotV, mat.roughness)).rgb;

        // Ambient-only GTAO + Jiménez Bent Normals (applied strictly to indirect IBL, never direct sun)
        float gtaoVis = 1.0;
        vec3 bentN = N;
        if (u_gtaoAmbientOnly > 0.5 && u_gtaoScreenInv.x > 0.0) {
            vec2 gtaoUv = clamp(gl_FragCoord.xy * u_gtaoScreenInv, vec2(0.001), vec2(0.999));
            vec3 gtaoSample = texture(u_gtaoTex, gtaoUv).rgb;
            gtaoVis = clamp(gtaoSample.r, 0.0, 1.0);
            if (dot(gtaoSample.gb, gtaoSample.gb) > 1e-4) {
                bentN = normalize(mix(N, WuxiaPBR_OctDecode(gtaoSample.gb), 0.65));
            }
        }

        // Dynamic Sky IBL: L2 SH9 diffuse irradiance + prefiltered GGX specular cubemap.
        // Keep indirect fill restrained (~0.76x SH / 0.54x envFloor) while scaling direct sun
        // radiance to compensate WUXIA_INV_PI inside WuxiaPBR_EvalDirect, so characters retain
        // crisp sculptural sun-to-shadow form instead of looking flat and chalky in daylight.
        vec3 diffIrr = WuxiaPBR_EvalSH9(bentN, u_iblSH) * 0.76;
        float hemi = N.y * 0.5 + 0.5;
        vec3 envFloor = mix(u_groundColor, u_skyColor, hemi);
        diffIrr = max(diffIrr, envFloor * 0.54);

        vec3 R = reflect(-V, N);
        vec3 specEnv = textureLod(u_iblSpecCube, R, mat.roughness * 4.0).rgb * 0.85;

        // 1. Direct sun radiance (multi-scatter GGX + Charlie sheen + clearcoat + SSS)
        vec3 directSun = WuxiaPBR_EvalDirect(mat, V, L, u_sunColor * (2.35 * shadow), brdfDFG);

        // 2. Indirect IBL + Ambient-Only GTAO + Hi-Z SSR + Half-Res SSGI + Wuxia Hero Rim + Emissive
        vec3 ssrCol = vec3(0.0);
        float ssrConf = 0.0;
        vec3 ssgiCol = vec3(0.0);
        if (u_gtaoScreenInv.x > 0.0) {
            vec2 screenUv = clamp(gl_FragCoord.xy * u_gtaoScreenInv, vec2(0.002), vec2(0.998));
            if (u_ssrEnabled > 0.5 && mat.roughness < 0.65) {
                vec4 ssrSample = texture(u_ssrTex, screenUv);
                ssrCol = ssrSample.rgb;
                ssrConf = ssrSample.a * (1.0 - smoothstep(0.32, 0.62, mat.roughness));
            }
            if (u_ssgiEnabled > 0.5) {
                ssgiCol = texture(u_ssgiTex, screenUv).rgb;
            }
        }
        vec3 indirect = WuxiaPBR_EvalIBL(mat, V, L, u_sunColor, diffIrr, specEnv, brdfDFG,
                                         gtaoVis, ssrCol, ssrConf, ssgiCol);

        // 3. Clustered Forward+ (up to 256 point/spot/capsule lights), fallback to VFXLights
#ifdef SURFACE_LIT_LEAN
        vec3 localLit = (u_vfxLightCount > 0 || u_vfxLightDebug > 0.5)
                            ? VFXLights_Accumulate(fragWorldPos, N, albedo)
                            : vec3(0.0);
        color = indirect + directSun + localLit;
    }
#else
        float linearViewZ = length(u_viewPos - fragWorldPos);
        vec3 localLit = (u_clusteredEnabled > 0.5)
                            ? ClusteredLights_AccumulatePBR(fragWorldPos, linearViewZ, gl_FragCoord.xy, mat, V, brdfDFG)
                            : ((u_vfxLightCount > 0 || u_vfxLightDebug > 0.5)
                                ? VFXLights_Accumulate(fragWorldPos, N, albedo)
                                : vec3(0.0));

        color = indirect + directSun + localLit;

        if (u_hasMatcap > 0.5) {
            vec2 muv = normalize(fragViewNormal).xy * 0.5 + 0.5;
            vec3 matcap = texture(matcapTex, muv).rgb;
            color = mix(color, color * matcap * 2.0, u_matcapAmount);
        }
    } else {
        // --- LOW / Legacy fallback path ---
        float wrap = ndl * 0.5 + 0.5;
        wrap *= wrap;
        vec3 diffuse = albedo * u_sunColor * wrap * shadow;

        float hemi = N.y * 0.5 + 0.5;
        vec3 upwardBounce = mix(u_groundColor, max(u_skyColor * 0.65, vec3(0.09, 0.22, 0.26)), 0.45);
        vec3 ambient = albedo * (mix(upwardBounce, u_skyColor, hemi) + upwardBounce * ((1.0 - hemi) * 0.42));

        float rimEdgeAA = 1.0 - normalVar * 0.45;
        float fres = pow(1.0 - max(dot(N, V), 0.0), max(u_rimPower * (1.0 - normalVar * 0.25), 1.0));
        float moonFacing = smoothstep(-0.2, 0.6, dot(N, -L));
        vec3 skyRim = u_rimColor * (fres * u_rimStrength * 0.45 * rimEdgeAA);
        vec3 sunRim = u_sunColor * (fres * u_rimStrength * 0.70 * moonFacing * rimEdgeAA);
        vec3 rim = skyRim + sunRim;

        vec3 emissive = u_emissiveColor;
        vec3 vfxLit = (u_vfxLightCount > 0 || u_vfxLightDebug > 0.5)
                          ? VFXLights_Accumulate(fragWorldPos, N, albedo)
                          : vec3(0.0);
        color = ambient + diffuse + vfxLit + rim + emissive;

        float specAA = 1.0 / (1.0 + normalVar * 2.5);
        if (u_qualityTier >= 2) {
            float effShininess = u_shininess / (1.0 + u_shininess * normalVar * 0.55);
            float spec = pow(max(dot(N, H), 0.0), effShininess) * u_specStrength * specAA;
            spec *= smoothstep(0.0, 0.15, ndl);
            color += u_sunColor * spec * shadow;

            if (u_hasMatcap > 0.5) {
                vec2 muv = normalize(fragViewNormal).xy * 0.5 + 0.5;
                vec3 matcap = texture(matcapTex, muv).rgb;
                color = mix(color, color * matcap * 2.0, u_matcapAmount);
            }
        }
        if (u_qualityTier >= 3 && u_aniso > 0.5) {
            vec3  T = normalize(fragTBN[0]);
            float ToH = dot(T, H);
            float aniso = sqrt(max(0.0, 1.0 - ToH * ToH));
            float effAnisoShininess = u_anisoShininess / (1.0 + u_anisoShininess * normalVar * 0.55);
            color += u_sunColor * pow(aniso, effAnisoShininess) * u_specStrength * specAA * shadow;
        }
        if (u_sssStrength > 0.0) {
            float distWeight = (u_sssDistortion > 0.001) ? u_sssDistortion : 0.35;
            vec3 sssTint = (length(u_sssColor) > 0.01) ? u_sssColor : vec3(1.0, 0.40, 0.20);
            vec3 sssAlbedo = mix(albedo, sssTint, 0.35);
            float edgeFactor = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 2.2);
            vec3 Lscatter = normalize(-L - N * distWeight);
            float sunForward = pow(clamp(dot(V, Lscatter), 0.0, 1.0), u_sssPower) * (0.10 + 0.90 * edgeFactor);
            float sunBackLight = clamp(dot(-N, -L), 0.0, 1.0);
            float sunRimSss = edgeFactor * sunBackLight;
            float sunTotal = (sunForward * 0.4 + sunRimSss * 0.9) * u_sssStrength;
            color += sssAlbedo * sssTint * u_sunColor * sunTotal;
            for (int i = 0; i < min(u_vfxLightCount, MAX_VFX_LIGHTS); ++i) {
                vec3 toL = u_vfxLightPosRadius[i].xyz - fragWorldPos;
                float vfxDist = length(toL);
                float radius = u_vfxLightPosRadius[i].w;
                if (vfxDist < radius && vfxDist > 0.001) {
                    vec3 vfxL = toL / vfxDist;
                    vec3 vfxScatter = normalize(-vfxL - N * distWeight);
                    float vfxForward = pow(clamp(dot(V, vfxScatter), 0.0, 1.0), u_sssPower) * (0.12 + 0.88 * edgeFactor);
                    float vfxBackLight = clamp(dot(-N, vfxL), 0.0, 1.0);
                    float vfxRimSss = edgeFactor * vfxBackLight;
                    float atten = clamp(1.0 - vfxDist / radius, 0.0, 1.0);
                    atten *= atten;
                    float vfxTotal = (vfxForward * 0.5 + vfxRimSss * 1.3) * atten * u_sssStrength;
                    color += sssAlbedo * sssTint * u_vfxLightColor[i].rgb * (vfxTotal * u_vfxLightGain * 0.45);
                }
            }
        }
    }

    if (u_fogEnabled > 0.5 && u_gfxDebugView != 17) {
        float dist = length(u_viewPos - fragWorldPos);
        float linearDistFactor = clamp((dist - u_fogStart) / max(u_fogEnd - u_fogStart, 0.001), 0.0, 1.0);

        // Analytical exponential height falloff along view ray
        float heightCoeff = 1.0;
        if (u_fogHeightFalloff > 0.0001) {
            float y1 = u_viewPos.y - u_fogBaseAltitude;
            float y2 = fragWorldPos.y - u_fogBaseAltitude;
            float dy = y2 - y1;
            if (abs(dy) > 0.001) {
                heightCoeff = (exp(-u_fogHeightFalloff * y1) - exp(-u_fogHeightFalloff * y2)) / (u_fogHeightFalloff * dy);
            } else {
                heightCoeff = exp(-u_fogHeightFalloff * (0.5 * (y1 + y2)));
            }
            heightCoeff = clamp(heightCoeff, 0.0, 4.0);
        }

        // Sigmoid thermal inversion layer / valley fog blanket
        float sigmoidDensity = 0.0;
        if (u_fogSigmoidEnabled > 0.5) {
            float diff = (fragWorldPos.y - u_fogSigmoidParams.x) / max(u_fogSigmoidParams.y, 0.001);
            // Bell-shaped density profile around the inversion layer
            sigmoidDensity = (1.0 / (1.0 + diff * diff)) * u_fogSigmoidParams.z;
        }

        float totalOpticalDepth = linearDistFactor * (heightCoeff + sigmoidDensity);
        float f = 1.0 - exp(-totalOpticalDepth);
        f = clamp(f, 0.0, 1.0);

        // Rayleigh LMS + Mie forward-scattering phase function (Patry/Schuler SIGGRAPH 2021)
        vec3 fogTone = u_fogColor;
        if (u_rayleighLMS.x > 0.0001) {
            // Forward phase alignment with sun direction (L is from surface toward sun)
            float cosTheta = clamp(dot(-V, L), -1.0, 1.0);
            float g = clamp(u_mieAnisotropy, 0.1, 0.95);
            float g2 = g * g;
            float miePhase = (1.0 - g2) / (4.0 * 3.14159265 * pow(max(1.0 + g2 - 2.0 * g * cosTheta, 0.001), 1.5));

            // LMS to Linear sRGB transformation matrix:
            // [ 4.0628 -3.3102  0.2474 ]
            // [-0.9693  1.8760  0.0416 ]
            // [ 0.0556 -0.2040  1.0573 ]
            vec3 scatterLMS = u_rayleighLMS * totalOpticalDepth;
            vec3 scatterRGB = clamp(mat3(
                 4.0628, -0.9693,  0.0556,
                -3.3102,  1.8760, -0.2040,
                 0.2474,  0.0416,  1.0573
            ) * scatterLMS, 0.0, 2.0);

            vec3 inScatteredSun = u_sunColor * (scatterRGB + miePhase * u_multipleScattAmp * 0.05);
            fogTone = mix(u_fogColor, inScatteredSun, clamp(totalOpticalDepth * 0.5, 0.0, 0.8));
        }

        color = mix(color, fogTone, f);
    }

    if (u_gfxDebugView != 0 && u_gfxDebugView != 17 && u_gfxDebugView != 16) {
        if (u_gfxDebugView == 1) color = vec3(1.0);
        else if (u_gfxDebugView == 2) color = albedo;
        else if (u_gfxDebugView == 3) color = N * 0.5 + 0.5;
        else if (u_gfxDebugView == 7) color = vec3(shadow);
        else if (u_gfxDebugView == 9) color = vec3(1.0);
    }
#endif

    finalColor = vec4(color, alpha);
}
