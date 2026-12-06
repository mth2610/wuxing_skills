#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_coreColor;
uniform vec3 u_midColor;
uniform vec3 u_rimColor;
uniform vec3 u_glowColor;
uniform vec4 u_motion;   // t01, ageSec, swirl, maxRadius
uniform vec4 u_params;   // density, expandR, seed, dissolve
uniform vec4 u_bloom;    // emissionGain, qiMix, emissionPass, inward

mat2 ink_rot2d(float a)
{
    float s = sin(a);
    float c = cos(a);
    return mat2(c, -s, s, c);
}

// 2-stage domain-warped fluid cloud matching HTML fluidInkAtlasRT + inkSmokeMaterial
vec3 ink_fluidSample(vec2 uv)
{
    vec2 q = vec2(fbm2(uv * 2.2), fbm2(uv * 2.2 + vec2(4.1, 2.7)));
    vec2 warp = uv + (q - 0.5) * 0.42;
    vec2 rVec = vec2(fbm2(warp * 3.1 + vec2(1.7, 6.3)), fbm2(warp * 3.1 + vec2(7.3, 1.1)));
    vec2 finalUv = uv + (rVec - 0.5) * 0.36 + (q - 0.5) * 0.18;

    float cloudA = fbm2(finalUv * 2.4);
    float cloudB = fbm2(finalUv * 3.4 + vec2(4.7, 3.1));
    float mist   = fbm2(uv * 5.8 + (rVec - 0.5) * 0.45);
    return vec3(cloudA, cloudB, mist);
}

