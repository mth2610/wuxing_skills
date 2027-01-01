#include "post_process/hiz_pyramid.h"
#include "core/gfx_quality.h"
#include "core/gfx_settings.h"
#include "rlgl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
extern unsigned int rlvkLoadTexture2DMips(int width, int height, int format, int mipmaps) __attribute__((weak));
extern void rlvkBindComputeStorageImage(unsigned int slot, unsigned int texId, int mipLevel, bool layered) __attribute__((weak));
extern void rlvkMemoryBarrierImage(unsigned int texId, bool toShaderRead) __attribute__((weak));
extern bool rlvkFormatSupportsStorageImage(int rlFormat) __attribute__((weak));
#endif

#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
#define HIZ_COMPUTE 1
#else
#define HIZ_COMPUTE 0
#endif

#define HIZ_PIXELFORMAT_R16G16F 100
#define HIZ_MAX_MIPS 8

static Texture2D s_pyramids[2];
static int s_currIdx = 0;
static int s_width = 0, s_height = 0, s_mipCount = 0, s_builtMips = 0;
static bool s_initialized = false;
static bool s_currValid = false, s_prevValid = false;
static bool s_allocFailed = false;
static unsigned int s_compProg = 0;
#if HIZ_COMPUTE
static int s_format;
#endif
static int s_locSrcTex = -1, s_locPass = -1, s_locSrcSize = -1, s_locDstSize = -1;
static Texture2D s_firstMinLevel;
static unsigned int s_firstMinProg;
static int s_firstMinSrcTex = -1;
static bool s_firstMinAllocFailed;

#if HIZ_COMPUTE
static int HiZ_CalcMips(int w, int h)
{
    int m = 1;
    while ((w > 1 || h > 1) && m < HIZ_MAX_MIPS) {
        w = (w > 1) ? (w >> 1) : 1;
        h = (h > 1) ? (h >> 1) : 1;
        m++;
    }
    return m;
}

#endif

static void HiZ_DestroyTextures(void)
{
    for (int i = 0; i < 2; i++) {
        if (s_pyramids[i].id) {
            rlUnloadTexture(s_pyramids[i].id);
            s_pyramids[i] = (Texture2D){0};
        }
    }
    s_currValid = s_prevValid = false;
    s_mipCount = 0;
    s_builtMips = 0;
}

#if HIZ_COMPUTE
static bool HiZ_EnsureTextures(int w, int h)
{
    if (s_pyramids[0].id && s_pyramids[1].id && s_width == w && s_height == h)
        return true;
    if (w != s_width || h != s_height) s_allocFailed = false;
    if (s_allocFailed || w < 8 || h < 8)
        return false;
    if (!rlvkLoadTexture2DMips || !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage)
        return false;
    HiZ_DestroyTextures();
    s_width = w;
    s_height = h;
    int mips = HiZ_CalcMips(w, h);
    for (int i = 0; i < 2; i++) {
        unsigned int id = rlvkLoadTexture2DMips(w, h, s_format, mips);
        if (!id) {
            HiZ_DestroyTextures();
            s_allocFailed = true;
            TraceLog(LOG_WARNING, "HiZ: failed to allocate %dx%d (%d mips) pyramid", w, h, mips);
            return false;
        }
        s_pyramids[i] = (Texture2D){.id = id, .width = w, .height = h, .mipmaps = mips, .format = s_format};
        SetTextureFilter(s_pyramids[i], TEXTURE_FILTER_POINT);
        SetTextureWrap(s_pyramids[i], TEXTURE_WRAP_CLAMP);
    }
    s_mipCount = mips;
    TraceLog(LOG_INFO, "HiZ: allocated ping-pong min/max depth pyramid %dx%d (%d mips)", w, h, mips);
    return true;
}

static unsigned int HiZ_LoadCompute(bool firstMinOnly)
{
    const char *path = "post_process/shaders/hiz_build.comp";
    char *code = LoadFileText(path);
    if (!code) {
        TraceLog(LOG_WARNING, "HiZ: compute shader missing: %s", path);
        return 0;
    }
    // Storage image format declarations must match the actual mip views.
    if (s_format == RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16) {
        const char prefix[] = "#define HIZ_RGBA ";
        char *flag = strstr(code, prefix);
        if (!flag || (flag[sizeof(prefix) - 1] != '0' && flag[sizeof(prefix) - 1] != '1')) {
            UnloadFileText(code);
            return 0;
        }
        flag[sizeof(prefix) - 1] = '1';
    }
    if (firstMinOnly) {
        const char prefix[] = "#define HIZ_FIRST_MIN_ONLY ";
        char *flag = strstr(code, prefix);
        if (!flag || (flag[sizeof(prefix) - 1] != '0' && flag[sizeof(prefix) - 1] != '1')) {
            UnloadFileText(code);
            return 0;
        }
        flag[sizeof(prefix) - 1] = '1';
    }
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    unsigned int prog = rlLoadShaderProgramCompute(cs);
    return prog;
}

