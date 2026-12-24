#ifndef WUXING_ENV_CLOUD_SHADOW_GLSL
#define WUXING_ENV_CLOUD_SHADOW_GLSL

// Identical world-space field for grass, substrate, rocks, and trees.
// The sampler is repeat-wrapped, bilinear, tileable low-frequency noise R.
// Only direct diffuse, specular, and transmission receive this multiplier.
uniform vec4 u_cloudUV;          // scale, driftU, driftV, attenuation
uniform vec4 u_cloudShape;       // coverage, softness, planeHeight, detailStrength
uniform vec2 u_cloudProjection;  // sun travel xz / max(-sun.y,0.15)

float Environment_CloudVisibility(sampler2D cloudNoise, vec3 worldPosition) {
    if (u_cloudUV.w <= 0.0) return 1.0;
    vec2 planeXZ = worldPosition.xz - max(u_cloudShape.z - worldPosition.y, 0.0) * u_cloudProjection;
    vec2 uv = planeXZ * u_cloudUV.x - u_cloudUV.yz;
    float field = textureLod(cloudNoise, uv, 0.0).r;
    if (u_cloudShape.w > 0.0) {
        // Integer transforms rotate the finer bands without opening a seam
        // when the CPU wraps the shared wind offset by one UV period.
        vec2 billowUV = mat2(2.0, 1.0, -1.0, 2.0) * uv + vec2(0.31, 0.76);
        vec2 wispUV = mat2(3.0, -4.0, 4.0, 3.0) * uv + vec2(0.67, 0.11);
        float billow = textureLod(cloudNoise, billowUV, 0.0).r;
        float wisp = textureLod(cloudNoise, wispUV, 0.0).r;
        // Preserve the broad light pools, breaking up their edges most.
        float edge = 4.0 * field * (1.0 - field);
        field += u_cloudShape.w * edge * (0.46 * (billow - 0.5) + 0.21 * (wisp - 0.5));
    }
    float threshold = 1.0 - u_cloudShape.x;
    float shadow = smoothstep(threshold - u_cloudShape.y, threshold + u_cloudShape.y, field);
    return 1.0 - u_cloudUV.w * shadow;
}

#endif
