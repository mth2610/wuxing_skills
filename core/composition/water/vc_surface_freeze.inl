// ============================================================================
// vc_surface_freeze.inl — Realistic Surface Freezing VFX (Đóng Băng Bề Mặt)
// ============================================================================
// Physically grounded, non-garish surface freezing system supporting two modes:
//   - Mode 0: RADIAL (Đóng băng dạng tròn) — 360-deg organic circular freezing
//     with fractal crystalline perimeter lace, interlocking crystal plates,
//     tapered radial + chordal internal glass fractures, and frosted rime.
//   - Mode 1: PATH_AB (Đóng băng lan từ điểm A tới điểm B) — directional
//     creeping freeze along A -> B (or explicit curved waypoints), with an
//     oriented 512x512 baked propagation/fracture field, organic advancing
//     frost spearhead, lacy frozen flanks, and 3D parallax internal cleavage.
//
// Conforms seamlessly to terrain & water height via MapManager, refracts the
// real underlying ground via SceneTargets_GetSceneSnapshotTexture() in the
// world refraction pass, and uses zero heap allocations at runtime.
// Included once by core/composition/water/water.inl.
// ============================================================================

#ifndef VC_SURFACE_FREEZE_INL
#define VC_SURFACE_FREEZE_INL

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "core/composition/visual_composer.h"
#include "core/composition/common/vc_params.h"
#include "core/vfx_render.h"
#include "core/scene_targets.h"
#include "core/resource_manager.h"
#include "maps/map_manager.h"
#include "environment/environment_system.h"
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

#define VC_SF_MAX_INSTANCES   16
#define VC_SF_FIELD_SLOTS     8
#define VC_SF_FIELD_RES       512
#define VC_SF_NOISE_RES       512
#define VC_SF_MAX_SPINE_PTS   20
#define VC_SF_MAX_BAKE_SEGS   640
#define VC_SF_MAX_GRID_VERTS  900   // >= 29*29 (841) radial and 37*17 (629) path

// Micro-subdivided brittle glass fracture segment in oriented local XZ (meters)
typedef struct {
    float u0, v0, u1, v1;
    float halfW0;         // Tapered fracture half-width at start (meters)
    float halfW1;         // Tapered fracture half-width at end (meters)
    float strength0;      // Fracture intensity at start [0..1] (tapers smoothly to 0 at tip)
    float strength1;      // Fracture intensity at end [0..1]
} SurfaceFreezeCrackSeg;

typedef struct {
    bool                    active;
    int                     id;
    VFX_SurfaceFreezeConfig config;
    float                   timer;
    float                   waterMask;

    // Oriented local coordinate frame on the XZ ground plane
    float                   centerX;
    float                   centerZ;
    Vector3                 axisU;        // Unit horizontal U (radial +X or path A->B)
    Vector3                 axisV;        // Unit horizontal V (radial +Z or path right)
    float                   halfU;        // Oriented box half-extent along U (meters)
    float                   halfV;        // Oriented box half-extent along V (meters)
    float                   crackPad;     // Reference scale for fracture width
    float                   fieldScale;   // Scale factor for crack widths
    Vector2                 seedOffset;   // World-space microstructure offset

    // Polyline spine in local (u, v) coordinates (for PATH_AB mode)
    Vector2                 spineUV[VC_SF_MAX_SPINE_PTS];
    float                   spineArc[VC_SF_MAX_SPINE_PTS];
    int                     spineCount;
    float                   spineTotalLen;

    // Terrain/water-conforming height bounds baked once at spawn
    int                     gridNU;
    int                     gridNV;
    float                   minY;
    float                   maxY;
    float                   centerY;
    float                   gridY[VC_SF_MAX_GRID_VERTS];
    Vector3                 gridNorm[VC_SF_MAX_GRID_VERTS];
    unsigned char           gridAlpha[VC_SF_MAX_GRID_VERTS];

    // GPU field slot binding
    int                     fieldSlot;
    bool                    fieldDirty;
} VC_SurfaceFreezeInstance;

typedef struct {
    int                   ownerId;
    Texture2D             tex;
    bool                  texReady;
    SurfaceFreezeCrackSeg segs[VC_SF_MAX_BAKE_SEGS];
    int                   segCount;
} SurfaceFreezeFieldSlot;

typedef struct {
    bool   tried;
    Shader shader;
    int    locFieldTex;
    int    locIceNoise;
    int    locSceneTex;
    int    locDepthTex;
    int    locBoxParams;
    int    locTiming;
    int    locOpticParams;
    int    locMatParams;
    int    locEnvParams;
    int    locSeedParams;
    int    locVolY;
    int    locBoxOrigin;
    int    locAxisU;
    int    locAxisV;
    int    locCamPos;
    int    locCamR;
    int    locCamU;
    int    locCamF;
    int    locSunDir;
    int    locSunColor;
    int    locDeepIceColor;
    int    locGlazeTintColor;
    int    locRimeFrostColor;
} SurfaceFreezeShader;

static VC_SurfaceFreezeInstance s_sfrzInstances[VC_SF_MAX_INSTANCES];
static SurfaceFreezeFieldSlot   s_sfrzFields[VC_SF_FIELD_SLOTS];
static Texture2D                s_sfrzIceTex = { 0 };
static bool                     s_sfrzIceTexReady = false;
static SurfaceFreezeShader      s_sfrzSh = { 0 };

// Static scratch buffers reused on spawn upload (zero heap allocation)
static unsigned char            s_sfrzNoiseRgba[VC_SF_NOISE_RES * VC_SF_NOISE_RES * 4];
static unsigned char            s_sfrzBakeRgba[VC_SF_FIELD_RES * VC_SF_FIELD_RES * 4];
static float                    s_sfrzBakeCrack[VC_SF_FIELD_RES * VC_SF_FIELD_RES];

static VFX_SurfaceFreezeConfig  s_liveSurfaceFreezeConfig;
static bool                     s_sfrzInit = false;
static int                      s_sfrzNextId = 1;
static int                      s_sfrzActiveCount = 0;

// ── Deterministic Hash & Procedural Noise Helpers ───────────────────────────

static inline unsigned int SurfaceFreeze_Hash(unsigned int x)
{
    x = ((x >> 16) ^ x) * 0x45d9f3bu;
    x = ((x >> 16) ^ x) * 0x45d9f3bu;
    x = (x >> 16) ^ x;
    return x;
}

static inline float SurfaceFreeze_Rand01(unsigned int *state)
{
    unsigned int x = (*state) * 1664525u + 1013904223u;
    *state = x;
    return (float)(SurfaceFreeze_Hash(x) & 0xFFFFu) / 65535.0f;
}

static inline float SurfaceFreeze_RandRange(unsigned int *state, float lo, float hi)
{
    return lo + (hi - lo) * SurfaceFreeze_Rand01(state);
}

static inline float SurfaceFreeze_TileHash(int ix, int iy, int period, int salt)
{
    int wx = ((ix % period) + period) % period;
    int wy = ((iy % period) + period) % period;
    unsigned int h = SurfaceFreeze_Hash((unsigned int)wx * 73856093u ^
                                        (unsigned int)wy * 19349663u ^
                                        (unsigned int)salt * 83492791u);
    return (float)(h & 0xFFFFu) / 65535.0f;
}

static inline float SurfaceFreeze_TileNoise(float u, float v, int period, int salt)
{
    float px = u * (float)period;
    float py = v * (float)period;
    int ix = (int)floorf(px);
    int iy = (int)floorf(py);
    float fx = px - (float)ix;
    float fy = py - (float)iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    float n00 = SurfaceFreeze_TileHash(ix,     iy,     period, salt);
    float n10 = SurfaceFreeze_TileHash(ix + 1, iy,     period, salt);
    float n01 = SurfaceFreeze_TileHash(ix,     iy + 1, period, salt);
    float n11 = SurfaceFreeze_TileHash(ix + 1, iy + 1, period, salt);
    float nx0 = n00 + (n10 - n00) * fx;
    float nx1 = n01 + (n11 - n01) * fx;
    return nx0 + (nx1 - nx0) * fy;
}

static float SurfaceFreeze_TileFbm(float u, float v, int salt, int octaves)
{
    float sum = 0.0f;
    float amp = 0.50f;
    float norm = 0.0f;
    int period = 5;
    for (int i = 0; i < octaves; i++) {
        sum += amp * SurfaceFreeze_TileNoise(u, v, period, salt + i * 37);
        norm += amp;
        amp *= 0.52f;
        period *= 2;
    }
    return Clamp(sum / fmaxf(norm, 1e-4f), 0.0f, 1.0f);
}

// Fast 2D smooth value noise for organic perimeter & frost-pocket domain warp during spawn bake
static inline float SurfaceFreeze_Noise2D(float x, float y, unsigned int seed)
{
    int ix = (int)floorf(x);
    int iy = (int)floorf(y);
    float fx = x - (float)ix;
    float fy = y - (float)iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    unsigned int s0 = seed * 83492791u;
    float n00 = (float)(SurfaceFreeze_Hash((unsigned int)ix * 73856093u ^ (unsigned int)iy * 19349663u ^ s0) & 0xFFFFu) / 65535.0f;
    float n10 = (float)(SurfaceFreeze_Hash((unsigned int)(ix + 1) * 73856093u ^ (unsigned int)iy * 19349663u ^ s0) & 0xFFFFu) / 65535.0f;
    float n01 = (float)(SurfaceFreeze_Hash((unsigned int)ix * 73856093u ^ (unsigned int)(iy + 1) * 19349663u ^ s0) & 0xFFFFu) / 65535.0f;
    float n11 = (float)(SurfaceFreeze_Hash((unsigned int)(ix + 1) * 73856093u ^ (unsigned int)(iy + 1) * 19349663u ^ s0) & 0xFFFFu) / 65535.0f;
    float nx0 = n00 + (n10 - n00) * fx;
    float nx1 = n01 + (n11 - n01) * fx;
    return nx0 + (nx1 - nx0) * fy;
}

static float SurfaceFreeze_Fbm2D(float x, float y, unsigned int seed)
{
    float v = 0.0f;
    float a = 0.54f;
    float n = 0.0f;
    for (int i = 0; i < 4; i++) {
        v += a * SurfaceFreeze_Noise2D(x, y, seed + (unsigned int)(i * 97));
        n += a;
        // Rotate each octave slightly to eliminate axis-aligned grid artifacts
        float nx = x * 1.62f - y * 1.18f + 13.7f;
        float ny = x * 1.18f + y * 1.62f - 7.3f;
        x = nx; y = ny;
        a *= 0.50f;
    }
    return v / n;
}

// Periodic Voronoi returning crisp polygon edge distance (outEdge) AND
// quantized per-crystal-plate facet height/ID (outCellId).
static void SurfaceFreeze_TileVoronoi(float u, float v, int cells, int salt,
                                      float *outEdge, float *outCellId)
{
    float px = u * (float)cells;
    float py = v * (float)cells;
    int ix = (int)floorf(px);
    int iy = (int)floorf(py);
    float fx = px - (float)ix;
    float fy = py - (float)iy;

    float d1 = 8.0f, d2 = 8.0f;
    float bestId = 0.5f;
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            float ox = 0.14f + 0.72f * SurfaceFreeze_TileHash(ix + dx, iy + dy, cells, salt + 13);
            float oy = 0.14f + 0.72f * SurfaceFreeze_TileHash(ix + dx, iy + dy, cells, salt + 79);
            float rx = (float)dx + ox - fx;
            float ry = (float)dy + oy - fy;
            float d  = sqrtf(rx * rx + ry * ry);
            if (d < d1) {
                d2 = d1;
                d1 = d;
                bestId = SurfaceFreeze_TileHash(ix + dx, iy + dy, cells, salt + 193);
            } else if (d < d2) {
                d2 = d;
            }
        }
    }
    if (outEdge)   *outEdge   = Clamp(d2 - d1, 0.0f, 1.0f);
    if (outCellId) *outCellId = Clamp(bestId, 0.0f, 1.0f);
}

