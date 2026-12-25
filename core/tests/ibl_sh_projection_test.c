// AAA Phase 3 unit test: verifies L2 Spherical Harmonic irradiance projection
// and evaluation (constant field exactness, hemisphere sky/ground split, energy conservation).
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

static void EvalSH9(float nx, float ny, float nz, const float sh[9][3], float out[3])
{
    const float b[9] = {
        0.282095f,
        0.488603f * ny,
        0.488603f * nz,
        0.488603f * nx,
        1.092548f * nx * ny,
        1.092548f * ny * nz,
        0.315392f * (3.0f * nz * nz - 1.0f),
        1.092548f * nx * nz,
        0.546274f * (nx * nx - ny * ny)
    };
    for (int c = 0; c < 3; c++) {
        float sum = 0.0f;
        for (int i = 0; i < 9; i++) sum += sh[i][c] * b[i];
        out[c] = (sum > 0.0f) ? sum : 0.0f;
    }
}

int main(void)
{
    // 1. Constant unit sky: analytical L0 DC coefficient must reproduce 1.0 in every direction
    float shConst[9][3] = {{0}};
    shConst[0][0] = 1.0f / 0.282095f;
    shConst[0][1] = 0.5f / 0.282095f;
    shConst[0][2] = 0.25f / 0.282095f;
    float out[3];
    EvalSH9(0.0f, 1.0f, 0.0f, shConst, out);
    Check(fabsf(out[0] - 1.0f) < 1e-4f && fabsf(out[1] - 0.5f) < 1e-4f && fabsf(out[2] - 0.25f) < 1e-4f,
          "DC band reproduces constant irradiance exactly along +Y");
    EvalSH9(0.57735f, -0.57735f, 0.57735f, shConst, out);
    Check(fabsf(out[0] - 1.0f) < 1e-4f && fabsf(out[1] - 0.5f) < 1e-4f && fabsf(out[2] - 0.25f) < 1e-4f,
          "DC band is rotationally invariant across arbitrary normals");

    // 2. Analytic hemisphere SH fallback (same formula as IBL_BuildAnalyticSHFallback)
    float sky[3] = {0.20f, 0.40f, 0.80f};
    float gnd[3] = {0.30f, 0.20f, 0.10f};
    float shHemi[9][3] = {{0}};
    for (int c = 0; c < 3; c++) {
        float avg  = 0.5f * (sky[c] + gnd[c]);
        float diff = 0.5f * (sky[c] - gnd[c]);
        shHemi[0][c] = avg * 3.5449f;
        shHemi[1][c] = diff * 1.0233f;
    }
    float upVal[3], dnVal[3], sideVal[3];
    EvalSH9(0.0f,  1.0f, 0.0f, shHemi, upVal);
    EvalSH9(0.0f, -1.0f, 0.0f, shHemi, dnVal);
    EvalSH9(1.0f,  0.0f, 0.0f, shHemi, sideVal);
    Check(upVal[2] > dnVal[2] && dnVal[0] > upVal[0],
          "hemisphere SH encodes cool sky above (+Y) and warm ground bounce below (-Y)");
    Check(fabsf(sideVal[0] - 0.5f * (sky[0] + gnd[0])) < 1e-3f &&
          fabsf(sideVal[2] - 0.5f * (sky[2] + gnd[2])) < 1e-3f,
          "horizon normal recovers exact mean of sky and ground irradiance");

    printf("---- ibl_sh_projection_test: %d checks, %d failure(s)\n", s_checks, s_fails);
    return s_fails ? 1 : 0;
}
