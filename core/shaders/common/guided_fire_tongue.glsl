#ifndef GUIDED_FIRE_TONGUE_GLSL
#define GUIDED_FIRE_TONGUE_GLSL

// Guided Fire mode 5. Both standalone and ground flames use particle_lit.fs.
// UV.y runs from base to tip. Return coverage and heat before scene softening.
vec2 GuidedFire_Tongue(sampler2D noiseTex, vec2 uv, float t, float rnd,
                       float age, float distort, float softVal)
{
    float x = (uv.x - 0.5) * 2.0;
    float y = uv.y;

    float w1 = texture(noiseTex, vec2(x * 0.175 + rnd * 1.25, y * 0.225 - t * 0.069)).r - 0.5;
    x += w1 * distort * 2.2 * smoothstep(0.0, 0.8, y);
    float n = texture(noiseTex, vec2(x * 0.41 + rnd * 0.9 + w1 * 0.5, y * 0.275 - t * 0.125 + w1 * 0.25)).r;
    float d = texture(noiseTex, vec2(x * 0.69 + rnd * 0.4 + 1.1, y * 0.5 - t * 0.1625)).r;
    x += (n - 0.5) * distort * 1.3 * y;

    float by = clamp(y * (1.0 / 0.24), 0.0, 1.0);
    float oneMinusBy = 1.0 - by;
    float rb = sqrt(max(1.0 - oneMinusBy * oneMinusBy, 0.0));
    float width = 0.8 * pow(max(1.0 - y, 0.0), 0.8) * rb;
    float field = max(1.0 - abs(x) / max(width, 1e-3), -1.0) * 0.9 +
                  (n - 0.5) * 1.6 * (0.3 + y) + w1 * 0.6 * y + (d - 0.5) * 0.35;

    if (field < -0.4) discard;

    // Unwarped quad-border fade prevents domain-warped noise from clipping at square UV edges
    float edgeMask = smoothstep(0.0, 0.18, uv.x) * (1.0 - smoothstep(0.82, 1.0, uv.x)) *
                     smoothstep(0.0, 0.16, 1.0 - y);
    float fade = smoothstep(0.0, 0.08, age) * (1.0 - smoothstep(0.75, 1.0, age)) *
                 smoothstep(0.0, 0.06, y) * edgeMask;
    float density = smoothstep(0.05, 0.05 + softVal * 0.5, field);
    float glow = smoothstep(-0.4, 0.1, field) * 0.18;
    float mask = clamp(density + glow, 0.0, 1.0) * fade * 0.58;

    float hf = smoothstep(0.05, 0.96, field) * (1.0 - y * 0.72) + (d - 0.5) * 0.36 - age * 0.20;
    float heat = clamp(hf, 0.0, 1.0) * smoothstep(-0.08, 0.45, field);
    return vec2(mask, heat);
}
#endif