static inline Vector3 SurfaceFreeze_ToLinearVec3(Color c)
{
    return (Vector3){
        powf((float)c.r / 255.0f, 2.2f),
        powf((float)c.g / 255.0f, 2.2f),
        powf((float)c.b / 255.0f, 2.2f)
    };
}

static inline float SurfaceFreeze_ValueNoise1D(float x, unsigned int seed)
{
    int i = (int)floorf(x);
    float f = x - (float)i;
    float u = f * f * (3.0f - 2.0f * f);
    float h0 = (float)(SurfaceFreeze_Hash((unsigned int)i * 73856093u ^ seed * 83492791u) & 0xFFFFu) / 65535.0f;
    float h1 = (float)(SurfaceFreeze_Hash((unsigned int)(i + 1) * 73856093u ^ seed * 83492791u) & 0xFFFFu) / 65535.0f;
    return h0 + (h1 - h0) * u;
}

// ── Shared Tileable Ice Microstructure & Shader Init ────────────────────────

static void SurfaceFreeze_EnsureGpuResources(void)
{
    if (!s_sfrzIceTexReady) {
        s_sfrzIceTexReady = true;
        const int res = VC_SF_NOISE_RES;
        for (int y = 0; y < res; y++) {
            float v = (float)y / (float)res;
            for (int x = 0; x < res; x++) {
                float u = (float)x / (float)res;

                // Subtle multi-scale domain warp for crooked natural crystal glass edges
                float wx = (SurfaceFreeze_TileFbm(u + 0.19f, v + 0.43f, 29, 4) - 0.5f) * 0.040f;
                float wy = (SurfaceFreeze_TileFbm(u + 0.61f, v + 0.11f, 53, 4) - 0.5f) * 0.040f;

                float vorEdge = 1.0f, cellId = 0.5f;
                SurfaceFreeze_TileVoronoi(u + wx, v + wy, 9, 17, &vorEdge, &cellId);

                float vorFine = 1.0f, fineId = 0.5f;
                SurfaceFreeze_TileVoronoi(u - wy * 0.7f, v + wx * 0.7f, 20, 97, &vorFine, &fineId);
                float combinedEdge = Clamp(fminf(vorEdge, vorFine * 1.45f + 0.07f), 0.0f, 1.0f);
                float facetVal     = Clamp(cellId * 0.74f + fineId * 0.26f, 0.0f, 1.0f);

                // 6-octave lacy crystalline hoarfrost fractal (wispy fern-like frost breakup)
                float fbmA  = SurfaceFreeze_TileFbm(u + wx * 1.4f, v + wy * 1.4f, 109, 6);
                float fbmB  = SurfaceFreeze_TileFbm(u + 0.37f - wy, v + 0.71f + wx, 151, 5);
                float ridge = 1.0f - fabsf(fbmB - 0.5f) * 2.0f;
                float frostLace = Clamp(fbmA * 0.58f + ridge * ridge * 0.42f, 0.0f, 1.0f);

                // Trapped cellular air-bubble clusters + fine frost sparkle grain
                float pocket   = SurfaceFreeze_TileFbm(u + 0.27f, v + 0.83f, 199, 4);
                float bubFine  = SurfaceFreeze_TileNoise(u, v, 64, 263);
                float sparkHi  = SurfaceFreeze_TileNoise(u + 0.13f, v + 0.59f, 128, 211);
                float bubMask  = Clamp(powf(bubFine, 2.8f) * (0.35f + 0.85f * pocket) + powf(sparkHi, 2.6f) * 0.42f, 0.0f, 1.0f);

                int idx = (y * res + x) * 4;
                s_sfrzNoiseRgba[idx + 0] = (unsigned char)Clamp(combinedEdge * 255.0f + 0.5f, 0.0f, 255.0f);
                s_sfrzNoiseRgba[idx + 1] = (unsigned char)Clamp(facetVal     * 255.0f + 0.5f, 0.0f, 255.0f);
                s_sfrzNoiseRgba[idx + 2] = (unsigned char)Clamp(frostLace    * 255.0f + 0.5f, 0.0f, 255.0f);
                s_sfrzNoiseRgba[idx + 3] = (unsigned char)Clamp(bubMask      * 255.0f + 0.5f, 0.0f, 255.0f);
            }
        }
        Image img = {
            .data = s_sfrzNoiseRgba,
            .width = res,
            .height = res,
            .mipmaps = 1,
            .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
        };
        s_sfrzIceTex = LoadTextureFromImage(img);
        if (s_sfrzIceTex.id != 0) {
            GenTextureMipmaps(&s_sfrzIceTex);
            SetTextureWrap(s_sfrzIceTex, TEXTURE_WRAP_REPEAT);
            SetTextureFilter(s_sfrzIceTex, TEXTURE_FILTER_TRILINEAR);
        }
    }

    if (!s_sfrzSh.tried) {
        s_sfrzSh.tried = true;
        Shader sh = ResourceManager_LoadShader("core/shaders/surface_freeze.vs",
                                               "core/shaders/surface_freeze.fs");
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
            s_sfrzSh.shader            = sh;
            s_sfrzSh.locFieldTex       = GetShaderLocation(sh, "texture0");
            s_sfrzSh.locIceNoise       = GetShaderLocation(sh, "u_iceNoise");
            s_sfrzSh.locSceneTex       = GetShaderLocation(sh, "u_sceneTex");
            s_sfrzSh.locDepthTex       = GetShaderLocation(sh, "u_depthTex");
            s_sfrzSh.locBoxParams      = GetShaderLocation(sh, "u_boxParams");
            s_sfrzSh.locTiming         = GetShaderLocation(sh, "u_timing");
            s_sfrzSh.locOpticParams    = GetShaderLocation(sh, "u_opticParams");
            s_sfrzSh.locMatParams      = GetShaderLocation(sh, "u_matParams");
            s_sfrzSh.locEnvParams      = GetShaderLocation(sh, "u_envParams");
            s_sfrzSh.locSeedParams     = GetShaderLocation(sh, "u_seedParams");
            s_sfrzSh.locVolY           = GetShaderLocation(sh, "u_volY");
            s_sfrzSh.locBoxOrigin      = GetShaderLocation(sh, "u_boxOrigin");
            s_sfrzSh.locAxisU          = GetShaderLocation(sh, "u_axisU");
            s_sfrzSh.locAxisV          = GetShaderLocation(sh, "u_axisV");
            s_sfrzSh.locCamPos         = GetShaderLocation(sh, "u_camPos");
            s_sfrzSh.locCamR           = GetShaderLocation(sh, "u_camR");
            s_sfrzSh.locCamU           = GetShaderLocation(sh, "u_camU");
            s_sfrzSh.locCamF           = GetShaderLocation(sh, "u_camF");
            s_sfrzSh.locSunDir         = GetShaderLocation(sh, "u_sunDir");
            s_sfrzSh.locSunColor       = GetShaderLocation(sh, "u_sunColor");
            s_sfrzSh.locDeepIceColor   = GetShaderLocation(sh, "u_deepIceColor");
            s_sfrzSh.locGlazeTintColor = GetShaderLocation(sh, "u_glazeTintColor");
            s_sfrzSh.locRimeFrostColor = GetShaderLocation(sh, "u_rimeFrostColor");
        }
    }
}

static void SurfaceFreeze_EnsureFieldTex(int slot)
{
    if (slot < 0 || slot >= VC_SF_FIELD_SLOTS) return;
    SurfaceFreezeFieldSlot *fs = &s_sfrzFields[slot];
    if (fs->texReady) return;
    fs->texReady = true;
    const int res = VC_SF_FIELD_RES;
    memset(s_sfrzBakeRgba, 0, sizeof(s_sfrzBakeRgba));
    Image img = {
        .data = s_sfrzBakeRgba,
        .width = res,
        .height = res,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
    };
    fs->tex = LoadTextureFromImage(img);
    if (fs->tex.id != 0) {
        SetTextureWrap(fs->tex, TEXTURE_WRAP_CLAMP);
        SetTextureFilter(fs->tex, TEXTURE_FILTER_BILINEAR);
    }
}

static int SurfaceFreeze_AllocFieldSlot(int ownerId)
{
    for (int i = 0; i < VC_SF_FIELD_SLOTS; i++) {
        if (s_sfrzFields[i].ownerId == 0) {
            s_sfrzFields[i].ownerId = ownerId;
            s_sfrzFields[i].segCount = 0;
            return i;
        }
    }
    for (int i = 0; i < VC_SF_FIELD_SLOTS; i++) {
        bool alive = false;
        for (int j = 0; j < VC_SF_MAX_INSTANCES; j++) {
            if (s_sfrzInstances[j].active && s_sfrzInstances[j].id == s_sfrzFields[i].ownerId) {
                alive = true;
                break;
            }
        }
        if (!alive) {
            s_sfrzFields[i].ownerId = ownerId;
            s_sfrzFields[i].segCount = 0;
            return i;
        }
    }
    int oldestSlot = 0;
    float maxAge = -1.0f;
    for (int j = 0; j < VC_SF_MAX_INSTANCES; j++) {
        if (s_sfrzInstances[j].active && s_sfrzInstances[j].fieldSlot >= 0 &&
            s_sfrzInstances[j].timer > maxAge) {
            maxAge = s_sfrzInstances[j].timer;
            oldestSlot = s_sfrzInstances[j].fieldSlot;
        }
    }
    for (int j = 0; j < VC_SF_MAX_INSTANCES; j++) {
        if (s_sfrzInstances[j].active && s_sfrzInstances[j].fieldSlot == oldestSlot) {
            s_sfrzInstances[j].fieldSlot = -1;
            s_sfrzInstances[j].fieldDirty = false;
        }
    }
    s_sfrzFields[oldestSlot].ownerId = ownerId;
    s_sfrzFields[oldestSlot].segCount = 0;
    return oldestSlot;
}

// ── Brittle Glass Fracture Polyline Builder (Micro-Subdivided & Tapered) ────

static void SurfaceFreeze_PushCrackSeg(SurfaceFreezeFieldSlot *fs,
                                       float u0, float v0, float u1, float v1,
                                       float hw0, float hw1, float str0, float str1)
{
    if (!fs || fs->segCount >= VC_SF_MAX_BAKE_SEGS) return;
    SurfaceFreezeCrackSeg *sg = &fs->segs[fs->segCount++];
    sg->u0 = u0; sg->v0 = v0;
    sg->u1 = u1; sg->v1 = v1;
    sg->halfW0 = fmaxf(hw0, 0.004f);
    sg->halfW1 = fmaxf(hw1, 0.003f);
    sg->strength0 = Clamp(str0, 0.0f, 1.0f);
    sg->strength1 = Clamp(str1, 0.0f, 1.0f);
}

