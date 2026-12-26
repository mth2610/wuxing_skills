// core/gfx_settings.c
#include "core/gfx_settings.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#if defined(_MSC_VER)
__declspec(dllimport) int __stdcall MoveFileExA(const char *, const char *, unsigned long);
#else
__attribute__((dllimport)) int __stdcall MoveFileExA(const char *, const char *, unsigned long);
#endif
#elif defined(__unix__) || defined(__APPLE__)
#include <sys/stat.h>
#include <sys/types.h>
#endif

static const float kRenderScaleRungs[GFX_RENDER_SCALE_COUNT] = {
    0.68f, 0.72f, 0.78f, 0.85f, 0.92f, 1.00f
};

static const int kFpsCapOptions[GFX_FPS_CAP_COUNT] = {
    30, 45, 60, 120, 0
};

static GfxSettings s_settings;
static bool        s_initialized = false;
static bool        s_persistenceEnabled = true;
static char        s_savePath[512] = GFX_SETTINGS_DEFAULT_PATH;
static uint32_t    s_revision = 1u;
static uint32_t    s_saveCount = 0u;

static void CopyStrBounded(char *dst, size_t dstCap, const char *src) {
    if (!dst || dstCap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t i = 0;
    for (; i + 1 < dstCap && src[i] != '\0'; ++i)
        dst[i] = src[i];
    dst[i] = '\0';
}

static bool StrEqIgnoreCase(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static void EnsureParentDirs(const char *filePath) {
    if (!filePath || !filePath[0]) return;
    size_t len = strlen(filePath);
    if (len == 0 || len >= 500) return;

    char dirBuf[512];
    memcpy(dirBuf, filePath, len + 1);
    for (size_t i = 1; i < len; ++i) {
        if (dirBuf[i] == '/' || dirBuf[i] == '\\') {
#if defined(_WIN32)
            if (i == 2 && dirBuf[1] == ':') continue;
#endif
            char saved = dirBuf[i];
            dirBuf[i] = '\0';
            if (dirBuf[0] != '\0') {
#if defined(_WIN32)
                (void)_mkdir(dirBuf);
#elif defined(__unix__) || defined(__APPLE__)
                (void)mkdir(dirBuf, 0755);
#endif
            }
            dirBuf[i] = saved;
        }
    }
}

float GfxSettings_GetRenderScaleRung(int index) {
    if (index < 0) index = 0;
    if (index >= GFX_RENDER_SCALE_COUNT) index = GFX_RENDER_SCALE_COUNT - 1;
    return kRenderScaleRungs[index];
}

int GfxSettings_GetRenderScaleIndex(float scale) {
    if (!isfinite(scale)) return GFX_RENDER_SCALE_COUNT - 1;
    int best = 0;
    float bestDiff = fabsf(kRenderScaleRungs[0] - scale);
    for (int i = 1; i < GFX_RENDER_SCALE_COUNT; ++i) {
        float d = fabsf(kRenderScaleRungs[i] - scale);
        if (d < bestDiff) {
            bestDiff = d;
            best = i;
        }
    }
    return best;
}

float GfxSettings_SnapRenderScale(float scale) {
    return kRenderScaleRungs[GfxSettings_GetRenderScaleIndex(scale)];
}

int GfxSettings_GetFpsCapOption(int index) {
    if (index < 0) index = 0;
    if (index >= GFX_FPS_CAP_COUNT) index = GFX_FPS_CAP_COUNT - 1;
    return kFpsCapOptions[index];
}

int GfxSettings_SanitizeFpsCap(int fpsCap) {
    if (fpsCap <= 0) return 0;
    int best = kFpsCapOptions[0];
    int bestDiff = abs(fpsCap - best);
    for (int i = 1; i < GFX_FPS_CAP_COUNT; ++i) {
        if (kFpsCapOptions[i] == 0) continue;
        int d = abs(fpsCap - kFpsCapOptions[i]);
        if (d < bestDiff) {
            bestDiff = d;
            best = kFpsCapOptions[i];
        }
    }
    return best;
}

int GfxSettings_GetFpsCapIndex(int fpsCap) {
    int clean = GfxSettings_SanitizeFpsCap(fpsCap);
    for (int i = 0; i < GFX_FPS_CAP_COUNT; ++i) {
        if (kFpsCapOptions[i] == clean) return i;
    }
    return 2; // 60 FPS fallback
}

static GfxQuality PlatformDefaultBaseTier(void) {
#if defined(__ANDROID__)
    return GFX_MED;
#else
    return GFX_HIGH;
#endif
}

static void FillForTier(GfxSettings *out, GfxQuality tier) {
    memset(out, 0, sizeof(*out));
    out->version = GFX_SETTINGS_VERSION;
    out->fpsCap = 60;
    out->tonemapMode = 0; // ACES baseline
    out->bloomEnabled = true;
    out->dofEnabled = false;
    out->motionBlurEnabled = false;
    out->autoQuality = false;
    out->adaptiveScale = false;

    if (tier <= GFX_LOW) {
        out->preset = GFX_PRESET_LOW;
        out->baseQuality = GFX_LOW;
        out->renderScale = 0.68f;
        out->shadowQuality = GFX_SHADOW_LOW;
        out->contactShadows = false;
        out->gtaoEnabled = false;
        out->ssrEnabled = false;
        out->ssgiEnabled = false;
        out->fogQuality = GFX_FOG_HEIGHT;
        out->volumetricClouds = false;
        out->aaMode = GFX_AA_FXAA;
    } else if (tier == GFX_MED) {
        out->preset = GFX_PRESET_MED;
        out->baseQuality = GFX_MED;
        out->renderScale = 0.78f;
        out->shadowQuality = GFX_SHADOW_MED;
        out->contactShadows = false;
        out->gtaoEnabled = false;
        out->ssrEnabled = false;
        out->ssgiEnabled = false;
        out->fogQuality = GFX_FOG_HEIGHT;
        out->volumetricClouds = false;
        out->aaMode = GFX_AA_FXAA;
    } else if (tier == GFX_HIGH) {
        out->preset = GFX_PRESET_HIGH;
        out->baseQuality = GFX_HIGH;
        out->renderScale = 1.00f;
        out->shadowQuality = GFX_SHADOW_HIGH;
        out->contactShadows = true;
        out->gtaoEnabled = true;
        out->ssrEnabled = true;
        out->ssgiEnabled = false;
        out->fogQuality = GFX_FOG_VOLUMETRIC;
        out->volumetricClouds = false;
        out->aaMode = GFX_AA_TAA;
    } else {
        out->preset = GFX_PRESET_ULTRA;
        out->baseQuality = GFX_ULTRA;
        out->renderScale = 1.00f;
        out->shadowQuality = GFX_SHADOW_ULTRA;
        out->contactShadows = true;
        out->gtaoEnabled = true;
        out->ssrEnabled = true;
        out->ssgiEnabled = true;
        out->fogQuality = GFX_FOG_VOLUMETRIC;
        out->volumetricClouds = true;
        out->aaMode = GFX_AA_TAA;
    }
}

GfxPreset GfxSettings_DefaultPreset(void) {
#if defined(__ANDROID__)
    return GFX_PRESET_MED;
#else
    return GFX_PRESET_HIGH;
#endif
}

void GfxSettings_FillPreset(GfxSettings *out, GfxPreset preset) {
    if (!out) return;
    switch (preset) {
        case GFX_PRESET_AUTO:
            FillForTier(out, PlatformDefaultBaseTier());
            out->preset = GFX_PRESET_AUTO;
            out->autoQuality = true;
            out->adaptiveScale = true;
            break;
        case GFX_PRESET_LOW:
            FillForTier(out, GFX_LOW);
            break;
        case GFX_PRESET_MED:
            FillForTier(out, GFX_MED);
            break;
        case GFX_PRESET_HIGH:
            FillForTier(out, GFX_HIGH);
            break;
        case GFX_PRESET_ULTRA:
            FillForTier(out, GFX_ULTRA);
            break;
        case GFX_PRESET_CUSTOM:
        default:
            FillForTier(out, PlatformDefaultBaseTier());
            break;
    }
}

static void SanitizeSettings(GfxSettings *s) {
    if (!s) return;
    s->version = GFX_SETTINGS_VERSION;
    if (s->baseQuality < GFX_LOW) s->baseQuality = GFX_LOW;
    if (s->baseQuality > GFX_ULTRA) s->baseQuality = GFX_ULTRA;
    s->renderScale = GfxSettings_SnapRenderScale(s->renderScale);
    s->fpsCap = GfxSettings_SanitizeFpsCap(s->fpsCap);
    if (s->shadowQuality < GFX_SHADOW_OFF) s->shadowQuality = GFX_SHADOW_OFF;
    if (s->shadowQuality > GFX_SHADOW_ULTRA) s->shadowQuality = GFX_SHADOW_ULTRA;
    if (s->fogQuality < GFX_FOG_OFF) s->fogQuality = GFX_FOG_OFF;
    if (s->fogQuality > GFX_FOG_VOLUMETRIC) s->fogQuality = GFX_FOG_VOLUMETRIC;
    if (s->aaMode < GFX_AA_OFF) s->aaMode = GFX_AA_OFF;
    if (s->aaMode > GFX_AA_SMAA) s->aaMode = GFX_AA_SMAA;
    if (s->tonemapMode < 0 || s->tonemapMode > 2) s->tonemapMode = 0;
}

static bool VisualFieldsMatch(const GfxSettings *a, const GfxSettings *b) {
    return a->baseQuality == b->baseQuality &&
           a->autoQuality == b->autoQuality &&
           fabsf(a->renderScale - b->renderScale) < 0.005f &&
           a->adaptiveScale == b->adaptiveScale &&
           a->shadowQuality == b->shadowQuality &&
           a->contactShadows == b->contactShadows &&
           a->gtaoEnabled == b->gtaoEnabled &&
           a->ssrEnabled == b->ssrEnabled &&
           a->ssgiEnabled == b->ssgiEnabled &&
           a->fogQuality == b->fogQuality &&
           a->volumetricClouds == b->volumetricClouds &&
           a->aaMode == b->aaMode &&
           a->tonemapMode == b->tonemapMode &&
           a->bloomEnabled == b->bloomEnabled &&
           a->dofEnabled == b->dofEnabled &&
           a->motionBlurEnabled == b->motionBlurEnabled;
}

GfxPreset GfxSettings_DetectPreset(const GfxSettings *s) {
    if (!s) return GFX_PRESET_CUSTOM;
    static const GfxPreset kCandidates[] = {
        GFX_PRESET_AUTO, GFX_PRESET_LOW, GFX_PRESET_MED, GFX_PRESET_HIGH, GFX_PRESET_ULTRA
    };
    for (size_t i = 0; i < sizeof(kCandidates) / sizeof(kCandidates[0]); ++i) {
        GfxSettings ref;
        GfxSettings_FillPreset(&ref, kCandidates[i]);
        if (VisualFieldsMatch(s, &ref)) {
            return kCandidates[i];
        }
    }
    return GFX_PRESET_CUSTOM;
}

static void PushToGfxQuality(const GfxSettings *s) {
    if (!s) return;
    GfxQuality_Set(s->baseQuality);
    GfxQuality_SetAuto(s->autoQuality);
}

static void EnsureInit(void) {
    if (!s_initialized) {
        GfxSettings_FillPreset(&s_settings, GfxSettings_DefaultPreset());
        s_initialized = true;
    }
}

void GfxSettings_SetPersistenceEnabled(bool enabled) {
    s_persistenceEnabled = enabled;
}

bool GfxSettings_IsPersistenceEnabled(void) {
    return s_persistenceEnabled;
}

void GfxSettings_InitGlobal(const char *savePath) {
    if (savePath && savePath[0]) {
        CopyStrBounded(s_savePath, sizeof(s_savePath), savePath);
    } else {
        CopyStrBounded(s_savePath, sizeof(s_savePath), GFX_SETTINGS_DEFAULT_PATH);
    }

    GfxSettings_FillPreset(&s_settings, GfxSettings_DefaultPreset());
    s_initialized = true;

    if (s_persistenceEnabled) {
        GfxSettings loaded;
        if (GfxSettings_LoadFromFile(&loaded, s_savePath)) {
            s_settings = loaded;
        }
    }

    // Honor WUXING_GFX_QUALITY environment override without mutating saved file on disk.
    const char *envQ = getenv("WUXING_GFX_QUALITY");
    if (envQ && envQ[0] != '\0') {
        if (StrEqIgnoreCase(envQ, "auto")) {
            int savedFps = s_settings.fpsCap;
            GfxSettings_FillPreset(&s_settings, GFX_PRESET_AUTO);
            s_settings.fpsCap = savedFps;
            PushToGfxQuality(&s_settings);
        } else if (StrEqIgnoreCase(envQ, "unlit") || StrEqIgnoreCase(envQ, "off") ||
                   StrEqIgnoreCase(envQ, "0")) {
            GfxQuality_Set(GFX_UNLIT);
        } else {
            GfxQuality q = GfxQuality_Default();
            int savedFps = s_settings.fpsCap;
            GfxPreset p = (q <= GFX_LOW) ? GFX_PRESET_LOW
                        : (q == GFX_MED) ? GFX_PRESET_MED
                        : (q == GFX_HIGH) ? GFX_PRESET_HIGH
                        : GFX_PRESET_ULTRA;
            GfxSettings_FillPreset(&s_settings, p);
            s_settings.fpsCap = savedFps;
            PushToGfxQuality(&s_settings);
        }
    } else {
        PushToGfxQuality(&s_settings);
    }
    s_revision++;
}

const GfxSettings *GfxSettings_Get(void) {
    EnsureInit();
    return &s_settings;
}

uint32_t GfxSettings_GetRevision(void) { return s_revision; }
uint32_t GfxSettings_GetSaveCount(void) { return s_saveCount; }

void GfxSettings_ApplyPreset(GfxPreset preset) {
    EnsureInit();
    int keepFps = s_settings.fpsCap;
    if (preset == GFX_PRESET_CUSTOM) {
        s_settings.preset = GFX_PRESET_CUSTOM;
    } else {
        GfxSettings_FillPreset(&s_settings, preset);
        s_settings.fpsCap = GfxSettings_SanitizeFpsCap(keepFps);
    }
    PushToGfxQuality(&s_settings);
    s_revision++;
    if (s_persistenceEnabled) {
        GfxSettings_SaveGlobal();
    }
}

void GfxSettings_UpdateCustom(const GfxSettings *next) {
    EnsureInit();
    if (!next) return;
    GfxSettings clean = *next;
    SanitizeSettings(&clean);
    clean.preset = GfxSettings_DetectPreset(&clean);
    s_settings = clean;
    PushToGfxQuality(&s_settings);
    s_revision++;
    if (s_persistenceEnabled) {
        GfxSettings_SaveGlobal();
    }
}

void GfxSettings_SetFpsCap(int fpsCap) {
    EnsureInit();
    int clean = GfxSettings_SanitizeFpsCap(fpsCap);
    if (s_settings.fpsCap == clean) return;
    s_settings.fpsCap = clean;
    s_revision++;
    if (s_persistenceEnabled) {
        GfxSettings_SaveGlobal();
    }
}

void GfxSettings_SetTonemapMode(int tonemapMode) {
    EnsureInit();
    GfxSettings next = s_settings;
    next.tonemapMode = (tonemapMode < 0 || tonemapMode > 2) ? 0 : tonemapMode;
    GfxSettings_UpdateCustom(&next);
}

void GfxSettings_SetDoFEnabled(bool enabled) {
    EnsureInit();
    GfxSettings next = s_settings;
    next.dofEnabled = enabled;
    GfxSettings_UpdateCustom(&next);
}

void GfxSettings_SetMotionBlurEnabled(bool enabled) {
    EnsureInit();
    GfxSettings next = s_settings;
    next.motionBlurEnabled = enabled;
    GfxSettings_UpdateCustom(&next);
}

void GfxSettings_ResetDefaults(void) {
    EnsureInit();
    GfxSettings_FillPreset(&s_settings, GfxSettings_DefaultPreset());
    PushToGfxQuality(&s_settings);
    s_revision++;
    if (s_persistenceEnabled) {
        GfxSettings_SaveGlobal();
    }
}

void GfxSettings_SyncFromAutoQuality(GfxQuality resolvedTier) {
    EnsureInit();
    if (!s_settings.autoQuality || resolvedTier < GFX_LOW || resolvedTier > GFX_ULTRA) return;
    if (s_settings.baseQuality == resolvedTier) return;
    int keepFps = s_settings.fpsCap;
    bool keepAdaptive = s_settings.adaptiveScale;
    FillForTier(&s_settings, resolvedTier);
    s_settings.preset = GFX_PRESET_AUTO;
    s_settings.autoQuality = true;
    s_settings.adaptiveScale = keepAdaptive;
    s_settings.fpsCap = keepFps;
    s_revision++;
}

void GfxSettings_SyncFromExternalQuality(GfxQuality externalTier) {
    EnsureInit();
    if (externalTier < GFX_LOW || externalTier > GFX_ULTRA) {
        // Diagnostic GFX_UNLIT: do not clobber saved preset fields, just bump revision
        s_revision++;
        return;
    }
    int keepFps = s_settings.fpsCap;
    FillForTier(&s_settings, externalTier);
    s_settings.fpsCap = keepFps;
    s_revision++;
}

bool GfxSettings_NeedsHiZ(void) {
    EnsureInit();
    return s_settings.ssrEnabled || s_settings.ssgiEnabled;
}

bool GfxSettings_NeedsGBuffer(void) {
    EnsureInit();
    return s_settings.ssrEnabled || s_settings.ssgiEnabled || s_settings.motionBlurEnabled;
}

bool GfxSettings_HasVulkanCompute(void) {
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
    return true;
#else
    return false;
#endif
}

float GfxSettings_EstimateGpuLoad01(const GfxSettings *s) {
    if (!s) return 0.5f;
    float score = 0.0f;
    // Base tier (0.06 .. 0.24)
    score += 0.06f * (float)(s->baseQuality >= GFX_LOW ? (int)s->baseQuality : 1);
    // Pixel fill scales quadratically with render scale (~0.02 .. 0.18)
    float scaleSq = s->renderScale * s->renderScale;
    score += 0.18f * fmaxf(0.0f, (scaleSq - 0.40f) / 0.60f);
    // Shadows (0.0 .. 0.12)
    score += 0.03f * (float)s->shadowQuality;
    // Compute & post passes
    if (s->contactShadows)   score += 0.035f;
    if (s->gtaoEnabled)      score += 0.045f;
    if (s->ssrEnabled)       score += 0.07f;
    if (s->ssgiEnabled)      score += 0.13f;
    if (s->fogQuality == GFX_FOG_HEIGHT)     score += 0.015f;
    if (s->fogQuality == GFX_FOG_VOLUMETRIC) score += 0.055f;
    if (s->volumetricClouds) score += 0.09f;
    if (s->aaMode == GFX_AA_FXAA) score += 0.015f;
    if (s->aaMode == GFX_AA_SMAA) score += 0.025f;
    if (s->aaMode == GFX_AA_TAA)  score += 0.035f;
    if (s->bloomEnabled)     score += 0.025f;
    if (s->dofEnabled)       score += 0.04f;
    if (s->motionBlurEnabled) score += 0.03f;
    if (score < 0.05f) score = 0.05f;
    if (score > 1.00f) score = 1.00f;
    return score;
}

// -----------------------------------------------------------------------------
// Bounded Stack-Only JSON Serializer / Parser (zero malloc)
// -----------------------------------------------------------------------------

static const char *SkipWs(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
    return p;
}

static const char *ParseStringToken(const char *p, char *dst, size_t dstCap) {
    if (!p || *p != '"') return NULL;
    ++p;
    size_t n = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) {
            ++p;
        }
        if (dst && n + 1 < dstCap) dst[n++] = *p;
        ++p;
    }
    if (*p != '"') return NULL;
    if (dst && dstCap > 0) dst[n] = '\0';
    return p + 1;
}

