#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D u_fullResDepthTex;
uniform vec2 u_lowResTexel;
uniform float u_depthThreshold;
uniform float u_depthFar;

// Fast 4-tap (2x2) depth-aware bilinear upsample for smooth, noise-free
// FOG_MODE_HEIGHT output (56% fewer fetches than the 3x3 raymarch denoiser).
float DepthWeight(float a, float b) {
    float farLimit = u_depthFar > 0.0 ? u_depthFar * 0.999999 : 999.99;
    bool sa = !(a > 0.001) || a >= farLimit;
    bool sb = !(b > 0.001) || b >= farLimit;
    if (sa || sb) return sa == sb ? 1.0 : 0.0;
    return 1.0 - smoothstep(0.0, max(u_depthThreshold, 0.001), abs(a - b));
}

void main() {
    float depth = textureLod(u_fullResDepthTex, fragTexCoord, 0.0).r;
    vec2 pos = fragTexCoord / max(u_lowResTexel, vec2(1e-6)) - 0.5;
    ivec2 size = textureSize(texture0, 0);
    ivec2 base = ivec2(floor(pos));
    vec2 f = clamp(pos - vec2(base), 0.0, 1.0);
    float wx[2] = float[2](1.0 - f.x, f.x);
    float wy[2] = float[2](1.0 - f.y, f.y);

    vec4 sum = vec4(0.0);
    float totalWeight = 0.0;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            ivec2 q = clamp(base + ivec2(x, y), ivec2(0), size - 1);
            vec2 uv = (vec2(q) + 0.5) * u_lowResTexel;
            float sampleDepth = textureLod(u_fullResDepthTex, uv, 0.0).r;
            float weight = wx[x] * wy[y] * DepthWeight(depth, sampleDepth);
            sum += texelFetch(texture0, q, 0) * weight;
            totalWeight += weight;
        }
    }
    finalColor = totalWeight > 0.00001 ? sum / totalWeight : vec4(0.0);
}
