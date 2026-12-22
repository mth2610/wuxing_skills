#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks;
static int failures;

static void Check(bool cond, const char *msg)
{
    ++checks;
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        ++failures;
    }
}

static char *ReadAll(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)sz + 1u);
    if (!buf) { fclose(f); return NULL; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

static bool Has(const char *path, const char *needle)
{
    char *src = ReadAll(path);
    if (!src) return false;
    bool ok = strstr(src, needle) != NULL;
    free(src);
    return ok;
}

static bool NoFloatFSuffix(const char *src)
{
    const char *p = src;
    while (*p) {
        if (*p == '/' && p[1] == '/') { while (*p && *p != '\n') ++p; continue; }
        if (*p == '/' && p[1] == '*') { p += 2; while (*p && !(*p == '*' && p[1] == '/')) ++p; if (*p) p += 2; continue; }
        if (isdigit((unsigned char)*p) || *p == '.') {
            const char *start = p;
            bool d = false, dot = false;
            while (isdigit((unsigned char)*p) || *p == '.') {
                if (isdigit((unsigned char)*p)) d = true;
                if (*p == '.') dot = true;
                ++p;
            }
            if (d && dot && (*p == 'f' || *p == 'F') && !isalnum((unsigned char)p[1]) && p[1] != '_') {
                if (start == src || (!isalnum((unsigned char)start[-1]) && start[-1] != '_'))
                    return false;
            }
            continue;
        }
        ++p;
    }
    return true;
}

int main(void)
{
    const char *inl = "core/composition/common/vc_ground_pulse.inl";
    const char *vs = "core/shaders/ground_pulse.vs";
    const char *fs = "core/shaders/ground_pulse.fs";
    char *fsSrc = ReadAll(fs);
    char *vsSrc = ReadAll(vs);
    Check(vsSrc != NULL && strncmp(vsSrc, "#version 330", 12) == 0 && NoFloatFSuffix(vsSrc),
          "ground_pulse.vs is valid #version 330 without f suffixes");
    Check(fsSrc != NULL && strncmp(fsSrc, "#version 330", 12) == 0 && NoFloatFSuffix(fsSrc),
          "ground_pulse.fs is valid #version 330 without f suffixes");
    free(vsSrc);
    free(fsSrc);

    Check(Has(inl, "Shockwave_GetNoiseTex()") && Has(inl, "GP_InitMarksTex") &&
          Has(inl, "VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false") &&
          Has(vs, "v_attr = vertexColor;") &&
          Has(vs, "length(vertexNormal) - 1.0") &&
          Has(fs, "uniform int u_layer;") &&
          Has(fs, "uniform int u_preset;") &&
          Has(fs, "VFX_ResolvePremultiplied(bodyCol") &&
          Has(fs, "uniform sampler2D texture0;"),
          "GroundPulse reuses shared noise texture, bakes fracture marks, avoids rlNormal3f rotation, and uses single-sampler premultiplied output");
    Check(Has("core/composition/visual_composer.h", "VFX_GROUND_PULSE_WATER") &&
          Has("core/composition/visual_composer.h", "VFX_GROUND_PULSE_EARTH") &&
          Has("core/composition/visual_composer.c", "common/vc_ground_pulse.inl") &&
          Has("core/composition/visual_composer.c", "VC_GroundPulse_Update(dt)") &&
          Has("core/composition/visual_composer.c", "VC_GroundPulse_Draw3D(cam)") &&
          Has("CMakeLists.txt", "ground_pulse.fs") &&
          Has("sandbox/vfx_test.c", "\"GROUND PULSE\""),
          "GroundPulse public API, TU wiring, CMake packaging, and sandbox fixture are connected");

    printf("GroundPulse: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
