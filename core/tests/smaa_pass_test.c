// Headless contract & math test — Analytical SMAA 1x, calibrated TAA/RCAS, and AA wiring.
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define CHECK(c, n) do { if (c) printf("PASS: %s\n", n); else { printf("FAIL: %s\n", n); failures++; } } while (0)

static int Has(const char *path, const char *needle)
{
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    static char text[262144];
    size_t count = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[count] = '\0';
    return strstr(text, needle) != NULL;
}

typedef struct { float pos, neg; } AreaPair;

static AreaPair IntegrateLinear(float y0, float y1, float width)
{
    if (y0 * y1 >= 0.0f) {
        float a = 0.5f * (y0 + y1) * width;
        return (AreaPair){ a > 0.0f ? a : 0.0f, a < 0.0f ? -a : 0.0f };
    }
    float denom = fabsf(y0) + fabsf(y1);
    if (denom < 1e-5f) denom = 1e-5f;
    float p = y0 > y1 ? y0 : y1;
    float n = (-y0) > (-y1) ? (-y0) : (-y1);
    return (AreaPair){ (0.5f * p * p / denom) * width, (0.5f * n * n / denom) * width };
}

static AreaPair SmaaAreaMirror(float d1, float L, float c1Pos, float c1Neg, float c2Pos, float c2Neg)
{
    float e1 = c1Pos - c1Neg;
    float e2 = c2Pos - c2Neg;
    if (fabsf(e1) < 0.25f && fabsf(e2) < 0.25f) return (AreaPair){0.0f, 0.0f};
    if (e1 * e2 > 0.25f) {
        float halfL = 0.5f * L > 0.5f ? 0.5f * L : 0.5f;
        float sgn = e1 > 0.0f ? 1.0f : -1.0f;
        AreaPair out = {0.0f, 0.0f};
        if (d1 < halfL) {
            float x0 = d1, x1 = (d1 + 1.0f < halfL) ? d1 + 1.0f : halfL;
            AreaPair a = IntegrateLinear(sgn * 0.5f * (1.0f - x0 / halfL),
                                         sgn * 0.5f * (1.0f - x1 / halfL), x1 - x0);
            out.pos += a.pos; out.neg += a.neg;
        }
        if (d1 + 1.0f > halfL) {
            float x0 = d1 > halfL ? d1 : halfL, x1 = d1 + 1.0f;
            AreaPair a = IntegrateLinear(sgn * 0.5f * ((x0 - halfL) / halfL),
                                         sgn * 0.5f * ((x1 - halfL) / halfL), x1 - x0);
            out.pos += a.pos; out.neg += a.neg;
        }
        return out;
    }
    float yL = 0.5f * e1, yR = 0.5f * e2;
    float invL = 1.0f / (L > 1.0f ? L : 1.0f);
    float y0 = yL + (yR - yL) * (d1 * invL);
    float y1 = yL + (yR - yL) * ((d1 + 1.0f) * invL);
    AreaPair a = IntegrateLinear(y0, y1, 1.0f);
    if (L <= 1.01f && e1 * e2 < -0.25f) { a.pos *= 2.4f; a.neg *= 2.4f; }
    if (a.pos > 0.5f) a.pos = 0.5f;
    if (a.neg > 0.5f) a.neg = 0.5f;
    return a;
}

