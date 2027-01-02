#version 330
#ifdef GL_ES
precision highp float;
#endif

in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D u_fullResDepthTex;
uniform vec2 u_lowResTexel;
uniform float u_depthThreshold;
uniform float u_depthFar;
uniform float u_aerialEnabled;

#define AERIAL_HAS_DEPTH_FAR
#include "environment/shaders/aerial_perspective_common.glsl"

// Fast 4-tap (2x2) depth-aware bilinear upsample for smooth, noise-free
// FOG_MODE_HEIGHT / temporal volumetric output (56% fewer fetches than 3x3).
float DepthWeight(float a, float b) {
    float farLimit = u_depthFar > 0.0 ? u_depthFar * 0.999999 : 999.99;
    bool sa = !(a > 0.001) || a >= farLimit;
    bool sb = !(b > 0.001) || b >= farLimit;
    if (sa || sb) return sa == sb ? 1.0 : 0.0;
    float thresh = max(u_depthThreshold, min(a, b) * 0.14);
    return 1.0 - smoothstep(0.0, max(thresh, 0.001), abs(a - b));
}

vec4 SampleUpsampledFog(float depth, float farLimit, bool depthSky) {
    vec2 pos = fragTexCoord / max(u_lowResTexel, vec2(1e-6)) - 0.5;
    ivec2 size = textureSize(texture0, 0);
    ivec2 base = ivec2(floor(pos));
    vec2 f = clamp(pos - vec2(base), 0.0, 1.0);

    // Validate all four low-resolution depth samples before using hardware
    // bilinear filtering. Two diagonals alone miss thin foreground edges.
    ivec2 q00 = clamp(base, ivec2(0), size - 1);
    ivec2 q11 = clamp(base + ivec2(1, 1), ivec2(0), size - 1);
    float d00 = textureLod(u_fullResDepthTex, (vec2(q00) + 0.5) * u_lowResTexel, 0.0).r;
    float d11 = textureLod(u_fullResDepthTex, (vec2(q11) + 0.5) * u_lowResTexel, 0.0).r;
    ivec2 q10 = clamp(base + ivec2(1, 0), ivec2(0), size - 1);
    ivec2 q01 = clamp(base + ivec2(0, 1), ivec2(0), size - 1);
    float d10 = textureLod(u_fullResDepthTex, (vec2(q10) + 0.5) * u_lowResTexel, 0.0).r;
    float d01 = textureLod(u_fullResDepthTex, (vec2(q01) + 0.5) * u_lowResTexel, 0.0).r;
    bool s00 = !(d00 > 0.001) || d00 >= farLimit;
    bool s11 = !(d11 > 0.001) || d11 >= farLimit;
    bool s10 = !(d10 > 0.001) || d10 >= farLimit;
    bool s01 = !(d01 > 0.001) || d01 >= farLimit;
    if (s00 == depthSky && s11 == depthSky && s10 == depthSky && s01 == depthSky) {
        if (depthSky) {
            return textureLod(texture0, fragTexCoord, 0.0);
        }
        float smoothTol = max(u_depthThreshold, depth * 0.14) * 0.45;
        if (abs(depth - d00) < smoothTol && abs(depth - d11) < smoothTol &&
            abs(depth - d10) < smoothTol && abs(depth - d01) < smoothTol) {
            return textureLod(texture0, fragTexCoord, 0.0);
        }
    }

    float wx[2] = float[2](1.0 - f.x, f.x);
    float wy[2] = float[2](1.0 - f.y, f.y);

    vec4 sum = vec4(0.0);
    float totalWeight = 0.0;
    vec4 bestSample = vec4(0.0);
    float bestDiff = 1e20;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            ivec2 q = clamp(base + ivec2(x, y), ivec2(0), size - 1);
            float sampleDepth;
            if (x == 0 && y == 0) sampleDepth = d00;
            else if (x == 1 && y == 1) sampleDepth = d11;
            else if (x == 1) sampleDepth = d10;
            else sampleDepth = d01;
            vec4 tap = texelFetch(texture0, q, 0);
            float weight = wx[x] * wy[y] * DepthWeight(depth, sampleDepth);
            sum += tap * weight;
            totalWeight += weight;
            bool sampleSky = !(sampleDepth > 0.001) || sampleDepth >= farLimit;
            if (sampleSky == depthSky) {
                float diff = depthSky ? 0.0 : abs(depth - sampleDepth);
                if (diff < bestDiff) {
                    bestDiff = diff;
                    bestSample = tap;
                }
            }
        }
    }
    if (totalWeight > 0.00001) {
        return sum / totalWeight;
    }
    if (bestDiff < 1e19) {
        return bestSample;
    }
    return vec4(0.0);
}

void main() {
    float depth = textureLod(u_fullResDepthTex, fragTexCoord, 0.0).r;
    float farLimit = u_depthFar > 0.0 ? u_depthFar * 0.999999 : 999.99;
    bool depthSky = !(depth > 0.001) || depth >= farLimit;
    vec4 fog = SampleUpsampledFog(depth, farLimit, depthSky);

    if (u_aerialEnabled > 0.5) {
        vec4 aer = EvalAerialPerspectiveFromDepth(fragTexCoord, depth);
        // Algebraically exact premultiplied-alpha composition of Fog (over) Aerial (over) Scene:
        // out = (F.rgb + A.rgb * (1 - F.a)) + C_scene * (1 - A.a) * (1 - F.a)
        finalColor = vec4(fog.rgb + aer.rgb * (1.0 - fog.a), aer.a + fog.a - aer.a * fog.a);
    } else {
        finalColor = fog;
    }
}
