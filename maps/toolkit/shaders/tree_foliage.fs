#version 330
#ifndef TREE_NO_DYNAMIC_LIGHTS
#include "core/shaders/common/vfx_lights.glsl"
#endif
#include "core/shaders/common/pbr_wuxia.glsl"
#ifndef TREE_NO_DYNAMIC_LIGHTS
#include "core/shaders/common/clustered_lights.glsl"
#endif
#include "core/shaders/common/specular_aa.glsl"
#include "core/shaders/common/noise.glsl"
#include "maps/toolkit/shaders/tree_bark.glsl"
#define MAP_SHADOW_NEAR_PRIORITY 1
#include "maps/toolkit/shaders/map_shadow.glsl"
#include "environment/shaders/cloud_shadow.glsl"
#include "environment/shaders/hemisphere_lighting.glsl"
#include "environment/shaders/aerial_perspective.glsl"

in vec3 fragPosition;
in vec3 fragNormal;
in vec4 fragColor;    // .rgb = vertex albedo * tint, .a = canopy mask (0=bark, 1=foliage)
in vec2 fragTexCoord; // x < 0: bark, otherwise foliage atlas UV
in float v_localY;
in float v_lodVis;
in float v_instPhase;
in vec4 v_treeState;  // x = dryness, y = scorch, z = canopyShell [0..1], w = leafRank [0..1]
in vec4 v_lightSpace;
in vec4 v_staticLightSpace;

uniform sampler2D u_treeFoliageAtlas;
uniform sampler2D u_treeBarkMaterial;
uniform sampler2D u_cloudNoise;
uniform vec3 u_lightDir;
uniform vec3 u_lightColor;
uniform vec3 u_ambientColor;
uniform vec3 u_groundBounceTint;
uniform vec4 u_aerialHaze;
uniform vec3 u_viewPos;
uniform float u_treeSnowAmount;
uniform float u_iblEnabled;
uniform vec4  u_iblSH[9];
#ifndef TREE_NO_DEBUG
uniform int   u_gfxDebugView;
uniform int   u_gfxDebugFlags;
#endif

out vec4 finalColor;

