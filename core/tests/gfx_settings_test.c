// core/tests/gfx_settings_test.c
// Standalone C99 unit test for core/gfx_settings.c (presets, custom promotion,
// JSON round-trip, corruption resilience, env overrides, persistence guard).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "core/gfx_quality.c"
#include "core/gfx_settings.c"

#define CHECK(cond, msg) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); return 1; } \
} while (0)

int main(void) {
    const char *testPath = "/tmp/wuxing_gfx_settings_unit_test.json";
    (void)remove(testPath);

    // 1. Preset matrix sanity
    GfxSettings low, med, high, ultra, aut;
    GfxSettings_FillPreset(&low, GFX_PRESET_LOW);
    GfxSettings_FillPreset(&med, GFX_PRESET_MED);
    GfxSettings_FillPreset(&high, GFX_PRESET_HIGH);
    GfxSettings_FillPreset(&ultra, GFX_PRESET_ULTRA);
    GfxSettings_FillPreset(&aut, GFX_PRESET_AUTO);

    CHECK(low.baseQuality == GFX_LOW && fabsf(low.renderScale - 0.68f) < 1e-3f &&
          !low.ssrEnabled && !low.gtaoEnabled && low.aaMode == GFX_AA_FXAA,
          "LOW preset values");
    CHECK(med.baseQuality == GFX_MED && fabsf(med.renderScale - 0.78f) < 1e-3f &&
          med.shadowQuality == GFX_SHADOW_MED && !med.ssrEnabled,
          "MED preset values");
    CHECK(high.baseQuality == GFX_HIGH && fabsf(high.renderScale - 1.00f) < 1e-3f &&
          high.ssrEnabled && high.gtaoEnabled && !high.ssgiEnabled &&
          high.fogQuality == GFX_FOG_VOLUMETRIC && high.aaMode == GFX_AA_TAA,
          "HIGH preset values");
    CHECK(ultra.baseQuality == GFX_ULTRA && ultra.ssgiEnabled &&
          ultra.volumetricClouds && ultra.shadowQuality == GFX_SHADOW_ULTRA,
          "ULTRA preset values");
    CHECK(aut.preset == GFX_PRESET_AUTO && aut.autoQuality && aut.adaptiveScale,
          "AUTO preset values");

    // 2. Custom promotion & recognition
    GfxSettings custom = high;
    custom.ssrEnabled = false;
    CHECK(GfxSettings_DetectPreset(&custom) == GFX_PRESET_CUSTOM,
          "Disabling SSR on HIGH promotes preset to CUSTOM");
    custom.ssrEnabled = true;
    custom.fpsCap = 120; // FPS cap is independent of visual preset
    CHECK(GfxSettings_DetectPreset(&custom) == GFX_PRESET_HIGH,
          "Changing only fpsCap retains HIGH preset identity");

    // 3. Persistence disabled guard (headless/autotest mode)
    GfxSettings_SetPersistenceEnabled(false);
    GfxSettings_InitGlobal(testPath);
    GfxSettings_ApplyPreset(GFX_PRESET_ULTRA);
    {
        FILE *f = fopen(testPath, "rb");
        CHECK(f == NULL, "Persistence disabled must never write to disk");
    }

    // 4. Atomic save & round-trip load
    GfxSettings_SetPersistenceEnabled(true);
    GfxSettings_InitGlobal(testPath);
    GfxSettings customSave = high;
    customSave.renderScale = 0.85f;
    customSave.fpsCap = 120;
    customSave.tonemapMode = 1; // AgX
    customSave.dofEnabled = true;
    customSave.motionBlurEnabled = true;
    customSave.ssgiEnabled = true;
    customSave.shadowQuality = GFX_SHADOW_MED;
    customSave.aaMode = GFX_AA_SMAA;
    GfxSettings_UpdateCustom(&customSave);
    CHECK(GfxSettings_Get()->preset == GFX_PRESET_CUSTOM, "Global state updated to CUSTOM");
    CHECK(GfxSettings_GetSaveCount() >= 1u, "Save counter incremented");

    GfxSettings reloaded;
    CHECK(GfxSettings_LoadFromFile(&reloaded, testPath), "Saved JSON reloads cleanly");
    CHECK(reloaded.preset == GFX_PRESET_CUSTOM &&
          fabsf(reloaded.renderScale - 0.85f) < 1e-3f &&
          reloaded.fpsCap == 120 &&
          reloaded.tonemapMode == 1 &&
          reloaded.dofEnabled &&
          reloaded.motionBlurEnabled &&
          reloaded.ssgiEnabled &&
          reloaded.shadowQuality == GFX_SHADOW_MED &&
          reloaded.aaMode == GFX_AA_SMAA,
          "Round-trip preserves every customized field");

    // 5. ApplyPreset preserves fpsCap, ResetDefaults restores fpsCap=60
    GfxSettings_ApplyPreset(GFX_PRESET_LOW);
    CHECK(GfxSettings_Get()->baseQuality == GFX_LOW && GfxSettings_Get()->fpsCap == 120,
          "ApplyPreset preserves user fpsCap");
    CHECK(GfxQuality_Get() == GFX_LOW, "ApplyPreset syncs core GfxQuality");
    GfxSettings_ResetDefaults();
    CHECK(GfxSettings_Get()->fpsCap == 60, "ResetDefaults restores default 60 fpsCap");

    // 6. Corrupted / out-of-range JSON resilience
    {
        FILE *f = fopen(testPath, "wb");
        CHECK(f != NULL, "Write malformed test file");
        fputs("{ \"baseQuality\": 99, \"renderScale\": 0.10, \"fpsCap\": 999, "
              "\"tonemapMode\": -5, \"unknownObj\": {\"a\": [1,2,3]}, \"bloomEnabled\": false }", f);
        fclose(f);
        GfxSettings clamped;
        CHECK(GfxSettings_LoadFromFile(&clamped, testPath), "Unknown keys & out-of-range values load safely");
        CHECK(clamped.baseQuality == GFX_ULTRA &&
              fabsf(clamped.renderScale - 0.68f) < 1e-3f &&
              clamped.fpsCap == 120 &&
              clamped.tonemapMode == 0 &&
              !clamped.bloomEnabled,
              "Out-of-range values are sanitized cleanly");
    }

    // 7. Auto quality sync & dependency helpers
    GfxSettings_ApplyPreset(GFX_PRESET_AUTO);
    GfxSettings_SyncFromAutoQuality(GFX_MED);
    CHECK(GfxSettings_Get()->preset == GFX_PRESET_AUTO &&
          GfxSettings_Get()->baseQuality == GFX_MED &&
          fabsf(GfxSettings_Get()->renderScale - 0.78f) < 1e-3f,
          "Auto quality downgrade updates resolved tier while staying AUTO");

    GfxSettings_ApplyPreset(GFX_PRESET_LOW);
    CHECK(!GfxSettings_NeedsHiZ() && !GfxSettings_NeedsGBuffer(), "LOW needs neither Hi-Z nor G-Buffer");
    GfxSettings mbLow = *GfxSettings_Get();
    mbLow.motionBlurEnabled = true;
    GfxSettings_UpdateCustom(&mbLow);
    CHECK(!GfxSettings_NeedsHiZ() && GfxSettings_NeedsGBuffer(),
          "Motion Blur on LOW requests G-Buffer without forcing Hi-Z");

    // 8. GPU load meter monotonicity & tier bands (LOW < MED < HIGH < ULTRA)
    float lLow = GfxSettings_EstimateGpuLoad01(&low);
    float lMed = GfxSettings_EstimateGpuLoad01(&med);
    float lHigh = GfxSettings_EstimateGpuLoad01(&high);
    float lUltra = GfxSettings_EstimateGpuLoad01(&ultra);
    CHECK(lLow < lMed && lMed < lHigh && lHigh < lUltra && lUltra <= 1.0f &&
          lHigh >= 0.62f && lHigh < 0.84f && lUltra >= 0.84f,
          "GPU load heuristic is strictly monotonic with HIGH in Cao band and ULTRA in Rat Nang band");

    (void)remove(testPath);
    puts("gfx_settings_test: PASS (8/8)");
    return 0;
}