// Grow an organic, finely jagged brittle ice fracture that tapers smoothly to a
// needle-fine hairline at its tip (zero blunt stick ends, zero thick tubes).
static void SurfaceFreeze_GrowGlassCrack(SurfaceFreezeFieldSlot *fs,
                                         unsigned int *rng,
                                         float u, float v, float ang,
                                         float totalLen, int steps,
                                         float baseHalfW, float baseStrength,
                                         int depth, float jag)
{
    if (!fs || steps <= 0 || totalLen <= 0.05f) return;
    float stepLen = totalLen / (float)steps;
    float cu = u, cv = v, ca = ang;
    float drift = SurfaceFreeze_RandRange(rng, -0.06f, 0.06f);

    for (int s = 0; s < steps; s++) {
        float f0 = (float)s / (float)steps;
        float f1 = (float)(s + 1) / (float)steps;

        // Organic brittle glass walk: frequent tiny micro-kinks + occasional sharper deflection
        float kink = SurfaceFreeze_RandRange(rng, -0.22f, 0.22f);
        if (SurfaceFreeze_Rand01(rng) < 0.22f) {
            kink += SurfaceFreeze_RandRange(rng, -0.32f, 0.32f);
        }
        ca += (drift + kink * (0.55f + 0.50f * jag));
        float sl = stepLen * SurfaceFreeze_RandRange(rng, 0.72f, 1.28f);
        float nu = cu + cosf(ca) * sl;
        float nv = cv + sinf(ca) * sl;

        // Smooth taper toward wispy hairline at tip
        float t0 = 1.0f - powf(f0, 1.35f);
        float t1 = 1.0f - powf(f1, 1.35f);
        float hw0 = baseHalfW * (0.24f + 0.76f * t0);
        float hw1 = baseHalfW * (0.24f + 0.76f * t1);
        float st0 = baseStrength * (0.12f + 0.88f * t0);
        float st1 = baseStrength * (0.04f + 0.96f * t1);

        SurfaceFreeze_PushCrackSeg(fs, cu, cv, nu, nv, hw0, hw1, st0, st1);

        // Occasional delicate secondary glass splinters branching at acute/hex angles
        if (depth > 0 && s >= 2 && s < steps - 2 && SurfaceFreeze_Rand01(rng) < 0.16f) {
            float side = (SurfaceFreeze_Rand01(rng) < 0.5f) ? 1.0f : -1.0f;
            float bAng = ca + side * SurfaceFreeze_RandRange(rng, 0.48f, 1.05f);
            float bLen = totalLen * (1.0f - f1) * SurfaceFreeze_RandRange(rng, 0.30f, 0.58f);
            int bSteps = (steps >= 10) ? (steps / 2) : 6;
            SurfaceFreeze_GrowGlassCrack(fs, rng, nu, nv, bAng, bLen, bSteps,
                                         hw1 * 0.78f, st1 * 0.85f, depth - 1, jag);
        }

        cu = nu;
        cv = nv;
    }
}

static void SurfaceFreeze_BuildRadialCracks(VC_SurfaceFreezeInstance *inst,
                                            SurfaceFreezeFieldSlot *fs,
                                            unsigned int *rng)
{
    const VFX_SurfaceFreezeConfig *cfg = &inst->config;
    float R = fmaxf(cfg->radius, 0.45f);
    float jag = Clamp(cfg->dendriteJaggedness, 0.0f, 1.4f);
    float baseHW = Clamp(R * 0.0085f, 0.016f, 0.034f);

    // 1. Natural asymmetric ice-sheet fracture network (staggered Y/T-junctions, NEVER a cartoon spider wheel)
    // First lay 3 major traversing stress fractures slightly offset around the core
    float baseRot = SurfaceFreeze_RandRange(rng, 0.0f, 2.0f * PI);
    for (int m = 0; m < 3; m++) {
        float ang = baseRot + ((float)m / 3.0f) * PI + SurfaceFreeze_RandRange(rng, -0.22f, 0.22f);
        float offR = R * SurfaceFreeze_RandRange(rng, 0.03f, 0.16f);
        float offA = ang + PI * 0.5f;
        float su = cosf(offA) * offR;
        float sv = sinf(offA) * offR;
        // Grow both directions from an offset junction so cracks meet organically
        for (int dir = 0; dir < 2; dir++) {
            float dAng = ang + (dir == 1 ? PI : 0.0f) + SurfaceFreeze_RandRange(rng, -0.18f, 0.18f);
            float len  = R * SurfaceFreeze_RandRange(rng, 0.58f, 0.90f);
            int steps  = 16 + (int)(SurfaceFreeze_Rand01(rng) * 6.0f);
            SurfaceFreeze_GrowGlassCrack(fs, rng, su, sv, dAng, len, steps,
                                         baseHW * SurfaceFreeze_RandRange(rng, 0.90f, 1.25f),
                                         SurfaceFreeze_RandRange(rng, 0.85f, 1.0f),
                                         1, jag);
        }
    }

    // 2. Secondary radial-oblique fractures starting from scattered inner-core points
    int secCount = 6 + (int)(SurfaceFreeze_Rand01(rng) * 3.0f);
    for (int i = 0; i < secCount; i++) {
        float ang = baseRot + ((float)i / (float)secCount) * 2.0f * PI
                  + SurfaceFreeze_RandRange(rng, -0.30f, 0.30f);
        float startR = R * SurfaceFreeze_RandRange(rng, 0.12f, 0.36f);
        float len    = R * SurfaceFreeze_RandRange(rng, 0.36f, 0.64f);
        float shootA = ang + SurfaceFreeze_RandRange(rng, -0.35f, 0.35f);
        SurfaceFreeze_GrowGlassCrack(fs, rng,
                                     cosf(ang) * startR, sinf(ang) * startR,
                                     shootA, len, 12,
                                     baseHW * SurfaceFreeze_RandRange(rng, 0.65f, 0.95f),
                                     SurfaceFreeze_RandRange(rng, 0.70f, 0.92f),
                                     1, jag);
    }

    // 3. Delicate chordal thermal-contraction web arcs forming polygonal frozen plates
    static const float ringFracs[3] = { 0.28f, 0.52f, 0.72f };
    for (int r = 0; r < 3; r++) {
        float rr = R * ringFracs[r];
        int arcs = 4 + r;
        float aOff = SurfaceFreeze_RandRange(rng, 0.0f, 2.0f * PI);
        for (int a = 0; a < arcs; a++) {
            float a0 = aOff + ((float)a / (float)arcs) * 2.0f * PI + SurfaceFreeze_RandRange(rng, 0.06f, 0.30f);
            float span = SurfaceFreeze_RandRange(rng, 0.32f, 0.72f);
            int sub = 9;
            float pu = cosf(a0) * rr * SurfaceFreeze_RandRange(rng, 0.94f, 1.06f);
            float pv = sinf(a0) * rr * SurfaceFreeze_RandRange(rng, 0.94f, 1.06f);
            for (int k = 1; k <= sub; k++) {
                float f0 = (float)(k - 1) / (float)sub;
                float f1 = (float)k / (float)sub;
                float ak = a0 + span * f1;
                float rk = rr * SurfaceFreeze_RandRange(rng, 0.94f, 1.06f);
                float nu = cosf(ak) * rk;
                float nv = sinf(ak) * rk;
                float e0 = sinf(f0 * PI);
                float e1 = sinf(f1 * PI);
                SurfaceFreeze_PushCrackSeg(fs, pu, pv, nu, nv,
                                           baseHW * (0.35f + 0.45f * e0),
                                           baseHW * (0.35f + 0.45f * e1),
                                           0.76f * (0.20f + 0.80f * e0),
                                           0.76f * (0.20f + 0.80f * e1));
                pu = nu; pv = nv;
            }
        }
    }
}

static void SurfaceFreeze_BuildPathCracks(VC_SurfaceFreezeInstance *inst,
                                          SurfaceFreezeFieldSlot *fs,
                                          unsigned int *rng)
{
    const VFX_SurfaceFreezeConfig *cfg = &inst->config;
    float W = fmaxf(cfg->pathWidth, 0.25f);
    float jag = Clamp(cfg->dendriteJaggedness, 0.0f, 1.4f);
    int N = inst->spineCount;
    if (N < 2) return;
    float baseHW = Clamp(W * 0.019f, 0.016f, 0.032f);

    // 1. One primary meandering brittle tension spine + crisscrossing diagonal shatter forks
    // (zero parallel railroad tracks!)
    {
        float cu = inst->spineUV[0].x + SurfaceFreeze_RandRange(rng, 0.08f, 0.24f) * W;
        float cv = inst->spineUV[0].y + SurfaceFreeze_RandRange(rng, -0.14f, 0.14f) * W;
        float ca = atan2f(inst->spineUV[1].y - inst->spineUV[0].y,
                          inst->spineUV[1].x - inst->spineUV[0].x)
                 + SurfaceFreeze_RandRange(rng, -0.22f, 0.22f);

        int steps = (int)Clamp(inst->spineTotalLen / 0.19f, 18.0f, 36.0f);
        float stepLen = (inst->spineTotalLen * 0.90f) / (float)steps;
        float phase = SurfaceFreeze_RandRange(rng, 0.0f, 6.2831853f);

        for (int s = 0; s < steps; s++) {
            float f0 = (float)s / (float)steps;
            float f1 = (float)(s + 1) / (float)steps;

            float tgtArc = Clamp((f1 + 0.08f) * inst->spineTotalLen, 0.0f, inst->spineTotalLen);
            int si = 0;
            for (int i = 0; i < N - 1; i++) {
                if (inst->spineArc[i + 1] >= tgtArc || i == N - 2) { si = i; break; }
            }
            float sLen = fmaxf(inst->spineArc[si + 1] - inst->spineArc[si], 1e-4f);
            float sf   = Clamp((tgtArc - inst->spineArc[si]) / sLen, 0.0f, 1.0f);
            float meander = sinf(f1 * 5.2f + phase) * 0.24f * W * sinf(f1 * PI);
            float tu   = inst->spineUV[si].x + (inst->spineUV[si + 1].x - inst->spineUV[si].x) * sf;
            float tv   = inst->spineUV[si].y + (inst->spineUV[si + 1].y - inst->spineUV[si].y) * sf + meander;

            float wantAng = atan2f(tv - cv, tu - cu);
            float diff = wantAng - ca;
            while (diff >  PI) diff -= 2.0f * PI;
            while (diff < -PI) diff += 2.0f * PI;
            ca += diff * 0.38f + SurfaceFreeze_RandRange(rng, -0.16f, 0.16f) * (0.5f + 0.5f * jag);

            float sl = stepLen * SurfaceFreeze_RandRange(rng, 0.80f, 1.22f);
            float nu = cu + cosf(ca) * sl;
            float nv = cv + sinf(ca) * sl;

            float env0 = sinf(Clamp(f0, 0.02f, 0.98f) * PI);
            float env1 = sinf(Clamp(f1, 0.02f, 0.98f) * PI);
            float st0 = 0.16f + 0.84f * powf(env0, 0.50f);
            float st1 = 0.16f + 0.84f * powf(env1, 0.50f);

            SurfaceFreeze_PushCrackSeg(fs, cu, cv, nu, nv,
                                       baseHW * (0.45f + 0.70f * st0),
                                       baseHW * (0.45f + 0.70f * st1),
                                       st0, st1);

            // Asymmetric angular crystal forks peeling cleanly off the main fracture
            if (s >= 2 && s < steps - 3 && SurfaceFreeze_Rand01(rng) < 0.34f) {
                float side = ((s & 1) == 0 ? 1.0f : -1.0f) * (SurfaceFreeze_Rand01(rng) < 0.75f ? 1.0f : -1.0f);
                float bAng = ca + side * SurfaceFreeze_RandRange(rng, 0.42f, 1.25f);
                float bLen = W * SurfaceFreeze_RandRange(rng, 0.48f, 1.05f) * (0.45f + 0.55f * env1);
                SurfaceFreeze_GrowGlassCrack(fs, rng, nu, nv, bAng, bLen, 9,
                                             baseHW * 0.78f, st1 * 0.90f, 1, jag);
            }

            cu = nu; cv = nv;
        }
    }

    // 2. Transverse & diagonal polygonal cleavage cracks crossing the frozen path
    int crossCount = (int)Clamp(inst->spineTotalLen / fmaxf(W * 0.58f, 0.42f), 6.0f, 14.0f);
    for (int r = 0; r < crossCount; r++) {
        float t = ((float)r + 0.32f + SurfaceFreeze_RandRange(rng, -0.18f, 0.18f)) / (float)crossCount;
        t = Clamp(t, 0.07f, 0.90f);
        float targetArc = t * inst->spineTotalLen;
        int segIdx = 0;
        for (int i = 0; i < N - 1; i++) {
            if (inst->spineArc[i + 1] >= targetArc || i == N - 2) { segIdx = i; break; }
        }
        float segLen = fmaxf(inst->spineArc[segIdx + 1] - inst->spineArc[segIdx], 1e-4f);
        float f = Clamp((targetArc - inst->spineArc[segIdx]) / segLen, 0.0f, 1.0f);
        float baseAng = atan2f(inst->spineUV[segIdx + 1].y - inst->spineUV[segIdx].y,
                               inst->spineUV[segIdx + 1].x - inst->spineUV[segIdx].x);
        float side = ((r & 1) == 0) ? 1.0f : -1.0f;
        float pu = inst->spineUV[segIdx].x + (inst->spineUV[segIdx + 1].x - inst->spineUV[segIdx].x) * f;
        float pv = inst->spineUV[segIdx].y + (inst->spineUV[segIdx + 1].y - inst->spineUV[segIdx].y) * f
                 - side * W * SurfaceFreeze_RandRange(rng, 0.04f, 0.24f);

        float crAng = baseAng + side * SurfaceFreeze_RandRange(rng, 0.52f, 1.38f);
        float crLen = W * SurfaceFreeze_RandRange(rng, 0.55f, 1.05f) * (1.0f - 0.22f * t * t);
        SurfaceFreeze_GrowGlassCrack(fs, rng, pu, pv, crAng, crLen, 10,
                                     baseHW * 0.80f, 0.86f, 1, jag);
    }
}

