// Radius is normalized to the target radius. U is measured in turns.
#ifdef GL_ES
precision highp int;
#endif
uniform vec4 u_motion; // age, front radius, seed, swirl
uniform vec4 u_shape;  // target radius, direction, arc centre, arc half span
uniform int u_variant;

const float SHOCKWAVE_TAU = 6.283185307;

float ShockwavePolar(vec2 p, float cells)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 w = f * f * (3.0 - 2.0 * f);
    float x0 = mod(i.x, cells);
    float x1 = mod(i.x + 1.0, cells);
    return mix(mix(hash2(vec2(x0, i.y)), hash2(vec2(x1, i.y)), w.x),
               mix(hash2(vec2(x0, i.y + 1.0)), hash2(vec2(x1, i.y + 1.0)), w.x), w.y);
}

float ShockwavePfbm(vec2 p, float cells)
{
    return ShockwavePolar(p, cells) * 0.57
         + ShockwavePolar(p * 2.0 + vec2(1.6, 7.8), cells * 2.0) * 0.28
         + ShockwavePolar(p * 4.0 + vec2(4.3, 15.1), cells * 4.0) * 0.15;
}

float ShockwaveWarp(float u)
{
    return ShockwavePfbm(vec2((u + u_motion.w * u_motion.x * 0.18) * 16.0,
                         u_motion.y * 4.5 - u_motion.x * 3.5 + u_motion.z), 16.0);
}

float ShockwaveFrontOffset(float u, float warp)
{
    float a = u * SHOCKWAVE_TAU;
    float t = u_motion.x;
    float offset = 0.0;
    if (u_variant == 0) {
        offset = 0.068 * cos(a * 2.0 + t * 8.0) * (1.0 - t * 0.3);
    } else if (u_variant == 1) {
        offset = (warp - 0.5) * 0.085 + 0.025 * sin(a * 5.0 + t * 3.5);
    } else if (u_variant == 2) {
        offset = 0.055 * cos(a * 3.0 - t * 8.5) + (warp - 0.5) * 0.16;
    } else if (u_variant == 3) {
        offset = pow(abs(sin(a * 15.0 + warp * 2.4)), 9.0) * 0.095 * (1.0 - t * 0.55)
               + pow(abs(cos(a * 7.0 - warp * 1.5)), 5.0) * 0.045;
    } else if (u_variant == 4) {
        float jitter = ShockwavePolar(vec2(u * 36.0 + t * 19.0,
                                     u_motion.z + t * 28.0), 36.0);
        offset = (jitter - 0.5) * 0.087 * (1.0 - t * 0.35);
    } else {
        offset = 0.058 * cos(a * 8.0 + t * 2.2) * (1.0 - t * 0.25);
    }
    return (offset + (warp - 0.5) * 0.042 * (1.0 - t * 0.4))
           * smoothstep(0.018, 0.19, u_motion.y);
}
