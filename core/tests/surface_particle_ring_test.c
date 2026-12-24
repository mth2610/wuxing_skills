// Headless contract — generalized 3D particle ring stays multi-texture, orientation-safe, and backward-compatible.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(c, n) do { if (c) printf("PASS: %s\n", n); else { printf("FAIL: %s\n", n); failures++; } } while (0)

static int Has(const char *path, const char *needle)
{
    FILE *f = fopen(path, "rb");
    long sz;
    char *text;
    size_t n;
    int found;
    if (!f) return 0;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 0; }
    sz = ftell(f);
    if (sz < 0) { fclose(f); return 0; }
    rewind(f);
    text = (char *)malloc((size_t)sz + 1);
    if (!text) { fclose(f); return 0; }
    n = fread(text, 1, (size_t)sz, f);
    fclose(f);
    text[n] = '\0';
    found = strstr(text, needle) != NULL;
    free(text);
    return found;
}

int main(void)
{
    const char *src = "core/composition/common/vc_surface_particle_ring.inl";
    const char *api = "core/composition/visual_composer.h";
    const char *tester = "sandbox/vfx_test.c";

    CHECK(Has(api, "VFX_SURFACE_PARTICLE_RING_VARIANT_DUST") &&
          Has(api, "VFX_SURFACE_PARTICLE_RING_VARIANT_ENERGY_WISP") &&
          Has(api, "VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_ROIL") &&
          Has(api, "VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_ROIL") &&
          Has(api, "VFX_SURFACE_PARTICLE_RING_VARIANT_FIREBALL") &&
          Has(api, "VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_TONGUE") &&
          Has(api, "VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_VOLUME") &&
          Has(api, "VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_DUST") &&
          Has(api, "VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_FIRE_PUFF") &&
          Has(api, "VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_FIRE_TONGUE") &&
          Has(api, "VFX_SURFACE_PARTICLE_RING_VARIANT_SPARK_RING") &&
          Has(api, "void VFX_ComposeSurfaceParticleRing") &&
          Has(api, "void VFX_ComposeParticleRingEx") &&
          Has(api, "void VFX_ComposeParticleRingPreset"),
          "public particle-ring variants and entry points are declared");

    CHECK(Has(api, "VFX_PARTICLE_RING_ORIENT_GROUND") &&
          Has(api, "VFX_PARTICLE_RING_ORIENT_AIR_HORIZONTAL") &&
          Has(api, "VFX_PARTICLE_RING_ORIENT_VERTICAL") &&
          Has(api, "VFX_PARTICLE_RING_ORIENT_TILTED_45") &&
          Has(api, "VFX_PARTICLE_RING_ORIENT_CROSS_PLANES") &&
          Has(api, "VFX_PARTICLE_RING_ORIENT_CUSTOM") &&
          Has(api, "VFX_ParticleRing_GetParams"),
          "3D orientation modes and inspector params API are declared");

    CHECK(Has(src, "VFX_SURFACE_SMOKE_PUFF_LIGHT_NIAGARA") &&
          Has(src, "VFX_SURFACE_SMOKE_PUFF_DARK_NIAGARA") &&
          Has(src, "VFX_SURFACE_SMOKE_WISPY_NIAGARA") &&
          Has(src, "VFX_SURFACE_SMOKE_ROIL_NIAGARA") &&
          Has(src, "VFX_SURFACE_SMOKE_PUFF_DENSE") &&
          Has(src, "VFX_SURFACE_PLASMA_WISPS_NIAGARA") &&
          Has(src, "VFX_SURFACE_PLASMA_WISPS_VORTEX") &&
          Has(src, "VFX_SURFACE_FIRE_ROIL_NIAGARA") &&
          Has(src, "VFX_SURFACE_FIREBALL_NIAGARA") &&
          Has(src, "VFX_SURFACE_FIRE_TONGUE_01") &&
          Has(src, "VFX_SURFACE_FIRE_VOLUME"),
          "variants bind semantic surface profiles from the registry");

    CHECK(Has(src, "p.render.smokeSheet = 1;") && Has(src, "p.render.normalTex ="),
          "smoke and dust flipbooks keep packed EOO decoder plus paired normal map");
    CHECK(Has(src, "p.render.volumeSheet = 4;") && Has(src, "p.render.volumeSheet = 1;") &&
          Has(src, "p.render.volumeSheet = 7;") && Has(src, "FVol_RampLUT(") &&
          Has(src, "FVol_GetProceduralNoise()"),
          "fire EOO, packed volume, shader dust, and procedural fire modes are wired");
    CHECK(Has(src, "p.render.unlit = 1;") && Has(src, "VFX_BLEND_PREMULTIPLIED"),
          "plasma/spark paths use unlit premultiplied output so they survive bright backgrounds");
    CHECK(Has(src, "VC_PlaneFrame(unitNormal") &&
          Has(src, "ParticleRing_NormalFromAngles") &&
          Has(src, "ParticleRing_ResolvePlanes"),
          "ring builds an orthonormal 3D plane frame for tilted/vertical/airborne rings");
    CHECK(Has(src, "Math_Mix(0.10f, 0.38f, sev)") &&
          Has(src, ".linearDragPerSecond = 1.8f") &&
          Has(src, "Math_Mix(3.4f, 5.8f, Random01()) * scale"),
          "ring begins tightly at R1 then reads outward R2 expansion through physical impulse");
    CHECK(Has(src, "VFX_ComposeGroundDustRing") &&
          Has(src, "VFX_SURFACE_PARTICLE_RING_VARIANT_DUST") &&
          Has(src, "VFX_ComposeSurfaceParticleRing"),
          "legacy ground-dust and surface-ring entry points remain compatibility wrappers");
    CHECK(!Has(src, "malloc(") && !Has(src, "calloc(") && !Has(src, "free("),
          "particle ring stays zero-allocation");
    CHECK(Has("scripts/sync_vfx_test.py", "\"label\": \"PARTICLE RING\"") &&
          Has(tester, "\"PARTICLE RING\"") &&
          Has(tester, "VFX_ParticleRing_GetParams") &&
          Has(tester, "VFX_ComposeParticleRingEx"),
          "NEW FX fixture renamed to PARTICLE RING with live inspector and variant/angle cycling");
    return failures ? 1 : 0;
}
