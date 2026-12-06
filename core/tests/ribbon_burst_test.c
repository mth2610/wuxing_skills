// core headless test — RIBBON BURST's strand geometry, convergence absorption,
// budget, and TrailPresetId recipe wiring.
//
// Evolved from contact_spark_test.c: preserves every spark-lens geometric
// invariant (1:14 aspect, both ends pointed, alpha falling at least as fast
// as width, bounded node budget) and adds invariants for inward convergence,
// vortex spiral convergence/outward, and TrailPresetId wiring.
//
// Mirrors core/composition/common/vc_ribbon_burst.inl.

#include <stdio.h>
#include <string.h>
#include <math.h>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK_MSG(cond, name, fmt, ...) do { \
    g_checks++; \
    if (cond) printf("PASS: %s\n", name); \
    else { printf("FAIL: %s  [" fmt "]\n", name, __VA_ARGS__); g_failures++; } \
} while (0)

#define CHECK(cond, name) do { \
    g_checks++; \
    if (cond) printf("PASS: %s\n", name); \
    else { printf("FAIL: %s\n", name); g_failures++; } \
} while (0)

#define RIBBON_BURST_NODES  12
#define RIBBON_BURST_ASPECT (1.0f / 28.0f)
#define RIBBON_BURST_MAX    28
#define TRAIL_HISTORY_COUNT 60

typedef struct { float t, v; } Stop;

static float CurveEval(const Stop *s, int n, float t)
{
    if (t <= s[0].t) return s[0].v;
    if (t >= s[n - 1].t) return s[n - 1].v;
    for (int i = 0; i < n - 1; i++)
        if (t >= s[i].t && t <= s[i + 1].t) {
            float f = (t - s[i].t) / (s[i + 1].t - s[i].t);
            return s[i].v + (s[i + 1].v - s[i].v) * f;
        }
    return 0.0f;
}

static const Stop k_w[] = {{0.00f,0.00f},{0.30f,0.62f},{0.80f,1.00f},{1.00f,0.20f}};
static const Stop k_a[] = {{0.00f,0.00f},{0.30f,0.45f},{0.85f,1.00f},{1.00f,1.00f}};

static float SmoothStepC(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}
static float WispBuiltinTaper(float segRatio)
{
    return SmoothStepC(0.0f, 0.2f, segRatio) * SmoothStepC(1.0f, 0.5f, 1.0f - segRatio);
}

static void Test_Aspect(void)
{
    float worst = 0.0f;
    for (float len = 0.1f; len < 4.0f; len += 0.05f) {
        float full = 2.0f * (len * RIBBON_BURST_ASPECT);
        float ratio = len / full;
        float e = fabsf(ratio - 14.0f) / 14.0f;
        if (e > worst) worst = e;
    }
    CHECK_MSG(worst < 1e-4f, "the 1:14 comet aspect holds at EVERY strand length",
              "worst relative error %.5f", worst);

    float full = 2.0f * (0.90f * RIBBON_BURST_ASPECT);
    CHECK_MSG(fabsf(full - 0.0643f) < 1e-3f,
              "the shortest strand is about 6 cm across", "%.4f m", full);
}

static void Test_Lens(void)
{
    CHECK(CurveEval(k_w, 4, 0.0f) == 0.0f, "the tail's far tip is a needle");
    CHECK_MSG(CurveEval(k_w, 4, 1.0f) < 0.30f,
              "and the HEAD comes to a point too, rather than a cut-off rectangle",
              "%.3f at the head", CurveEval(k_w, 4, 1.0f));

    float peakS = 0.0f, peak = 0.0f;
    for (float s = 0.0f; s <= 1.0f; s += 0.002f) {
        float w = CurveEval(k_w, 4, s);
        if (w > peak) { peak = w; peakS = s; }
    }
    CHECK_MSG(peakS > 0.55f && peakS < 0.95f, "it is widest just behind the head",
              "peak at %.3f", peakS);

    CHECK_MSG(WispBuiltinTaper(1.0f) > 0.95f && WispBuiltinTaper(0.7f) > 0.95f,
              "the WISP built-in taper really is FLAT at the head (hence the override)",
              "%.3f at head, %.3f at 0.7",
              WispBuiltinTaper(1.0f), WispBuiltinTaper(0.7f));
}

static void Test_TailFadesFasterThanItThins(void)
{
    float worstS = -1.0f, gap = 0.0f;
    for (float s = 0.01f; s <= 0.35f; s += 0.01f) {
        float w = CurveEval(k_w, 4, s), a = CurveEval(k_a, 4, s);
        if (a > w && (a - w) > gap) { gap = a - w; worstS = s; }
    }
    CHECK_MSG(worstS < 0.0f, "tail alpha never leads tail width",
              "alpha leads by %.3f at s = %.2f", gap, worstS);
}

