#include "trail_system.h"
#include "core/trails/trail_ribbon.h"
#include "core/time_fx.h" // TimeFX_Elapsed — pinned clock; GetTime() is wall clock
#include "core/force_field.h"
#include "core/motion/motion_fields.h"
#include "environment/wind/wind_system.h"
#include "core/composition/visual_composer.h"
#include "core/geometry/procedural_mesh_utils.h"
#include "core/resource_manager.h"
#include "core/vfx_render.h"
#include "core/gfx_quality.h"
#include "core/tuning.h"
#include "core/uv/surface_flow.h"
#include "environment/environment_system.h"
#include "post_process/scene_targets.h"
// core/deform/mesh_deform.h already arrives transitively via
// core/geometry/procedural_mesh_utils.h (included above) — MeshDeformField/
// MeshDeform_Apply/MeshDeformLocs are all in scope without a fresh include.
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

static void KillTrailInternal(int id);
static TrailEntity trailPool[MAX_TRAIL_PARTICLES];
static int freeListHead = -1;
static int activeCount = 0;
static int s_activeIds[MAX_TRAIL_PARTICLES];
static int s_slotListIndex[MAX_TRAIL_PARTICLES];
static unsigned int s_generation[MAX_TRAIL_PARTICLES];
static bool s_unloading;

typedef struct
{
    Vector3 right;
    Vector3 up;
} TrailCameraBasis;

static Texture2D s_tubeFlatTex = {0};
static Image s_tubeNoiseImg = {0};
static Texture2D s_globalTrailTex = {0};
void TrailSystem_SetGlobalTexture(Texture2D tex) { s_globalTrailTex = tex; }
Texture2D TrailSystem_GetGlobalTexture(void) { return s_globalTrailTex; }

/* One trail_glow.fs source, one program per blend law a trail can be drawn
 * under — body (BLEND_ALPHA) and emission (BLEND_ADDITIVE). Those two are the
 * only outcomes: a premultiplied appearance is mapped onto alpha body plus
 * additive emission below, not passed through. Indexed by
 * TrailUsesAdditiveBlend(). */
enum
{
    TRAIL_SHADER_BODY = 0,
    TRAIL_SHADER_EMISSION = 1
};
static Shader s_defaultShader[2];
static Shader s_bodyShader;
static bool s_bodyShaderTried = false;
static int s_bodyContrastParamsLoc = -1;

/* Uber deform shader (trail_deform.vs/.fs): five uniform-selected vertex
 * deform modes + the packed 4-channel wisp material. Trails route here if
 * they use EITHER half: deform.mode 0 + material.mode 1 is a FLAT ribbon
 * with the wisp material (the "deform off" energy trail — the material's
 * dissolve/tear/tail fade still run, only the vertex waves are off). */
static Shader s_deformShader;
static bool s_deformShaderTried = false;
static Shader s_volumeShader;
static bool s_volumeShaderTried = false;

/* Cached uniform locations for s_volumeShader to eliminate per-group/per-frame
 * GetShaderLocation lookups. */
#define VOL_SOFT_DEPTH_SLOT 3

typedef struct
{
    int mask;
    int viewPos;
    int normalSrc;
    int cull;
    int rim;
    int erode;
    int erodeBand;
    int debug;
    int bloom;
    int emission;
    int output;
    int optics;
    int envParams;
    int sunDirView;
    int worldUpView;
    int sunColor;
    int skyAmbient;
    int groundAmbient;
} VolumeShaderLocs;

static VolumeShaderLocs s_volLocs = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1
};

static SurfaceFlow s_volFlow;
static SurfaceFlowLocs s_volFlowLocs;

/* Debug view and global defaults for the volume tube — see trail_volume.fs.
 * Shipping defaults match tuning.cfg so release/Android match desktop dev. */
static float s_volDebug = 0.0f;
static float s_volDensity = 1.45f;
static float s_volDepthMode = 1.0f;
static float s_volRim = 0.0f;
static float s_volDepthPow = 2.2f;
static float s_volCull = 1.0f;
static float s_volNormalSrc = 0.0f;
static float s_volErode = 0.85f;
static float s_volErodeBand = 0.42f;
static float s_volBloom = 2.5f;

/* Set when DrawTrailEntitiesLayer already disabled backface culling for the group. */
static bool s_volumeGroupCullDisabled = false;

/* Set only while DrawTrailEntitiesLayer owns the draw; layered helpers use it
 * to keep alpha body to the one textured material layer. */
static int s_drawLayerFilter = -1;

static bool TrailUsesDeformShader(const TrailEntity *t)
{
    return (t->deform.mode > 0.0f || t->material.mode > 0.0f) && s_deformShader.id != 0;
}

#define TRAIL_SHADER_CACHE_SIZE 16
static unsigned int shaderCacheIds[TRAIL_SHADER_CACHE_SIZE];
static int shaderCacheTimeLocs[TRAIL_SHADER_CACHE_SIZE];
static int shaderCacheCoreStrLocs[TRAIL_SHADER_CACHE_SIZE];
static int shaderCacheFlowTimeLocs[TRAIL_SHADER_CACHE_SIZE];
static int shaderCacheFlowSpeedLocs[TRAIL_SHADER_CACHE_SIZE];
static int shaderCacheFlowStrengthLocs[TRAIL_SHADER_CACHE_SIZE];
static int shaderCacheFlowTilingLocs[TRAIL_SHADER_CACHE_SIZE];
static int shaderCacheFlowTexLocs[TRAIL_SHADER_CACHE_SIZE];
static int shaderCacheDissolveLocs[TRAIL_SHADER_CACHE_SIZE];
static int shaderCacheMaskTilingLocs[TRAIL_SHADER_CACHE_SIZE];
static int shaderCacheMaskTexLocs[TRAIL_SHADER_CACHE_SIZE];
static int shaderCacheCount = 0;

// Deform/material uniform locations, one struct per cached shader. The
// per-name arrays above cover the legacy uniforms; these ride a single
// cache entry because they are always set together (ApplyDeformUniforms).
typedef struct
{
    int deformMode, waveAmpA, waveAmpB, waveFreq, waveSpeed;
    int wavePhase, waveEnv, waveStrength, curlScale, stripNormal;
    int matMode, wispMix, dissolve, dissolveSoft;
    int tiling, panSpeed, tailFadeA, tailFadeB;
    int bandShape, pathArc, colHot, strandFlow, coreShape;
    int renderPass, bodyOpacity, toneMapSafe, contrastParams, colTail, tailShape, nodeArc;
    int roll, drift, jitter, widthProfile, shard;
    int wave, noise, helix, lane, cap;
    int p0, p1, p2, uvScale, seed, maxDist, add, alpha;
    int style, colRamp;
    UVDeformLocs uvWarp;
    MeshDeformLocs meshWarp;
} DeformLocs;

static DeformLocs shaderCacheDeformLocs[TRAIL_SHADER_CACHE_SIZE];
static DeformLocs s_fallbackDeformLocs;

static void CacheShaderLocs(Shader shader); // defined below; called first by GetCachedDeformLocs

static void FillDeformLocs(Shader shader, DeformLocs *l)
{
    l->nodeArc = GetShaderLocation(shader, "u_nodeArc");
    l->deformMode = GetShaderLocation(shader, "u_deformMode");
    l->waveAmpA = GetShaderLocation(shader, "u_waveAmpA");
    l->waveAmpB = GetShaderLocation(shader, "u_waveAmpB");
    l->waveFreq = GetShaderLocation(shader, "u_waveFreq");
    l->waveSpeed = GetShaderLocation(shader, "u_waveSpeed");
    l->wavePhase = GetShaderLocation(shader, "u_wavePhase");
    l->waveEnv = GetShaderLocation(shader, "u_waveEnv");
    l->waveStrength = GetShaderLocation(shader, "u_waveStrength");
    l->curlScale = GetShaderLocation(shader, "u_curlScale");
    l->stripNormal = GetShaderLocation(shader, "u_stripNormal");
    l->matMode = GetShaderLocation(shader, "u_matMode");
    l->wispMix = GetShaderLocation(shader, "u_wispMix");
    l->dissolve = GetShaderLocation(shader, "u_dissolve");
    l->dissolveSoft = GetShaderLocation(shader, "u_dissolveSoft");
    l->tiling = GetShaderLocation(shader, "u_tiling");
    l->panSpeed = GetShaderLocation(shader, "u_panSpeed");
    l->tailFadeA = GetShaderLocation(shader, "u_tailFadeA");
    l->tailFadeB = GetShaderLocation(shader, "u_tailFadeB");
    l->uvWarp = UVDeform_CacheLocations(shader);
    l->meshWarp = MeshDeform_CacheLocations(shader);
    l->bandShape = GetShaderLocation(shader, "u_bandShape");
    l->coreShape = GetShaderLocation(shader, "u_coreShape");
    l->pathArc = GetShaderLocation(shader, "u_pathArc");
    l->colHot = GetShaderLocation(shader, "u_colHot");
    l->strandFlow = GetShaderLocation(shader, "u_strandFlow");
    l->renderPass = GetShaderLocation(shader, "u_renderPass");
    l->bodyOpacity = GetShaderLocation(shader, "u_bodyOpacity");
    l->toneMapSafe = GetShaderLocation(shader, "u_tonemapSafe");
    l->contrastParams = GetShaderLocation(shader, "u_contrastParams");
    l->colTail = GetShaderLocation(shader, "u_colTail");
    l->tailShape = GetShaderLocation(shader, "u_tailShape");
    l->roll = GetShaderLocation(shader, "u_roll");
    l->drift = GetShaderLocation(shader, "u_drift");
    l->jitter = GetShaderLocation(shader, "u_jitter");
    l->widthProfile = GetShaderLocation(shader, "u_widthProfile");
    l->shard = GetShaderLocation(shader, "u_shard");
    l->wave = GetShaderLocation(shader, "u_wave");
    l->noise = GetShaderLocation(shader, "u_noise");
    l->helix = GetShaderLocation(shader, "u_helix");
    l->lane = GetShaderLocation(shader, "u_lane");
    l->cap = GetShaderLocation(shader, "u_cap");
    l->p0 = GetShaderLocation(shader, "u_p0");
    l->p1 = GetShaderLocation(shader, "u_p1");
    l->p2 = GetShaderLocation(shader, "u_p2");
    l->uvScale = GetShaderLocation(shader, "u_uvScale");
    l->seed = GetShaderLocation(shader, "u_seed");
    l->maxDist = GetShaderLocation(shader, "u_maxDist");
    l->add = GetShaderLocation(shader, "u_add");
    l->alpha = GetShaderLocation(shader, "u_alpha");
    l->style = GetShaderLocation(shader, "u_style");

    // ONE base location, not four element queries. rlvk's SPIR-V reflection
    // stores a plain array under its BASE name ("u_colRamp"), while Desktop GL
    // wants "u_colRamp[0]". Try "[0]" first and fall back to base name.
    l->colRamp = GetShaderLocation(shader, "u_colRamp[0]");
    if (l->colRamp < 0)
        l->colRamp = GetShaderLocation(shader, "u_colRamp");
}

static const DeformLocs *GetCachedDeformLocs(Shader shader)
{
    CacheShaderLocs(shader);
    for (int i = 0; i < shaderCacheCount; i++)
        if (shaderCacheIds[i] == shader.id)
            return &shaderCacheDeformLocs[i];
    FillDeformLocs(shader, &s_fallbackDeformLocs);
    return &s_fallbackDeformLocs;
}

static void CacheShaderLocs(Shader shader)
{
    if (shaderCacheCount >= TRAIL_SHADER_CACHE_SIZE)
        return;
    for (int i = 0; i < shaderCacheCount; i++)
        if (shaderCacheIds[i] == shader.id)
            return;
    shaderCacheIds[shaderCacheCount] = shader.id;
    shaderCacheTimeLocs[shaderCacheCount] = GetShaderLocation(shader, "u_time");
    shaderCacheCoreStrLocs[shaderCacheCount] = GetShaderLocation(shader, "u_coreStrength");
    shaderCacheFlowTimeLocs[shaderCacheCount] = GetShaderLocation(shader, "u_flowTime");
    shaderCacheFlowSpeedLocs[shaderCacheCount] = GetShaderLocation(shader, "uSpeed");
    shaderCacheFlowStrengthLocs[shaderCacheCount] = GetShaderLocation(shader, "uStrength");
    shaderCacheFlowTilingLocs[shaderCacheCount] = GetShaderLocation(shader, "uTiling");
    shaderCacheFlowTexLocs[shaderCacheCount] = GetShaderLocation(shader, "flowTex");
    shaderCacheDissolveLocs[shaderCacheCount] = GetShaderLocation(shader, "uDissolve");
    shaderCacheMaskTilingLocs[shaderCacheCount] = GetShaderLocation(shader, "uMaskTiling");
    shaderCacheMaskTexLocs[shaderCacheCount] = GetShaderLocation(shader, "maskTex");
    FillDeformLocs(shader, &shaderCacheDeformLocs[shaderCacheCount]);
    shaderCacheCount++;
}

static int GetCachedShaderLoc(Shader shader, const int *locs, const char *name)
{
    CacheShaderLocs(shader);
    for (int i = 0; i < shaderCacheCount; i++)
        if (shaderCacheIds[i] == shader.id)
            return locs[i];
    return GetShaderLocation(shader, name);
}

static int GetCachedTimeLoc(Shader shader)
{
    return GetCachedShaderLoc(shader, shaderCacheTimeLocs, "u_time");
}

static int GetCachedCoreStrLoc(Shader shader)
{
    return GetCachedShaderLoc(shader, shaderCacheCoreStrLocs, "u_coreStrength");
}

static int GetCachedFlowTimeLoc(Shader sh)
{
    return GetCachedShaderLoc(sh, shaderCacheFlowTimeLocs, "u_flowTime");
}

static int GetCachedFlowSpeedLoc(Shader sh)
{
    return GetCachedShaderLoc(sh, shaderCacheFlowSpeedLocs, "uSpeed");
}

static int GetCachedFlowStrengthLoc(Shader sh)
{
    return GetCachedShaderLoc(sh, shaderCacheFlowStrengthLocs, "uStrength");
}

static int GetCachedFlowTilingLoc(Shader sh)
{
    return GetCachedShaderLoc(sh, shaderCacheFlowTilingLocs, "uTiling");
}

static int GetCachedFlowTexLoc(Shader sh)
{
    return GetCachedShaderLoc(sh, shaderCacheFlowTexLocs, "flowTex");
}

static int GetCachedDissolveLoc(Shader sh)
{
    return GetCachedShaderLoc(sh, shaderCacheDissolveLocs, "uDissolve");
}

static int GetCachedMaskTilingLoc(Shader sh)
{
    return GetCachedShaderLoc(sh, shaderCacheMaskTilingLocs, "uMaskTiling");
}

static int GetCachedMaskTexLoc(Shader sh)
{
    return GetCachedShaderLoc(sh, shaderCacheMaskTexLocs, "maskTex");
}

static RibbonPoint scratchOuter[TRAIL_HISTORY_COUNT];
static RibbonPoint scratchInner[TRAIL_HISTORY_COUNT];
static RibbonPoint scratchLayer[TRAIL_HISTORY_COUNT];
static Vector3 scratchNodePrevPos[TRAIL_HISTORY_COUNT];
static float scratchTaper[TRAIL_HISTORY_COUNT];
static float scratchSegRatio[TRAIL_HISTORY_COUNT];

#define WISP_CONSTRAINT_ITERS 2

static bool TrailUsesAdditiveBlend(const TrailEntity *t)
{
    BlendMode blend = t->useCustomBlendMode ? t->blendMode
                                            : ((t->blendMode > 0) ? t->blendMode : BLEND_ADDITIVE);
    return blend != BLEND_ALPHA;
}

/* A trail carrying its own shader keeps it — that caller owns the pairing. */
static inline Shader ResolveShader(const TrailEntity *t)
{
    if (t->shader.id != 0)
        return t->shader;
    return s_defaultShader[TrailUsesAdditiveBlend(t) ? TRAIL_SHADER_EMISSION
                                                     : TRAIL_SHADER_BODY];
}

static void EnsureTrailBodyShader(void)
{
    if (s_bodyShaderTried)
        return;
    s_bodyShaderTried = true;
    s_bodyShader = ResourceManager_LoadShader(NULL, "core/trails/shaders/trail_body.fs");
    if (s_bodyShader.id != 0)
        s_bodyContrastParamsLoc = GetShaderLocation(s_bodyShader,
                                                    "u_contrastParams");
}

static void EnsureTrailDeformShader(void)
{
    if (s_deformShaderTried)
        return;
    s_deformShaderTried = true;
    s_deformShader = ResourceManager_LoadShader("core/trails/shaders/trail_deform.vs",
                                                "core/trails/shaders/trail_deform.fs");
    if (s_deformShader.id == 0)
    {
        TraceLog(LOG_WARNING, "TRAIL: trail_deform.vs/.fs failed to load — deform modes fall back to flat ribbons");
        return;
    }
    const DeformLocs *diagLocs = GetCachedDeformLocs(s_deformShader);
    TraceLog(LOG_INFO,
             "TRAIL: trail_deform loaded — shader id %u, u_uvField loc %d, "
             "u_uvMeta loc %d%s",
             (unsigned)s_deformShader.id, diagLocs->uvWarp.fieldLoc,
             diagLocs->uvWarp.metaLoc,
             (diagLocs->uvWarp.fieldLoc < 0)
                 ? "  <-- MISSING: mode 2's wave layers never reach the GPU, "
                   "every bundle collapses onto the same centre"
                 : "");
}

static void EnsureTrailVolumeShader(void)
{
    if (s_volumeShaderTried)
        return;
    s_volumeShaderTried = true;
    s_volumeShader = ResourceManager_LoadShader("core/trails/shaders/trail_volume.vs",
                                                "core/trails/shaders/trail_volume.fs");
    if (s_volumeShader.id == 0)
    {
        TraceLog(LOG_WARNING,
                 "TRAIL: trail_volume.vs/.fs failed to load — volume tubes fall "
                 "back to the default shader, i.e. an opaque lumpy solid with no "
                 "fade and no edge falloff. That looks like polished stone, not "
                 "gas, and nothing else will say why.");
        return;
    }

    Tuning_RegisterFloat("volume_debug", &s_volDebug, 0.0f);
    Tuning_RegisterFloat("vol_density", &s_volDensity, 1.45f);
    Tuning_RegisterFloat("vol_depth_mode", &s_volDepthMode, 1.0f);
    Tuning_RegisterFloat("vol_rim", &s_volRim, 0.0f);
    Tuning_RegisterFloat("vol_depth_pow", &s_volDepthPow, 2.2f);
    Tuning_RegisterFloat("vol_cull", &s_volCull, 1.0f);
    Tuning_RegisterFloat("vol_normal_src", &s_volNormalSrc, 0.0f);
    Tuning_RegisterFloat("vol_erode", &s_volErode, 0.85f);
    Tuning_RegisterFloat("vol_erode_band", &s_volErodeBand, 0.42f);
    Tuning_RegisterFloat("vol_bloom", &s_volBloom, 2.5f);

    VFXLight_RegisterShader(s_volumeShader);

    s_volFlowLocs = SurfaceFlow_CacheLocations(s_volumeShader);
    s_volLocs.mask = GetShaderLocation(s_volumeShader, "u_volMask");
    s_volLocs.viewPos = GetShaderLocation(s_volumeShader, "viewPos");
    s_volLocs.normalSrc = GetShaderLocation(s_volumeShader, "u_volNormalSrc");
    s_volLocs.cull = GetShaderLocation(s_volumeShader, "u_volCull");
    s_volLocs.rim = GetShaderLocation(s_volumeShader, "u_volRim");
    s_volLocs.erode = GetShaderLocation(s_volumeShader, "u_volErode");
    s_volLocs.erodeBand = GetShaderLocation(s_volumeShader, "u_volErodeBand");
    s_volLocs.debug = GetShaderLocation(s_volumeShader, "u_volDebug");
    s_volLocs.bloom = GetShaderLocation(s_volumeShader, "u_volBloom");
    s_volLocs.emission = GetShaderLocation(s_volumeShader, "u_volEmission");
    s_volLocs.output = GetShaderLocation(s_volumeShader, "u_volOutput");
    s_volLocs.optics = GetShaderLocation(s_volumeShader, "u_volOptics");
    s_volLocs.envParams = GetShaderLocation(s_volumeShader, "u_volEnvParams");
    s_volLocs.sunDirView = GetShaderLocation(s_volumeShader, "u_volSunDirView");
    s_volLocs.worldUpView = GetShaderLocation(s_volumeShader, "u_volWorldUpView");
    s_volLocs.sunColor = GetShaderLocation(s_volumeShader, "u_volSunColor");
    s_volLocs.skyAmbient = GetShaderLocation(s_volumeShader, "u_volSkyAmbient");
    s_volLocs.groundAmbient = GetShaderLocation(s_volumeShader, "u_volGroundAmbient");

    SurfaceFlow_Clear(&s_volFlow);
    SurfaceFlow_AddLayer(&s_volFlow, (SurfaceFlowLayer){
                                         .tiling = {1.0f, 1.0f}, .pan = {0.0f, 0.085f}, .blend = SURFACE_FLOW_MUL, .env = UV_ENV_NONE});
    SurfaceFlow_AddLayer(&s_volFlow, (SurfaceFlowLayer){
                                         .tiling = {1.0f, 1.63f}, .pan = {0.0f, -0.043f}, .blend = SURFACE_FLOW_MUL, .env = UV_ENV_NONE});
    s_volFlow.stretchUV = false;
    s_volFlow.envAxis = 1;

    TraceLog(LOG_INFO,
             "TRAIL: trail_volume loaded — shader id %u, u_flowLayer loc %d, "
             "u_volMask loc %d%s",
             (unsigned)s_volumeShader.id,
             s_volFlowLocs.layerLoc,
             s_volLocs.mask,
             (s_volLocs.mask < 0)
                 ? "  <-- MISSING: every mask constant reads as 0, edge goes hard"
                 : "");
}

