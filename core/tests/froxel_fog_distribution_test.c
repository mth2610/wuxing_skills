// AAA Phase 6 unit test: verifies 3D Froxel exponential depth slicing,
// round-trip depth<->slice inversion accuracy, and Beer-Lambert transmittance conservation.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int s_checks = 0, s_fails = 0;

static void Check(int cond, const char *msg)
{
    s_checks++;
    if (cond) printf("PASS: %s\n", msg);
    else { printf("FAIL: %s\n", msg); s_fails++; }
}

static float SliceToDepth(float sliceF, float countZ, float nearP, float farP)
{
    return nearP * expf(logf(farP / nearP) * (sliceF / countZ));
}

static float DepthToW(float z, float nearP, float farP)
{
    float logRatio = logf(farP / nearP);
    float w = logf(fmaxf(z, nearP) / nearP) / logRatio;
    if (w < 0.0f) w = 0.0f;
    if (w > 1.0f) w = 1.0f;
    return w;
}

int main(void)
{
    const float nearP = 1.0f, farP = 180.0f;
    const int countZ = 64;

    Check(fabsf(SliceToDepth(0.0f, (float)countZ, nearP, farP) - nearP) < 1e-4f,
          "slice 0 starts at exact near plane");
    Check(fabsf(SliceToDepth((float)countZ, (float)countZ, nearP, farP) - farP) < 1e-3f,
          "final slice ends at exact far plane");

    // Verify slices expand monotonically and concentrate resolution near the player
    int mono = 1;
    float prevDz = 0.0f;
    for (int z = 0; z < countZ; z++) {
        float d0 = SliceToDepth((float)z, (float)countZ, nearP, farP);
        float d1 = SliceToDepth((float)(z + 1), (float)countZ, nearP, farP);
        float dz = d1 - d0;
        if (dz <= prevDz) mono = 0;
        prevDz = dz;
    }
    Check(mono, "exponential froxel slice thickness increases monotonically with distance");
    Check((SliceToDepth(1.0f, (float)countZ, nearP, farP) - nearP) < 0.15f,
          "near froxel slice resolution is sub-15cm for crisp foreground light shafts");

    // Verify exact round-trip depth -> W -> slice -> depth
    float maxErr = 0.0f;
    for (int i = 0; i < countZ; i++) {
        float zMid = SliceToDepth((float)i + 0.5f, (float)countZ, nearP, farP);
        float w = DepthToW(zMid, nearP, farP);
        float zBack = SliceToDepth(w * (float)countZ, (float)countZ, nearP, farP);
        float err = fabsf(zBack - zMid);
        if (err > maxErr) maxErr = err;
    }
    Check(maxErr < 1e-4f, "exponential depth <-> W coordinate round-trip is exact (<1e-4 m)");

    // Verify Beer-Lambert transmittance invariance to slice subdivision
    float sigmaT = 0.025f;
    float accumT = 1.0f;
    for (int z = 0; z < countZ; z++) {
        float dz = SliceToDepth((float)(z + 1), (float)countZ, nearP, farP) -
                   SliceToDepth((float)z, (float)countZ, nearP, farP);
        accumT *= expf(-sigmaT * dz);
    }
    float analyticT = expf(-sigmaT * (farP - nearP));
    Check(fabsf(accumT - analyticT) < 1e-5f,
          "froxel front-to-back Beer-Lambert integration matches analytical transmittance");

    printf("---- froxel_fog_distribution_test: %d checks, %d failure(s)\n", s_checks, s_fails);
    return s_fails ? 1 : 0;
}
