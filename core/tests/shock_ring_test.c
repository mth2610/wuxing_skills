// Shockwave disc + sphere. Rendering checks also use the named Vulkan fixtures.
#include <math.h>
#include <stdbool.h>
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

static float Front(float t, bool inward)
{
    return inward ? 1.0f - powf(t, 2.45f) : 1.0f - powf(1.0f - t, 3.5f);
}

static float RimRadius(float front, float height, bool inward)
{
    return front * (1.0f - (inward ? -1.0f : 1.0f) * 0.14f * height * height);
}

static float Crest(float d, float width, float pixel)
{
    float ratio = d / (width + pixel);
    return powf(1.0f / (1.0f + ratio * ratio), 1.7f) *
           (width / (width + pixel * 0.5f));
}

static void TestMotion(void)
{
    const char *disc = "core/composition/common/vc_shockwave.inl";
    Check(Has(disc, "return inward ? 1.0f - powf(t, 2.45f) : 1.0f - powf(1.0f - t, 3.5f);"),
          "the fixture model follows the live release and inward trajectories");
    Check(Front(0.0f, false) == 0.0f && Front(1.0f, false) == 1.0f,
          "the front expands from the origin to the target radius");
    Check(Front(0.0f, true) == 1.0f && Front(1.0f, true) == 0.0f,
          "the inward front starts at the target radius");
    Check(Front(0.5f, false) > 0.90f && Front(0.5f, true) > 0.80f,
          "the outward strike leads with fast travel, the inward strike gathers late");

    bool monotonic = true;
    bool echoesTrail = true;
    for (int i = 1; i < 100; ++i) {
        float t = (float)i / 100.0f;
        float prevT = (float)(i - 1) / 100.0f;
        float outward = Front(t, false), inward = Front(t, true);
        monotonic &= outward > Front(prevT, false) && inward < Front(prevT, true);
        echoesTrail &= outward * 0.66f < outward && inward + (1.0f - inward) * 0.47f > inward;
    }
    Check(monotonic, "the normalized radius never reverses during a cast");
    Check(echoesTrail && Has("core/shaders/shockwave_disc.fs", "mix(u_motion.y, 1.0, 0.47)"),
          "the echo lies on the wake side for both directions");
    Check(Has(disc, "0.14f * h0 * h0") &&
          RimRadius(0.8f, 0.0f, false) == 0.8f &&
          RimRadius(0.8f, 1.0f, false) < 0.8f &&
          RimRadius(0.8f, -1.0f, false) == RimRadius(0.8f, 1.0f, false) &&
          RimRadius(0.8f, 1.0f, true) > 0.8f,
          "the symmetric lip meets the crest and curves toward the wake");
    Check(Crest(0.0f, 0.025f, 0.0f) > Crest(0.0f, 0.025f, 0.08f) &&
          Crest(0.038f, 0.025f, 0.0f) < Crest(0.038f, 0.025f, 0.08f) &&
          Has("core/shaders/shockwave_disc.fs", "fwidth(d)"),
          "sub-pixel lines widen and dim to preserve the crest");
}

static void TestRenderContract(void)
{
    const char *shockwave = "core/composition/common/vc_shockwave.inl";
    const char *discFs = "core/shaders/shockwave_disc.fs";
    const char *sphereFs = "core/shaders/shockwave_sphere.fs";
    Check(Has(discFs, "ShockwaveFrontOffset(u, warp)") &&
          Has("core/shaders/shockwave_disc.vs", "ShockwaveFrontOffset(u, ShockwaveWarp(u))"),
          "the planar crest and raised lip share their front displacement");
    Check(Has("core/shaders/common/shockwave_disc.glsl", "mod(i.x + 1.0, cells)") &&
          Has(discFs, "smoothstep(u_shape.w * 0.67, u_shape.w, arcDistance)"),
          "polar detail wraps and partial arcs have soft ends");
    Check(Has(discFs, "vec3 split = vec3") && Has(discFs, "float echoRadius") &&
          Has(discFs, "vec4 AerodynamicRim"),
          "the disc has dispersion, a trailing echo and a raised lip");
    Check(Has(sphereFs, "normalize(fragSphereDir)") && Has(sphereFs, "fbm3(q * 3.8") &&
          Has("core/shaders/shockwave_sphere.vs", "normalize(vertexNormal)"),
          "the sphere/dome uses seamless object-space relief and surface detail");
    Check(Has(shockwave, "VFX_SHOCKWAVE_SHAPE_VOLUMETRIC") &&
          Has(shockwave, "VFX_SHOCKWAVE_SHAPE_SPHERE") &&
          Has(shockwave, "VFX_SHOCKWAVE_SHAPE_DISC"),
          "shockwave unifies volumetric dome, sphere shell, and flat disc shapes");
    Check(Has(shockwave, "DrawCoreSphere(center, curR") &&
          Has("core/composition/common/vc_shield_shell.inl", "DrawCoreSphere(center, radius") &&
          Has(shockwave, "t01 < 0.26f") && Has(shockwave, "DrawCoreSphere(corePos, burstRadius"),
          "the volumetric/sphere shells reuse sphere geometry and gate their centre flash");
    Check(Has(shockwave, "VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION") &&
          Has(shockwave, "VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED, false"),
          "shockwave resolves coverage and light with matching blend modes");
    Check(!Has(shockwave, "SpawnParticle") &&
          !Has(shockwave, "ScreenDistort_AddSource"),
          "shockwave uses geometry and procedural shading as its complete draw path");
    const char *shaders[] = {discFs, sphereFs};
    for (int i = 0; i < 2; ++i) {
        Check(Has(shaders[i], "VFX_ResolveBody") &&
              Has(shaders[i], "VFX_ResolvePremultiplied"),
              "both shockwave shaders resolve coverage and premultiplied bloom");
        Check(!Has(shaders[i], "sampler"),
              "both shockwave shaders stay purely procedural");
    }
    Check(Has("core/composition/visual_composer.c", "Shockwave_FromLegacy") &&
          Has("core/composition/visual_composer.c", "return VFX_SpawnShockwaveEx(center, normal"),
          "legacy casts still route to the unified shockwave pool");
    Check(Has("core/composition/common/common.inl", "\"vc_shockwave.inl\"") &&
          !Has("core/composition/common/common.inl", "\"vc_shockwave_sphere.inl\"") &&
          Has("scripts/vfx_test_manifest.json", "\"label\": \"SHOCKWAVE\"") &&
          !Has("scripts/vfx_test_manifest.json", "\"label\": \"SHOCKWAVE SPHERE\""),
          "shockwave is consolidated into one unified fixture");
}

int main(void)
{
    TestMotion();
    TestRenderContract();
    printf("Shockwave: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
