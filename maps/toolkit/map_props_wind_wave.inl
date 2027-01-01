// Shared procedural asymmetric wind-gust wave LUT (256x128 RGBA8, 64 m x 48 m wrap).
// Ported from Bach-Lau-Song.html windMap(). Pure transfer filter modulated strictly
// by live Core Wind velocity in shaders (zero motion when sampled Core Wind is zero).
//   R: stalk pressure (fast attack, slow release across 3 unequal fronts)
//   G: delayed tip wave (trails stalk pressure, subtle leeward rebound ripple)
//   B: grazing crest shimmer light
//   A: crosswind curl & leeward eddies
#ifndef MAP_PROPS_WIND_WAVE_INL
#define MAP_PROPS_WIND_WAVE_INL

#include <math.h>
#include <stdlib.h>

#define NATURE_WIND_WAVE_W 256
#define NATURE_WIND_WAVE_H 128

static Texture2D s_natureWindWaveTex = {0};
static bool s_natureWindWaveTried = false;

static inline float NatureWave_Sat(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static inline float NatureWave_Smooth(float a, float b, float x)
{
    float t = NatureWave_Sat((x - a) / (b - a));
    return t * t * (3.0f - 2.0f * t);
}

static inline float NatureWave_FrontProfile(float t)
{
    return NatureWave_Smooth(-7.16f, 0.0f, t) * (1.0f - NatureWave_Smooth(-0.14f, 3.31f, t));
}

static inline float NatureWave_Wrap64(float d)
{
    return d - 64.0f * floorf(d * (1.0f / 64.0f) + 0.5f);
}

static Texture2D Nature_GetWindWaveTexture(void)
{
    if (s_natureWindWaveTex.id != 0 || s_natureWindWaveTried)
        return s_natureWindWaveTex;

    s_natureWindWaveTried = true;
    const int W = NATURE_WIND_WAVE_W;
    const int H = NATURE_WIND_WAVE_H;
    unsigned char *pixels = (unsigned char *)RL_MALLOC((size_t)W * (size_t)H * 4u);
    if (!pixels)
        return s_natureWindWaveTex;

    static const float fronts[3] = {0.0f, 18.5f, 39.7f};
    static const float strength[3] = {1.0f, 0.82f, 0.96f};
    static const float breadth[3] = {1.0f, 1.09f, 1.30f};
    const float twoPiOverH = 6.283185307f / (float)H;
    const float piOver32 = 3.1415926535f / 32.0f;

    for (int j = 0; j < H; j++)
    {
        const float v = ((float)j + 0.5f) * twoPiOverH;
        float centre[3];
        float high[3], crosswind[3];
        for (int i = 0; i < 3; i++)
        {
            const float fi = (float)i;
            crosswind[i] = sinf(v * 4.0f + fi);
            centre[i] = fronts[i]
                + 1.64f * sinf(2.0f * v + fi * 0.77f)
                + 0.88f * sinf(4.0f * v + 1.80f * fi)
                + 0.36f * sinf(7.0f * v + fi * 1.43f)
                + 0.094f * sinf(16.0f * v + fi * 3.40f);
            high[i] = strength[i] * (0.92f + 0.08f * sinf(3.0f * v + 0.4f + fi * 2.4f));
        }

        for (int k = 0; k < W; k++)
        {
            const float u = ((float)k + 0.5f) * 64.0f / (float)W;
            const float f = u * piOver32;
            const float curl = sinf(11.0f * f - 5.0f * v + 0.86f * sinf(4.0f * v + 2.0f * f));
            const float fine = sinf(24.0f * f + 8.0f * v + 1.2f * curl);
            float r = 0.0f, g = 0.0f, b = 0.0f, c = 0.0f;

            for (int i = 0; i < 3; i++)
            {
                const float d = NatureWave_Wrap64(u - centre[i] + 0.168f * curl + 0.067f * fine) / breadth[i];
                if (d > 6.0f || d < -14.0f)
                    continue;
                const float pressure = NatureWave_FrontProfile(d);
                const float lag = NatureWave_FrontProfile(d + 0.92f);
                const float ripple = NatureWave_Smooth(-9.5f, -6.0f, d) * (1.0f - NatureWave_Smooth(-6.0f, -2.0f, d));
                r += high[i] * pressure;
                g += high[i] * lag - 0.095f * ripple;
                b += high[i] * (0.75f * NatureWave_FrontProfile(d + 0.29f)
                              + 0.18f * NatureWave_FrontProfile((d - 0.19f) * 2.5f))
                   - 0.136f * NatureWave_FrontProfile((d - 3.0f) * 1.78f)
                   - 0.10f * ripple;
                c += 0.22f * pressure * crosswind[i] + 0.13f * ripple;
            }

            const size_t p = ((size_t)j * (size_t)W + (size_t)k) * 4u;
            pixels[p + 0] = (unsigned char)lroundf(255.0f * NatureWave_Sat(0.147f + 0.824f * r + 0.049f * curl + 0.017f * fine));
            pixels[p + 1] = (unsigned char)lroundf(255.0f * NatureWave_Sat(0.151f + 0.847f * g + 0.058f * curl + 0.026f * fine));
            pixels[p + 2] = (unsigned char)lroundf(255.0f * NatureWave_Sat(0.200f + 0.880f * b + 0.036f * curl + 0.021f * fine));
            pixels[p + 3] = (unsigned char)lroundf(255.0f * NatureWave_Sat(0.500f + c + 0.205f * curl + 0.090f * fine));
        }
    }

    Image img = {
        .data = pixels,
        .width = W,
        .height = H,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
    };
    s_natureWindWaveTex = LoadTextureFromImage(img);
    RL_FREE(pixels);

    if (s_natureWindWaveTex.id != 0)
    {
        SetTextureFilter(s_natureWindWaveTex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_natureWindWaveTex, TEXTURE_WRAP_REPEAT);
    }
    return s_natureWindWaveTex;
}

#endif