static const char *SkipValue(const char *p) {
    p = SkipWs(p);
    if (!*p) return p;
    if (*p == '"') {
        const char *end = ParseStringToken(p, NULL, 0);
        return end ? end : p + strlen(p);
    }
    if (*p == '{' || *p == '[') {
        char open = *p, close = (open == '{') ? '}' : ']';
        int depth = 0;
        while (*p) {
            if (*p == '"') {
                const char *s = ParseStringToken(p, NULL, 0);
                if (!s) return p + strlen(p);
                p = s;
                continue;
            }
            if (*p == open) depth++;
            else if (*p == close) { depth--; if (depth == 0) return p + 1; }
            ++p;
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' &&
           *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') {
        ++p;
    }
    return p;
}

static const char *ParseIntVal(const char *p, int *outVal, bool *ok) {
    p = SkipWs(p);
    *ok = false;
    if (strncmp(p, "true", 4) == 0)  { *outVal = 1; *ok = true; return p + 4; }
    if (strncmp(p, "false", 5) == 0) { *outVal = 0; *ok = true; return p + 5; }
    char *end = NULL;
    long v = strtol(p, &end, 10);
    if (end && end != p) {
        *outVal = (int)v;
        *ok = true;
        return end;
    }
    return SkipValue(p);
}

static const char *ParseFloatVal(const char *p, float *outVal, bool *ok) {
    p = SkipWs(p);
    *ok = false;
    char *end = NULL;
    double v = strtod(p, &end);
    if (end && end != p && isfinite(v)) {
        *outVal = (float)v;
        *ok = true;
        return end;
    }
    return SkipValue(p);
}

bool GfxSettings_LoadFromFile(GfxSettings *out, const char *filePath) {
    if (!out || !filePath || !filePath[0]) return false;

    FILE *f = fopen(filePath, "rb");
    if (!f) return false;

    char buf[4096];
    size_t nread = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    if (nread == 0) return false;
    buf[nread] = '\0';

    const char *p = SkipWs(buf);
    if (*p != '{') return false;
    ++p;

    GfxSettings tmp;
    GfxSettings_FillPreset(&tmp, GfxSettings_DefaultPreset());
    int parsedFields = 0;

    while (*p) {
        p = SkipWs(p);
        if (*p == '}') break;
        if (*p == ',') { ++p; continue; }

        char key[64];
        const char *afterKey = ParseStringToken(p, key, sizeof(key));
        if (!afterKey) return false;
        p = SkipWs(afterKey);
        if (*p != ':') return false;
        ++p;
        p = SkipWs(p);

        int iv = 0;
        float fv = 0.0f;
        bool ok = false;

        if (strcmp(key, "version") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.version = iv; parsedFields++; }
        } else if (strcmp(key, "preset") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok && iv >= GFX_PRESET_AUTO && iv <= GFX_PRESET_CUSTOM) {
                tmp.preset = (GfxPreset)iv;
                parsedFields++;
            }
        } else if (strcmp(key, "baseQuality") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.baseQuality = (GfxQuality)iv; parsedFields++; }
        } else if (strcmp(key, "autoQuality") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.autoQuality = (iv != 0); parsedFields++; }
        } else if (strcmp(key, "renderScale") == 0) {
            p = ParseFloatVal(p, &fv, &ok);
            if (ok) { tmp.renderScale = fv; parsedFields++; }
        } else if (strcmp(key, "adaptiveScale") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.adaptiveScale = (iv != 0); parsedFields++; }
        } else if (strcmp(key, "fpsCap") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.fpsCap = iv; parsedFields++; }
        } else if (strcmp(key, "shadowQuality") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.shadowQuality = (GfxShadowLevel)iv; parsedFields++; }
        } else if (strcmp(key, "contactShadows") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.contactShadows = (iv != 0); parsedFields++; }
        } else if (strcmp(key, "gtaoEnabled") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.gtaoEnabled = (iv != 0); parsedFields++; }
        } else if (strcmp(key, "ssrEnabled") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.ssrEnabled = (iv != 0); parsedFields++; }
        } else if (strcmp(key, "ssgiEnabled") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.ssgiEnabled = (iv != 0); parsedFields++; }
        } else if (strcmp(key, "fogQuality") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.fogQuality = (GfxFogLevel)iv; parsedFields++; }
        } else if (strcmp(key, "volumetricClouds") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.volumetricClouds = (iv != 0); parsedFields++; }
        } else if (strcmp(key, "aaMode") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.aaMode = (GfxAAMode)iv; parsedFields++; }
        } else if (strcmp(key, "tonemapMode") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.tonemapMode = iv; parsedFields++; }
        } else if (strcmp(key, "bloomEnabled") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.bloomEnabled = (iv != 0); parsedFields++; }
        } else if (strcmp(key, "dofEnabled") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.dofEnabled = (iv != 0); parsedFields++; }
        } else if (strcmp(key, "motionBlurEnabled") == 0) {
            p = ParseIntVal(p, &iv, &ok);
            if (ok) { tmp.motionBlurEnabled = (iv != 0); parsedFields++; }
        } else {
            p = SkipValue(p);
        }
    }

    if (parsedFields <= 0) return false;
    SanitizeSettings(&tmp);
    tmp.preset = GfxSettings_DetectPreset(&tmp);
    *out = tmp;
    return true;
}

