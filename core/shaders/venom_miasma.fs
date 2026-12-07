#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor;
uniform vec3 u_bodyColor;
uniform vec3 u_glowColor;
uniform vec4 u_motion; // t01, ageSec, radius, mode (0=telegraph, 1=pool, 2=sanctuary)
uniform vec4 u_params; // density, emissionGain, pulse01, seed
uniform vec4 u_render; // emissionPass, maxAlpha, boilRate, pad

// Mali-safe sin-free hash (Dave Hoskins) for completely uncorrelated organic bubble placement.
vec3 vm_hash32(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yxz + 33.33);
    return fract((p3.xxy + p3.yzz) * p3.zyx);
}

float vm_blisterLayer(vec2 worldXZ, float scale, float ageSec, float boilRate, float seed)
{
    vec2 cellUv = worldXZ * scale + vec2(seed * 1.73, seed * 2.41);
    vec2 id = floor(cellUv);
    vec2 gv = fract(cellUv) - 0.5;

    // Evaluate 3x3 neighborhood so bubbles cross cell seams seamlessly with zero grid artifacts
    float acc = 0.0;
    for (int oy = -1; oy <= 1; oy++) {
        for (int ox = -1; ox <= 1; ox++) {
            vec2 nb = id + vec2(float(ox), float(oy));
            vec3 h = vm_hash32(nb + vec2(seed * 7.13, seed * 3.91));
            // Only ~32% of cells bubble at a time -> sparse organic distribution
            if (h.z > 0.34) continue;
            vec2 offset = vec2(float(ox), float(oy)) + (h.xy - 0.5) * 0.78;
            float d = length(gv - offset);
            float cycle = fract(ageSec * boilRate * (0.38 + 0.34 * h.z) + h.x * 5.7 + h.y * 3.1);
            float maxR = 0.14 + 0.16 * h.y;
            float bubbleR = mix(0.02, maxR, smoothstep(0.0, 0.76, cycle));
            float ring = exp(-pow((d - bubbleR) / 0.028, 2.0));
            float popBurst = smoothstep(0.66, 0.84, cycle) * (1.0 - smoothstep(0.84, 1.0, cycle));
            float dome = (1.0 - smoothstep(0.0, bubbleR, d)) * (1.0 - smoothstep(0.72, 0.90, cycle));
            acc += (dome * 0.28 + ring * (0.42 + 1.25 * popBurst));
        }
    }
    return clamp(acc, 0.0, 1.4);
}

float vm_blisters(vec2 worldXZ, float ageSec, float boilRate, float seed)
{
    // Two rotated non-aligned scales erase all lattice regularity
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    float b1 = vm_blisterLayer(worldXZ, 1.35, ageSec, boilRate, seed);
    float b2 = vm_blisterLayer(rot * worldXZ, 2.35, ageSec * 1.25, boilRate, seed + 11.7);
    return clamp(b1 * 0.75 + b2 * 0.55, 0.0, 1.4);
}

