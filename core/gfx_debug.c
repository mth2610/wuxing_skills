#include "core/gfx_debug.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static GfxDebugState s_dbg = {
    .view = GFX_DEBUG_NONE,
    .lockGrassLod = -1,
};
static bool s_dbgInitialized = false;

static const char *const kViewNames[GFX_DEBUG_COUNT] = {
    [GFX_DEBUG_NONE]             = "none",
    [GFX_DEBUG_SOLID_WHITE]      = "solid_white",
    [GFX_DEBUG_ALBEDO]           = "albedo",
    [GFX_DEBUG_WORLD_NORMAL]     = "normal",
    [GFX_DEBUG_DIRECT_DIFFUSE]   = "diffuse",
    [GFX_DEBUG_INDIRECT_DIFFUSE] = "indirect",
    [GFX_DEBUG_SPECULAR]         = "specular",
    [GFX_DEBUG_SHADOW]           = "shadow",
    [GFX_DEBUG_CASCADE_LOD]      = "lod",
    [GFX_DEBUG_AO_BUFFER]        = "ao",
    [GFX_DEBUG_CLUMP_TIER]       = "clump",
    [GFX_DEBUG_VELOCITY]         = "velocity",
    [GFX_DEBUG_REPROJ_HISTORY]   = "history",
    [GFX_DEBUG_WATER_DEPTH]      = "water_depth",
    [GFX_DEBUG_WATER_FRESNEL]    = "water_fresnel",
    [GFX_DEBUG_WATER_REFLECTION] = "water_reflect",
    [GFX_DEBUG_HDR_PRE_TONEMAP]  = "hdr",
    [GFX_DEBUG_GRAYBOX]          = "graybox",
};

static bool StrEqualsNoCase(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool EnvFlagOn(const char *name)
{
    const char *v = getenv(name);
    return v && v[0] != '\0' && strcmp(v, "0") != 0 && !StrEqualsNoCase(v, "false");
}

static GfxDebugView ParseViewString(const char *s)
{
    if (!s || s[0] == '\0') return GFX_DEBUG_NONE;
    if (isdigit((unsigned char)s[0])) {
        int id = atoi(s);
        if (id >= 0 && id < (int)GFX_DEBUG_COUNT) return (GfxDebugView)id;
        return GFX_DEBUG_NONE;
    }
    for (int i = 0; i < (int)GFX_DEBUG_COUNT; ++i) {
        if (StrEqualsNoCase(s, kViewNames[i])) return (GfxDebugView)i;
    }
    if (StrEqualsNoCase(s, "white") || StrEqualsNoCase(s, "coverage")) return GFX_DEBUG_SOLID_WHITE;
    if (StrEqualsNoCase(s, "world_normal")) return GFX_DEBUG_WORLD_NORMAL;
    if (StrEqualsNoCase(s, "direct")) return GFX_DEBUG_DIRECT_DIFFUSE;
    if (StrEqualsNoCase(s, "gtao") || StrEqualsNoCase(s, "ssao")) return GFX_DEBUG_AO_BUFFER;
    if (StrEqualsNoCase(s, "cascade")) return GFX_DEBUG_CASCADE_LOD;
    if (StrEqualsNoCase(s, "tier") || StrEqualsNoCase(s, "variant")) return GFX_DEBUG_CLUMP_TIER;
    if (StrEqualsNoCase(s, "vel")) return GFX_DEBUG_VELOCITY;
    if (StrEqualsNoCase(s, "reproj")) return GFX_DEBUG_REPROJ_HISTORY;
    if (StrEqualsNoCase(s, "grey") || StrEqualsNoCase(s, "gray")) return GFX_DEBUG_GRAYBOX;
    return GFX_DEBUG_NONE;
}

static void EnsureInit(void)
{
    if (s_dbgInitialized) return;
    s_dbgInitialized = true;
    s_dbg.view            = ParseViewString(getenv("WUXING_DEBUG_VIEW"));
    s_dbg.noGtao          = EnvFlagOn("WUXING_DEBUG_NO_GTAO");
    s_dbg.noMatAo         = EnvFlagOn("WUXING_DEBUG_NO_MAT_AO");
    s_dbg.noGrassShadow   = EnvFlagOn("WUXING_DEBUG_NO_GRASS_SHADOW");
    s_dbg.indirectOnly    = EnvFlagOn("WUXING_DEBUG_INDIRECT_ONLY") || (s_dbg.view == GFX_DEBUG_INDIRECT_DIFFUSE);
    s_dbg.noGrade         = EnvFlagOn("WUXING_DEBUG_NO_GRADE");
    s_dbg.noTonemap       = EnvFlagOn("WUXING_DEBUG_NO_TONEMAP") || (s_dbg.view == GFX_DEBUG_HDR_PRE_TONEMAP);
    s_dbg.freezeWind      = EnvFlagOn("WUXING_DEBUG_FREEZE_WIND");
    s_dbg.flatWaterNormal = EnvFlagOn("WUXING_DEBUG_FLAT_WATER_NORMAL");
    s_dbg.noSharpen       = EnvFlagOn("WUXING_DEBUG_NO_SHARPEN");
    const char *lodEnv    = getenv("WUXING_DEBUG_LOCK_GRASS_LOD");
    if (lodEnv && lodEnv[0] != '\0') {
        int lod = atoi(lodEnv);
        if (lod >= 0 && lod <= 2) s_dbg.lockGrassLod = lod;
    }
}

const GfxDebugState *GfxDebug_Get(void)
{
    EnsureInit();
    return &s_dbg;
}

GfxDebugView GfxDebug_GetView(void)
{
    EnsureInit();
    return s_dbg.view;
}

uint32_t GfxDebug_GetShaderFlags(void)
{
    EnsureInit();
    uint32_t f = 0u;
    if (s_dbg.noMatAo)         f |= GFX_DEBUG_FLAG_NO_MAT_AO;
    if (s_dbg.indirectOnly)    f |= GFX_DEBUG_FLAG_INDIRECT_ONLY;
    if (s_dbg.flatWaterNormal) f |= GFX_DEBUG_FLAG_FLAT_WATER_NORM;
    if (s_dbg.freezeWind)      f |= GFX_DEBUG_FLAG_FREEZE_WIND;
    return f;
}

void GfxDebug_SetView(GfxDebugView view)
{
    EnsureInit();
    if ((int)view < 0 || (int)view >= (int)GFX_DEBUG_COUNT) view = GFX_DEBUG_NONE;
    s_dbg.view = view;
}

void GfxDebug_CycleView(int delta)
{
    EnsureInit();
    int next = ((int)s_dbg.view + delta) % (int)GFX_DEBUG_COUNT;
    if (next < 0) next += (int)GFX_DEBUG_COUNT;
    s_dbg.view = (GfxDebugView)next;
}

const char *GfxDebug_GetViewName(GfxDebugView view)
{
    if ((int)view < 0 || (int)view >= (int)GFX_DEBUG_COUNT) return "none";
    return kViewNames[view];
}

bool GfxDebug_BypassPostGrading(void)
{
    EnsureInit();
    switch (s_dbg.view) {
        case GFX_DEBUG_NONE:
        case GFX_DEBUG_GRAYBOX:
        case GFX_DEBUG_INDIRECT_DIFFUSE:
        case GFX_DEBUG_HDR_PRE_TONEMAP:
            return false;
        default:
            return true;
    }
}
