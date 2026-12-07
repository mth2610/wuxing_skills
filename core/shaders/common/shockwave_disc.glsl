// Periodic polar noise. The two angular samples straddling the seam wrap to
// the same lattice vertices even when an octave is advected during a cast.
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

float ShockwaveBand(float distance, float width, float pixel)
{
    float span = width + pixel;
    float x = distance / span;
    return exp2(-2.5 * x * x) * width / span;
}
