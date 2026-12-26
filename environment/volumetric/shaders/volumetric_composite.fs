#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D u_volumetricTex;
uniform sampler2D u_fullResDepthTex;
uniform sampler2D u_lowResDepthTex;
uniform vec2 u_lowResTexel;
uniform float u_depthThreshold;
uniform float u_depthFar;

// Match the depth used to end each half-resolution ray. A foreground
// silhouette against sky must reject all sky taps, even at the far plane.
float DepthWeight(float a,float b) {
    float farLimit=u_depthFar>0.0 ? u_depthFar*0.999999 : 999.99;
    bool sa=!(a>0.001)||a>=farLimit, sb=!(b>0.001)||b>=farLimit;
    if (sa || sb) return sa==sb ? 1.0 : 0.0;
    float thresh = max(u_depthThreshold, min(a, b) * 0.14);
    return 1.0 - smoothstep(0.0, max(thresh, 0.001), abs(a - b));
}

// Quadratic B-spline over three texels. Its first derivative is continuous
// across pixel boundaries, and all weights stay positive after depth rejection.
vec3 FogAxisWeights(float d) {
    float lo = 0.5 - d;
    float hi = 0.5 + d;
    return vec3(0.5 * lo * lo, 0.75 - d * d, 0.5 * hi * hi);
}

void main() {
    float depth=textureLod(u_fullResDepthTex,fragTexCoord,0.0).r;
    float farLimit=u_depthFar>0.0 ? u_depthFar*0.999999 : 999.99;
    bool depthSky=!(depth>0.001)||depth>=farLimit;
    ivec2 size=textureSize(texture0,0);
    vec2 pos=fragTexCoord*vec2(size)-0.5;
    ivec2 center = ivec2(floor(pos + 0.5));
    vec2 f = pos - vec2(center);
    vec3 wx = FogAxisWeights(f.x);
    vec3 wy = FogAxisWeights(f.y);
    vec4 sum = vec4(0.0);
    float totalWeight = 0.0;
    vec4 bestSample = vec4(0.0);
    float bestDiff = 1e20;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            ivec2 q = clamp(center + ivec2(x, y), ivec2(0), size - 1);
            vec2 uv = (vec2(q) + 0.5) * u_lowResTexel;
            float sampleDepth = textureLod(u_fullResDepthTex, uv, 0.0).r;
            vec4 tap = texelFetch(texture0, q, 0);
            float weight = wx[x + 1] * wy[y + 1] * DepthWeight(depth, sampleDepth);
            sum += tap * weight;
            totalWeight += weight;
            bool sampleSky=!(sampleDepth>0.001)||sampleDepth>=farLimit;
            if (sampleSky == depthSky) {
                float diff = depthSky ? 0.0 : abs(depth - sampleDepth);
                if (diff < bestDiff) {
                    bestDiff = diff;
                    bestSample = tap;
                }
            }
        }
    }
    // At a rejected sky/foreground silhouette, prefer no fog to bleeding;
    // on grazing distant slopes (same sky/geometry class), use nearest depth tap.
    if (totalWeight > 0.00001) {
        finalColor = sum / totalWeight;
    } else if (bestDiff < 1e19) {
        finalColor = bestSample;
    } else {
        finalColor = vec4(0.0);
    }
}
