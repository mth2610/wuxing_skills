#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/lighting.glsl"
#include "core/shaders/common/liquid_water.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec3 v_worldPos;
in vec4 fragColor;

uniform float u_fade;
uniform vec3  u_deepColor;
uniform vec3  u_crestColor;
uniform vec3  u_foamColor;
uniform int   u_renderMode;
uniform float u_cryoAmount;
uniform vec4  u_waterOptics; // ior, opacity / m, roughness scale, inverse debug height
uniform int   u_qualityTier;
uniform vec3  u_sunColor;
uniform vec3  u_skyAmbient;
uniform vec3  u_groundAmbient;

// The mesh pass draws into the scene and must never sample it. Convert the
// shared radiance and RGB transmission to the straight-alpha BODY blend.
// Approximate the residual tint using the local environment illumination.
vec4 ShadeMeshWater(vec3 N, vec3 V, vec3 L, float columnMetres) {
    LiquidWaterLight water = LiquidWaterShade(N, V, L, u_sunColor, u_skyAmbient, u_groundAmbient,
        u_deepColor, u_crestColor, u_foamColor, columnMetres,
        u_waterOptics.x, u_waterOptics.y, u_waterOptics.z);
    vec3 t = water.transmission;
    float alpha = clamp(1.0 - min(min(t.r, t.g), t.b), 0.18, 1.0);
    vec3 ambient = mix(u_groundAmbient, u_skyAmbient, N.y * 0.5 + 0.5);
    vec3 tint = max(t - vec3(1.0 - alpha), vec3(0.0)) * ambient;
    return vec4((water.radiance + tint) / alpha, alpha);
}

