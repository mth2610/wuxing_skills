#version 330
#ifdef GL_ES
precision highp float;
#endif

in vec2 fragTexCoord;

uniform sampler2D texture0;
uniform vec2 u_texelSize;
uniform float u_karis;
uniform float u_streakEnabled;
uniform float u_streakStrength;
uniform float u_streakAngle;

out vec4 finalColor;

float SafeFloat(float x, float fallback) {
    return (isnan(x) || isinf(x)) ? fallback : x;
}
float Brightness(vec3 c) {
    // Hybrid metric: pure blue/purple fireflies should not escape suppression.
    return mix(max(c.r, max(c.g, c.b)), dot(c, vec3(0.2126, 0.7152, 0.0722)), 0.2);
}
vec3 SafeTap(vec2 uv) {
    vec3 c = textureLod(texture0, uv, 0.0).rgb;
    if (any(isnan(c)) || any(isinf(c))) return vec3(0.0);
    // Bloom targets have already been energy limited by the bright pass.
    return clamp(c, vec3(0.0), vec3(65000.0));
}
float KarisWeight(vec3 c, float spatial, float strength) {
    return spatial / (1.0 + strength * Brightness(c));
}
void AddStreakTap(vec3 c, float spatial, inout vec3 sum, inout float weights) {
    float w = spatial / (1.0 + Brightness(c) * 0.15);
    sum += c * w;
    weights += w;
}

void main() {
    vec2 uv = fragTexCoord;
    vec2 t = u_texelSize;
    if (any(isnan(t)) || any(isinf(t)) || any(lessThanEqual(t, vec2(0.0))))
        t = 1.0 / vec2(textureSize(texture0, 0));

    vec3 e = SafeTap(uv);
    vec3 j = SafeTap(uv + vec2(-t.x,  t.y));
    vec3 k = SafeTap(uv + vec2( t.x,  t.y));
    vec3 l = SafeTap(uv + vec2(-t.x, -t.y));
    vec3 m = SafeTap(uv + vec2( t.x, -t.y));

    vec3 roundCol = e * 0.5 + (j + k + l + m) * 0.125;
    float karis = clamp(SafeFloat(u_karis, 0.0), 0.0, 1.0);
    if (karis > 0.001) {
        // Quality path: normalized 13-tap Jimenez filter. Only the first
        // downsample uses Karis in post_fx.c. Deep mips keep the 5-tap path.
        vec2 t2 = t * 2.0;
        vec3 a = SafeTap(uv + vec2(-t2.x,  t2.y));
        vec3 b = SafeTap(uv + vec2( 0.0,   t2.y));
        vec3 c = SafeTap(uv + vec2( t2.x,  t2.y));
        vec3 d = SafeTap(uv + vec2(-t2.x,  0.0));
        vec3 f = SafeTap(uv + vec2( t2.x,  0.0));
        vec3 g = SafeTap(uv + vec2(-t2.x, -t2.y));
        vec3 h = SafeTap(uv + vec2( 0.0,  -t2.y));
        vec3 i = SafeTap(uv + vec2( t2.x, -t2.y));
        vec3 g0 = (j + k + l + m) * 0.25;
        vec3 g1 = (a + b + d + e) * 0.25;
        vec3 g2 = (b + c + e + f) * 0.25;
        vec3 g3 = (d + e + g + h) * 0.25;
        vec3 g4 = (e + f + h + i) * 0.25;
        float w0 = KarisWeight(g0, 0.5, karis);
        float w1 = KarisWeight(g1, 0.125, karis);
        float w2 = KarisWeight(g2, 0.125, karis);
        float w3 = KarisWeight(g3, 0.125, karis);
        float w4 = KarisWeight(g4, 0.125, karis);
        vec3 filtered = (g0*w0 + g1*w1 + g2*w2 + g3*w3 + g4*w4) /
                        max(w0+w1+w2+w3+w4, 1e-8);
        // Fade in the quality kernel for small strengths, rather than a hard
        // toggle at 0.5. Full-strength look uses the complete 13-tap filter.
        roundCol = mix(roundCol, filtered, smoothstep(0.0, 0.25, karis));
    }

    float streakStrength = clamp(SafeFloat(u_streakStrength, 0.0), 0.0, 1.0);
    if (u_streakEnabled > 0.5 && streakStrength > 0.001) {
        float angle = SafeFloat(u_streakAngle, 0.0);
        vec2 stepUV = vec2(cos(angle), sin(angle)) * (2.5 * t);
        // Symmetric about the center, no perpendicular shift. Reuse e to
        // save one texture fetch. Normalize luminance-weighted Gaussian taps:
        // a uniform field keeps its brightness and hue as strength changes.
        vec3 streak = vec3(0.0);
        float weights = 0.0;
        AddStreakTap(e, 0.22, streak, weights);
        AddStreakTap(SafeTap(uv - stepUV), 0.18, streak, weights);
        AddStreakTap(SafeTap(uv + stepUV), 0.18, streak, weights);
        AddStreakTap(SafeTap(uv - 2.0 * stepUV), 0.13, streak, weights);
        AddStreakTap(SafeTap(uv + 2.0 * stepUV), 0.13, streak, weights);
        AddStreakTap(SafeTap(uv - 3.0 * stepUV), 0.08, streak, weights);
        AddStreakTap(SafeTap(uv + 3.0 * stepUV), 0.08, streak, weights);
        roundCol = mix(roundCol, streak / max(weights, 1e-8), streakStrength);
    }
    finalColor = vec4(roundCol, 1.0);
}