bool GfxSettings_SaveToFile(const GfxSettings *s, const char *filePath) {
    if (!s || !filePath || !filePath[0]) return false;
    size_t len = strlen(filePath);
    if (len >= 506) return false;

    char tempPath[512];
    memcpy(tempPath, filePath, len);
    memcpy(tempPath + len, ".tmp", 5);

    EnsureParentDirs(filePath);
    FILE *f = fopen(tempPath, "wb");
    if (!f) return false;

    int rc = fprintf(f,
        "{\n"
        "  \"version\": %d,\n"
        "  \"preset\": %d,\n"
        "  \"baseQuality\": %d,\n"
        "  \"autoQuality\": %d,\n"
        "  \"renderScale\": %.2f,\n"
        "  \"adaptiveScale\": %d,\n"
        "  \"fpsCap\": %d,\n"
        "  \"shadowQuality\": %d,\n"
        "  \"contactShadows\": %d,\n"
        "  \"gtaoEnabled\": %d,\n"
        "  \"ssrEnabled\": %d,\n"
        "  \"ssgiEnabled\": %d,\n"
        "  \"fogQuality\": %d,\n"
        "  \"volumetricClouds\": %d,\n"
        "  \"aaMode\": %d,\n"
        "  \"tonemapMode\": %d,\n"
        "  \"bloomEnabled\": %d,\n"
        "  \"dofEnabled\": %d,\n"
        "  \"motionBlurEnabled\": %d\n"
        "}\n",
        GFX_SETTINGS_VERSION,
        (int)s->preset,
        (int)s->baseQuality,
        s->autoQuality ? 1 : 0,
        s->renderScale,
        s->adaptiveScale ? 1 : 0,
        s->fpsCap,
        (int)s->shadowQuality,
        s->contactShadows ? 1 : 0,
        s->gtaoEnabled ? 1 : 0,
        s->ssrEnabled ? 1 : 0,
        s->ssgiEnabled ? 1 : 0,
        (int)s->fogQuality,
        s->volumetricClouds ? 1 : 0,
        (int)s->aaMode,
        s->tonemapMode,
        s->bloomEnabled ? 1 : 0,
        s->dofEnabled ? 1 : 0,
        s->motionBlurEnabled ? 1 : 0);

    bool flushOk = (rc > 0) && (fflush(f) == 0);
    bool closeOk = (fclose(f) == 0);
    if (!flushOk || !closeOk) {
        (void)remove(tempPath);
        return false;
    }

#if defined(_WIN32)
    if (!MoveFileExA(tempPath, filePath, 1u /*MOVEFILE_REPLACE_EXISTING*/)) {
        (void)remove(tempPath);
        return false;
    }
#else
    if (rename(tempPath, filePath) != 0) {
        (void)remove(tempPath);
        return false;
    }
#endif
    return true;
}

bool GfxSettings_SaveGlobal(void) {
    EnsureInit();
    if (!s_persistenceEnabled) return true;
    bool ok = GfxSettings_SaveToFile(&s_settings, s_savePath);
    if (ok) s_saveCount++;
    return ok;
}
