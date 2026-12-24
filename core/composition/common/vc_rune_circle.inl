// ── E5.2 — VFX_ComposeRuneCircle (Cổ Ấn Vạn Pháp — WebGL2 Analytic SDF) ─────
//
// Upgraded directly from the WebGL2 Cổ Ấn architecture:
//   - Single 512x512 seamless periodic noise texture (R: fbmA, G: fbmB,
//     B: Voronoi f2-f1 cell edge, A: high-freq grain) — 1 MB total, zero malloc.
//   - Zero baked rune textures: exact analytic 6-band SDF runs in rune_circle.fs
//     (infinite sharpness, zero 8-bit banding, 1 sampler = rlvk-safe).
//   - 6 distinct Wuxing sacred seals on true linear RGB palettes:
//       0: PHAN THIEN (Ancient Fire Seal — exact WebGL2 pentagram + 5 seals)
//       1: BAT QUAI   (Dao Gold — Taiji core, 8 trigrams, double octagon)
//       2: TRU TIEN   (Frost Steel Cyan — 8 flying sword blades + compass star)
//       3: HUYET SAT  (Abyssal Crimson — sawtooth ring, inverted pentagram, spikes)
//       4: U MINH     (Jade Soul — 6-pointed hexagram + scalloped mirror arcs)
//       5: TINH TU    (Violet Astral — eccentric astrolabe + 28 star mansions)
//   - Percolation summon (core->rim + pre-warm + ignite front), radial dissolve
//     (rim->core + burn edge), erosion/patina/pitting, Voronoi cracks, optional
//     carved stone slab mode, tilted 3D holographic aura, and 3-kind velocity-
//     aligned HDR spark streaks (single batched draw).
//   - Separate BODY (BLEND_ALPHA) & EMISSION (BLEND_ALPHA_PREMULTIPLY) passes
//     for bright-background readability + terrain-conforming 16x16 draped grid.

#include <stdint.h>
#include <string.h>
#include <math.h>
#include "core/vfx_contrast.h"

#ifndef RUNE_PI
#define RUNE_PI  3.14159265358979323846f
#endif
#ifndef RUNE_TAU
#define RUNE_TAU 6.28318530717958647692f
#endif
#ifndef RUNE_HALF_PI
#define RUNE_HALF_PI 1.57079632679489661923f
#endif

// ── Tunables (lazily registered) ─────────────────────────────────────────────
static bool  s_runeInit     = false;
static float s_runeGlow     = 1.0f;
static float s_runeSpin     = 1.0f;
static float s_runeEmbers   = 1.0f;
static float s_runeParallax = 1.0f;
static float s_runeConform  = 1.0f;
static float s_runeErosion  = 0.64f;
static float s_runeCracks   = 0.58f;
static float s_runeStone    = 0.0f;

// ── Variant Definitions (linear RGB matching WebGL2 ELEMENTS) ───────────────
typedef struct {
    const char *name;
    float hot[3];       // linear incandescent peak
    float mid[3];       // linear saturated mid-tone
    float deep[3];      // linear dark ember/shadow base
    float params[4];    // x: flicker, y: waveSpeed, z: buoyancy, w: haloScale
    float nodeCount;    // primary vertex count for spark idle anchors (5/6/7/8)
    float nodeBaseAng;  // first vertex angle in radians
    float nodeSpin;     // band 2 spin rate (-0.045 matches WebGL2)
} RuneVariantDef;

static const RuneVariantDef s_runeDefs[VFX_RUNE_VARIANT_COUNT] = {
    [VFX_RUNE_PHAN_THIEN] = {
        .name        = "PHAN THIEN",
        .hot         = { 1.00f, 0.66f, 0.24f },
        .mid         = { 1.00f, 0.27f, 0.018f },
        .deep        = { 0.36f, 0.055f, 0.004f },
        .params      = { 0.14f, 1.00f, 1.00f, 1.00f },
        .nodeCount   = 5.0f,
        .nodeBaseAng = RUNE_HALF_PI,
        .nodeSpin    = -0.045f,
    },
    [VFX_RUNE_BAT_QUAI] = {
        .name        = "BAT QUAI",
        .hot         = { 1.00f, 0.84f, 0.44f },
        .mid         = { 0.76f, 0.42f, 0.055f },
        .deep        = { 0.20f, 0.082f, 0.014f },
        .params      = { 0.07f, 0.65f, 0.72f, 0.90f },
        .nodeCount   = 8.0f,
        .nodeBaseAng = 0.0f,
        .nodeSpin    = -0.045f,
    },
    [VFX_RUNE_TRU_TIEN] = {
        .name        = "TRU TIEN",
        .hot         = { 0.58f, 0.88f, 1.00f },
        .mid         = { 0.030f, 0.36f, 1.00f },
        .deep        = { 0.005f, 0.052f, 0.32f },
        .params      = { 0.08f, 1.35f, 0.92f, 1.16f },
        .nodeCount   = 8.0f,
        .nodeBaseAng = 0.0f,
        .nodeSpin    = -0.045f,
    },
    [VFX_RUNE_HUYET_SAT] = {
        .name        = "HUYET SAT",
        .hot         = { 1.00f, 0.48f, 0.24f },
        .mid         = { 0.96f, 0.055f, 0.025f },
        .deep        = { 0.30f, 0.006f, 0.006f },
        .params      = { 0.24f, 1.45f, 1.48f, 1.08f },
        .nodeCount   = 5.0f,
        .nodeBaseAng = -RUNE_HALF_PI,
        .nodeSpin    = -0.045f,
    },
    [VFX_RUNE_U_MINH] = {
        .name        = "U MINH",
        .hot         = { 0.62f, 1.00f, 0.46f },
        .mid         = { 0.07f, 0.72f, 0.16f },
        .deep        = { 0.008f, 0.16f, 0.042f },
        .params      = { 0.10f, 0.78f, 1.25f, 1.12f },
        .nodeCount   = 6.0f,
        .nodeBaseAng = RUNE_HALF_PI,
        .nodeSpin    = -0.045f,
    },
    [VFX_RUNE_TINH_TU] = {
        .name        = "TINH TU",
        .hot         = { 0.86f, 0.68f, 1.00f },
        .mid         = { 0.42f, 0.15f, 1.00f },
        .deep        = { 0.095f, 0.022f, 0.28f },
        .params      = { 0.12f, 1.15f, 1.10f, 1.14f },
        .nodeCount   = 7.0f,
        .nodeBaseAng = RUNE_HALF_PI,
        .nodeSpin    = -0.045f,
    },
};