Shader Trail_GetVolumeShader(void)
{
    EnsureTrailVolumeShader();
    return s_volumeShader;
}

static bool TrailUsesVolumeShader(const TrailEntity *t)
{
    return t->tubeVolumeShading && s_volumeShader.id != 0;
}

static inline float SmoothStepC(float edge0, float edge1, float x)
{
    float t = (x - edge0) / (edge1 - edge0);
    if (t < 0.0f)
        return 0.0f;
    if (t > 1.0f)
        return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static inline float ComputeWispStyleTaper(float segRatio)
{
    return SmoothStepC(0.0f, TRAIL_WISP_HEAD_TAPER_EDGE, segRatio) *
           SmoothStepC(1.0f, TRAIL_WISP_TAIL_TAPER_EDGE, 1.0f - segRatio);
}

// [TỐI ƯU PERFORMANCE] Thay thế powf() bằng đa thức xấp xỉ nhanh
static float ComputeWidthEnvelopeFast(const TrailEntity *t, float segRatio, float time)
{
    if (t->widthCurve)
    {
        return fmaxf(0.0f, SkillCurve_Eval(t->widthCurve, segRatio));
    }
    switch (t->widthEnvelope)
    {
    case TRAIL_WIDTH_ENVELOPE_TAPER_TAIL:
        // Xấp xỉ powf(segRatio, 1.2f) bằng đa thức nhanh: x * (0.55 + 0.45 * x)
        return segRatio * (0.55f + 0.45f * segRatio);
    case TRAIL_WIDTH_ENVELOPE_TAPER_BOTH:
    {
        // Xấp xỉ powf(sinf(x * PI), 0.6f) bằng đường cong x*(1-x) nhanh
        float p = 4.0f * segRatio * (1.0f - segRatio);
        return p * (0.6f + 0.4f * p);
    }
    case TRAIL_WIDTH_ENVELOPE_PULSE:
        return 1.0f + 0.25f * sinf(segRatio * 12.0f - time * 10.0f);
    case TRAIL_WIDTH_ENVELOPE_SMOKE_LIFECYCLE:
    {
        float age = 1.0f - segRatio;
        float grow = SmoothStepC(0.0f, 0.22f, age);
        float dissolve = 1.0f - SmoothStepC(0.66f, 1.0f, age);
        return (0.18f + 0.82f * grow) * (0.70f + 0.30f * age) * dissolve;
    }
    case TRAIL_WIDTH_ENVELOPE_SMOKE_WIDEN:
    {
        float age = 1.0f - segRatio;
        float grow = SmoothStepC(0.0f, 0.25f, age);
        return 0.15f + 0.85f * grow;
    }
    case TRAIL_WIDTH_ENVELOPE_ENERGY_BLADE:
    {
        float age = 1.0f - segRatio;
        float lead = SmoothStepC(0.0f, 0.14f, age);
        float body = 1.0f - SmoothStepC(0.14f, 1.0f, age);
        return (0.35f + 0.65f * lead) * (0.06f + 0.94f * body * body);
    }
    case TRAIL_WIDTH_ENVELOPE_UNIFORM:
    default:
        return 1.0f;
    }
}

float TrailRibbon_WidthEnvelope(const TrailEntity *t, float ratio, float time)
{
    return ComputeWidthEnvelopeFast(t, ratio, time);
}

// Centripetal Catmull-Rom (alpha = 0.5) - Messiah Engine standard.
// Eliminates loops and overshoot during erratic weapon velocity changes.
static inline float Trail_KnotInterval(Vector3 a, Vector3 b)
{
    float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
    float distSq = dx * dx + dy * dy + dz * dz;
    return (distSq > 1e-8f) ? sqrtf(sqrtf(distSq)) : 1e-4f;
}

static inline Vector3 Trail_V3LerpParam(Vector3 v1, Vector3 v2, float t1, float t2, float t)
{
    float denom = t2 - t1;
    if (fabsf(denom) < 1e-5f)
        return v1;
    float factor = (t - t1) / denom;
    return (Vector3){
        v1.x + factor * (v2.x - v1.x),
        v1.y + factor * (v2.y - v1.y),
        v1.z + factor * (v2.z - v1.z)};
}

static inline Vector3 CatmullRom(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t)
{
    if (t <= 0.0f)
        return p1;
    if (t >= 1.0f)
        return p2;

    float t0 = 0.0f;
    float t1 = t0 + Trail_KnotInterval(p0, p1);
    float t2 = t1 + Trail_KnotInterval(p1, p2);
    float t3 = t2 + Trail_KnotInterval(p2, p3);

    float evalT = t1 + t * (t2 - t1);

    Vector3 a1 = Trail_V3LerpParam(p0, p1, t0, t1, evalT);
    Vector3 a2 = Trail_V3LerpParam(p1, p2, t1, t2, evalT);
    Vector3 a3 = Trail_V3LerpParam(p2, p3, t2, t3, evalT);

    Vector3 b1 = Trail_V3LerpParam(a1, a2, t0, t2, evalT);
    Vector3 b2 = Trail_V3LerpParam(a2, a3, t1, t3, evalT);

    return Trail_V3LerpParam(b1, b2, t1, t2, evalT);
}

static inline int GetHistoryNodeIndex(const TrailEntity *t, int i)
{
    if (t->type == TRAIL_TYPE_WISP)
    {
        return t->historyCount - 1 - i;
    }
    else
    {
        return (t->historyHead - (t->historyCount - 1 - i) + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT;
    }
}

static inline int NodeIndexForSegRatio(const TrailEntity *t, int drawCount, int h)
{
    if (t->historyCount < 1)
        return 0;
    float segRatio = (drawCount > 1) ? 1.0f - (float)h / (float)(drawCount - 1) : 1.0f;
    int i = (int)(segRatio * (float)(t->historyCount - 1) + 0.5f);
    if (i < 0)
        i = 0;
    if (i > t->historyCount - 1)
        i = t->historyCount - 1;
    return GetHistoryNodeIndex(t, i);
}

static inline Vector3 GetHistoryKnot(const TrailEntity *t, int k, int N)
{
    if (k < 0)
    {
        Vector3 p0 = t->history[GetHistoryNodeIndex(t, 0)];
        if (N > 1)
        {
            Vector3 p1 = t->history[GetHistoryNodeIndex(t, 1)];
            return Vector3Subtract(p0, Vector3Scale(Vector3Subtract(p1, p0), (float)(-k)));
        }
        return p0;
    }
    if (k >= N)
    {
        Vector3 pN1 = t->history[GetHistoryNodeIndex(t, N - 1)];
        if (N > 1)
        {
            Vector3 pN2 = t->history[GetHistoryNodeIndex(t, N - 2)];
            return Vector3Add(pN1, Vector3Scale(Vector3Subtract(pN1, pN2), (float)(k - (N - 1))));
        }
        return pN1;
    }
    return t->history[GetHistoryNodeIndex(t, k)];
}

// The texture follows the same fractional tail as the spline. Nearest-node
// UVs produce stationary blocks and a visible jump every time a knot is laid.
static float TrailPathMetres(const TrailEntity *t, float ratio)
{
    int n = t->historyCount;
    if (n < 2) return t->laidDist;
    if (t->spacingMeters > 0.0f && t->hasSpacingAnchor && n >= 3) {
        int cap = t->trailLength > 0.0f ? (int)t->trailLength : TRAIL_HISTORY_COUNT;
        float span = (float)(n - 2) * t->spacingMeters + (n < cap ? t->sampleAcc : 0.0f);
        return t->nodeUV[t->historyHead] - (1.0f - ratio) * span;
    }
    float x = Clamp(ratio, 0.0f, 1.0f) * (n - 1);
    int i = (int)x;
    if (i >= n - 1) return t->nodeUV[t->historyHead];
    float a = t->nodeUV[GetHistoryNodeIndex(t, i)];
    float b = t->nodeUV[GetHistoryNodeIndex(t, i+1)];
    return a + (b - a) * (x - i);
}

static Vector3 GetInterpolatedPosition(const TrailEntity *t, float segRatio)
{
    if (t->historyCount < 1)
        return (Vector3){0, 0, 0};
    if (segRatio >= 1.0f) return t->history[GetHistoryNodeIndex(t, t->historyCount - 1)];
    if (t->historyCount == 1)
        return t->history[GetHistoryNodeIndex(t, 0)];

    int N = t->historyCount;
    if (t->spacingMeters > 0.0f && t->hasSpacingAnchor && N >= 3)
    {
        int maxNodes = (t->trailLength > 0.0f) ? (int)t->trailLength : TRAIL_HISTORY_COUNT;
        if (maxNodes > TRAIL_HISTORY_COUNT)
            maxNodes = TRAIL_HISTORY_COUNT;
        float residual = t->sampleAcc;
        float fHead = Clamp(residual / t->spacingMeters, 0.0f, 1.0f);
        float iHead = (float)(N - 2) + fHead;
        float iTail = (N >= maxNodes) ? fHead : 0.0f;
        float idx = iTail + segRatio * (iHead - iTail);
        int i = (int)floorf(idx);
        if (i < 0)
            i = 0;
        if (i > N - 2)
            i = N - 2;
        float f = idx - (float)i;

        if (i == N - 2)
        {
            if (fHead <= 1e-4f)
                return GetHistoryKnot(t, N - 2, N);
            float u = Clamp(f / fHead, 0.0f, 1.0f);
            Vector3 P0 = GetHistoryKnot(t, N - 3, N);
            Vector3 P1 = GetHistoryKnot(t, N - 2, N);
            Vector3 P2 = GetHistoryKnot(t, N - 1, N);
            Vector3 P3 = Vector3Add(P2, Vector3Subtract(P2, P1));
            return CatmullRom(P0, P1, P2, P3, u);
        }

        Vector3 P0 = GetHistoryKnot(t, i - 1, N);
        Vector3 P1 = GetHistoryKnot(t, i, N);
        Vector3 P2 = GetHistoryKnot(t, i + 1, N);
        Vector3 P3 = GetHistoryKnot(t, i + 2, N);
        // Nếu P3 là live-head nhưng vừa mới chốt node (fHead rất nhỏ), P3 trùng với P2
        // làm gãy tiếp tuyến Catmull-Rom; ngoại suy P3 từ P1 -> P2 để giữ đường cong mượt.
        if (i + 2 == N - 1 && fHead < 1e-3f)
            P3 = Vector3Add(P2, Vector3Subtract(P2, P1));
        return CatmullRom(P0, P1, P2, P3, f);
    }

    float idx = segRatio * (t->historyCount - 1);
    int i = (int)floorf(idx);
    float f = idx - (float)i;

    int p0 = i - 1;
    if (p0 < 0)
        p0 = 0;
    int p1 = i;
    if (p1 >= N)
        p1 = N - 1;
    int p2 = i + 1;
    if (p2 >= N)
        p2 = N - 1;
    int p3 = i + 2;
    if (p3 >= N)
        p3 = N - 1;

    int idxP0 = GetHistoryNodeIndex(t, p0);
    int idxP1 = GetHistoryNodeIndex(t, p1);
    int idxP2 = GetHistoryNodeIndex(t, p2);
    int idxP3 = GetHistoryNodeIndex(t, p3);

    return CatmullRom(t->history[idxP0], t->history[idxP1], t->history[idxP2], t->history[idxP3], f);
}

// Render-time only: history, attachment and UV distance retain the real path.
// At the newest node (segRatio == 1), grow is exactly zero, welding the visible
// filament to its source even when the rest of the tail has a large radius.
static Vector3 ApplyAnchoredHelix(const TrailEntity *t, Vector3 pos, float segRatio)
{
    if (t->helixRadius <= 0.0f || t->helixTurns == 0.0f ||
        Vector3LengthSqr(t->helixAxis) < 1e-8f)
        return pos;

    Vector3 axis = Vector3Normalize(t->helixAxis);
    Vector3 ref = (fabsf(axis.y) > 0.9f) ? (Vector3){1.0f, 0.0f, 0.0f}
                                         : (Vector3){0.0f, 1.0f, 0.0f};
    Vector3 u = Vector3Normalize(Vector3CrossProduct(axis, ref));
    Vector3 v = Vector3CrossProduct(axis, u);
    float age = 1.0f - segRatio;
    float grow = Clamp(age * 5.5f, 0.0f, 1.0f);
    float phase = t->helixPhase + age * t->helixTurns * 2.0f * PI;
    Vector3 offset = Vector3Add(Vector3Scale(u, cosf(phase)),
                                Vector3Scale(v, sinf(phase)));
    return Vector3Add(pos, Vector3Scale(offset, t->helixRadius * grow));
}

// [TỐI ƯU PERFORMANCE & FIX PORTAL/LONG-TRAIL CULLING]
// Tính hình cầu bao (Bounding Sphere) từ cả head và tail, đồng thời hỗ trợ TRAIL_TYPE_PORTAL
static inline bool IsTrailVisible(const TrailEntity *t, Camera3D camera, Vector3 forward)
{
    Vector3 center;
    float radius = (t->length > t->thickness) ? t->length : t->thickness;

    if (t->type == TRAIL_TYPE_PORTAL)
    {
        center = t->position;
        radius *= TRAIL_PORTAL_QUAD_SIZE_MUL;
    }
    else
    {
        if (t->historyCount < 1)
            return false;

        Vector3 head = t->history[GetHistoryNodeIndex(t, t->historyCount - 1)];
        Vector3 tail = t->history[GetHistoryNodeIndex(t, 0)];
        center = Vector3Scale(Vector3Add(head, tail), 0.5f);
        float halfSpan = Vector3Distance(head, tail) * 0.5f;
        if (halfSpan > radius)
            radius = halfSpan;

        if (t->tubeVolumeShading && t->tubeShapeConfig)
        {
            float pathRadiusSquared = 0.0f;
            for (int i = 0; i < t->historyCount; i++)
            {
                int index = GetHistoryNodeIndex(t, i);
                pathRadiusSquared = fmaxf(pathRadiusSquared, Vector3DistanceSqr(center, t->history[index]));
            }
            const PMTubeConfig *tube = t->tubeShapeConfig;
            float width = t->thickness * fmaxf(1.0f, tube->sectionAspect) *
                          (1.0f + tube->puffAmplitude + fabsf(tube->deform1Amp) + fabsf(tube->deform2Amp));
            radius = sqrtf(pathRadiusSquared) + width + tube->centerlineAmp;
        }
    }

    radius += t->distortionStrength + t->helixRadius + 1.5f;

    Vector3 camToCenter = Vector3Subtract(center, camera.position);
    float distSqr = Vector3LengthSqr(camToCenter);

    float maxDist = 500.0f + radius;
    float proj = Vector3DotProduct(camToCenter, forward);
    if ((distSqr > maxDist * maxDist || proj < -radius) &&
        t->type != TRAIL_TYPE_PORTAL && !t->tubeVolumeShading && t->historyCount > 2) {
        // Only pay for an exact knot bound on a tentative rejection. A curved
        // path may pass the camera even if both endpoints are behind it.
        float farthest = 0.0f;
        for (int k = 1; k < t->historyCount-1; ++k) {
            int index = GetHistoryNodeIndex(t, k);
            farthest = fmaxf(farthest, Vector3DistanceSqr(center, t->history[index]));
        }
        radius = fmaxf(radius, sqrtf(farthest) + t->thickness +
                       fabsf(t->helixRadius) + fabsf(t->distortionStrength) + 1.5f);
        maxDist = 500.0f + radius;
    }
    if (distSqr > maxDist * maxDist || proj < -radius) return false;

    return true;
}

// [TỐI ƯU PERFORMANCE] Tính toán số lượng đỉnh chia động theo độ dài thực tế
static inline int CalculateDrawCount(const TrailEntity *t)
{
    int hc = t->historyCount;
    if (hc <= 1)
        return hc;
    if (!t->smoothSpline)
        return hc;

    Vector3 head = t->history[t->historyHead];
    int tailIdx = GetHistoryNodeIndex(t, 0);
    Vector3 tail = t->history[tailIdx];
    float distSqr = Vector3LengthSqr(Vector3Subtract(head, tail));

    if (distSqr < 0.0025f && hc < 4)
        return hc;

    // Preserve authored procedural detail. Short, plain splines need only
    // four subdivisions per interval, not a full history buffer.
    if (!TrailUsesDeformShader(t) && !t->tubeVolumeShading &&
        t->helixRadius <= 0.0f && t->distortionStrength <= 0.0f &&
        !t->widthCurve && !t->alphaCurve && !t->gradient &&
        t->widthEnvelope == TRAIL_WIDTH_ENVELOPE_UNIFORM) {
        int samples = (hc - 1) * 4 + 1;
        if (samples < 13) samples = 13;
        if (samples < TRAIL_HISTORY_COUNT) return samples;
    }
    return TRAIL_HISTORY_COUNT;
}

static void DrawCameraFacingQuad(const TrailCameraBasis *cam, Vector3 center,
                                 float width, float height, float rotation,
                                 Color tint, Texture2D tex, Rectangle uvRect)
{
    Vector3 rVec = Vector3Scale(cam->right, width * 0.5f);
    Vector3 uVec = Vector3Scale(cam->up, height * 0.5f);

    if (rotation != 0.0f)
    {
        float cosR = cosf(rotation);
        float sinR = sinf(rotation);
        Vector3 tR = rVec;
        rVec = (Vector3){rVec.x * cosR + uVec.x * sinR, rVec.y * cosR + uVec.y * sinR, rVec.z * cosR + uVec.z * sinR};
        uVec = (Vector3){uVec.x * cosR - tR.x * sinR, uVec.y * cosR - tR.y * sinR, uVec.z * cosR - tR.z * sinR};
    }

    Vector3 tl = {center.x - rVec.x + uVec.x, center.y - rVec.y + uVec.y, center.z - rVec.z + uVec.z};
    Vector3 tr = {center.x + rVec.x + uVec.x, center.y + rVec.y + uVec.y, center.z + rVec.z + uVec.z};
    Vector3 bl = {center.x - rVec.x - uVec.x, center.y - rVec.y - uVec.y, center.z - rVec.z - uVec.z};
    Vector3 br = {center.x + rVec.x - uVec.x, center.y + rVec.y - uVec.y, center.z + rVec.z - uVec.z};

    if (tex.id > 0)
        rlSetTexture(tex.id);

    rlBegin(RL_QUADS);
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);

    rlTexCoord2f(uvRect.x, uvRect.y);
    rlVertex3f(tl.x, tl.y, tl.z);
    rlTexCoord2f(uvRect.x, uvRect.y + uvRect.height);
    rlVertex3f(bl.x, bl.y, bl.z);
    rlTexCoord2f(uvRect.x + uvRect.width, uvRect.y + uvRect.height);
    rlVertex3f(br.x, br.y, br.z);
    rlTexCoord2f(uvRect.x + uvRect.width, uvRect.y);
    rlVertex3f(tr.x, tr.y, tr.z);

    rlEnd();
}

static inline void ConstrainRibbonSegment(Vector3 *a, Vector3 *b, float restLen, bool pinnedA)
{
    if (restLen <= 1e-6f)
        return;

    float dx = b->x - a->x;
    float dy = b->y - a->y;
    float dz = b->z - a->z;
    float dist2 = dx * dx + dy * dy + dz * dz;
    float restLen2 = restLen * restLen;

    if (fabsf(dist2 - restLen2) < restLen2 * 1e-8f || dist2 < 1e-10f)
        return;

    float dist = sqrtf(dist2);
    float invDist = 1.0f / dist;
    float err = dist - restLen;

    float dirX = dx * invDist * err;
    float dirY = dy * invDist * err;
    float dirZ = dz * invDist * err;

    if (pinnedA)
    {
        b->x -= dirX;
        b->y -= dirY;
        b->z -= dirZ;
    }
    else
    {
        float hX = dirX * 0.5f, hY = dirY * 0.5f, hZ = dirZ * 0.5f;
        a->x += hX;
        a->y += hY;
        a->z += hZ;
        b->x -= hX;
        b->y -= hY;
        b->z -= hZ;
    }
}

static inline void GrowHistoryTowardMaxNodes(TrailEntity *t)
{
    int maxNodes = (t->trailLength > 0.0f) ? (int)t->trailLength : TRAIL_HISTORY_COUNT;
    if (maxNodes > TRAIL_HISTORY_COUNT)
        maxNodes = TRAIL_HISTORY_COUNT;
    if (maxNodes < 1)
        maxNodes = 1;

    if (t->historyCount < maxNodes)
        t->historyCount++;
    else if (t->historyCount > maxNodes)
        t->historyCount = maxNodes;
}

static void UpdateProjectilePhysics(int id, TrailEntity *t, float dt, float time)
{
    float velLen = Vector3Length(t->velocity);
    Vector3 dir = (velLen > 1e-6f) ? (Vector3){t->velocity.x / velLen, t->velocity.y / velLen, t->velocity.z / velLen}
                                   : (Vector3){0.0f, 0.0f, 1.0f};

    Vector3 spawnPos = (Vector3){
        t->position.x - dir.x * (t->length * TRAIL_PROJECTILE_SPAWN_OFFSET_MUL),
        t->position.y - dir.y * (t->length * TRAIL_PROJECTILE_SPAWN_OFFSET_MUL),
        t->position.z - dir.z * (t->length * TRAIL_PROJECTILE_SPAWN_OFFSET_MUL)};

    bool shouldInsert = true;
    if (t->minVertexDistance > 0.0f && t->historyCount > 0)
    {
        // Đo khoảng cách tới điểm chốt ngay trước live-head để tránh kéo lê 1 node mãi mãi
        int anchorIdx = (t->historyCount > 1)
                            ? ((t->historyHead - 1 + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT)
                            : t->historyHead;
        Vector3 lastNode = t->history[anchorIdx];
        float distSqr = Vector3DistanceSqr(spawnPos, lastNode);
        if (distSqr < t->minVertexDistance * t->minVertexDistance)
        {
            shouldInsert = (t->historyCount == 1);
        }
    }

    if (shouldInsert)
    {
        t->historyHead = (t->historyHead + 1) % TRAIL_HISTORY_COUNT;
        GrowHistoryTowardMaxNodes(t);
    }

    if (t->historyCount > 1) {
        int prev = (t->historyHead + TRAIL_HISTORY_COUNT - 1) % TRAIL_HISTORY_COUNT;
        t->laidDist = t->nodeUV[prev] + Vector3Distance(t->history[prev], spawnPos);
    }
    t->nodeUV[t->historyHead] = t->laidDist;
    t->history[t->historyHead] = t->nodeHome[t->historyHead] = spawnPos;
    t->wobblePhase += dt * TRAIL_PROJECTILE_WOBBLE_FREQ;
    Vector3 posBeforeMove = t->position;

    Vector3 toTarget = Vector3Subtract(t->target, t->position);
    float distSqr = Vector3LengthSqr(toTarget);

    if (distSqr > TRAIL_PROJECTILE_RETARGET_DIST_SQR)
    {
        float curveRange = (t->curveRangeOverride > 0.0f) ? t->curveRangeOverride : TRAIL_PROJECTILE_CURVE_RANGE;
        float wobbleAmp = (t->wobbleAmplitudeOverride > 0.0f) ? t->wobbleAmplitudeOverride : TRAIL_PROJECTILE_WOBBLE_AMPLITUDE;

        float distToTarget = sqrtf(distSqr);
        float invDist = 1.0f / distToTarget;
        Vector3 desiredDir = {toTarget.x * invDist, toTarget.y * invDist, toTarget.z * invDist};

        float newSpeed = fminf(velLen + TRAIL_PROJECTILE_ACCEL_RATE * dt, TRAIL_PROJECTILE_MAX_SPEED);
        float curveStrength = fminf(distToTarget / curveRange, 1.0f);

        Vector3 upRef = (fabsf(desiredDir.y) > 0.95f) ? (Vector3){1.0f, 0.0f, 0.0f} : (Vector3){0.0f, 1.0f, 0.0f};
        Vector3 perpDir = Vector3Normalize(Vector3CrossProduct(desiredDir, upRef));
        float wobble = sinf(t->wobblePhase) * wobbleAmp * curveStrength;

        Vector3 desiredVel = {
            desiredDir.x * newSpeed + perpDir.x * wobble,
            desiredDir.y * newSpeed + perpDir.y * wobble,
            desiredDir.z * newSpeed + perpDir.z * wobble};

        float steerAlpha = 1.0f - expf(-TRAIL_PROJECTILE_STEER_LERP_RATE * dt);
        t->velocity = Vector3Lerp(t->velocity, desiredVel, steerAlpha);
    }

    const bool windActive = WindZone_IsActive();
    const bool motionActive = (MotionFields_GetGuideCount() > 0 || MotionFields_GetTargetCount() > 0);
    if (t->forceField || windActive || motionActive)
    {
        Vector3 acc = (Vector3){0, 0, 0};
        if (t->forceField)
        {
            acc = ForceField_Evaluate(t->forceField, t->position, t->velocity, time, (Vector3){0}, (Vector3){0});
        }
        if (windActive)
        {
            Vector3 windAcc = WindZone_Evaluate(t->position, t->velocity, time);
            acc.x += windAcc.x;
            acc.y += windAcc.y;
            acc.z += windAcc.z;
        }
        else if (motionActive)
        {
            MotionFieldSample mfSample = {0};
            MotionFields_Sample(t->position, t->velocity, 1.0f, dt, MOTION_RECEIVER_TRAIL, NULL, &mfSample);
            acc.x += (mfSample.accelerationMps2.x + mfSample.forceNewtons.x) * 0.35f;
            acc.y += (mfSample.accelerationMps2.y + mfSample.forceNewtons.y) * 0.35f;
            acc.z += (mfSample.accelerationMps2.z + mfSample.forceNewtons.z) * 0.35f;
        }
        t->velocity.x += acc.x * dt;
        t->velocity.y += acc.y * dt;
        t->velocity.z += acc.z * dt;

        if (t->forceField)
        {
            float viscDamp = ForceField_GetViscosityDamping(t->forceField, dt);
            t->velocity.x *= viscDamp;
            t->velocity.y *= viscDamp;
            t->velocity.z *= viscDamp;
        }
    }

    t->position.x += t->velocity.x * dt;
    t->position.y += t->velocity.y * dt;
    t->position.z += t->velocity.z * dt;

    Vector3 moveDelta = Vector3Subtract(t->position, posBeforeMove);
    float moveLenSqr = moveDelta.x * moveDelta.x + moveDelta.y * moveDelta.y + moveDelta.z * moveDelta.z;
    Vector3 toTargetFromStart = Vector3Subtract(t->target, posBeforeMove);

    float closestDistSqr;
    if (moveLenSqr < 1e-8f)
    {
        closestDistSqr = Vector3LengthSqr(Vector3Subtract(t->target, t->position));
    }
    else
    {
        float proj = Vector3DotProduct(toTargetFromStart, moveDelta) / moveLenSqr;
        proj = fmaxf(0.0f, fminf(1.0f, proj));
        Vector3 closestPoint = {posBeforeMove.x + moveDelta.x * proj, posBeforeMove.y + moveDelta.y * proj, posBeforeMove.z + moveDelta.z * proj};
        closestDistSqr = Vector3LengthSqr(Vector3Subtract(t->target, closestPoint));
    }

    bool isHit = (closestDistSqr < TRAIL_PROJECTILE_HIT_DIST_SQR);
    if (!isHit && t->collisionCheck != NULL)
    {
        unsigned int generation = s_generation[id];
        isHit = t->collisionCheck(id, t->position);
        if (!t->active || generation != s_generation[id]) return;
    }

    if (isHit)
    {
        t->type = TRAIL_TYPE_FOLLOWER;
        t->attachedTransform = NULL;
        t->timeSinceLastFollowerUpdate = 0.0f;
        t->fadeAccumulator = 0.0f;
    }
}

static void UpdateWispPhysics(TrailEntity *t, float dt, float time)
{
    if (t->frozen)
        return;
    const bool windActive = WindZone_IsActive();
    const bool motionActive = (MotionFields_GetGuideCount() > 0 || MotionFields_GetTargetCount() > 0);
    if ((!t->forceField && !windActive && !motionActive) || t->historyCount < 2 || t->nodeRestLen <= 0.0f)
        return;
    float viscDamp = t->forceField ? ForceField_GetViscosityDamping(t->forceField, dt) : 1.0f;
    float restLen = t->nodeRestLen;
    if (t->nodeDrag > 0.0f) viscDamp *= expf(-t->nodeDrag * dt);

    for (int h = 0; h < t->historyCount; h++)
    {
        Vector3 acc = (Vector3){0, 0, 0};
        if (t->forceField)
        {
            acc = ForceField_Evaluate(t->forceField, t->history[h], t->nodeVelocity[h], time, (Vector3){0}, (Vector3){0});
        }
        if (windActive)
        {
            Vector3 windAcc = WindZone_Evaluate(t->history[h], t->nodeVelocity[h], time);
            acc.x += windAcc.x;
            acc.y += windAcc.y;
            acc.z += windAcc.z;
        }
        else
        {
            Vector3 envWind = Wind_EvaluateVelocity(t->history[h], time);
            if (isfinite(envWind.x) && isfinite(envWind.y) && isfinite(envWind.z))
            {
                acc.x += (envWind.x - t->nodeVelocity[h].x) * 0.15f;
                acc.y += (envWind.y - t->nodeVelocity[h].y) * 0.15f;
                acc.z += (envWind.z - t->nodeVelocity[h].z) * 0.15f;
            }
            if (motionActive)
            {
                MotionFieldSample mfSample = {0};
                MotionFields_Sample(t->history[h], t->nodeVelocity[h], 1.0f, dt, MOTION_RECEIVER_TRAIL, NULL, &mfSample);
                acc.x += (mfSample.accelerationMps2.x + mfSample.forceNewtons.x) * 0.35f;
                acc.y += (mfSample.accelerationMps2.y + mfSample.forceNewtons.y) * 0.35f;
                acc.z += (mfSample.accelerationMps2.z + mfSample.forceNewtons.z) * 0.35f;
            }
        }
        t->nodeVelocity[h] = (Vector3){
            (t->nodeVelocity[h].x + acc.x * dt) * viscDamp,
            (t->nodeVelocity[h].y + acc.y * dt) * viscDamp,
            (t->nodeVelocity[h].z + acc.z * dt) * viscDamp};
        scratchNodePrevPos[h] = t->history[h];
        t->history[h] = (Vector3){
            t->history[h].x + t->nodeVelocity[h].x * dt,
            t->history[h].y + t->nodeVelocity[h].y * dt,
            t->history[h].z + t->nodeVelocity[h].z * dt};
    }

    for (int iter = 0; iter < WISP_CONSTRAINT_ITERS; iter++)
    {
        for (int h = 1; h < t->historyCount; h++)
        {
            ConstrainRibbonSegment(&t->history[h - 1], &t->history[h], restLen, false);
        }
        for (int h = t->historyCount - 1; h >= 1; h--)
        {
            ConstrainRibbonSegment(&t->history[h - 1], &t->history[h], restLen, false);
        }
    }

    if (dt > 1e-7f)
    {
        float invDt = 1.0f / dt;
        for (int h = 0; h < t->historyCount; h++)
        {
            t->nodeVelocity[h] = (Vector3){
                (t->history[h].x - scratchNodePrevPos[h].x) * invDt,
                (t->history[h].y - scratchNodePrevPos[h].y) * invDt,
                (t->history[h].z - scratchNodePrevPos[h].z) * invDt};
        }
    }
    t->position = t->history[0];
}

static void ClampFollowerDeviation(TrailEntity *t, int idx, int h)
{
    if (t->nodeHomeSpring <= 0.0f)
        return;
    int lead = (t->historyHead - h + 1 + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT;
    Vector3 off = Vector3Subtract(t->history[idx], t->nodeHome[idx]);

    if (t->nodeOrderFrac > 0.0f)
    {
        Vector3 seg = Vector3Subtract(t->nodeHome[lead], t->nodeHome[idx]);
        float segLen = Vector3Length(seg);
        if (segLen > 1e-5f)
        {
            Vector3 dir = Vector3Scale(seg, 1.0f / segLen);
            float along = Vector3DotProduct(off, dir);
            float spacing = fminf(t->nodeRest[idx], t->nodeRest[lead]);
            float alongMax = t->nodeOrderFrac * spacing;
            float clamped = along;
            if (clamped > alongMax)
                clamped = alongMax;
            if (clamped < -alongMax)
                clamped = -alongMax;
            if (clamped != along)
                off = Vector3Add(off, Vector3Scale(dir, clamped - along));
        }
    }

    if (t->nodeHomeMaxDev > 0.0f)
    {
        float offLen = Vector3Length(off);
        if (offLen > t->nodeHomeMaxDev)
            off = Vector3Scale(off, t->nodeHomeMaxDev / offLen);
    }

    Vector3 corrected = Vector3Add(t->nodeHome[idx], off);
    if (Vector3DistanceSqr(corrected, t->history[idx]) > 1e-10f)
    {
        t->history[idx] = corrected;
        t->nodeVelocity[idx] = Vector3Scale(t->nodeVelocity[idx], 0.5f);
    }
}

static void UpdateFollowerPhysics(int i, TrailEntity *t, float dt, float time, bool fed)
{
    // A static diagnostic path is intentionally not fed by a transform. Do not
    // treat that as an idle trail which should drain away.
    if (t->frozen)
        return;

    if (!fed) t->timeSinceLastFollowerUpdate += dt;
    if (t->timeSinceLastFollowerUpdate > TRAIL_FOLLOWER_IDLE_FADE_TIME)
    {
        t->fadeAccumulator += TRAIL_FOLLOWER_FADE_RATE_PER_SEC * dt;
        int fadeCount = (int)fminf(t->fadeAccumulator, (float)TRAIL_HISTORY_COUNT);
        if (fadeCount > 0)
        {
            t->historyCount -= fadeCount;
            t->fadeAccumulator -= (float)fadeCount;
        }
        if (t->historyCount <= 0)
        {
            KillTrailInternal(i);
            return;
        }
    }

    const bool windActive = WindZone_IsActive();
    if ((!t->forceField && !windActive && t->nodeHomeSpring <= 0.0f && t->nodeDrag <= 0.0f) || t->historyCount < 2)
        return;
    float viscDamp = t->forceField ? ForceField_GetViscosityDamping(t->forceField, dt) : 1.0f;
    if (t->nodeDrag > 0.0f) viscDamp *= expf(-t->nodeDrag * dt);
    int hStart = (t->spacingMeters > 0.0f && t->hasSpacingAnchor && t->historyCount > 2) ? 2 : 1;

    for (int h = hStart; h < t->historyCount; h++)
    {
        int idx = (t->historyHead - h + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT;
        Vector3 acc = (Vector3){0, 0, 0};
        if (t->forceField)
        {
            acc = ForceField_Evaluate(t->forceField, t->history[idx], t->nodeVelocity[idx], time, t->axisOrigin, t->axisDir);
        }
        if (windActive)
        {
            Vector3 windAcc = WindZone_Evaluate(t->history[idx], t->nodeVelocity[idx], time);
            acc.x += windAcc.x;
            acc.y += windAcc.y;
            acc.z += windAcc.z;
        }

        if (t->nodeHomeSpring > 0.0f)
        {
            // Giảm ảnh hưởng của gió/trường lực ở sát đầu vệt để đầu vệt bám sát vũ khí,
            // nhưng giữ nguyên độ cứng của lò xo kéo về nodeHome.
            float depth = (float)h / (float)(t->historyCount - 1);
            float externalScale = 0.25f + 0.75f * depth;
            acc.x *= externalScale;
            acc.y *= externalScale;
            acc.z *= externalScale;

            Vector3 pull = Vector3Subtract(t->nodeHome[idx], t->history[idx]);
            acc.x += pull.x * t->nodeHomeSpring;
            acc.y += pull.y * t->nodeHomeSpring;
            acc.z += pull.z * t->nodeHomeSpring;
        }

        t->nodeVelocity[idx] = (Vector3){
            (t->nodeVelocity[idx].x + acc.x * dt) * viscDamp,
            (t->nodeVelocity[idx].y + acc.y * dt) * viscDamp,
            (t->nodeVelocity[idx].z + acc.z * dt) * viscDamp};
        t->history[idx] = (Vector3){
            t->history[idx].x + t->nodeVelocity[idx].x * dt,
            t->history[idx].y + t->nodeVelocity[idx].y * dt,
            t->history[idx].z + t->nodeVelocity[idx].z * dt};

        ClampFollowerDeviation(t, idx, h);
    }

    if (t->nodeHomeSpring > 0.0f)
    {
        for (int pass = 0; pass < TRAIL_CLOTH_CONSTRAIN_ITERS; pass++)
        {
            for (int h = hStart; h < t->historyCount; h++)
            {
                int idx = (t->historyHead - h + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT;
                int lead = (t->historyHead - h + 1 + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT;
                Ribbon_ConstrainSegment(&t->history[lead], &t->history[idx],
                                        t->nodeRest[lead], true, RIBBON_CONSTRAIN_MAX);
                Ribbon_ConstrainSegment(&t->history[lead], &t->history[idx],
                                        t->nodeRest[lead] * TRAIL_CLOTH_MIN_SPACING, true,
                                        RIBBON_CONSTRAIN_MIN);
            }
        }
    }
}

void InitTrailSystem(void)
{
    TrailRibbonSystem_Reset();
    /* The module loads its own default material now. It used to be handed one
     * Shader by main.c, which cannot work once the shader is a permutation: the
     * caller would have to know which blend each trail ends up using. */
    s_defaultShader[TRAIL_SHADER_BODY] = ResourceManager_LoadShaderVariant(
        NULL, "core/trails/shaders/trail_glow.fs",
        VFXRender_OutputDefines(VFX_SURFACE_ALPHA));
    s_defaultShader[TRAIL_SHADER_EMISSION] = ResourceManager_LoadShaderVariant(
        NULL, "core/trails/shaders/trail_glow.fs",
        VFXRender_OutputDefines(VFX_SURFACE_ADDITIVE));
    shaderCacheCount = 0;
    for (int i = 0; i < MAX_TRAIL_PARTICLES; i++)
    {
        trailPool[i].active = false;
        trailPool[i].nextFree = i + 1;
        s_slotListIndex[i] = -1;
    }
    freeListHead = 0;
    activeCount = 0;

    if (s_tubeNoiseImg.data == NULL)
    {
        s_tubeNoiseImg = LoadImage("assets/textures/volume_noise.png");
        if (s_tubeNoiseImg.data != NULL)
            ImageFormat(&s_tubeNoiseImg, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        else
            TraceLog(LOG_WARNING, "TRAIL: volume_noise.png missing — tube deformation "
                                  "falls back to the procedural field");
    }
    if (s_tubeFlatTex.id == 0)
    {
        Image flat = GenImageColor(2, 2, WHITE);
        s_tubeFlatTex = LoadTextureFromImage(flat);
        UnloadImage(flat);
    }
}

TrailEntity *GetTrail(int id) { return (id < 0 || id >= MAX_TRAIL_PARTICLES) ? NULL : &trailPool[id]; }

static void KillTrailInternal(int id)
{
    if (!trailPool[id].active) return;
    TrailDeathCallback death = trailPool[id].onDeath;
    Vector3 position = trailPool[id].position;
    float scale = trailPool[id].scale;
    TrailRibbonSystem_Kill(id);
    trailPool[id].active = false;
    int listIdx = s_slotListIndex[id];
    int lastId = s_activeIds[activeCount - 1];
    s_activeIds[listIdx] = lastId;
    s_slotListIndex[lastId] = listIdx;
    s_slotListIndex[id] = -1;
    activeCount--;
    // Remove before notifying. Keep the slot reserved through the callback so
    // nested spawns cannot overwrite this entity or steal an eviction slot.
    if (death) death(position, scale);
    trailPool[id].nextFree = freeListHead;
    freeListHead = id;
}

void KillTrail(int id)
{
    if (id >= 0 && id < MAX_TRAIL_PARTICLES && trailPool[id].active)
        KillTrailInternal(id);
}
int GetActiveTrailCount(void) { return activeCount; }

static bool EvictLowestPriorityTrail(VFXPriority incomingPriority)
{
    int evictIdx = -1;
    VFXPriority evictPriority = VFX_PRIORITY_HIGH_ULTIMATE;
    float evictLifetime = 999999.0f;
    for (int i = 0; i < MAX_TRAIL_PARTICLES; i++)
    {
        if (!trailPool[i].active)
            continue;
        if (evictIdx == -1 || trailPool[i].priority < evictPriority ||
            (trailPool[i].priority == evictPriority && trailPool[i].lifetime < evictLifetime))
        {
            evictIdx = i;
            evictPriority = trailPool[i].priority;
            evictLifetime = trailPool[i].lifetime;
        }
    }
    if (evictIdx == -1 || evictPriority > incomingPriority)
        return false;
    KillTrailInternal(evictIdx);
    return true;
}

int SpawnTrailEntity(TrailConfig config)
{
    if (s_unloading) return -1;
    TrailConfig_Unify(&config);
    if (!Field_FiniteVector(config.pos) || !Field_FiniteVector(config.vel) ||
        !isfinite(config.life) || !isfinite(config.trailLength) ||
        !isfinite(config.spacingMeters) || !isfinite(config.sampleHz)) return -1;
    if (config.trailLength > TRAIL_HISTORY_COUNT) config.trailLength = TRAIL_HISTORY_COUNT;
    if (freeListHead < 0 || freeListHead >= MAX_TRAIL_PARTICLES)
        if (!EvictLowestPriorityTrail(config.priority))
            return -1;

    int index = freeListHead;
    ++s_generation[index];
    freeListHead = trailPool[index].nextFree;
    TrailEntity *t = &trailPool[index];

    t->type = config.type;
    t->position = config.pos;
    t->velocity = config.vel;
    t->target = config.target;
    t->length = config.len;
    t->thickness = config.thick;
    t->trailLength = config.trailLength;
    t->lifetime = config.life;
    t->maxLifetime = config.life;
    t->active = true;
    t->angle = config.initialAngle;
    t->wobblePhase = config.wobblePhase;
    t->scale = config.scale;
    t->sprite = config.tex;
    t->shader = config.shader;
    t->tint = config.tint;
    t->onUpdate = config.onUpdate;
    t->onDeath = config.onDeath;
    t->ownerTag = config.ownerTag;
    t->wobbleAmplitudeOverride = config.wobbleAmplitudeOverride;
    t->curveRangeOverride = config.curveRangeOverride;
    t->forceField = config.forceField;
    t->gradient = config.gradient;
    t->spriteAnim = config.spriteAnim;
    t->priority = config.priority;
    t->orbitRadius = config.orbitRadius;
    t->orbitSpeed = config.orbitSpeed;
    t->orbitAxis = config.orbitAxis;
    t->orbitPhase = config.orbitPhase;
    t->blendMode = config.blendMode;
    t->timeSinceLastFollowerUpdate = 0.0f;
    t->fadeAccumulator = 0.0f;
    t->historyHead = 0;
    t->driftVelocity = (Vector3){0, 0, 0};
    t->axisOrigin = (Vector3){0, 0, 0};
    t->axisDir = (Vector3){0, 0, 0};
    t->attachedTransform = NULL;
    t->attachLocalOffset = (Vector3){0, 0, 0};

    t->collisionCheck = config.collisionCheck;
    t->uvTiling = (config.uvTiling != 0.0f) ? config.uvTiling : 1.0f;
    t->uvScrollSpeed = config.uvScrollSpeed;
    t->uvScrollOffset = 0.0f;
    t->tubeNoiseSpanLen = 0.0f;
    t->minVertexDistance = config.minVertexDistance;
    t->widthEnvelope = config.widthEnvelope;
    t->smoothSpline = config.smoothSpline;
    t->disableInnerCore = config.disableInnerCore;
    t->useCustomBlendMode = config.useCustomBlendMode;
    t->widthCurve = config.widthCurve;
    t->alphaCurve = config.alphaCurve;
    t->distortionStrength = config.distortionStrength;
    t->distortionSpeed = (config.distortionSpeed != 0.0f) ? config.distortionSpeed : 1.0f;
    t->helixAxis = config.helixAxis;
    t->helixRadius = config.helixRadius;
    t->helixTurns = config.helixTurns;
    t->helixPhase = config.helixPhase;
    t->ribbonMode = config.ribbonMode;
    t->fixedNormal = config.fixedNormal;

    t->layers = config.layers;
    t->layerCount = config.layerCount < 0 ? 0 :
        (config.layerCount > TRAIL_MAX_LAYERS ? TRAIL_MAX_LAYERS : config.layerCount);
    if (t->layers == NULL)
        t->layerCount = 0;
    t->uvMetresPerTile = config.uvMetresPerTile;
    // Match the minimum rest length used by the follower constraints.
    t->spacingMeters = config.spacingMeters > 0.0f ? fmaxf(1e-4f, config.spacingMeters) : 0.0f;
    t->laidDist = 0.0f;
    t->hasSpacingAnchor = false;
    t->nodeHomeSpring = config.nodeHomeSpring;
    t->nodeHomeMaxDev = config.nodeHomeMaxDev;
    t->nodeOrderFrac = (config.nodeOrderFrac > 0.49f) ? 0.49f : config.nodeOrderFrac;
    t->sampleHz = config.sampleHz;
    t->sampleAcc = 0.0f;
    t->teleportSpeed = config.teleportSpeed;
    t->nodeDrag = config.nodeDrag;
    t->idleSpeed = config.idleSpeed;
    t->shape = config.shape;
    t->tubeRadialSegs = (config.tubeRadialSegs > 0) ? config.tubeRadialSegs
                                                    : TRAIL_TUBE_RADIAL_DEFAULT;
    if (t->tubeRadialSegs > TRAIL_TUBE_RADIAL_MAX)
        t->tubeRadialSegs = TRAIL_TUBE_RADIAL_MAX;
    t->tubeMaxRings = (config.tubeMaxRings > 0) ? config.tubeMaxRings
                                                : TRAIL_TUBE_RINGS_DEFAULT;
    t->tubeGeomSegs = (config.tubeGeomSegs > 0) ? config.tubeGeomSegs : 0;
    t->section = (config.sectionCount >= 3) ? config.section : NULL;
    t->sectionCount = (t->section != NULL) ? config.sectionCount : 0;
    if (t->sectionCount > TRAIL_TUBE_RADIAL_MAX)
        t->sectionCount = TRAIL_TUBE_RADIAL_MAX;
    t->tubeCaps = config.tubeCaps;
    t->tubeVolumeShading = config.tubeVolumeShading;
    t->tubeDeformFrozen = config.tubeDeformFrozen;
    if (config.tubeVolumeShading)
        EnsureTrailVolumeShader();
    t->tubeSingleSided = config.tubeSingleSided;
    t->tubeNoiseAmp = config.tubeNoiseAmp;
    t->volumeOptics = NULL;
    t->volumeWake = NULL;
    t->dropletConfig = config.dropletConfig;
    t->tubeShapeConfig = config.tubeShapeConfig;
    t->prevAttachPos = config.pos;
    t->lateralOffset = (Vector3){0, 0, 0};
    t->hasPrevAttach = false;
    t->frozen = false;

    // ── BỔ SUNG FLOWMAP CONFIG ──────────────────────────────────────────
    t->flowMap = (config.flowMap != NULL) ? *config.flowMap : (Texture2D){0};
    t->flowSpeed = config.flowSpeed;
    t->flowStrength = config.flowStrength;
    t->flowTiling = (config.flowTiling != 0.0f) ? config.flowTiling : 1.0f;
    t->useFlowMap = config.useFlowMap || t->flowMap.id > 0;
    t->noiseMask = (config.noiseMask != NULL) ? *config.noiseMask : (Texture2D){0};
    t->dissolve = config.dissolve;
    t->maskTiling = (config.maskTiling > 0.0f) ? config.maskTiling : 1.0f;
    t->flowTimeAccumulator = 0.0f;

    // GPU deform + packed material (mode 0 = classic pipeline untouched).
    t->deform = config.deform;
    t->material = config.material;
    if (config.material.appearance != VFX_APPEARANCE_INHERIT)
    {
        BlendMode legacyBlend = config.useCustomBlendMode ? config.blendMode
                                                          : ((config.blendMode > 0) ? config.blendMode : BLEND_ADDITIVE);
        VFXSurfaceMode legacySurface = legacyBlend == BLEND_ALPHA
                                           ? VFX_SURFACE_ALPHA
                                           : (legacyBlend == BLEND_ALPHA_PREMULTIPLY
                                                  ? VFX_SURFACE_PREMULTIPLIED
                                                  : VFX_SURFACE_ADDITIVE);
        VFXResolvedAppearance appearance = VFXAppearance_Resolve(
            config.material.appearance,
            (VFXResolvedAppearance){
                .surface = legacySurface,
                .contrast = config.material.contrastProfile,
                .bodyOpacity = config.material.bodyOpacity,
                .emissionIntensity = config.material.hdrGain,
                .emissionThreshold = 1.0f,
                .unlit = true});
        t->useCustomBlendMode = true;
        // Trail shaders already expose separate BODY and EMISSION resolvers.
        // A premultiplied semantic therefore maps to alpha body + additive
        // emission, rather than asking straight-colour ribbon vertices to obey
        // a premultiplied blend contract they cannot encode.
        t->blendMode = appearance.surface == VFX_SURFACE_ALPHA
                           ? BLEND_ALPHA
                           : BLEND_ADDITIVE;
        t->material.contrastProfile = appearance.contrast;
        t->material.bodyOpacity = appearance.bodyOpacity;
        t->material.hdrGain = appearance.emissionIntensity > 0.0f
                                  ? appearance.emissionIntensity
                                  : 1.0f;
    }

    for (int h = 0; h < TRAIL_HISTORY_COUNT; h++)
    {
        t->nodeVelocity[h] = (Vector3){0, 0, 0};
        t->nodeHome[h] = config.pos;
        t->nodeRest[h] = 0.0f;
        t->nodeUV[h] = 0.0f;
    }

    if (config.type == TRAIL_TYPE_WISP)
    {
        int maxNodes = (config.trailLength > 0.0f) ? (int)config.trailLength : TRAIL_HISTORY_COUNT;
        if (maxNodes > TRAIL_HISTORY_COUNT)
            maxNodes = TRAIL_HISTORY_COUNT;
        if (maxNodes < 2)
            maxNodes = 2;
        t->historyCount = maxNodes;
        t->nodeRestLen = (maxNodes > 1 && config.len > 0.0f) ? config.len / (float)(maxNodes - 1) : 0.0f;
        Vector3 strandDir = (Vector3LengthSqr(config.target) > 1e-8f) ? Vector3Normalize(config.target) : (Vector3){0, 0, 1};
        for (int h = 0; h < maxNodes; h++)
        {
            float u = (maxNodes > 1) ? (float)h / (float)(maxNodes - 1) : 0.0f;
            t->history[h] = (Vector3){config.pos.x + strandDir.x * u * config.len, config.pos.y + strandDir.y * u * config.len, config.pos.z + strandDir.z * u * config.len};
            t->nodeVelocity[h] = config.vel;
            t->nodeUV[h] = (1.0f - u) * config.len;
        }
    }
    else if (config.type == TRAIL_TYPE_FOLLOWER)
    {
        t->historyCount = 0;
        t->nodeRestLen = 0.0f;
    }
    else
    {
        t->historyCount = 0;
        t->nodeRestLen = 0.0f;
        for (int h = 0; h < TRAIL_HISTORY_COUNT; h++)
            t->history[h] = config.pos;
    }

    activeCount++;
    s_slotListIndex[index] = activeCount - 1;
    s_activeIds[activeCount - 1] = index;
    return index;
}

void UpdateFollowerPosition(int id, Vector3 newTipPos)
{
    if (id < 0 || id >= MAX_TRAIL_PARTICLES || !trailPool[id].active || trailPool[id].type != TRAIL_TYPE_FOLLOWER)
        return;
    TrailEntity *t = &trailPool[id];
    if (!Field_FiniteVector(newTipPos)) return;

    if (t->historyCount == 0)
    {
        t->historyHead = 0;
        t->historyCount = 1;
        t->history[0] = newTipPos;
        t->nodeHome[0] = newTipPos;
        t->nodeVelocity[0] = (Vector3){0, 0, 0};
        t->nodeRest[0] = (t->spacingMeters > 1e-4f) ? t->spacingMeters : 1e-4f;
        t->nodeUV[0] = t->laidDist;
        t->position = newTipPos;
        t->timeSinceLastFollowerUpdate = 0.0f;
        t->fadeAccumulator = 0.0f;
        return;
    }

    int prevAnchor = (t->historyCount > 1)
                         ? ((t->historyHead - 1 + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT)
                         : t->historyHead;
    const Vector3 *restPath = t->volumeWake ? t->nodeHome : t->history;
    float distToAnchorSqr = Vector3DistanceSqr(newTipPos, restPath[prevAnchor]);

    bool shouldInsert = (t->historyCount == 1) ||
                        (t->minVertexDistance <= 0.0f) ||
                        (distToAnchorSqr >= t->minVertexDistance * t->minVertexDistance);

    if (shouldInsert)
    {
        int prev = t->historyHead;
        t->historyHead = (t->historyHead + 1) % TRAIL_HISTORY_COUNT;
        GrowHistoryTowardMaxNodes(t);

        float step = Vector3Distance(newTipPos, restPath[prev]);
        if (step < 1e-4f)
            step = (t->spacingMeters > 1e-4f) ? t->spacingMeters : 1e-4f;
        t->nodeRest[t->historyHead] = step;
        t->laidDist += step;
        t->nodeUV[t->historyHead] = t->laidDist;
    }
    else
    {
        float step = sqrtf(distToAnchorSqr);
        if (step < 1e-4f)
            step = 1e-4f;
        t->nodeRest[t->historyHead] = step;
        t->laidDist = t->nodeUV[prevAnchor] + step;
        t->nodeUV[t->historyHead] = t->laidDist;
    }

    t->history[t->historyHead] = newTipPos;
    t->nodeHome[t->historyHead] = newTipPos;
    t->nodeVelocity[t->historyHead] = (Vector3){0, 0, 0};
    t->position = newTipPos;
    t->timeSinceLastFollowerUpdate = 0.0f;
    t->fadeAccumulator = 0.0f;
}

/* Distance sampling owns sampleAcc in metres. It takes precedence over
 * sampling in seconds. The last slot is always the exact live tip. */
static void MotionRibbon_SampleFollower(int id, Vector3 newTipPos)
{
    TrailEntity *t = &trailPool[id];
    if (t->spacingMeters <= 0.0f || t->historyCount == 0) {
        UpdateFollowerPosition(id, newTipPos);
        return;
    }

    if (!t->hasSpacingAnchor) {
        t->spacingAnchor = t->history[t->historyHead];
        t->position = t->spacingAnchor;
        t->hasSpacingAnchor = true;
        t->historyHead = (t->historyHead + 1) % TRAIL_HISTORY_COUNT;
        GrowHistoryTowardMaxNodes(t);
        t->sampleAcc = 0.0f;
    }

    const Vector3 from = t->position;
    const float distance = Vector3Distance(from, newTipPos);
    if (!isfinite(distance)) {
        t->hasPrevAttach = false;
        return;
    }
    const double spacing = t->spacingMeters;
    const double total = (double)t->sampleAcc + distance;
    if (total >= spacing && distance > 0.0f) {
        // Drop knots that the ring would immediately overwrite. Avoid a
        // float subtraction loop that can stall on large displacements.
        const double crossed = floor(total / spacing);
        const double remainderM = fmod(total, spacing);
        int keep = (int)fmin(crossed, (double)TRAIL_HISTORY_COUNT);
        double end = (double)t->laidDist + (total - remainderM);
        for (int k = keep - 1; k >= 0; --k) {
            double offset = remainderM + (double)k * spacing;
            float f = Clamp((float)(1.0 - offset / distance), 0.0f, 1.0f);
            int h = t->historyHead;
            t->spacingAnchor = Vector3Lerp(from, newTipPos, f);
            t->history[h] = t->nodeHome[h] = t->spacingAnchor;
            t->nodeVelocity[h] = (Vector3){0};
            t->nodeRest[h] = t->spacingMeters;
            t->nodeUV[h] = (float)(end - (double)k * spacing);
            t->historyHead = (h + 1) % TRAIL_HISTORY_COUNT;
            GrowHistoryTowardMaxNodes(t);
        }
        t->laidDist = (float)end;
        t->sampleAcc = (float)remainderM;
    } else {
        t->sampleAcc = (float)total;
    }

    t->position = newTipPos;
    t->timeSinceLastFollowerUpdate = 0.0f;
    t->fadeAccumulator = 0.0f;
    int h = t->historyHead;
    t->history[h] = t->nodeHome[h] = newTipPos;
    t->nodeVelocity[h] = (Vector3){0};
    t->nodeUV[h] = t->laidDist + t->sampleAcc;
    t->nodeRest[h] = fmaxf(t->sampleAcc, 1e-4f);
}

static void FollowerCut(TrailEntity *t, Vector3 tip)
{
    t->historyHead = 0;
    t->historyCount = 1;
    t->history[0] = tip;
    t->nodeHome[0] = tip;
    t->nodeVelocity[0] = (Vector3){0, 0, 0};
    t->nodeRest[0] = (t->spacingMeters > 1e-4f) ? t->spacingMeters : 1e-4f;
    t->nodeUV[0] = t->laidDist; // preserve odometer phase across cuts
    t->position = tip;
    t->prevAttachPos = tip;
    t->timeSinceLastFollowerUpdate = 0.0f;
    t->fadeAccumulator = 0.0f;
    t->sampleAcc = 0.0f;
    t->hasSpacingAnchor = false;
}

#include "trail_volume_wake.inl"

void Trail_SetLateralOffset(int id, Vector3 worldOffset)
{
    if (id < 0 || id >= MAX_TRAIL_PARTICLES || !trailPool[id].active)
        return;
    TrailEntity *t = &trailPool[id];
    if (t->attachedTransform && t->hasPrevAttach)
        t->prevAttachPos = Vector3Add(t->prevAttachPos,
                                      Vector3Subtract(worldOffset, t->lateralOffset));
    t->lateralOffset = worldOffset;
}

void Trail_SetFrozen(int id, bool frozen)
{
    if (id < 0 || id >= MAX_TRAIL_PARTICLES || !trailPool[id].active)
        return;
    trailPool[id].frozen = frozen;
}

void Trail_SetHdrGain(int id, float gain)
{
    if (id < 0 || id >= MAX_TRAIL_PARTICLES || !trailPool[id].active || !isfinite(gain))
        return;
    if (gain < 0.0f)
        gain = 0.0f;
    trailPool[id].material.hdrGain = gain;
}

void Trail_SetStaticPath(int id, Vector3 tail, Vector3 head, int nodeCount)
{
    if (id < 0 || id >= MAX_TRAIL_PARTICLES || !trailPool[id].active)
        return;

    TrailEntity *t = &trailPool[id];
    if (t->type != TRAIL_TYPE_FOLLOWER || !Field_FiniteVector(tail) || !Field_FiniteVector(head))
        return;
    if (nodeCount < 2)
        nodeCount = 2;
    if (nodeCount > TRAIL_HISTORY_COUNT)
        nodeCount = TRAIL_HISTORY_COUNT;

    float length = Vector3Distance(tail, head);
    t->historyCount = nodeCount;
    t->historyHead = nodeCount - 1;
    t->laidDist = length;
    for (int i = 0; i < nodeCount; i++)
    {
        float u = (float)i / (float)(nodeCount - 1);
        Vector3 p = Vector3Lerp(tail, head, u);
        t->history[i] = p;
        t->nodeHome[i] = p;
        t->nodeVelocity[i] = (Vector3){0, 0, 0};
        t->nodeRest[i] = (i > 0) ? length / (float)(nodeCount - 1) : 0.0f;
        t->nodeUV[i] = length * u;
    }
    t->position = head;
    t->prevAttachPos = head;
    t->hasPrevAttach = true;
    t->attachedTransform = NULL;
    t->sampleAcc = 0.0f;
    t->hasSpacingAnchor = false;
    t->fadeAccumulator = 0.0f;
    t->frozen = true;
}

void SetFollowerAxis(int id, Vector3 axisOrigin, Vector3 axisDir)
{
    if (id >= 0 && id < MAX_TRAIL_PARTICLES && trailPool[id].active && trailPool[id].type == TRAIL_TYPE_FOLLOWER)
    {
        trailPool[id].axisOrigin = axisOrigin;
        trailPool[id].axisDir = axisDir;
    }
}

void Trail_AttachToTransform(int id, const Matrix *targetTransform, Vector3 localOffset)
{
    if (id >= 0 && id < MAX_TRAIL_PARTICLES && trailPool[id].active && trailPool[id].type == TRAIL_TYPE_FOLLOWER)
    {
        trailPool[id].attachedTransform = targetTransform;
        trailPool[id].attachLocalOffset = localOffset;
    }
}

void Trail_SetFollowerOrbit(int id, float radius, float speed, Vector3 axis, float phase)
{
    if (id >= 0 && id < MAX_TRAIL_PARTICLES && trailPool[id].active && trailPool[id].type == TRAIL_TYPE_FOLLOWER)
    {
        trailPool[id].orbitRadius = radius;
        trailPool[id].orbitSpeed = speed;
        trailPool[id].orbitAxis = axis;
        trailPool[id].orbitPhase = phase;
    }
}

void UpdateTrailSystem(float dt)
{
    if (!isfinite(dt) || dt <= 0.0f || s_unloading) return;
    float time = TimeFX_Elapsed();
    TrailRibbonSystem_BeginUpdate(dt, time);

    // A callback can kill any id and spawn a new trail at the same index.
    // Process each original generation at most once, even on swap removal.
    struct { int id; unsigned int generation; } frame[MAX_TRAIL_PARTICLES];
    const int count = activeCount;
    for (int a = 0; a < count; ++a) {
        int id = s_activeIds[a];
        frame[a].id = id;
        frame[a].generation = s_generation[id];
    }
    for (int a = 0; a < count; ++a)
    {
        int i = frame[a].id;
        TrailEntity *t = &trailPool[i];
        if (!t->active || s_generation[i] != frame[a].generation) continue;
        t->lifetime -= dt;
        if (t->lifetime <= 0.0f)
        {
            KillTrailInternal(i);
            continue;
        }

        if (TrailRibbonSystem_Update(i, dt)) continue;

        if (t->useFlowMap)
        {
            t->flowTimeAccumulator += dt;
        }
        t->uvScrollOffset += t->uvScrollSpeed * dt;

        if (t->volumeWake && !t->frozen)
            TrailVolume_UpdateWake(i, t, dt);

        if (t->tubeShapeConfig != NULL && t->tubeShapeConfig->noiseWavelength > 0.0f &&
            t->historyCount > 1)
        {
            float rawSpanLen = 0.0f;
            int limit = t->historyCount - 1;
            if (limit > TRAIL_HISTORY_COUNT - 1)
                limit = TRAIL_HISTORY_COUNT - 1;
            for (int k = 0; k < limit; k++)
            {
                int i0 = GetHistoryNodeIndex(t, k);
                int i1 = GetHistoryNodeIndex(t, k + 1);
                rawSpanLen += Vector3Distance(t->history[i0], t->history[i1]);
            }
            if (t->tubeNoiseSpanLen <= 0.0f)
                t->tubeNoiseSpanLen = rawSpanLen;
            else
            {
                float tau = 0.35f;
                float alpha = 1.0f - expf(-dt / tau);
                t->tubeNoiseSpanLen += (rawSpanLen - t->tubeNoiseSpanLen) * alpha;
            }
        }

        bool fed = false;
        if (!t->volumeWake && t->type == TRAIL_TYPE_FOLLOWER && t->attachedTransform != NULL)
        {
            fed = true;
            Vector3 localPos = t->attachLocalOffset;
            if (t->orbitRadius > 0.0f)
            {
                t->orbitPhase += t->orbitSpeed * dt;
                Vector3 axis = Vector3Normalize(t->orbitAxis);
                if (Vector3LengthSqr(axis) > 0.0f)
                {
                    Quaternion q = QuaternionFromAxisAngle(axis, t->orbitPhase);
                    Vector3 arbitrary = (fabsf(axis.x) > 0.9f) ? (Vector3){0, 1, 0} : (Vector3){1, 0, 0};
                    Vector3 ortho = Vector3Normalize(Vector3CrossProduct(axis, arbitrary));
                    Vector3 rotated = Vector3RotateByQuaternion(ortho, q);
                    localPos = (Vector3){localPos.x + rotated.x * t->orbitRadius, localPos.y + rotated.y * t->orbitRadius, localPos.z + rotated.z * t->orbitRadius};
                }
            }
            Vector3 tip = Vector3Transform(localPos, *t->attachedTransform);
            tip = Vector3Add(tip, t->lateralOffset);
            bool finite = Field_FiniteVector(tip);
            float moved = finite && t->hasPrevAttach ? Vector3Distance(tip, t->prevAttachPos) : 0.0f;
            if (!finite) {
                t->hasPrevAttach = false;
                t->timeSinceLastFollowerUpdate = 0.0f;
            }
            else if (t->frozen) {
                t->prevAttachPos = tip;
                t->timeSinceLastFollowerUpdate = 0.0f;
            }
            else if (!t->hasPrevAttach || !isfinite(moved)) {
                FollowerCut(t, tip);
                t->hasPrevAttach = true;
            }
            else if (t->teleportSpeed > 0.0f && moved > t->teleportSpeed * dt)
            {
                TraceLog(LOG_INFO,
                         "TRAIL: follower %d cut — transform jumped %.2f m "
                         "(> %.1f m/s * %.4f s); path odometer held at %.2f m.",
                         i, moved, t->teleportSpeed, dt, t->laidDist);
                FollowerCut(t, tip);
            }
            else if (t->spacingMeters <= 0.0f && t->idleSpeed > 0.0f &&
                     dt > 1e-6f && (moved / dt) <= t->idleSpeed)
            {
                fed = false;
                t->prevAttachPos = tip;
            }
            else if (t->spacingMeters <= 0.0f && t->sampleHz > 0.0f)
            {
                // Reconstruct the true sampling instants including carry
                // from the preceding frame. On hitches keep newest samples.
                double interval = 1.0 / t->sampleHz;
                double elapsed = (double)t->sampleAcc + dt;
                int steps = (int)fmin(floor(elapsed / interval), TRAIL_SAMPLE_STEPS_MAX);
                double remainderSec = steps ? fmod(elapsed, interval) : elapsed;
                t->sampleAcc = (float)remainderSec;
                for (int n = steps - 1; n >= 0; --n) {
                    float f = Clamp((float)(1.0 - (remainderSec + n * interval) / dt), 0.0f, 1.0f);
                    UpdateFollowerPosition(i, Vector3Lerp(t->prevAttachPos, tip, f));
                }
                t->prevAttachPos = tip;
                t->timeSinceLastFollowerUpdate = 0.0f;
            }
            else
            {
                MotionRibbon_SampleFollower(i, tip);
                t->prevAttachPos = tip;
            }
        }

        switch (t->type)
        {
        case TRAIL_TYPE_PROJECTILE:
            UpdateProjectilePhysics(i, t, dt, time);
            break;
        case TRAIL_TYPE_WISP:
            UpdateWispPhysics(t, dt, time);
            break;
        case TRAIL_TYPE_PORTAL:
            t->angle += TRAIL_PORTAL_SPIN_DEG_PER_SEC * dt;
            break;
        case TRAIL_TYPE_FOLLOWER:
            if (!t->volumeWake) UpdateFollowerPhysics(i, t, dt, time, fed);
            break;
        }

        if (t->active && s_generation[i] == frame[a].generation && t->onUpdate)
            t->onUpdate(i, dt);
    }
    TrailRibbonSystem_EndUpdate();
}

// Forward declaration
static void DrawTrailRibbon(const TrailEntity *t, const RibbonPoint *points,
                            int count, Texture2D texture, Camera3D camera);

static float TrailLayerPassAlphaMul(const TrailEntity *t, const TrailLayer *ly)
{
    return TrailRibbon_LayerAlpha(t, ly, s_drawLayerFilter);
}

float TrailRibbon_LayerAlpha(const TrailEntity *t, const TrailLayer *ly, int layerFilter)
{
    float a = ly->alphaMul > 0 ? ly->alphaMul : 1;
    if (layerFilter == 0 && TrailUsesAdditiveBlend(t) && t->material.bodyOpacity > 0) {
        // The deform shader multiplies coverage by bodyOpacity itself.
        if (!TrailUsesVolumeShader(t) && TrailUsesDeformShader(t)) return 1.0f;
        return fminf(t->material.bodyOpacity, 1.0f);
    }
    return a;
}

static bool TrailLayerWhitensThisPass(const TrailEntity *t)
{
    return !(s_drawLayerFilter == 0 && TrailUsesAdditiveBlend(t) &&
             t->material.bodyOpacity > 0.0f);
}

static void DrawLayeredRibbon(const TrailEntity *t, int drawCount, Texture2D fallbackTex, Camera3D camera)
{
    for (int L = 0; L < t->layerCount; L++)
    {
        if (s_drawLayerFilter == 0 && TrailUsesAdditiveBlend(t) &&
            t->layerCount >= 2 && L != 1)
            continue;
        const TrailLayer *ly = &t->layers[L];
        float wMul = (ly->widthMul > 0.0f) ? ly->widthMul : 1.0f;
        float aMul = TrailLayerPassAlphaMul(t, ly);
        float sMul = (ly->scrollMul != 0.0f) ? ly->scrollMul : 1.0f;
        for (int h = 0; h < drawCount; h++)
        {
            scratchLayer[h] = scratchOuter[h];
            scratchLayer[h].halfWidth *= wMul;
            if (!TrailUsesDeformShader(t))
                scratchLayer[h].v -= t->uvScrollOffset * sMul;
            float a = (float)scratchOuter[h].tint.a * aMul;
            if (ly->headAlphaPow > 0.0f)
                a *= powf(scratchSegRatio[h], ly->headAlphaPow);
            if (a < 0.0f)
                a = 0.0f;
            if (a > 255.0f)
                a = 255.0f;
            Color col = scratchOuter[h].tint;
            if (ly->whiten > 0.0f && TrailLayerWhitensThisPass(t))
            {
                float w = (ly->whiten > 1.0f) ? 1.0f : ly->whiten;
                col.r = (unsigned char)(col.r + (255 - col.r) * w);
                col.g = (unsigned char)(col.g + (255 - col.g) * w);
                col.b = (unsigned char)(col.b + (255 - col.b) * w);
            }
            col.a = (unsigned char)(a + 0.5f);
            scratchLayer[h].tint = col;
        }
        Texture2D tex = (ly->texture != NULL) ? *ly->texture : fallbackTex;
        DrawTrailRibbon(t, scratchLayer, drawCount, tex, camera);
    }
}

static void DrawLayeredTube(const TrailEntity *t, int drawCount, Texture2D fallbackTex)
{
    if (drawCount < 2)
        return;

    static Vector3 path[TRAIL_HISTORY_COUNT];
    int n = drawCount;
    if (n > TRAIL_HISTORY_COUNT)
        n = TRAIL_HISTORY_COUNT;
    for (int i = 0; i < n; i++)
        path[i] = scratchOuter[n - 1 - i].position;

    int radial = t->tubeRadialSegs;
    if (radial < 3)
        radial = 3;
    if (radial > TUBE_MESH_MAX_RADIAL)
        radial = TUBE_MESH_MAX_RADIAL;
    int segs = (t->tubeGeomSegs > 0) ? t->tubeGeomSegs
                                     : ((t->tubeMaxRings > 0) ? t->tubeMaxRings : TRAIL_TUBE_RINGS_DEFAULT);
    if (segs > TUBE_MESH_MAX_SEGMENTS) segs = TUBE_MESH_MAX_SEGMENTS;
    if (TrailUsesVolumeShader(t))
    {
        GfxQuality q = GfxQuality_Get();
        if (q <= GFX_LOW)
        {
            segs = (segs * 5) / 10;
            radial = (radial * 10) / 16;
            if (segs < 10) segs = 10;
            if (radial < 8) radial = 8;
        }
        else if (q == GFX_MED)
        {
            segs = (segs * 3) / 4;
            radial = (radial * 12) / 16;
            if (segs < 14) segs = 14;
            if (radial < 10) radial = 10;
        }
    }
    if (segs > TUBE_MESH_MAX_SEGMENTS)
        segs = TUBE_MESH_MAX_SEGMENTS;
    if (segs < 2)
        segs = 2;

    float runNoiseAmp = t->tubeNoiseAmp;
    float runNoiseOffset = t->tubeDeformFrozen ? 0.0f : (-t->uvScrollOffset * 0.5f);
    float buildTime = t->tubeDeformFrozen ? 0.0f : TimeFX_Elapsed();
    const unsigned char *runPixels = (const unsigned char *)s_tubeNoiseImg.data;
    int runW = s_tubeNoiseImg.width, runH = s_tubeNoiseImg.height;

    static PMDropletMesh dropMesh;
    static PMTubeMesh tubeMesh;
    PMDropletConfig dropCfg;
    PMTubeConfig tubeCfg;
    int shape = 0; /* 1 = giọt nước, 2 = ống */
    if (t->dropletConfig != NULL)
    {
        shape = 1;
        dropCfg = *t->dropletConfig;
        dropCfg.noiseAmp = runNoiseAmp;
        dropCfg.noiseOffset = runNoiseOffset;
        if (dropCfg.noisePixels == NULL)
        {
            dropCfg.noisePixels = runPixels;
            dropCfg.noiseImgW = runW;
            dropCfg.noiseImgH = runH;
        }
    }
    else if (t->tubeShapeConfig != NULL)
    {
        shape = 2;
        tubeCfg = *t->tubeShapeConfig;
        tubeCfg.noiseAmp = runNoiseAmp;
        tubeCfg.noiseOffset = runNoiseOffset * tubeCfg.noiseOffsetScrollMul;
        tubeCfg.noiseSpanLenOverride = t->tubeNoiseSpanLen;
        if (tubeCfg.noisePixels == NULL)
        {
            tubeCfg.noisePixels = runPixels;
            tubeCfg.noiseImgW = runW;
            tubeCfg.noiseImgH = runH;
        }
    }
    else
    {
        TraceLog(LOG_WARNING,
                 "TRAIL: TRAIL_SHAPE_TUBE nhưng không có dropletConfig lẫn "
                 "tubeShapeConfig — không có hình để dựng, bỏ qua");
        return;
    }

    float headR = scratchOuter[0].halfWidth;
    if (headR <= 1e-4f)
        return;

    float arcLen = 0.0f;
    for (int i = 1; i < n; i++)
        arcLen += Vector3Distance(path[i], path[i - 1]);

    int tailNode = NodeIndexForSegRatio(t, drawCount, drawCount - 1);
    int headNode = NodeIndexForSegRatio(t, drawCount, 0);

    if (shape == 2 && tubeCfg.noiseWavelength > 0.0f)
    {
        double oldest = t->nodeUV[tailNode];
        tubeCfg.noiseOffset += (float)(fmod(oldest, 8192.0) / tubeCfg.noiseWavelength);
        tubeCfg.puffPhase += (float)remainder(oldest / tubeCfg.noiseWavelength * tubeCfg.puffCycles, 1.0);
    }

    if (shape == 1)
        PMDroplet_BuildAlongPath(&dropMesh, path, n, headR, 0.0f, 1.0f,
                                 buildTime, segs, radial, &dropCfg);
    else if (shape == 2)
        PMTube_BuildAlongPath(&tubeMesh, path, n, headR, 0.0f, 1.0f,
                              buildTime, segs, radial, &tubeCfg);

    for (int L = 0; L < t->layerCount; L++)
    {
        if (s_drawLayerFilter == 0 && TrailUsesAdditiveBlend(t) &&
            t->layerCount >= 2 && L != 1)
            continue;
        const TrailLayer *ly = &t->layers[L];
        float aMul = TrailLayerPassAlphaMul(t, ly);
        VFXContrastLayer contrastLayer =
            (s_drawLayerFilter == 0 ||
             (s_drawLayerFilter < 0 && !TrailUsesAdditiveBlend(t)))
                ? VFX_CONTRAST_BODY
                : VFX_CONTRAST_EMISSION;
        Color col = VFXContrast_ApplyColor(scratchOuter[0].tint,
                                           t->material.contrastProfile,
                                           contrastLayer);
        float a = (float)col.a * aMul;
        if (a > 255.0f)
            a = 255.0f;
        if (ly->whiten > 0.0f && TrailLayerWhitensThisPass(t))
        {
            float w = (ly->whiten > 1.0f) ? 1.0f : ly->whiten;
            col.r = (unsigned char)(col.r + (255 - col.r) * w);
            col.g = (unsigned char)(col.g + (255 - col.g) * w);
            col.b = (unsigned char)(col.b + (255 - col.b) * w);
        }
        Texture2D tex = (ly->texture != NULL && ly->texture->id != 0)
                            ? *ly->texture
                            : ((s_tubeFlatTex.id != 0) ? s_tubeFlatTex : fallbackTex);
        float sMul = (ly->scrollMul != 0.0f) ? ly->scrollMul : 1.0f;
        float mpt = (t->uvMetresPerTile > 0.01f) ? t->uvMetresPerTile : 1.0f;
        float uvBase = t->nodeUV[tailNode] / mpt;
        float tiles = (t->nodeUV[headNode] - t->nodeUV[tailNode]) / mpt;
        if (tiles <= 0.0f)
            tiles = arcLen / mpt;
        if (tiles < 0.5f)
            tiles = 0.5f;
        rlSetTexture(tex.id);
        float uvOff = uvBase - t->uvScrollOffset * sMul;
        if (shape == 2 && TrailUsesVolumeShader(t))
        {
            Color base = (Color){col.r, col.g, col.b, (unsigned char)a};
            Color tailCol = (t->volumeOptics && t->volumeOptics->tailTint.a > 0)
                                ? (Color){t->volumeOptics->tailTint.r, t->volumeOptics->tailTint.g,
                                          t->volumeOptics->tailTint.b, (unsigned char)a}
                                : base;
            if (t->volumeOptics && t->volumeOptics->tailTint.a > 0 &&
                ly->whiten > 0.0f && TrailLayerWhitensThisPass(t))
            {
                float w = (ly->whiten > 1.0f) ? 1.0f : ly->whiten;
                tailCol.r = (unsigned char)(tailCol.r + (255 - tailCol.r) * w);
                tailCol.g = (unsigned char)(tailCol.g + (255 - tailCol.g) * w);
                tailCol.b = (unsigned char)(tailCol.b + (255 - tailCol.b) * w);
            }
            float fadeInEnd = tubeCfg.fadeInEnd > 0.0f ? tubeCfg.fadeInEnd : 0.10f;
            float fadeOutStart = tubeCfg.fadeOutStart > 0.0f ? tubeCfg.fadeOutStart : 0.72f;
            const PMTubeMesh *drawMesh = &tubeMesh;
            static PMTubeMesh scaledMesh;
            if (ly->widthMul > 0.01f && fabsf(ly->widthMul - 1.0f) > 0.01f)
            {
                scaledMesh = tubeMesh;
                int segsOut = scaledMesh.segments;
                int radOut = scaledMesh.radialSegs;
                float invRad = 1.0f / (float)(radOut > 0 ? radOut : 1);
                for (int ri = 0; ri <= segsOut; ri++)
                {
                    Vector3 center = {0};
                    for (int rj = 0; rj < radOut; rj++)
                    {
                        center.x += scaledMesh.rings[ri][rj].x;
                        center.y += scaledMesh.rings[ri][rj].y;
                        center.z += scaledMesh.rings[ri][rj].z;
                    }
                    center.x *= invRad;
                    center.y *= invRad;
                    center.z *= invRad;
                    for (int rj = 0; rj < radOut; rj++)
                    {
                        Vector3 p = scaledMesh.rings[ri][rj];
                        scaledMesh.rings[ri][rj] = (Vector3){
                            center.x + (p.x - center.x) * ly->widthMul,
                            center.y + (p.y - center.y) * ly->widthMul,
                            center.z + (p.z - center.z) * ly->widthMul,
                        };
                    }
                    scaledMesh.ringRadius[ri] *= ly->widthMul;
                }
                drawMesh = &scaledMesh;
            }
            PMTube_DrawFadedColored(drawMesh, tiles, uvOff, base, tailCol,
                                    fadeInEnd, fadeOutStart, mpt);
        }
        else
        {
            rlColor4ub(col.r, col.g, col.b, (unsigned char)a);
            if (shape == 1)
                PMDroplet_DrawEx(&dropMesh, tiles, uvOff);
            else if (shape == 2)
                PMTube_DrawEx(&tubeMesh, tiles, uvOff);
        }
    }
    rlSetTexture(0);
    rlColor4ub(255, 255, 255, 255);
}

void TrailRibbon_BindAppearance(Shader shader, const TrailEntity *t, Camera3D camera, int layerFilter)
{
    if (shader.id == 0)
        return;
    const DeformLocs *L = GetCachedDeformLocs(shader);
    int nodeArc = 0;
    if (L->nodeArc >= 0)
        SetShaderValue(shader, L->nodeArc, &nodeArc, SHADER_UNIFORM_INT);
    float time = fmodf(TimeFX_Elapsed(), 4096.0f);
    int timeLoc = GetCachedTimeLoc(shader);
    if (timeLoc >= 0)
        SetShaderValue(shader, timeLoc, &time, SHADER_UNIFORM_FLOAT);
    const TrailDeformConfig *d = &t->deform;
    const TrailMaterialConfig *m = &t->material;
    float contrastParams[4];
    VFXContrast_GetShaderParams(m->contrastProfile, contrastParams);
    if (L->contrastParams >= 0)
        SetShaderValue(shader, L->contrastParams, contrastParams,
                       SHADER_UNIFORM_VEC4);

    if (L->deformMode >= 0)
        SetShaderValue(shader, L->deformMode, &d->mode, SHADER_UNIFORM_FLOAT);
    if (L->waveAmpA >= 0)
        SetShaderValue(shader, L->waveAmpA, d->ampA, SHADER_UNIFORM_VEC3);
    if (L->waveAmpB >= 0)
        SetShaderValue(shader, L->waveAmpB, d->ampB, SHADER_UNIFORM_VEC3);
    if (L->waveFreq >= 0)
        SetShaderValue(shader, L->waveFreq, d->freq, SHADER_UNIFORM_VEC3);
    if (L->waveSpeed >= 0)
        SetShaderValue(shader, L->waveSpeed, d->speed, SHADER_UNIFORM_VEC3);
    if (L->wavePhase >= 0)
        SetShaderValue(shader, L->wavePhase, &d->phase, SHADER_UNIFORM_FLOAT);
    if (L->waveStrength >= 0)
        SetShaderValue(shader, L->waveStrength, &d->strength, SHADER_UNIFORM_FLOAT);
    if (L->curlScale >= 0)
        SetShaderValue(shader, L->curlScale, &d->curlScale, SHADER_UNIFORM_FLOAT);
    {
        float env[2] = {d->envHead, d->envTail};
        if (L->waveEnv >= 0)
            SetShaderValue(shader, L->waveEnv, env, SHADER_UNIFORM_VEC2);
    }
    if (L->roll >= 0)
    {
        float roll[2] = {d->rollRate, d->rollSpeed};
        SetShaderValue(shader, L->roll, roll, SHADER_UNIFORM_VEC2);
    }
    if (L->drift >= 0)
    {
        float drift[3] = {d->drift.x, d->drift.y, d->drift.z};
        SetShaderValue(shader, L->drift, drift, SHADER_UNIFORM_VEC3);
    }
    if (L->jitter >= 0)
    {
        float jit[4] = {d->jitter.x, d->jitter.y, d->jitter.z, d->jitter.w};
        SetShaderValue(shader, L->jitter, jit, SHADER_UNIFORM_VEC4);
    }
    if (L->widthProfile >= 0)
    {
        float wp[4] = {d->widthProf.x, d->widthProf.y, d->widthProf.z, d->widthProf.w};
        SetShaderValue(shader, L->widthProfile, wp, SHADER_UNIFORM_VEC4);
    }
    if (L->shard >= 0)
    {
        float sh[2] = {d->shard.x, d->shard.y};
        SetShaderValue(shader, L->shard, sh, SHADER_UNIFORM_VEC2);
    }
    if (L->wave >= 0)
    {
        float w[4] = {d->wave.x, d->wave.y, d->wave.z, d->wave.w};
        SetShaderValue(shader, L->wave, w, SHADER_UNIFORM_VEC4);
    }
    if (L->noise >= 0)
    {
        float ns[4] = {d->noise.x, d->noise.y, d->noise.z, d->noise.w};
        SetShaderValue(shader, L->noise, ns, SHADER_UNIFORM_VEC4);
    }
    if (L->helix >= 0)
    {
        float hx[4] = {d->helix.x, d->helix.y, d->helix.z, d->helix.w};
        SetShaderValue(shader, L->helix, hx, SHADER_UNIFORM_VEC4);
    }
    if (L->lane >= 0)
    {
        float ln[4] = {d->lane.x, d->lane.y, d->lane.z, d->lane.w};
        SetShaderValue(shader, L->lane, ln, SHADER_UNIFORM_VEC4);
    }
    if (L->cap >= 0)
    {
        float cp[2] = {d->cap.x, d->cap.y};
        SetShaderValue(shader, L->cap, cp, SHADER_UNIFORM_VEC2);
    }
    if (L->p0 >= 0)
    {
        float p0[4] = {m->p0.x, m->p0.y, m->p0.z, m->p0.w};
        SetShaderValue(shader, L->p0, p0, SHADER_UNIFORM_VEC4);
    }
    if (L->p1 >= 0)
    {
        float p1[4] = {m->p1.x, m->p1.y, m->p1.z, m->p1.w};
        SetShaderValue(shader, L->p1, p1, SHADER_UNIFORM_VEC4);
    }
    if (L->p2 >= 0)
    {
        float p2[4] = {m->p2.x, m->p2.y, m->p2.z, m->p2.w};
        SetShaderValue(shader, L->p2, p2, SHADER_UNIFORM_VEC4);
    }
    if (L->uvScale >= 0)
    {
        float uvs[2] = {m->uvScale.x > 0.001f ? m->uvScale.x : 1.0f, m->uvScale.y > 0.001f ? m->uvScale.y : 1.0f};
        SetShaderValue(shader, L->uvScale, uvs, SHADER_UNIFORM_VEC2);
    }
    if (L->seed >= 0)
        SetShaderValue(shader, L->seed, &m->seed, SHADER_UNIFORM_FLOAT);
    if (L->maxDist >= 0)
        SetShaderValue(shader, L->maxDist, &m->maxDist, SHADER_UNIFORM_FLOAT);
    if (L->add >= 0)
        SetShaderValue(shader, L->add, &m->add, SHADER_UNIFORM_FLOAT);
    if (L->alpha >= 0)
    {
        float al = m->alpha > 0.001f ? m->alpha : 1.0f;
        SetShaderValue(shader, L->alpha, &al, SHADER_UNIFORM_FLOAT);
    }
    if (L->style >= 0)
    {
        SetShaderValue(shader, L->style, &m->style, SHADER_UNIFORM_FLOAT);
    }
    if (L->colRamp >= 0)
    {
        float cr[12];
        for (int k = 0; k < 4; k++)
        {
            cr[k * 3 + 0] = m->colRamp[k].r / 255.0f;
            cr[k * 3 + 1] = m->colRamp[k].g / 255.0f;
            cr[k * 3 + 2] = m->colRamp[k].b / 255.0f;
        }
        SetShaderValueV(shader, L->colRamp, cr, SHADER_UNIFORM_VEC3, 4);
    }

    if (d->mode >= 0.5f && d->mode < 1.5f)
    {
        MeshDeformField warp;
        MeshDeform_Clear(&warp);
        MeshDeform_AddLayer(&warp, (MeshDeformLayer){
                                       .kind = MESH_DEFORM_SINE, .direction = MESH_DEFORM_DIR_AXIS, .tiling = {0.0f, d->freq[0]}, .amplitude = 2.0f * d->ampA[0], .speed = d->speed[0], .phase = d->phase, .env = UV_ENV_NONE});
        MeshDeform_AddLayer(&warp, (MeshDeformLayer){
                                       .kind = MESH_DEFORM_SINE, .direction = MESH_DEFORM_DIR_AXIS, .tiling = {0.0f, d->freq[1]}, .amplitude = 2.0f * d->ampA[1], .speed = d->speed[1], .phase = d->phase, .env = UV_ENV_NONE});
        MeshDeform_AddLayer(&warp, (MeshDeformLayer){
                                       .kind = MESH_DEFORM_SINE, .direction = MESH_DEFORM_DIR_TANGENT, .tiling = {0.0f, d->freq[0]}, .amplitude = 2.0f * d->ampB[0], .speed = d->speed[0], .phase = d->phase, .env = UV_ENV_NONE});
        MeshDeform_AddLayer(&warp, (MeshDeformLayer){
                                       .kind = MESH_DEFORM_SINE, .direction = MESH_DEFORM_DIR_TANGENT, .tiling = {0.0f, d->freq[1]}, .amplitude = 2.0f * d->ampB[1], .speed = d->speed[1], .phase = d->phase, .env = UV_ENV_NONE});
        MeshDeform_Apply(&warp, shader, &L->meshWarp);
    }
    {
        Vector3 n;
        if (t->ribbonMode == RIBBON_WORLD_UP)
            n = (Vector3){0.0f, 1.0f, 0.0f};
        else if (t->ribbonMode == RIBBON_FIXED_NORMAL)
            n = Vector3Normalize(t->fixedNormal);
        else
            n = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
        if (L->stripNormal >= 0)
            SetShaderValue(shader, L->stripNormal, &n, SHADER_UNIFORM_VEC3);
    }

    {
        BlendMode srcBm = t->useCustomBlendMode
                              ? t->blendMode
                              : ((t->blendMode > 0) ? t->blendMode : BLEND_ADDITIVE);
        float pass = (layerFilter == 0 || srcBm == BLEND_ALPHA)
                         ? 0.0f
                         : ((srcBm == BLEND_ALPHA_PREMULTIPLY) ? 2.0f : 1.0f);
        float bodyOpacity = (m->bodyOpacity > 0.0f) ? m->bodyOpacity :
                            (srcBm == BLEND_ALPHA ? 1.0f : 0.0f);
        float toneMapSafe = (m->contrastProfile == VFX_CONTRAST_MAGIC) ? 1.0f : 0.0f;
        if (bodyOpacity > 1.0f)
            bodyOpacity = 1.0f;
        if (L->renderPass >= 0)
            SetShaderValue(shader, L->renderPass, &pass, SHADER_UNIFORM_FLOAT);
        if (L->bodyOpacity >= 0)
            SetShaderValue(shader, L->bodyOpacity, &bodyOpacity, SHADER_UNIFORM_FLOAT);
        if (L->toneMapSafe >= 0)
            SetShaderValue(shader, L->toneMapSafe, &toneMapSafe, SHADER_UNIFORM_FLOAT);
    }

    if (L->matMode >= 0)
        SetShaderValue(shader, L->matMode, &m->mode, SHADER_UNIFORM_FLOAT);
    if (L->wispMix >= 0)
        SetShaderValue(shader, L->wispMix, &m->wispMix, SHADER_UNIFORM_FLOAT);
    if (L->dissolve >= 0)
        SetShaderValue(shader, L->dissolve, &m->dissolve, SHADER_UNIFORM_FLOAT);
    if (L->dissolveSoft >= 0)
        SetShaderValue(shader, L->dissolveSoft, &m->dissolveSoft, SHADER_UNIFORM_FLOAT);
    {
        float tiling[2] = {m->tilingX, m->tilingY};
        if (L->tiling >= 0)
            SetShaderValue(shader, L->tiling, tiling, SHADER_UNIFORM_VEC2);
    }
    {
        float pan[4] = {m->panCoarse, m->panFine, 0.0f, 0.0f};
        if (L->panSpeed >= 0)
            SetShaderValue(shader, L->panSpeed, pan, SHADER_UNIFORM_VEC4);
    }
    {
        float a = m->tailFadeA >= m->tailFadeB ? 1.0f : m->tailFadeA;
        float b = m->tailFadeA >= m->tailFadeB ? 1.0f : m->tailFadeB;
        if (L->tailFadeA >= 0)
            SetShaderValue(shader, L->tailFadeA, &a, SHADER_UNIFORM_FLOAT);
        if (L->tailFadeB >= 0)
            SetShaderValue(shader, L->tailFadeB, &b, SHADER_UNIFORM_FLOAT);
    }

    // Each mode owns its gain, arc and tail tint, including after a mode change.
    {
        if (m->mode >= 1.5f && (m->style <= 0.5f || m->style >= 15.5f)) {
            UVDeformField warp;
            UVDeform_Clear(&warp);
            float spread = m->waveSpread;
            UVDeform_AddLayer(&warp, (UVDeformLayer){
                                         .kind = UV_DEFORM_SINE, .driveAxis = 0, .outAxis = 0, .amplitude = m->waveAmp, .frequency = m->waveFreq, .speed = m->waveTravel, .phase = d->phase, .env = UV_ENV_HEAD_WELD, .envAxis = 1, .envStart = 0.0f, .envEnd = d->envHead});
            UVDeform_AddLayer(&warp, (UVDeformLayer){
                                         .kind = UV_DEFORM_SINE, .driveAxis = 0, .outAxis = 0, .amplitude = m->waveAmp * (1.0f - 0.28f * spread), .frequency = m->waveFreq * (1.0f + 0.73f * spread), .speed = m->waveTravel * 1.41f, .phase = d->phase * 2.3f, .env = UV_ENV_HEAD_WELD, .envAxis = 1, .envStart = 0.0f, .envEnd = d->envHead});
            UVDeform_AddLayer(&warp, (UVDeformLayer){
                                         .kind = UV_DEFORM_SINE, .driveAxis = 0, .outAxis = 0, .amplitude = m->waveAmp * (1.0f + 0.25f * spread), .frequency = m->waveFreq * (1.0f - 0.39f * spread), .speed = m->waveTravel * 0.67f, .phase = d->phase * 4.1f, .env = UV_ENV_HEAD_WELD, .envAxis = 1, .envStart = 0.0f, .envEnd = d->envHead});
            UVDeform_Apply(&warp, shader, &L->uvWarp);

        }

        float hdrGain = (m->hdrGain > 0.0f) ? m->hdrGain : 1.0f;
        if (TrailUsesAdditiveBlend(t))
            hdrGain = VFXContrast_ApplyEmissionIntensity(
                hdrGain, m->contrastProfile);
        float band[4] = {m->bundleWidth, m->edgeSoft, hdrGain,
                         (m->strandGain > 0.0f) ? m->strandGain : 1.0f};
        float strandFlow[4] = {m->flowStrength, m->bundleWeight, m->stretchUV, 0.0f};
        if (L->bandShape >= 0)
            SetShaderValue(shader, L->bandShape, band, SHADER_UNIFORM_VEC4);
        if (L->strandFlow >= 0)
            SetShaderValue(shader, L->strandFlow, strandFlow, SHADER_UNIFORM_VEC4);

        float coreShape[2] = {(m->coreHalfWidth > 0.0f) ? m->coreHalfWidth : 0.18f,
                              (m->coreDensityGate > 0.0f) ? m->coreDensityGate : 0.45f};
        if (L->coreShape >= 0)
            SetShaderValue(shader, L->coreShape, coreShape, SHADER_UNIFORM_VEC2);

        float tailShape[4] = {m->tailStagger, m->tailDissolve,
                              (m->tailNarrow > 0.0f) ? m->tailNarrow : 1.0f, 0.0f};
        if (L->tailShape >= 0)
            SetShaderValue(shader, L->tailShape, tailShape, SHADER_UNIFORM_VEC4);

        float arc[2] = {0.0f, 1.0f};
        if (t->historyCount > 1)
        {
            int drawCount = CalculateDrawCount(t);
            if (drawCount > 1)
            {
                int headNode = NodeIndexForSegRatio(t, drawCount, 0);
                int tailNode = NodeIndexForSegRatio(t, drawCount, drawCount - 1);
                float span = t->nodeUV[headNode] - t->nodeUV[tailNode];
                if (t->spacingMeters > 0.0f && t->hasSpacingAnchor && t->historyCount >= 3)
                {
                    int N = t->historyCount;
                    int maxNodes = (t->trailLength > 0.0f) ? (int)t->trailLength : TRAIL_HISTORY_COUNT;
                    if (maxNodes > TRAIL_HISTORY_COUNT)
                        maxNodes = TRAIL_HISTORY_COUNT;
                    float residual = t->sampleAcc;
                    float fHead = Clamp(residual / t->spacingMeters, 0.0f, 1.0f);
                    float iHead = (float)(N - 2) + fHead;
                    float iTail = (N >= maxNodes) ? fHead : 0.0f;
                    span = (iHead - iTail) * t->spacingMeters;
                }
                if (span > 0.001f)
                {
                    arc[0] = fmodf(t->nodeUV[headNode], 8192.0f);
                    arc[1] = span;
                }
            }
        }
        if (L->pathArc >= 0)
            SetShaderValue(shader, L->pathArc, arc, SHADER_UNIFORM_VEC2);

        VFXContrastLayer hotLayer = TrailUsesAdditiveBlend(t)
                                        ? VFX_CONTRAST_EMISSION
                                        : VFX_CONTRAST_BODY;
        Color hotColor = VFXContrast_ApplyColor(
            m->hotColor, m->contrastProfile, hotLayer);
        float hot[3] = {hotColor.r / 255.0f, hotColor.g / 255.0f,
                        hotColor.b / 255.0f};
        if (m->hotColor.r == 0 && m->hotColor.g == 0 && m->hotColor.b == 0)
        {
            Color fallbackHot = VFXContrast_ApplyColor(
                WHITE, m->contrastProfile, hotLayer);
            hot[0] = fallbackHot.r / 255.0f;
            hot[1] = fallbackHot.g / 255.0f;
            hot[2] = fallbackHot.b / 255.0f;
        }
        if (L->colHot >= 0)
            SetShaderValue(shader, L->colHot, hot, SHADER_UNIFORM_VEC3);

        Color tailColor = VFXContrast_ApplyColor(
            m->tailColor, m->contrastProfile, VFX_CONTRAST_BODY);
        float tailCol[3] = {tailColor.r / 255.0f, tailColor.g / 255.0f,
                            tailColor.b / 255.0f};
        if (m->mode >= 1.5f && m->tailColor.r == 0 && m->tailColor.g == 0 && m->tailColor.b == 0)
        {
            Color fallbackTail = VFXContrast_ApplyColor(
                t->tint, m->contrastProfile, VFX_CONTRAST_BODY);
            tailCol[0] = fallbackTail.r / 255.0f;
            tailCol[1] = fallbackTail.g / 255.0f;
            tailCol[2] = fallbackTail.b / 255.0f;
        }
        if (L->colTail >= 0)
            SetShaderValue(shader, L->colTail, tailCol, SHADER_UNIFORM_VEC3);
    }
}

static void ApplyDeformUniforms(const TrailEntity *t, Camera3D camera)
{
    TrailRibbon_BindAppearance(s_deformShader, t, camera, s_drawLayerFilter);
}

static void DrawTrailRibbon(const TrailEntity *t, const RibbonPoint *points, int count,
                            Texture2D texture, Camera3D camera)
{
    VFXContrastLayer contrastLayer =
        (s_drawLayerFilter == 0 ||
         (s_drawLayerFilter < 0 && !TrailUsesAdditiveBlend(t)))
            ? VFX_CONTRAST_BODY
            : VFX_CONTRAST_EMISSION;
    if (TrailUsesDeformShader(t))
        DrawRibbonStripDeformedProfiledEx(
            points, count, texture, camera, t->ribbonMode, t->fixedNormal,
            t->material.contrastProfile, contrastLayer);
    else
        DrawRibbonStripProfiledEx(
            points, count, texture, camera, t->ribbonMode, t->fixedNormal,
            t->material.contrastProfile, contrastLayer);
}

static void DrawTrailGeometry(TrailEntity *t, Camera3D camera, const TrailCameraBasis *camBasis, float time)
{
    float lifeRatio = t->maxLifetime > 0.0f ? Clamp(t->lifetime / t->maxLifetime, 0.0f, 1.0f) : 0.0f;
    Color c = t->tint;

    if (TrailUsesDeformShader(t) && !TrailUsesVolumeShader(t))
    {
        // Flush batch hiện tại trước khi ghi đè bộ uniform per-instance của s_deformShader
        rlDrawRenderBatchActive();
        ApplyDeformUniforms(t, camera);
    }

    if (t->type == TRAIL_TYPE_PROJECTILE)
    {
        if (t->historyCount > 1)
        {
            int drawCount = CalculateDrawCount(t);

            for (int h = 0; h < drawCount; h++)
            {
                float segRatio = 1.0f - (float)h / (float)(drawCount - 1);
                float taper = (t->widthEnvelope != TRAIL_WIDTH_ENVELOPE_UNIFORM || t->widthCurve)
                                  ? ComputeWidthEnvelopeFast(t, segRatio, time)
                                  : segRatio * (0.55f + 0.45f * segRatio);
                Color nodeColor = t->gradient ? ColorGradient_Sample(t->gradient, segRatio) : c;
                if (t->alphaCurve)
                {
                    float aMul = SkillCurve_Eval(t->alphaCurve, segRatio);
                    nodeColor.a = (unsigned char)((float)nodeColor.a * (aMul < 0.0f ? 0.0f : (aMul > 1.0f ? 1.0f : aMul)));
                }

                Vector3 posNode = (drawCount == t->historyCount && !t->hasSpacingAnchor)
                    ? t->history[GetHistoryNodeIndex(t, drawCount - 1 - h)]
                    : GetInterpolatedPosition(t, segRatio);
                if (t->distortionStrength > 0.0f)
                {
                    float dTime = time * t->distortionSpeed;
                    float nX = (Noise_Perlin3D(posNode.x * 0.8f + dTime, posNode.y * 0.8f, posNode.z * 0.8f) - 0.5f) * 2.0f;
                    float nY = (Noise_Perlin3D(posNode.x * 0.8f, posNode.y * 0.8f + dTime, posNode.z * 0.8f + 17.7f) - 0.5f) * 2.0f;
                    float nZ = (Noise_Perlin3D(posNode.x * 0.8f + 31.4f, posNode.y * 0.8f, posNode.z * 0.8f + dTime) - 0.5f) * 2.0f;
                    posNode.x += nX * t->distortionStrength;
                    posNode.y += nY * t->distortionStrength;
                    posNode.z += nZ * t->distortionStrength;
                }

                scratchOuter[h].position = posNode;
                scratchOuter[h].halfWidth = t->thickness * TRAIL_PROJECTILE_OUTER_WIDTH_MUL * taper;
                scratchOuter[h].v = TrailUsesDeformShader(t)
                                        ? (float)h / (float)(drawCount - 1)
                                        : (segRatio * t->uvTiling - t->uvScrollOffset);
                scratchOuter[h].tint = (Color){(unsigned char)(segRatio * nodeColor.r), nodeColor.g, nodeColor.b, (unsigned char)((nodeColor.a / 255.0f) * TRAIL_PROJECTILE_OUTER_ALPHA_MAX * lifeRatio)};

                scratchInner[h].position = scratchOuter[h].position;
                scratchInner[h].halfWidth = t->thickness * TRAIL_PROJECTILE_INNER_WIDTH_MUL * taper;
                scratchInner[h].v = scratchOuter[h].v;
                scratchInner[h].tint = (Color){(unsigned char)(segRatio * nodeColor.r), nodeColor.g, nodeColor.b, (unsigned char)(nodeColor.a * lifeRatio)};
            }
            Texture2D ribbonTex = t->sprite.id > 0 ? t->sprite : s_globalTrailTex;
            DrawTrailRibbon(t, scratchOuter, drawCount, ribbonTex, camera);
            if (!t->disableInnerCore)
            {
                DrawTrailRibbon(t, scratchInner, drawCount, ribbonTex, camera);
            }
        }

        Vector3 right = camBasis->right;
        Vector3 up = camBasis->up;

        float vx = t->velocity.x, vy = t->velocity.y, vz = t->velocity.z;
        float len2 = vx * vx + vy * vy + vz * vz;
        float rotation = 0.0f;
        if (len2 > 1e-6f)
        {
            float invL = 1.0f / sqrtf(len2);
            Vector3 vDir = {vx * invL, vy * invL, vz * invL};
            rotation = atan2f(Vector3DotProduct(vDir, up), Vector3DotProduct(vDir, right));
        }

        Color spriteTint = {128, 128, 128, (unsigned char)(255.0f * lifeRatio)};
        Rectangle uvRect = {0.0f, 0.0f, 1.0f, 1.0f};
        if (t->spriteAnim)
            uvRect = SpriteAnim_CalculateUV(t->spriteAnim, t->maxLifetime - t->lifetime, NULL);
        float quadHeight = t->spriteAnim ? (t->length * TRAIL_PROJECTILE_QUAD_LENGTH_MUL) : (t->thickness * TRAIL_PROJECTILE_QUAD_THICK_MUL);

        if (t->sprite.id > 0)
            DrawCameraFacingQuad(camBasis, t->position, t->length * TRAIL_PROJECTILE_QUAD_LENGTH_MUL, quadHeight, rotation, spriteTint, t->sprite, uvRect);
    }
    else if (t->type == TRAIL_TYPE_WISP)
    {
        if (t->historyCount > 1)
        {
            int drawCount = CalculateDrawCount(t);

            for (int h = 0; h < drawCount; h++)
            {
                float segRatio = 1.0f - (float)h / (float)(drawCount - 1);
                float taper = (t->widthEnvelope != TRAIL_WIDTH_ENVELOPE_UNIFORM || t->widthCurve)
                                  ? ComputeWidthEnvelopeFast(t, segRatio, time)
                                  : ComputeWispStyleTaper(segRatio);
                Color nodeColor = c;
                if (t->gradient)
                {
                    Color gradCol = ColorGradient_Sample(t->gradient, segRatio);
                    nodeColor = (Color){(unsigned char)((gradCol.r / 255.0f) * c.r), (unsigned char)((gradCol.g / 255.0f) * c.g), (unsigned char)((gradCol.b / 255.0f) * c.b), (unsigned char)((gradCol.a / 255.0f) * c.a)};
                }
                if (t->alphaCurve)
                {
                    float aMul = SkillCurve_Eval(t->alphaCurve, segRatio);
                    nodeColor.a = (unsigned char)((float)nodeColor.a * (aMul < 0.0f ? 0.0f : (aMul > 1.0f ? 1.0f : aMul)));
                }

                Vector3 posNode = (drawCount == t->historyCount && !t->hasSpacingAnchor)
                    ? t->history[GetHistoryNodeIndex(t, drawCount - 1 - h)]
                    : GetInterpolatedPosition(t, segRatio);
                if (t->distortionStrength > 0.0f)
                {
                    float dTime = time * t->distortionSpeed;
                    float nX = (Noise_Perlin3D(posNode.x * 0.15f + dTime, posNode.y * 0.15f, posNode.z * 0.15f) - 0.5f) * 2.0f;
                    float nY = (Noise_Perlin3D(posNode.x * 0.15f, posNode.y * 0.15f + dTime, posNode.z * 0.15f + 17.7f) - 0.5f) * 2.0f;
                    float nZ = (Noise_Perlin3D(posNode.x * 0.15f + 31.4f, posNode.y * 0.15f, posNode.z * 0.15f + dTime) - 0.5f) * 2.0f;
                    posNode.x += nX * t->distortionStrength;
                    posNode.y += nY * t->distortionStrength;
                    posNode.z += nZ * t->distortionStrength;
                }

                float cpuTaper = (t->material.style > 0.5f) ? 1.0f : taper;
                scratchOuter[h].position = posNode;
                scratchOuter[h].halfWidth = t->thickness * cpuTaper;
                scratchOuter[h].v = TrailUsesDeformShader(t)
                                        ? (float)h / (float)(drawCount - 1)
                                        : (segRatio * t->uvTiling - t->uvScrollOffset);
                float alphaScale = (t->material.mode > 0.5f || t->layerCount > 0)
                                       ? ((float)nodeColor.a * lifeRatio * cpuTaper)
                                       : ((nodeColor.a / 255.0f) * 180.0f * lifeRatio * taper);
                scratchOuter[h].tint = (Color){nodeColor.r, nodeColor.g, nodeColor.b,
                                               (unsigned char)Clamp(alphaScale, 0.0f, 255.0f)};
                scratchTaper[h] = cpuTaper;
                scratchSegRatio[h] = segRatio;
            }
            Texture2D ribbonTex = t->sprite.id > 0 ? t->sprite : s_globalTrailTex;
            if (t->layerCount > 0)
            {
                DrawLayeredRibbon(t, drawCount, ribbonTex, camera);
            }
            else
            {
                DrawTrailRibbon(t, scratchOuter, drawCount, ribbonTex, camera);

                if (!t->disableInnerCore)
                {
                    for (int h = 0; h < drawCount; h++)
                    {
                        float taper = scratchTaper[h];
                        scratchInner[h].position = scratchOuter[h].position;
                        scratchInner[h].halfWidth = t->thickness * 0.35f * taper;
                        scratchInner[h].v = scratchOuter[h].v;
                        scratchInner[h].tint = (Color){255, 255, 255, (unsigned char)Clamp(180.0f * lifeRatio * taper, 0.0f, 255.0f)};
                    }
                    DrawTrailRibbon(t, scratchInner, drawCount, ribbonTex, camera);
                }
            }
        }
    }
    else if (t->type == TRAIL_TYPE_PORTAL)
    {
        float radius = t->length;
        float age = t->maxLifetime - t->lifetime;
        if (age < TRAIL_PORTAL_SPAWN_GROW_TIME)
            radius *= (age / TRAIL_PORTAL_SPAWN_GROW_TIME);
        Rectangle uvRect = t->spriteAnim ? SpriteAnim_CalculateUV(t->spriteAnim, age, NULL) : (Rectangle){0, 0, 1, 1};
        Texture2D portalTex = t->sprite.id > 0 ? t->sprite : s_globalTrailTex;
        DrawCameraFacingQuad(camBasis, t->position, radius * TRAIL_PORTAL_QUAD_SIZE_MUL, radius * TRAIL_PORTAL_QUAD_SIZE_MUL, t->angle * DEG2RAD, (Color){c.r, c.g, c.b, (unsigned char)(c.a * lifeRatio)}, portalTex, uvRect);
    }
    else if (t->type == TRAIL_TYPE_FOLLOWER)
    {
        if (t->historyCount > 1)
        {
            int drawCount = CalculateDrawCount(t);

            for (int h = 0; h < drawCount; h++)
            {
                float segRatio = 1.0f - (float)h / (float)(drawCount - 1);
                float taper = (t->widthEnvelope != TRAIL_WIDTH_ENVELOPE_UNIFORM || t->widthCurve)
                                  ? ComputeWidthEnvelopeFast(t, segRatio, time)
                                  : ComputeWispStyleTaper(segRatio);
                Color nodeColor = c;
                if (t->gradient)
                {
                    Color gradCol = ColorGradient_Sample(t->gradient, segRatio);
                    nodeColor = (Color){(unsigned char)((gradCol.r / 255.0f) * c.r), (unsigned char)((gradCol.g / 255.0f) * c.g), (unsigned char)((gradCol.b / 255.0f) * c.b), (unsigned char)((gradCol.a / 255.0f) * c.a)};
                }
                if (t->alphaCurve)
                {
                    float aMul = SkillCurve_Eval(t->alphaCurve, segRatio);
                    nodeColor.a = (unsigned char)((float)nodeColor.a * (aMul < 0.0f ? 0.0f : (aMul > 1.0f ? 1.0f : aMul)));
                }

                Vector3 posNode = (drawCount == t->historyCount && !t->hasSpacingAnchor)
                    ? t->history[GetHistoryNodeIndex(t, drawCount - 1 - h)]
                    : GetInterpolatedPosition(t, segRatio);
                if (t->distortionStrength > 0.0f)
                {
                    float dTime = time * t->distortionSpeed;
                    float nX = (Noise_Perlin3D(posNode.x * 0.8f + dTime, posNode.y * 0.8f, posNode.z * 0.8f) - 0.5f) * 2.0f;
                    float nY = (Noise_Perlin3D(posNode.x * 0.8f, posNode.y * 0.8f + dTime, posNode.z * 0.8f + 17.7f) - 0.5f) * 2.0f;
                    float nZ = (Noise_Perlin3D(posNode.x * 0.8f + 31.4f, posNode.y * 0.8f, posNode.z * 0.8f + dTime) - 0.5f) * 2.0f;
                    posNode.x += nX * t->distortionStrength;
                    posNode.y += nY * t->distortionStrength;
                    posNode.z += nZ * t->distortionStrength;
                }
                posNode = ApplyAnchoredHelix(t, posNode, segRatio);
                float cpuTaper = (t->material.style > 0.5f) ? 1.0f : taper;
                scratchOuter[h].position = posNode;
                scratchOuter[h].halfWidth = t->thickness * cpuTaper;
                scratchOuter[h].v = TrailUsesDeformShader(t)
                                        ? (float)h / (float)(drawCount - 1)
                                        : ((t->uvMetresPerTile > 0.0f)
                                               ? (TrailPathMetres(t, segRatio) / t->uvMetresPerTile)
                                               : (segRatio * t->uvTiling));
                scratchOuter[h].tint = (Color){nodeColor.r, nodeColor.g, nodeColor.b,
                                               (unsigned char)Clamp(nodeColor.a * lifeRatio * cpuTaper, 0.0f, 255.0f)};
                scratchTaper[h] = cpuTaper;
                scratchSegRatio[h] = segRatio;
            }

            Texture2D ribbonTex = t->sprite.id > 0 ? t->sprite : s_globalTrailTex;
            if (t->layerCount > 0 && t->shape == TRAIL_SHAPE_TUBE)
            {
                if (!s_volumeGroupCullDisabled)
                {
                    rlDrawRenderBatchActive();
                    if (!t->tubeSingleSided) rlDisableBackfaceCulling();
                }
                DrawLayeredTube(t, drawCount, ribbonTex);
                if (!s_volumeGroupCullDisabled)
                {
                    rlDrawRenderBatchActive();
                    if (!t->tubeSingleSided) rlEnableBackfaceCulling();
                }
            }
            else if (t->layerCount > 0)
            {
                DrawLayeredRibbon(t, drawCount, ribbonTex, camera);
            }
            else
            {
                for (int h = 0; h < drawCount; h++)
                {
                    float taper = scratchTaper[h];
                    scratchInner[h] = scratchOuter[h];

                    // Outer Strip adjustments
                    scratchOuter[h].halfWidth = t->thickness * 1.5f * taper;
                    scratchOuter[h].tint.a = (unsigned char)((float)scratchOuter[h].tint.a * (180.0f / 255.0f));
                    if (!TrailUsesDeformShader(t))
                        scratchOuter[h].v -= t->uvScrollOffset;

                    // Inner Strip adjustments
                    scratchInner[h].v = scratchOuter[h].v;
                    scratchInner[h].halfWidth = t->thickness * 0.4f * taper;
                    scratchInner[h].tint = (Color){255, 255, 255, (unsigned char)Clamp(255.0f * lifeRatio * taper, 0.0f, 255.0f)};
                }
                DrawTrailRibbon(t, scratchOuter, drawCount, ribbonTex, camera);
                if (!t->disableInnerCore)
                {
                    DrawTrailRibbon(t, scratchInner, drawCount, ribbonTex, camera);
                }
            }
        }
    }
}

typedef struct
{
    BlendMode bm;
    Shader sh;
    Texture2D tex;
    Texture2D flowMap;
    Texture2D noiseMask;
    float flowSpeed;
    float flowStrength;
    float flowTiling;
    float dissolve;
    float maskTiling;
    VFXContrastProfileId contrastProfile;
    bool useFlowMap;
    bool tubeSingleSided;
    bool disableInnerCore;
    int first, last, nextGroup;
    TrailVolumeOptics volumeOptics;
} RenderGroup;

static TrailVolumeOptics TrailGetVolumeOptics(const TrailEntity *t)
{
    if (t->volumeOptics)
        return *t->volumeOptics;
    return (TrailVolumeOptics){
        .density = 1.0f,
        .emission = 1.0f,
        .blackbody = 0.0f,
        .erodeStrength = -1.0f,
        .erodeBand = 0.0f,
        .depthPow = 0.0f,
        .rimScatter = 0.45f,
        .shimmerAmp = 0.0f,
        .flowRatio2 = 1.63f,
        .softFadeDist = 0.0f,
        .litStrength = 0.40f,
        .scrollSpeed = t->uvScrollSpeed,
        .twistSpeed = 0.0f,
        .fresnelSpec = 0.0f,
        .rimHalo = 0.0f,
        .tailTint = {0},
    };
}

static bool TrailVolumeOpticsEqual(const TrailVolumeOptics *a, const TrailVolumeOptics *b)
{
    return a->density == b->density &&
           a->emission == b->emission &&
           a->blackbody == b->blackbody &&
           a->erodeStrength == b->erodeStrength &&
           a->erodeBand == b->erodeBand &&
           a->depthPow == b->depthPow &&
           a->rimScatter == b->rimScatter &&
           a->shimmerAmp == b->shimmerAmp &&
           a->flowRatio2 == b->flowRatio2 &&
           a->softFadeDist == b->softFadeDist &&
           a->litStrength == b->litStrength &&
           a->scrollSpeed == b->scrollSpeed &&
           a->twistSpeed == b->twistSpeed &&
           a->fresnelSpec == b->fresnelSpec &&
           a->rimHalo == b->rimHalo;
}

static bool TrailMatchesRenderGroup(const TrailEntity *t, const RenderGroup *g,
                                    BlendMode bm, Shader sh, Texture2D tex)
{
    if (g->bm != bm || g->sh.id != sh.id || g->tex.id != tex.id ||
        g->disableInnerCore != t->disableInnerCore ||
        g->useFlowMap != t->useFlowMap ||
        g->noiseMask.id != t->noiseMask.id ||
        g->dissolve != t->dissolve || g->maskTiling != t->maskTiling)
        return false;
    if (g->contrastProfile != t->material.contrastProfile ||
        g->tubeSingleSided != t->tubeSingleSided)
        return false;
    if (s_volumeShader.id != 0 && sh.id == s_volumeShader.id) {
        TrailVolumeOptics optics = TrailGetVolumeOptics(t);
        if (!TrailVolumeOpticsEqual(&g->volumeOptics, &optics)) return false;
    }
    if (!t->useFlowMap)
        return true;
    return g->flowMap.id == t->flowMap.id &&
           g->flowSpeed == t->flowSpeed &&
           g->flowStrength == t->flowStrength &&
           g->flowTiling == t->flowTiling;
}

static void DrawTrailEntitiesLayer(Camera3D camera, int layerFilter)
{
    if (activeCount == 0)
        return;

    s_drawLayerFilter = layerFilter;
    if (layerFilter == 0)
        EnsureTrailBodyShader();
    EnsureTrailDeformShader();

    float time = fmodf(TimeFX_Elapsed(), 4096.0f);
    Matrix matView = GetCameraMatrix(camera);
    TrailCameraBasis camBasis = {
        {matView.m0, matView.m4, matView.m8},
        {matView.m1, matView.m5, matView.m9},
    };

    rlDrawRenderBatchActive();
    rlDisableDepthMask();

    // Static scratch like the geometry buffers. A visible id belongs to exactly
    // one group per pass. Collisions use full material equality, never just a hash.
    enum { BUCKET_COUNT = 1024 };
    static RenderGroup groups[MAX_TRAIL_RENDER_GROUPS];
    static int nextId[MAX_TRAIL_PARTICLES];
    int buckets[BUCKET_COUNT] = {0}; // zero sentinel; groups use index + 1
    int groupCount = 0;
    Vector3 forward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));

    // Gom cụm RenderGroup dựa trên BlendMode, Shader và Texture ID
    for (int a = 0; a < activeCount; a++)
    {
        TrailEntity *t = &trailPool[s_activeIds[a]];
        if (TrailRibbonSystem_IsModern(s_activeIds[a]))
            continue;

        BlendMode sourceBm = t->useCustomBlendMode ? t->blendMode
                                                   : ((t->blendMode > 0) ? t->blendMode : BLEND_ADDITIVE);
        bool hasAlphaBody = (sourceBm == BLEND_ALPHA) || (t->material.bodyOpacity > 0.0f);
        if (layerFilter == 0 && !hasAlphaBody)
            continue;
        if (layerFilter == 1 && sourceBm == BLEND_ALPHA)
            continue;

        if (!IsTrailVisible(t, camera, forward)) continue;

        Shader sh;
        if (TrailUsesVolumeShader(t))
            sh = s_volumeShader;
        else if (TrailUsesDeformShader(t))
            sh = s_deformShader;
        else
            sh = (layerFilter == 0 && TrailUsesAdditiveBlend(t) && s_bodyShader.id != 0)
                     ? s_bodyShader
                     : ResolveShader(t);

        BlendMode bm = (layerFilter == 0) ? BLEND_ALPHA : sourceBm;
        Texture2D tex = t->sprite.id > 0 ? t->sprite : s_globalTrailTex;

        unsigned hash = sh.id * 0x9e3779b1u ^ tex.id * 0x85ebca6bu ^
                        t->noiseMask.id * 0xc2b2ae35u ^ (unsigned)bm * 17u ^
                        (unsigned)t->material.contrastProfile * 31u ^
                        (t->useFlowMap ? t->flowMap.id * 0x27d4eb2du : 0u);
        int bucket = (int)((hash ^ (hash >> 16)) & (BUCKET_COUNT - 1u));
        int g = buckets[bucket] - 1;
        while (g >= 0 && !TrailMatchesRenderGroup(t, &groups[g], bm, sh, tex))
            g = groups[g].nextGroup;

        int id = s_activeIds[a];
        nextId[id] = -1;
        if (g >= 0) {
            nextId[groups[g].last] = id;
            groups[g].last = id;
        } else {
            groups[groupCount].first = groups[groupCount].last = id;
            groups[groupCount].nextGroup = buckets[bucket] - 1;
            buckets[bucket] = groupCount + 1;
            groups[groupCount].disableInnerCore = t->disableInnerCore;
            groups[groupCount].bm = bm;
            groups[groupCount].sh = sh;
            groups[groupCount].tex = tex;
            groups[groupCount].flowMap = t->flowMap;
            groups[groupCount].noiseMask = t->noiseMask;
            groups[groupCount].flowSpeed = t->flowSpeed;
            groups[groupCount].flowStrength = t->flowStrength;
            groups[groupCount].flowTiling = t->flowTiling;
            groups[groupCount].dissolve = t->dissolve;
            groups[groupCount].maskTiling = t->maskTiling;
            groups[groupCount].contrastProfile = t->material.contrastProfile;
            groups[groupCount].useFlowMap = t->useFlowMap;
            groups[groupCount].tubeSingleSided = t->tubeSingleSided;
            groups[groupCount].volumeOptics = TrailGetVolumeOptics(t);
            groupCount++;
        }
    }

    for (int g = 0; g < groupCount; g++)
    {
        BeginBlendMode(groups[g].bm);

        Shader fullShader = groups[g].sh;
        BeginShaderMode(fullShader);

        int coreLoc = GetCachedCoreStrLoc(fullShader);
        if (coreLoc >= 0) {
            float strength = groups[g].disableInnerCore ? 0.0f : 1.0f;
            SetShaderValue(fullShader, coreLoc, &strength, SHADER_UNIFORM_FLOAT);
        }
        int timeLoc = GetCachedTimeLoc(fullShader);
        if (timeLoc >= 0)
            SetShaderValue(fullShader, timeLoc, &time, SHADER_UNIFORM_FLOAT);
        if (s_bodyShader.id != 0 && fullShader.id == s_bodyShader.id &&
            s_bodyContrastParamsLoc >= 0)
        {
            float contrastParams[4];
            VFXContrast_GetShaderParams(groups[g].contrastProfile,
                                        contrastParams);
            SetShaderValue(fullShader, s_bodyContrastParamsLoc, contrastParams,
                           SHADER_UNIFORM_VEC4);
        }

        bool volSoftBound = false;
        s_volumeGroupCullDisabled = false;
        if (s_volumeShader.id != 0 && fullShader.id == s_volumeShader.id)
        {
            const TrailVolumeOptics *vo = &groups[g].volumeOptics;
            SurfaceFlow groupFlow = s_volFlow;
            float ratio2 = (vo->flowRatio2 > 0.1f) ? vo->flowRatio2 : 1.63f;
            float scrollRate = fabsf(vo->scrollSpeed);
            float flowScale = (scrollRate > 1e-4f) ? Clamp(scrollRate / 0.65f, 0.25f, 3.0f) : 0.0f;
            groupFlow.layers[0].pan.x = vo->twistSpeed * 0.25f;
            groupFlow.layers[0].pan.y = 0.085f * flowScale;
            groupFlow.layers[1].tiling.y = ratio2;
            groupFlow.layers[1].pan.x = vo->twistSpeed * 0.16f;
            groupFlow.layers[1].pan.y = -0.043f * flowScale;
            SurfaceFlow_Apply(&groupFlow, fullShader, &s_volFlowLocs, time);

            float effDepthPow = (vo->depthPow > 0.1f) ? vo->depthPow : s_volDepthPow;
            float effErode = (vo->erodeStrength >= 0.0f) ? vo->erodeStrength : s_volErode;
            float effErodeBand = (vo->erodeBand > 0.01f) ? vo->erodeBand : s_volErodeBand;
            float mask[4] = {s_volDepthMode, effDepthPow, 0.34f,
                             s_volDensity * vo->density};
            if (s_volLocs.mask >= 0)
                SetShaderValue(fullShader, s_volLocs.mask, mask, SHADER_UNIFORM_VEC4);
            if (s_volLocs.viewPos >= 0)
            {
                Vector3 vp = camera.position;
                SetShaderValue(fullShader, s_volLocs.viewPos, &vp, SHADER_UNIFORM_VEC3);
            }
            if (s_volLocs.normalSrc >= 0)
                SetShaderValue(fullShader, s_volLocs.normalSrc, &s_volNormalSrc, SHADER_UNIFORM_FLOAT);
            if (s_volLocs.cull >= 0)
                SetShaderValue(fullShader, s_volLocs.cull, &s_volCull, SHADER_UNIFORM_FLOAT);
            if (s_volLocs.rim >= 0)
                SetShaderValue(fullShader, s_volLocs.rim, &s_volRim, SHADER_UNIFORM_FLOAT);
            if (s_volLocs.erode >= 0)
                SetShaderValue(fullShader, s_volLocs.erode, &effErode, SHADER_UNIFORM_FLOAT);
            if (s_volLocs.erodeBand >= 0)
                SetShaderValue(fullShader, s_volLocs.erodeBand, &effErodeBand, SHADER_UNIFORM_FLOAT);
            if (s_volLocs.debug >= 0)
                SetShaderValue(fullShader, s_volLocs.debug, &s_volDebug, SHADER_UNIFORM_FLOAT);
            if (s_volLocs.bloom >= 0)
                SetShaderValue(fullShader, s_volLocs.bloom, &s_volBloom, SHADER_UNIFORM_FLOAT);
            if (s_volLocs.emission >= 0)
                SetShaderValue(fullShader, s_volLocs.emission, &vo->emission, SHADER_UNIFORM_FLOAT);
            if (s_volLocs.output >= 0)
            {
                float output = groups[g].bm == BLEND_ADDITIVE ? 2.0f :
                               (groups[g].bm == BLEND_ALPHA_PREMULTIPLY ? 1.0f : 0.0f);
                SetShaderValue(fullShader, s_volLocs.output, &output, SHADER_UNIFORM_FLOAT);
            }

            float opticsVec[4] = {
                vo->blackbody,
                (GfxQuality_Get() == GFX_UNLIT) ? 0.0f : vo->litStrength,
                vo->rimScatter,
                vo->shimmerAmp
            };
            if (s_volLocs.optics >= 0)
                SetShaderValue(fullShader, s_volLocs.optics, opticsVec, SHADER_UNIFORM_VEC4);

            Texture2D depthTex = SceneTargets_GetDepthTexture();
            float softFade = (depthTex.id != 0 && vo->softFadeDist > 0.001f) ? vo->softFadeDist : 0.0f;
            if (softFade > 0.0f)
            {
                SceneTargets_BindDepthForSoftParticles(fullShader, VOL_SOFT_DEPTH_SLOT);
                volSoftBound = true;
            }
            float erodePhase = fmodf(time * 0.12f * flowScale, 1.0f);
            if (erodePhase < 0.0f) erodePhase += 1.0f;
            float envParams[4] = {softFade, erodePhase, vo->fresnelSpec, vo->rimHalo};
            if (s_volLocs.envParams >= 0)
                SetShaderValue(fullShader, s_volLocs.envParams, envParams, SHADER_UNIFORM_VEC4);

            EnvFrameLighting env = Environment_GetFrameLighting();
            Vector3 sunW = Vector3Normalize(Vector3Negate(env.sunDirection));
            Vector3 sunV = {
                matView.m0 * sunW.x + matView.m4 * sunW.y + matView.m8  * sunW.z,
                matView.m1 * sunW.x + matView.m5 * sunW.y + matView.m9  * sunW.z,
                matView.m2 * sunW.x + matView.m6 * sunW.y + matView.m10 * sunW.z
            };
            Vector3 upV = {matView.m4, matView.m5, matView.m6};
            float sunI = fmaxf(env.sunIntensity, 0.35f);
            float sunCol[3] = {
                (env.sunColor.r / 255.0f) * sunI * 1.15f,
                (env.sunColor.g / 255.0f) * sunI * 1.15f,
                (env.sunColor.b / 255.0f) * sunI * 1.15f
            };
            float skyCol[3] = {
                (env.skyAmbient.r / 255.0f) * 1.05f,
                (env.skyAmbient.g / 255.0f) * 1.05f,
                (env.skyAmbient.b / 255.0f) * 1.05f
            };
            float grdCol[3] = {
                (env.groundBounce.r / 255.0f) * 0.90f,
                (env.groundBounce.g / 255.0f) * 0.90f,
                (env.groundBounce.b / 255.0f) * 0.90f
            };
            if (s_volLocs.sunDirView >= 0)
                SetShaderValue(fullShader, s_volLocs.sunDirView, &sunV, SHADER_UNIFORM_VEC3);
            if (s_volLocs.worldUpView >= 0)
                SetShaderValue(fullShader, s_volLocs.worldUpView, &upV, SHADER_UNIFORM_VEC3);
            if (s_volLocs.sunColor >= 0)
                SetShaderValue(fullShader, s_volLocs.sunColor, sunCol, SHADER_UNIFORM_VEC3);
            if (s_volLocs.skyAmbient >= 0)
                SetShaderValue(fullShader, s_volLocs.skyAmbient, skyCol, SHADER_UNIFORM_VEC3);
            if (s_volLocs.groundAmbient >= 0)
                SetShaderValue(fullShader, s_volLocs.groundAmbient, grdCol, SHADER_UNIFORM_VEC3);

            // Disable backface culling once per double-sided volume group instead of flushing per trail.
            if (!groups[g].tubeSingleSided)
            {
                rlDrawRenderBatchActive();
                rlDisableBackfaceCulling();
                s_volumeGroupCullDisabled = true;
            }

            static bool announced = false;
            if (!announced)
            {
                announced = true;
                TraceLog(LOG_INFO,
                         "TRAIL: volume group DRAWING — shader %u, mask loc %d, "
                         "optics loc %d, softFade %.2f m, density %.2f",
                         (unsigned)fullShader.id, s_volLocs.mask,
                         s_volLocs.optics, softFade, mask[3]);
            }
        }

        int flowTimeLoc = GetCachedFlowTimeLoc(fullShader);
        int flowSpeedLoc = GetCachedFlowSpeedLoc(fullShader);
        int flowStrengthLoc = GetCachedFlowStrengthLoc(fullShader);
        int flowTilingLoc = GetCachedFlowTilingLoc(fullShader);
        int flowTexLoc = GetCachedFlowTexLoc(fullShader);
        int dissolveLoc = GetCachedDissolveLoc(fullShader);
        int maskTilingLoc = GetCachedMaskTilingLoc(fullShader);
        int maskTexLoc = GetCachedMaskTexLoc(fullShader);
        if (groups[g].useFlowMap && groups[g].flowMap.id > 0)
        {
            if (flowTimeLoc >= 0)
                SetShaderValue(fullShader, flowTimeLoc, &time, SHADER_UNIFORM_FLOAT);
            if (flowSpeedLoc >= 0)
                SetShaderValue(fullShader, flowSpeedLoc, &groups[g].flowSpeed, SHADER_UNIFORM_FLOAT);
            if (flowStrengthLoc >= 0)
                SetShaderValue(fullShader, flowStrengthLoc, &groups[g].flowStrength, SHADER_UNIFORM_FLOAT);
            if (flowTilingLoc >= 0)
                SetShaderValue(fullShader, flowTilingLoc, &groups[g].flowTiling, SHADER_UNIFORM_FLOAT);
            if (flowTexLoc >= 0 && groups[g].flowMap.id > 0)
                SetShaderValueTexture(fullShader, flowTexLoc, groups[g].flowMap);
        }
        else
        {
            float noFlow = 0.0f, unitTiling = 1.0f;
            if (flowStrengthLoc >= 0)
                SetShaderValue(fullShader, flowStrengthLoc, &noFlow, SHADER_UNIFORM_FLOAT);
            if (flowTilingLoc >= 0)
                SetShaderValue(fullShader, flowTilingLoc, &unitTiling, SHADER_UNIFORM_FLOAT);
        }
        if (dissolveLoc >= 0)
            SetShaderValue(fullShader, dissolveLoc, &groups[g].dissolve, SHADER_UNIFORM_FLOAT);
        if (maskTilingLoc >= 0)
            SetShaderValue(fullShader, maskTilingLoc, &groups[g].maskTiling, SHADER_UNIFORM_FLOAT);
        if (maskTexLoc >= 0)
        {
            Texture2D maskTex = (groups[g].noiseMask.id != 0)
                                    ? groups[g].noiseMask
                                    : s_tubeFlatTex;
            if (maskTex.id != 0)
                SetShaderValueTexture(fullShader, maskTexLoc, maskTex);
        }

        for (int id = groups[g].first; id >= 0; id = nextId[id])
            DrawTrailGeometry(&trailPool[id], camera, &camBasis, time);

        // Flush while soft depth, cull state and sampler bindings are valid.
        if (volSoftBound && !s_volumeGroupCullDisabled) rlDrawRenderBatchActive();
        if (s_volumeGroupCullDisabled)
        {
            rlDrawRenderBatchActive();
            rlEnableBackfaceCulling();
            s_volumeGroupCullDisabled = false;
        }
        if (volSoftBound)
            SceneTargets_UnbindSoftParticleDepth(VOL_SOFT_DEPTH_SLOT);
        EndShaderMode();
        EndBlendMode();
    }

    rlSetTexture(0);
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    s_drawLayerFilter = -1;
    TrailRibbonSystem_Draw(camera, layerFilter);
}

void DrawTrailEntities(Camera3D camera) { DrawTrailEntitiesLayer(camera, -1); }
void DrawTrailEntitiesBody(Camera3D camera) { DrawTrailEntitiesLayer(camera, 0); }
void DrawTrailEntitiesEmission(Camera3D camera) { DrawTrailEntitiesLayer(camera, 1); }

void UnloadTrailSystem(void)
{
    if (s_unloading) return;
    s_unloading = true;
    while (activeCount > 0) KillTrailInternal(s_activeIds[activeCount - 1]);
    TrailRibbonSystem_Unload();
    freeListHead = -1;
    shaderCacheCount = 0;
    s_bodyShader = s_deformShader = s_volumeShader = (Shader){0};
    s_bodyShaderTried = s_deformShaderTried = s_volumeShaderTried = false;
    s_bodyContrastParamsLoc = -1;
    s_unloading = false;

    if (s_tubeNoiseImg.data != NULL)
    {
        UnloadImage(s_tubeNoiseImg);
        s_tubeNoiseImg = (Image){0};
    }
    if (s_tubeFlatTex.id != 0)
    {
        UnloadTexture(s_tubeFlatTex);
        s_tubeFlatTex = (Texture2D){0};
    }
}

void TrailSystem_GetStats(int *active, int *max)
{
    if (active) *active = GetActiveTrailCount();
    if (max) *max = MAX_TRAIL_PARTICLES;
}

void Trail_SetFlowMap(int id, Texture2D flowMap, float speed, float strength, float tiling)
{
    TrailEntity *e = GetTrail(id);
    if (!e || !e->active)
        return;

    e->flowMap = flowMap;
    e->flowSpeed = speed;
    e->flowStrength = strength;
    e->flowTiling = (tiling > 0.0f) ? tiling : 1.0f;
    e->useFlowMap = (flowMap.id > 0);
}