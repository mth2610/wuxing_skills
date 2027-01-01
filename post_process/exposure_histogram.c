#include "post_process/exposure_histogram.h"
#include "core/gfx_quality.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
extern unsigned int rlvkLoadTexture2DMips(int width, int height, int format, int mipmaps) __attribute__((weak));
extern void rlvkBindComputeStorageImage(unsigned int slot, unsigned int texId, int mipLevel, bool layered) __attribute__((weak));
extern void rlvkMemoryBarrierImage(unsigned int texId, bool toShaderRead) __attribute__((weak));
extern void rlvkShaderBuffersPrepareWrite(const unsigned int *ids, unsigned int count) __attribute__((weak));
#endif

#define HISTOGRAM_BINS 256

static unsigned int s_histSsbo = 0;
static unsigned int s_histComp = 0;
static unsigned int s_adaptComp = 0;
static Texture2D    s_exposureTex[2];
static int          s_readIdx;
static bool         s_resultValid;
static bool         s_ready = false;
static float        s_adaptedExposure = 1.0f;

#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
static int s_locTex = -1;
static int s_locSize = -1;
static int s_locRange = -1;
static int s_locPrev = -1;
static int s_locAP = -1;
static int s_locLM = -1;

static unsigned int EH_LoadCompute(const char *path)
{
    char *code = LoadFileText(path);
    if (!code) return 0;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return 0;
    return rlLoadShaderProgramCompute(cs);
}
#endif

void ExposureHistogram_Init(void)
{
    ExposureHistogram_Shutdown();
    s_adaptedExposure = 1.0f;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips || !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage)
        return;

    s_histComp  = EH_LoadCompute("post_process/shaders/exposure_histogram.comp");
    s_adaptComp = EH_LoadCompute("post_process/shaders/exposure_adapt.comp");
    if (!s_histComp || !s_adaptComp) {
        ExposureHistogram_Shutdown();
        return;
    }

    // Locations are program-specific and refreshed on every successful init.
    s_locTex = rlGetLocationUniform(s_histComp, "u_bgHdrTex");
    s_locSize = rlGetLocationUniform(s_histComp, "u_imgSize");
    s_locRange = rlGetLocationUniform(s_histComp, "u_logRange");
    s_locPrev = rlGetLocationUniform(s_adaptComp, "u_prevExposureTex");
    s_locAP = rlGetLocationUniform(s_adaptComp, "u_adaptParams");
    s_locLM = rlGetLocationUniform(s_adaptComp, "u_logMeta");

    uint32_t zeros[HISTOGRAM_BINS];
    memset(zeros, 0, sizeof(zeros));
    s_histSsbo = rlLoadShaderBuffer(sizeof(zeros), zeros, RL_DYNAMIC_COPY);
    int fmt = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    if (!s_histSsbo || !rlGetTextureIdDefault()) {
        ExposureHistogram_Shutdown();
        return;
    }
    for (int i = 0; i < 2; ++i) {
        unsigned int id = rlvkLoadTexture2DMips(1, 1, fmt, 1);
        if (!id) {
            ExposureHistogram_Shutdown();
            return;
        }
        s_exposureTex[i] = (Texture2D){.id = id, .width = 1, .height = 1, .mipmaps = 1, .format = fmt};
        SetTextureFilter(s_exposureTex[i], TEXTURE_FILTER_POINT);
        SetTextureWrap(s_exposureTex[i], TEXTURE_WRAP_CLAMP);
    }

    s_ready = true;
    TraceLog(LOG_INFO, "EXPOSURE_HISTOGRAM: 256-bin compute log-luminance metering ready");
#endif
}

void ExposureHistogram_Shutdown(void)
{
    if (s_histSsbo)       { rlUnloadShaderBuffer(s_histSsbo); s_histSsbo = 0; }
    for (int i = 0; i < 2; ++i) {
        if (s_exposureTex[i].id) rlUnloadTexture(s_exposureTex[i].id);
        s_exposureTex[i] = (Texture2D){0};
    }
    s_readIdx = 0;
    s_resultValid = false;
    if (s_histComp)       { rlUnloadShaderProgram(s_histComp);  s_histComp = 0; }
    if (s_adaptComp)      { rlUnloadShaderProgram(s_adaptComp); s_adaptComp = 0; }
    s_ready = false;
}