float Tree_Hash31(vec3 p)
{
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

// Vectorized 4-corner-at-a-time 3D value noise (2 vec4 hashes instead of 8 scalar vec3 calls)
vec4 Tree_Hash31x4(vec4 px, vec4 py, vec4 pz)
{
    vec4 x = fract(px * 0.1031);
    vec4 y = fract(py * 0.1031);
    vec4 z = fract(pz * 0.1031);
    vec4 d = x * (y + 33.33) + y * (z + 33.33) + z * (x + 33.33);
    x += d;
    y += d;
    z += d;
    return fract((x + y) * z);
}

float Tree_Noise3D(vec3 p)
{
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec4 ix = i.xxxx + vec4(0.0, 1.0, 0.0, 1.0);
    vec4 iy = i.yyyy + vec4(0.0, 0.0, 1.0, 1.0);
    vec4 h0 = Tree_Hash31x4(ix, iy, i.zzzz);
    vec4 h1 = Tree_Hash31x4(ix, iy, i.zzzz + 1.0);
    vec4 h  = mix(h0, h1, f.z);
    vec2 mx = mix(h.xz, h.yw, f.x);
    return mix(mx.x, mx.y, f.y);
}

// Interleaved Gradient Noise (Jimenez 2014): eliminates periodic 4x4 checkerboard shimmering on LOD cross-fades.
float Tree_IGN(vec2 fragXY)
{
    return fract(52.9829189 * fract(dot(fragXY, vec2(0.06711056, 0.00583715))));
}

void main()
{
    // Compute screen-space derivatives in 100% uniform control flow before any discard/branch.
    vec2 uvDx = dFdx(fragTexCoord);
    vec2 uvDy = dFdy(fragTexCoord);
#if !defined(TREE_PASS_CARD) && !defined(TREE_PASS_FOLIAGE)
    vec3 dPdx = dFdx(fragPosition);
    vec3 dPdy = dFdy(fragPosition);
#endif
#if !defined(TREE_PASS_CARD)
    vec3 nUnitPre = fragNormal * inversesqrt(max(dot(fragNormal, fragNormal), 1e-8));
    float leafNormVar = SpecAA_NormalVariance(nUnitPre, 0.50, 0.38);
#endif

#if defined(TREE_PASS_CARD)
    // Ultra-light LOD3 impostor path: zero noise, zero bark relief, zero shadow PCF, zero clustered lights.
    if (v_lodVis < 0.995) {
        float dither = Tree_IGN(gl_FragCoord.xy);
        if (v_lodVis < 0.0) {
            float vis = -v_lodVis;
            if (vis <= 0.005 || (1.0 - vis) >= dither)
                discard;
        } else if (v_lodVis <= 0.005 || v_lodVis < dither) {
            discard;
        }
    }

    vec3 albedo = fragColor.rgb;
    float canopyShell = v_treeState.z;
    float dryness = v_treeState.x;
    bool isFoliage = (fragTexCoord.x >= 0.0);
    if (isFoliage) {
        vec4 tex = textureGrad(u_treeFoliageAtlas, fragTexCoord, uvDx, uvDy);
        if (tex.a < 0.36)
            discard;
        albedo *= clamp((tex.rgb - 0.5) * 1.20 + 0.5, 0.04, 1.24);
        float hueShift = (v_instPhase - 0.5) * 0.14;
        albedo *= vec3(1.0 + hueShift, 1.0 + hueShift * 0.25, 1.0 - hueShift);
        if (dryness > 0.02) {
            vec3 dryCol = mix(vec3(0.82, 0.58, 0.22), vec3(0.48, 0.35, 0.20), smoothstep(0.32, 0.85, dryness));
            albedo = mix(albedo, dryCol, smoothstep(0.04, 0.72, dryness) * 0.78);
        }
    }
    vec3 N = fragNormal * inversesqrt(max(dot(fragNormal, fragNormal), 1e-8));
    vec3 L = u_lightDir * inversesqrt(max(dot(u_lightDir, u_lightDir), 1e-8));
    vec3 toCam = u_viewPos - fragPosition;
    float distSq = max(dot(toCam, toCam), 1e-6);
    float invDist = inversesqrt(distSq);
    vec3 V = toCam * invDist;
    float ndl = isFoliage ? clamp((dot(N, L) + 0.38) * (1.0 / 1.38), 0.0, 1.0) : max(dot(N, L), 0.0);
    float ao = isFoliage ? mix(0.62, 1.08, smoothstep(0.05, 0.90, canopyShell)) : 0.88;
    float align = max(dot(L, -V), 0.0);
    float rimGlow = align * align;
    rimGlow *= rimGlow;
    vec3 hemi = Environment_HemisphereIrradianceTinted(N, u_ambientColor, u_groundBounceTint);
    vec3 sunTone = mix(vec3(0.90, 0.97, 1.06), vec3(1.12, 1.03, 0.84), ndl);
    vec3 lit = albedo * (hemi + u_lightColor * sunTone * ndl) * ao
             + (isFoliage ? (u_lightColor * albedo * (rimGlow * 0.22 * (1.0 - dryness * 0.5))) : vec3(0.0));
#ifdef TREE_NO_DEBUG
    if (u_aerialHaze.a > 0.001 && distSq > 1156.0) {
#else
    if (u_aerialHaze.a > 0.001 && distSq > 1156.0 && u_gfxDebugView != 17) {
#endif
        lit = Environment_ApplyAerialPerspective(
            lit, distSq * invDist, fragPosition.y, u_aerialHaze.rgb, u_aerialHaze.a * 0.90, 0.0);
    }
    finalColor = vec4(lit, 1.0);
    return;
#else
    // Complementary IGN masks for coincident surfaces; solid bark snaps in VS so TREE_PASS_BARK has zero discard.
#if !defined(TREE_PASS_BARK)
    bool lodRejected = false;
    if (v_lodVis < 0.995) {
        float dither = Tree_IGN(gl_FragCoord.xy);
        if (v_lodVis < 0.0) {
            float vis = -v_lodVis;
            lodRejected = vis <= 0.005 || (1.0 - vis) >= dither;
        } else {
            lodRejected = v_lodVis <= 0.005 || v_lodVis < dither;
        }
    }
#endif

#if defined(TREE_PASS_BARK)
    const bool isFoliage = false;
    const bool individualBlade = false;
#elif defined(TREE_PASS_FOLIAGE)
    const bool isFoliage = true;
    bool individualBlade = (fragTexCoord.x >= 0.75 || fragTexCoord.y >= 0.5);
    if (lodRejected)
        discard;
#else
    bool isFoliage = (fragTexCoord.x >= 0.0);
    bool individualBlade = isFoliage && (fragTexCoord.x >= 0.75 || fragTexCoord.y >= 0.5);
    if (lodRejected)
        discard;
#endif

    vec3 toCam = u_viewPos - fragPosition;
    float distSq = max(dot(toCam, toCam), 1e-6);
#if !defined(TREE_PASS_BARK)
    vec4 tex = vec4(1.0);
    if (isFoliage) {
        tex = textureGrad(u_treeFoliageAtlas, fragTexCoord, uvDx, uvDy);
        // Alpha-coverage-preserving mipmaps hold silhouette density cleanly across mips.
        // Near-camera fade-out keeps walking through canopies free of smeared opaque cards.
        float cutoff = mix(0.42, 0.34, clamp(distSq * (1.0 / 4900.0), 0.0, 1.0));
        float nearFade = 1.0 - smoothstep(0.20, 1.90, distSq);
        if (tex.a < cutoff + nearFade * 0.56)
            discard;
    }
#endif

    float canopyMask = isFoliage ? 1.0 : 0.0;
    vec3 albedo = fragColor.rgb;
    float dryness = v_treeState.x;
    float scorch = v_treeState.y;
    float canopyShell = v_treeState.z;
    float leafRank = v_treeState.w;
    float ao = 1.0;

    vec3 N = nUnitPre;
    float leafBackAtten = 1.0;
    if (!gl_FrontFacing) {
        if (isFoliage) {
            // Keep outward canopy-dome normal coherent across thin leaves so overlapping
            // foliage forms one sculpted 3D crown; preserve readable underside bounce.
            leafBackAtten = 0.94;
        } else {
            N = -N;
        }
    }

    vec3 shadowNormal = N;
    float barkRoughness = 1.0;
    vec3 emberGlow = vec3(0.0);
    float barkMoss = 0.0;

#if !defined(TREE_PASS_BARK)
    if (isFoliage) {
        // Boost internal leaf/vein contrast so individual blades separate crisply inside overlapping shoots.
        albedo *= clamp((tex.rgb - 0.5) * 1.24 + 0.5, 0.04, 1.25);

        // Per-tree botanical chlorophyll shift (Dai_Ngan-style multi-age canopy diversity).
        float treeShift = (v_instPhase - 0.5) * 0.14;
        albedo *= vec3(1.0 + treeShift, 1.0 + treeShift * 0.28, 1.0 - treeShift);

        // Subtle world-space botanical hue/value diversity across adjacent canopy pillows (skip far groves).
        if (distSq < 10000.0) {
            float crownNoise = vnoise(fragPosition.xz * 0.24 + vec2(fragPosition.y * 0.19));
            vec3 organicShift = mix(vec3(0.88, 1.04, 0.96), vec3(1.12, 1.04, 0.80), crownNoise);
            albedo *= mix(vec3(1.0), organicShift, 0.34);
        }

        // 3D Canopy volumetric shell occlusion (readable cool-emerald shadowed interior -> sunlit outer crown).
        // Keep underside canopy bounce open so large trees show layered leaf clusters instead of black blobs.
        float farCoreLift = smoothstep(4900.0, 28900.0, distSq) * 0.14;
        ao = mix(0.48 + farCoreLift, 1.12, smoothstep(0.05, 0.90, canopyShell)) * leafBackAtten;

        // Progressive chlorophyll senescence: lush -> golden amber -> parched russet straw
        if (dryness > 0.02) {
            float tipSen = clamp(dryness * 1.18 + (leafRank - 0.5) * 0.28, 0.0, 1.0);
            vec3 autumnGold   = vec3(0.84, 0.60, 0.20) * (0.68 + 0.36 * canopyShell);
            vec3 parchedStraw = vec3(0.48, 0.35, 0.20) * (0.62 + 0.32 * canopyShell);
            vec3 dryCol = mix(autumnGold, parchedStraw, smoothstep(0.32, 0.85, tipSen));
            albedo = mix(albedo, dryCol, smoothstep(0.04, 0.72, tipSen) * 0.84);
        }
    }
#endif
#if !defined(TREE_PASS_FOLIAGE)
    if (!isFoliage) {
        float barkT = clamp(v_localY * 0.18, 0.0, 1.0);
        if (fragTexCoord.x < -2.5) {
            if (dot(N, toCam) < 0.0) N = -N;
            shadowNormal = N;
            N = TreeBarkSurface(u_treeBarkMaterial, albedo, fragTexCoord, uvDx, uvDy,
                                dPdx, dPdy, N, barkRoughness);
            if (fragTexCoord.x >= -40.0 && fragTexCoord.x <= -34.0) {
                float collar = 1.0 - smoothstep(0.05, 0.95, v_localY);
                albedo = mix(albedo, vec3(0.18, 0.16, 0.15), collar * 0.68);
            }
            // Bamboo culm waxy epidermis + powdery pale-celadon nodal bloom (MAP_BARK_BAMBOO = band 6 -> [-56..-48])
            if (fragTexCoord.x >= -56.0 && fragTexCoord.x <= -48.0) {
                float nodePhase = fract(v_localY * 1.15);
                float powderRing = smoothstep(0.82, 0.98, nodePhase) * (1.0 - smoothstep(0.98, 1.0, nodePhase));
                albedo = mix(albedo, albedo * vec3(1.26, 1.28, 1.12) + vec3(0.06, 0.07, 0.05), powderRing * 0.48);
                barkRoughness = min(barkRoughness, 0.36);
            } else if (dryness < 0.65 && scorch < 0.25 && distSq < 3600.0) {
                // Height-gated basal moisture moss collar & pale ridge lichen (Dai_Ngan-style grounding).
                float heightFade = 1.0 - smoothstep(0.08, 2.75, v_localY);
                float mossNoise = vnoise(fragPosition.xz * 1.65 + vec2(v_localY * 1.35 + v_instPhase * 9.0));
                barkMoss = smoothstep(0.46, 0.78, mossNoise * 0.78 + heightFade * 0.42 + max(N.y, 0.0) * 0.18)
                         * (0.18 + 0.82 * heightFade) * (1.0 - smoothstep(0.25, 0.65, dryness));
                albedo = mix(albedo, albedo * vec3(0.62, 0.96, 0.42) + vec3(0.015, 0.032, 0.012), barkMoss * 0.62);
                float lichen = smoothstep(0.74, 0.91, mossNoise * 0.62 + max(N.y, 0.0) * 0.28 + (1.0 - barkRoughness) * 0.35);
                albedo = mix(albedo, vec3(0.64, 0.68, 0.54), lichen * 0.32 * (1.0 - scorch));
            }
        }

        if (dryness > 0.05) {
            float crack = (distSq < 1600.0) ? smoothstep(0.58, 0.92, Tree_Noise3D(fragPosition * 9.0)) : 0.25;
            vec3 bleachedWood = vec3(0.42, 0.39, 0.36) * mix(0.74, 1.14, crack);
            albedo = mix(albedo, bleachedWood, smoothstep(0.20, 1.0, dryness) * 0.64);
        }

        if (scorch > 0.02) {
            albedo = mix(albedo, vec3(0.06, 0.055, 0.052), scorch * (0.62 + 0.32 * barkT));
            float scorchGate = smoothstep(0.55, 0.96, barkT) * smoothstep(0.52, 0.92, scorch);
            if (scorchGate > 0.01) {
                float emberMask = scorchGate * smoothstep(0.58, 0.88, Tree_Noise3D(fragPosition * 8.5));
                emberGlow = vec3(1.55, 0.36, 0.06) * (emberMask * 0.62);
            }
        }

        if (u_treeSnowAmount > 0.35) {
            float baseSnowCollar = (1.0 - smoothstep(0.05, 0.58, v_localY)) * smoothstep(0.35, 0.70, u_treeSnowAmount);
            albedo = mix(albedo, vec3(0.88, 0.92, 0.98), baseSnowCollar * 0.88);
            ao = mix(0.84, 1.0, smoothstep(0.0, 0.65, v_localY)) * mix(0.82, 1.0, barkT);
        } else {
            ao = mix(0.56, 1.0, smoothstep(0.0, 0.85, v_localY)) * mix(0.84, 1.0, barkT);
        }
    }
#endif

    vec3 L = u_lightDir * inversesqrt(max(dot(u_lightDir, u_lightDir), 1e-8));

    // World-Space Snow Accumulation (gated by N.y > 0.28 so undersides & vertical trunks pay 0 noise ALU)
    float snowMask = 0.0;
    if (u_treeSnowAmount > 0.02 && N.y > 0.28) {
        float upDot = N.y;
        float nMacro = Tree_Noise3D(fragPosition * 2.2);
        float nMicro = (distSq < 900.0) ? Tree_Noise3D(fragPosition * 8.5) : 0.5;
        float breakup = (nMacro * 0.62 + nMicro * 0.38) - 0.5;
        float snowSens = mix(0.55, 1.0, canopyMask);
        float slopeCut = mix(0.66, 0.48, canopyMask);
        float effectiveSnow = clamp(u_treeSnowAmount * snowSens, 0.0, 1.0);
        float thresh = mix(1.06, slopeCut + 0.16, effectiveSnow);
        snowMask = smoothstep(thresh - 0.10, thresh + 0.08, upDot + breakup * 0.48)
                 * smoothstep(0.02, 0.12, u_treeSnowAmount)
                 * smoothstep(0.28, 0.56, upDot);
        if (snowMask > 0.005) {
            vec3 crispSnow = mix(vec3(0.88, 0.93, 0.99), vec3(0.98, 0.99, 1.0), smoothstep(0.45, 0.92, upDot));
            albedo = mix(albedo, crispSnow, snowMask * clamp(u_treeSnowAmount * 0.95, 0.0, 0.72));
        }
    }

    float ndlRaw = dot(N, L);
    // Unlit back-facing bark has zero diffuse, SSS, specular, and sparkle; skip shadow & cloud fetches.
    float shadow = 0.0;
    float directVis = 0.0;
    if (isFoliage || ndlRaw > 0.0) {
        shadow = ((v_lightSpace.w > 0.0 || v_staticLightSpace.w > 0.0) && distSq < 14400.0)
            ? MapShadowFoliageVisibilityLS(v_lightSpace, v_staticLightSpace, shadowNormal, L, distSq)
            : 1.0;
        if (shadow > 0.001) {
            float cloudVis = (distSq > 1225.0)
                ? Environment_CloudVisibilityFast(u_cloudNoise, fragPosition)
                : Environment_CloudVisibility(u_cloudNoise, fragPosition);
            directVis = shadow * cloudVis;
        }
    }

    float ndl = isFoliage ? clamp((ndlRaw + 0.36) * (1.0 / 1.36), 0.0, 1.0) : max(ndlRaw, 0.0);
    if (individualBlade)
        ndl = clamp((ndlRaw + 0.28) * (1.0 / 1.28), 0.0, 1.0);

    vec3 sss = vec3(0.0);
    vec3 surfaceSpec = vec3(0.0);
    vec3 sparkle = vec3(0.0);
    vec3 barkRim = vec3(0.0);

    if (distSq < 3025.0 || barkRoughness < 1.0) {
        vec3 V = toCam * inversesqrt(distSq);
        float oneMinusNV = clamp(1.0 - max(dot(N, V), 0.0), 0.0, 1.0);
        float rimDot = oneMinusNV * oneMinusNV * oneMinusNV;

#if !defined(TREE_PASS_FOLIAGE)
        if (!isFoliage && distSq < 2500.0 && scorch < 0.85) {
            // Subtle grazing velvet rim & ridge sheen lift trunk silhouettes against sky/meadows (Dai_Ngan).
            float rimFade = 1.0 - smoothstep(900.0, 2500.0, distSq);
            barkRim = u_ambientColor * (oneMinusNV * oneMinusNV * 0.14 * rimFade * (0.42 + 0.58 * (1.0 - barkMoss)));
        }
#endif

        if (directVis > 0.005) {
            float sssDistFade = 1.0 - smoothstep(1225.0, 3025.0, distSq);
            float backDot = max(dot(V, -L), 0.0);
            float backLit = backDot * backDot * backDot;
            float mieRim = backDot * backDot;
            mieRim *= mieRim;

            float sssAmt = mix(0.44 * canopyMask * (1.0 - dryness * 0.55), 0.32, snowMask) * sssDistFade;
            if (individualBlade && sssDistFade > 0.001) {
                bool flower = fragTexCoord.y < 0.5;
                vec3 transmitted = flower ? albedo * vec3(1.12, 0.86, 0.90)
                                          : mix(albedo, albedo.g * vec3(1.08, 1.16, 0.34), 0.52);
                float shellOuter = 0.24 + 0.76 * canopyShell;
                float backLight = max(-ndlRaw, 0.0) * (0.74 + 0.26 * backLit);
                float canopyGlow = (backLit * 0.52 + mieRim * 0.26 + rimDot * 0.18) * shellOuter;
                sss = u_lightColor * transmitted * ((0.38 * backLight + 0.34 * canopyGlow) * directVis * sssDistFade)
                    * (1.0 - 0.55 * dryness) * (1.0 - 0.78 * snowMask);
            } else if (sssAmt > 0.005 || (isFoliage && sssDistFade > 0.001)) {
                vec3 leafSssTint = mix(albedo * vec3(1.32, 1.28, 0.84), albedo * vec3(1.18, 0.94, 0.62), dryness);
                vec3 sssTint = mix(leafSssTint, vec3(0.68, 0.88, 1.0), snowMask);
                float leafTransmit = isFoliage ? (max(-ndlRaw, 0.0) * 0.44 * directVis * sssDistFade * (1.0 - dryness * 0.65)) : 0.0;
                sss = u_lightColor * sssTint * ((backLit * 0.54 + mieRim * 0.22 + rimDot * 0.20) * sssAmt * directVis)
                    + albedo * u_lightColor * leafTransmit;
            }

            // GPU Gems 3 Ch.4 waxy leaf cuticle specular + Tokuyoshi/Kaplanyan geometric specular AA
            if (isFoliage && distSq < 625.0 && ndlRaw > 0.0) {
                vec3 halfSum = L + V;
                vec3 H = halfSum * inversesqrt(max(dot(halfSum, halfSum), 1e-6));
                float ndh = max(dot(N, H), 1e-4);
                float a2Leaf = clamp(2.0 / (24.0 + 2.0) + leafNormVar, 0.0025, 1.0);
                float pLeaf = max(2.0 / a2Leaf - 2.0, 2.0);
                float specPow = pow(ndh, pLeaf) * SpecAA_EnergyRatio(24.0, pLeaf);
                float waxyMask = (1.0 - dryness * 0.72) * (1.0 - snowMask * 0.85) * smoothstep(0.0, 0.35, ndlRaw);
                float spec = specPow * 0.28 + rimDot * 0.20 * (1.0 / (1.0 + leafNormVar * 4.0));
                if (individualBlade) {
                    // Broad waxy cuticle lobe across sunlit crown shells, faded early to prevent sky-edge shimmer.
                    float distanceFade = 1.0 - smoothstep(100.0, 784.0, distSq);
                    float a2Blade = clamp(2.0 / (12.0 + 2.0) + leafNormVar, 0.0025, 1.0);
                    float pBlade = max(2.0 / a2Blade - 2.0, 2.0);
                    float strength = fragTexCoord.y < 0.5 ? 0.06 : 0.14;
                    spec = pow(ndh, pBlade) * SpecAA_EnergyRatio(12.0, pBlade) * strength * distanceFade
                         + rimDot * 0.06 * distanceFade;
                }
                surfaceSpec = u_lightColor * (spec * waxyMask * directVis * (0.42 + 0.58 * canopyShell));
            }

            if (barkRoughness < 1.0) {
                float aaBarkRough = sqrt(clamp(barkRoughness * barkRoughness + leafNormVar * 0.75, 0.04, 1.0));
                float spec = TreeBarkSpecular(N, V, L, aaBarkRough);
                vec3 halfSum = L + V;
                vec3 H = halfSum * inversesqrt(max(dot(halfSum, halfSum), 1e-6));
                float ridgeSheen = pow(max(dot(N, H), 0.0), 8.0) * 0.045 * (1.0 - barkMoss) * max(ndlRaw, 0.0);
                float bambooBoost = (fragTexCoord.x >= -56.0 && fragTexCoord.x <= -48.0) ? 2.6 : 1.0;
                surfaceSpec = u_lightColor * ((spec * bambooBoost + ridgeSheen) * directVis * (1.0 - snowMask) * (1.0 - scorch));
            }

            // Sunlit snow micro-crystal sparkle glints
            if (snowMask > 0.15 && distSq < 900.0 && ndlRaw > 0.05) {
                float sunFace = smoothstep(0.05, 0.45, ndlRaw);
                vec3 cell = floor(fragPosition * 18.0 + V * 2.5);
                float spk = smoothstep(0.965, 0.995, Tree_Hash31(cell));
                sparkle = u_lightColor * (spk * snowMask * sunFace * 0.55 * directVis);
            }
        }
    }

    vec3 treeBounce = (u_treeSnowAmount > 0.25)
        ? mix(u_groundBounceTint, vec3(0.82, 0.89, 1.00), smoothstep(0.25, 0.70, u_treeSnowAmount))
        : u_groundBounceTint;
    vec3 hemi = Environment_HemisphereIrradianceTinted(N, u_ambientColor, treeBounce);
    if (u_iblEnabled > 0.5 && distSq < 900.0) {
        vec3 shIrr = WuxiaPBR_EvalSH9(N, u_iblSH);
        hemi = mix(hemi, max(hemi * 0.68, shIrr), 0.38);
    }
    if (isFoliage) {
        // Cool underside vs warm sun-facing wing separation (sharpens V-folded shoot 3D volume).
        float skyFace = smoothstep(-0.35, 0.65, N.y);
        vec3 grade = mix(vec3(0.84, 0.96, 1.07), vec3(1.14, 1.04, 0.78), clamp(directVis * 0.65 + skyFace * 0.35, 0.0, 1.0));
        hemi *= mix(vec3(0.86, 0.96, 1.07), vec3(1.0), directVis);
        albedo *= mix(vec3(1.0), grade, 0.52);
    }
#ifdef TREE_NO_DEBUG
    vec3 forestFloorBounce = isFoliage ? (vec3(0.014, 0.028, 0.026) * (0.92 - 0.50 * directVis)) : vec3(0.0);
    vec3 lit = albedo * (hemi + u_lightColor * (ndl * directVis)) * ao
             + forestFloorBounce + barkRim
             + (sss + surfaceSpec + sparkle)
             + emberGlow;
#else
    if ((u_gfxDebugFlags & 1) != 0) ao = 1.0;
    if (u_gfxDebugView == 17) albedo = vec3(0.5);
    vec3 effDirectLight = ((u_gfxDebugFlags & 2) != 0) ? vec3(0.0) : u_lightColor;
    vec3 forestFloorBounce = isFoliage ? (vec3(0.014, 0.028, 0.026) * (0.92 - 0.50 * directVis)) : vec3(0.0);
    vec3 lit = albedo * (hemi + effDirectLight * (ndl * directVis)) * ao
             + forestFloorBounce + barkRim
             + (((u_gfxDebugFlags & 2) != 0) ? vec3(0.0) : (sss + surfaceSpec + sparkle))
             + emberGlow;
#endif

#ifndef TREE_NO_DYNAMIC_LIGHTS
    if (distSq < 1600.0) {
        if (u_clusteredEnabled > 0.5) {
            WuxiaMaterial treeMat = WuxiaPBR_DefaultMaterial(albedo, N);
            treeMat.roughness = isFoliage ? 0.48 : clamp(barkRoughness, 0.45, 0.92);
            treeMat.sssStrength = isFoliage ? 0.35 : 0.0;
            treeMat.sssColor = albedo * vec3(1.18, 1.12, 0.85);
            vec3 Vcl = toCam * inversesqrt(distSq);
            lit += ClusteredLights_AccumulatePBR(fragPosition, sqrt(distSq), gl_FragCoord.xy, treeMat, Vcl, vec3(0.5, 0.04, 0.2));
        } else if (u_vfxLightCount > 0 || u_vfxLightDebug > 0.5) {
            lit += VFXLights_Accumulate(fragPosition, N, albedo);
        }
    }
#endif

    // Unified 3-layer atmospheric perspective matching terrain & village architecture
#ifdef TREE_NO_DEBUG
    if (u_aerialHaze.a > 0.001 && distSq > 1156.0) {
#else
    if (u_aerialHaze.a > 0.001 && distSq > 1156.0 && u_gfxDebugView != 17) {
#endif
        float camDist = sqrt(distSq);
        lit = Environment_ApplyAerialPerspective(
            lit, camDist, fragPosition.y, u_aerialHaze.rgb, u_aerialHaze.a * 0.90, 0.0);
    }

#ifndef TREE_NO_DEBUG
    if (u_gfxDebugView != 0 && u_gfxDebugView != 17 && u_gfxDebugView != 5 && u_gfxDebugView != 16) {
        if (u_gfxDebugView == 1) lit = vec3(1.0);
        else if (u_gfxDebugView == 2) lit = albedo;
        else if (u_gfxDebugView == 3) lit = N * 0.5 + 0.5;
        else if (u_gfxDebugView == 4) lit = albedo * u_lightColor * (ndl * directVis);
        else if (u_gfxDebugView == 6) lit = surfaceSpec + sss;
        else if (u_gfxDebugView == 7) lit = vec3(shadow);
        else if (u_gfxDebugView == 9) lit = vec3(ao);
        else if (u_gfxDebugView == 10) lit = vec3(canopyShell, leafRank, isFoliage ? 1.0 : 0.2);
    }
#endif
    finalColor = vec4(lit, 1.0);
#endif
}