// ── Bake 512x512 Oriented Propagation & Glass-Cleavage Field Texture ────────

static void SurfaceFreeze_UploadFieldSlot(VC_SurfaceFreezeInstance *inst)
{
    if (!inst->fieldDirty) return;
    int slot = inst->fieldSlot;
    if (slot < 0 || slot >= VC_SF_FIELD_SLOTS) {
        inst->fieldDirty = false;
        return;
    }
    SurfaceFreeze_EnsureFieldTex(slot);
    SurfaceFreezeFieldSlot *fs = &s_sfrzFields[slot];
    if (fs->tex.id == 0) {
        inst->fieldDirty = false;
        return;
    }

    const int res = VC_SF_FIELD_RES;
    const VFX_SurfaceFreezeConfig *cfg = &inst->config;
    const float halfU = fmaxf(inst->halfU, 0.35f);
    const float halfV = fmaxf(inst->halfV, 0.35f);
    const float jag = Clamp(cfg->dendriteJaggedness, 0.0f, 1.4f);
    const unsigned int seedU = (unsigned int)(cfg->seed != 0 ? cfg->seed : inst->id * 977);

    // Precompute smooth organic angular harmonics for circular perimeter irregularity
    float p1 = (float)(SurfaceFreeze_Hash(seedU ^ 0x1111u) & 0xFFFFu) / 65535.0f * 6.2831853f;
    float p2 = (float)(SurfaceFreeze_Hash(seedU ^ 0x2222u) & 0xFFFFu) / 65535.0f * 6.2831853f;
    float p3 = (float)(SurfaceFreeze_Hash(seedU ^ 0x3333u) & 0xFFFFu) / 65535.0f * 6.2831853f;
    float p4 = (float)(SurfaceFreeze_Hash(seedU ^ 0x4444u) & 0xFFFFu) / 65535.0f * 6.2831853f;

    // Pass 1: Analytic organic propagation (R=arrival, G=thickness, B=0 crack, A=cloudy frost veil)
    if (cfg->mode == VFX_SURFACE_FREEZE_MODE_RADIAL) {
        float R = fmaxf(cfg->radius, 0.45f);
        float invR = 1.0f / R;
        for (int iz = 0; iz < res; iz++) {
            float lv = ((((float)iz + 0.5f) / (float)res) - 0.5f) * (halfV * 2.0f);
            int row = iz * res;
            for (int ix = 0; ix < res; ix++) {
                float lu = ((((float)ix + 0.5f) / (float)res) - 0.5f) * (halfU * 2.0f);

                // Domain-warped organic circular ice pool (unmistakably circular with natural jagged rim)
                float wx = (SurfaceFreeze_Fbm2D(lu * 0.95f + 3.1f, lv * 0.95f - 2.4f, seedU ^ 0x101u) - 0.5f) * (0.24f * R * jag);
                float wz = (SurfaceFreeze_Fbm2D(lu * 0.95f - 5.7f, lv * 0.95f + 4.9f, seedU ^ 0x202u) - 0.5f) * (0.24f * R * jag);
                float qu = lu + wx;
                float qv = lv + wz;
                float r = sqrtf(qu * qu + qv * qv);
                float ang = atan2f(qv, qu);

                // Gentle organic radial lobes (~+-9% while preserving clean circular silhouette)
                float lobe = 1.0f + (0.048f * sinf(ang * 3.0f + p1)
                                   + 0.038f * sinf(ang * 5.0f + p2)
                                   + 0.028f * sinf(ang * 8.0f + p3)
                                   + 0.018f * sinf(ang * 13.0f + p4)) * jag;
                float nr = (r * invR) / fmaxf(lobe, 0.65f);

                // Cloudy frozen air-pocket veil (smooth natural patches inside ice, never embossed)
                float veil = SurfaceFreeze_Fbm2D(lu * 1.15f - 1.3f, lv * 1.15f + 2.7f, seedU ^ 0x303u);

                float arr = (nr <= 1.14f) ? Clamp(nr * 0.86f, 0.0f, 0.985f) : 1.0f;
                float thk = 0.0f;
                if (nr < 1.14f) {
                    // Wide feathered outer frost transition (0.48..1.14) -> thick glassy core (0.0..0.55)
                    float tEdge = Clamp((1.14f - nr) / 0.68f, 0.0f, 1.0f);
                    thk = tEdge * tEdge * (3.0f - 2.0f * tEdge);
                    float core = 1.0f - Clamp(nr / 0.62f, 0.0f, 1.0f);
                    thk = Clamp(thk * 0.72f + core * 0.32f, 0.0f, 1.0f);
                }

                int idx = row + ix;
                s_sfrzBakeCrack[idx] = 0.0f;
                int o = idx * 4;
                s_sfrzBakeRgba[o + 0] = (unsigned char)Clamp(arr  * 255.0f + 0.5f, 0.0f, 255.0f);
                s_sfrzBakeRgba[o + 1] = (unsigned char)Clamp(thk  * 255.0f + 0.5f, 0.0f, 255.0f);
                s_sfrzBakeRgba[o + 2] = 0;
                s_sfrzBakeRgba[o + 3] = (unsigned char)Clamp(veil * 255.0f + 0.5f, 0.0f, 255.0f);
            }
        }
    } else {
        // PATH_AB mode: sleek organic creeping corridor from A -> B
        float W = fmaxf(cfg->pathWidth, 0.25f);
        float totalLen = fmaxf(inst->spineTotalLen, 0.25f);
        int segCount = inst->spineCount - 1;

        float sx0[VC_SF_MAX_SPINE_PTS], sv0[VC_SF_MAX_SPINE_PTS];
        float sbx[VC_SF_MAX_SPINE_PTS], sbv[VC_SF_MAX_SPINE_PTS];
        float sinvL2[VC_SF_MAX_SPINE_PTS], sarc0[VC_SF_MAX_SPINE_PTS], slen[VC_SF_MAX_SPINE_PTS];
        for (int s = 0; s < segCount; s++) {
            sx0[s] = inst->spineUV[s].x;
            sv0[s] = inst->spineUV[s].y;
            sbx[s] = inst->spineUV[s + 1].x - sx0[s];
            sbv[s] = inst->spineUV[s + 1].y - sv0[s];
            float l2 = sbx[s] * sbx[s] + sbv[s] * sbv[s];
            sinvL2[s] = (l2 > 1e-7f) ? (1.0f / l2) : 0.0f;
            sarc0[s]  = inst->spineArc[s];
            slen[s]   = inst->spineArc[s + 1] - inst->spineArc[s];
        }

        float widthLut[65];
        for (int k = 0; k <= 64; k++) {
            float s = (float)k / 64.0f;
            float nW = SurfaceFreeze_ValueNoise1D(s * 6.5f, seedU ^ 0x5A3Cu);
            float startCap = 0.88f + 0.16f * Clamp(s / 0.14f, 0.0f, 1.0f);
            float endTaper = 1.0f - 0.42f * powf(Clamp((s - 0.55f) / 0.45f, 0.0f, 1.0f), 1.35f);
            widthLut[k] = W * startCap * endTaper * (0.82f + 0.36f * nW * (0.35f + 0.65f * jag));
        }

        for (int iz = 0; iz < res; iz++) {
            float lv = ((((float)iz + 0.5f) / (float)res) - 0.5f) * (halfV * 2.0f);
            int row = iz * res;
            for (int ix = 0; ix < res; ix++) {
                float lu = ((((float)ix + 0.5f) / (float)res) - 0.5f) * (halfU * 2.0f);

                // Domain-warp query slightly for organic fractal corridor bays (ZERO caterpillar legs)
                float wx = (SurfaceFreeze_Fbm2D(lu * 0.95f + 2.3f, lv * 0.95f - 4.1f, seedU ^ 0x404u) - 0.5f) * (0.58f * W * jag);
                float wz = (SurfaceFreeze_Fbm2D(lu * 0.95f - 3.9f, lv * 0.95f + 1.7f, seedU ^ 0x505u) - 0.5f) * (0.64f * W * jag);
                float qu = lu + wx;
                float qv = lv + wz;

                float bestD2 = 1e9f;
                float bestArc = 0.0f;
                for (int s = 0; s < segCount; s++) {
                    float du = qu - sx0[s];
                    float dv = qv - sv0[s];
                    float h = (du * sbx[s] + dv * sbv[s]) * sinvL2[s];
                    if (h < 0.0f) h = 0.0f;
                    else if (h > 1.0f) h = 1.0f;
                    float rx = du - sbx[s] * h;
                    float ry = dv - sbv[s] * h;
                    float d2 = rx * rx + ry * ry;
                    if (d2 < bestD2) {
                        bestD2 = d2;
                        bestArc = sarc0[s] + slen[s] * h;
                    }
                }

                float sLong = Clamp(bestArc / totalLen, 0.0f, 1.0f);
                int lutIdx = (int)(sLong * 64.0f);
                if (lutIdx > 64) lutIdx = 64;
                float localW = widthLut[lutIdx];
                float dPerp = sqrtf(bestD2);
                float lat = dPerp / fmaxf(localW, 0.08f);

                float veil = SurfaceFreeze_Fbm2D(lu * 1.15f + 4.1f, lv * 1.15f - 1.9f, seedU ^ 0x606u);

                float arr = 1.0f;
                float thk = 0.0f;
                if (lat <= 1.24f) {
                    // Forward-sweeping spearhead wedge from A (0.0) -> B (0.80)
                    float latDelay = powf(Clamp(lat / 1.24f, 0.0f, 1.0f), 1.32f) * 0.22f;
                    arr = Clamp(sLong * 0.76f + latDelay, 0.0f, 0.985f);

                    float tEdge = Clamp((1.24f - lat) / 0.76f, 0.0f, 1.0f);
                    thk = tEdge * tEdge * (3.0f - 2.0f * tEdge);
                    float spineBoost = 1.0f - Clamp(lat / 0.52f, 0.0f, 1.0f);
                    thk = Clamp(thk * 0.72f + spineBoost * 0.30f, 0.0f, 1.0f);
                }

                int idx = row + ix;
                s_sfrzBakeCrack[idx] = 0.0f;
                int o = idx * 4;
                s_sfrzBakeRgba[o + 0] = (unsigned char)Clamp(arr  * 255.0f + 0.5f, 0.0f, 255.0f);
                s_sfrzBakeRgba[o + 1] = (unsigned char)Clamp(thk  * 255.0f + 0.5f, 0.0f, 255.0f);
                s_sfrzBakeRgba[o + 2] = 0;
                s_sfrzBakeRgba[o + 3] = (unsigned char)Clamp(veil * 255.0f + 0.5f, 0.0f, 255.0f);
            }
        }
    }

    // Pass 2: Rasterize tapered micro-subdivided brittle glass fractures into Channel B
    // (0 = intact ice, 255 = razor-sharp cleavage center; tapers cleanly to 0 at every tip).
    const float invSpanU = 1.0f / (halfU * 2.0f);
    const float invSpanV = 1.0f / (halfV * 2.0f);

    for (int s = 0; s < fs->segCount; s++) {
        const SurfaceFreezeCrackSeg *sg = &fs->segs[s];
        float bu = sg->u1 - sg->u0;
        float bv = sg->v1 - sg->v0;
        float bLenSq = bu * bu + bv * bv;
        float invBLenSq = (bLenSq > 1e-7f) ? (1.0f / bLenSq) : 0.0f;
        float pad = fmaxf(sg->halfW0, sg->halfW1) * 2.2f;

        float minU = fminf(sg->u0, sg->u1) - pad;
        float maxU = fmaxf(sg->u0, sg->u1) + pad;
        float minV = fminf(sg->v0, sg->v1) - pad;
        float maxV = fmaxf(sg->v0, sg->v1) + pad;

        int ix0 = (int)floorf(((minU * invSpanU) + 0.5f) * (float)res);
        int ix1 = (int)ceilf (((maxU * invSpanU) + 0.5f) * (float)res);
        int iz0 = (int)floorf(((minV * invSpanV) + 0.5f) * (float)res);
        int iz1 = (int)ceilf (((maxV * invSpanV) + 0.5f) * (float)res);
        if (ix0 < 0) ix0 = 0;
        if (iz0 < 0) iz0 = 0;
        if (ix1 >= res) ix1 = res - 1;
        if (iz1 >= res) iz1 = res - 1;

        for (int iz = iz0; iz <= iz1; iz++) {
            float pv = ((((float)iz + 0.5f) / (float)res) - 0.5f) * (halfV * 2.0f);
            float dv0 = pv - sg->v0;
            int row = iz * res;
            for (int ix = ix0; ix <= ix1; ix++) {
                float pu = ((((float)ix + 0.5f) / (float)res) - 0.5f) * (halfU * 2.0f);
                float du0 = pu - sg->u0;
                float h = (du0 * bu + dv0 * bv) * invBLenSq;
                if (h < 0.0f) h = 0.0f;
                else if (h > 1.0f) h = 1.0f;
                float rx = du0 - bu * h;
                float rz = dv0 - bv * h;
                float d = sqrtf(rx * rx + rz * rz);

                float hw = sg->halfW0 + (sg->halfW1 - sg->halfW0) * h;
                float outerW = hw * 2.1f;
                if (d >= outerW) continue;

                float str = sg->strength0 + (sg->strength1 - sg->strength0) * h;
                float k = 1.0f - (d / outerW);
                // Sharp peak at fracture hairline, delicate frosty falloff beside it
                float val = powf(k, 2.2f) * str;

                int idx = row + ix;
                if (val > s_sfrzBakeCrack[idx]) {
                    s_sfrzBakeCrack[idx] = val;
                    s_sfrzBakeRgba[idx * 4 + 2] = (unsigned char)Clamp(val * 255.0f + 0.5f, 0.0f, 255.0f);
                }
            }
        }
    }

    UpdateTexture(fs->tex, s_sfrzBakeRgba);
    inst->fieldDirty = false;
}

