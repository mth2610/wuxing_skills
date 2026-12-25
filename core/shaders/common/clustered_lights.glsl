// ============================================================
// WUXING — Clustered Forward+ Light Evaluation (AAA Phase 3)
// Include AFTER core/shaders/common/pbr_wuxia.glsl.
// Uses graphics SSBO slots 4, 5, 6 (zero collision with particle/trail/meadow 0..3).
// ============================================================

#ifndef WUXIA_CLUSTERED_LIGHTS_GLSL
#define WUXIA_CLUSTERED_LIGHTS_GLSL

uniform float u_clusteredEnabled;
uniform vec4  u_clusterParams;    // x=gridX(16), y=gridY(9), z=zScale, w=zBias
uniform vec2  u_clusterScreenInv; // 1 / sceneResolution

#if !defined(GL_ES) && (defined(VULKAN) || __VERSION__ >= 430)

struct ClusteredGpuLight {
    vec4 posRadius;
    vec4 colorIntensity;
    vec4 dirSpot;
    vec4 extra;
};

struct ClusteredCell {
    uint offset;
    uint count;
};

layout(std430, binding = 4) readonly buffer ClusteredLightBuf { ClusteredGpuLight b_clLights[]; };
layout(std430, binding = 5) readonly buffer ClusteredGridBuf  { ClusteredCell     b_clGrid[];   };
layout(std430, binding = 6) readonly buffer ClusteredIndexBuf { uint              b_clIndices[]; };

float ClusteredLights_WindowedFalloff(float dist, float radius) {
    float invR = 1.0 / max(radius, 0.05);
    float d2 = dist * dist;
    float rRatio = clamp(dist * invR, 0.0, 1.0);
    float r4 = rRatio * rRatio * rRatio * rRatio;
    float window = clamp(1.0 - r4, 0.0, 1.0);
    return (window * window) / (d2 + 0.35);
}

vec3 ClusteredLights_AccumulatePBR(vec3 worldPos, float linearViewZ, vec2 fragXY,
                                   WuxiaMaterial mat, vec3 V, vec3 brdfDFG) {
    if (u_clusteredEnabled < 0.5) return vec3(0.0);

    vec2 uv = clamp(fragXY * u_clusterScreenInv, vec2(0.0), vec2(0.9999));
    uint gx = uint(max(u_clusterParams.x, 1.0));
    uint gy = uint(max(u_clusterParams.y, 1.0));
    uint tileX = min(uint(uv.x * float(gx)), gx - 1u);
    uint tileY = min(uint(uv.y * float(gy)), gy - 1u);
    int  slice = int(clamp(floor(log(max(linearViewZ, 0.05)) * u_clusterParams.z + u_clusterParams.w), 0.0, 23.0));
    uint cellIdx = uint(slice) * (gx * gy) + tileY * gx + tileX;

    uint offset = b_clGrid[cellIdx].offset;
    uint count  = min(b_clGrid[cellIdx].count, 32u);
    vec3 total = vec3(0.0);

    for (uint k = 0u; k < count; ++k) {
        ClusteredGpuLight L = b_clLights[b_clIndices[offset + k]];
        vec3 lightPos = L.posRadius.xyz;
        float radius  = L.posRadius.w;
        float lType   = L.colorIntensity.w;

        // Capsule light: closest point on segment [posRadius.xyz, dirSpot.xyz]
        if (lType > 1.5) {
            vec3 ab = L.dirSpot.xyz - lightPos;
            float abLenSq = max(dot(ab, ab), 1e-6);
            float t = clamp(dot(worldPos - lightPos, ab) / abLenSq, 0.0, 1.0);
            lightPos = lightPos + ab * t;
        }

        vec3 toLight = lightPos - worldPos;
        float dist = length(toLight);
        if (dist >= radius || dist < 1e-4) continue;
        vec3 dir = toLight / dist;

        float atten = ClusteredLights_WindowedFalloff(dist, radius);
        if (lType > 0.5 && lType < 1.5) {
            // Spot light angular falloff
            float cosAng = dot(-dir, normalize(L.dirSpot.xyz));
            float cosOuter = L.dirSpot.w;
            float cosInner = max(L.extra.x, cosOuter + 0.001);
            float spot = clamp((cosAng - cosOuter) / (cosInner - cosOuter), 0.0, 1.0);
            atten *= spot * spot;
        }
        if (atten <= 1e-5) continue;

        total += WuxiaPBR_EvalDirect(mat, V, dir, L.colorIntensity.rgb * atten, brdfDFG);
    }
    return total;
}

#else

vec3 ClusteredLights_AccumulatePBR(vec3 worldPos, float linearViewZ, vec2 fragXY,
                                   WuxiaMaterial mat, vec3 V, vec3 brdfDFG) {
    return vec3(0.0);
}

#endif

#endif // WUXIA_CLUSTERED_LIGHTS_GLSL