const char *VFX_RuneCircleVariant_Name(VFX_RuneCircleVariant variant)
{
    if ((int)variant < 0 || (int)variant >= VFX_RUNE_VARIANT_COUNT)
        return s_runeDefs[0].name;
    return s_runeDefs[variant].name;
}

VFX_RuneCircleVariant VFX_RuneCircle_VariantForMaterial(VC_MaterialId mat)
{
    switch (mat)
    {
        case VC_MAT_FIRE:      return VFX_RUNE_PHAN_THIEN;
        case VC_MAT_EARTH:
        case VC_MAT_TAIJI:
        case VC_MAT_HOLY:      return VFX_RUNE_BAT_QUAI;
        case VC_MAT_METAL:
        case VC_MAT_WATER:
        case VC_MAT_ICE:
        case VC_MAT_LIGHTNING:
        case VC_MAT_QI:        return VFX_RUNE_TRU_TIEN;
        case VC_MAT_WOOD:
        case VC_MAT_POISON:    return VFX_RUNE_U_MINH;
        case VC_MAT_VOID:      return VFX_RUNE_TINH_TU;
        default:               return VFX_RUNE_PHAN_THIEN;
    }
}

// ── Deterministic PCG PRNG (exact match to WebGL2 sparks.vs) ────────────────
static inline uint32_t Rune_Pcg(uint32_t v)
{
    uint32_t s = v * 747796405u + 2891336453u;
    uint32_t w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}

static inline float Rune_Rnd(uint32_t *s)
{
    *s = Rune_Pcg(*s);
    return (float)(*s >> 8u) * (1.0f / 16777216.0f);
}

static inline float Rune_Clamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

