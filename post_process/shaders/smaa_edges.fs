#version 330

#ifdef GL_ES
precision highp float;
#endif

// SMAA 1x Pass 1 — Color + Perceptual Luma Edge Detection with Local Contrast Adaptation.
// Output:
//   .r = left vertical discontinuity between (x, y) and (x - 1, y)
//   .g = bottom horizontal discontinuity between (x, y) and (x, y - 1)

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;
uniform vec2 u_texel;

const float SMAA_THRESHOLD = 0.075;
const float SMAA_LOCAL_CONTRAST_ADAPTATION = 2.0;

float SmaaDelta(vec3 a, vec3 b)
{
    vec3 d = abs(a - b);
    float cMax = max(d.r, max(d.g, d.b));
    float lumaD = abs(dot(a - b, vec3(0.299, 0.587, 0.114)));
    return max(cMax, lumaD * 1.15);
}

void main()
{
    vec2 uv = fragTexCoord;
    vec3 cM = textureLod(texture0, uv, 0.0).rgb;
    vec3 cW = textureLod(texture0, uv - vec2(u_texel.x, 0.0), 0.0).rgb;
    vec3 cS = textureLod(texture0, uv - vec2(0.0, u_texel.y), 0.0).rgb;

    float dL = SmaaDelta(cM, cW);
    float dB = SmaaDelta(cM, cS);

    vec2 edges = step(vec2(SMAA_THRESHOLD), vec2(dL, dB));
    if (edges.x + edges.y < 0.5) {
        finalColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    // Local contrast adaptation (2x): reject weak interior ripples adjacent to
    // strong silhouettes so brick, thatch, and foliage micro-contrast stays untouched.
    vec3 cE  = textureLod(texture0, uv + vec2(u_texel.x, 0.0), 0.0).rgb;
    vec3 cN  = textureLod(texture0, uv + vec2(0.0, u_texel.y), 0.0).rgb;
    vec3 cWW = textureLod(texture0, uv - vec2(2.0 * u_texel.x, 0.0), 0.0).rgb;
    vec3 cSS = textureLod(texture0, uv - vec2(0.0, 2.0 * u_texel.y), 0.0).rgb;

    float dR  = SmaaDelta(cM, cE);
    float dT  = SmaaDelta(cM, cN);
    float dLL = SmaaDelta(cW, cWW);
    float dBB = SmaaDelta(cS, cSS);

    float maxDelta = max(max(dL, dB), max(max(dR, dT), max(dLL, dBB)));
    edges *= step(maxDelta, SMAA_LOCAL_CONTRAST_ADAPTATION * vec2(dL, dB));

    finalColor = vec4(edges, 0.0, 1.0);
}
