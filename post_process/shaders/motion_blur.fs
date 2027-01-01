#version 330

// AAA Phase 7 — Depth-Aware Reconstruction Motion Blur.
// Uses per-pixel G-Buffer motion vectors + soft depth comparison so fast limbs/dashes
// blur smoothly without smearing foreground silhouettes onto static backdrops.

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
uniform sampler2D u_velocityTex;
uniform sampler2D u_linearDepthTex;
uniform vec4 u_mbParams; // x=strength, y=invW, z=invH, w=maxUvSpan

out vec4 finalColor;

void main() {
    vec2 uv = fragTexCoord;
    vec4 centerCol = texture(texture0, uv);
    vec2 vel = texture(u_velocityTex, uv).rg * u_mbParams.x;
    if (any(isnan(vel)) || any(isinf(vel))) { finalColor = centerCol; return; }
    vec2 invSize = max(u_mbParams.yz, vec2(1e-7));
    float speed = length(vel);
    vel *= min(1.0, u_mbParams.w / max(speed, 1e-6));
    float pixels = length(vel / invSize);
    if (pixels < 0.65) { finalColor = centerCol; return; }
    float centerZ = textureLod(u_linearDepthTex, uv, 0.0).r;
    if (!(centerZ > 0.0) || isinf(centerZ)) { finalColor = centerCol; return; }
    ivec2 size = textureSize(texture0, 0);
    ivec2 center = clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1);
    float tolerance = clamp(centerZ * 0.015, 0.06, 0.50);
    // Short spans use 2 or 4 neighbors. Symmetric pairs keep the blur centered.
    int pairs = pixels <= 2.0 ? 1 : (pixels <= 6.0 ? 2 : 4);
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;
    vec2 stepPx = (vel / invSize) * (0.5 / float(pairs));
    float phase = jitter * 0.40 * smoothstep(2.0, 8.0, pixels);
    if (pairs == 1) stepPx /= max(abs(stepPx.x), abs(stepPx.y));
    vec3 sum = centerCol.rgb;
    float wSum = 1.0;
    for (int i = 1; i <= 4; ++i) {
        if (i > pairs) break;
        ivec2 d = ivec2(round(stepPx * (float(i) + phase)));
        for (int j = 0; j < 2; ++j) {
            // Use the depth at the exact color texel. A bilinear footprint
            // can straddle two surfaces even when point depth passes.
            ivec2 p = clamp(center + (j == 0 ? d : -d), ivec2(0), size - 1);
            vec2 q = (vec2(p) + 0.5) * invSize;
            float z = textureLod(u_linearDepthTex, q, 0.0).r;
            float dz = abs(z - centerZ);
            if (!(z > 0.0 && dz < 3.0 * tolerance)) continue;
            float w = 1.0 - smoothstep(tolerance, 3.0 * tolerance, dz);
            sum += texelFetch(texture0, p, 0).rgb * w;
            wSum += w;
        }
    }
    finalColor = vec4(mix(centerCol.rgb, sum / wSum, smoothstep(0.65, 1.5, pixels)), centerCol.a);
}