// ── Terrain & Water Conformity Grid Bake ────────────────────────────────────

static float SurfaceFreeze_SampleSurfaceY(float wx, float wz, float fallbackY, bool *outHasWater)
{
    float groundY = MapManager_GetGroundHeightAt(wx, wz);
    if (!isfinite(groundY)) groundY = fallbackY;
    float waterY = 0.0f;
    float waterDepth = 0.0f;
    bool hasWater = MapManager_GetWaterInfoAt(wx, wz, &waterY, &waterDepth);
    if (outHasWater) *outHasWater = (hasWater && waterDepth > 0.02f);
    if (hasWater && waterDepth > 0.02f && waterY > groundY) {
        return waterY + 0.015f;
    }
    return groundY + 0.015f;
}

static void SurfaceFreeze_BakeTerrainGrid(VC_SurfaceFreezeInstance *inst)
{
    int nu = (inst->config.mode == VFX_SURFACE_FREEZE_MODE_RADIAL) ? 26 : 34;
    int nv = (inst->config.mode == VFX_SURFACE_FREEZE_MODE_RADIAL) ? 26 : 16;
    if ((nu + 1) * (nv + 1) > VC_SF_MAX_GRID_VERTS) {
        nu = 24; nv = 24;
    }
    inst->gridNU = nu;
    inst->gridNV = nv;

    int vnU = nu + 1;
    int vnV = nv + 1;
    float stepU = (inst->halfU * 2.0f) / (float)nu;
    float stepV = (inst->halfV * 2.0f) / (float)nv;
    int waterHits = 0;
    float minY = 1e9f, maxY = -1e9f;

    for (int iv = 0; iv < vnV; iv++) {
        float lv = -inst->halfV + (float)iv * stepV;
        for (int iu = 0; iu < vnU; iu++) {
            float lu = -inst->halfU + (float)iu * stepU;
            float wx = inst->centerX + inst->axisU.x * lu + inst->axisV.x * lv;
            float wz = inst->centerZ + inst->axisU.z * lu + inst->axisV.z * lv;
            bool isW = false;
            float sy = SurfaceFreeze_SampleSurfaceY(wx, wz, inst->config.source.y, &isW);
            if (isW) waterHits++;
            if (sy < minY) minY = sy;
            if (sy > maxY) maxY = sy;

            int idx = iv * vnU + iu;
            inst->gridY[idx] = sy;

            float fx = fabsf(lu) / fmaxf(inst->halfU, 0.1f);
            float fz = fabsf(lv) / fmaxf(inst->halfV, 0.1f);
            float edge = fmaxf(fx, fz);
            float a = (edge >= 1.0f) ? 0.0f : (edge <= 0.88f ? 1.0f : (1.0f - (edge - 0.88f) / 0.12f));
            inst->gridAlpha[idx] = (unsigned char)Clamp(a * 255.0f + 0.5f, 0.0f, 255.0f);
        }
    }

    inst->waterMask = (float)waterHits / (float)(vnU * vnV);
    bool centerWater = false;
    inst->centerY = SurfaceFreeze_SampleSurfaceY(inst->centerX, inst->centerZ, inst->config.source.y, &centerWater) - 0.015f;
    inst->minY = (minY < 1e8f) ? (minY - 0.015f) : inst->centerY;
    inst->maxY = (maxY > -1e8f) ? (maxY - 0.015f) : inst->centerY;

    for (int iv = 0; iv < vnV; iv++) {
        int iv0 = (iv > 0) ? (iv - 1) : iv;
        int iv1 = (iv < nv) ? (iv + 1) : iv;
        for (int iu = 0; iu < vnU; iu++) {
            int iu0 = (iu > 0) ? (iu - 1) : iu;
            int iu1 = (iu < nu) ? (iu + 1) : iu;
            float hU0 = inst->gridY[iv * vnU + iu0];
            float hU1 = inst->gridY[iv * vnU + iu1];
            float hV0 = inst->gridY[iv0 * vnU + iu];
            float hV1 = inst->gridY[iv1 * vnU + iu];
            float dU = (float)(iu1 - iu0) * stepU;
            float dV = (float)(iv1 - iv0) * stepV;
            float slopeU = (dU > 1e-4f) ? (hU0 - hU1) / dU : 0.0f;
            float slopeV = (dV > 1e-4f) ? (hV0 - hV1) / dV : 0.0f;
            Vector3 n = {
                inst->axisU.x * slopeU + inst->axisV.x * slopeV,
                1.0f,
                inst->axisU.z * slopeU + inst->axisV.z * slopeV
            };
            inst->gridNorm[iv * vnU + iu] = Vector3Normalize(n);
        }
    }
}

// ── Styles, Presets & Universal Inspector ───────────────────────────────────

static const char *k_sfrzModeNames[VFX_SURFACE_FREEZE_MODE_COUNT] = {
    "RADIAL (CIRCLE)",
    "PATH (A -> B)"
};

static const char *k_sfrzStyleNames[VFX_SURFACE_FREEZE_STYLE_COUNT] = {
    "NATURAL GLAZE",
    "BLACK ICE",
    "HOARFROST RIME",
    "PERMAFROST CRUST"
};

static const char *k_sfrzPresetNames[VFX_SURFACE_FREEZE_PRESET_COUNT] = {
    "RADIAL GLAZE",
    "PATH FROST TRAIL",
    "RADIAL BLACK ICE",
    "PATH HOARFROST",
    "PERMAFROST FIELD"
};

const char *VFX_SurfaceFreezeMode_Name(VFX_SurfaceFreezeMode mode)
{
    if (mode < 0 || mode >= VFX_SURFACE_FREEZE_MODE_COUNT) return k_sfrzModeNames[0];
    return k_sfrzModeNames[mode];
}

const char *VFX_SurfaceFreezeStyle_Name(VFX_SurfaceFreezeStyle style)
{
    if (style < 0 || style >= VFX_SURFACE_FREEZE_STYLE_COUNT) return k_sfrzStyleNames[0];
    return k_sfrzStyleNames[style];
}

const char *VFX_SurfaceFreezePreset_Name(VFX_SurfaceFreezePreset preset)
{
    if (preset < 0 || preset >= VFX_SURFACE_FREEZE_PRESET_COUNT) return k_sfrzPresetNames[0];
    return k_sfrzPresetNames[preset];
}