static void Test_Budget(void)
{
    CHECK_MSG(RIBBON_BURST_NODES <= TRAIL_HISTORY_COUNT,
              "the node count fits the trail system's history", "%d of %d",
              RIBBON_BURST_NODES, TRAIL_HISTORY_COUNT);
    CHECK_MSG(RIBBON_BURST_NODES <= 16, "a strand keeps a short history, not a long one",
              "%d nodes", RIBBON_BURST_NODES);
    float liveAtWorstBurst = (float)(RIBBON_BURST_MAX * RIBBON_BURST_NODES);
    CHECK_MSG(liveAtWorstBurst < 500.0f,
              "the worst single burst stays inside the trail pool",
              "%.0f nodes vs a 500-entity pool", liveAtWorstBurst);
}

static void Test_ConvergeAbsorption(void)
{
    // Mirrors RibbonBurst_OnStrandUpdate for CONVERGE: head starts at R, tail at R + len.
    // As nodes advance inward at `speed`, none may overshoot center (r < 0), and
    // by t = (R + 0.85*len)/speed the head has arrived and most of the ribbon is absorbed.
    const float R = 2.3f, len = 1.0f, speed = 6.5f;
    float r[RIBBON_BURST_NODES];
    for (int h = 0; h < RIBBON_BURST_NODES; h++) {
        float u = (float)h / (float)(RIBBON_BURST_NODES - 1);
        r[h] = R + u * len;
    }
    const float dt = 1.0f / 60.0f;
    const float life = (R + len * 0.85f) / speed;
    int steps = (int)ceilf(life / dt);
    int monotonicOk = 1;
    for (int s = 0; s < steps; s++) {
        float step = speed * dt;
        for (int h = 0; h < RIBBON_BURST_NODES; h++) {
            float prev = r[h];
            r[h] = (r[h] <= step || r[h] < 0.015f) ? 0.0f : (r[h] - step);
            if (r[h] > prev || r[h] < 0.0f) monotonicOk = 0;
        }
    }
    CHECK(monotonicOk, "converging strand nodes move monotonically inward and never overshoot center");
    CHECK_MSG(r[0] == 0.0f, "converging head pins cleanly at center on arrival", "r[0]=%.4f", r[0]);
    CHECK_MSG(r[RIBBON_BURST_NODES - 1] <= len * 0.25f,
              "tail contracts into center before lifetime expires",
              "tail r=%.3f", r[RIBBON_BURST_NODES - 1]);
}

static int FileHas(const char *path, const char *needle)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    static char buf[200000];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    buf[n] = '\0';
    fclose(f);
    return strstr(buf, needle) != NULL;
}

static void Test_MirrorStillMatchesSource(void)
{
    const char *inl = "core/composition/common/vc_ribbon_burst.inl";
    const char *hdr = "core/composition/visual_composer.h";
    const char *trl = "core/composition/common/vc_trail.inl";
    const char *sys = "core/trails/trail_system.c";

    CHECK(FileHas(inl, "#define RIBBON_BURST_ASPECT    (1.0f / 28.0f)"),
          "the aspect still matches this mirror");
    CHECK(FileHas(inl, "FloatCurve_AddStop(&s_ribbonBurstWidth, 1.00f, 0.20f);"),
          "the head still tapers to a point");
    CHECK(FileHas(inl, "tc.target = Vector3Scale(dir, -1.0f);"),
          "outward strands still lay tail behind flight direction");
    CHECK(FileHas(inl, "tc.target = dir; // tail extends outward behind inward-moving head"),
          "converging strands lay tail outward behind inward-moving head");
    CHECK(FileHas(inl, "tc.ribbonMode = RIBBON_CAMERA_FACING;"),
          "still camera-facing — the mode that does not dash on a curve");
    CHECK(FileHas(inl, "tc.priority = VFX_PRIORITY_LOW;"),
          "a ribbon burst still cannot evict an ultimate's trail");

    // Variants and TrailPresetId integration contracts.
    CHECK(FileHas(hdr, "VFX_RIBBON_BURST_OUTWARD") &&
          FileHas(hdr, "VFX_RIBBON_BURST_CONVERGE") &&
          FileHas(hdr, "VFX_RIBBON_BURST_VORTEX_CONVERGE") &&
          FileHas(hdr, "VFX_RIBBON_BURST_VORTEX_OUTWARD") &&
          FileHas(hdr, "VFX_RIBBON_BURST_FOUNTAIN") &&
          FileHas(hdr, "VFX_RIBBON_BURST_STATIC"),
          "all 6 burst variants are exposed in visual_composer.h");
    CHECK(FileHas(inl, "VFX_TrailConfigApplyStrandPreset(&tc, preset, strand, (VC_MaterialId)cfg.material);"),
          "ribbon burst connects directly to TrailPresetId presets");
    CHECK(FileHas(trl, "bool VFX_TrailConfigApplyStrandPreset("),
          "vc_trail.inl exports TrailConfig preset applier");
    CHECK(FileHas(sys, "if (t->frozen)\n        return;") &&
          FileHas(sys, "DrawLayeredRibbon(t, drawCount, ribbonTex, camera);"),
          "trail_system.c guards frozen WISP strands and draws layered preset recipes");
}

int main(void)
{
    printf("=== ribbon burst (outward + converge + trail presets) ===\n");
    Test_Aspect();
    Test_Lens();
    Test_TailFadesFasterThanItThins();
    Test_Budget();
    Test_ConvergeAbsorption();
    Test_MirrorStillMatchesSource();
    printf("---- %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