static inline float Rune_Smoothstep(float e0, float e1, float x)
{
    float t = Rune_Clamp01((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}

// ── 512x512 Seamless Noise Texture (port of WebGL2 noise_bake.fs) ───────────
// R: 5-octave periodic FBM A | G: 5-octave periodic FBM B
// B: 8x8 periodic Voronoi edge (f2 - f1) | A: high-frequency grain
#define RUNE_NOISE_SIZE  512
#define RUNE_VOR_CELLS   8
static Texture2D s_runeNoiseTex = {0};
static bool      s_runeNoiseBuilt = false;
static uint8_t   s_runeNoiseRGBA[RUNE_NOISE_SIZE * RUNE_NOISE_SIZE * 4];
static float     s_runeVorX[RUNE_VOR_CELLS * RUNE_VOR_CELLS];
static float     s_runeVorY[RUNE_VOR_CELLS * RUNE_VOR_CELLS];

static inline float Rune_Hash2Periodic(int px, int py, int period, uint32_t seed)
{
    int x = ((px % period) + period) % period;
    int y = ((py % period) + period) % period;
    uint32_t h = (uint32_t)x * 374761393u ^ (uint32_t)y * 668265263u ^ seed * 1442695041u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    h ^= (h >> 16u);
    return (float)(h >> 8u) * (1.0f / 16777216.0f);
}

static float Rune_ValueNoisePeriodic(float u, float v, int period, uint32_t seed)
{
    float gx = u * (float)period;
    float gy = v * (float)period;
    int ix = (int)floorf(gx);
    int iy = (int)floorf(gy);
    float fx = gx - (float)ix;
    float fy = gy - (float)iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    float a = Rune_Hash2Periodic(ix,     iy,     period, seed);
    float b = Rune_Hash2Periodic(ix + 1, iy,     period, seed);
    float c = Rune_Hash2Periodic(ix,     iy + 1, period, seed);
    float d = Rune_Hash2Periodic(ix + 1, iy + 1, period, seed);
    float ab = a + (b - a) * fx;
    float cd = c + (d - c) * fx;
    return ab + (cd - ab) * fy;
}

static void Rune_EnsureNoiseTex(void)
{
    if (s_runeNoiseBuilt) return;
    s_runeNoiseBuilt = true;

    for (int cy = 0; cy < RUNE_VOR_CELLS; cy++)
    {
        for (int cx = 0; cx < RUNE_VOR_CELLS; cx++)
        {
            int idx = cy * RUNE_VOR_CELLS + cx;
            s_runeVorX[idx] = 0.1f + 0.8f * Rune_Hash2Periodic(cx, cy, RUNE_VOR_CELLS, 91u);
            s_runeVorY[idx] = 0.1f + 0.8f * Rune_Hash2Periodic(cx, cy, RUNE_VOR_CELLS, 92u);
        }
    }

    const float invSize = 1.0f / (float)RUNE_NOISE_SIZE;
    for (int y = 0; y < RUNE_NOISE_SIZE; y++)
    {
        float v = ((float)y + 0.5f) * invSize;
        float cgy = v * (float)RUNE_VOR_CELLS;
        int ciy = (int)floorf(cgy);
        int row = y * RUNE_NOISE_SIZE * 4;

        for (int x = 0; x < RUNE_NOISE_SIZE; x++)
        {
            float u = ((float)x + 0.5f) * invSize;

            float a = 0.0f, b = 0.0f, amp = 0.5f, norm = 0.0f;
            int p = 4;
            for (int o = 0; o < 5; o++)
            {
                a += Rune_ValueNoisePeriodic(u, v, p, 11u + (uint32_t)p) * amp;
                b += Rune_ValueNoisePeriodic(u, v, p, 57u + (uint32_t)p) * amp;
                norm += amp;
                amp *= 0.55f;
                p *= 2;
            }
            a = Rune_Clamp01((a / norm - 0.16f) / 0.68f);
            b = Rune_Clamp01((b / norm - 0.16f) / 0.68f);

            float cgx = u * (float)RUNE_VOR_CELLS;
            int cix = (int)floorf(cgx);
            float f1 = 9.0f, f2 = 9.0f;
            for (int oy = -1; oy <= 1; oy++)
            {
                int cellY = ciy + oy;
                int wy = ((cellY % RUNE_VOR_CELLS) + RUNE_VOR_CELLS) % RUNE_VOR_CELLS;
                for (int ox = -1; ox <= 1; ox++)
                {
                    int cellX = cix + ox;
                    int wx = ((cellX % RUNE_VOR_CELLS) + RUNE_VOR_CELLS) % RUNE_VOR_CELLS;
                    int ci = wy * RUNE_VOR_CELLS + wx;
                    float dx = ((float)cellX + s_runeVorX[ci]) - cgx;
                    float dy = ((float)cellY + s_runeVorY[ci]) - cgy;
                    float d = sqrtf(dx * dx + dy * dy);
                    if (d < f1) { f2 = f1; f1 = d; }
                    else if (d < f2) { f2 = d; }
                }
            }
            float cellEdge = Rune_Clamp01(f2 - f1);

            float grain = Rune_ValueNoisePeriodic(u, v, 64, 133u) * 0.6f +
                          Rune_ValueNoisePeriodic(u, v, 128, 151u) * 0.4f;
            grain = Rune_Clamp01((grain - 0.15f) / 0.70f);

            int idx = row + x * 4;
            s_runeNoiseRGBA[idx + 0] = (uint8_t)(a * 255.0f + 0.5f);
            s_runeNoiseRGBA[idx + 1] = (uint8_t)(b * 255.0f + 0.5f);
            s_runeNoiseRGBA[idx + 2] = (uint8_t)(cellEdge * 255.0f + 0.5f);
            s_runeNoiseRGBA[idx + 3] = (uint8_t)(grain * 255.0f + 0.5f);
        }
    }

    Image img = {
        .data    = s_runeNoiseRGBA,
        .width   = RUNE_NOISE_SIZE,
        .height  = RUNE_NOISE_SIZE,
        .mipmaps = 1,
        .format  = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
    };
    s_runeNoiseTex = LoadTextureFromImage(img);
    if (s_runeNoiseTex.id != 0)
    {
        GenTextureMipmaps(&s_runeNoiseTex);
        SetTextureWrap(s_runeNoiseTex, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(s_runeNoiseTex, TEXTURE_FILTER_TRILINEAR);
    }
}

// ── Shader & Uniform Handles (single texture0 sampler = rlvk-safe) ──────────
typedef struct {
    Shader shader;
    int colHot, colMid, colDeep;
    int elemParams, life, surface, mode, view, camLocal;
} RuneShader;

static RuneShader s_runeFx = {0};
static bool       s_runeShaderTried = false;

static void Rune_InitShared(void)
{
    if (s_runeInit) return;
    Tuning_RegisterFloat("rune_glow",     &s_runeGlow,     1.0f);
    Tuning_RegisterFloat("rune_spin",     &s_runeSpin,     1.0f);
    Tuning_RegisterFloat("rune_embers",   &s_runeEmbers,   1.0f);
    Tuning_RegisterFloat("rune_parallax", &s_runeParallax, 1.0f);
    Tuning_RegisterFloat("rune_conform",  &s_runeConform,  1.0f);
    Tuning_RegisterFloat("rune_erosion",  &s_runeErosion,  0.64f);
    Tuning_RegisterFloat("rune_cracks",   &s_runeCracks,   0.58f);
    Tuning_RegisterFloat("rune_stone",    &s_runeStone,    0.0f);
    s_runeInit = true;
}

static void Rune_InitShader(void)
{
    if (s_runeShaderTried) return;
    s_runeShaderTried = true;

    s_runeFx.shader = ResourceManager_LoadShader("core/shaders/rune_circle.vs",
                                                 "core/shaders/rune_circle.fs");
    if (s_runeFx.shader.id == 0 || s_runeFx.shader.id == rlGetShaderIdDefault())
    {
        TraceLog(LOG_WARNING, "RuneCircle: rune_circle.vs/.fs failed to load");
        s_runeFx.shader.id = 0;
        return;
    }
    s_runeFx.colHot     = GetShaderLocation(s_runeFx.shader, "u_colHot");
    s_runeFx.colMid     = GetShaderLocation(s_runeFx.shader, "u_colMid");
    s_runeFx.colDeep    = GetShaderLocation(s_runeFx.shader, "u_colDeep");
    s_runeFx.elemParams = GetShaderLocation(s_runeFx.shader, "u_elemParams");
    s_runeFx.life       = GetShaderLocation(s_runeFx.shader, "u_life");
    s_runeFx.surface    = GetShaderLocation(s_runeFx.shader, "u_surface");
    s_runeFx.mode       = GetShaderLocation(s_runeFx.shader, "u_mode");
    s_runeFx.view       = GetShaderLocation(s_runeFx.shader, "u_view");
    s_runeFx.camLocal   = GetShaderLocation(s_runeFx.shader, "u_camLocal");
}

static bool Rune_HasShader(void)
{
    return s_runeFx.shader.id != 0 &&
           s_runeFx.colHot >= 0 && s_runeFx.colMid >= 0 && s_runeFx.colDeep >= 0 &&
           s_runeFx.elemParams >= 0 && s_runeFx.life >= 0 &&
           s_runeFx.surface >= 0 && s_runeFx.mode >= 0 &&
           s_runeFx.view >= 0 && s_runeFx.camLocal >= 0;
}

static void Rune_PlaneBasis(Vector3 normal, Vector3 *outU, Vector3 *outV)
{
    Vector3 n = Vector3Normalize(normal);
    Vector3 ref = (fabsf(n.y) < 0.99f) ? (Vector3){0.0f, 1.0f, 0.0f}
                                       : (Vector3){1.0f, 0.0f, 0.0f};
    *outU = Vector3Normalize(Vector3CrossProduct(n, ref));
    *outV = Vector3CrossProduct(n, *outU);
}

static float Rune_WrapTau(double x)
{
    const double tau = 6.283185307179586;
    double m = fmod(x, tau);
    if (m < 0.0) m += tau;
    return (float)m;
}

static float Rune_Wrap01(double x)
{
    double m = fmod(x, 1.0);
    if (m < 0.0) m += 1.0;
    return (float)m;
}

// ── Terrain-Conforming Surface Grid (7x7 samples -> 16x16 draped quads) ─────
// RUNE_QUAD_EXT = 1.64f matches WebGL2 DISC_R = 1.66f so r=1.00 equals radius
// meters while leaving room for ambient wash & ragged carved stone slab edge.
#define RUNE_MESH_CELLS 16
#define RUNE_H_SAMPLES  7
#define RUNE_Y_LIFT     0.035f
#define RUNE_QUAD_EXT   1.64f
#define RUNE_GRID_VERTS ((RUNE_MESH_CELLS + 1) * (RUNE_MESH_CELLS + 1))
#define RUNE_H_COUNT    (RUNE_H_SAMPLES * RUNE_H_SAMPLES)

static Vector3 s_runeVerts[RUNE_GRID_VERTS];
static float   s_runeH[RUNE_H_COUNT];
static int     s_runeCells = 1;

static float Rune_SampleGrid(float fx, float fz)
{
    const int S = RUNE_H_SAMPLES;
    float gx = (fx * 0.5f + 0.5f) * (float)(S - 1);
    float gz = (fz * 0.5f + 0.5f) * (float)(S - 1);
    int i0 = (int)floorf(gx), j0 = (int)floorf(gz);
    if (i0 < 0) i0 = 0; if (i0 > S - 2) i0 = S - 2;
    if (j0 < 0) j0 = 0; if (j0 > S - 2) j0 = S - 2;
    float tx = gx - (float)i0, tz = gz - (float)j0;
    float h00 = s_runeH[j0 * S + i0],       h10 = s_runeH[j0 * S + i0 + 1];
    float h01 = s_runeH[(j0 + 1) * S + i0], h11 = s_runeH[(j0 + 1) * S + i0 + 1];
    return Math_Mix(Math_Mix(h00, h10, tx), Math_Mix(h01, h11, tx), tz);
}

static int Rune_BuildSurface(Vector3 center, Vector3 u, Vector3 v, Vector3 n,
                             float radius)
{
    float half = radius * RUNE_QUAD_EXT;
    Vector3 lift = Vector3Scale(n, RUNE_Y_LIFT);

    Vector3 probePos, probeNrm;
    bool conform = (s_runeConform >= 0.5f) && (n.y > 0.94f) &&
                   MapManager_SampleGroundSurfaceAt(center.x, center.z,
                                                    &probePos, &probeNrm);

    int cells = conform ? RUNE_MESH_CELLS : 1;
    const int S = RUNE_H_SAMPLES;

    if (conform)
    {
        float base = MapManager_GetGroundHeightAt(center.x, center.z);
        for (int j = 0; j < S; j++)
        {
            float fz = -1.0f + 2.0f * (float)j / (float)(S - 1);
            for (int i = 0; i < S; i++)
            {
                float fx = -1.0f + 2.0f * (float)i / (float)(S - 1);
                Vector3 wp = Vector3Add(center,
                    Vector3Add(Vector3Scale(u, fx * half),
                               Vector3Scale(v, fz * half)));
                s_runeH[j * S + i] =
                    MapManager_GetGroundHeightAt(wp.x, wp.z) - base;
            }
        }
    }

    for (int j = 0; j <= cells; j++)
    {
        float fz = -1.0f + 2.0f * (float)j / (float)cells;
        for (int i = 0; i <= cells; i++)
        {
            float fx = -1.0f + 2.0f * (float)i / (float)cells;
            Vector3 p = Vector3Add(center,
                Vector3Add(Vector3Scale(u, fx * half),
                           Vector3Scale(v, fz * half)));
            if (conform) p.y += Rune_SampleGrid(fx, fz);
            s_runeVerts[j * (cells + 1) + i] = Vector3Add(p, lift);
        }
    }
    return cells;
}

static void Rune_SubmitSurface(Vector3 n, int cells)
{
    float step = 1.0f / (float)cells;
    int stride = cells + 1;

    rlColor4ub(255, 255, 255, 255);
    for (int j = 0; j < cells; j++)
    {
        float t0 = step * (float)j;
        float t1 = t0 + step;
        for (int i = 0; i < cells; i++)
        {
            float s0 = step * (float)i;
            float s1 = s0 + step;
            Vector3 a = s_runeVerts[j * stride + i];
            Vector3 b = s_runeVerts[j * stride + i + 1];
            Vector3 c = s_runeVerts[(j + 1) * stride + i + 1];
            Vector3 d = s_runeVerts[(j + 1) * stride + i];

            rlNormal3f(n.x, n.y, n.z); rlTexCoord2f(s0, t0); rlVertex3f(a.x, a.y, a.z);
            rlNormal3f(n.x, n.y, n.z); rlTexCoord2f(s1, t0); rlVertex3f(b.x, b.y, b.z);
            rlNormal3f(n.x, n.y, n.z); rlTexCoord2f(s1, t1); rlVertex3f(c.x, c.y, c.z);
            rlNormal3f(n.x, n.y, n.z); rlTexCoord2f(s0, t1); rlVertex3f(d.x, d.y, d.z);
        }
    }
}

static void Rune_SetUniforms(const RuneVariantDef *def,
                             VFX_RuneCircleVariant variant,
                             float timeWrapped, float spin,
                             float reveal, float dissolve,
                             float erosion, float cracks, float stone,
                             float glowGain, float passMode, float layerMode,
                             float maxBandR, float tiltNorm, float liftH,
                             float outerFade, Vector3 camLocal)
{
    float hot[4]  = { def->hot[0],  def->hot[1],  def->hot[2],  1.0f };
    float mid[4]  = { def->mid[0],  def->mid[1],  def->mid[2],  1.0f };
    float deep[4] = { def->deep[0], def->deep[1], def->deep[2], 1.0f };
    float life[4] = { timeWrapped, spin, reveal, dissolve };
    float surf[4] = { erosion, cracks, stone, glowGain };
    float mode[4] = { passMode, layerMode, (float)variant, maxBandR };
    float view[4] = { RUNE_QUAD_EXT, tiltNorm, liftH, outerFade };
    float cam[4]  = { camLocal.x, camLocal.y, camLocal.z, 1.0f };

    SetShaderValue(s_runeFx.shader, s_runeFx.colHot,     hot,         SHADER_UNIFORM_VEC4);
    SetShaderValue(s_runeFx.shader, s_runeFx.colMid,     mid,         SHADER_UNIFORM_VEC4);
    SetShaderValue(s_runeFx.shader, s_runeFx.colDeep,    deep,        SHADER_UNIFORM_VEC4);
    SetShaderValue(s_runeFx.shader, s_runeFx.elemParams, def->params, SHADER_UNIFORM_VEC4);
    SetShaderValue(s_runeFx.shader, s_runeFx.life,       life,        SHADER_UNIFORM_VEC4);
    SetShaderValue(s_runeFx.shader, s_runeFx.surface,    surf,        SHADER_UNIFORM_VEC4);
    SetShaderValue(s_runeFx.shader, s_runeFx.mode,       mode,        SHADER_UNIFORM_VEC4);
    SetShaderValue(s_runeFx.shader, s_runeFx.view,       view,        SHADER_UNIFORM_VEC4);
    SetShaderValue(s_runeFx.shader, s_runeFx.camLocal,   cam,         SHADER_UNIFORM_VEC4);
}

// ── 3-Kind Velocity-Aligned 3D Streaking Sparks (port of WebGL2 sparks.vs) ──
#define RUNE_EMBER_COUNT 540

static void Rune_SubmitEmbers(Vector3 center, Vector3 u, Vector3 v, Vector3 n,
                              Vector3 camPos, const RuneVariantDef *def,
                              float radius, float timeWrapped, float spin,
                              float reveal, float dissolve, float emberRatio)
{
    int count = (int)((float)RUNE_EMBER_COUNT * Rune_Clamp01(emberRatio));
    if (count <= 0) return;
    if (count > RUNE_EMBER_COUNT) count = RUNE_EMBER_COUNT;

    float burst = sinf(Rune_Clamp01(dissolve) * RUNE_PI);
    float summonBurst = sinf(Rune_Clamp01(reveal) * RUNE_PI);
    float summonMix = 1.0f - Rune_Smoothstep(0.76f, 1.0f, reveal);

    // Precompute the 3 per-kind powers once outside the spark loop.
    float pow0 = 0.52f * Rune_Smoothstep(0.65f, 1.0f, reveal) * (1.0f - Rune_Smoothstep(0.12f, 0.65f, dissolve))
               + Rune_Smoothstep(0.03f, 0.16f, reveal) * summonMix * (0.75f + 0.55f * summonBurst)
               + burst * 0.85f;
    float pow1 = (0.52f * Rune_Smoothstep(0.10f, 0.72f, reveal) + 0.35f * summonBurst)
                 * (1.0f - Rune_Smoothstep(0.76f, 1.0f, dissolve))
               + burst * 1.70f;
    float pow2 = 0.18f * Rune_Smoothstep(0.18f, 0.82f, reveal) * (1.0f - dissolve)
               + burst * 0.70f;

    float rFront = 0.05f + (0.99f - 0.05f) * powf(Rune_Clamp01(reveal), 0.88f);
    float maxWakeR = 0.18f + (1.02f - 0.18f) * powf(Rune_Clamp01(reveal), 0.88f);
    float waveSpeed = def->params[1];
    float buoyancy  = def->params[2];
    float gravSignZ = (n.y > 0.7f) ? -1.0f : -0.45f;
    float gravSignV = (n.y > 0.7f) ?  0.0f : -0.89f;
    float gLen = sqrtf(gravSignZ * gravSignZ + gravSignV * gravSignV);
    float gV = gravSignV / gLen;
    float gZ = gravSignZ / gLen;
    float upV = -gV;
    float upZ = -gZ;
    float revPow = powf(Rune_Clamp01(dissolve), 0.72f);

    rlBegin(RL_QUADS);
    for (int id = 0; id < count; id++)
    {
        int slot = id % 10;
        int kind = (slot < 6) ? 0 : ((slot < 9) ? 1 : 2);
        float power = (kind == 0) ? pow0 : ((kind == 1) ? pow1 : pow2);
        if (power <= 0.001f) continue;

        uint32_t base = Rune_Pcg((uint32_t)id * 2654435761u);
        float rate = 0.58f + (1.42f - 0.58f) * Rune_Rnd(&base);
        float phase = Rune_Rnd(&base);
        float cyc = timeWrapped * rate + phase;
        float cycFloor = floorf(cyc);
        float a01 = cyc - cycFloor;
        float age = a01 / rate;
        uint32_t s = Rune_Pcg((uint32_t)id + (uint32_t)fmodf(cycFloor, 4096.0f) * 7919u);
        uint32_t s2 = Rune_Pcg(s + 5u);

        float a = Rune_Rnd(&s) * RUNE_TAU;
        float lx, ly, lz, vx, vy, vz;

        if (kind == 0)
        {
            float summonRad = rFront + (Rune_Rnd(&s) - 0.55f) * 0.24f;
            if (summonRad < 0.04f) summonRad = 0.04f;
            else if (summonRad > 1.02f) summonRad = 1.02f;

            float idleRad = 0.976f;
            if (Rune_Rnd(&s) < 0.28f)
            {
                float kNode = floorf(Rune_Rnd(&s) * def->nodeCount);
                float ak = def->nodeBaseAng + kNode * (RUNE_TAU / def->nodeCount) + spin * def->nodeSpin;
                idleRad = 0.65f;
                float nodeA = ak + (Rune_Rnd(&s) - 0.5f) * 0.18f;
                a = nodeA + (a - nodeA) * summonMix;
            }
            float rad0 = idleRad + (summonRad - idleRad) * summonMix;

            float omegaIdle = 0.32f + 0.95f * Rune_Rnd(&s);
            float omegaSum  = (Rune_Rnd(&s) - 0.35f) * 0.55f;
            float omega = omegaIdle + (omegaSum - omegaIdle) * summonMix;

            float rOut = Rune_Rnd(&s);
            float outIdle = 0.02f + 0.26f * rOut * rOut;
            float outSum  = 0.04f + 0.14f * Rune_Rnd(&s);
            float outward = outIdle + (outSum - outIdle) * summonMix;

            float liftBase = -0.15f + (0.12f - (-0.15f)) * summonMix;
            float lift = (liftBase + Rune_Rnd(&s) * 0.85f) * 0.40f * buoyancy;

            float eDrag = expf(-1.55f * age);
            float drag = (1.0f - eDrag) / 1.55f;
            float an = a + omega * drag;
            float rCur = rad0 + outward * drag;
            float rx = cosf(an), ry = sinf(an);
            float tx = -ry, ty = rx;

            lx = rx * rCur;
            ly = ry * rCur + gV * 0.095f * age * age;
            lz = fabsf(lift * drag + gZ * 0.095f * age * age);

            vx = (rx * outward + tx * (omega * rCur)) * eDrag;
            vy = (ry * outward + ty * (omega * rCur)) * eDrag + gV * 0.19f * age;
            vz = lift * eDrag + gZ * 0.19f * age;
        }
        else
        {
            float rad;
            if (dissolve > 0.02f)
            {
                rad = (1.02f + (0.08f - 1.02f) * revPow) + (Rune_Rnd(&s) - 0.5f) * 0.28f;
            }
            else
            {
                float uR = sqrtf(Rune_Rnd(&s));
                rad = 0.06f + (maxWakeR - 0.06f) * uR;
            }
            if (rad < 0.04f) rad = 0.04f;
            else if (rad > 1.05f) rad = 1.05f;

            float bx = cosf(a) * rad;
            float by = sinf(a) * rad;
            float ph = Rune_Rnd(&s) * RUNE_TAU;
            float wx = 3.1f * waveSpeed, wy = 2.3f * waveSpeed, wz = 1.7f * waveSpeed;
            float sx = sinf(age * wx + ph), cx = cosf(age * wx + ph);
            float sy = cosf(age * wy + ph), cy = -sinf(age * wy + ph);
            float sz = sinf(age * wz + ph), cz = cosf(age * wz + ph);
            float wobAmp = (kind == 1) ? 0.028f : 0.048f;

            float wobX = sx * wobAmp * age;
            float wobY = sy * wobAmp * age;
            float wobZ = sz * wobAmp * age;
            float dwX  = (sx + age * wx * cx) * wobAmp;
            float dwY  = (sy + age * wy * cy) * wobAmp;
            float dwZ  = (sz + age * wz * cz) * wobAmp;

            if (kind == 1)
            {
                float climb = (0.09f + 0.25f * Rune_Rnd(&s)) * buoyancy * (1.0f + dissolve * 1.65f);
                lx = bx + wobX;
                ly = by + upV * age * climb + wobY;
                lz = 0.01f + upZ * age * climb + wobZ;
                vx = dwX;
                vy = upV * climb + dwY;
                vz = upZ * climb + dwZ;
            }
            else
            {
                lx = bx + wobX;
                ly = by + gV * age * 0.065f + wobY;
                lz = fabsf(0.01f + gZ * age * 0.065f + wobZ);
                vx = dwX;
                vy = gV * 0.065f + dwY;
                vz = gZ * 0.065f + dwZ;
            }
        }

        float fade = Rune_Smoothstep(0.0f, 0.05f, a01) * (1.0f - Rune_Smoothstep(0.64f, 1.0f, a01));
        if (fade <= 0.005f) continue;

        float twinkle = 0.72f + 0.28f * sinf(timeWrapped * 22.0f + phase * 60.0f);
        float trail = (kind == 0) ? 0.050f : ((kind == 1) ? 0.034f : 0.012f);
        float size  = (kind == 0) ? 0.0046f : ((kind == 1) ? 0.0052f : 0.0074f);
        size *= 0.5f + Rune_Rnd(&s2);

        // Convert local seal pos/vel into world space.
        Vector3 head = {
            center.x + (u.x * lx + v.x * ly + n.x * lz) * radius,
            center.y + (u.y * lx + v.y * ly + n.y * lz) * radius,
            center.z + (u.z * lx + v.z * ly + n.z * lz) * radius,
        };
        head.x += n.x * RUNE_Y_LIFT;
        head.y += n.y * RUNE_Y_LIFT;
        head.z += n.z * RUNE_Y_LIFT;

        Vector3 wVel = {
            (u.x * vx + v.x * vy + n.x * vz) * radius,
            (u.y * vx + v.y * vy + n.y * vz) * radius,
            (u.z * vx + v.z * vy + n.z * vz) * radius,
        };
        Vector3 tail = {
            head.x - wVel.x * trail,
            head.y - wVel.y * trail,
            head.z - wVel.z * trail,
        };

        // Camera-facing streak ribbon with angular minimum-width floor.
        Vector3 toCam = Vector3Subtract(camPos, head);
        float dist = Vector3Length(toCam);
        Vector3 viewDir = (dist > 1e-4f) ? Vector3Scale(toCam, 1.0f / dist) : n;

        Vector3 seg = Vector3Subtract(head, tail);
        float segProj = Vector3DotProduct(seg, viewDir);
        Vector3 segPerp = Vector3Subtract(seg, Vector3Scale(viewDir, segProj));
        float segLen = Vector3Length(segPerp);
        Vector3 tg = (segLen > 1e-5f) ? Vector3Scale(segPerp, 1.0f / segLen) : u;
        Vector3 nm = Vector3Normalize(Vector3CrossProduct(viewDir, tg));

        float rawW = size * radius;
        float minW = dist * 0.0028f;
        if (minW < 0.0022f * radius) minW = 0.0022f * radius;
        float cover = Rune_Clamp01(rawW / minW);
        if (cover < 0.35f) cover = 0.35f;
        float w = rawW > minW ? rawW : minW;

        float fp = fade * power * cover / 2.6f;
        if (fp > 1.0f) fp = 1.0f;
        if (fp < 0.004f) continue;

        uint8_t rByte = (uint8_t)(Rune_Clamp01(a01) * 255.0f + 0.5f);
        uint8_t gByte = (uint8_t)(kind * 127.0f + 0.5f);
        uint8_t bByte = (uint8_t)(Rune_Clamp01(twinkle) * 255.0f + 0.5f);
        uint8_t aByte = (uint8_t)(fp * 255.0f + 0.5f);
        rlColor4ub(rByte, gByte, bByte, aByte);

        Vector3 pTail = Vector3Subtract(tail, Vector3Scale(tg, w));
        Vector3 pHead = Vector3Add(head, Vector3Scale(tg, w));
        Vector3 side  = Vector3Scale(nm, w);

        Vector3 p0 = Vector3Subtract(pTail, side);
        Vector3 p1 = Vector3Subtract(pHead, side);
        Vector3 p2 = Vector3Add(pHead, side);
        Vector3 p3 = Vector3Add(pTail, side);

        rlNormal3f(n.x, n.y, n.z); rlTexCoord2f(-1.0f, -1.0f); rlVertex3f(p0.x, p0.y, p0.z);
        rlNormal3f(n.x, n.y, n.z); rlTexCoord2f( 1.0f, -1.0f); rlVertex3f(p1.x, p1.y, p1.z);
        rlNormal3f(n.x, n.y, n.z); rlTexCoord2f( 1.0f,  1.0f); rlVertex3f(p2.x, p2.y, p2.z);
        rlNormal3f(n.x, n.y, n.z); rlTexCoord2f(-1.0f,  1.0f); rlVertex3f(p3.x, p3.y, p3.z);
    }
    rlEnd();
}

// ── Public Entry Points ─────────────────────────────────────────────────────
void VFX_ComposeRuneCircleVariant(Vector3 center, Vector3 normal,
                                  VFX_RuneCircleVariant variant,
                                  float radius, float t01, int ringCount)
{
    Rune_InitShared();
    Rune_InitShader();
    if (!Rune_HasShader()) return;

    if ((int)variant < 0 || (int)variant >= VFX_RUNE_VARIANT_COUNT)
        variant = VFX_RUNE_PHAN_THIEN;

    Rune_EnsureNoiseTex();
    if (s_runeNoiseTex.id == 0) return;

    if (radius <= 0.0f) radius = 1.0f;
    if (t01 < 0.0f) t01 = 0.0f;
    if (t01 > 1.0f) t01 = 1.0f;
    if (ringCount < 1) ringCount = 1;
    if (ringCount > 4) ringCount = 4;

    // Lifecycle mapping:
    //   0.00..0.28: organic core->rim percolation summon
    //   0.28..0.76: full living counter-rotating seal
    //   0.76..1.00: organic rim->core radial-weighted dissolve + spark burst
    float reveal = 1.0f;
    float dissolve = 0.0f;
    if (t01 < 0.28f)
    {
        reveal = t01 / 0.28f;
    }
    else if (t01 > 0.76f)
    {
        dissolve = (t01 - 0.76f) / 0.24f;
    }
    if (reveal <= 0.001f && dissolve <= 0.0f && s_runeStone <= 0.001f) return;
    if (dissolve >= 0.999f && s_runeStone <= 0.001f) return;

    const RuneVariantDef *def = &s_runeDefs[variant];
    Vector3 u, v;
    Rune_PlaneBasis(normal, &u, &v);
    Vector3 n = Vector3Normalize(normal);

    // Recover world-space camera position from active view matrix (ENGINE_LANDMINES 28).
    Matrix view = rlGetMatrixTransform();
    Matrix invView = MatrixInvert(view);
    Vector3 camPos = Vector3Transform((Vector3){ 0.0f, 0.0f, 0.0f }, invView);
    Vector3 relCam = Vector3Subtract(camPos, center);
    float camDist = Vector3Length(relCam);
    Vector3 camDir = (camDist > 1e-4f) ? Vector3Scale(relCam, 1.0f / camDist) : n;
    float tiltNorm = Rune_Clamp01(1.0f - fabsf(Vector3DotProduct(camDir, n)));
    Vector3 camLocal = {
        Vector3DotProduct(relCam, u) / radius,
        Vector3DotProduct(relCam, v) / radius,
        Vector3DotProduct(relCam, n) / radius,
    };

    double time = (double)TimeFX_Elapsed();
    float timeWrapped = (float)fmod(time, 500.0);
    float wakeMul = 0.18f + 0.82f * (reveal * reveal * (3.0f - 2.0f * reveal));
    float fadeMul = 1.0f - 0.65f * dissolve;
    float spin = Rune_WrapTau(time * (double)s_runeSpin * (double)wakeMul * (double)fadeMul);

    // ringCount == 1 keeps core + inner script + pentagram; >= 2 shows all 6 bands.
    float maxBandR = (ringCount <= 1) ? 0.736f : 1.055f;
    float erosion  = Rune_Clamp01(s_runeErosion);
    float cracks   = Rune_Clamp01(s_runeCracks);
    float stone    = Rune_Clamp01(s_runeStone);
    float liftH    = 0.024f * (s_runeParallax > 0.0f ? s_runeParallax : 0.0f);
    float glowBase = s_runeGlow * (0.78f + 0.08f * (float)ringCount);
    float outerFade = (t01 < 0.015f) ? (t01 / 0.015f) : 1.0f;
    if (stone > 0.5f && t01 < 0.015f) outerFade = 1.0f;

    s_runeCells = Rune_BuildSurface(center, u, v, n, radius);

    // ── Pass 0: BODY (BLEND_ALPHA) — stone slab + crisp pigment ink ─────────
    {
        VFXRenderScope scope = VFXRender_BeginDraw(
            VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, false);

        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDrawRenderBatchActive();

        SkillManager_BeginShader(s_runeFx.shader);
        Rune_SetUniforms(def, variant, timeWrapped, spin, reveal, dissolve,
                         erosion, cracks, stone, glowBase,
                         0.0f, 0.0f, maxBandR, tiltNorm, liftH, outerFade, camLocal);
        rlSetTexture(s_runeNoiseTex.id);
        rlBegin(RL_QUADS);
        Rune_SubmitSurface(n, s_runeCells);
        rlEnd();
        rlDrawRenderBatchActive();

        rlSetTexture(0);
        SkillManager_EndShader();
        rlEnableBackfaceCulling();
        rlDrawRenderBatchActive();
        VFXRender_EndDraw(&scope);
    }

    // ── Pass 1: EMISSION (BLEND_ALPHA_PREMULTIPLY) — HDR disc + 3D sparks ───
    {
        VFXRenderScope scope = VFXRender_BeginDraw(
            VFX_RENDER_PASS_EMISSION, VFX_SURFACE_PREMULTIPLIED, false);

        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDrawRenderBatchActive();

        SkillManager_BeginShader(s_runeFx.shader);

        // Draw 1: 6-band analytic SDF HDR glow, ignition front, burn edge & 3D aura
        Rune_SetUniforms(def, variant, timeWrapped, spin, reveal, dissolve,
                         erosion, cracks, stone, glowBase,
                         1.0f, 0.0f, maxBandR, tiltNorm, liftH, outerFade, camLocal);
        rlSetTexture(s_runeNoiseTex.id);
        rlBegin(RL_QUADS);
        Rune_SubmitSurface(n, s_runeCells);
        rlEnd();
        rlDrawRenderBatchActive();

        // Draw 2: 3-kind velocity-aligned HDR spark streaks (1 batched draw)
        if (s_runeEmbers > 0.01f)
        {
            Rune_SetUniforms(def, variant, timeWrapped, spin, reveal, dissolve,
                             erosion, cracks, stone, glowBase,
                             1.0f, 2.0f, maxBandR, tiltNorm, liftH, outerFade, camLocal);
            rlSetTexture(0);
            Rune_SubmitEmbers(center, u, v, n, camPos, def, radius,
                              timeWrapped, spin, reveal, dissolve, s_runeEmbers);
            rlDrawRenderBatchActive();
        }

        rlSetTexture(0);
        SkillManager_EndShader();
        rlEnableBackfaceCulling();
        rlDrawRenderBatchActive();
        VFXRender_EndDraw(&scope);
    }
}

// ── Live Inspector Config (Sandbox NEW FX Parameters Panel) ──────────────────
static VFX_RuneCircleConfig s_runeLiveConfig = {
    .variant   = VFX_RUNE_PHAN_THIEN,
    .posture   = VFX_RUNE_POSTURE_GROUND,
    .radius    = 2.2f,
    .spinSpeed = 1.0f,
    .glow      = 1.0f,
    .embers    = 1.0f,
    .parallax  = 1.0f,
    .erosion   = 0.64f,
    .cracks    = 0.58f,
    .stone     = 0.0f,
};

VFX_RuneCircleConfig *VFX_RuneCircle_GetLiveConfig(void)
{
    return &s_runeLiveConfig;
}

int VFX_RuneCircle_GetParams(VFX_RuneCircleConfig *cfg, VFX_ParamDef *out, int maxOut)
{
    if (!cfg || !out || maxOut <= 0) return 0;
    static const char * const s_variantNames[VFX_RUNE_VARIANT_COUNT] = {
        "PHAN THIEN", "BAT QUAI", "TRU TIEN", "HUYET SAT", "U MINH", "TINH TU"
    };
    static const char * const s_postureNames[VFX_RUNE_POSTURE_COUNT] = {
        "Ground", "Standing Portal"
    };
    int n = 0;
    if (n < maxOut) out[n++] = (VFX_ParamDef){
        .name = "Variant", .group = "Seal", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->variant, .minInt = 0, .maxInt = VFX_RUNE_VARIANT_COUNT - 1,
        .enumNames = s_variantNames, .enumCount = VFX_RUNE_VARIANT_COUNT
    };
    if (n < maxOut) out[n++] = (VFX_ParamDef){
        .name = "Posture", .group = "Seal", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->posture, .minInt = 0, .maxInt = VFX_RUNE_POSTURE_COUNT - 1,
        .enumNames = s_postureNames, .enumCount = VFX_RUNE_POSTURE_COUNT
    };
    if (n < maxOut) out[n++] = (VFX_ParamDef){
        .name = "Radius", .group = "Seal", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->radius, .minFloat = 0.6f, .maxFloat = 4.5f, .stepFloat = 0.2f
    };
    if (n < maxOut) out[n++] = (VFX_ParamDef){
        .name = "Spin Speed", .group = "Tune", .type = VFX_PARAM_FLOAT,
        .valPtr = &s_runeSpin, .minFloat = 0.0f, .maxFloat = 3.0f, .stepFloat = 0.1f
    };
    if (n < maxOut) out[n++] = (VFX_ParamDef){
        .name = "Glow", .group = "Tune", .type = VFX_PARAM_FLOAT,
        .valPtr = &s_runeGlow, .minFloat = 0.4f, .maxFloat = 2.0f, .stepFloat = 0.05f
    };
    if (n < maxOut) out[n++] = (VFX_ParamDef){
        .name = "Embers", .group = "Tune", .type = VFX_PARAM_FLOAT,
        .valPtr = &s_runeEmbers, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f
    };
    if (n < maxOut) out[n++] = (VFX_ParamDef){
        .name = "Parallax 3D", .group = "Tune", .type = VFX_PARAM_FLOAT,
        .valPtr = &s_runeParallax, .minFloat = 0.0f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < maxOut) out[n++] = (VFX_ParamDef){
        .name = "Erosion", .group = "Surface", .type = VFX_PARAM_FLOAT,
        .valPtr = &s_runeErosion, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f
    };
    if (n < maxOut) out[n++] = (VFX_ParamDef){
        .name = "Cracks", .group = "Surface", .type = VFX_PARAM_FLOAT,
        .valPtr = &s_runeCracks, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f
    };
    if (n < maxOut) out[n++] = (VFX_ParamDef){
        .name = "Stone Slab", .group = "Surface", .type = VFX_PARAM_FLOAT,
        .valPtr = &s_runeStone, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.1f
    };
    return n;
}

void VFX_ComposeRuneCircle(Vector3 center, Vector3 normal, VC_MaterialId mat,
                           float radius, float t01, int ringCount)
{
    VFX_ComposeRuneCircleVariant(center, normal,
                                 VFX_RuneCircle_VariantForMaterial(mat),
                                 radius, t01, ringCount);
}