void VFX_SurfaceFreeze_ApplyStyle(VFX_SurfaceFreezeConfig *cfg, VFX_SurfaceFreezeStyle style)
{
    if (!cfg) return;
    if (style < 0 || style >= VFX_SURFACE_FREEZE_STYLE_COUNT) {
        style = VFX_SURFACE_FREEZE_STYLE_NATURAL_GLAZE;
    }
    cfg->style = style;

    switch (style) {
        case VFX_SURFACE_FREEZE_STYLE_NATURAL_GLAZE:
            // Realistic translucent winter ice: pale mineral glacier slate, crisp silver cleavage, bright frost lace
            cfg->deepIceColor       = (Color){  82, 114, 136, 255 };
            cfg->glazeTintColor     = (Color){ 178, 200, 214, 255 };
            cfg->rimeFrostColor     = (Color){ 238, 244, 249, 255 };
            cfg->iceThickness       = 0.082f;
            cfg->frostDensity       = 0.62f;
            cfg->crackDensity       = 1.15f;
            cfg->refractionStrength = 0.72f;
            cfg->roughness          = 0.075f;
            cfg->specularGain       = 1.15f;
            break;

        case VFX_SURFACE_FREEZE_STYLE_BLACK_ICE:
            // Thick glassy frozen-lake ice (Lake Baikal): deep clear steel-blue slab, silky 12-slice parallax cracks
            cfg->deepIceColor       = (Color){  42,  74,  98, 255 };
            cfg->glazeTintColor     = (Color){ 136, 166, 188, 255 };
            cfg->rimeFrostColor     = (Color){ 232, 240, 247, 255 };
            cfg->iceThickness       = 0.105f;
            cfg->frostDensity       = 0.28f;
            cfg->crackDensity       = 1.38f;
            cfg->refractionStrength = 0.88f;
            cfg->roughness          = 0.04f;
            cfg->specularGain       = 1.30f;
            break;

        case VFX_SURFACE_FREEZE_STYLE_HOARFROST_RIME:
            // Crisp powdery winter hoarfrost & lacy ice crystals dusting stone/soil
            cfg->deepIceColor       = (Color){ 104, 128, 146, 255 };
            cfg->glazeTintColor     = (Color){ 194, 210, 222, 255 };
            cfg->rimeFrostColor     = (Color){ 242, 247, 251, 255 };
            cfg->iceThickness       = 0.052f;
            cfg->frostDensity       = 0.94f;
            cfg->crackDensity       = 0.68f;
            cfg->refractionStrength = 0.42f;
            cfg->roughness          = 0.24f;
            cfg->specularGain       = 0.85f;
            break;

        case VFX_SURFACE_FREEZE_STYLE_PERMAFROST_CRUST:
            // Heavy compacted glacier crust: opaque frosty shelves + thick slate-blue fractured ice
            cfg->deepIceColor       = (Color){  70, 102, 126, 255 };
            cfg->glazeTintColor     = (Color){ 176, 198, 214, 255 };
            cfg->rimeFrostColor     = (Color){ 238, 244, 248, 255 };
            cfg->iceThickness       = 0.098f;
            cfg->frostDensity       = 0.82f;
            cfg->crackDensity       = 1.18f;
            cfg->refractionStrength = 0.48f;
            cfg->roughness          = 0.15f;
            cfg->specularGain       = 1.00f;
            break;

        default:
            break;
    }
}

void VFX_SurfaceFreeze_ApplyPreset(VFX_SurfaceFreezeConfig *cfg, VFX_SurfaceFreezePreset preset)
{
    if (!cfg) return;
    if (preset < 0 || preset >= VFX_SURFACE_FREEZE_PRESET_COUNT) {
        preset = VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE;
    }
    cfg->preset = preset;
    cfg->pathPointCount = 0;
    cfg->linearSpread = false;

    switch (preset) {
        case VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE:
            cfg->mode               = VFX_SURFACE_FREEZE_MODE_RADIAL;
            cfg->radius             = 3.1f;
            cfg->pathWidth          = 1.05f;
            cfg->dendriteJaggedness = 0.85f;
            cfg->spreadDuration     = 0.85f;
            cfg->holdDuration       = 3.40f;
            cfg->thawDuration       = 1.10f;
            VFX_SurfaceFreeze_ApplyStyle(cfg, VFX_SURFACE_FREEZE_STYLE_NATURAL_GLAZE);
            break;

        case VFX_SURFACE_FREEZE_PRESET_PATH_FROST_TRAIL:
            cfg->mode               = VFX_SURFACE_FREEZE_MODE_PATH_AB;
            cfg->radius             = 3.0f;
            cfg->pathWidth          = 1.18f;
            cfg->dendriteJaggedness = 0.90f;
            cfg->spreadDuration     = 1.05f;
            cfg->holdDuration       = 3.40f;
            cfg->thawDuration       = 1.15f;
            VFX_SurfaceFreeze_ApplyStyle(cfg, VFX_SURFACE_FREEZE_STYLE_NATURAL_GLAZE);
            break;

        case VFX_SURFACE_FREEZE_PRESET_RADIAL_BLACK_ICE:
            cfg->mode               = VFX_SURFACE_FREEZE_MODE_RADIAL;
            cfg->radius             = 3.2f;
            cfg->pathWidth          = 1.05f;
            cfg->dendriteJaggedness = 0.72f;
            cfg->spreadDuration     = 0.78f;
            cfg->holdDuration       = 3.60f;
            cfg->thawDuration       = 1.15f;
            VFX_SurfaceFreeze_ApplyStyle(cfg, VFX_SURFACE_FREEZE_STYLE_BLACK_ICE);
            break;

        case VFX_SURFACE_FREEZE_PRESET_PATH_HOARFROST:
            cfg->mode               = VFX_SURFACE_FREEZE_MODE_PATH_AB;
            cfg->radius             = 3.0f;
            cfg->pathWidth          = 1.25f;
            cfg->dendriteJaggedness = 0.98f;
            cfg->spreadDuration     = 1.15f;
            cfg->holdDuration       = 3.40f;
            cfg->thawDuration       = 1.20f;
            VFX_SurfaceFreeze_ApplyStyle(cfg, VFX_SURFACE_FREEZE_STYLE_HOARFROST_RIME);
            break;

        case VFX_SURFACE_FREEZE_PRESET_PERMAFROST_FIELD:
            cfg->mode               = VFX_SURFACE_FREEZE_MODE_RADIAL;
            cfg->radius             = 3.5f;
            cfg->pathWidth          = 1.20f;
            cfg->dendriteJaggedness = 0.88f;
            cfg->spreadDuration     = 0.95f;
            cfg->holdDuration       = 4.00f;
            cfg->thawDuration       = 1.35f;
            VFX_SurfaceFreeze_ApplyStyle(cfg, VFX_SURFACE_FREEZE_STYLE_PERMAFROST_CRUST);
            break;

        default:
            break;
    }
}

VFX_SurfaceFreezeConfig VFX_SurfaceFreeze_DefaultConfig(void)
{
    VFX_SurfaceFreezeConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.source = (Vector3){ 6.0f, 0.0f, 4.4f };
    cfg.target = (Vector3){ 11.2f, 0.0f, 6.2f };
    VFX_SurfaceFreeze_ApplyPreset(&cfg, VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE);
    return cfg;
}

VFX_SurfaceFreezeConfig *VFX_SurfaceFreeze_GetLiveConfig(void)
{
    if (!s_sfrzInit) {
        s_liveSurfaceFreezeConfig = VFX_SurfaceFreeze_DefaultConfig();
        s_sfrzInit = true;
    }
    return &s_liveSurfaceFreezeConfig;
}

int VFX_SurfaceFreeze_GetParams(VFX_SurfaceFreezeConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;

    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Preset", .group = "Surface Freeze", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->preset,
        .enumNames = k_sfrzPresetNames, .enumCount = VFX_SURFACE_FREEZE_PRESET_COUNT,
        .minInt = 0, .maxInt = VFX_SURFACE_FREEZE_PRESET_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Mode", .group = "Surface Freeze", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->mode,
        .enumNames = k_sfrzModeNames, .enumCount = VFX_SURFACE_FREEZE_MODE_COUNT,
        .minInt = 0, .maxInt = VFX_SURFACE_FREEZE_MODE_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Style", .group = "Surface Freeze", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->style,
        .enumNames = k_sfrzStyleNames, .enumCount = VFX_SURFACE_FREEZE_STYLE_COUNT,
        .minInt = 0, .maxInt = VFX_SURFACE_FREEZE_STYLE_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Radius", .group = "Geometry", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->radius, .minFloat = 0.8f, .maxFloat = 6.5f, .stepFloat = 0.25f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Path Width", .group = "Geometry", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->pathWidth, .minFloat = 0.35f, .maxFloat = 2.6f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Thickness", .group = "Optics", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->iceThickness, .minFloat = 0.02f, .maxFloat = 0.20f, .stepFloat = 0.01f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Frost Rime", .group = "Optics", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->frostDensity, .minFloat = 0.0f, .maxFloat = 1.15f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Cracks", .group = "Optics", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->crackDensity, .minFloat = 0.0f, .maxFloat = 1.6f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Jaggedness", .group = "Optics", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->dendriteJaggedness, .minFloat = 0.0f, .maxFloat = 1.3f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Refraction", .group = "Optics", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->refractionStrength, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Spread (s)", .group = "Timing", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->spreadDuration, .minFloat = 0.2f, .maxFloat = 3.5f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Hold (s)", .group = "Timing", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->holdDuration, .minFloat = 0.5f, .maxFloat = 8.0f, .stepFloat = 0.25f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Thaw (s)", .group = "Timing", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->thawDuration, .minFloat = 0.25f, .maxFloat = 3.0f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Linear Spread", .group = "Timing", .type = VFX_PARAM_BOOL,
        .valPtr = (void *)&cfg->linearSpread
    };

    return n;
}

// ── Spawn, Kill, Update & Draw ──────────────────────────────────────────────

