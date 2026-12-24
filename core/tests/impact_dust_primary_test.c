#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int Has(const char *path, const char *needle)
{
    FILE *file = fopen(path, "rb");
    long size;
    char *text;
    size_t count;
    int found;
    if (!file) return 0;
    if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return 0; }
    size = ftell(file);
    if (size < 0) { fclose(file); return 0; }
    rewind(file);
    text = (char *)malloc((size_t)size + 1);
    if (!text) { fclose(file); return 0; }
    count = fread(text, 1, (size_t)size, file);
    fclose(file);
    text[count] = '\0';
    found = strstr(text, needle) != NULL;
    free(text);
    return found;
}

static int Check(int cond, const char *label)
{
    if (!cond) printf("  MISS: %s\n", label);
    return cond ? 0 : 1;
}

int main(void)
{
    int bad = 0;
    const char *dust = "core/composition/common/vc_impact_dust.inl";
    const char *api = "core/composition/visual_composer.h";
    const char *shader = "core/particles/shaders/particle_lit.fs";
    const char *tester = "sandbox/vfx_test.c";

    /* Backward-compatible variants & entry points */
    bad += Check(Has(api, "VFX_IMPACT_DUST_VARIANT_DUST_PUFF"), "api DUST_PUFF");
    bad += Check(Has(api, "VFX_IMPACT_DUST_VARIANT_ENERGY_WISP"), "api ENERGY_WISP");
    bad += Check(Has(api, "VFX_IMPACT_DUST_VARIANT_SHADER_DUST"), "api SHADER_DUST");
    bad += Check(Has(api, "VFX_ComposeImpactDustVariant"), "api Variant fn");

    /* Generalized wuxia shape / preset / medium API */
    bad += Check(Has(api, "VFX_IMPACT_DUST_SHAPE_DIRECTIONAL"), "api SHAPE_DIRECTIONAL");
    bad += Check(Has(api, "VFX_IMPACT_DUST_SHAPE_FAN_PLANE"), "api SHAPE_FAN_PLANE");
    bad += Check(Has(api, "VFX_IMPACT_DUST_SHAPE_GROUND_RING"), "api SHAPE_GROUND_RING");
    bad += Check(Has(api, "VFX_IMPACT_DUST_SHAPE_BACK_WAKE"), "api SHAPE_BACK_WAKE");
    bad += Check(Has(api, "VFX_IMPACT_DUST_PRESET_PUNCH"), "api PRESET_PUNCH");
    bad += Check(Has(api, "VFX_IMPACT_DUST_PRESET_PALM_STRIKE"), "api PRESET_PALM_STRIKE");
    bad += Check(Has(api, "VFX_IMPACT_DUST_PRESET_KICK"), "api PRESET_KICK");
    bad += Check(Has(api, "VFX_IMPACT_DUST_PRESET_CLASH"), "api PRESET_CLASH");
    bad += Check(Has(api, "VFX_IMPACT_DUST_PRESET_GROUND_SLAM"), "api PRESET_GROUND_SLAM");
    bad += Check(Has(api, "VFX_IMPACT_DUST_PRESET_QI_IMPACT"), "api PRESET_QI_IMPACT");
    bad += Check(Has(api, "VFX_IMPACT_DUST_PRESET_FOOTSTEP"), "api PRESET_FOOTSTEP");
    bad += Check(Has(api, "VFX_IMPACT_DUST_MEDIUM_FLOUR"), "api MEDIUM_FLOUR");
    bad += Check(Has(api, "VFX_IMPACT_DUST_MEDIUM_EARTH"), "api MEDIUM_EARTH");
    bad += Check(Has(api, "VFX_IMPACT_DUST_MEDIUM_SNOW"), "api MEDIUM_SNOW");
    bad += Check(Has(api, "VFX_IMPACT_DUST_MEDIUM_ASH"), "api MEDIUM_ASH");
    bad += Check(Has(api, "VFX_IMPACT_DUST_MEDIUM_STONE"), "api MEDIUM_STONE");
    bad += Check(Has(api, "VFX_IMPACT_DUST_MEDIUM_QI_MIST"), "api MEDIUM_QI_MIST");
    bad += Check(Has(api, "VFX_ComposeImpactDustEx"), "api ComposeEx");
    bad += Check(Has(api, "VFX_ComposeImpactDustPreset"), "api ComposePreset");
    bad += Check(Has(api, "VFX_ImpactDust_GetParams"), "api GetParams");

    /* Multi-layer flour-hit implementation & snap-to-hang dynamics */
    bad += Check(Has(dust, "VFX_IMPACT_DUST_VARIANT_SHADER_DUST"), "dust SHADER_DUST");
    bad += Check(Has(dust, "volumeSheet = 7"), "dust volumeSheet=7");
    bad += Check(Has(dust, "VFX_SURFACE_SMOKE_PUFF_LIGHT_NIAGARA"), "dust light surface");
    bad += Check(Has(dust, "VFX_SURFACE_SMOKE_PUFF_DARK_NIAGARA"), "dust dark surface");
    bad += Check(Has(dust, "VFX_SURFACE_SMOKE_WISPY_NIAGARA"), "dust wispy surface");
    bad += Check(Has(dust, "VFX_SURFACE_PLASMA_WISPS_NIAGARA"), "dust plasma surface");
    bad += Check(Has(dust, "VFX_SurfaceRegistry_Get("), "dust surface registry");
    bad += Check(Has(dust, "p->render.smokeSheet = 1"), "dust smokeSheet");
    bad += Check(Has(dust, "p->render.normalTex = s_impactDustNormalTex[style]"), "dust normalTex");
    bad += Check(Has(dust, "p->render.unlit = 1"), "dust unlit");
    bad += Check(Has(dust, "VFX_BLEND_ADDITIVE"), "dust additive");
    bad += Check(Has(dust, "VFX_FACING_VELOCITY"), "dust velocity stretch");
    bad += Check(Has(dust, "stretchStrength"), "dust stretchStrength");
    bad += Check(Has(dust, "VC_PlaneFrame("), "dust strike basis");
    bad += Check(Has(dust, "VC_DirConeUniform("), "dust uniform cone");
    bad += Check(Has(dust, "smokeTint"), "dust per-medium shadow tint");
    bad += Check(Has(dust, "smokeGain"), "dust shader crispness");
    bad += Check(Has(dust, "heatGain"), "dust Mie backlight");

    /* Memory & asset loading hygiene */
    bad += Check(!Has(dust, "ResourceManager_LoadTexture"), "no direct LoadTexture");
    bad += Check(!Has(dust, "malloc("), "no malloc");
    bad += Check(!Has(dust, "calloc("), "no calloc");
    bad += Check(!Has(dust, "free("), "no free");

    /* Shader Mode 7 load-bearing expressions */
    bad += Check(Has(shader, "if (u_volumeSheet > 6.5)"), "shader mode 7 branch");
    bad += Check(Has(shader, "u_smokeTint"), "shader mode 7 shadow tint");
    bad += Check(Has(shader, "u_smokeGain"), "shader mode 7 density crispness");
    bad += Check(Has(shader, "u_heatGain"), "shader mode 7 Mie scatter");
    bad += Check(Has(shader, "u_bgLuma"), "shader mode 7 bright-bg adapt");
    bad += Check(Has(shader, "VFX_ResolveBody(dustCol"), "shader mode 7 alpha body resolve");
    bad += Check(!Has(shader, "vec3(0.46, 0.36, 0.24)"), "no hardcoded muddy brown shadow");

    /* Sandbox tester wiring */
    bad += Check(Has("scripts/sync_vfx_test.py", "s_impactDustFixtureVariant"), "sync variant");
    bad += Check(Has(tester, "IMPACT DUST variant:"), "tester variant log");
    bad += Check(Has(tester, "VFX_ImpactDust_GetParams"), "tester inspector hook");
    bad += Check(Has(tester, "VFX_ComposeImpactDustEx"), "tester generalized call");

    printf("impact dust primary: %s\n", bad ? "FAIL" : "PASS");
    return bad ? 1 : 0;
}
