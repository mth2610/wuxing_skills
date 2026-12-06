#include <assert.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_entire_file(const char *path, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) {
        fclose(f);
        return NULL;
    }
    char *buf = (char *)malloc((size_t)sz + 1u);
    assert(buf != NULL);
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = '\0';
    fclose(f);
    if (out_len) *out_len = n;
    return buf;
}

static void assert_no_glsl_float_f_suffix(const char *path, const char *src)
{
    const char *p = src;
    while (*p) {
        if (*p == '/' && p[1] == '/') {
            while (*p && *p != '\n') p++;
            continue;
        }
        if (*p == '/' && p[1] == '*') {
            p += 2;
            while (*p && !(*p == '*' && p[1] == '/')) p++;
            if (*p) p += 2;
            continue;
        }
        if ((isdigit((unsigned char)*p) || *p == '.')) {
            const char *start = p;
            bool saw_digit = false;
            bool saw_dot = false;
            while (isdigit((unsigned char)*p) || *p == '.') {
                if (isdigit((unsigned char)*p)) saw_digit = true;
                if (*p == '.') saw_dot = true;
                p++;
            }
            if (saw_digit && saw_dot && (*p == 'f' || *p == 'F') &&
                !isalnum((unsigned char)p[1]) && p[1] != '_') {
                if (start == src || (!isalnum((unsigned char)start[-1]) && start[-1] != '_')) {
                    fprintf(stderr, "FAIL %s: GLSL ES forbidden float suffix near '%.20s'\n", path, start);
                    assert(0 && "GLSL ES forbids 1.0f float suffixes");
                }
            }
            continue;
        }
        p++;
    }
}

static void assert_file_contains(const char *path, const char *needle)
{
    char *src = read_entire_file(path, NULL);
    if (!src) {
        fprintf(stderr, "FAIL: missing file %s\n", path);
        assert(src != NULL);
    }
    if (!strstr(src, needle)) {
        fprintf(stderr, "FAIL %s: expected '%s'\n", path, needle);
        free(src);
        assert(0 && "missing expected string");
    }
    free(src);
}

int main(void)
{
    // 1. Header API contract checks
    const char *vc_header_tokens[] = {
        "VFX_SHOCKWAVE_SHAPE_VOLUMETRIC",
        "VFX_INK_TAIJI_QI_SWIRL",
        "VFX_OPTICAL_FLARE_IMPACT_CORE",
        "VFX_OPTICAL_FLARE_TAIJI_FLASH",
        "VFX_OpticalFlare_GetParams",
        "VFX_ComposeOpticalFlareEx",
        "VFX_InkSpreadVariant",
        "VFX_InkSpread_GetParams",
        "VFX_ComposeInkSpreadEx",
        "VFX_QiStrandsVariant",
        "VFX_QiStrands_GetParams",
        "VFX_ComposeQiStrandsEx",
        "VFX_StrikeBeamVariant",
        "VFX_StrikeBeam_GetParams",
        "VFX_ComposeStrikeBeamEx",
        "VFX_NeedleBurstVariant",
        "VFX_NeedleBurst_GetParams",
        "VFX_ComposeNeedleBurstEx",
        "VFX_TaijiMotesVariant",
        "VFX_TaijiMotes_GetParams",
        "VFX_ComposeTaijiMotesEx",
    };
    for (size_t i = 0; i < sizeof(vc_header_tokens) / sizeof(vc_header_tokens[0]); i++) {
        assert_file_contains("core/composition/visual_composer.h", vc_header_tokens[i]);
    }

    // 2. Shader existence, header include, CMake packaging, and zero GLSL ES 'f' suffixes
    const char *shaders[] = {
        "core/shaders/ink_spread.vs",
        "core/shaders/ink_spread.fs",
        "core/shaders/qi_strands.vs",
        "core/shaders/qi_strands.fs",
        "core/shaders/strike_beam.vs",
        "core/shaders/strike_beam.fs",
        "core/shaders/needle_burst.vs",
        "core/shaders/needle_burst.fs",
        "core/shaders/radiant_starburst.fs",
        "core/shaders/shockwave_disc.fs",
        "core/shaders/shockwave_sphere.fs",
    };
    char *cmake = read_entire_file("CMakeLists.txt", NULL);
    assert(cmake != NULL);
    for (size_t i = 0; i < sizeof(shaders) / sizeof(shaders[0]); i++) {
        char *src = read_entire_file(shaders[i], NULL);
        if (!src) {
            fprintf(stderr, "FAIL: missing shader %s\n", shaders[i]);
            assert(src != NULL);
        }
        assert(strncmp(src, "#version 330", 12) == 0);
        assert_no_glsl_float_f_suffix(shaders[i], src);
        assert(strstr(cmake, shaders[i]) != NULL);
        free(src);
    }
    free(cmake);

    // 3. Sandbox, manifest, and sync script wiring
    const char *labels[] = {
        "INK SPREAD",
        "QI STRAND VEIL",
        "STRIKE BEAM",
        "NEEDLE BURST",
        "TAIJI MOTES",
    };
    for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); i++) {
        assert_file_contains("sandbox/vfx_test.c", labels[i]);
        assert_file_contains("scripts/vfx_test_manifest.json", labels[i]);
    }
    const char *common_inls[] = {
        "vc_ink_spread.inl",
        "vc_qi_strands.inl",
        "vc_strike_beam.inl",
        "vc_needle_burst.inl",
        "vc_taiji_motes.inl",
    };
    for (size_t i = 0; i < sizeof(common_inls) / sizeof(common_inls[0]); i++) {
        assert_file_contains("core/composition/common/common.inl", common_inls[i]);
        char path[128];
        snprintf(path, sizeof(path), "core/composition/common/%s", common_inls[i]);
        assert_file_contains(path, "VFX_GroundHeightFromMap");
    }
    assert_file_contains("core/composition/common/vc_optical_flare.inl", "rlDisableDepthTest");
    assert_file_contains("sandbox/vfx_test.c", "VFX_OpticalFlare_GetParams");
    assert_file_contains("sandbox/vfx_test.c", "VFX_ComposeOpticalFlareEx");
    assert_file_contains("scripts/sync_vfx_test.py", "VFX_ComposeInkSpread");
    assert_file_contains("scripts/sync_vfx_test.py", "VFX_ComposeQiStrands");
    assert_file_contains("scripts/sync_vfx_test.py", "VFX_ComposeStrikeBeam");
    assert_file_contains("scripts/sync_vfx_test.py", "VFX_ComposeNeedleBurst");
    assert_file_contains("scripts/sync_vfx_test.py", "VFX_ComposeTaijiMotes");

    printf("nong_mac_vfx_layers_test: OK (all 7 Nong Mac layers, 11 shaders, and wiring verified)\n");
    return 0;
}
