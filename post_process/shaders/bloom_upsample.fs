#version 330
#ifdef GL_ES
precision highp float;
#endif

in vec2 fragTexCoord;

uniform sampler2D texture0;
uniform vec2 u_texelSize;
uniform float u_scatter;

out vec4 finalColor;

vec3 SafeTap(vec2 uv) {
    vec3 c = textureLod(texture0, uv, 0.0).rgb;
    if (any(isnan(c)) || any(isinf(c))) return vec3(0.0);
    return clamp(c, vec3(0.0), vec3(65000.0));
}

void main() {
    // Preserve the caller's BLEND_ALPHA contract: output straight RGB and
    // scatter as alpha. dst = mix(existing fine mip, coarse tent, scatter).
    // Never premultiply here: that would apply scatter twice.
    float scatter = (isnan(u_scatter) || isinf(u_scatter)) ? 0.0 : clamp(u_scatter, 0.0, 1.0);
    vec2 t = u_texelSize;
    if (any(isnan(t)) || any(isinf(t)) || any(lessThanEqual(t, vec2(0.0))))
        t = 1.0 / vec2(textureSize(texture0, 0));
    // 4-tap bilinear tent approximation. Equals the 3x3 discrete tent at
    // source texel centers; fractional coordinates differ, intentionally.
    vec2 h = t * 0.5;
    vec3 tent = (SafeTap(fragTexCoord + vec2(-h.x, -h.y)) +
                 SafeTap(fragTexCoord + vec2( h.x, -h.y)) +
                 SafeTap(fragTexCoord + vec2(-h.x,  h.y)) +
                 SafeTap(fragTexCoord + vec2( h.x,  h.y))) * 0.25;
    finalColor = vec4(tent, scatter);
}