int VFX_ComposeSurfaceFreeze(const VFX_SurfaceFreezeConfig *inCfg)
{
    VFX_SurfaceFreezeConfig cfg = inCfg ? *inCfg : VFX_SurfaceFreeze_DefaultConfig();

    int idx = -1;
    float maxAge = -1.0f;
    for (int i = 0; i < VC_SF_MAX_INSTANCES; i++) {
        if (!s_sfrzInstances[i].active) {
            idx = i;
            break;
        }
        if (s_sfrzInstances[i].timer > maxAge) {
            maxAge = s_sfrzInstances[i].timer;
            idx = i;
        }
    }
    if (idx < 0) return -1;

    VC_SurfaceFreezeInstance *inst = &s_sfrzInstances[idx];
    if (inst->active && inst->fieldSlot >= 0 && inst->fieldSlot < VC_SF_FIELD_SLOTS) {
        if (s_sfrzFields[inst->fieldSlot].ownerId == inst->id) {
            s_sfrzFields[inst->fieldSlot].ownerId = 0;
        }
    }
    memset(inst, 0, sizeof(*inst));
    inst->active = true;
    inst->id = s_sfrzNextId++;
    if (s_sfrzNextId <= 0) s_sfrzNextId = 1;
    inst->fieldSlot = -1;

    if (cfg.seed == 0) {
        cfg.seed = (int)(SurfaceFreeze_Hash((unsigned int)inst->id * 2654435761u ^ 0x9E3779B9u) & 0x7FFFFFFFu);
        if (cfg.seed == 0) cfg.seed = 1337;
    }
    cfg.radius         = Clamp(cfg.radius, 0.45f, 12.0f);
    cfg.pathWidth      = Clamp(cfg.pathWidth, 0.25f, 4.5f);
    cfg.iceThickness   = Clamp(cfg.iceThickness, 0.015f, 0.24f);
    cfg.spreadDuration = fmaxf(cfg.spreadDuration, 0.08f);
    cfg.holdDuration   = fmaxf(cfg.holdDuration, 0.05f);
    cfg.thawDuration   = fmaxf(cfg.thawDuration, 0.08f);
    inst->config = cfg;

    unsigned int rng = (unsigned int)cfg.seed;
    inst->seedOffset = (Vector2){
        SurfaceFreeze_RandRange(&rng, -18.0f, 18.0f),
        SurfaceFreeze_RandRange(&rng, -18.0f, 18.0f)
    };

    if (cfg.mode == VFX_SURFACE_FREEZE_MODE_RADIAL) {
        inst->centerX = cfg.source.x;
        inst->centerZ = cfg.source.z;
        inst->axisU = (Vector3){ 1.0f, 0.0f, 0.0f };
        inst->axisV = (Vector3){ 0.0f, 0.0f, 1.0f };
        inst->halfU = cfg.radius * 1.38f;
        inst->halfV = cfg.radius * 1.38f;
        inst->fieldScale = Clamp(cfg.radius / 2.8f, 0.65f, 1.65f);
        inst->crackPad = Clamp(cfg.radius * 0.08f, 0.10f, 0.32f);
    } else {
        Vector2 worldPts[VC_SF_MAX_SPINE_PTS];
        int ptCount = 0;
        if (cfg.pathPointCount >= 2) {
            int srcN = cfg.pathPointCount;
            if (srcN > VC_SF_MAX_SPINE_PTS) srcN = VC_SF_MAX_SPINE_PTS;
            for (int i = 0; i < srcN; i++) {
                worldPts[ptCount++] = (Vector2){ cfg.pathPoints[i].x, cfg.pathPoints[i].z };
            }
        } else {
            Vector2 a = { cfg.source.x, cfg.source.z };
            Vector2 b = { cfg.target.x, cfg.target.z };
            float dx = b.x - a.x;
            float dz = b.y - a.y;
            float len = sqrtf(dx * dx + dz * dz);
            if (len < 0.35f) {
                b.x = a.x + 4.5f;
                b.y = a.y + 1.4f;
                dx = b.x - a.x;
                dz = b.y - a.y;
                len = sqrtf(dx * dx + dz * dz);
            }
            float perpX = -dz / len;
            float perpZ =  dx / len;
            const int sub = 13;
            float jag = Clamp(cfg.dendriteJaggedness, 0.0f, 1.4f);
            float phase = SurfaceFreeze_RandRange(&rng, 0.0f, 6.2831853f);
            for (int i = 0; i <= sub; i++) {
                float t = (float)i / (float)sub;
                float env = sinf(t * PI);
                float wave = (sinf(t * 6.5f + phase) * 0.60f +
                              SurfaceFreeze_RandRange(&rng, -0.35f, 0.35f)) *
                              cfg.pathWidth * 0.22f * jag * env;
                worldPts[ptCount++] = (Vector2){
                    a.x + dx * t + perpX * wave,
                    a.y + dz * t + perpZ * wave
                };
            }
        }

        float ux = worldPts[ptCount - 1].x - worldPts[0].x;
        float uz = worldPts[ptCount - 1].y - worldPts[0].y;
        float uLen = sqrtf(ux * ux + uz * uz);
        if (uLen < 1e-4f) { ux = 1.0f; uz = 0.0f; uLen = 1.0f; }
        ux /= uLen; uz /= uLen;
        float vx = -uz;
        float vz =  ux;

        inst->axisU = (Vector3){ ux, 0.0f, uz };
        inst->axisV = (Vector3){ vx, 0.0f, vz };

        float minU = 1e9f, maxU = -1e9f, minV = 1e9f, maxV = -1e9f;
        float refX = worldPts[0].x;
        float refZ = worldPts[0].y;
        for (int i = 0; i < ptCount; i++) {
            float rx = worldPts[i].x - refX;
            float rz = worldPts[i].y - refZ;
            float pu = rx * ux + rz * uz;
            float pv = rx * vx + rz * vz;
            if (pu < minU) minU = pu;
            if (pu > maxU) maxU = pu;
            if (pv < minV) minV = pv;
            if (pv > maxV) maxV = pv;
        }

        float midU = 0.5f * (minU + maxU);
        float midV = 0.5f * (minV + maxV);
        inst->centerX = refX + ux * midU + vx * midV;
        inst->centerZ = refZ + uz * midU + vz * midV;

        float padLong = fmaxf(cfg.pathWidth * 1.45f, 0.85f);
        float padLat  = fmaxf(cfg.pathWidth * 1.95f, 1.10f);
        inst->halfU = 0.5f * (maxU - minU) + padLong;
        inst->halfV = 0.5f * (maxV - minV) + padLat;

        inst->spineCount = ptCount;
        float acc = 0.0f;
        for (int i = 0; i < ptCount; i++) {
            float rx = worldPts[i].x - inst->centerX;
            float rz = worldPts[i].y - inst->centerZ;
            inst->spineUV[i] = (Vector2){ rx * ux + rz * uz, rx * vx + rz * vz };
            if (i > 0) {
                float du = inst->spineUV[i].x - inst->spineUV[i - 1].x;
                float dv = inst->spineUV[i].y - inst->spineUV[i - 1].y;
                acc += sqrtf(du * du + dv * dv);
            }
            inst->spineArc[i] = acc;
        }
        inst->spineTotalLen = fmaxf(acc, 0.25f);
        inst->fieldScale = Clamp(cfg.pathWidth / 1.15f, 0.65f, 1.65f);
        inst->crackPad = Clamp(cfg.pathWidth * 0.16f, 0.10f, 0.28f);
    }

    SurfaceFreeze_BakeTerrainGrid(inst);

    int slot = SurfaceFreeze_AllocFieldSlot(inst->id);
    inst->fieldSlot = slot;
    inst->fieldDirty = true;
    SurfaceFreezeFieldSlot *fs = &s_sfrzFields[slot];
    fs->segCount = 0;

    if (cfg.mode == VFX_SURFACE_FREEZE_MODE_RADIAL) {
        SurfaceFreeze_BuildRadialCracks(inst, fs, &rng);
    } else {
        SurfaceFreeze_BuildPathCracks(inst, fs, &rng);
    }

    s_sfrzActiveCount = 0;
    for (int i = 0; i < VC_SF_MAX_INSTANCES; i++) {
        if (s_sfrzInstances[i].active) s_sfrzActiveCount++;
    }
    SceneTargets_RequestSceneSnapshot();
    SceneTargets_RequestDepth();
    SceneTargets_RequestFullResolutionDepth();

    return inst->id;
}

int VFX_ComposeSurfaceFreezeRadial(Vector3 center, float radius,
                                   float spreadDuration, float holdDuration)
{
    VFX_SurfaceFreezeConfig cfg = VFX_SurfaceFreeze_DefaultConfig();
    VFX_SurfaceFreeze_ApplyPreset(&cfg, VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE);
    cfg.source = center;
    cfg.radius = radius;
    cfg.spreadDuration = spreadDuration;
    cfg.holdDuration = holdDuration;
    return VFX_ComposeSurfaceFreeze(&cfg);
}

int VFX_ComposeSurfaceFreezePath(Vector3 pointA, Vector3 pointB, float width,
                                 float spreadDuration, float holdDuration)
{
    VFX_SurfaceFreezeConfig cfg = VFX_SurfaceFreeze_DefaultConfig();
    VFX_SurfaceFreeze_ApplyPreset(&cfg, VFX_SURFACE_FREEZE_PRESET_PATH_FROST_TRAIL);
    cfg.source = pointA;
    cfg.target = pointB;
    cfg.pathWidth = width;
    cfg.spreadDuration = spreadDuration;
    cfg.holdDuration = holdDuration;
    return VFX_ComposeSurfaceFreeze(&cfg);
}

void VFX_KillSurfaceFreeze(int handle)
{
    if (handle <= 0) return;
    s_sfrzActiveCount = 0;
    for (int i = 0; i < VC_SF_MAX_INSTANCES; i++) {
        if (s_sfrzInstances[i].active && s_sfrzInstances[i].id == handle) {
            int slot = s_sfrzInstances[i].fieldSlot;
            if (slot >= 0 && slot < VC_SF_FIELD_SLOTS && s_sfrzFields[slot].ownerId == handle) {
                s_sfrzFields[slot].ownerId = 0;
            }
            s_sfrzInstances[i].active = false;
        }
        if (s_sfrzInstances[i].active) s_sfrzActiveCount++;
    }
}

void VFX_SurfaceFreeze_KillAll(void)
{
    for (int i = 0; i < VC_SF_MAX_INSTANCES; i++) {
        s_sfrzInstances[i].active = false;
        s_sfrzInstances[i].fieldSlot = -1;
        s_sfrzInstances[i].fieldDirty = false;
    }
    for (int i = 0; i < VC_SF_FIELD_SLOTS; i++) {
        s_sfrzFields[i].ownerId = 0;
        s_sfrzFields[i].segCount = 0;
    }
    s_sfrzActiveCount = 0;
}

int VC_SurfaceFreeze_GetActiveCount(void)
{
    return s_sfrzActiveCount;
}

void VC_SurfaceFreeze_Update(float dt)
{
    if (s_sfrzActiveCount <= 0) return;
    int alive = 0;
    for (int i = 0; i < VC_SF_MAX_INSTANCES; i++) {
        VC_SurfaceFreezeInstance *inst = &s_sfrzInstances[i];
        if (!inst->active) continue;
        inst->timer += dt;
        float totalLife = inst->config.spreadDuration + inst->config.holdDuration + inst->config.thawDuration;
        if (inst->timer >= totalLife) {
            int slot = inst->fieldSlot;
            if (slot >= 0 && slot < VC_SF_FIELD_SLOTS && s_sfrzFields[slot].ownerId == inst->id) {
                s_sfrzFields[slot].ownerId = 0;
            }
            inst->active = false;
            continue;
        }
        alive++;
    }
    s_sfrzActiveCount = alive;
    if (alive > 0) {
        SceneTargets_RequestSceneSnapshot();
        SceneTargets_RequestDepth();
        SceneTargets_RequestFullResolutionDepth();
    }
}

// Emit 6 outward-CCW quads of the oriented 3D deferred projection volume box.
// Rendered with RL_CULL_FACE_FRONT (back faces) + depth test disabled so the
// fragment shader projects directly onto every real 3D surface inside the box
// (terrain, raised stone paving, stairs, curbs, rocks, water).
static void SurfaceFreeze_EmitVolumeBox(const VC_SurfaceFreezeInstance *inst, float y0, float y1)
{
    float cx = inst->centerX, cz = inst->centerZ;
    float ux = inst->axisU.x * inst->halfU, uz = inst->axisU.z * inst->halfU;
    float vx = inst->axisV.x * inst->halfV, vz = inst->axisV.z * inst->halfV;

    Vector3 p000 = { cx - ux - vx, y0, cz - uz - vz };
    Vector3 p100 = { cx + ux - vx, y0, cz + uz - vz };
    Vector3 p101 = { cx + ux + vx, y0, cz + uz + vz };
    Vector3 p001 = { cx - ux + vx, y0, cz - uz + vz };

    Vector3 p010 = { cx - ux - vx, y1, cz - uz - vz };
    Vector3 p110 = { cx + ux - vx, y1, cz + uz - vz };
    Vector3 p111 = { cx + ux + vx, y1, cz + uz + vz };
    Vector3 p011 = { cx - ux + vx, y1, cz - uz + vz };

    rlCheckRenderBatchLimit(24);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);

    // +Y top (k x i = +j)
    rlVertex3f(p010.x, p010.y, p010.z);
    rlVertex3f(p011.x, p011.y, p011.z);
    rlVertex3f(p111.x, p111.y, p111.z);
    rlVertex3f(p110.x, p110.y, p110.z);

    // -Y bottom (i x k = -j)
    rlVertex3f(p000.x, p000.y, p000.z);
    rlVertex3f(p100.x, p100.y, p100.z);
    rlVertex3f(p101.x, p101.y, p101.z);
    rlVertex3f(p001.x, p001.y, p001.z);

    // +U face (j x k = +i)
    rlVertex3f(p100.x, p100.y, p100.z);
    rlVertex3f(p110.x, p110.y, p110.z);
    rlVertex3f(p111.x, p111.y, p111.z);
    rlVertex3f(p101.x, p101.y, p101.z);

    // -U face (k x j = -i)
    rlVertex3f(p000.x, p000.y, p000.z);
    rlVertex3f(p001.x, p001.y, p001.z);
    rlVertex3f(p011.x, p011.y, p011.z);
    rlVertex3f(p010.x, p010.y, p010.z);

    // +V face (i x j = +k)
    rlVertex3f(p001.x, p001.y, p001.z);
    rlVertex3f(p101.x, p101.y, p101.z);
    rlVertex3f(p111.x, p111.y, p111.z);
    rlVertex3f(p011.x, p011.y, p011.z);

    // -V face (j x i = -k)
    rlVertex3f(p000.x, p000.y, p000.z);
    rlVertex3f(p010.x, p010.y, p010.z);
    rlVertex3f(p110.x, p110.y, p110.z);
    rlVertex3f(p100.x, p100.y, p100.z);

    rlEnd();
}

