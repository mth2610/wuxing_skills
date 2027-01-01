// Headless Vulkan regression. Run from the repository root with the patched
// raylib library and post_process/hiz_pyramid.c, see run_hiz_gpu.sh.
#include "post_process/hiz_pyramid.h"
#include "core/gfx_quality.h"
#include "core/gfx_settings.h"
#include "rlgl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

GfxQuality GfxQuality_Get(void) { return GFX_HIGH; }
bool GfxSettings_NeedsHiZ(void) { return true; }

typedef struct { float lo, hi; } DepthRange;
enum { MAX_PIXELS = 640 * 360 };
static float source[MAX_PIXELS];
static DepthRange expected[MAX_PIXELS], readback[MAX_PIXELS];

static const char *reader =
    "#version 430\n"
    "layout(local_size_x = 8, local_size_y = 8) in;\n"
    "uniform sampler2D u_mips;\n"
    "uniform ivec3 u_sizeLevel;\n"
    "layout(std430, binding=0) buffer Ranges { vec2 values[]; };\n"
    "void main() {\n"
    "  ivec2 p = ivec2(gl_GlobalInvocationID.xy);\n"
    "  if (any(greaterThanEqual(p, u_sizeLevel.xy))) return;\n"
    "  values[p.y * u_sizeLevel.x + p.x] = texelFetch(u_mips, p, u_sizeLevel.z).rg;\n"
    "}\n";

// Independent one-level reduction. Every source pixel maps to its parent,
// with the odd edge folded into the last parent on each axis.
static void ReduceReference(int w, int h)
{
    int dw = w > 1 ? w / 2 : 1;
    int dh = h > 1 ? h / 2 : 1;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int dx = x / 2 < dw ? x / 2 : dw - 1;
            int dy = y / 2 < dh ? y / 2 : dh - 1;
            DepthRange child = expected[y * w + x];
            DepthRange *parent = &expected[dy * dw + dx];
            if (x == 2 * dx && y == 2 * dy) *parent = child;
            else {
                parent->lo = fminf(parent->lo, child.lo);
                parent->hi = fmaxf(parent->hi, child.hi);
            }
        }
    }
}

static bool CheckPyramid(unsigned int program, unsigned int buffer, int w, int h, int salt)
{
    // Exercise half-float rounding, invalid input and distinctive borders.
    for (int i = 0; i < w * h; ++i) {
        float z = (float)(2 + (i * 59 + salt) % 900);
        if (i == 0) z = -1;
        if (i == 1) z = NAN;
        if (i == 2) z = 1.0001f;
        if (i == 3) z = INFINITY;
        if (i == w - 1) z = 1;
        if (i == w * h - 1) z = 1500;
        source[i] = z;
        if (!(z > 0) || !isfinite(z)) z = 1000;
        if (i == 2) z = 1.0f;
        expected[i] = (DepthRange){z, z};
    }
    Texture2D tex = {rlLoadTexture(source, w, h, RL_PIXELFORMAT_UNCOMPRESSED_R32, 1),
                     w, h, 1, RL_PIXELFORMAT_UNCOMPRESSED_R32};
    if (!tex.id) return false;
    HiZ_Resize(w, h);
    bool hadCurrent = HiZ_IsReady();
    unsigned int last = HiZ_GetCurrentTexture().id;
    bool ok = HiZ_Build(tex) && HiZ_IsReady() && HiZ_HasPrevious() == hadCurrent;
    Texture2D pyramid = HiZ_GetCurrentTexture();
    if (hadCurrent && (last == pyramid.id || last != HiZ_GetPreviousTexture().id)) ok = false;
    int mipCount = 1;
    for (int size = w > h ? w : h; size > 1 && mipCount < 8; size /= 2) ++mipCount;
    if (HiZ_GetMipCount() != mipCount) ok = false;
    int locSampler = rlGetLocationUniform(program, "u_mips");
    int locSize = rlGetLocationUniform(program, "u_sizeLevel");
    if (locSampler < 0 || locSize < 0) ok = false;
    Texture2D firstMin = HiZ_BuildFirstMinLevel(tex);
    if (!firstMin.id || firstMin.width != w / 2 || firstMin.height != h / 2)
        ok = false;
    for (int m = 0; ok && m < mipCount; ++m) {
        int sizeLevel[] = {w, h, m};
        rlEnableShader(program);
        rlSetUniformSampler(locSampler, pyramid.id);
        rlSetUniform(locSize, sizeLevel, RL_SHADER_UNIFORM_IVEC3, 1);
        rlBindShaderBuffer(buffer, 0);
        rlComputeShaderDispatch((w + 7) / 8, (h + 7) / 8, 1);
        rlDisableShader();
        rlReadShaderBuffer(buffer, readback, w * h * sizeof(DepthRange), 0);
        for (int i = 0; i < w * h; ++i) {
            if (expected[i].lo != readback[i].lo || expected[i].hi != readback[i].hi) {
                fprintf(stderr, "FAIL %dx%d mip=%d at (%d,%d) expected [%g,%g] got [%g,%g]\n",
                        tex.width, tex.height, m, i % w, i / w, expected[i].lo, expected[i].hi,
                        readback[i].lo, readback[i].hi);
                ok = false;
                break;
            }
        }
        if (ok && m == 1) {
            sizeLevel[2] = 0;
            rlEnableShader(program);
            rlSetUniformSampler(locSampler, firstMin.id);
            rlSetUniform(locSize, sizeLevel, RL_SHADER_UNIFORM_IVEC3, 1);
            rlBindShaderBuffer(buffer, 0);
            rlComputeShaderDispatch((w + 7) / 8, (h + 7) / 8, 1);
            rlDisableShader();
            rlReadShaderBuffer(buffer, readback, w * h * sizeof(DepthRange), 0);
            for (int i = 0; i < w * h; ++i) {
                if (expected[i].lo != readback[i].lo) {
                    fprintf(stderr, "FAIL first minimum %dx%d at (%d,%d) expected %g got %g\n",
                            tex.width, tex.height, i % w, i / w, expected[i].lo, readback[i].lo);
                    ok = false;
                    break;
                }
            }
        }
        ReduceReference(w, h);
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    rlUnloadTexture(tex.id);
    printf("%s %dx%d %d mips and standalone first minimum\n", ok ? "PASS" : "FAIL", tex.width, tex.height, mipCount);
    return ok;
}

int main(void)
{
    rlglInit(640, 360);
    unsigned int cs = rlLoadShader(reader, RL_COMPUTE_SHADER);
    unsigned int program = cs ? rlLoadShaderProgramCompute(cs) : 0;
    unsigned int buffer = rlLoadShaderBuffer(sizeof(readback), NULL, RL_DYNAMIC_COPY);
    HiZ_Init(640, 360);
    bool ok = program && buffer;
    const int sizes[][2] = {{640,360}, {640,360}, {640,360}, {19,17}, {8,129}, {127,9}, {8,8}};
    for (int i = 0; ok && i < (int)(sizeof(sizes) / sizeof(sizes[0])); ++i)
        ok = CheckPyramid(program, buffer, sizes[i][0], sizes[i][1], i);
    HiZ_Shutdown();
    if (buffer) rlUnloadShaderBuffer(buffer);
    if (program) rlUnloadShaderProgram(program);
    rlglClose();
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
