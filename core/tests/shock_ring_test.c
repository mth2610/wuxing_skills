// Behavioral tests exercise the motion and geometry math used by the renderer.
// Shader integration is checked by linking both stages and rendering SHOCKWAVE.
#include "core/composition/common/shockwave_profile.h"

#include <stdio.h>
#include <string.h>

static int checks;
static int failures;

static void Check(bool condition, const char *message)
{
    ++checks;
    if (!condition) {
        fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}

static bool Has(const char *path, const char *needle)
{
    FILE *file = fopen(path, "r");
    if (!file) return false;
    char line[1024];
    bool found = false;
    while (fgets(line, sizeof(line), file)) {
        if (strstr(line, needle)) {
            found = true;
            break;
        }
    }
    fclose(file);
    return found;
}

static void TestMotion(void)
{
    Check(Shockwave_Front(0.0f, false) == 0.0f && Shockwave_Front(1.0f, false) == 1.0f,
          "release starts at the origin and reaches the target");
    Check(Shockwave_Front(0.0f, true) == 1.0f && Shockwave_Front(1.0f, true) == 0.0f,
          "convergence starts at the target and reaches the origin");

    bool bounded = true, ordered = true, echoesFit = true, finiteLife = true;
    for (int direction = 0; direction < 2; ++direction) {
        bool inward = direction != 0;
        for (int i = 1; i <= 1000; ++i) {
            float t = (float)i / 1000.0f;
            float previous = Shockwave_Front((float)(i - 1) / 1000.0f, inward);
            float front = Shockwave_Front(t, inward);
            float echo = Shockwave_EchoDistance(t, inward);
            float life = Shockwave_Life(t, front, inward);
            finiteLife &= isfinite(life) && life >= 0.0f && life <= 1.0f;
            for (int j = -10; j <= 10; ++j) {
                float lobe = (float)j / 10.0f;
                float r0 = Shockwave_LobedFront(previous, lobe);
                float r1 = Shockwave_LobedFront(front, lobe);
                bounded &= r1 >= 0.0f && r1 <= 1.0f;
                ordered &= inward ? r1 < r0 : r1 > r0;
                float back, ahead;
                float sign = inward ? -1.0f : 1.0f;
                Shockwave_StripBounds(r1, sign, echo + 0.09f, 0.08f, &back, &ahead);
                bounded &= r1 + sign * back >= 0.0f && r1 + sign * ahead >= 0.0f;
                echoesFit &= back <= -fminf(echo, inward ? 2.0f : r1) && ahead >= 0.0f;
            }
        }
    }
    Check(bounded, "all lobes and mesh radii stay in their valid domains");
    Check(ordered, "stationary lobes cannot reverse along the pressure front");
    Check(echoesFit, "the lagged crest lies inside the wake, or clips at the origin");
    Check(Shockwave_SliceCount(nextafterf(1.0f, 2.0f), 96) == 96 &&
          Shockwave_SliceCount(1.0f, 96) == 96 &&
          Shockwave_SliceCount(0.001f, 96) == 5,
          "arc tessellation stays inside the mesh buffers after rounding");
    Check(finiteLife && Shockwave_Life(0, 0, false) == 0 && Shockwave_Life(1, 0, true) == 0,
          "both timelines start and finish without a discontinuity in coverage");
}

static void TestEchoDelaysAndFrontShapes(void)
{
    bool lagsOrdered = true, lagsZeroAtStart = true;
    for (int direction = 0; direction < 2; ++direction) {
        bool inward = direction != 0;
        // Lag is measured from front(0), so it is exactly 0 only at t=0; the
        // shader hides the early band with its own smoothstep(t) gates.
        lagsZeroAtStart &= Shockwave_EchoDistanceDelay(0.0f, inward, 0.28f) == 0.0f &&
                           Shockwave_EchoDistanceDelay(0.0f, inward, 0.42f) == 0.0f;
        for (int i = 0; i <= 200; ++i) {
            float t = (float)i / 200.0f;
            float l1 = Shockwave_EchoDistanceDelay(t, inward, 0.14f);
            float l2 = Shockwave_EchoDistanceDelay(t, inward, 0.28f);
            float l3 = Shockwave_EchoDistanceDelay(t, inward, 0.42f);
            lagsOrdered &= l1 >= 0.0f && l2 >= l1 - 1e-6f && l3 >= l2 - 1e-6f && l3 <= 1.0f;
        }
    }
    Check(lagsOrdered, "longer echo delays never lag less than shorter ones");
    Check(lagsZeroAtStart, "every echo lag is exactly zero at the cast origin");
    Check(fabsf(Shockwave_EchoDistance(0.5f, false) -
                Shockwave_EchoDistanceDelay(0.5f, false, 0.14f)) < 1e-6f,
          "legacy single-echo distance is the 0.14 delay");

    const float faceCentre = cosf(3.1415926535f * 0.125f);
    {
        bool inRange = true, periodic = true;
        for (int i = 0; i <= 720; ++i) {
            float a = (float)i * 0.01f;
            float m = Shockwave_OctagonMul(a);
            inRange &= m >= faceCentre - 1e-6f && m <= 1.0f + 1e-6f;
            periodic &= fabsf(Shockwave_OctagonMul(a + 3.1415926535f * 0.25f) - m) < 1e-5f;
        }
        Check(inRange, "octagon multiplier stays within [cos(PI/8), 1]");
        Check(periodic, "octagon multiplier repeats every sector");
        Check(fabsf(Shockwave_OctagonMul(0.0f) - faceCentre) < 1e-6f &&
              fabsf(Shockwave_OctagonMul(3.1415926535f * 0.125f) - 1.0f) < 1e-6f,
              "octagon face centre is the apothem and the corner is the circumradius");
    }

    bool lotusOk = true, jaggedOk = true;
    for (int i = 0; i <= 720; ++i) {
        float a = (float)i * 0.01f;
        float lotus = Shockwave_FrontShapeMul(2, a, 0.0f, 0.5f);
        float jagged = Shockwave_FrontShapeMul(3, a, 0.37f, 0.5f);
        lotusOk &= lotus > 0.75f && lotus < 1.25f &&
                   fabsf(lotus - Shockwave_FrontShapeMul(2, a + 3.1415926535f * 0.25f, 0.0f, 0.5f)) < 1e-5f;
        jaggedOk &= jagged > 0.5f && jagged < 1.5f;
    }
    Check(lotusOk, "lotus8 front is positive, bounded, and 8-fold periodic");
    Check(jaggedOk, "jagged front stays positive and bounded");
    Check(Shockwave_FrontShapeMul(0, 1.23f, 0.5f, 0.5f) == 1.0f &&
          Shockwave_FrontShapeMul(99, 1.23f, 0.5f, 0.5f) == 1.0f,
          "ROUND and unknown shapes fall back to the legacy lobe (multiplier 1)");
}

static void TestArch(void)
{
    const float width = 0.19f;
    const float step = 0.00003f;
    bool finite = true, bounded = true, derivativeMatches = true;

    for (int i = -550; i <= 250; ++i) {
        float d = (float)i * 0.001f;
        float slope, unused;
        float h = Shockwave_Arch(d, width, &slope);
        float lo = Shockwave_Arch(d - step, width, &unused);
        float hi = Shockwave_Arch(d + step, width, &unused);
        finite &= isfinite(h) && isfinite(slope);
        bounded &= h >= 0.0f && h <= 1.0f;
        derivativeMatches &= fabsf(slope - (hi - lo) / (2.0f * step)) < 0.008f;
    }
    Check(finite && bounded, "the complete arch, including both edges, has finite nonnegative height");
    Check(derivativeMatches, "the normal follows the derivative of the drawn arch");
}

static void TestUnifiedGeometry(void)
{
    bool finiteAll = true;
    for (int m = 0; m < SW_HTML_MESH_COUNT; ++m) {
        float w, h;
        Shockwave_HtmlMeshDefaults(m, &w, &h);
        float arc = (m == SW_HTML_MESH_CRESCENT) ? PI : TAU;
        for (int j = 0; j <= 12; ++j) {
            float v = (float)j / 12.0f;
            for (int i = 0; i <= 24; ++i) {
                float u = (float)i / 24.0f;
                float a = (u - 0.5f) * arc;
                float x, y, z;
                Shockwave_PointOn(m, a, v, w, h, 0.75f, 0.12f, arc, PI, &x, &y, &z);
                finiteAll &= isfinite(x) && isfinite(y) && isfinite(z);
            }
        }
    }
    Check(finiteAll, "all 6 shockwave mesh geometries produce finite coordinates everywhere");

    // Sphere full vs hemisphere dome poles & equator
    {
        float x, y, z;
        Shockwave_PointOn(SW_HTML_MESH_SPHERE, 0.0f, 1.0f, 0.35f, 1.0f, 0.75f, 0.12f, TAU, PI, &x, &y, &z);
        Check(fabsf(y - 1.0f) < 1e-5f && fabsf(x) < 1e-5f && fabsf(z) < 1e-5f,
              "full sphere apex closes at +Y pole");
        Shockwave_PointOn(SW_HTML_MESH_SPHERE, 0.3f, 0.0f, 0.35f, 1.0f, 0.75f, 0.12f, TAU, PI, &x, &y, &z);
        Check(fabsf(y + 1.0f) < 1e-5f && fabsf(x) < 1e-5f && fabsf(z) < 1e-5f,
              "full sphere base closes at -Y pole");
        Shockwave_PointOn(SW_HTML_MESH_SPHERE, 0.0f, 0.0f, 0.35f, 1.0f, 0.75f, 0.12f, TAU, PI * 0.5f, &x, &y, &z);
        Check(fabsf(y) < 1e-5f && fabsf(sqrtf(x * x + z * z) - 1.0f) < 1e-5f,
              "hemisphere dome base lies cleanly on the ground equator");
    }

    // Crescent dual-arc inner circle & closed tips at 180 degrees
    {
        float w = 0.435f, h = 0.082f;
        float xL, yL, zL, xR, yR, zR, xI, yI, zI, xO, yO, zO;
        Shockwave_PointOn(SW_HTML_MESH_CRESCENT, -PI * 0.5f, 0.0f, w, h, 0.75f, 0.12f, PI, PI, &xL, &yL, &zL);
        Shockwave_PointOn(SW_HTML_MESH_CRESCENT,  PI * 0.5f, 0.0f, w, h, 0.75f, 0.12f, PI, PI, &xR, &yR, &zR);
        Shockwave_PointOn(SW_HTML_MESH_CRESCENT,  0.0f,      0.0f, w, h, 0.75f, 0.12f, PI, PI, &xI, &yI, &zI);
        Shockwave_PointOn(SW_HTML_MESH_CRESCENT,  0.0f,      1.0f, w, h, 0.75f, 0.12f, PI, PI, &xO, &yO, &zO);
        Check(fabsf(xL + 1.0f) < 1e-5f && fabsf(zL) < 1e-5f &&
              fabsf(xR - 1.0f) < 1e-5f && fabsf(zR) < 1e-5f,
              "180-degree crescent tips meet at (-1,0,0) and (+1,0,0)");
        Check(fabsf(zI - (1.0f - w)) < 1e-5f && fabsf(zO - 1.0f) < 1e-5f,
              "180-degree crescent inner sag equals 1-width and outer edge equals 1");
    }

    // Truncated cone tip and leading shock front radii
    {
        float x0, y0, z0, x1, y1, z1;
        Shockwave_PointOn(SW_HTML_MESH_CONE, 0.0f, 0.0f, 0.38f, 1.97f, 0.75f, 0.12f, TAU, PI, &x0, &y0, &z0);
        Shockwave_PointOn(SW_HTML_MESH_CONE, 0.0f, 1.0f, 0.38f, 1.97f, 0.75f, 0.12f, TAU, PI, &x1, &y1, &z1);
        Check(fabsf(x0) < 1e-5f && fabsf(z0 - 0.12f) < 1e-5f &&
              fabsf(x1 - 1.97f) < 1e-5f && fabsf(z1 - 0.79f) < 1e-5f,
              "truncated cone travels along +X from tip radius to 0.79 leading lip");
    }

    // Ease curve & intensity envelope boundaries
    Check(Shockwave_RadiusEase(0.0f, SW_STYLE_ORIGINAL) == 0.0f &&
          Shockwave_RadiusEase(1.0f, SW_STYLE_ORIGINAL) == 1.0f &&
          Shockwave_RadiusEase(0.5f, SW_STYLE_ORIGINAL) > Shockwave_RadiusEase(0.5f, SW_STYLE_WIND),
          "radius easing starts at 0, reaches 1, and wind eases softer than jade");
    Check(Shockwave_IntensityEnv(0.0f) == 0.0f && Shockwave_IntensityEnv(1.0f) == 0.0f &&
          Shockwave_IntensityEnv(0.40f) > 0.99f,
          "intensity envelope fades at both ends and peaks cleanly mid-life");
}

static void TestRenderContract(void)
{
    const char *wave = "core/composition/common/vc_shockwave.inl";
    const char *cone = "core/composition/common/vc_martial_shockcone.inl";
    const char *sheetFs = "core/shaders/shockwave_sheet.fs";
    const char *sheetVs = "core/shaders/shockwave_sheet.vs";

    Check(Has(wave, "Shockwave_PointOn(") &&
          Has(wave, "Shockwave_InitNoiseTex") && Has(sheetFs, "uniform sampler2D texture0;"),
          "unified single-pass sheet uses Shockwave_PointOn and periodic noise texture0");
    Check(!Has(wave, "shockwave_ribbon") && !Has(wave, "Shockwave_DrawRibbonPass"),
          "ribbon pass is completely removed from shockwave renderer");
    Check(Has(wave, "VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false") &&
          Has(sheetFs, "VFX_ResolvePremultiplied(bodyCol"),
          "sheet resolves premultiplied coverage + HDR emission with depth writes off");
    Check(Has(sheetVs, "v_unitDir = sw_vs_pointOn(") &&
          !Has(sheetVs, "v_unitDir = vertexNormal;") &&
          Has(sheetFs, "sw_triplanar("),
          "local triplanar dir is reconstructed from (u, v) to avoid rlvk normal rotation");
    Check(Has(wave, "u_echo") && Has(sheetFs, "echo1") && Has(sheetFs, "echo2") &&
          Has(wave, "Shockwave_FrontShapeMul") && Has(wave, "Shockwave_SpawnCrackReveal") &&
          Has(wave, "VFX_ComposeEarthCrackRadial(wave->center"),
          "extra echoes, front shapes, and crack reveal survive in the unified renderer");
    Check(Has(wave, "VFX_SHOCKWAVE_SOLAR_INFERNO") &&
          Has("core/composition/visual_composer.c", "return VFX_SpawnShockwaveEx(center, normal") &&
          Has("scripts/vfx_test_manifest.json", "\"label\": \"SHOCKWAVE\""),
          "legacy shockwave casts and the unified fixture reach the renderer");
    Check(Has(cone, "VFX_MartialShockCone_SpawnCruise") &&
          Has(cone, "VFX_SHOCKCONE_GLIDING") &&
          Has(cone, "VFX_ComposeShockwaveEx(") &&
          Has(cone, "VFX_SpawnShockwaveEx(") &&
          Has(wave, "wave->desc.cruise") &&
          Has(wave, "Shockwave_SetPoolTransform") &&
          Has(wave, "Shockwave_StopPool"),
          "MartialShockCone routes all presets, handles, and cruise flow through unified VFX_Shockwave");
    Check(Has("CMakeLists.txt", "shockwave_sheet.fs") &&
          !Has("CMakeLists.txt", "shockwave_ribbon.fs"),
          "only shockwave_sheet shaders are packaged by CMake");
}

int main(void)
{
    TestMotion();
    TestEchoDelaysAndFrontShapes();
    TestArch();
    TestUnifiedGeometry();
    TestRenderContract();
    printf("Shockwave: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