void VC_SurfaceFreeze_Draw3D(Camera3D cam)
{
    (void)cam;
    if (s_sfrzActiveCount <= 0) return;
    SceneTargets_RequestSceneSnapshot();
    SceneTargets_RequestDepth();
    SceneTargets_RequestFullResolutionDepth();
}

void VC_SurfaceFreeze_DrawRefraction(Camera3D cam)
{
    if (s_sfrzActiveCount <= 0) return;
    SurfaceFreeze_EnsureGpuResources();
    if (s_sfrzSh.shader.id == 0 || s_sfrzIceTex.id == 0) return;

    for (int i = 0; i < VC_SF_MAX_INSTANCES; i++) {
        if (s_sfrzInstances[i].active && s_sfrzInstances[i].fieldDirty) {
            SurfaceFreeze_UploadFieldSlot(&s_sfrzInstances[i]);
        }
    }

    Vector3 camF = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    if (Vector3LengthSqr(camF) < 1e-6f) camF = (Vector3){ 0.0f, -0.7f, -0.7f };
    Vector3 camR = Vector3Normalize(Vector3CrossProduct(camF, cam.up));
    if (Vector3LengthSqr(camR) < 1e-6f) camR = (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 camU = Vector3Normalize(Vector3CrossProduct(camR, camF));

    Vector3 sunRaw = Environment_GetSunDirection();
    Vector3 sunToSky = (Vector3){ -sunRaw.x, -sunRaw.y, -sunRaw.z };
    if (Vector3LengthSqr(sunToSky) < 1e-5f || sunToSky.y < 0.22f) {
        sunToSky = Vector3Normalize((Vector3){ -0.52f, 0.68f, -0.38f });
    } else {
        sunToSky = Vector3Normalize(sunToSky);
    }

    Color sunCol = Environment_GetSunColor();
    Vector3 sunLin = SurfaceFreeze_ToLinearVec3(sunCol);
    float sunMin = 0.52f;
    if (sunLin.x < sunMin) sunLin.x = sunMin * 0.90f;
    if (sunLin.y < sunMin) sunLin.y = sunMin * 0.97f;
    if (sunLin.z < sunMin) sunLin.z = sunMin * 1.05f;

    Texture2D sceneTex = SceneTargets_GetSceneSnapshotTexture();
    Texture2D depthTex = SceneTargets_GetCurrentDepthTexture();
    if (depthTex.id == 0) depthTex = SceneTargets_GetDepthTexture();
    float hasScene = (sceneTex.id != 0) ? 1.0f : 0.0f;
    float hasDepth = (depthTex.id != 0) ? 1.0f : 0.0f;

    const char *bgEnv = getenv("WUXING_VFX_BG");
    float hasRealMap = (bgEnv == NULL || bgEnv[0] == '\0') ? 1.0f : 0.0f;

    float sceneResX = (float)SceneTargets_GetWidth();
    float sceneResY = (float)SceneTargets_GetHeight();
    if (sceneResX < 1.0f) sceneResX = (float)GetScreenWidth();
    if (sceneResY < 1.0f) sceneResY = (float)GetScreenHeight();

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, false);
    if (!scope.active) return;

    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlSetCullFace(RL_CULL_FACE_FRONT);
    rlDisableDepthTest();
    rlDisableDepthMask();
    BeginShaderMode(s_sfrzSh.shader);

    if (s_sfrzSh.locIceNoise >= 0) SetShaderValueTexture(s_sfrzSh.shader, s_sfrzSh.locIceNoise, s_sfrzIceTex);
    if (s_sfrzSh.locSceneTex >= 0) {
        SetShaderValueTexture(s_sfrzSh.shader, s_sfrzSh.locSceneTex, (hasScene > 0.5f) ? sceneTex : s_sfrzIceTex);
    }
    if (s_sfrzSh.locDepthTex >= 0) {
        SetShaderValueTexture(s_sfrzSh.shader, s_sfrzSh.locDepthTex, (hasDepth > 0.5f) ? depthTex : s_sfrzIceTex);
    }
    if (s_sfrzSh.locCamPos >= 0)   SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locCamPos,   &cam.position, SHADER_UNIFORM_VEC3);
    if (s_sfrzSh.locCamR >= 0)     SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locCamR,     &camR,         SHADER_UNIFORM_VEC3);
    if (s_sfrzSh.locCamU >= 0)     SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locCamU,     &camU,         SHADER_UNIFORM_VEC3);
    if (s_sfrzSh.locCamF >= 0)     SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locCamF,     &camF,         SHADER_UNIFORM_VEC3);
    if (s_sfrzSh.locSunDir >= 0)   SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locSunDir,   &sunToSky,     SHADER_UNIFORM_VEC3);
    if (s_sfrzSh.locSunColor >= 0) SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locSunColor, &sunLin,       SHADER_UNIFORM_VEC3);

    for (int i = 0; i < VC_SF_MAX_INSTANCES; i++) {
        const VC_SurfaceFreezeInstance *inst = &s_sfrzInstances[i];
        if (!inst->active || inst->fieldSlot < 0 || inst->fieldSlot >= VC_SF_FIELD_SLOTS) continue;
        const SurfaceFreezeFieldSlot *fs = &s_sfrzFields[inst->fieldSlot];
        if (fs->tex.id == 0) continue;

        const VFX_SurfaceFreezeConfig *cfg = &inst->config;
        float spreadDur = fmaxf(cfg->spreadDuration, 0.08f);
        float holdDur   = fmaxf(cfg->holdDuration, 0.05f);
        float thawDur   = fmaxf(cfg->thawDuration, 0.08f);
        if (inst->timer >= spreadDur + holdDur + thawDur) continue;

        float effTimer = inst->timer;
        if (!cfg->linearSpread && inst->timer < spreadDur) {
            float u = Clamp(inst->timer / spreadDur, 0.0f, 1.0f);
            float inv = 1.0f - u;
            float eased = 1.0f - inv * inv * (0.45f + 0.55f * inv);
            effTimer = eased * spreadDur;
        }

        float thaw01 = 0.0f;
        if (inst->timer > spreadDur + holdDur) {
            thaw01 = Clamp((inst->timer - (spreadDur + holdDur)) / thawDur, 0.0f, 1.0f);
        }
        float snapDur = Clamp(spreadDur * 0.24f, 0.07f, 0.24f);

        float volY0 = inst->minY - 1.25f;
        float volY1 = inst->maxY + 1.85f;
        Vector3 boxOrigin = { inst->centerX, inst->centerY, inst->centerZ };

        float boxParams[4]   = { inst->halfU, inst->halfV, inst->crackPad, cfg->iceThickness };
        float timing[4]      = { effTimer, spreadDur, snapDur, thaw01 };
        float opticParams[4] = { cfg->frostDensity, cfg->crackDensity, cfg->dendriteJaggedness, cfg->refractionStrength };
        float matParams[4]   = { cfg->roughness, cfg->specularGain, inst->waterMask, (float)cfg->style };
        float envParams[4]   = { hasScene, sceneResX, sceneResY, hasDepth };
        float seedParams[4]  = { inst->seedOffset.x, inst->seedOffset.y, inst->fieldScale, hasRealMap };
        float volY[4]        = { volY0, volY1, inst->centerY, inst->centerX };

        Vector3 deepLin  = SurfaceFreeze_ToLinearVec3(cfg->deepIceColor);
        Vector3 glazeLin = SurfaceFreeze_ToLinearVec3(cfg->glazeTintColor);
        Vector3 rimeLin  = SurfaceFreeze_ToLinearVec3(cfg->rimeFrostColor);

        if (s_sfrzSh.locFieldTex >= 0)       SetShaderValueTexture(s_sfrzSh.shader, s_sfrzSh.locFieldTex, fs->tex);
        if (s_sfrzSh.locBoxParams >= 0)      SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locBoxParams,      boxParams,    SHADER_UNIFORM_VEC4);
        if (s_sfrzSh.locTiming >= 0)         SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locTiming,         timing,       SHADER_UNIFORM_VEC4);
        if (s_sfrzSh.locOpticParams >= 0)    SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locOpticParams,    opticParams,  SHADER_UNIFORM_VEC4);
        if (s_sfrzSh.locMatParams >= 0)      SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locMatParams,      matParams,    SHADER_UNIFORM_VEC4);
        if (s_sfrzSh.locEnvParams >= 0)      SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locEnvParams,      envParams,    SHADER_UNIFORM_VEC4);
        if (s_sfrzSh.locSeedParams >= 0)     SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locSeedParams,     seedParams,   SHADER_UNIFORM_VEC4);
        if (s_sfrzSh.locVolY >= 0)           SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locVolY,           volY,         SHADER_UNIFORM_VEC4);
        if (s_sfrzSh.locBoxOrigin >= 0)      SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locBoxOrigin,      &boxOrigin,   SHADER_UNIFORM_VEC3);
        if (s_sfrzSh.locAxisU >= 0)          SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locAxisU,          &inst->axisU, SHADER_UNIFORM_VEC3);
        if (s_sfrzSh.locAxisV >= 0)          SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locAxisV,          &inst->axisV, SHADER_UNIFORM_VEC3);
        if (s_sfrzSh.locDeepIceColor >= 0)   SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locDeepIceColor,   &deepLin,     SHADER_UNIFORM_VEC3);
        if (s_sfrzSh.locGlazeTintColor >= 0) SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locGlazeTintColor, &glazeLin,    SHADER_UNIFORM_VEC3);
        if (s_sfrzSh.locRimeFrostColor >= 0) SetShaderValue(s_sfrzSh.shader, s_sfrzSh.locRimeFrostColor, &rimeLin,     SHADER_UNIFORM_VEC3);

        rlSetTexture(fs->tex.id);
        SurfaceFreeze_EmitVolumeBox(inst, volY0, volY1);
        rlDrawRenderBatchActive();
    }

    rlSetTexture(0);
    EndShaderMode();
    rlSetCullFace(RL_CULL_FACE_BACK);
    rlEnableDepthTest();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}

#endif // VC_SURFACE_FREEZE_INL
