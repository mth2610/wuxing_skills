// core headless test — the true 2D narrow-range kernel
// (core/liquid/shaders/liquid_depth_narrow_range.fs).
//
// Every disk must reach off-axis, include every interior texel exactly
// once and stay bounded at close range. The radial weight vanishes at the
// boundary, so an exact-radius tap never needs a fetch.
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { bad++; printf("FAIL: %s\n", #expr); } } while (0)

#define LIQUID_FILTER2D_MAX_RADIUS 10
static int TapCount2D(int requested, int *offAxis)
{
    int radius = requested < LIQUID_FILTER2D_MAX_RADIUS ? requested : LIQUID_FILTER2D_MAX_RADIUS;
    int taps = 1, diagonal = 0;
    for (int y = -radius; y <= radius; ++y)
        for (int x = -radius; x <= radius; ++x) {
            float radial = 1.0f - (float)(x*x + y*y) / (radius*radius);
            if (radial <= 0 || (x == 0 && y == 0)) continue;
            ++taps;
            if (x && y) ++diagonal;
        }
    if (offAxis) *offAxis = diagonal;
    return taps;
}

/* The separable pair, for comparison: two passes of 1 + 2r each. */
static int TapCount1D(int radius) { return 2 * (1 + 2 * radius); }

static char *ReadFile(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *text = (char *)malloc((size_t)n + 1);
    if (!text) { fclose(f); return NULL; }
    size_t got = fread(text, 1, (size_t)n, f);
    text[got] = '\0'; fclose(f); return text;
}

int main(void)
{
    int bad = 0;

    int diagonal = 0;
    int cap = TapCount2D(100, &diagonal);
    CHECK(cap == 305 && diagonal == 268);
    CHECK(TapCount2D(9, NULL) == 249);
    CHECK(TapCount2D(5, NULL) == 69);
    CHECK(TapCount2D(3, NULL) == 25);
    CHECK(cap < 4 * TapCount1D(28));
    for (int r = 10; r <= 100; ++r) CHECK(TapCount2D(r, NULL) == cap);
    printf("      capped disc: %d texels, %d off-axis\n", cap, diagonal);

    char *fs = ReadFile("core/liquid/shaders/liquid_depth_narrow_range.fs");
    char *host = ReadFile("core/liquid/liquid_surface.c");
    CHECK(fs && strstr(fs, "#define LIQUID_FILTER2D_MAX_RADIUS 10"));
    CHECK(fs && strstr(fs, "clamp(u_filterRadius, 3, LIQUID_FILTER2D_MAX_RADIUS)"));
    CHECK(fs && strstr(fs, "for (int y = -radius; y <= radius; ++y)"));
    CHECK(fs && strstr(fs, "int span = int(sqrt(max(0.0, reach * reach - float(y*y)))"));
    CHECK(fs && strstr(fs, "for (int x = -span; x <= span; ++x)"));
    /* Check the row spans against the full disk at fractional projected radii. */
    for (int k = 40; k <= 16 * LIQUID_FILTER2D_MAX_RADIUS; ++k) {
        float reach = k / 16.0f;
        int radius = (int)floorf(reach);
        for (int y = -radius; y <= radius; ++y) {
            int span = (int)(sqrtf(fmaxf(0.0f, reach * reach - y*y)) + 0.0001f);
            for (int x = -radius; x <= radius; ++x) {
                int r2 = x*x + y*y;
                bool inDisk = r2 < reach * reach && r2 > 0;
                bool fetched = abs(x) <= span && 1.0f - r2 / (reach * reach) > 0.0f && r2 != 0;
                CHECK(fetched == inDisk);
            }
        }
    }
    CHECK(fs && strstr(fs, "Bracketed(sL, sR)") && strstr(fs, "Bracketed(sD, sU)"));
    CHECK(fs && strstr(fs, "Bracketed(sDL, sUR)") && strstr(fs, "Bracketed(sDR, sUL)"));
    CHECK(fs && strstr(fs, "radial <= 0.0 || r2 == 0.0"));
    CHECK(fs && strstr(fs, "DepthForMaterial(fragTexCoord + vec2(x, y) * u_texel, material)"));
    CHECK(fs && !strstr(fs, "u_direction"));
    CHECK(host && strstr(host, "GFX_ULTRA ? 10 : tier >= GFX_HIGH ? 9 : tier >= GFX_MED ? 5 : 3"));
    CHECK(host && strstr(host, "iteration + 1 == reconstructionRounds ? s_smoothB : s_smoothA"));
    CHECK(host && strstr(host, "iteration ? s_smoothA.texture : s_capture.texture"));
    CHECK(host && strstr(host, "int radius = iteration ? 4 : filterRadius"));
    free(fs);
    free(host);

    printf(bad ? "liquid_filter_2d: FAIL (%d)\n" : "liquid_filter_2d: PASS\n", bad);
    return bad ? 1 : 0;
}
