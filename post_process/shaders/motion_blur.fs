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
    float speed = length(vel);
    if (speed < max(u_mbParams.y, u_mbParams.z) * 0.65) {
        finalColor = centerCol;
        return;
    }
    vel *= min(1.0, u_mbParams.w / max(speed, 1e-6));

    float centerZ = texture(u_linearDepthTex, uv).r;
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;

    vec3 sum = centerCol.rgb;
    float wSum = 1.0;
    const int HALF_TAPS = 4;

    for (int i = -HALF_TAPS; i <= HALF_TAPS; ++i) {
        if (i == 0) continue;
        float t = (float(i) + jitter * 0.5) / float(HALF_TAPS);
        vec2 suv = clamp(uv + vel * (t * 0.5), vec2(0.001), vec2(0.999));
        float sz = texture(u_linearDepthTex, suv).r;
        float depthOk = 1.0 - smoothstep(0.35, 1.5, abs(sz - centerZ));
        float w = mix(0.25, 1.0, depthOk);
        sum += texture(texture0, suv).rgb * w;
        wSum += w;
    }

    finalColor = vec4(sum / max(wSum, 1e-4), centerCol.a);
}