void ExposureHistogram_Update(Texture2D bgHdrTex, float dt, float targetKey,
                              float speedUp, float speedDown)
{
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!s_ready || GfxQuality_Get() < GFX_HIGH || !bgHdrTex.id || bgHdrTex.width < 2 || bgHdrTex.height < 2) {
        s_resultValid = false;
        return;
    }

    uint32_t zeros[HISTOGRAM_BINS];
    memset(zeros, 0, sizeof(zeros));
    if (rlvkShaderBuffersPrepareWrite) rlvkShaderBuffersPrepareWrite(&s_histSsbo, 1);
    rlUpdateShaderBuffer(s_histSsbo, zeros, sizeof(zeros), 0);

    int imgSize[2] = { bgHdrTex.width, bgHdrTex.height };
    float logRange[4] = { -10.0f, 1.0f / 14.0f, 0.0f, 0.0f }; // [-10..+4] EV

    // Pass 1: Build 256-bin log-luminance histogram
    rlEnableShader(s_histComp);
    if (s_locTex   >= 0) rlSetUniformSampler(s_locTex, bgHdrTex.id);
    if (s_locSize  >= 0) rlSetUniform(s_locSize,  imgSize,  RL_SHADER_UNIFORM_IVEC2, 1);
    if (s_locRange >= 0) rlSetUniform(s_locRange, logRange, RL_SHADER_UNIFORM_VEC4, 1);
    rlBindShaderBuffer(s_histSsbo, 0);
    rlComputeShaderDispatch((unsigned int)((bgHdrTex.width + 15) / 16),
                            (unsigned int)((bgHdrTex.height + 15) / 16), 1);
    rlDisableShader();

    // Pass 2: Outlier-trimmed average + exponential eye adaptation -> 1x1 exposure texture
    float adaptParams[4] = {
        (dt > 0.0f && dt < 0.5f) ? dt : 0.016f,
        (isfinite(targetKey) && targetKey > 0.01f) ? targetKey : 0.18f,
        (isfinite(speedUp) && speedUp > 0.05f) ? speedUp : 2.5f,
        (isfinite(speedDown) && speedDown > 0.05f) ? speedDown : 0.8f
    };
    float logMeta[4] = { -10.0f, 14.0f, 0.10f /*lowCut*/, 0.98f /*highCut*/ };

    // The first adaptation samples raylib's white texture (exposure 1).
    // Only publish the written image after its shader-read transition.
    int writeIdx = 1 - s_readIdx;
    unsigned int previous = s_resultValid ? s_exposureTex[s_readIdx].id : rlGetTextureIdDefault();
    rlEnableShader(s_adaptComp);
    if (s_locPrev >= 0) rlSetUniformSampler(s_locPrev, previous);
    if (s_locAP   >= 0) rlSetUniform(s_locAP, adaptParams, RL_SHADER_UNIFORM_VEC4, 1);
    if (s_locLM   >= 0) rlSetUniform(s_locLM, logMeta,     RL_SHADER_UNIFORM_VEC4, 1);
    rlBindShaderBuffer(s_histSsbo, 0);
    rlvkBindComputeStorageImage(0, s_exposureTex[writeIdx].id, 0, false);
    rlComputeShaderDispatch(1, 1, 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(s_exposureTex[writeIdx].id, true);
    s_readIdx = writeIdx;
    s_resultValid = true;
#else
    (void)bgHdrTex; (void)dt; (void)targetKey; (void)speedUp; (void)speedDown;
#endif
}

bool      ExposureHistogram_IsReady(void)              { return s_ready; }
float     ExposureHistogram_GetAdaptedExposure(void)   { return s_adaptedExposure; }
Texture2D ExposureHistogram_GetExposureTexture(void)
{
    if (!s_resultValid || GfxQuality_Get() < GFX_HIGH) return (Texture2D){0};
    return s_exposureTex[s_readIdx];
}