#endif

void HiZ_Init(int width, int height)
{
    if (s_initialized) HiZ_Shutdown();
    s_initialized = true;
    s_allocFailed = false;
    s_width = (width >= 8) ? width : 0;
    s_height = (height >= 8) ? height : 0;
#if HIZ_COMPUTE
    s_format = (rlvkFormatSupportsStorageImage && rlvkFormatSupportsStorageImage(HIZ_PIXELFORMAT_R16G16F))
                   ? HIZ_PIXELFORMAT_R16G16F
                   : RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    if (rlvkFormatSupportsStorageImage && !rlvkFormatSupportsStorageImage(s_format)) return;
    s_compProg = HiZ_LoadCompute(false);
    if (s_compProg) {
        s_locSrcTex  = rlGetLocationUniform(s_compProg, "u_srcDepth");
        s_locPass    = rlGetLocationUniform(s_compProg, "u_pass");
        s_locSrcSize = rlGetLocationUniform(s_compProg, "u_srcSize");
        s_locDstSize = rlGetLocationUniform(s_compProg, "u_dstSize");
    }
    s_firstMinProg = HiZ_LoadCompute(true);
    if (s_firstMinProg)
        s_firstMinSrcTex = rlGetLocationUniform(s_firstMinProg, "u_srcDepth");
#endif
}

void HiZ_Resize(int width, int height)
{
    if (!s_initialized || width < 8 || height < 8) return;
    if (width == s_width && height == s_height) return;
    HiZ_DestroyTextures();
    if (s_firstMinLevel.id) rlUnloadTexture(s_firstMinLevel.id);
    s_firstMinLevel = (Texture2D){0};
    s_width = width;
    s_height = height;
    s_allocFailed = s_firstMinAllocFailed = false;
}

void HiZ_Shutdown(void)
{
    HiZ_DestroyTextures();
    if (s_firstMinLevel.id) {
        rlUnloadTexture(s_firstMinLevel.id);
        s_firstMinLevel = (Texture2D){0};
    }
    if (s_firstMinProg) {
        rlUnloadShaderProgram(s_firstMinProg);
        s_firstMinProg = 0;
    }
    s_firstMinSrcTex = -1;
    if (s_compProg) {
        rlUnloadShaderProgram(s_compProg);
        s_compProg = 0;
    }
    s_locSrcTex = s_locPass = s_locSrcSize = s_locDstSize = -1;
    s_width = s_height = s_mipCount = 0;
    s_initialized = s_allocFailed = s_firstMinAllocFailed = false;
}

void HiZ_InvalidateHistory(void)
{
    // The current pyramid must not become "previous" on the next build after a cut.
    s_currValid = s_prevValid = false;
    s_builtMips = 0;
}

