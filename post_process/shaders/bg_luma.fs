#version 330

// Background only, before VFX. RGBA8 output remains linear luma in [0,1].
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform vec2 u_srcTexel;
uniform vec2 u_dstTexel; // actual destination footprint in source UV
uniform float u_hdrMetering;
out vec4 finalColor;

float SafeCompressedLuma(vec3 rgb) {
    if (isnan(rgb.r) || isinf(rgb.r)) rgb.r = 0.0;
    if (isnan(rgb.g) || isinf(rgb.g)) rgb.g = 0.0;
    if (isnan(rgb.b) || isinf(rgb.b)) rgb.b = 0.0;
    float l = dot(clamp(rgb, 0.0, 65000.0), vec3(0.2126, 0.7152, 0.0722));
    return l / (1.0 + 0.25 * l);
}

void main() {
    // Preserve -6,-2,2,6 pixel offsets at a 16x downsample; use the actual
    // destination footprint for odd sizes. Very small targets need fewer taps.
    vec2 halfTexel = clamp(u_srcTexel * 0.5, 0.0, 0.5);
    vec2 footprint = (u_dstTexel.x > 0.0 && u_dstTexel.y > 0.0)
        ? u_dstTexel : u_srcTexel * 16.0;
    ivec2 n = ivec2(clamp(ceil(footprint / max(u_srcTexel, vec2(1e-8)) * 0.5), 1.0, 4.0));
    vec2 invN = 1.0 / vec2(n);
    float sum = 0.0;
    for (int y = 0; y < 4; ++y) {
        if (y >= n.y) break;
        for (int x = 0; x < 4; ++x) {
            if (x >= n.x) break;
            vec2 offset = ((vec2(float(x), float(y)) + 0.5) * invN - 0.5) * footprint;
            vec2 uv = clamp(fragTexCoord + offset, halfTexel, 1.0 - halfTexel);
            sum += SafeCompressedLuma(texture(texture0, uv).rgb);
        }
    }
    float avgCompressed = sum * invN.x * invN.y;
    float luma = avgCompressed / max(1.0 - avgCompressed * 0.25, 0.2);
    // Keep RGB byte-compatible for effects. The optional alpha meter spans
    // -8 to +3 EV relative to white, bounding both dark holes and sun glints.
    float logMeter = 1.0;
    if (u_hdrMetering > 0.5)
        logMeter = (log2(clamp(luma, 1.0 / 256.0, 8.0)) + 8.0) / 11.0;
    finalColor = vec4(vec3(clamp(luma, 0.0, 1.0)), logMeter);
}
