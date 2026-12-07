#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor; // Powdery dark carrier for bright-bg contrast
uniform vec3 u_bodyColor;   // Mid-tone pollen haze / grain kernel
uniform vec3 u_glowColor;   // Primary shimmering pollen highlight
uniform vec3 u_accentColor; // Secondary glint (warm gold or toxic violet)
uniform vec4 u_motion;      // t01, ageSec, variant (0=flower,1=venom), pad
uniform vec4 u_params;      // veilDensity, emissionGain, seed, emissionPass

// Mali-safe sin-free Dave Hoskins 2D hash
vec2 pb_hash22(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

void main()
{
    // Unpack quad index from U (idx*2.0 + localU) and per-quad localT*100 from V (bucket*2.0 + localV)
    float qIdx = floor((fragTexCoord.x + 0.25) * 0.5);
    float localU = fragTexCoord.x - qIdx * 2.0;
    float lifeBucket = floor((fragTexCoord.y + 0.25) * 0.5);
    float localV = fragTexCoord.y - lifeBucket * 2.0;
    float localT = clamp(lifeBucket * 0.01, 0.0, 1.0);

    vec2 p = (vec2(localU, localV) - 0.5) * 2.0;
    float r2 = dot(p, p);
    if (r2 >= 1.0) discard;
    float r = sqrt(r2);

    float ageSec = u_motion.y;
    float variant = u_motion.z;
    float densityMul = clamp(u_params.x, 0.15, 2.2);
    float emissionGain = max(u_params.y, 0.0);
    float seed = u_params.z;
    int emissionPass = int(u_params.w + 0.5);

    float fadeIn  = smoothstep(0.0, 0.12, localT);
    float fadeOut = 1.0 - smoothstep(0.58, 1.0, localT);
    float life = fadeIn * fadeOut;
    if (life < 0.004) discard;

    // --- LAYER A (qIdx < 6.0): Airy Powdery Pollen Dust Veil ---
    if (qIdx < 5.5) {
        float rot = qIdx * 1.13 + ageSec * 0.32;
        float cR = cos(rot), sR = sin(rot);
        vec2 pr = vec2(p.x * cR - p.y * sR, p.x * sR + p.y * cR);

        vec2 uv = pr * 1.85 + vec2(seed + qIdx * 2.7, seed * 0.53);
        float wA = fbm2(uv * 1.25 + vec2(ageSec * 0.35, -ageSec * 0.22));
        float wB = fbm2(uv * 2.65 + vec2(wA * 0.75, ageSec * 0.40));
        // Fine powdery micro-grain shimmer embedded inside the silky haze
        float microPowder = pow(clamp(fbm2(pr * 7.5 + vec2(seed * 1.7 + qIdx, -ageSec * 0.85)), 0.0, 1.0), 2.3);

        float radial = exp(-r2 * 2.85) * (1.0 - smoothstep(0.60, 0.96, r));
        float veil = smoothstep(0.24, 0.82, wA * 0.58 + wB * 0.42) * radial * life;
        if (veil < 0.004) discard;

        if (emissionPass != 0) {
            if (emissionGain <= 0.001) discard;
            float scatter = (veil * 0.12 + microPowder * radial * life * 0.65) * densityMul;
            if (scatter < 0.004) discard;
            vec3 hCol = mix(u_bodyColor, u_glowColor, clamp(0.45 + microPowder * 0.55, 0.0, 1.0));
            vec3 glow = VFX_TonemapSafeEmission(hCol, emissionGain * 0.65, scatter);
            finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
            return;
        }

        float bodyCov = clamp(veil * 0.74 * densityMul, 0.0, 0.78);
        if (bodyCov < 0.004) discard;
        vec3 col = mix(u_shadowColor * 0.85, u_bodyColor * 0.88, clamp(wB * 0.60 + microPowder * 0.35, 0.0, 1.0));
        finalColor = VFX_ResolveBody(col, 1.0, bodyCov);
        return;
    }

    // --- LAYER B (qIdx >= 6.0): Multi-Grain Shimmering Pollen Cluster (4 grains per quad) ---
    float bodySum = 0.0;
    float glowSum = 0.0;
    vec3 bodyColAcc = vec3(0.0);
    vec3 glowColAcc = vec3(0.0);

    for (int g = 0; g < 4; g++) {
        float gf = float(g);
        vec2 hPos = pb_hash22(vec2(qIdx * 1.37 + seed, gf * 3.91 + seed * 0.7));
        vec2 hPar = pb_hash22(vec2(qIdx * 2.71 + gf, seed * 1.9 + 5.13));

        // Organic floating offset inside [-0.58..+0.58] so grains never clip quad bounds
        vec2 wobble = vec2(
            sin(ageSec * (2.4 + hPar.x * 2.8) + hPos.x * 6.2831),
            cos(ageSec * (2.1 + hPar.y * 2.5) + hPos.y * 6.2831)
        ) * 0.09;
        vec2 center = (hPos - 0.5) * 1.12 + wobble;

        // Slight ovoid pollen speck shape (authentic botanical/toxic grain silhouette)
        vec2 d = p - center;
        float grainRot = hPar.x * 6.2831 + ageSec * (1.2 + hPar.y * 1.5);
        float cG = cos(grainRot), sG = sin(grainRot);
        vec2 dr = vec2(d.x * cG - d.y * sG, (d.x * sG + d.y * cG) * 1.28);
        float dist = length(dr);

        float gRad = mix(0.095, 0.175, hPar.x);
        float twinkle = 0.52 + 0.48 * sin(ageSec * (5.5 + hPar.y * 6.5) + hPos.x * 12.0 + gf * 2.1);

        float kernel = 1.0 - smoothstep(gRad * 0.45, gRad, dist);
        float rimDark = (1.0 - smoothstep(gRad * 0.72, gRad * 1.38, dist)) * (1.0 - kernel * 0.45);
        float halo = exp(-dot(dr, dr) / max(gRad * gRad * 1.15, 0.002));

        // 25% of grains carry secondary accent glint (violet toxin / warm blossom gold)
        float isAccent = step(0.74, hPar.y);
        vec3 gBody = mix(u_bodyColor, u_shadowColor, rimDark * 0.72);
        vec3 gGlow = mix(u_glowColor, u_accentColor, isAccent * (variant > 0.5 ? 0.62 : 0.45));
        gGlow = mix(gGlow, vec3(0.98, 1.00, 0.90), clamp(kernel * 0.45 * twinkle, 0.0, 0.45));

        float bW = clamp(kernel * 0.96 + rimDark * 0.82, 0.0, 1.0);
        float gW = (kernel * 0.95 + halo * 0.36) * twinkle;

        bodySum += bW;
        glowSum += gW;
        bodyColAcc += gBody * bW;
        glowColAcc += gGlow * gW;
    }

    if (emissionPass != 0) {
        if (emissionGain <= 0.001 || glowSum < 0.006) discard;
        vec3 finalGlowCol = glowColAcc / max(glowSum, 1e-4);
        float gMask = clamp(glowSum, 0.0, 1.55) * life * densityMul;
        vec3 glow = VFX_TonemapSafeEmission(finalGlowCol, emissionGain, gMask);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
        return;
    }

    if (bodySum < 0.006) discard;
    vec3 finalBodyCol = bodyColAcc / max(bodySum, 1e-4);
    float bodyCov = clamp(bodySum * life * densityMul * 0.92, 0.0, 0.94);
    finalColor = VFX_ResolveBody(finalBodyCol, 1.0, bodyCov);
}