bool HiZ_BuildMaxMips(Texture2D linearDepth, int maxMips)
{
#if HIZ_COMPUTE
    if (!s_initialized || !s_compProg || !linearDepth.id || linearDepth.width < 8 || linearDepth.height < 8 ||
        (GfxQuality_Get() < GFX_HIGH && !GfxSettings_NeedsHiZ()) ||
        !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage ||
        !HiZ_EnsureTextures(linearDepth.width, linearDepth.height)) {
        HiZ_InvalidateHistory();
        return false;
    }

    int nextIdx = s_currValid ? (1 - s_currIdx) : s_currIdx;
    Texture2D dst = s_pyramids[nextIdx];
    int buildMips = (maxMips > 0 && maxMips < s_mipCount) ? maxMips : s_mipCount;

    // The seed kernel always generates a pair. Even a one-level request needs
    // a distinct mip 1 output and the dispatch grid of the paired pass.
    int dispatchMips = buildMips < 2 ? 2 : buildMips;
    // Each invocation writes a disjoint tile of mip m and reduces it directly
    // to one texel of m+1. Only the next pair needs to read from the image.
    rlEnableShader(s_compProg);
    if (s_locSrcTex >= 0) rlSetUniformSampler(s_locSrcTex, linearDepth.id);
    int prevW = dst.width, prevH = dst.height;
    for (int m = 0; m < dispatchMips; m += 2) {
        bool paired = m + 1 < dispatchMips;
        int pass = m == 0 ? 0 : (paired ? 1 : 2);
        int srcSize[2] = {prevW, prevH};
        int dstSize[2] = {m && prevW > 1 ? prevW >> 1 : prevW,
                          m && prevH > 1 ? prevH >> 1 : prevH};
        int groupW = paired && dstSize[0] > 1 ? dstSize[0] >> 1 : dstSize[0];
        int groupH = paired && dstSize[1] > 1 ? dstSize[1] >> 1 : dstSize[1];
        if (s_locPass >= 0) rlSetUniform(s_locPass, &pass, RL_SHADER_UNIFORM_INT, 1);
        if (s_locSrcSize >= 0) rlSetUniform(s_locSrcSize, srcSize, RL_SHADER_UNIFORM_IVEC2, 1);
        if (s_locDstSize >= 0) rlSetUniform(s_locDstSize, dstSize, RL_SHADER_UNIFORM_IVEC2, 1);
        // At least four mip levels exist (minimum input 8x8). Keep the inactive
        // binding on a distinct, valid mip for the seed and odd tail passes.
        rlvkBindComputeStorageImage(0, dst.id, m, false);
        rlvkBindComputeStorageImage(1, dst.id, m ? m - 1 : 2, false);
        rlvkBindComputeStorageImage(2, dst.id, paired ? m + 1 : 0, false);
        rlComputeShaderDispatch((unsigned int)((groupW + 7) / 8), (unsigned int)((groupH + 7) / 8), 1);
        prevW = groupW;
        prevH = groupH;
    }
    rlDisableShader();
    rlvkMemoryBarrierImage(dst.id, true);

    // Consumers use one common LOD limit. Do not expose unbuilt old levels.
    s_prevValid = s_currValid && s_builtMips >= buildMips;
    s_currIdx = nextIdx;
    s_currValid = true;
    s_builtMips = buildMips;
    return true;
#else
    (void)linearDepth; (void)maxMips;
    return false;
#endif
}

bool HiZ_Build(Texture2D linearDepth)
{
    return HiZ_BuildMaxMips(linearDepth, 0);
}

Texture2D HiZ_BuildFirstMinLevel(Texture2D linearDepth)
{
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_firstMinProg || s_firstMinSrcTex < 0 || s_firstMinAllocFailed || !linearDepth.id ||
        linearDepth.width < 8 || linearDepth.height < 8 ||
        !rlvkLoadTexture2DMips || !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage)
        return (Texture2D){0};

    int width = linearDepth.width / 2;
    int height = linearDepth.height / 2;
    if (s_firstMinLevel.width != width || s_firstMinLevel.height != height) {
        unsigned int id = rlvkLoadTexture2DMips(width, height, s_format, 1);
        if (!id) {
            s_firstMinAllocFailed = true;
            return (Texture2D){0};
        }
        if (s_firstMinLevel.id) rlUnloadTexture(s_firstMinLevel.id);
        s_firstMinLevel = (Texture2D){.id = id, .width = width, .height = height,
                                      .mipmaps = 1, .format = s_format};
        SetTextureFilter(s_firstMinLevel, TEXTURE_FILTER_POINT);
        SetTextureWrap(s_firstMinLevel, TEXTURE_WRAP_CLAMP);
    }

    rlEnableShader(s_firstMinProg);
    rlSetUniformSampler(s_firstMinSrcTex, linearDepth.id);
    rlvkBindComputeStorageImage(0, s_firstMinLevel.id, 0, false);
    rlComputeShaderDispatch((unsigned int)((width + 7) / 8), (unsigned int)((height + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_firstMinLevel.id, true);
    return s_firstMinLevel;
#else
    (void)linearDepth;
    return (Texture2D){0};
#endif
}

bool HiZ_IsReady(void) { return s_currValid && s_pyramids[s_currIdx].id != 0; }
bool HiZ_HasPrevious(void) { return s_prevValid && s_pyramids[1 - s_currIdx].id != 0; }
Texture2D HiZ_GetCurrentTexture(void) { return s_currValid ? s_pyramids[s_currIdx] : (Texture2D){0}; }
Texture2D HiZ_GetPreviousTexture(void) { return s_prevValid ? s_pyramids[1 - s_currIdx] : (Texture2D){0}; }
int HiZ_GetMipCount(void) { return s_currValid ? s_builtMips : 0; }
int HiZ_GetWidth(void) { return s_width; }
int HiZ_GetHeight(void) { return s_height; }
