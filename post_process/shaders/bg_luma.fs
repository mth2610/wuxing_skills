#version 330

// Background only, before VFX. RGBA8 output remains linear luma in [0,1].
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform vec2 u_srcTexel;
out vec4 finalColor;

float SafeCompressedLuma(vec3 rgb) {
    if (isnan(rgb.r) || isinf(rgb.r)) rgb.r = 0.0;
    if (isnan(rgb.g) || isinf(rgb.g)) rgb.g = 0.0;
    if (isnan(rgb.b) || isinf(rgb.b)) rgb.b = 0.0;
    float l = dot(clamp(rgb, 0.0, 65000.0), vec3(0.2126, 0.7152, 0.0722));
    return l / (1.0 + 0.25 * l);
}

void main() {
    // 4x4 stratified bilinear taps at offsets -6,-2,2,6 source pixels.
    // The old four taps undersampled a nominal 16x16 footprint severely.
    // This is a sparse approximation, not an exact area filter.
    vec2 halfTexel = clamp(u_srcTexel * 0.5, 0.0, 0.5);
    float sum = 0.0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            vec2 offset = (vec2(float(x), float(y)) * 4.0 - 6.0) * u_srcTexel;
            vec2 uv = clamp(fragTexCoord + offset, halfTexel, 1.0 - halfTexel);
            sum += SafeCompressedLuma(texture(texture0, uv).rgb);
        }
    }
    float avgCompressed = sum * (1.0 / 16.0);
    float luma = avgCompressed / max(1.0 - avgCompressed * 0.25, 0.2);
    finalColor = vec4(vec3(clamp(luma, 0.0, 1.0)), 1.0);
}
