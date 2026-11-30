#version 330

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;        // front depth capture (RGBA32F: .r depth, .g coverage, .b slot)
uniform sampler2D u_backDepthTex;  // back depth capture  (R32F: .r depth)
uniform mat4 u_inverseProjection;

/* Analytical 2-MAD depth unprojection (clip.xy = 0, handles both perspective & ortho). */
float ViewDistance(float deviceDepth) {
    float ndcZ = deviceDepth * 2.0 - 1.0;
    float viewZ = u_inverseProjection[2][2] * ndcZ + u_inverseProjection[3][2];
    float viewW = u_inverseProjection[2][3] * ndcZ + u_inverseProjection[3][3];
    float invW = (viewW >= 0.0 ? 1.0 : -1.0) / max(abs(viewW), 1e-7);
    return max(0.0001, -viewZ * invW);
}

/* Dual-depth thickness at half resolution via exact integer 2x2 texelFetch.
 * Bypassing hardware bilinear filtering on u_backDepthTex prevents cleared 0.0
 * background texels from corrupting back-face depths around silhouettes, and
 * aggregating only valid fluid sub-texels preserves thin splashes without flicker. */
void main() {
    ivec2 frontSize = textureSize(texture0, 0);
    ivec2 backSize = textureSize(u_backDepthTex, 0);
    ivec2 maxCoord = min(frontSize, backSize) - ivec2(1);
    ivec2 base = ivec2(floor(fragTexCoord * vec2(frontSize) - 0.5));

    float thicknessSum = 0.0;
    float validCount = 0.0;

    for (int dy = 0; dy <= 1; dy++) {
        for (int dx = 0; dx <= 1; dx++) {
            ivec2 coord = clamp(base + ivec2(dx, dy), ivec2(0), maxCoord);
            vec4 frontSample = texelFetch(texture0, coord, 0);
            float front = frontSample.r;
            if (front >= 0.99999) continue;

            float cov = max(frontSample.g, 0.0);
            float back = texelFetch(u_backDepthTex, coord, 0).r;
            float t;
            if (back <= 0.000001 || back >= 0.99999) {
                /* Preserve thin grazing splats that have valid front coverage. */
                t = cov * 0.008;
            } else {
                float delta = ViewDistance(back) - ViewDistance(front);
                t = max(delta, cov * 0.004);
            }
            thicknessSum += t;
            validCount += 1.0;
        }
    }

    float thickness = (validCount > 0.0) ? (thicknessSum / validCount) : 0.0;
    finalColor = vec4(thickness, 0.0, 0.0, 1.0);
}