static float Smoothstep(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static float PerceptualRcasGain(float lc, float ln, float ls, float le, float lw, float maxHdr, float sharp)
{
    float pc = sqrtf(lc / (1.0f + lc));
    float pn = sqrtf(ln / (1.0f + ln));
    float ps = sqrtf(ls / (1.0f + ls));
    float pe = sqrtf(le / (1.0f + le));
    float pw = sqrtf(lw / (1.0f + lw));
    float mn4 = fminf(fminf(pn, ps), fminf(pe, pw));
    float mx4 = fmaxf(fmaxf(pn, ps), fmaxf(pe, pw));
    float hitMin = fminf(mn4, pc) / fmaxf(4.0f * mx4, 1e-4f);
    float hitMax = (1.0f - fmaxf(mx4, pc)) / fminf(4.0f * mn4 - 4.0f, -1e-4f);
    float lobe = fmaxf(-hitMin, hitMax);
    float edgeDamp = 1.0f - 0.86f * Smoothstep(0.12f, 0.34f, mx4 - mn4);
    float hdrDamp = 1.0f - Smoothstep(1.35f, 3.0f, maxHdr);
    float darkDamp = Smoothstep(0.03f, 0.10f, pc);
    float limit = -0.110f * sharp * edgeDamp * hdrDamp * darkDamp;
    if (lobe < limit) lobe = limit;
    if (lobe > 0.0f) lobe = 0.0f;
    float pOut = (pc + lobe * (pn + ps + pe + pw)) / fmaxf(1.0f + 4.0f * lobe, 0.30f);
    if (pOut < 0.0f) pOut = 0.0f;
    if (pOut > 0.995f) pOut = 0.995f;
    float lOut = (pOut * pOut) / fmaxf(1.0f - pOut * pOut, 1e-4f);
    float gain = (lc > 1e-5f) ? (lOut / lc) : 1.0f;
    if (gain < 0.84f) gain = 0.84f;
    if (gain > 1.18f) gain = 1.18f;
    return gain;
}

int main(void)
{
    /* 1. Build & shader wiring */
    CHECK(Has("CMakeLists.txt", "post_process/smaa.c") &&
          Has("CMakeLists.txt", "configure_file(post_process/shaders/smaa_edges.fs") &&
          Has("CMakeLists.txt", "configure_file(post_process/shaders/smaa_weights.fs") &&
          Has("CMakeLists.txt", "configure_file(post_process/shaders/smaa_blend.fs"),
          "CMakeLists builds smaa.c and copies all 3 SMAA shaders");
    CHECK(Has("Makefile.Android", "post_process/smaa.c"),
          "Makefile.Android compiles post_process/smaa.c");
    CHECK(Has("post_process/post_fx.c", "SMAA_Init(") &&
          Has("post_process/post_fx.c", "SMAA_Resize(") &&
          Has("post_process/post_fx.c", "SMAA_Resolve(") &&
          Has("post_process/post_fx.c", "SMAA_Shutdown("),
          "PostFX manages full SMAA lifecycle");
    CHECK(Has("main.c", "PostFX_SetSMAAEnabled(s->aaMode == GFX_AA_SMAA)"),
          "main.c wires GFX_AA_SMAA to PostFX_SetSMAAEnabled");
    CHECK(Has("post_process/shaders/post_process.fs", "hitMin") &&
          !Has("post_process/shaders/post_process.fs", "clamp(sharpened, minN, maxN)"),
          "post_process.fs uses ring-free FidelityFX RCAS without peak-canceling [minN, maxN] clamp");
    CHECK(Has("post_process/shaders/taa.fs", "clipReactive") &&
          Has("post_process/shaders/taa.fs", "resampleBlur"),
          "taa.fs includes clip-distance ghost rejection and subpixel resample blur compensation");

    /* 2. Analytical SMAA geometry invariants */
    {
        AreaPair straight = SmaaAreaMirror(3.0f, 8.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        CHECK(straight.pos == 0.0f && straight.neg == 0.0f,
              "SMAA leaves straight non-staircased texture stripes (thatch/brick) 100% untouched");

        AreaPair l0 = SmaaAreaMirror(0.0f, 4.0f, 1.0f, 0.0f, 0.0f, 0.0f);
        AreaPair l3 = SmaaAreaMirror(3.0f, 4.0f, 1.0f, 0.0f, 0.0f, 0.0f);
        CHECK(fabsf(l0.pos - 0.4375f) < 1e-4f && fabsf(l3.pos - 0.0625f) < 1e-4f &&
              l0.neg == 0.0f && l3.neg == 0.0f,
              "SMAA L-shape 1:4 slope matches exact 4x MSAA coverage (7/16..1/16)");

        AreaPair z0 = SmaaAreaMirror(0.0f, 4.0f, 1.0f, 0.0f, 0.0f, 1.0f);
        AreaPair z3 = SmaaAreaMirror(3.0f, 4.0f, 1.0f, 0.0f, 0.0f, 1.0f);
        CHECK(fabsf(z0.pos - 0.375f) < 1e-4f && fabsf(z3.neg - 0.375f) < 1e-4f,
              "SMAA Z-shape diagonal staircase is exact and antisymmetric");

        AreaPair u0 = SmaaAreaMirror(0.0f, 4.0f, 1.0f, 0.0f, 1.0f, 0.0f);
        AreaPair u3 = SmaaAreaMirror(3.0f, 4.0f, 1.0f, 0.0f, 1.0f, 0.0f);
        CHECK(fabsf(u0.pos - 0.375f) < 1e-4f && fabsf(u3.pos - 0.375f) < 1e-4f,
              "SMAA U-shape curved roof arch is symmetric across endpoints");
    }

    /* 3. Perceptual FidelityFX RCAS behavior */
    {
        float flatGain = PerceptualRcasGain(0.30f, 0.30f, 0.30f, 0.30f, 0.30f, 0.30f, 0.52f);
        CHECK(fabsf(flatGain - 1.0f) < 1e-4f,
              "Perceptual RCAS is exact identity on flat surfaces");

        float strawGain = PerceptualRcasGain(0.24f, 0.18f, 0.18f, 0.18f, 0.18f, 0.24f, 0.52f);
        CHECK(strawGain > 1.05f && strawGain <= 1.18f,
              "Perceptual RCAS restores local texture peaks (thatch/grass) cleanly");

        float silGain = PerceptualRcasGain(0.03f, 0.03f, 0.03f, 0.90f, 0.03f, 0.90f, 0.52f);
        CHECK(silGain > 0.92f && silGain <= 1.0f,
              "Perceptual RCAS suppresses dark halo ringing across high-contrast silhouettes");

        float vfxGain = PerceptualRcasGain(3.5f, 1.0f, 1.0f, 1.0f, 1.0f, 3.5f, 0.52f);
        CHECK(fabsf(vfxGain - 1.0f) < 1e-4f,
              "Perceptual RCAS leaves bright HDR emissive VFX (>3.0) 100% untouched");
    }

    return failures ? 1 : 0;
}
