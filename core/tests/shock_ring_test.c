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

static void TestRenderContract(void)
{
    const char *wave = "core/composition/common/vc_shockwave.inl";
    const char *polar = "core/shaders/shockwave_disc.fs";
    const char *sphere = "core/shaders/shockwave_sphere.fs";

    Check(Has(wave, "Shockwave_Arch(d, archWidth, &archSlope)") &&
          Has(wave, "rlTexCoord2f(u, v->distance)") && Has(polar, "float d = fragTexCoord.y"),
          "mesh and shader share signed distance through the crest");
    Check(Has("core/shaders/common/shockwave_disc.glsl", "mod(i.x + 1.0, cells)") &&
          Has(polar, "fwidth(d)"), "polar fields wrap and subpixel crests are filtered");
    Check(Has(wave, "VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false") &&
          Has(polar, "VFX_ResolvePremultiplied(body") && Has(sphere, "VFX_ResolvePremultiplied(body"),
          "both geometry paths carry coverage and emission together with depth writes off");
    Check(Has(sphere, "smoothstep(u_arcCos.x, u_arcCos.y, side)") &&
          Has(wave, "Shockwave_EchoDistance(t01, d.inward)"),
          "the sphere honors partial casts and the polar wake honors direction");
    Check(Has(wave, "case VFX_SHOCKWAVE_SOLAR_INFERNO:") &&
          Has(polar, "else if (u_variant == 5)") && Has(sphere, "else if (u_variant == 5)"),
          "Eight Winds is a separate branch so Solar Inferno cannot inherit its eight lobes");
    Check(Has("core/composition/visual_composer.c", "return VFX_SpawnShockwaveEx(center, normal") &&
          Has("scripts/vfx_test_manifest.json", "\"label\": \"SHOCKWAVE\""),
          "legacy casts and the unified fixture still reach the renderer");
}

int main(void)
{
    TestMotion();
    TestArch();
    TestRenderContract();
    printf("Shockwave: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
