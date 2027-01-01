#version 330

#ifdef GL_ES
precision highp float;
#endif

// AAA Phase 2 — Joint Bilateral GTAO + Bent Normal Denoise.
// Filters scalar AO (.r) and octahedral world bent normal (.gb) jointly with
// depth-discontinuity stopping so edges stay razor-sharp.

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;   // Raw GTAO: .r = visibility, .gb = oct bent normal
uniform sampler2D u_depthTex;
uniform vec2 u_texelSize;
uniform float u_contactRadius;

bool ValidDepth(float z) { return z > 0.01 && z < 220.0; }
float SafeAO(float a) { return (a >= 0.0 && a <= 1.0) ? max(a, 0.25) : 1.0; }

vec3 DenoiseOctDecode(vec2 e) {
    vec2 f = e * 2.0 - 1.0;
    vec3 n = vec3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = max(-n.z, 0.0);
    n.x += (n.x >= 0.0) ? -t : t;
    n.y += (n.y >= 0.0) ? -t : t;
    return normalize(n);
}

vec2 DenoiseOctEncode(vec3 n) {
    float l1 = abs(n.x) + abs(n.y) + abs(n.z);
    vec2 p = n.xy / max(l1, 1e-6);
    if (n.z < 0.0) {
        vec2 sgn = vec2(p.x >= 0.0 ? 1.0 : -1.0, p.y >= 0.0 ? 1.0 : -1.0);
        p = (1.0 - abs(p.yx)) * sgn;
    }
    return p * 0.5 + 0.5;
}

void main()
{
    vec2 lo = 0.5 * u_texelSize, hi = 1.0 - lo;
    vec2 uv = clamp((floor(fragTexCoord / u_texelSize) + 0.5) * u_texelSize, lo, hi);
    float z = textureLod(u_depthTex, uv, 0.0).r;
    // Match the horizon pass. Cutting at 64 m created a hard moving band.
    float endDepth = u_contactRadius > 0.0 ? 96.0 : 76.0;
    if (!ValidDepth(z) || z >= endDepth) { finalColor = vec4(1.0, 0.5, 1.0, 1.0); return; }

    vec4 centerTap = textureLod(texture0, uv, 0.0);
    float sumAO = SafeAO(centerTap.r) * 4.0;
    vec3 sumBent = DenoiseOctDecode(centerTap.gb) * 4.0;
    float total = 4.0;

    float tolerance = max(0.10, z * 0.025);
    if (u_contactRadius > 0.0)
        tolerance = min(u_contactRadius, max(0.06, z * 0.009));
    float invTolerance = 1.0 / tolerance;
    const vec2 offsets[4] = vec2[4](vec2(-1, 0), vec2(1, 0), vec2(0, -1), vec2(0, 1));
    for (int i = 0; i < 4; ++i) {
        vec2 q = uv + offsets[i] * u_texelSize;
        if (any(lessThan(q, lo - 0.1 * u_texelSize)) || any(greaterThan(q, hi + 0.1 * u_texelSize))) continue;
        q = clamp(q, lo, hi);
        float d = textureLod(u_depthTex, q, 0.0).r;
        if (!ValidDepth(d)) continue;
        float x = abs(d - z) * invTolerance;
        if (x >= 1.0) continue;
        float w = 1.0 - x * x;
        w = 2.0 * w * w;
        vec4 tap = textureLod(texture0, q, 0.0);
        sumAO += SafeAO(tap.r) * w;
        sumBent += DenoiseOctDecode(tap.gb) * w;
        total += w;
    }
    float ao = clamp(sumAO / total, 0.25, 1.0);
    vec3 bentN = (dot(sumBent, sumBent) > 1e-6) ? normalize(sumBent) : vec3(0.0, 1.0, 0.0);
    finalColor = vec4(ao, DenoiseOctEncode(bentN), 1.0);
}