void main()
{
    vec2 pLocal = (fragTexCoord - 0.5) * 2.0;
    float rNorm = length(pLocal);
    if (rNorm > 1.0) discard;

    float t = clamp(u_motion.x, 0.0, 1.0);
    float ageSec = u_motion.y;
    float swirl = u_motion.z;
    float meshR = max(u_motion.w, 0.5);

    float densityMul = clamp(u_params.x, 0.05, 2.0);
    float expandR = max(u_params.y, 0.25);
    float seed = u_params.z;
    float dissolve = clamp(u_params.w, 0.0, 1.0);

    float emissionGain = max(u_bloom.x, 0.0);
    float qiMix = clamp(u_bloom.y, 0.0, 1.0);
    int emissionPass = int(u_bloom.z + 0.5);
    bool inward = (u_bloom.w > 0.5);

    vec2 worldXZ = pLocal * meshR;
    float rWorld = length(worldXZ);
    float angle = atan(worldXZ.y, worldXZ.x);

    // Subtle HTML polar-bent fluid rotation
    float swirlDir = inward ? -1.0 : 1.0;
    float swirlAngle = (-0.35 * swirl * log(max(rWorld, 0.45)) - ageSec * 0.22 * swirl) * swirlDir;
    vec2 p = ink_rot2d(swirlAngle) * worldXZ;

    // Dual-phase radial flow advection
    float ph0 = fract(ageSec * 0.26);
    float ph1 = fract(ph0 + 0.5);
    float phBlend = abs(2.0 * ph0 - 1.0);

    vec2 flowDir = normalize(p + vec2(0.0001)) * (0.28 + 0.12 * swirl) * swirlDir;
    vec2 baseUv = p * 0.24 + vec2(seed, seed * 0.63);
    vec3 f0 = ink_fluidSample(baseUv - flowDir * ph0);
    vec3 f1 = ink_fluidSample(baseUv - flowDir * ph1 + vec2(3.7, 5.3));
    vec3 fluid = mix(f0, f1, phBlend);

    // Tattered, irregular billowing cloud perimeter
    float rScale = meshR / 9.45;
    float edgeIrregularity = ((f0.g - 0.5) * 2.4 + (fluid.b - 0.5) * 1.4) * rScale;
    float px = clamp(fwidth(rWorld) * 0.85, 0.005, 0.25);
    float outerMask = 1.0 - smoothstep(expandR * 0.42 - px, expandR + edgeIrregularity + px, rWorld);
    float outerSafety = 1.0 - smoothstep(meshR * 0.90, meshR * 0.995, rWorld);
    float innerClear = smoothstep(0.28 * rScale, 1.35 * rScale, rWorld);

    float inkBillow = smoothstep(0.20, 0.74, fluid.r * 0.68 + f1.g * 0.42);
    float inkVeins  = smoothstep(0.42, 0.78, fluid.g * 0.74 + fluid.b * 0.42);
    float veinRidge = pow(clamp(1.0 - abs(fluid.g * 2.0 - 1.0), 0.0, 1.0), 3.6);
    float wetRim    = smoothstep(0.16, 0.32, inkBillow) * (1.0 - smoothstep(0.34, 0.58, inkBillow)) * 0.24;

    // Merged HTML Layer 3A polar log-spiral Qi arms (qiVortexMaterial)
    float qiSwirlPhase = angle - log(max(rWorld, 0.25)) * (2.4 * swirl * swirlDir)
                       - ageSec * (1.9 * swirl * swirlDir) + (fluid.r - 0.5) * 1.15;
    float qs1 = max(0.0, 1.0 - abs(sin(qiSwirlPhase * 1.5)));
    float qs2 = qs1 * qs1;
    float qs4 = qs2 * qs2;
    float qiArm = qs4 * qs2 * qs1;       // pow 7 crisp Qi swirl ridge
    float qiSkirt = qs2 * qs1 * 0.26;     // pow 3 soft skirt
    float qiBreak = smoothstep(0.22, 0.76, fluid.b * 0.65 + fluid.g * 0.55);
    float qiBand = (qiArm + qiSkirt) * qiBreak * outerMask * outerSafety * innerClear;

    float baseDensity = (inkBillow * 0.82 + inkVeins * 0.52 + wetRim) * outerMask * outerSafety * innerClear;
    float combinedDensity = mix(baseDensity, max(baseDensity * 0.72, (qs2 * 0.85 + qiSkirt) * qiBreak * outerMask * outerSafety * innerClear), qiMix);

    float dissolveMask = smoothstep(dissolve * 0.95 - 0.15, dissolve * 0.95 + 0.25,
                                    fluid.b * 0.55 + inkBillow * 0.65);
    combinedDensity *= mix(1.0, dissolveMask, dissolve);

    float life = smoothstep(0.01, 0.14, t) * (1.0 - smoothstep(0.66, 0.98, t));

    if (emissionPass != 0) {
        if (emissionGain <= 0.001) discard;
        // Bloomable glow driven by calligraphy filigree veins, advancing rim sparks, and spiral Qi arms
        float glowPattern = mix(veinRidge * 0.85 + inkVeins * 0.55 + wetRim * 1.65,
                                qiArm * 1.25 + qiSkirt * 0.55 + veinRidge * 0.40, qiMix);
        float glowMask = glowPattern * outerMask * outerSafety * innerClear * mix(1.0, dissolveMask, dissolve) * life * densityMul;
        if (glowMask < 0.004) discard;
        vec3 hotCol = mix(u_rimColor, u_glowColor, clamp(qiArm * 0.75 + veinRidge * 0.85, 0.0, 1.0));
        vec3 glow = VFX_TonemapSafeEmission(hotCol, emissionGain, glowMask);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
        return;
    }

    float stain = clamp(combinedDensity * life * 0.96 * densityMul, 0.0, 0.95);
    if (stain < 0.004) discard;

    vec3 inkTint = mix(u_midColor, u_coreColor, clamp(inkVeins * 1.25 + inkBillow * 0.35, 0.0, 1.0));
    inkTint = mix(inkTint, u_rimColor * 0.82, clamp(wetRim * 1.6 + qiBand * 0.35 * qiMix, 0.0, 1.0));

    finalColor = VFX_ResolveBody(inkTint, 1.0, stain);
}
