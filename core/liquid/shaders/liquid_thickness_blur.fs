#version 330

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;
uniform vec2 u_texel;
uniform vec2 u_direction;
uniform int u_radius;

/* Separable Gaussian blur for dual-depth thickness (Green, GDC 2010).
 * Symmetric pair folding cuts loop iterations (49 -> radius) and exp() calls
 * in half while preserving exact GLES 3.x constant loop bounds and working
 * identically whether or not R32F hardware linear filtering is available. */
void main() {
    float center = textureLod(texture0, fragTexCoord, 0.0).r;
    int radius = clamp(u_radius, 0, 24);
    if (radius == 0) {
        finalColor = vec4(center, 0.0, 0.0, 1.0);
        return;
    }

    float sum = center;
    float weightSum = 1.0;
    float sigma = max(float(radius) * 0.5, 1.0);
    float invTwoSigmaSq = -0.5 / (sigma * sigma);
    vec2 stepUV = u_direction * u_texel;

    for (int i = 1; i <= 24; i++) {
        if (i > radius) break;
        float fi = float(i);
        float w = exp(fi * fi * invTwoSigmaSq);
        vec2 off = stepUV * fi;
        float tPos = textureLod(texture0, fragTexCoord + off, 0.0).r;
        float tNeg = textureLod(texture0, fragTexCoord - off, 0.0).r;
        sum += (tPos + tNeg) * w;
        weightSum += 2.0 * w;
    }

    finalColor = vec4(sum / weightSum, 0.0, 0.0, 1.0);
}