// Rebuild the periodic data texture from the repository root.
// cc -O2 scripts/bake_surface_freeze_noise.c -lm -o /tmp/bake_surface_freeze_noise
// /tmp/bake_surface_freeze_noise | ffmpeg -f rawvideo -pixel_format rgba -video_size 512x512 -i - -frames:v 1 -pred mixed -y assets/textures/surface_freeze_noise.png
#include <math.h>
#include <stdio.h>

static float Clamp(float x, float low, float high)
{
    return fminf(high, fmaxf(low, x));
}

static inline unsigned int SurfaceFreeze_Hash(unsigned int x)
{
    x = ((x >> 16) ^ x) * 0x45d9f3bu;
    x = ((x >> 16) ^ x) * 0x45d9f3bu;
    x = (x >> 16) ^ x;
    return x;
}

static inline float SurfaceFreeze_TileHash(int ix, int iy, int period, int salt)
{
    int wx = ((ix % period) + period) % period;
    int wy = ((iy % period) + period) % period;
    unsigned int h = SurfaceFreeze_Hash((unsigned int)wx * 73856093u ^
                                        (unsigned int)wy * 19349663u ^
                                        (unsigned int)salt * 83492791u);
    return (float)(h & 0xFFFFu) / 65535.0f;
}

static inline float SurfaceFreeze_TileNoise(float u, float v, int period, int salt)
{
    float px = u * (float)period;
    float py = v * (float)period;
    int ix = (int)floorf(px);
    int iy = (int)floorf(py);
    float fx = px - (float)ix;
    float fy = py - (float)iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    float n00 = SurfaceFreeze_TileHash(ix,     iy,     period, salt);
    float n10 = SurfaceFreeze_TileHash(ix + 1, iy,     period, salt);
    float n01 = SurfaceFreeze_TileHash(ix,     iy + 1, period, salt);
    float n11 = SurfaceFreeze_TileHash(ix + 1, iy + 1, period, salt);
    float nx0 = n00 + (n10 - n00) * fx;
    float nx1 = n01 + (n11 - n01) * fx;
    return nx0 + (nx1 - nx0) * fy;
}

static float SurfaceFreeze_TileFbm(float u, float v, int salt, int octaves)
{
    float sum = 0.0f;
    float amp = 0.50f;
    float norm = 0.0f;
    int period = 5;
    for (int i = 0; i < octaves; i++) {
        sum += amp * SurfaceFreeze_TileNoise(u, v, period, salt + i * 37);
        norm += amp;
        amp *= 0.52f;
        period *= 2;
    }
    return Clamp(sum / fmaxf(norm, 1e-4f), 0.0f, 1.0f);
}

// Periodic Voronoi returning crisp polygon edge distance (outEdge) AND
// quantized per-crystal-plate facet height/ID (outCellId).
static void SurfaceFreeze_TileVoronoi(float u, float v, int cells, int salt,
                                      float *outEdge, float *outCellId)
{
    float px = u * (float)cells;
    float py = v * (float)cells;
    int ix = (int)floorf(px);
    int iy = (int)floorf(py);
    float fx = px - (float)ix;
    float fy = py - (float)iy;

    float d1 = 8.0f, d2 = 8.0f;
    float bestId = 0.5f;
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            float ox = 0.14f + 0.72f * SurfaceFreeze_TileHash(ix + dx, iy + dy, cells, salt + 13);
            float oy = 0.14f + 0.72f * SurfaceFreeze_TileHash(ix + dx, iy + dy, cells, salt + 79);
            float rx = (float)dx + ox - fx;
            float ry = (float)dy + oy - fy;
            float d  = sqrtf(rx * rx + ry * ry);
            if (d < d1) {
                d2 = d1;
                d1 = d;
                bestId = SurfaceFreeze_TileHash(ix + dx, iy + dy, cells, salt + 193);
            } else if (d < d2) {
                d2 = d;
            }
        }
    }
    if (outEdge)   *outEdge   = Clamp(d2 - d1, 0.0f, 1.0f);
    if (outCellId) *outCellId = Clamp(bestId, 0.0f, 1.0f);
}

// RGBA stores edge distance, facet height, rime and trapped air.
int main(void)
{
    enum { res = 512 };
    static unsigned char pixels[res * res * 4];
    for (int y = 0; y < res; y++) {
        float v = (float)y / (float)res;
        for (int x = 0; x < res; x++) {
            float u = (float)x / (float)res;

            // Subtle multi-scale domain warp for crooked natural crystal glass edges
            float wx = (SurfaceFreeze_TileFbm(u + 0.19f, v + 0.43f, 29, 4) - 0.5f) * 0.040f;
            float wy = (SurfaceFreeze_TileFbm(u + 0.61f, v + 0.11f, 53, 4) - 0.5f) * 0.040f;

            float vorEdge = 1.0f, cellId = 0.5f;
            SurfaceFreeze_TileVoronoi(u + wx, v + wy, 9, 17, &vorEdge, &cellId);

            float vorFine = 1.0f, fineId = 0.5f;
            SurfaceFreeze_TileVoronoi(u - wy * 0.7f, v + wx * 0.7f, 20, 97, &vorFine, &fineId);
            float combinedEdge = Clamp(fminf(vorEdge, vorFine * 1.45f + 0.07f), 0.0f, 1.0f);
            float facetVal     = Clamp(cellId * 0.74f + fineId * 0.26f, 0.0f, 1.0f);

            // 6-octave lacy crystalline hoarfrost fractal (wispy fern-like frost breakup)
            float fbmA  = SurfaceFreeze_TileFbm(u + wx * 1.4f, v + wy * 1.4f, 109, 6);
            float fbmB  = SurfaceFreeze_TileFbm(u + 0.37f - wy, v + 0.71f + wx, 151, 5);
            float ridge = 1.0f - fabsf(fbmB - 0.5f) * 2.0f;
            float frostLace = Clamp(fbmA * 0.58f + ridge * ridge * 0.42f, 0.0f, 1.0f);

            // Trapped cellular air-bubble clusters + fine frost sparkle grain
            float pocket   = SurfaceFreeze_TileFbm(u + 0.27f, v + 0.83f, 199, 4);
            float bubFine  = SurfaceFreeze_TileNoise(u, v, 64, 263);
            float sparkHi  = SurfaceFreeze_TileNoise(u + 0.13f, v + 0.59f, 128, 211);
            float bubMask  = Clamp(powf(bubFine, 2.8f) * (0.35f + 0.85f * pocket) + powf(sparkHi, 2.6f) * 0.42f, 0.0f, 1.0f);

            int idx = (y * res + x) * 4;
            pixels[idx + 0] = (unsigned char)Clamp(combinedEdge * 255.0f + 0.5f, 0.0f, 255.0f);
            pixels[idx + 1] = (unsigned char)Clamp(facetVal     * 255.0f + 0.5f, 0.0f, 255.0f);
            pixels[idx + 2] = (unsigned char)Clamp(frostLace    * 255.0f + 0.5f, 0.0f, 255.0f);
            pixels[idx + 3] = (unsigned char)Clamp(bubMask      * 255.0f + 0.5f, 0.0f, 255.0f);
        }
    }
    return fwrite(pixels, 1, sizeof pixels, stdout) == sizeof pixels ? 0 : 1;
}
