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

// Đợt E / E2 — VFX point lights. The uniforms and the accumulate function live
// in the shared block so the ground, props and particles all use the same
// falloff and wrap; a per-shader copy drifts the moment one of them is edited.
#include "core/shaders/common/vfx_lights.glsl"

// Matcap / lit-sphere material (P3c) — jade/metal/energy props. Per-material,
// set via SurfaceMaterial_SetMatcapActive/ClearMatcap right around a draw
// call (default u_hasMatcap = 0, zero cost when unused).
uniform sampler2D matcapTex;
uniform float     u_hasMatcap;
uniform float     u_matcapAmount;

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
    if (u_staticShadowEnabled > 0.5 && dynamicShadow > 0.001) {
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

    if (u_qualityTier == 0) { finalColor = vec4(albedo, alpha); return; } // UNLIT: cheap passthrough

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
    vec3 H = normalize(L + V);
    float ndl = dot(N, L);

    // Low keeps real occlusion with one bilinear PCF group; High uses four.
    float shadow = 1.0;
    if (u_qualityTier >= 1 && u_shadowEnabled > 0.5) {
        shadow = ShadowFactor(fragWorldPos, ndl);
    }

    // --- LOW base (all tiers >= 1) ---
    // Half-Lambert (Valve) — wraps light around the terminator for a soft,
    // stylized falloff with no harsh dark/light boundary on skin & cloth.
    float wrap = ndl * 0.5 + 0.5;
    wrap *= wrap;
    vec3 diffuse = albedo * u_sunColor * wrap * shadow;

    // Hemispheric ambient — sky tint above, ground/water bounce below.
    // Upward bounce illuminates downward folds with warm ground or luminous water fill.
    float hemi = N.y * 0.5 + 0.5;
    vec3 upwardBounce = mix(u_groundColor, max(u_skyColor * 0.65, vec3(0.09, 0.22, 0.26)), 0.45);
    vec3 ambient = albedo * (mix(upwardBounce, u_skyColor, hemi) + upwardBounce * ((1.0 - hemi) * 0.42));

    // Dual hero rim — omnipresent sky ambient edge keeps the silhouette readable against dark water/cliffs,
    // plus directional sun kicker that catches golden-hour backlight.
    float rimEdgeAA = 1.0 - normalVar * 0.45;
    float fres = pow(1.0 - max(dot(N, V), 0.0), max(u_rimPower * (1.0 - normalVar * 0.25), 1.0));
    float moonFacing = smoothstep(-0.2, 0.6, dot(N, -L));
    vec3 skyRim = u_rimColor * (fres * u_rimStrength * 0.45 * rimEdgeAA);
    vec3 sunRim = u_sunColor * (fres * u_rimStrength * 0.70 * moonFacing * rimEdgeAA);
    vec3 rim = skyRim + sunRim;

    vec3 emissive = u_emissiveColor; // additive, BEFORE fog so bloom nurses it

    // Accumulated after the sun's half-Lambert and before the rim.
    vec3 vfxLit = VFXLights_Accumulate(fragWorldPos, N, albedo);

    vec3 color = ambient + diffuse + vfxLit + rim + emissive;

    // --- MED adds (tier >= 2): Blinn spec sheen + matcap ---
    float specAA = 1.0 / (1.0 + normalVar * 2.5);
    if (u_qualityTier >= 2) {
        float effShininess = u_shininess / (1.0 + u_shininess * normalVar * 0.55);
        float spec = pow(max(dot(N, H), 0.0), effShininess) * u_specStrength * specAA;
        spec *= smoothstep(0.0, 0.15, ndl);
        color += u_sunColor * spec * shadow;

        // Matcap / lit-sphere — huge "expensive material" payoff for near-zero
        // cost; skipped entirely for materials without one (u_hasMatcap = 0).
        if (u_hasMatcap > 0.5) {
            vec2 muv = normalize(fragViewNormal).xy * 0.5 + 0.5;
            vec3 matcap = texture(matcapTex, muv).rgb;
            color = mix(color, color * matcap * 2.0, u_matcapAmount);
        }
    }

    // --- HIGH adds (tier >= 3): aniso sheen ---
    if (u_qualityTier >= 3) {
        if (u_aniso > 0.5) {
            // Anisotropic sheen — streaks the highlight along the tangent
            // instead of dotting it (long hair / silk robes).
            vec3  T = normalize(fragTBN[0]);
            float ToH = dot(T, H);
            float aniso = sqrt(max(0.0, 1.0 - ToH * ToH));
            float effAnisoShininess = u_anisoShininess / (1.0 + u_anisoShininess * normalVar * 0.55);
            color += u_sunColor * pow(aniso, effAnisoShininess) * u_specStrength * specAA * shadow;
        }
    }

    // --- Subsurface Scattering & Translucency (Messiah / Frostbite Thin-Tissue Model) ---
    // Evaluates whenever SSS is explicitly requested by gameplay or test harness (u_sssStrength > 0.0)
    if (u_sssStrength > 0.0) {
        float distWeight = (u_sssDistortion > 0.001) ? u_sssDistortion : 0.35;
        vec3 sssTint = (length(u_sssColor) > 0.01) ? u_sssColor : vec3(1.0, 0.40, 0.20);
        vec3 sssAlbedo = mix(albedo, sssTint, 0.35);

        // Thinness profile: geometry is thickest where N faces V directly (torso/core)
        // and thinnest at grazing silhouette edges (ears, fingers, limbs, cloth rims)
        float edgeFactor = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 2.2);

        // 1. Sun SSS: subtle back-scatter through thin parts
        vec3 Lscatter = normalize(-L - N * distWeight);
        float sunForward = pow(clamp(dot(V, Lscatter), 0.0, 1.0), u_sssPower) * (0.10 + 0.90 * edgeFactor);
        float sunBackLight = clamp(dot(-N, -L), 0.0, 1.0);
        float sunRim = edgeFactor * sunBackLight;
        float sunTotal = (sunForward * 0.4 + sunRim * 0.9) * u_sssStrength;
        color += sssAlbedo * sssTint * u_sunColor * sunTotal;

        // 2. Translucency from nearby dynamic VFX lights (lanterns, fireballs, chân khí, orbs)
        for (int i = 0; i < min(u_vfxLightCount, MAX_VFX_LIGHTS); ++i) {
            vec3 toL = u_vfxLightPosRadius[i].xyz - fragWorldPos;
            float vfxDist = length(toL);
            float radius = u_vfxLightPosRadius[i].w;
            if (vfxDist < radius && vfxDist > 0.001) {
                vec3 vfxL = toL / vfxDist; // unit vector from fragment to light
                vec3 vfxScatter = normalize(-vfxL - N * distWeight);
                
                // Light penetrates thin edges strongly; thick core absorbs most light
                float vfxForward = pow(clamp(dot(V, vfxScatter), 0.0, 1.0), u_sssPower) * (0.12 + 0.88 * edgeFactor);
                
                // Backlight bleed: light striking the rear face radiates around silhouette edges
                float vfxBackLight = clamp(dot(-N, vfxL), 0.0, 1.0);
                float vfxRim = edgeFactor * vfxBackLight;

                float atten = clamp(1.0 - vfxDist / radius, 0.0, 1.0);
                atten *= atten; // quadratic falloff

                float vfxTotal = (vfxForward * 0.5 + vfxRim * 1.3) * atten * u_sssStrength;
                color += sssAlbedo * sssTint * u_vfxLightColor[i].rgb * (vfxTotal * u_vfxLightGain * 0.45);
            }
        }
    }

    if (u_fogEnabled > 0.5) {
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

    finalColor = vec4(color, alpha);
}
