#version 330

// GPU-only darkening exposure. Keep the original center-weighted log mean.
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform sampler2D u_lumaTex;
uniform vec2 u_lumaSize;
uniform float u_dt;
uniform float u_targetGrey;
uniform float u_minExposure;
uniform float u_speedDown;
uniform float u_speedUp;
uniform vec2 u_meter; // x reads bounded log luminance, y primes on a cut
out vec4 finalColor;

float SafeFloat(float v, float fallback) {
    return (isnan(v) || isinf(v)) ? fallback : v;
}

void main() {
    float prev = texture(texture0, vec2(0.5)).r;
    if (!(prev > 0.0 && prev <= 1.0)) prev = 1.0;
    float minExp = clamp(SafeFloat(u_minExposure, 0.01), 0.01, 1.0);
    bool useLog = u_meter.x > 0.5;
    bool prime = u_meter.y > 0.5;
    // Preserve the authored phase exposure as the camera crosses bright water.
    if (useLog) minExp = max(minExp, 0.58);
    float dt = clamp(SafeFloat(u_dt, 0.0), 0.0, 0.25);
    float grey = clamp(SafeFloat(u_targetGrey, 0.18), 1e-4, 1.0);
    float down = max(SafeFloat(u_speedDown, 0.0), 0.0);
    float up = max(SafeFloat(u_speedUp, 0.0), 0.0);
    float e = clamp(prev, minExp, 1.0);
    if (prime || (dt > 0.0 && (down > 0.0 || up > 0.0))) {
        // No redundant oversampling of very small luma targets after resize (8x8 grid).
        ivec2 n = ivec2(clamp(vec2(SafeFloat(u_lumaSize.x, 1.0),
                                    SafeFloat(u_lumaSize.y, 1.0)), vec2(1.0), vec2(8.0)));
        vec2 invN = 1.0 / vec2(n);
        float log2Sum = 0.0;
        float wSum = 0.0;
        for (int y = 0; y < 8; ++y) {
            if (y >= n.y) break;
            float vy = (float(y) + 0.5) * invN.y;
            float dy = abs(vy - 0.5) * 2.0;
            for (int x = 0; x < 8; ++x) {
                if (x >= n.x) break;
                float vx = (float(x) + 0.5) * invN.x;
                float dx = abs(vx - 0.5) * 2.0;
                float w = (1.0 - smoothstep(0.55, 1.0, max(dx, dy))) * 0.9 + 0.1;
                vec4 sampleLuma = texture(u_lumaTex, vec2(vx, vy));
                float l = useLog ? sampleLuma.a : sampleLuma.r;
                if (isnan(l) || isinf(l)) continue;
                // Half an RGBA8 code value: avoid assigning disproportionate
                // weight to pixels quantized to zero by the luma pass.
                log2Sum += (useLog ? l * 11.0 - 8.0 : log2(clamp(l, 0.5 / 255.0, 1.0))) * w;
                wSum += w;
            }
        }
        if (wSum > 1e-4) {
            float avg = exp2(log2Sum / wSum);
            float target = clamp(grey / max(avg, 1e-4), minExp, 1.0);
            float rate = target < prev ? down : up;
            float x = rate * dt;
            float k = x < 0.001 ? x * (1.0 - 0.5 * x) : 1.0 - exp(-x);
            e = prime ? target : clamp(mix(prev, target, clamp(k, 0.0, 1.0)), minExp, 1.0);
        }
    }
    finalColor = vec4(e, e, e, 1.0);
}
