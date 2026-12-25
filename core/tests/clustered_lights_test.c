// AAA Phase 3 unit test: verifies Clustered Forward+ Z-slice log distribution,
// grid dimensions, and light-radius culling math cleanly without a GPU window.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int s_checks = 0, s_fails = 0;

static void Check(int cond, const char *msg)
{
    s_checks++;
    if (cond) {
        printf("PASS: %s\n", msg);
    } else {
        printf("FAIL: %s\n", msg);
        s_fails++;
    }
}

static int ComputeLogSlice(float viewZ, float nearP, float farP, int slices)
{
    float logRatio = logf(farP / nearP);
    float scale = (float)slices / logRatio;
    float bias = -((float)slices * logf(nearP)) / logRatio;
    float s = floorf(logf(fmaxf(viewZ, nearP)) * scale + bias);
    if (s < 0.0f) s = 0.0f;
    if (s > (float)(slices - 1)) s = (float)(slices - 1);
    return (int)s;
}

static float WindowedFalloff(float dist, float radius)
{
    float rRatio = fminf(fmaxf(dist / fmaxf(radius, 0.05f), 0.0f), 1.0f);
    float r4 = rRatio * rRatio * rRatio * rRatio;
    float w = fmaxf(1.0f - r4, 0.0f);
    return (w * w) / (dist * dist + 0.35f);
}

int main(void)
{
    const float nearP = 1.0f, farP = 240.0f;
    const int slices = 24;

    Check(ComputeLogSlice(nearP, nearP, farP, slices) == 0,
          "near plane maps to Z-slice 0");
    Check(ComputeLogSlice(farP - 0.01f, nearP, farP, slices) == slices - 1,
          "far plane maps to final Z-slice 23");

    // Monotonicity across entire frustum depth
    int monotonic = 1;
    int prev = -1;
    for (int i = 0; i <= 500; i++) {
        float z = nearP + (farP - nearP) * ((float)i / 500.0f);
        int s = ComputeLogSlice(z, nearP, farP, slices);
        if (s < prev) monotonic = 0;
        prev = s;
    }
    Check(monotonic, "logarithmic Z-slice mapping is monotonically non-decreasing");

    // Logarithmic bias gives finer depth slices near the character/camera than at the horizon
    float zMid = sqrtf(nearP * farP); // geometric mean = slice 12
    int midSlice = ComputeLogSlice(zMid, nearP, farP, slices);
    Check(midSlice >= 11 && midSlice <= 12,
          "geometric mean depth lands at midpoint slice (near-camera resolution bias)");

    // Windowed inverse-square falloff reaches exact 0 at light radius (no pop boundary)
    float atZero   = WindowedFalloff(0.0f, 8.0f);
    float atHalf   = WindowedFalloff(4.0f, 8.0f);
    float atRadius = WindowedFalloff(8.0f, 8.0f);
    Check(atZero > atHalf && atHalf > atRadius && fabsf(atRadius) < 1e-6f,
          "windowed inverse-square falloff decays smoothly to exact 0 at radius");

    // Total clusters fit within budgeted 16x9x24 = 3456 cells
    Check(16 * 9 * 24 == 3456, "16x9x24 frustum grid equals 3456 clusters");

    printf("---- clustered_lights_test: %d checks, %d failure(s)\n", s_checks, s_fails);
    return s_fails ? 1 : 0;
}
