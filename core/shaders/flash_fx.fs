#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

#ifdef GL_ES
precision highp int;
#endif

flat in vec3 v_radiance;
flat in float v_bend;

uniform int u_kind;
uniform float u_bloomBoost;

float fl_sq(float x) { return x * x; }
float fl_soft(float f) { return exp2(-f * f); }

void main()
{
    vec2 uv = fragTexCoord;
    vec3 c;
    if (u_kind == 0) {
        // Dual crossed optical flare from WebGL2 07_flash.
        vec2 q = abs(uv);
        float dist = length(q);
        vec2 width = fwidth(uv) * vec2(490.0, 319.0);
        vec2 aa = inversesqrt(1.0 + 0.068 * width * width);
        float streak = aa.y * exp2(-q.y * 319.0 * aa.y - q.x * 6.0);
        float crossRay = aa.x * exp2(-q.x * 490.0 * aa.x - q.y * 14.0);
        float fall = exp2(-dist * 9.0) * 0.049 + exp2(-dist * 34.0) * 0.41 + exp2(-dist * 136.0) * 3.0;
        c = v_radiance * (streak * 0.65 + crossRay * 0.81 + fall * vec3(0.56, 1.0, 1.12));
        c *= 1.0 - smoothstep(0.85, 1.0, max(q.x, q.y));
    } else if (u_kind == 1) {
        float d = dot(uv, uv);
        float h = exp2(-d * 8.0) * 0.39 + exp2(-d * 27.0) * 0.54 + exp2(-d * 132.0) * 0.72;
        c = v_radiance * h * (1.0 - smoothstep(0.61, 1.0, d));
    } else {
        float x = uv.x;
        float v = uv.y;
        float value = 0.0;
        if (u_kind == 2) {
            float aa = inversesqrt(1.0 + fl_sq(2.23 * fwidth(v)));
            float line = aa * exp2(-abs(v) * 7.6 * aa);
            float veil = fl_soft(2.42 * v);
            value = (0.90 * line + 0.149 * veil) * exp2(-3.34 * x);
        } else if (u_kind == 4) {
            float w = 0.12 + 0.88 * (1.0 - abs(x * 2.0 - 1.0));
            float aa = inversesqrt(1.0 + fl_sq(1.13 * fwidth(v) / max(0.04, w)));
            value = aa * fl_soft(2.45 * aa * (v - v_bend) / max(0.04, w)) * sin(x * 3.14159265);
        } else {
            float y = v - v_bend * x * (1.0 - x) * 2.5;
            float w = 0.81 - 0.78 * x + 0.16 * sin(3.14159265 * x);
            float edge = abs(y) / max(0.04, w);
            float aa = clamp(0.52 * fwidth(y) / max(0.04, w), 0.025, 1.15);
            float facet = 1.0 - smoothstep(0.71 - aa, 0.71 + aa, edge);
            float cover = inversesqrt(1.0 + fl_sq(aa * 1.78));
            value = cover * (facet * (0.22 + 0.45 * (1.0 - smoothstep(-aa, aa, y))) +
                    fl_soft(edge * 2.82 * cover)) * (1.0 - x);
        }
        c = v_radiance * value * (1.0 - smoothstep(0.77, 1.0, x)) * (1.0 - smoothstep(0.72, 1.0, abs(v)));
    }

    vec3 radiance = max(vec3(0.0), c);
    float peak = max(radiance.r, max(radiance.g, radiance.b));
    if (peak <= 0.0002) discard;

    // Gentle chromatic carrier keeps clashes and heavy bursts legible on bright skies.
    vec3 chroma = radiance / peak;
    vec3 bodyCol = chroma * 0.34;
    float coverage = clamp(1.0 - exp2(-0.55 * peak), 0.0, 0.62);
    float gain = mix(0.80, 1.25, clamp(u_bloomBoost * 0.5, 0.0, 1.0));
    vec3 glow = VFX_TonemapSafeEmission(radiance, gain, 1.0);
    finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, coverage, glow, 1.0, 1.0);
}