void main()
{
    vec2 pLocal = (fragTexCoord - 0.5) * 2.0;
    float rNorm = length(pLocal);
    if (rNorm > 1.0) discard;

    float t = clamp(u_motion.x, 0.0, 1.0);
    float ageSec = u_motion.y;
    float radius = max(u_motion.z, 0.5);
    int mode = int(u_motion.w + 0.5);

    float densityMul = clamp(u_params.x, 0.1, 2.2);
    float emissionGain = max(u_params.y, 0.0);
    float pulse01 = clamp(u_params.z, 0.0, 1.0);
    float seed = u_params.w;

    int emissionPass = int(u_render.x + 0.5);
    float maxAlpha = clamp(u_render.y, 0.08, 0.85);
    float boilRate = max(u_render.z, 0.25);

    vec2 worldXZ = pLocal * radius;
    float angle = atan(pLocal.y, pLocal.x);

    // 2-stage domain-warped viscous toxic fluid
    vec2 uv = worldXZ * 0.48 + vec2(seed, seed * 0.57);
    vec2 q = vec2(fbm2(uv * 1.4 - vec2(ageSec * 0.14, 0.0)),
                  fbm2(uv * 1.4 + vec2(4.2, ageSec * 0.16)));
    vec2 warpUv = uv + (q - 0.5) * 0.55;
    float fluidA = fbm2(warpUv * 1.85 + vec2(0.0, -ageSec * 0.18));
    float fluidB = fbm2(warpUv * 3.10 + vec2(3.7, ageSec * 0.22));
    float veinRidge = pow(clamp(1.0 - abs(fluidB * 2.0 - 1.0), 0.0, 1.0), 3.4);

    float px = clamp(fwidth(rNorm) * 1.2, 0.008, 0.04);
    float edgeWarp = (fluidA - 0.5) * 0.11 + (fluidB - 0.5) * 0.05;
    float outerSafety = 1.0 - smoothstep(0.92, 0.995, rNorm);

    // Mode-specific silhouette & dynamics
    float bodyPattern = 0.0;
    float glowPattern = 0.0;
    float life = 1.0;

    if (mode == 0) {
        // MODE 0: C9 PHYSICAL TELEGRAPH — creeping spider-web venom veins + accelerating blisters
        float reach = smoothstep(0.0, 0.86, t);
        float webSpokes = pow(max(0.0, 1.0 - abs(sin(angle * 4.0 + (fluidA - 0.5) * 2.2))), 5.0);
        float radialFront = 1.0 - smoothstep(reach * 0.92 - 0.06, reach * 0.96 + 0.04, rNorm + edgeWarp * 0.6);
        float webVeins = (webSpokes * 0.85 + veinRidge * 0.65) * radialFront;
        float rimBand = exp(-pow((rNorm - 0.88) / (0.048 - 0.018 * t), 2.0)) * (0.55 + 0.45 * fluidB);
        float blisters = vm_blisters(worldXZ, ageSec, boilRate * (1.0 + 1.4 * t), seed) * radialFront;
        float tension = 0.55 + 0.75 * t * t;

        bodyPattern = (radialFront * (0.28 + 0.42 * fluidA) + webVeins * 0.65 + rimBand * 0.85) * outerSafety;
        glowPattern = (webVeins * 0.95 + rimBand * 1.35 + blisters * 0.90) * tension * outerSafety;
        life = smoothstep(0.0, 0.10, t) * (1.0 - smoothstep(0.94, 1.0, t));
    } else if (mode == 1) {
        // MODE 1: C11 CORROSIVE POOL — hollow translucent center, dark boiling outer mire
        float outerMask = 1.0 - smoothstep(0.76 + edgeWarp - px, 0.94 + edgeWarp + px, rNorm);
        float hollowCenter = mix(0.28, 1.0, smoothstep(0.18, 0.74, rNorm));
        float shoreBand = smoothstep(0.50, 0.84, rNorm) * outerMask;
        float blisters = vm_blisters(worldXZ, ageSec, boilRate, seed) * outerMask;
        float poolNoise = smoothstep(0.22, 0.78, fluidA * 0.65 + fluidB * 0.45);

        bodyPattern = (poolNoise * hollowCenter * 0.72 + shoreBand * 0.55 + veinRidge * 0.32) * outerMask * outerSafety;
        glowPattern = (blisters * 0.85 + veinRidge * shoreBand * 0.95) * outerSafety;
        life = smoothstep(0.0, 0.14, t) * (1.0 - smoothstep(0.76, 1.0, t));
    } else {
        // MODE 2: C11 PURIFIED SANCTUARY — soft jade-dew ring + harmonic pulse synced to ticks
        float outerMask = 1.0 - smoothstep(0.84 + edgeWarp * 0.4 - px, 0.96 + edgeWarp * 0.4 + px, rNorm);
        float hollowCenter = mix(0.20, 1.0, smoothstep(0.22, 0.78, rNorm));
        float crispRim = exp(-pow((rNorm - 0.86) / 0.045, 2.0)) * (0.70 + 0.30 * fluidA);
        float pulseR = mix(0.10, 0.92, 1.0 - pulse01);
        float pulseWave = exp(-pow((rNorm - pulseR) / 0.065, 2.0)) * pulse01;
        float mistSoft = smoothstep(0.24, 0.76, fluidA * 0.70 + fluidB * 0.35);

        bodyPattern = (mistSoft * hollowCenter * 0.62 + crispRim * 0.82) * outerMask * outerSafety;
        glowPattern = (crispRim * 0.85 + veinRidge * hollowCenter * 0.35 + pulseWave * 1.45) * outerSafety;
        life = smoothstep(0.0, 0.12, t) * (1.0 - smoothstep(0.82, 1.0, t));
    }

    if (life < 0.004) discard;

    if (emissionPass != 0) {
        if (emissionGain <= 0.001) discard;
        float mask = glowPattern * life * densityMul;
        if (mask < 0.004) discard;
        vec3 hotCol = mix(u_bodyColor, u_glowColor, clamp(glowPattern * 0.85, 0.0, 1.0));
        vec3 glow = VFX_TonemapSafeEmission(hotCol, emissionGain, mask);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
        return;
    }

    float cov = clamp(bodyPattern * life * densityMul, 0.0, maxAlpha);
    if (cov < 0.004) discard;
    vec3 col = mix(u_shadowColor, u_bodyColor, clamp(fluidA * 0.55 + veinRidge * 0.45, 0.0, 1.0));
    finalColor = VFX_ResolveBody(col, 1.0, cov);
}
