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

uniform sampler2D texture0; // scene colour supplied by the draw batch
uniform sampler2D u_sceneDepthTex;
uniform int u_snapshotMode; // 0 alpha fallback, 1 colour, 2 colour and current linear depth
uniform mat4 u_worldFromShaderSpace;

vec4 ShadeMeshWater(vec3 N, vec3 V, vec3 L, float columnMetres, bool refractScene) {
    LiquidWaterLight water = LiquidWaterShade(N, V, L, u_sunColor, u_skyAmbient, u_groundAmbient,
        u_deepColor, u_crestColor, u_foamColor, columnMetres,
        u_waterOptics.x, u_waterOptics.y, u_waterOptics.z);
    // Draw after the opaque scene snapshot. Use its full RGB transmission,
    // keeping edge coverage and lifetime fade separate from absorption.
    if (refractScene && u_snapshotMode > 0) {
        vec2 texel = 1.0 / vec2(textureSize(texture0, 0));
        vec2 uv = gl_FragCoord.xy * texel;
        vec2 sampleUV = uv;
        if (u_snapshotMode == 2) {
            mat3 toView = transpose(mat3(u_worldFromShaderSpace));
            float path = columnMetres / max(dot(N, V), 0.22);
            vec2 offset = LiquidRefractOffset(toView * V, toView * N, u_waterOptics.x, path, texel);
            vec2 candidate = clamp(uv + offset, texel, vec2(1.0) - texel);
            float z = textureLod(u_sceneDepthTex, candidate, 0.0).r;
            float viewDepth = (toView * (viewPos - v_worldPos)).z;
            if (z > viewDepth + 0.002) sampleUV = candidate;
        }
        vec3 scene = textureLod(texture0, sampleUV, 0.0).rgb;
        return vec4(water.radiance + water.transmission * scene, 1.0);
    }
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

        float effR = r;
        if (cryo > 0.0) {
            float ang = atan(uv.y, uv.x);
            float hexStar = 1.0 - 0.28 * pow(abs(sin(ang * 3.0)), 0.7);
            effR = mix(r, r / max(hexStar, 0.55), cryo);
            if (effR > 1.0) discard;
        }

        // Crisp surface-tension meniscus edge (never soft/fuzzy like gas)
        float edgeMask = 1.0 - smoothstep(mix(0.80, 0.55, cryo), 1.0, effR);
        float sphereZ = sqrt(max(0.0, 1.0 - r * r));
        vec3 side = normalize(fragNormal);
        vec3 up = cross(side, V);
        vec3 N = normalize((side * (uv.x * taper) + up * uv.y) * 2.0 + V * sphereZ);
        // The spray lane stores the diameter in metres in the green channel.
        // Spray overlaps the sheet drawn after the snapshot. Blend its residual
        // transmission over that sheet so drops cannot punch through to the sky.
        vec4 water = ShadeMeshWater(N, V, L, fragColor.g * sphereZ, false);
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

        vec3 col = waterWetCol;
        if (cryo > 0.0) {
            float frostNoise = fbm2(v_worldPos.xz * 7.5);
            float frostSparkle = smoothstep(0.68, 0.92, fbm2(v_worldPos.xz * 18.0));
            vec3 frostCol = mix(vec3(0.55, 0.82, 0.95), vec3(0.90, 0.97, 1.0), frostNoise);
            col = mix(col, frostCol + vec3(0.35) * frostSparkle, cryo);
        }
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
    // A snapshot already contains the background. Resolve a closed sphere
    // once at the front surface with the full chord, as in mesh and SSF.
    if (fragColor.b > 0.20 && u_snapshotMode > 0) {
        float facing = dot(baseN, V);
        if (facing < 0.0) discard;
        columnMetres *= 2.0 * max(0.12, facing);
    }
    if (dot(baseN, V) < 0.0) baseN = -baseN;
    vec3 N = LiquidWaterNormal(baseN, v_worldPos, u_time, u_qualityTier, 0.080 * (1.0 - cryo));
    if (dot(N, V) < 0.0) N = -N;
    float ndv = clamp(dot(N, V), 0.0, 1.0);
    float sunLit = clamp(dot(N, L) * 0.5 + 0.5, 0.0, 1.0);
    vec4 water = ShadeMeshWater(N, V, L, columnMetres, true);

    // Only the solver identifies breaking crests. Match SSF foam breakup
    // in world coordinates so transitions retain the same grain and drift.
    float foamMask = 0.0;
    if (foam > 0.1) {
        float pattern = LiquidFoamPattern(v_worldPos, u_time, u_qualityTier);
        float breaking = max(smoothstep(0.08, 0.66, 1.0 - abs(baseN.y)), orbAlpha);
        foamMask = smoothstep(0.1, 0.92, foam) * (0.04 + 0.72 * pattern) * mix(0.20, 1.0, breaking);
    }
    vec3 color = mix(water.rgb, LiquidFoamColor(u_foamColor, dot(N, L)), foamMask);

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
