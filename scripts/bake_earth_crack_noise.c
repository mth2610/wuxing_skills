// Rebuild the periodic data texture from the repository root.
// cc -O2 scripts/bake_earth_crack_noise.c -lm -o /tmp/bake_earth_crack_noise
// /tmp/bake_earth_crack_noise | ffmpeg -f rawvideo -pixel_format rgba -video_size 512x512 -i - -frames:v 1 -pred mixed -y assets/textures/earth_crack_noise.png
#include <math.h>
#include <stdio.h>

static float Clamp(float x, float low, float high)
{
    return fminf(high, fmaxf(low, x));
}

static inline unsigned int EarthCrack_Hash(unsigned int x)
{
    x = ((x >> 16) ^ x) * 0x45d9f3b;
    x = ((x >> 16) ^ x) * 0x45d9f3b;
    x = (x >> 16) ^ x;
    return x;
}

// ── Tileable Procedural Rock Noise (512x512 RGBA8, baked once) ──────────────
// R: 5-octave periodic FBM, G: shifted FBM, B: warped Voronoi edge (b - a),
// A: high-frequency periodic micro-grit.
static inline float EarthCrack_TileHash(int ix, int iy, int period, int salt)
{
    int wx = ((ix % period) + period) % period;
    int wy = ((iy % period) + period) % period;
    unsigned int h = EarthCrack_Hash((unsigned int)wx * 73856093u ^
                                     (unsigned int)wy * 19349663u ^
                                     (unsigned int)salt * 83492791u);
    return (float)(h & 0xFFFFu) / 65535.0f;
}

static inline float EarthCrack_TileNoise(float u, float v, int period, int salt)
{
    float px = u * (float)period;
    float py = v * (float)period;
    int ix = (int)floorf(px);
    int iy = (int)floorf(py);
    float fx = px - (float)ix;
    float fy = py - (float)iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    float n00 = EarthCrack_TileHash(ix,     iy,     period, salt);
    float n10 = EarthCrack_TileHash(ix + 1, iy,     period, salt);
    float n01 = EarthCrack_TileHash(ix,     iy + 1, period, salt);
    float n11 = EarthCrack_TileHash(ix + 1, iy + 1, period, salt);
    float nx0 = n00 + (n10 - n00) * fx;
    float nx1 = n01 + (n11 - n01) * fx;
    return nx0 + (nx1 - nx0) * fy;
}

static float EarthCrack_TileFbm(float u, float v, int salt)
{
    float sum = 0.0f;
    float amp = 0.50f;
    int period = 5;
    for (int i = 0; i < 5; i++) {
        sum += amp * EarthCrack_TileNoise(u, v, period, salt + i * 31);
        amp *= 0.52f;
        period *= 2;
    }
    return Clamp(sum, 0.0f, 1.0f);
}

static float EarthCrack_TileVoronoiEdge(float u, float v)
{
    const int n = 14;
    float px = u * (float)n;
    float py = v * (float)n;
    int ix = (int)floorf(px);
    int iy = (int)floorf(py);
    float fx = px - (float)ix;
    float fy = py - (float)iy;
    float a = 8.0f, b = 8.0f;
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            float ox = EarthCrack_TileHash(ix + dx, iy + dy, n, 17);
            float oy = EarthCrack_TileHash(ix + dx, iy + dy, n, 97);
            float rx = (float)dx + ox - fx;
            float ry = (float)dy + oy - fy;
            float d = sqrtf(rx * rx + ry * ry);
            if (d < a) { b = a; a = d; }
            else if (d < b) { b = d; }
        }
    }
    return Clamp(b - a, 0.0f, 1.0f);
}

int main(void)
{
    enum { res = 512 };
    static unsigned char s_ecNoiseRgba[res * res * 4];
    for (int y = 0; y < res; y++) {
        float v = (float)y / (float)res;
        for (int x = 0; x < res; x++) {
            float u = (float)x / (float)res;
            float r = EarthCrack_TileFbm(u, v, 11);
            float g = EarthCrack_TileFbm(u + 0.5f, v + 0.5f, 11);
            float wx = (EarthCrack_TileFbm(u + 0.31f, v + 0.31f, 23) - 0.5f) * 0.06f;
            float wy = (EarthCrack_TileFbm(u + 0.67f, v + 0.67f, 37) - 0.5f) * 0.06f;
            float bv = EarthCrack_TileVoronoiEdge(u + wx, v + wy);
            float a = EarthCrack_TileNoise(u, v, 128, 73);
            int idx = (y * res + x) * 4;
            s_ecNoiseRgba[idx + 0] = (unsigned char)Clamp(r * 255.0f + 0.5f, 0.0f, 255.0f);
            s_ecNoiseRgba[idx + 1] = (unsigned char)Clamp(g * 255.0f + 0.5f, 0.0f, 255.0f);
            s_ecNoiseRgba[idx + 2] = (unsigned char)Clamp(bv * 255.0f + 0.5f, 0.0f, 255.0f);
            s_ecNoiseRgba[idx + 3] = (unsigned char)Clamp(a * 255.0f + 0.5f, 0.0f, 255.0f);
        }
    }
    return fwrite(s_ecNoiseRgba, sizeof(s_ecNoiseRgba), 1, stdout) == 1 ? 0 : 1;
}
