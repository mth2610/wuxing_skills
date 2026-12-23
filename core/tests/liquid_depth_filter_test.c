// Check continuous disk weights and screen-space normal reconstruction.
// The filter must not leak across sheets or introduce an axis-aligned crease.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { bad++; printf("FAIL: %s\n", #expr); } } while (0)

static char *ReadFile(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *t = (char *)malloc((size_t)n + 1);
    if (!t) { fclose(f); return NULL; }
    size_t got = fread(t, 1, (size_t)n, f); t[got] = '\0'; fclose(f); return t;
}

static float Weight(float x, float y, float dz, float radius, float kernel)
{
    float radial = fmaxf(0.0f, 1.0f - (x*x + y*y) / (radius * radius));
    float q = dz / fmaxf(2.8f * kernel, 0.001f);
    float w = radial * fmaxf(0.0f, 1.0f - q*q);
    return w*w;
}

static float Slope(float a, float b, float c, float t)
{
    return (t - 0.5f)*a - 2.0f*t*b + (t + 0.5f)*c;
}

int main(void)
{
    int bad = 0;
    // Same Euclidean distance, different orientation. A stride or a
    // separable cross misses at least one of these samples.
    CHECK(Weight(3, 4, .04f, 8, .1f) == Weight(0, -5, -.04f, 8, .1f));
    CHECK(Weight(3, 4, 0, 8, .1f) > Weight(3, 4, .04f, 8, .1f));
    CHECK(Weight(0, 0, 0, 8, .1f) == 1);
    CHECK(Weight(1, 0, .30f, 8, .1f) == 0);
    CHECK(Weight(0, 1, -.30f, 8, .1f) == 0);
    CHECK(Weight(5, 0, 0, 5, .1f) == 0);
    CHECK(Weight(5, 0, 0, 5.0001f, .1f) < 1e-7f);
    // Filtering a plane must preserve its centre and signed slope. A
    // small dome is attenuated even if a pinhole removes the first ring.
    float sum = 0, plane = 0, bump = .03f, bumpWeight = 1;
    for (int y = -8; y <= 8; ++y)
        for (int x = -8; x <= 8; ++x) {
            float dz = .015f*x - .008f*y;
            float w = Weight(x, y, dz, 8, .10f);
            plane += w*dz;
            sum += w;
            if (x*x + y*y > 2) bumpWeight += Weight(x, y, bump, 8, .10f);
        }
    CHECK(sum > 1 && fabsf(plane / sum) < 1e-6f);
    CHECK(bump / bumpWeight < .001f);
    for (int i = -50; i <= 50; ++i)
        CHECK(fabsf(Slope(.01f, .04f, .07f, i * .01f) - .03f) < 1e-6f);
    CHECK(fabsf(Slope(.07f, .21f, .45f, .5f) - Slope(.21f, .45f, .57f, -.5f)) < 1e-6f);

    char *fs = ReadFile("core/liquid/shaders/liquid_depth_narrow_range.fs");
    char *normal = ReadFile("core/liquid/shaders/liquid_surface.fs");
    CHECK(fs && strstr(fs, "2.8 * kernelRadius"));
    CHECK(fs && strstr(fs, "radial * max(0.0, 1.0 - q * q)"));
    CHECK(fs && strstr(fs, "deltaSum += dz * w * w"));
    CHECK(fs && strstr(fs, "weightSum += w * w"));
    CHECK(fs && strstr(fs, "if (raw >= 0.99999) continue;"));
    CHECK(normal && strstr(normal, "heights * vec3(-lo.x, -2.0 * subF.x, hi.x)"));
    CHECK(normal && strstr(normal, "vec3(-lo.y, -2.0 * subF.y, hi.y), heights * wx"));
    CHECK(normal && strstr(normal, "lessThan(abs(dz), vec4(maxJump))"));
    free(normal);
    free(fs);
    printf("liquid_depth_filter: %s\n", bad ? "FAIL" : "PASS");
    return bad != 0;
}