void main() {
    float columnMetres = max(fragTexCoord.x, 0.0);
    float depth01  = clamp(columnMetres * u_waterOptics.w, 0.0, 1.0);
    float foam     = clamp(fragTexCoord.y, 0.0, 1.0);
    float orbAlpha = clamp(fragColor.r, 0.0, 1.0);
    float flowSpd  = clamp(fragColor.g, 0.0, 1.0);
    float vFade    = clamp(fragColor.a, 0.0, 1.0);

    float fade = u_fade * vFade;
    float cryo = clamp(u_cryoAmount, 0.0, 1.0);
    vec3 V = normalize(viewPos - v_worldPos);
    vec3 L = dot(u_lightDir, u_lightDir) > 0.000001 ? normalize(u_lightDir) : vec3(0.0, 1.0, 0.0);

    // Ballistic Spray Droplets Pass (0.30 < fragColor.b < 0.70) — Water Drops -> Snow/Ice Motes
    if (fragColor.b > 0.30 && fragColor.b < 0.70) {
        vec2 uv = fragTexCoord - vec2(0.5);
        float taper = mix(mix(1.50, 0.94, clamp(fragTexCoord.y, 0.0, 1.0)), 1.0, cryo);
        float r = length(vec2(uv.x * taper, uv.y)) * 2.0;
        if (r > 1.0) discard;

        float ang = atan(uv.y, uv.x);
        float hexStar = 1.0 - 0.28 * pow(abs(sin(ang * 3.0)), 0.7);
        float effR = mix(r, r / max(hexStar, 0.55), cryo);
        if (effR > 1.0) discard;

        // Crisp surface-tension meniscus edge (never soft/fuzzy like gas)
        float edgeMask = 1.0 - smoothstep(mix(0.80, 0.55, cryo), 1.0, effR);
        float sphereZ = sqrt(max(0.0, 1.0 - r * r));
        vec3 side = normalize(fragNormal);
        vec3 up = cross(side, V);
        vec3 N = normalize((side * (uv.x * taper) + up * uv.y) * 2.0 + V * sphereZ);
        // The spray lane stores the diameter in metres in the green channel.
        vec4 water = ShadeMeshWater(N, V, L, fragColor.g * sphereZ);
        vec3 snow = vec3(0.78, 0.93, 1.0) + 0.35 * calcSpecular(N, L, V, 96.0);
        vec3 dropCol = mix(water.rgb, snow, cryo);
        float alpha = mix(water.a, 0.86, cryo) * edgeMask * fade;
        finalColor = VFX_ResolveBody(dropCol, 1.0, alpha);
        return;
    }

    // Terrain-Conforming Ground Wetness -> Crystalline Hoarfrost Pass (fragColor.b > 0.75)
    if (fragColor.b > 0.75) {
        float wet = clamp(fragTexCoord.x, 0.0, 1.0) * fade;
        float dryNoise = fbm2(v_worldPos.xz * 2.2) * 0.65 + fbm2(v_worldPos.xz * 5.4) * 0.35;
        float wetMask = smoothstep(0.08, 0.58, wet * (0.64 + 0.56 * dryNoise));
        if (wetMask <= 0.005) discard;

        vec3 N = normalize(fragNormal);
        float ndv = clamp(abs(dot(N, V)), 0.0, 1.0);
        float fresnel = 0.02 + 0.98 * pow(1.0 - ndv, 4.0);
        float wetSpec = calcSpecular(N, L, V, 96.0) * 1.15;

        vec3 dampTint = vec3(0.05, 0.04, 0.03);
        vec3 sheenCol = vec3(0.38, 0.60, 0.78) * fresnel * 0.45 + vec3(0.95, 0.96, 0.90) * wetSpec;
        vec3 waterWetCol = dampTint + sheenCol * wetMask;

        float frostNoise = fbm2(v_worldPos.xz * 7.5);
        float frostSparkle = smoothstep(0.68, 0.92, fbm2(v_worldPos.xz * 18.0));
        vec3 frostCol = mix(vec3(0.55, 0.82, 0.95), vec3(0.90, 0.97, 1.0), frostNoise) + vec3(0.35) * frostSparkle;

        vec3 col = mix(waterWetCol, frostCol, cryo);
        float alpha = clamp(wetMask * mix(0.52, 0.74, cryo), 0.0, 0.76);
        finalColor = VFX_ResolveBody(col, 1.0, alpha);
        return;
    }

    float edgeAlpha = orbAlpha > 0.0 ? orbAlpha * smoothstep(0.0, 0.022, columnMetres)
                                     : smoothstep(0.002, 0.075, columnMetres);
    if (edgeAlpha * fade <= 0.004) discard;

    // Debug Render Mode 1: Velocity & Foam
    if (u_renderMode == 1) {
        vec3 velCol = vec3(flowSpd * 0.85, 0.25 + flowSpd * 0.65, 0.55 + orbAlpha * 0.45);
        velCol = mix(velCol, vec3(1.0, 0.98, 0.92), clamp(foam * 0.70, 0.0, 1.0));
        finalColor = VFX_ResolveBody(velCol, 1.0, clamp(edgeAlpha * fade * 0.90, 0.0, 0.92));
        return;
    }

    // Debug Render Mode 2: Heightfield + 3D Manifold Elevation
    if (u_renderMode == 2) {
        vec3 hCol = mix(vec3(0.02, 0.22, 0.55), vec3(0.20, 0.95, 1.0), clamp(depth01 + orbAlpha * 0.45, 0.0, 1.0));
        finalColor = VFX_ResolveBody(hCol, 1.0, clamp(edgeAlpha * fade * 0.90, 0.0, 0.92));
        return;
    }

    vec3 baseN = normalize(fragNormal);
    if (dot(baseN, V) < 0.0) baseN = -baseN;
    vec3 N = LiquidWaterNormal(baseN, v_worldPos, u_time, u_qualityTier, 0.04 * (1.0 - cryo));
    if (dot(N, V) < 0.0) N = -N;
    float ndv = clamp(dot(N, V), 0.0, 1.0);
    float sunLit = clamp(dot(N, L) * 0.5 + 0.5, 0.0, 1.0);
    vec4 water = ShadeMeshWater(N, V, L, columnMetres);

    // Only the solver identifies breaking crests. Match SSF foam breakup
    // in world coordinates so transitions retain the same grain and drift.
    float foamMask = 0.0;
    if (foam > 0.1) {
        float coarse = fbm2(v_worldPos.xz * 3.8 + vec2(u_time * 1.4, -u_time * 1.0));
        float fine = u_qualityTier >= 1
                   ? fbm2(v_worldPos.xz * 8.5 - vec2(u_time * 2.0, u_time * 1.3)) : coarse;
        float pattern = smoothstep(0.38, 0.74, coarse * 0.65 + fine * 0.35);
        foamMask = smoothstep(0.1, 0.92, foam) * (0.18 + 0.60 * pattern);
    }
    vec3 color = mix(water.rgb, mix(u_foamColor, vec3(1.0), 0.2) * (0.86 + 0.14 * sunLit), foamMask);

    // Cryo-Freeze Transition: Crystalline fracture veins + frosted glacial ice sheen
    if (cryo > 0.01) {
        float crackField = abs(fbm2(v_worldPos.xz * 3.2 + v_worldPos.xy * 1.4) - 0.5);
        float iceVeins = 1.0 - smoothstep(0.015, 0.09, crackField);
        vec3 glacialTint = mix(vec3(0.28, 0.68, 0.90), vec3(0.84, 0.95, 1.0), pow(1.0 - ndv, 1.35));
        glacialTint += vec3(0.55, 0.85, 1.0) * iceVeins * 0.55;
        color = mix(color, glacialTint * (0.72 + 0.32 * sunLit), cryo * 0.78);
    }

    float alpha = mix(water.a, 0.88, foamMask);
    alpha = mix(alpha, 0.90, cryo * 0.75);
    finalColor = VFX_ResolveBody(color, 1.0, alpha * edgeAlpha * fade);
}
