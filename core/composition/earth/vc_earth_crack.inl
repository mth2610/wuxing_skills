// ============================================================================
// vc_earth_crack.inl — True Terrain-Deforming Surface Crack System (Hệ Thổ)
//
// Dynamic Geological Ground Fracture & Deformation System:
// A true terrain-deforming ground crack system physically splitting the earth.
//
// 1. True Terrain Deformation (Biến đổi địa hình thực sự qua MapManager):
//    - Directly deforms the actual ground height via MapManager_SetGroundDisplacementHook.
//    - Any map surface (including the arena floor mesh in default_arena) queries
//      MapManager_GetGroundHeightAt and physically splits open:
//      * Deep chasm depression (ΔY < 0, dropping -0.3m to -0.8m).
//      * Uplifted fractured shoulders/horsts (ΔY > 0, heaving +0.1m to +0.2m).
//    - Characters, enemies, dummies, and props physically step down into the crevice.
//    - ZERO overlay decals, ZERO fake floating quads.
//
// 2. Pure Crack Focus (Theo yêu cầu):
//    - NO decals, NO dust particles, NO debris shards, NO camera shake.
//    - Purely the physical ground fracture tearing open and subterranean Qi glow.
//
// 3. Two Generalized Spreading Modes:
//    - Mode 0: Radial Point Spreading (Vết nứt lan tại 1 điểm):
//      Radial fault lines tear outward in 360° from an epicenter.
//    - Mode 1: Path Spreading (Vết nứt lan từ điểm A tới điểm B theo path C):
//      Continuous tectonic fault line tearing along user-defined path waypoints C.
// ============================================================================

#ifndef VC_EARTH_CRACK_INL
#define VC_EARTH_CRACK_INL

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "core/composition/visual_composer.h"
#include "core/composition/common/vc_params.h"
#include "core/vfx_render.h"
#include "maps/map_manager.h"
#include "core/wind/wind_system.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

#define VC_EARTH_CRACK_MAX_INSTANCES  32
#define VC_EARTH_CRACK_MAX_SEGMENTS   96
#define VC_EARTH_CRACK_FIELD_SLOTS    8
#define VC_EARTH_CRACK_FIELD_RES      512
#define VC_EARTH_CRACK_NOISE_RES      512
#define VC_EARTH_CRACK_MAX_BAKE_SEGS  512
#define VC_EARTH_CRACK_MAX_PARTS      512

// ── 2D Fracture Segment (Coarse Physics / Displacement & Wind) ──────────────

typedef struct {
    Vector2 a;             // Start point (XZ)
    Vector2 b;             // End point (XZ)
    Vector2 dir;           // Normalized unit vector a->b
    Vector2 normal;        // Perpendicular unit vector (-dir.y, dir.x)
    Vector2 normalA;       // Joint-smoothed normal at start point A
    Vector2 normalB;       // Joint-smoothed normal at end point B
    float   length;        // Metric length of segment
    float   invLengthSq;   // 1.0f / (length * length) for division-free projection
    float   startArcDist;  // Arc length from crack origin to segment start
    float   halfWidthA;    // Local fissure half-width at start
    float   halfWidthB;    // Local fissure half-width at end
    float   depthA;        // Local fissure depth at start
    float   depthB;        // Local fissure depth at end
    float   maxRadius;     // Influence radius: fmaxf(halfWidthA, halfWidthB) * 1.35f
    float   minX, maxX;    // Tight 2D AABB
    float   minZ, maxZ;
} EarthCrackSegment;

// Fine SDF segment baked into the per-slot 512x512 distance-field texture
typedef struct {
    float x0, z0, x1, z1;  // World XZ endpoints
    float w0, w1;          // Local half-width (meters)
    float t0, t1;          // Normalized arrival time [0..1]
    float plate;           // Per-segment rock plate tilt [0..1]
} EarthCrackBakeSeg;

// Deterministic surface particle spawned along the exact fracture web
typedef struct {
    float x, z;            // World XZ spawn position
    float spawnTime;       // Seconds after cast when particle activates
    float seed;            // Deterministic random seed [0..1]
    unsigned char kind;    // 0 = rock chip, 1 = dust puff, 2 = ember spark
    unsigned char pad[3];
} EarthCrackParticle;

typedef struct {
    bool                 active;
    int                  id;
    VFX_EarthCrackConfig config;
    float                timer;
    float                windTimer;
    float                progress;             // Normalized propagation [0..1]
    float                activeFrontDist;      // Current metric front reach (meters)
    float                totalLength;          // Total path or radius length (meters)

    float                minX, maxX;           // Global instance AABB
    float                minZ, maxZ;

    // Baked SDF parallax-field metadata (-1 = fallback ribbon renderer)
    int                  fieldSlot;
    bool                 fieldDirty;
    float                fieldCenterX;
    float                fieldCenterZ;
    float                fieldHalfSpan;
    float                fieldPad;
    float                fieldMaxHalfW;
    float                fieldScale;
    int                  bakeSegCount;
    int                  particleCount;

    int                  segmentCount;
    EarthCrackSegment    segments[VC_EARTH_CRACK_MAX_SEGMENTS];
} VC_EarthCrackInstance;

// Static GPU field-slot pool (zero heap allocations)
typedef struct {
    int               ownerId;
    Texture2D         tex;
    bool              texReady;
    EarthCrackBakeSeg segs[VC_EARTH_CRACK_MAX_BAKE_SEGS];
    int               segCount;
    EarthCrackParticle parts[VC_EARTH_CRACK_MAX_PARTS];
    int               partCount;
} EarthCrackFieldSlot;

typedef struct {
    bool      tried;
    Shader    shader;
    int       locCrackField;
    int       locRockNoise;
    int       locFieldParams;
    int       locTiming;
    int       locCamR;
    int       locCamU;
    int       locCamF;
    int       locSunDir;
    int       locBaseColor;
    int       locRockColor;
    int       locHotColor;
    int       locCoreColor;
    int       locStyleParams;
    int       locPassParams;
    int       locShockOrigin;
} EarthCrackFieldShader;

typedef struct {
    bool   tried;
    Shader shader;
    int    locPartKind;
    int    locGlowStrength;
    int    locHotColor;
    int    locCoreColor;
} EarthCrackPartShader;

static VC_EarthCrackInstance s_earthCrackInstances[VC_EARTH_CRACK_MAX_INSTANCES];
static EarthCrackFieldSlot   s_earthCrackFields[VC_EARTH_CRACK_FIELD_SLOTS];
static Texture2D             s_earthCrackNoiseTex = { 0 };
static bool                  s_earthCrackNoiseReady = false;
static bool                  s_earthCrackGpuInit = false;
static EarthCrackFieldShader s_ecFieldSh = { 0 };
static EarthCrackPartShader  s_ecPartSh = { 0 };
// Shared static bake scratch buffers (reused on spawn upload, zero malloc)
static unsigned char         s_ecNoiseRgba[VC_EARTH_CRACK_NOISE_RES * VC_EARTH_CRACK_NOISE_RES * 4];
static unsigned char         s_ecBakeRgba[VC_EARTH_CRACK_FIELD_RES * VC_EARTH_CRACK_FIELD_RES * 4];
static float                 s_ecBakeDepth[VC_EARTH_CRACK_FIELD_RES * VC_EARTH_CRACK_FIELD_RES];

static VFX_EarthCrackConfig  s_liveEarthCrackConfig;
static bool                  s_earthCrackInit = false;
static int                   s_earthCrackNextId = 1;
static int                   s_activeEarthCrackCount = 0;

// ── Math & Easing Helpers ───────────────────────────────────────────────────

static inline float EarthCrack_EaseOutCubic(float t)
{
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

static inline unsigned int EarthCrack_Hash(unsigned int x)
{
    x = ((x >> 16) ^ x) * 0x45d9f3b;
    x = ((x >> 16) ^ x) * 0x45d9f3b;
    x = (x >> 16) ^ x;
    return x;
}

static inline float EarthCrack_Noise2(int ix, int iz, int seed)
{
    unsigned int h = EarthCrack_Hash((unsigned int)ix * 73856093u ^
                                     (unsigned int)iz * 19349663u ^
                                     (unsigned int)seed * 83492791u);
    return ((float)(h & 0xFFFFu) / 65535.0f) * 2.0f - 1.0f;
}

// Continuous 1D value noise over arc length, keyed on (arc, endpoint XZ) so
// consecutive segments sharing an endpoint get the SAME width/depth modulation
// at the joint — bulges and necks along the fissure with no joint steps.
// Baked into segments at spawn: zero per-frame cost.
static inline float EarthCrack_ValueNoise1D(float x, int seed)
{
    int i = (int)floorf(x);
    float f = x - (float)i;
    float u = f * f * (3.0f - 2.0f * f);
    float h0 = EarthCrack_Noise2(i, 777, seed) * 0.5f + 0.5f;
    float h1 = EarthCrack_Noise2(i + 1, 777, seed) * 0.5f + 0.5f;
    return h0 + (h1 - h0) * u;
}

static inline float EarthCrack_Rand01(unsigned int *state)
{
    unsigned int x = *state;
    x = x * 1664525u + 1013904223u;
    *state = x;
    return (float)(EarthCrack_Hash(x) & 0xFFFFu) / 65535.0f;
}

static inline float EarthCrack_PartHash(float seed, float n)
{
    unsigned int a = (unsigned int)(seed * 65535.0f + 0.5f);
    unsigned int b = (unsigned int)(n * 131.0f + 17.0f);
    return (float)(EarthCrack_Hash(a * 747796405u ^ b * 2891336453u) & 0xFFFFu) / 65535.0f;
}

static inline Vector3 EarthCrack_ToLinearVec3(Color c)
{
    return (Vector3){
        powf((float)c.r / 255.0f, 2.2f),
        powf((float)c.g / 255.0f, 2.2f),
        powf((float)c.b / 255.0f, 2.2f)
    };
}

// ── Tileable Procedural Rock Noise (512x512 RGBA8, baked once) ──────────────
// R: 5-octave periodic FBM, G: shifted FBM, B: warped Voronoi edge (b - a),
// A: high-frequency periodic micro-grit. Matches the WebGL2 reference exactly.
static inline float EarthCrack_TileHash(int ix, int iy, int period, int salt)
{
    int wx = ((ix % period) + period) % period;
    int wy = ((iy % period) + period) % period;
    unsigned int h = EarthCrack_Hash((unsigned int)wx * 73856093u ^
                                     (unsigned int)wy * 19349663u ^
                                     (unsigned int)salt * 83492791u);
    return (float)(h & 0xFFFFu) / 65535.0f;
}

static inline float EarthCrack_TileNoise(float u, float v, int period, int salt)
{
    float px = u * (float)period;
    float py = v * (float)period;
    int ix = (int)floorf(px);
    int iy = (int)floorf(py);
    float fx = px - (float)ix;
    float fy = py - (float)iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    float n00 = EarthCrack_TileHash(ix,     iy,     period, salt);
    float n10 = EarthCrack_TileHash(ix + 1, iy,     period, salt);
    float n01 = EarthCrack_TileHash(ix,     iy + 1, period, salt);
    float n11 = EarthCrack_TileHash(ix + 1, iy + 1, period, salt);
    float nx0 = n00 + (n10 - n00) * fx;
    float nx1 = n01 + (n11 - n01) * fx;
    return nx0 + (nx1 - nx0) * fy;
}

static float EarthCrack_TileFbm(float u, float v, int salt)
{
    float sum = 0.0f;
    float amp = 0.50f;
    int period = 5;
    for (int i = 0; i < 5; i++) {
        sum += amp * EarthCrack_TileNoise(u, v, period, salt + i * 31);
        amp *= 0.52f;
        period *= 2;
    }
    return Clamp(sum, 0.0f, 1.0f);
}

static float EarthCrack_TileVoronoiEdge(float u, float v)
{
    const int n = 14;
    float px = u * (float)n;
    float py = v * (float)n;
    int ix = (int)floorf(px);
    int iy = (int)floorf(py);
    float fx = px - (float)ix;
    float fy = py - (float)iy;
    float a = 8.0f, b = 8.0f;
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            float ox = EarthCrack_TileHash(ix + dx, iy + dy, n, 17);
            float oy = EarthCrack_TileHash(ix + dx, iy + dy, n, 97);
            float rx = (float)dx + ox - fx;
            float ry = (float)dy + oy - fy;
            float d = sqrtf(rx * rx + ry * ry);
            if (d < a) { b = a; a = d; }
            else if (d < b) { b = d; }
        }
    }
    return Clamp(b - a, 0.0f, 1.0f);
}

static void EarthCrack_EnsureGpuResources(void)
{
    s_earthCrackGpuInit = true;

    if (!s_earthCrackNoiseReady) {
        s_earthCrackNoiseReady = true;
        const int res = VC_EARTH_CRACK_NOISE_RES;
        for (int y = 0; y < res; y++) {
            float v = (float)y / (float)res;
            for (int x = 0; x < res; x++) {
                float u = (float)x / (float)res;
                float r = EarthCrack_TileFbm(u, v, 11);
                float g = EarthCrack_TileFbm(u + 0.5f, v + 0.5f, 11);
                float wx = (EarthCrack_TileFbm(u + 0.31f, v + 0.31f, 23) - 0.5f) * 0.06f;
                float wy = (EarthCrack_TileFbm(u + 0.67f, v + 0.67f, 37) - 0.5f) * 0.06f;
                float bv = EarthCrack_TileVoronoiEdge(u + wx, v + wy);
                float a = EarthCrack_TileNoise(u, v, 128, 73);
                int idx = (y * res + x) * 4;
                s_ecNoiseRgba[idx + 0] = (unsigned char)Clamp(r * 255.0f + 0.5f, 0.0f, 255.0f);
                s_ecNoiseRgba[idx + 1] = (unsigned char)Clamp(g * 255.0f + 0.5f, 0.0f, 255.0f);
                s_ecNoiseRgba[idx + 2] = (unsigned char)Clamp(bv * 255.0f + 0.5f, 0.0f, 255.0f);
                s_ecNoiseRgba[idx + 3] = (unsigned char)Clamp(a * 255.0f + 0.5f, 0.0f, 255.0f);
            }
        }
        Image img = {
            .data = s_ecNoiseRgba,
            .width = res,
            .height = res,
            .mipmaps = 1,
            .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
        };
        s_earthCrackNoiseTex = LoadTextureFromImage(img);
        if (s_earthCrackNoiseTex.id != 0) {
            GenTextureMipmaps(&s_earthCrackNoiseTex);
            SetTextureWrap(s_earthCrackNoiseTex, TEXTURE_WRAP_REPEAT);
            SetTextureFilter(s_earthCrackNoiseTex, TEXTURE_FILTER_TRILINEAR);
        }
    }

    if (!s_ecFieldSh.tried) {
        s_ecFieldSh.tried = true;
        Shader sh = ResourceManager_LoadShader("core/shaders/earth_crack_field.vs",
                                               "core/shaders/earth_crack_field.fs");
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
            s_ecFieldSh.shader         = sh;
            s_ecFieldSh.locCrackField  = GetShaderLocation(sh, "texture0");
            s_ecFieldSh.locRockNoise   = GetShaderLocation(sh, "u_rockNoise");
            s_ecFieldSh.locFieldParams = GetShaderLocation(sh, "u_fieldParams");
            s_ecFieldSh.locTiming      = GetShaderLocation(sh, "u_timing");
            s_ecFieldSh.locCamR        = GetShaderLocation(sh, "u_camR");
            s_ecFieldSh.locCamU        = GetShaderLocation(sh, "u_camU");
            s_ecFieldSh.locCamF        = GetShaderLocation(sh, "u_camF");
            s_ecFieldSh.locSunDir      = GetShaderLocation(sh, "u_sunDir");
            s_ecFieldSh.locBaseColor   = GetShaderLocation(sh, "u_baseColor");
            s_ecFieldSh.locRockColor   = GetShaderLocation(sh, "u_rockColor");
            s_ecFieldSh.locHotColor    = GetShaderLocation(sh, "u_hotColor");
            s_ecFieldSh.locCoreColor   = GetShaderLocation(sh, "u_coreColor");
            s_ecFieldSh.locStyleParams = GetShaderLocation(sh, "u_styleParams");
            s_ecFieldSh.locPassParams  = GetShaderLocation(sh, "u_passParams");
            s_ecFieldSh.locShockOrigin = GetShaderLocation(sh, "u_shockOrigin");
        }
    }

    if (!s_ecPartSh.tried) {
        s_ecPartSh.tried = true;
        Shader sh = ResourceManager_LoadShader("core/shaders/earth_crack_particle.vs",
                                               "core/shaders/earth_crack_particle.fs");
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
            s_ecPartSh.shader          = sh;
            s_ecPartSh.locPartKind     = GetShaderLocation(sh, "u_partKind");
            s_ecPartSh.locGlowStrength = GetShaderLocation(sh, "u_glowStrength");
            s_ecPartSh.locHotColor     = GetShaderLocation(sh, "u_hotColor");
            s_ecPartSh.locCoreColor    = GetShaderLocation(sh, "u_coreColor");
        }
    }
}

static void EarthCrack_EnsureFieldTex(int slot)
{
    if (slot < 0 || slot >= VC_EARTH_CRACK_FIELD_SLOTS) return;
    EarthCrackFieldSlot *fs = &s_earthCrackFields[slot];
    if (fs->texReady) return;
    fs->texReady = true;
    const int res = VC_EARTH_CRACK_FIELD_RES;
    memset(s_ecBakeRgba, 0, sizeof(s_ecBakeRgba));
    Image img = {
        .data = s_ecBakeRgba,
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

// Rasterize all fine fracture segments in a field slot into its 512x512 RGBA8
// signed-distance union texture: R=d/pad, G=tArrNorm, B=w/maxHalfW, A=plate.
static void EarthCrack_UploadFieldSlot(VC_EarthCrackInstance *inst)
{
    if (!inst->fieldDirty) return;
    int slot = inst->fieldSlot;
    if (slot < 0 || slot >= VC_EARTH_CRACK_FIELD_SLOTS) {
        inst->fieldDirty = false;
        return;
    }
    EarthCrack_EnsureFieldTex(slot);
    EarthCrackFieldSlot *fs = &s_earthCrackFields[slot];
    if (fs->tex.id == 0) {
        inst->fieldDirty = false;
        return;
    }

    const int res = VC_EARTH_CRACK_FIELD_RES;
    const int total = res * res;
    for (int i = 0; i < total; i++) {
        s_ecBakeDepth[i] = 1e9f;
        int o = i * 4;
        s_ecBakeRgba[o + 0] = 255;
        s_ecBakeRgba[o + 1] = 255;
        s_ecBakeRgba[o + 2] = 0;
        s_ecBakeRgba[o + 3] = 128;
    }

    float cx = inst->fieldCenterX;
    float cz = inst->fieldCenterZ;
    float halfSpan = fmaxf(inst->fieldHalfSpan, 0.5f);
    float invSpan2 = 1.0f / (halfSpan * 2.0f);
    float pad = fmaxf(inst->fieldPad, 0.12f);
    float invPad = 1.0f / pad;
    float maxW = fmaxf(inst->fieldMaxHalfW, 0.04f);
    float invMaxW = 1.0f / maxW;

    for (int s = 0; s < fs->segCount; s++) {
        const EarthCrackBakeSeg *sg = &fs->segs[s];
        float x0 = sg->x0 - cx, z0 = sg->z0 - cz;
        float x1 = sg->x1 - cx, z1 = sg->z1 - cz;
        float bx = x1 - x0, bz = z1 - z0;
        float bLenSq = bx * bx + bz * bz;
        float invBLenSq = (bLenSq > 1e-7f) ? (1.0f / bLenSq) : 0.0f;

        float minX = fminf(x0, x1) - pad;
        float maxX = fmaxf(x0, x1) + pad;
        float minZ = fminf(z0, z1) - pad;
        float maxZ = fmaxf(z0, z1) + pad;

        int ix0 = (int)floorf(((minX * invSpan2) + 0.5f) * (float)res);
        int ix1 = (int)ceilf (((maxX * invSpan2) + 0.5f) * (float)res);
        int iz0 = (int)floorf(((minZ * invSpan2) + 0.5f) * (float)res);
        int iz1 = (int)ceilf (((maxZ * invSpan2) + 0.5f) * (float)res);
        if (ix0 < 0) ix0 = 0;
        if (iz0 < 0) iz0 = 0;
        if (ix1 >= res) ix1 = res - 1;
        if (iz1 >= res) iz1 = res - 1;

        unsigned char plateB = (unsigned char)Clamp(sg->plate * 255.0f + 0.5f, 0.0f, 255.0f);

        for (int iz = iz0; iz <= iz1; iz++) {
            float pz = ((((float)iz + 0.5f) / (float)res) - 0.5f) * (halfSpan * 2.0f);
            float dz0 = pz - z0;
            int row = iz * res;
            for (int ix = ix0; ix <= ix1; ix++) {
                float px = ((((float)ix + 0.5f) / (float)res) - 0.5f) * (halfSpan * 2.0f);
                float dx0 = px - x0;
                float h = (dx0 * bx + dz0 * bz) * invBLenSq;
                if (h < 0.0f) h = 0.0f;
                else if (h > 1.0f) h = 1.0f;
                float rx = dx0 - bx * h;
                float rz = dz0 - bz * h;
                float dSq = rx * rx + rz * rz;
                if (dSq >= pad * pad) continue;
                float d = sqrtf(dSq);
                float w = sg->w0 + (sg->w1 - sg->w0) * h;
                float sdf = d - w;
                int idx = row + ix;
                if (sdf < s_ecBakeDepth[idx]) {
                    s_ecBakeDepth[idx] = sdf;
                    float t = sg->t0 + (sg->t1 - sg->t0) * h;
                    int o = idx * 4;
                    s_ecBakeRgba[o + 0] = (unsigned char)Clamp(d * invPad * 255.0f + 0.5f, 0.0f, 255.0f);
                    s_ecBakeRgba[o + 1] = (unsigned char)Clamp(t * 255.0f + 0.5f, 0.0f, 255.0f);
                    s_ecBakeRgba[o + 2] = (unsigned char)Clamp(w * invMaxW * 255.0f + 0.5f, 0.0f, 255.0f);
                    s_ecBakeRgba[o + 3] = plateB;
                }
            }
        }
    }

    UpdateTexture(fs->tex, s_ecBakeRgba);
    inst->fieldDirty = false;
}

// ── Distance from point P to line segment A->B ──────────────────────────────
static inline float EarthCrack_DistToSegment(Vector2 p, Vector2 a, Vector2 b, float *outT)
{
    Vector2 ab = (Vector2){b.x - a.x, b.y - a.y};
    float lenSq = ab.x * ab.x + ab.y * ab.y;
    if (lenSq < 0.00001f) {
        if (outT) *outT = 0.0f;
        float dx = p.x - a.x;
        float dy = p.y - a.y;
        return sqrtf(dx * dx + dy * dy);
    }

    Vector2 ap = (Vector2){p.x - a.x, p.y - a.y};
    float t = (ap.x * ab.x + ap.y * ab.y) / lenSq;
    t = Clamp(t, 0.0f, 1.0f);
    if (outT) *outT = t;

    Vector2 closest = (Vector2){a.x + t * ab.x, a.y + t * ab.y};
    float dx = p.x - closest.x;
    float dy = p.y - closest.y;
    return sqrtf(dx * dx + dy * dy);
}

// ── Presets & Styles ────────────────────────────────────────────────────────

void VFX_EarthCrack_ApplyStyle(VFX_EarthCrackConfig *cfg, VFX_EarthCrackStyle style)
{
    if (!cfg) return;
    if (style < 0 || style >= VFX_EARTH_CRACK_STYLE_COUNT)
        style = VFX_EARTH_CRACK_STYLE_ANCIENT_EARTH;
    cfg->style = style;

    switch (style) {
        case VFX_EARTH_CRACK_STYLE_ANCIENT_EARTH:
            cfg->soilColor         = (Color){146, 134, 118, 255}; // Weathered dry slate-earth (natural, non-orange)
            cfg->rockColor         = (Color){58, 52, 46, 255};    // Deep fractured stone wall
            cfg->glowColor         = (Color){255, 165, 40, 255};  // Subterranean golden amber Qi
            cfg->leadFrontColor    = (Color){255, 245, 190, 255}; // Searing gold core seam
            cfg->veinGlowIntensity = 0.0f; // Pure physical fracture: vein glow default is 0.0
            cfg->pulseSpeed        = 3.4f;
            break;

        case VFX_EARTH_CRACK_STYLE_MOLTEN_BASALT:
            cfg->soilColor         = (Color){114, 99, 87, 255};   // Charred volcanic basalt (matches HTML Dung nham)
            cfg->rockColor         = (Color){52, 42, 38, 255};    // Basalt chasm wall
            cfg->glowColor         = (Color){255, 132, 46, 255};  // Molten magma / lava glow
            cfg->leadFrontColor    = (Color){255, 214, 150, 255}; // Incandescent white-hot lava core
            cfg->veinGlowIntensity = 3.2f;
            cfg->pulseSpeed        = 4.5f;
            break;

        case VFX_EARTH_CRACK_STYLE_DARK_ABYSS:
            cfg->soilColor         = (Color){62, 54, 46, 255};    // Weathered dark soil rim
            cfg->rockColor         = (Color){24, 20, 18, 255};    // Deep dark basalt chasm wall
            cfg->glowColor         = (Color){0, 0, 0, 0};         // PURE BLACK - NO GLOW (CHỈ MÀU ĐEN)
            cfg->leadFrontColor    = (Color){0, 0, 0, 0};         // PURE BLACK - NO GLOW
            cfg->veinGlowIntensity = 0.0f;                        // Pure black abyss void
            cfg->pulseSpeed        = 0.0f;
            break;

        case VFX_EARTH_CRACK_STYLE_JADE_QI:
            cfg->soilColor         = (Color){118, 142, 128, 255}; // Serpentine mineral stone
            cfg->rockColor         = (Color){44, 68, 56, 255};    // Dark jade shale wall
            cfg->glowColor         = (Color){78, 245, 178, 255};  // Radiant jade spirit Qi
            cfg->leadFrontColor    = (Color){218, 255, 242, 255}; // Pure emerald light seam
            cfg->veinGlowIntensity = 2.8f;
            cfg->pulseSpeed        = 3.0f;
            break;

        case VFX_EARTH_CRACK_STYLE_CELESTIAL_GOLD:
            cfg->soilColor         = (Color){142, 128, 108, 255}; // Weathered temple flagstone rim
            cfg->rockColor         = (Color){72, 62, 48, 255};    // Ancient bedrock shelf
            cfg->glowColor         = (Color){255, 212, 72, 255};  // Imperial celestial gold
            cfg->leadFrontColor    = (Color){255, 250, 215, 255}; // Solar radiant core
            cfg->veinGlowIntensity = 3.0f;
            cfg->pulseSpeed        = 3.6f;
            break;

        case VFX_EARTH_CRACK_STYLE_ABYSSAL_VOID:
            cfg->soilColor         = (Color){89, 83, 104, 255};   // Void-touched obsidian (matches HTML Hư không)
            cfg->rockColor         = (Color){40, 32, 52, 255};    // Deep rift obsidian wall
            cfg->glowColor         = (Color){185, 78, 255, 255};  // Cosmic rift violet
            cfg->leadFrontColor    = (Color){245, 208, 255, 255}; // Astral singularity core
            cfg->veinGlowIntensity = 2.9f;
            cfg->pulseSpeed        = 2.8f;
            break;

        default:
            break;
    }
}

void VFX_EarthCrack_ApplyPreset(VFX_EarthCrackConfig *cfg, VFX_EarthCrackPreset preset)
{
    if (!cfg) return;
    if (preset < 0 || preset >= VFX_EARTH_CRACK_PRESET_COUNT)
        preset = VFX_EARTH_CRACK_PRESET_RADIAL_BURST;
    cfg->preset = preset;

    cfg->jaggedness        = 0.75f;
    cfg->seed              = 1337;
    cfg->emitDust          = false; // Pure terrain deformation: no particles
    cfg->emitDebris        = false; // Pure terrain deformation: no shards
    cfg->emitDecal         = false; // Pure terrain deformation: no decals
    cfg->windShockwave     = true;
    cfg->cameraTrauma      = false; // Pure terrain deformation: no shake
    cfg->pathPointCount    = 0;

    switch (preset) {
        case VFX_EARTH_CRACK_PRESET_RADIAL_BURST:
            cfg->mode              = VFX_EARTH_CRACK_MODE_RADIAL_POINT;
            cfg->length            = 4.2f;
            cfg->mainWidth         = 0.08f;
            cfg->depth             = 0.15f;
            cfg->radialBranchCount = 8;
            cfg->subBranchDensity  = 4;
            cfg->spreadDuration    = 0.65f;
            cfg->holdDuration      = 3.2f;
            cfg->fadeDuration      = 1.5f;
            VFX_EarthCrack_ApplyStyle(cfg, VFX_EARTH_CRACK_STYLE_ANCIENT_EARTH);
            break;

        case VFX_EARTH_CRACK_PRESET_FISSURE_PATH:
            cfg->mode              = VFX_EARTH_CRACK_MODE_PATH_AB;
            cfg->length            = 7.5f;
            cfg->mainWidth         = 0.28f;
            cfg->depth             = 0.14f;
            cfg->radialBranchCount = 0;
            cfg->subBranchDensity  = 4;
            cfg->spreadDuration    = 0.45f;
            cfg->holdDuration      = 3.0f;
            cfg->fadeDuration      = 1.5f;
            VFX_EarthCrack_ApplyStyle(cfg, VFX_EARTH_CRACK_STYLE_ANCIENT_EARTH);
            break;

        case VFX_EARTH_CRACK_PRESET_SEISMIC_CHASM:
            cfg->mode              = VFX_EARTH_CRACK_MODE_PATH_AB;
            cfg->length            = 9.5f;
            cfg->mainWidth         = 0.42f;
            cfg->depth             = 0.20f;
            cfg->radialBranchCount = 0;
            cfg->subBranchDensity  = 4;
            cfg->spreadDuration    = 0.60f;
            cfg->holdDuration      = 3.8f;
            cfg->fadeDuration      = 1.6f;
            VFX_EarthCrack_ApplyStyle(cfg, VFX_EARTH_CRACK_STYLE_ANCIENT_EARTH);
            break;

        case VFX_EARTH_CRACK_PRESET_MOLTEN_VEINS:
            cfg->mode              = VFX_EARTH_CRACK_MODE_PATH_AB;
            cfg->length            = 7.0f;
            cfg->mainWidth         = 0.30f;
            cfg->depth             = 0.16f;
            cfg->radialBranchCount = 0;
            cfg->subBranchDensity  = 3;
            cfg->spreadDuration    = 0.45f;
            cfg->holdDuration      = 3.2f;
            cfg->fadeDuration      = 1.5f;
            VFX_EarthCrack_ApplyStyle(cfg, VFX_EARTH_CRACK_STYLE_MOLTEN_BASALT);
            break;

        case VFX_EARTH_CRACK_PRESET_DARK_FISSURE:
            cfg->mode              = VFX_EARTH_CRACK_MODE_RADIAL_POINT;
            cfg->length            = 4.5f;
            cfg->mainWidth         = 0.36f;
            cfg->depth             = 0.19f;
            cfg->radialBranchCount = 5;
            cfg->subBranchDensity  = 3;
            cfg->spreadDuration    = 0.35f;
            cfg->holdDuration      = 3.2f;
            cfg->fadeDuration      = 1.5f;
            VFX_EarthCrack_ApplyStyle(cfg, VFX_EARTH_CRACK_STYLE_DARK_ABYSS);
            break;

        case VFX_EARTH_CRACK_PRESET_JADE_FRACTURE:
            cfg->mode              = VFX_EARTH_CRACK_MODE_RADIAL_POINT;
            cfg->length            = 3.8f;
            cfg->mainWidth         = 0.24f;
            cfg->depth             = 0.12f;
            cfg->radialBranchCount = 5;
            cfg->subBranchDensity  = 2;
            cfg->spreadDuration    = 0.30f;
            cfg->holdDuration      = 3.0f;
            cfg->fadeDuration      = 1.2f;
            VFX_EarthCrack_ApplyStyle(cfg, VFX_EARTH_CRACK_STYLE_JADE_QI);
            break;

        case VFX_EARTH_CRACK_PRESET_CELESTIAL_GOLD:
            cfg->mode              = VFX_EARTH_CRACK_MODE_PATH_AB;
            cfg->length            = 7.5f;
            cfg->mainWidth         = 0.30f;
            cfg->depth             = 0.15f;
            cfg->radialBranchCount = 0;
            cfg->subBranchDensity  = 3;
            cfg->spreadDuration    = 0.45f;
            cfg->holdDuration      = 2.8f;
            cfg->fadeDuration      = 1.2f;
            VFX_EarthCrack_ApplyStyle(cfg, VFX_EARTH_CRACK_STYLE_CELESTIAL_GOLD);
            break;

        default:
            break;
    }
}

VFX_EarthCrackConfig VFX_EarthCrack_DefaultConfig(void)
{
    VFX_EarthCrackConfig cfg;
    memset(&cfg, 0, sizeof(VFX_EarthCrackConfig));
    VFX_EarthCrack_ApplyPreset(&cfg, VFX_EARTH_CRACK_PRESET_RADIAL_BURST);
    cfg.veinGlowIntensity = 0.0f;
    return cfg;
}

VFX_EarthCrackConfig *VFX_EarthCrack_GetLiveConfig(void)
{
    if (!s_earthCrackInit) {
        s_liveEarthCrackConfig = VFX_EarthCrack_DefaultConfig();
        // VFX tester preview enables rock chips & dust puffs matching the WebGL2 reference.
        s_liveEarthCrackConfig.emitDebris = true;
        s_liveEarthCrackConfig.emitDust   = true;
        s_earthCrackInit = true;
    }
    return &s_liveEarthCrackConfig;
}

const char *VFX_EarthCrackPreset_Name(VFX_EarthCrackPreset preset)
{
    static const char *names[] = {
        "RADIAL BURST", "FISSURE PATH", "SEISMIC CHASM",
        "MOLTEN VEINS", "DARK FISSURE", "JADE FRACTURE", "CELESTIAL GOLD"
    };
    return (preset >= 0 && preset < VFX_EARTH_CRACK_PRESET_COUNT) ? names[preset] : "UNKNOWN";
}

const char *VFX_EarthCrackStyle_Name(VFX_EarthCrackStyle style)
{
    static const char *names[] = {
        "ANCIENT EARTH", "MOLTEN BASALT", "DARK ABYSS", "JADE QI", "CELESTIAL GOLD", "ABYSSAL VOID"
    };
    return (style >= 0 && style < VFX_EARTH_CRACK_STYLE_COUNT) ? names[style] : "UNKNOWN";
}

const char *VFX_EarthCrackMode_Name(VFX_EarthCrackMode mode)
{
    static const char *names[] = {"RADIAL POINT", "PATH A->B"};
    return (mode >= 0 && mode < VFX_EARTH_CRACK_MODE_COUNT) ? names[mode] : "UNKNOWN";
}

int VFX_EarthCrack_GetParams(VFX_EarthCrackConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    int idx = 0;

    static const char *presetNames[] = {
        "RADIAL BURST", "FISSURE PATH", "SEISMIC CHASM",
        "MOLTEN VEINS", "DARK FISSURE", "JADE FRACTURE", "CELESTIAL GOLD"
    };
    static const char *styleNames[] = {
        "ANCIENT EARTH", "MOLTEN BASALT", "DARK ABYSS", "JADE QI", "CELESTIAL GOLD", "ABYSSAL VOID"
    };
    static const char *modeNames[] = {"RADIAL POINT", "PATH A->B"};

    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Preset", .group = "CRACK MASTER", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->preset, .minInt = 0, .maxInt = VFX_EARTH_CRACK_PRESET_COUNT - 1,
            .enumNames = presetNames, .enumCount = VFX_EARTH_CRACK_PRESET_COUNT
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Mode", .group = "CRACK MASTER", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->mode, .minInt = 0, .maxInt = VFX_EARTH_CRACK_MODE_COUNT - 1,
            .enumNames = modeNames, .enumCount = VFX_EARTH_CRACK_MODE_COUNT
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Style", .group = "CRACK MASTER", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->style, .minInt = 0, .maxInt = VFX_EARTH_CRACK_STYLE_COUNT - 1,
            .enumNames = styleNames, .enumCount = VFX_EARTH_CRACK_STYLE_COUNT
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Crack Width", .group = "GEOLOGY", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->mainWidth, .minFloat = 0.04f, .maxFloat = 1.20f, .stepFloat = 0.02f
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Chasm Depth", .group = "GEOLOGY", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->depth, .minFloat = 0.04f, .maxFloat = 0.60f, .stepFloat = 0.02f
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Jaggedness", .group = "GEOLOGY", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->jaggedness, .minFloat = 0.0f, .maxFloat = 2.0f, .stepFloat = 0.10f
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Radial Spokes", .group = "GEOLOGY", .type = VFX_PARAM_INT,
            .valPtr = &cfg->radialBranchCount, .minInt = 3, .maxInt = 12
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Branches", .group = "GEOLOGY", .type = VFX_PARAM_INT,
            .valPtr = &cfg->subBranchDensity, .minInt = 0, .maxInt = 6
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Spread Time", .group = "TIMING", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->spreadDuration, .minFloat = 0.2f, .maxFloat = 3.0f, .stepFloat = 0.05f
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Hold Time", .group = "TIMING", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->holdDuration, .minFloat = 0.5f, .maxFloat = 8.0f, .stepFloat = 0.5f
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Vein Glow", .group = "OPTICS", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->veinGlowIntensity, .minFloat = 0.0f, .maxFloat = 5.0f, .stepFloat = 0.25f
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Debris", .group = "PARTICLES", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->emitDebris
        };
    }
    if (idx < maxParams) {
        outParams[idx++] = (VFX_ParamDef){
            .name = "Dust", .group = "PARTICLES", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->emitDust
        };
    }
    return idx;
}

// ── Physical Fracture Segment Generation ────────────────────────────────────

static inline void EarthCrack_PushSegment(VC_EarthCrackInstance *inst,
                                          Vector2 a, Vector2 b,
                                          float accumDist,
                                          float widthTaperA, float widthTaperB,
                                          float depthTaperA, float depthTaperB,
                                          const VFX_EarthCrackConfig *cfg)
{
    if (inst->segmentCount >= VC_EARTH_CRACK_MAX_SEGMENTS) return;
    EarthCrackSegment *seg = &inst->segments[inst->segmentCount++];
    seg->a = a;
    seg->b = b;
    Vector2 diff = (Vector2){b.x - a.x, b.y - a.y};
    seg->length = sqrtf(diff.x * diff.x + diff.y * diff.y);
    if (seg->length > 0.0001f) {
        seg->dir = (Vector2){diff.x / seg->length, diff.y / seg->length};
        seg->invLengthSq = 1.0f / (seg->length * seg->length);
    } else {
        seg->dir = (Vector2){1.0f, 0.0f};
        seg->invLengthSq = 0.0f;
    }
    seg->normal = (Vector2){-seg->dir.y, seg->dir.x};
    seg->normalA = seg->normal;
    seg->normalB = seg->normal;
    seg->startArcDist = accumDist;
    // Width/depth bulge-and-neck modulation along the fissure (continuous in
    // arc+position, so joints stay seamless). Depth channel decorrelated.
    float keyA = accumDist * 1.35f + a.x * 0.53f + a.y * 0.71f;
    float keyB = (accumDist + seg->length) * 1.35f + b.x * 0.53f + b.y * 0.71f;
    float widthModA = 0.72f + 0.55f * EarthCrack_ValueNoise1D(keyA, cfg->seed + 9182);
    float widthModB = 0.72f + 0.55f * EarthCrack_ValueNoise1D(keyB, cfg->seed + 9182);
    float depthModA = 0.78f + 0.44f * EarthCrack_ValueNoise1D(keyA + 37.0f, cfg->seed + 9182);
    float depthModB = 0.78f + 0.44f * EarthCrack_ValueNoise1D(keyB + 37.0f, cfg->seed + 9182);
    seg->halfWidthA = cfg->mainWidth * 0.5f * widthTaperA * widthModA;
    if (seg->halfWidthA < 0.002f) seg->halfWidthA = 0.002f;
    seg->halfWidthB = cfg->mainWidth * 0.5f * widthTaperB * widthModB;
    if (seg->halfWidthB < 0.002f) seg->halfWidthB = 0.002f;
    seg->depthA = cfg->depth * depthTaperA * depthModA;
    if (seg->depthA < 0.004f) seg->depthA = 0.004f;
    seg->depthB = cfg->depth * depthTaperB * depthModB;
    if (seg->depthB < 0.004f) seg->depthB = 0.004f;
    seg->maxRadius = fmaxf(seg->halfWidthA, seg->halfWidthB) * 1.35f;

    // Segment AABB
    float r = seg->maxRadius;
    seg->minX = fminf(a.x, b.x) - r;
    seg->maxX = fmaxf(a.x, b.x) + r;
    seg->minZ = fminf(a.y, b.y) - r;
    seg->maxZ = fmaxf(a.y, b.y) + r;

    // Expand instance AABB
    if (seg->minX < inst->minX) inst->minX = seg->minX;
    if (seg->maxX > inst->maxX) inst->maxX = seg->maxX;
    if (seg->minZ < inst->minZ) inst->minZ = seg->minZ;
    if (seg->maxZ > inst->maxZ) inst->maxZ = seg->maxZ;
}

static inline void EarthCrack_SmoothNormals(VC_EarthCrackInstance *inst, int startIdx, int count)
{
    if (count <= 1) return;
    for (int k = 0; k < count - 1; k++) {
        EarthCrackSegment *s0 = &inst->segments[startIdx + k];
        EarthCrackSegment *s1 = &inst->segments[startIdx + k + 1];
        Vector2 sum = (Vector2){s0->normal.x + s1->normal.x, s0->normal.y + s1->normal.y};
        float lenSq = sum.x * sum.x + sum.y * sum.y;
        if (lenSq > 0.0001f) {
            float inv = 1.0f / sqrtf(lenSq);
            Vector2 avg = (Vector2){sum.x * inv, sum.y * inv};
            s0->normalB = avg;
            s1->normalA = avg;
        }
    }
}

static void EarthCrack_BakeSegments(VC_EarthCrackInstance *inst)
{
    const VFX_EarthCrackConfig *cfg = &inst->config;
    inst->segmentCount = 0;
    int seed = cfg->seed;

    inst->minX = 1e9f;  inst->maxX = -1e9f;
    inst->minZ = 1e9f;  inst->maxZ = -1e9f;

    if (cfg->mode == VFX_EARTH_CRACK_MODE_RADIAL_POINT) {
        // ── MODE 0: AUTHENTIC GEOLOGICAL GROUND SHATTER (HỆ THỔ) ─────────────
        // Natural rock/earth fracture dynamics:
        // 1. Asymmetric radial fault lines emanating from epicenter (no center blob/crossbar).
        // 2. Continuous fracture propagation with Brownian momentum drift (no 90-deg staircases).
        // 3. Smooth forward-diverging bifurcations (30-42 deg acute Y-splits).
        // 4. Clean razor-sharp needle-taper tips.
        Vector2 center = (Vector2){cfg->source.x, cfg->source.z};
        inst->totalLength = cfg->length;

        int numFaults = cfg->radialBranchCount;
        if (numFaults < 3) numFaults = 3;
        if (numFaults > 6) numFaults = 6;

        float angleStep = (2.0f * PI) / (float)numFaults;

        // ── Epicenter crater ring ───────────────────────────────────────────
        // Irregular heptagonal fracture ring at ~15% of fault length. Hides
        // the artificial "star centre" where fault roots converge, reads as
        // the polygonal plate boundary of the impact crater, and depresses
        // an annular trough via the same displacement field (baked once).
        {
            enum { CRATER_PTS = 7 };
            Vector2 ringPts[CRATER_PTS];
            float ringR = cfg->length * 0.11f;
            for (int k = 0; k < CRATER_PTS; k++) {
                float ka = (float)k * (2.0f * PI) / (float)CRATER_PTS
                         + EarthCrack_Noise2(k * 29, 201, seed) * 0.28f;
                float kr = ringR * (0.75f + 0.50f * (EarthCrack_Noise2(k * 31, 202, seed) * 0.5f + 0.5f));
                ringPts[k] = (Vector2){center.x + cosf(ka) * kr, center.y + sinf(ka) * kr};
            }
            for (int k = 0; k < CRATER_PTS; k++) {
                Vector2 ra = ringPts[k];
                Vector2 rb = ringPts[(k + 1) % CRATER_PTS];
                // Jittered midpoint per edge: subdivides the polygon so the
                // ring reads as a fractured plate boundary, not a drawn heptagon.
                Vector2 mid = (Vector2){(ra.x + rb.x) * 0.5f, (ra.y + rb.y) * 0.5f};
                Vector2 edir = (Vector2){rb.x - ra.x, rb.y - ra.y};
                float elen = sqrtf(edir.x * edir.x + edir.y * edir.y) + 0.0001f;
                float moff = EarthCrack_Noise2(k * 37, 203, seed) * 0.22f * elen;
                mid.x += (-edir.y / elen) * moff;
                mid.y += (edir.x / elen) * moff;
                float arc0 = (float)k * 0.07f;
                EarthCrack_PushSegment(inst, ra, mid, arc0, 0.40f, 0.40f, 0.70f, 0.70f, cfg);
                EarthCrack_PushSegment(inst, mid, rb, arc0 + 0.035f, 0.40f, 0.40f, 0.70f, 0.70f, cfg);
            }
        }

        for (int i = 0; i < numFaults && inst->segmentCount < VC_EARTH_CRACK_MAX_SEGMENTS - 8; i++) {
            // Base radial heading with organic angular jitter
            float baseHeading = (float)i * angleStep +
                                EarthCrack_Noise2(i * 13, 101, seed) * (0.55f * angleStep) * cfg->jaggedness;

            // Highly varied fault lengths (geological asymmetry)
            float lenVar = 0.55f + 0.80f * (EarthCrack_Noise2(i * 17, 102, seed) * 0.5f + 0.5f);
            float totalLen = cfg->length * lenVar;

            int segs = 9 + (i % 3);
            float segLen = totalLen / (float)segs;

            // Start near center with small random offset (avoids overlapping crossbar square at origin)
            float rStart = cfg->length * (0.02f + 0.15f * (EarthCrack_Noise2(i, 103, seed) * 0.5f + 0.5f));
            Vector2 p0 = (Vector2){
                center.x + cosf(baseHeading) * rStart,
                center.y + sinf(baseHeading) * rStart
            };
            float accumDist = rStart;
            float currHeading = baseHeading;

            Vector2 branchPoint1 = p0;
            float branchArcDist1 = accumDist;
            float branchHeading1 = currHeading;
            int branchSegIdx1 = 3 + ((i + seed) % 3);

            Vector2 branchPoint2 = p0;
            float branchArcDist2 = accumDist;
            float branchHeading2 = currHeading;
            int branchSegIdx2 = 5 + ((i * 2 + seed) % 3);

            int branchStartIdx = inst->segmentCount;
            for (int s = 0; s < segs && inst->segmentCount < VC_EARTH_CRACK_MAX_SEGMENTS; s++) {
                // Natural Brownian fracture drift: organic shear deflection across rock facets
                float noiseTurn = EarthCrack_Noise2(i * 47 + s, 104, seed) * 0.52f * cfg->jaggedness;
                currHeading += noiseTurn;

                // Gentle outward restoring pull to maintain overall radial propagation momentum
                Vector2 fromCenter = (Vector2){p0.x - center.x, p0.y - center.y};
                float distFromCenter = sqrtf(fromCenter.x * fromCenter.x + fromCenter.y * fromCenter.y);
                if (distFromCenter > 0.05f) {
                    float radHeading = atan2f(fromCenter.y, fromCenter.x);
                    float dHead = radHeading - currHeading;
                    while (dHead > PI) dHead -= 2.0f * PI;
                    while (dHead < -PI) dHead += 2.0f * PI;
                    currHeading += dHead * 0.05f;
                }

                // Slight segment length variation
                float localSegLen = segLen * (0.85f + 0.30f * (EarthCrack_Noise2(s, 108, seed) * 0.5f + 0.5f));
                Vector2 p1 = (Vector2){
                    p0.x + cosf(currHeading) * localSegLen,
                    p0.y + sinf(currHeading) * localSegLen
                };

                float u0 = (float)s / (float)segs;
                float u1 = (float)(s + 1) / (float)segs;
                // Sharp continuous taper from epicenter to razor hairline tip (zero joint step)
                float widthTaperA = powf(1.0f - u0, 1.4f);
                float widthTaperB = powf(1.0f - u1, 1.4f);
                float depthTaperA = powf(1.0f - u0, 1.3f);
                float depthTaperB = powf(1.0f - u1, 1.3f);

                EarthCrack_PushSegment(inst, p0, p1, accumDist,
                                       widthTaperA, widthTaperB, depthTaperA, depthTaperB, cfg);

                Vector2 diff = (Vector2){p1.x - p0.x, p1.y - p0.y};
                float dLen = sqrtf(diff.x * diff.x + diff.y * diff.y);

                if (s == branchSegIdx1) {
                    branchPoint1 = p1;
                    branchArcDist1 = accumDist + dLen;
                    branchHeading1 = currHeading;
                }
                if (s == branchSegIdx2) {
                    branchPoint2 = p1;
                    branchArcDist2 = accumDist + dLen;
                    branchHeading2 = currHeading;
                }

                p0 = p1;
                accumDist += dLen;
            }
            EarthCrack_SmoothNormals(inst, branchStartIdx, inst->segmentCount - branchStartIdx);

            // Geological Bifurcations (Splitting forward at acute 30-40 degree angles)
            if (cfg->subBranchDensity > 0 && inst->segmentCount < VC_EARTH_CRACK_MAX_SEGMENTS - 8) {
                // First sub-branch
                float side1 = ((i + (seed >> 2)) % 2 == 0) ? 1.0f : -1.0f;
                float bHeading1 = branchHeading1 + side1 * (0.55f + 0.15f * EarthCrack_Noise2(i, 105, seed));
                int bSegs = 3;
                float bLen = (totalLen * 0.35f) / (float)bSegs;
                Vector2 bp0 = branchPoint1;
                float bAccum = branchArcDist1;
                float currBHeading = bHeading1;

                int subStartIdx1 = inst->segmentCount;
                for (int bs = 0; bs < bSegs && inst->segmentCount < VC_EARTH_CRACK_MAX_SEGMENTS; bs++) {
                    float bTurn = EarthCrack_Noise2(i * 64 + bs, 106, seed) * 0.22f * cfg->jaggedness;
                    currBHeading += bTurn;
                    Vector2 bp1 = (Vector2){
                        bp0.x + cosf(currBHeading) * bLen,
                        bp0.y + sinf(currBHeading) * bLen
                    };

                    float bu0 = (float)bs / (float)bSegs;
                    float bu1 = (float)(bs + 1) / (float)bSegs;
                    float bWidthTaperA = powf(1.0f - bu0, 1.4f) * 0.45f;
                    float bWidthTaperB = powf(1.0f - bu1, 1.4f) * 0.45f;
                    float bDepthTaperA = powf(1.0f - bu0, 1.4f) * 0.45f;
                    float bDepthTaperB = powf(1.0f - bu1, 1.4f) * 0.45f;

                    EarthCrack_PushSegment(inst, bp0, bp1, bAccum,
                                           bWidthTaperA, bWidthTaperB, bDepthTaperA, bDepthTaperB, cfg);

                    Vector2 bDiff = (Vector2){bp1.x - bp0.x, bp1.y - bp0.y};
                    float bdLen = sqrtf(bDiff.x * bDiff.x + bDiff.y * bDiff.y);
                    bp0 = bp1;
                    bAccum += bdLen;
                }
                EarthCrack_SmoothNormals(inst, subStartIdx1, inst->segmentCount - subStartIdx1);

                // Second sub-branch (on opposite side if density >= 2)
                if (cfg->subBranchDensity >= 2 && inst->segmentCount < VC_EARTH_CRACK_MAX_SEGMENTS - 4) {
                    float side2 = -side1;
                    float bHeading2 = branchHeading2 + side2 * (0.58f + 0.12f * EarthCrack_Noise2(i + 7, 107, seed));
                    int bSegs2 = 3;
                    float bLen2 = (totalLen * 0.25f) / (float)bSegs2;
                    Vector2 bp2 = branchPoint2;
                    float bAccum2 = branchArcDist2;
                    float currBHeading2 = bHeading2;

                    int subStartIdx2 = inst->segmentCount;
                    for (int bs = 0; bs < bSegs2 && inst->segmentCount < VC_EARTH_CRACK_MAX_SEGMENTS; bs++) {
                        float bTurn = EarthCrack_Noise2(i * 64 + bs + 32, 108, seed) * 0.22f * cfg->jaggedness;
                        currBHeading2 += bTurn;
                        Vector2 bp3 = (Vector2){
                            bp2.x + cosf(currBHeading2) * bLen2,
                            bp2.y + sinf(currBHeading2) * bLen2
                        };

                        float bu0 = (float)bs / (float)bSegs2;
                        float bu1 = (float)(bs + 1) / (float)bSegs2;
                        float bWidthTaperA = powf(1.0f - bu0, 1.4f) * 0.35f;
                        float bWidthTaperB = powf(1.0f - bu1, 1.4f) * 0.35f;
                        float bDepthTaperA = powf(1.0f - bu0, 1.4f) * 0.35f;
                        float bDepthTaperB = powf(1.0f - bu1, 1.4f) * 0.35f;

                        EarthCrack_PushSegment(inst, bp2, bp3, bAccum2,
                                               bWidthTaperA, bWidthTaperB, bDepthTaperA, bDepthTaperB, cfg);

                        Vector2 bDiff2 = (Vector2){bp3.x - bp2.x, bp3.y - bp2.y};
                        float bdLen2 = sqrtf(bDiff2.x * bDiff2.x + bDiff2.y * bDiff2.y);
                        bp2 = bp3;
                        bAccum2 += bdLen2;
                    }
                    EarthCrack_SmoothNormals(inst, subStartIdx2, inst->segmentCount - subStartIdx2);
                }

                // Third micro-branch (density >= 3): short hairline off the
                // first split, same side as branch 1 but tighter angle.
                if (cfg->subBranchDensity >= 3 && inst->segmentCount < VC_EARTH_CRACK_MAX_SEGMENTS - 3) {
                    float bHeading3 = branchHeading1 + side1 * (0.82f + 0.14f * EarthCrack_Noise2(i + 13, 109, seed));
                    int bSegs3 = 2;
                    float bLen3 = (totalLen * 0.16f) / (float)bSegs3;
                    Vector2 bp3 = branchPoint1;
                    float bAccum3 = branchArcDist1;
                    float currBHeading3 = bHeading3;

                    int subStartIdx3 = inst->segmentCount;
                    for (int bs = 0; bs < bSegs3 && inst->segmentCount < VC_EARTH_CRACK_MAX_SEGMENTS; bs++) {
                        float bTurn = EarthCrack_Noise2(i * 64 + bs + 48, 110, seed) * 0.20f * cfg->jaggedness;
                        currBHeading3 += bTurn;
                        Vector2 bp4 = (Vector2){
                            bp3.x + cosf(currBHeading3) * bLen3,
                            bp3.y + sinf(currBHeading3) * bLen3
                        };
                        float bu0 = (float)bs / (float)bSegs3;
                        float bu1 = (float)(bs + 1) / (float)bSegs3;
                        float bWidthTaperA = powf(1.0f - bu0, 1.4f) * 0.28f;
                        float bWidthTaperB = powf(1.0f - bu1, 1.4f) * 0.28f;
                        float bDepthTaperA = powf(1.0f - bu0, 1.4f) * 0.28f;
                        float bDepthTaperB = powf(1.0f - bu1, 1.4f) * 0.28f;

                        EarthCrack_PushSegment(inst, bp3, bp4, bAccum3,
                                               bWidthTaperA, bWidthTaperB, bDepthTaperA, bDepthTaperB, cfg);
                        bp3 = bp4;
                        bAccum3 += bLen3;
                    }
                    EarthCrack_SmoothNormals(inst, subStartIdx3, inst->segmentCount - subStartIdx3);
                }
            }
        }
    } else {
        // ── MODE 1: CRACK SPREADING ALONG PATH C (FROM A TO B) ──────────────
        // Tectonic fault tear with multi-octave stepped shear facets and
        // continuous en-echelon feather tension fractures.
        Vector2 waypoints[16];
        int numWaypoints = 0;

        if (cfg->pathPointCount >= 2) {
            numWaypoints = cfg->pathPointCount > 16 ? 16 : cfg->pathPointCount;
            for (int i = 0; i < numWaypoints; i++) {
                waypoints[i] = (Vector2){cfg->pathPoints[i].x, cfg->pathPoints[i].z};
            }
        } else {
            Vector2 start = (Vector2){cfg->source.x, cfg->source.z};
            Vector2 end   = (Vector2){cfg->target.x, cfg->target.z};
            float dist = sqrtf((end.x - start.x) * (end.x - start.x) + (end.y - start.y) * (end.y - start.y));
            if (dist < 0.2f) {
                end = (Vector2){start.x + cfg->length, start.y};
                dist = cfg->length;
            }
            numWaypoints = 2;
            waypoints[0] = start;
            waypoints[1] = end;
        }

        // Calculate total guide path length
        float pathGuideDist = 0.0f;
        for (int i = 1; i < numWaypoints; i++) {
            float dx = waypoints[i].x - waypoints[i - 1].x;
            float dy = waypoints[i].y - waypoints[i - 1].y;
            pathGuideDist += sqrtf(dx * dx + dy * dy);
        }
        if (pathGuideDist < 0.1f) pathGuideDist = 0.1f;

        // Discretize into fine steps of ~0.35m
        int totalTrunkSegs = (int)ceilf(pathGuideDist / 0.36f);
        if (totalTrunkSegs < 10) totalTrunkSegs = 10;
        if (totalTrunkSegs > 26) totalTrunkSegs = 26;

        // Generate main trunk segments with continuous tectonic cleavage
        Vector2 trunkPts[32];
        float trunkArcDist[32];
        trunkPts[0] = waypoints[0];
        trunkArcDist[0] = 0.0f;

        float accumTrunk = 0.0f;
        float currLatDrift = 0.0f;
        for (int s = 1; s <= totalTrunkSegs; s++) {
            float u = (float)s / (float)totalTrunkSegs;
            float targetDist = u * pathGuideDist;
            float walkDist = 0.0f;
            Vector2 interpPos = waypoints[numWaypoints - 1];
            Vector2 segFwd = (Vector2){1.0f, 0.0f};

            for (int w = 1; w < numWaypoints; w++) {
                float dx = waypoints[w].x - waypoints[w - 1].x;
                float dy = waypoints[w].y - waypoints[w - 1].y;
                float segLen = sqrtf(dx * dx + dy * dy);
                if (walkDist + segLen >= targetDist || w == numWaypoints - 1) {
                    float localT = (segLen > 0.001f) ? (targetDist - walkDist) / segLen : 0.0f;
                    localT = Clamp(localT, 0.0f, 1.0f);
                    interpPos = (Vector2){
                        waypoints[w - 1].x + dx * localT,
                        waypoints[w - 1].y + dy * localT
                    };
                    if (segLen > 0.001f) {
                        segFwd = (Vector2){dx / segLen, dy / segLen};
                    }
                    break;
                }
                walkDist += segLen;
            }

            // Continuous tectonic lateral displacement perpendicular to rupture axis
            Vector2 segRight = (Vector2){-segFwd.y, segFwd.x};
            float env = sinf(PI * u); // Smooth envelope: zero at endpoints A and B
            float dLat = EarthCrack_Noise2(s, 111, seed) * 0.16f * cfg->jaggedness * env;
            currLatDrift = currLatDrift * 0.55f + dLat;

            interpPos.x += segRight.x * currLatDrift;
            interpPos.y += segRight.y * currLatDrift;

            trunkPts[s] = interpPos;
            Vector2 dTrunk = (Vector2){interpPos.x - trunkPts[s - 1].x, interpPos.y - trunkPts[s - 1].y};
            accumTrunk += sqrtf(dTrunk.x * dTrunk.x + dTrunk.y * dTrunk.y);
            trunkArcDist[s] = accumTrunk;
        }

        inst->totalLength = accumTrunk;

        // Build trunk segments with needle-sharp tapers at both endpoints
        int trunkStartIdx = inst->segmentCount;
        for (int s = 0; s < totalTrunkSegs && inst->segmentCount < VC_EARTH_CRACK_MAX_SEGMENTS; s++) {
            float u0 = (float)s / (float)totalTrunkSegs;
            float u1 = (float)(s + 1) / (float)totalTrunkSegs;
            float pathEnv0 = sinf(PI * Clamp(u0, 0.0f, 1.0f));
            float pathEnv1 = sinf(PI * Clamp(u1, 0.0f, 1.0f));
            float widthTaperA = sqrtf(pathEnv0) * (0.65f + 0.35f * (1.0f - 0.4f * u0));
            float widthTaperB = sqrtf(pathEnv1) * (0.65f + 0.35f * (1.0f - 0.4f * u1));
            float depthTaperA = sqrtf(pathEnv0) * (0.65f + 0.35f * (1.0f - 0.4f * u0));
            float depthTaperB = sqrtf(pathEnv1) * (0.65f + 0.35f * (1.0f - 0.4f * u1));

            EarthCrack_PushSegment(inst, trunkPts[s], trunkPts[s + 1], trunkArcDist[s],
                                   widthTaperA, widthTaperB, depthTaperA, depthTaperB, cfg);
        }
        EarthCrack_SmoothNormals(inst, trunkStartIdx, inst->segmentCount - trunkStartIdx);

        // Secondary lateral tension branches (en-echelon Riedel shears at 32-44 degrees)
        int numSplits = cfg->subBranchDensity;
        if (numSplits < 2) numSplits = 2;
        if (numSplits > 5) numSplits = 5;

        for (int b = 0; b < numSplits && inst->segmentCount < VC_EARTH_CRACK_MAX_SEGMENTS - 4; b++) {
            int trunkIdx = 2 + (b * (totalTrunkSegs - 4)) / numSplits;
            if (trunkIdx >= totalTrunkSegs) trunkIdx = totalTrunkSegs - 1;

            Vector2 rootPos = trunkPts[trunkIdx];
            Vector2 trunkDir = inst->segments[trunkIdx].dir;

            float side = (b % 2 == 0) ? 1.0f : -1.0f;
            float branchAngle = side * (0.60f + 0.16f * EarthCrack_Noise2(b, 112, seed));
            Vector2 branchDir = (Vector2){
                trunkDir.x * cosf(branchAngle) - trunkDir.y * sinf(branchAngle),
                trunkDir.x * sinf(branchAngle) + trunkDir.y * cosf(branchAngle)
            };

            float branchTotalLen = (inst->totalLength * 0.22f) * (0.80f + 0.40f * (EarthCrack_Noise2(b, 113, seed) * 0.5f + 0.5f));
            int branchSegs = 4;
            float branchSegLen = branchTotalLen / (float)branchSegs;

            Vector2 bp0 = rootPos;
            float bAccumDist = trunkArcDist[trunkIdx];
            Vector2 currBDir = branchDir;

            int bStartIdx = inst->segmentCount;
            for (int bs = 0; bs < branchSegs && inst->segmentCount < VC_EARTH_CRACK_MAX_SEGMENTS; bs++) {
                float bTurn = EarthCrack_Noise2(b * 16 + bs, 114, seed) * 0.18f * cfg->jaggedness;
                currBDir = (Vector2){
                    currBDir.x * cosf(bTurn) - currBDir.y * sinf(bTurn),
                    currBDir.x * sinf(bTurn) + currBDir.y * cosf(bTurn)
                };

                Vector2 bp1 = (Vector2){
                    bp0.x + currBDir.x * branchSegLen,
                    bp0.y + currBDir.y * branchSegLen
                };

                float bu0 = (float)bs / (float)branchSegs;
                float bu1 = (float)(bs + 1) / (float)branchSegs;
                float bWidthTaperA = powf(1.0f - bu0, 1.4f) * 0.40f;
                float bWidthTaperB = powf(1.0f - bu1, 1.4f) * 0.40f;
                float bDepthTaperA = powf(1.0f - bu0, 1.4f) * 0.40f;
                float bDepthTaperB = powf(1.0f - bu1, 1.4f) * 0.40f;

                EarthCrack_PushSegment(inst, bp0, bp1, bAccumDist,
                                       bWidthTaperA, bWidthTaperB, bDepthTaperA, bDepthTaperB, cfg);

                bp0 = bp1;
                bAccumDist += branchSegLen;
            }
            EarthCrack_SmoothNormals(inst, bStartIdx, inst->segmentCount - bStartIdx);
        }
    }

    if (inst->segmentCount == 0) {
        inst->minX = inst->maxX = inst->minZ = inst->maxZ = 0.0f;
    }
}

// ── Fine WebGL2-Style Fractal SDF Crack & Particle Baking ───────────────────

static inline float EarthCrack_ArrivalMap(float normFrac, bool linearSpread)
{
    float u = Clamp(normFrac, 0.0f, 1.0f);
    if (linearSpread) return u;
    // Exact inverse of EaseOutCubic so explosive snap decelerates smoothly to tips.
    return 1.0f - cbrtf(fmaxf(0.0f, 1.0f - u));
}

static void EarthCrack_PushBakeSeg(EarthCrackFieldSlot *fs,
                                   float x0, float z0, float x1, float z1,
                                   float w0, float w1, float t0, float t1,
                                   float plate)
{
    if (!fs || fs->segCount >= VC_EARTH_CRACK_MAX_BAKE_SEGS) return;
    EarthCrackBakeSeg *sg = &fs->segs[fs->segCount++];
    sg->x0 = x0; sg->z0 = z0;
    sg->x1 = x1; sg->z1 = z1;
    sg->w0 = fmaxf(w0, 0.004f);
    sg->w1 = fmaxf(w1, 0.003f);
    sg->t0 = Clamp(t0, 0.0f, 0.98f);
    sg->t1 = Clamp(t1, 0.0f, 0.99f);
    sg->plate = Clamp(plate, 0.0f, 1.0f);
}

static void EarthCrack_BakeWalk(EarthCrackFieldSlot *fs, unsigned int *rng,
                                float x, float z, float ang, float len,
                                float w, float tStart, int lv, float reachRef,
                                float brFactor, float jag, bool linearSpread)
{
    const float stepScale = Clamp(reachRef / 1.3f, 0.7f, 3.8f);
    float a = ang;
    float d = 0.0f;
    float t = tStart;
    float invReach = 1.0f / fmaxf(reachRef, 0.25f);
    while (d < len && fs->segCount < VC_EARTH_CRACK_MAX_BAKE_SEGS) {
        a = ang + (a - ang) * 0.35f + (EarthCrack_Rand01(rng) - 0.5f) * 1.28f * jag;
        float s = (0.042f + EarthCrack_Rand01(rng) * 0.062f) * stepScale;
        if (s > len - d + 0.02f) s = len - d + 0.02f;
        float u = x + cosf(a) * s;
        float v = z + sinf(a) * s;
        float w0 = fmaxf(0.005f, w * powf(fmaxf(0.0f, 1.0f - d / len), 0.88f));
        d += s;
        float w1 = fmaxf(0.004f, w * powf(fmaxf(0.0f, 1.0f - d / len), 0.88f));
        float t1 = fminf(0.98f, t + (s * invReach) * 0.92f);
        float ta = EarthCrack_ArrivalMap(t, linearSpread);
        float tb = EarthCrack_ArrivalMap(t1, linearSpread);
        float plate = 0.30f + 0.45f * EarthCrack_Rand01(rng);
        EarthCrack_PushBakeSeg(fs, x, z, u, v, w0, w1, ta, tb, plate);
        x = u; z = v; t = t1;
        if (lv < 2 && EarthCrack_Rand01(rng) < brFactor * 0.16f && d < len * 0.85f) {
            float side = (EarthCrack_Rand01(rng) < 0.5f) ? -1.0f : 1.0f;
            float bAng = a + side * (0.58f + EarthCrack_Rand01(rng) * 0.62f);
            float bLen = (len - d) * (0.30f + EarthCrack_Rand01(rng) * 0.48f);
            EarthCrack_BakeWalk(fs, rng, x, z, bAng, bLen, w1 * 0.64f, t, lv + 1,
                                reachRef, brFactor, jag, linearSpread);
        }
    }
}

static void EarthCrack_BuildParticlesFromBake(EarthCrackFieldSlot *fs,
                                              unsigned int *rng,
                                              float spreadDur,
                                              float mainHalfW)
{
    fs->partCount = 0;
    if (fs->segCount <= 0) return;

    float weights[VC_EARTH_CRACK_MAX_BAKE_SEGS];
    float totalW = 0.0f;
    float invRefW = 1.0f / fmaxf(mainHalfW * 0.6f, 0.02f);
    for (int i = 0; i < fs->segCount; i++) {
        const EarthCrackBakeSeg *sg = &fs->segs[i];
        float len = hypotf(sg->x1 - sg->x0, sg->z1 - sg->z0);
        float wk = fminf(1.4f, sg->w0 * invRefW);
        float wt = len * wk;
        weights[i] = wt;
        totalW += wt;
    }
    if (totalW <= 1e-5f) return;

    static const int kBudgets[3] = { 200, 104, 208 }; // rock, dust, ember = 512
    for (int kind = 0; kind < 3; kind++) {
        float acc = 0.0f;
        float invTotal = (float)kBudgets[kind] / totalW;
        for (int i = 0; i < fs->segCount && fs->partCount < VC_EARTH_CRACK_MAX_PARTS; i++) {
            const EarthCrackBakeSeg *sg = &fs->segs[i];
            acc += weights[i] * invTotal;
            int cnt = (int)floorf(acc);
            if (cnt <= 0) continue;
            acc -= (float)cnt;
            for (int c = 0; c < cnt && fs->partCount < VC_EARTH_CRACK_MAX_PARTS; c++) {
                float h = EarthCrack_Rand01(rng);
                float jx = (EarthCrack_Rand01(rng) - 0.5f) * sg->w0 * 2.1f;
                float jz = (EarthCrack_Rand01(rng) - 0.5f) * sg->w0 * 2.1f;
                EarthCrackParticle *pt = &fs->parts[fs->partCount++];
                pt->x = sg->x0 + (sg->x1 - sg->x0) * h + jx;
                pt->z = sg->z0 + (sg->z1 - sg->z0) * h + jz;
                pt->spawnTime = (sg->t0 + (sg->t1 - sg->t0) * h) * spreadDur;
                pt->seed = EarthCrack_Rand01(rng);
                pt->kind = (unsigned char)kind;
            }
        }
    }
}

static void EarthCrack_BakeField(VC_EarthCrackInstance *inst)
{
    // Claim an available field slot, or recycle the oldest active owner.
    int chosen = -1;
    for (int i = 0; i < VC_EARTH_CRACK_FIELD_SLOTS; i++) {
        int owner = s_earthCrackFields[i].ownerId;
        bool alive = false;
        if (owner > 0) {
            for (int j = 0; j < VC_EARTH_CRACK_MAX_INSTANCES; j++) {
                if (s_earthCrackInstances[j].active && s_earthCrackInstances[j].id == owner) {
                    alive = true;
                    break;
                }
            }
        }
        if (!alive) { chosen = i; break; }
    }
    if (chosen < 0) {
        float maxAge = -1.0f;
        int victimInst = -1;
        for (int j = 0; j < VC_EARTH_CRACK_MAX_INSTANCES; j++) {
            VC_EarthCrackInstance *cand = &s_earthCrackInstances[j];
            if (!cand->active || cand->id == inst->id || cand->fieldSlot < 0) continue;
            if (cand->timer > maxAge) {
                maxAge = cand->timer;
                chosen = cand->fieldSlot;
                victimInst = j;
            }
        }
        if (victimInst >= 0) s_earthCrackInstances[victimInst].fieldSlot = -1;
    }
    if (chosen < 0) {
        inst->fieldSlot = -1;
        inst->fieldDirty = false;
        return;
    }

    EarthCrackFieldSlot *fs = &s_earthCrackFields[chosen];
    fs->ownerId = inst->id;
    fs->segCount = 0;
    fs->partCount = 0;

    const VFX_EarthCrackConfig *cfg = &inst->config;
    unsigned int rng = EarthCrack_Hash((unsigned int)cfg->seed ^ 0x9e3779b9u);
    float jag = Clamp(cfg->jaggedness, 0.1f, 2.0f);
    float brFactor = Clamp((float)cfg->subBranchDensity / 3.0f, 0.0f, 2.0f);
    float mainHalfW = fmaxf(cfg->mainWidth * 0.5f, 0.03f);
    bool lin = cfg->linearSpread;
    const float kTau = 6.2831853f;

    if (cfg->mode == VFX_EARTH_CRACK_MODE_RADIAL_POINT) {
        float cx = cfg->source.x;
        float cz = cfg->source.z;
        float reach = fmaxf(cfg->length, 0.6f);
        int spokes = cfg->radialBranchCount;
        if (spokes < 3) spokes = 3;
        if (spokes > 12) spokes = 12;
        float a0 = EarthCrack_Rand01(&rng) * kTau;

        // Core impact pit seed
        EarthCrack_PushBakeSeg(fs, cx - 0.02f, cz - 0.02f, cx + 0.03f, cz + 0.02f,
                               mainHalfW * 0.95f, mainHalfW * 0.95f, 0.0f, 0.025f, 0.5f);

        // Primary fractal spokes with recursive 2-level Y-splits — record their exact
        // world positions at ring fractions so cross-cracks ALWAYS connect spoke-to-spoke
        // (zero floating orphan dashes in mid-air).
        float spokePts[12][3][2];
        float spokeAngs[12];
        int spokeIdx = 0;
        for (int i = 0; i < spokes; i++) {
            float ang = a0 + ((float)i + (EarthCrack_Rand01(&rng) - 0.5f) * 0.42f) / (float)spokes * kTau;
            float sLen = reach * (0.58f + EarthCrack_Rand01(&rng) * 0.56f);
            float sW = mainHalfW * (0.62f + EarthCrack_Rand01(&rng) * 0.46f);
            int beforeSeg = fs->segCount;
            EarthCrack_BakeWalk(fs, &rng, cx, cz, ang, sLen, sW, 0.0f, 0, reach, brFactor, jag, lin);
            spokeAngs[spokeIdx] = ang;
            static const float kSnapR[3] = { 0.17f, 0.37f, 0.60f };
            for (int ri = 0; ri < 3; ri++) {
                float targetR = kSnapR[ri] * reach;
                float bestD = 1e9f;
                float bx = cx + cosf(ang) * targetR;
                float bz = cz + sinf(ang) * targetR;
                for (int si = beforeSeg; si < fs->segCount; si++) {
                    float d = hypotf(fs->segs[si].x1 - cx, fs->segs[si].z1 - cz);
                    float diff = fabsf(d - targetR);
                    if (diff < bestD) {
                        bestD = diff;
                        bx = fs->segs[si].x1;
                        bz = fs->segs[si].z1;
                    }
                }
                spokePts[spokeIdx][ri][0] = bx;
                spokePts[spokeIdx][ri][1] = bz;
            }
            spokeIdx++;
        }

        // Spoke-anchored irregular fracture cross-bridges (shattered stone plates, zero floating arcs)
        static const float kRingF[3]   = { 0.17f, 0.37f, 0.60f };
        static const float kRingW[3]   = { 0.36f, 0.24f, 0.14f };
        static const float kRingProb[3]= { 0.85f, 0.62f, 0.32f };
        for (int rIdx = 0; rIdx < 3; rIdx++) {
            float f = kRingF[rIdx];
            for (int i = 0; i < spokeIdx; i++) {
                if (EarthCrack_Rand01(&rng) >= kRingProb[rIdx]) continue;
                int j = (i + 1) % spokeIdx;
                float ax = spokePts[i][rIdx][0], az = spokePts[i][rIdx][1];
                float bx = spokePts[j][rIdx][0], bz = spokePts[j][rIdx][1];
                float dx = bx - ax, dz = bz - az;
                float span = hypotf(dx, dz);
                if (span < 0.08f) continue;
                float nx = -dz / span, nz = dx / span;
                int subdiv = (rIdx == 0) ? 2 : 3;
                float tBase = f * 0.82f + 0.05f + EarthCrack_Rand01(&rng) * 0.06f;
                float px = ax, pz = az;
                for (int k = 1; k <= subdiv; k++) {
                    float u = (float)k / (float)subdiv;
                    float jOff = (k < subdiv) ? ((EarthCrack_Rand01(&rng) - 0.5f) * span * 0.22f) : 0.0f;
                    float qx = ax + dx * u + nx * jOff;
                    float qz = az + dz * u + nz * jOff;
                    float rw0 = mainHalfW * kRingW[rIdx] * (0.72f + 0.45f * (1.0f - fabsf((float)(k - 1) / (float)subdiv - 0.5f)));
                    float rw1 = mainHalfW * kRingW[rIdx] * (0.72f + 0.45f * (1.0f - fabsf(u - 0.5f)));
                    float ta = EarthCrack_ArrivalMap(fminf(0.96f, tBase + 0.03f * (float)(k - 1)), lin);
                    float tb = EarthCrack_ArrivalMap(fminf(0.98f, tBase + 0.03f * (float)k), lin);
                    EarthCrack_PushBakeSeg(fs, px, pz, qx, qz, rw0, rw1, ta, tb,
                                           0.25f + 0.5f * EarthCrack_Rand01(&rng));
                    px = qx; pz = qz;
                }
            }
        }
        (void)spokeAngs;
    } else {
        // MODE 1: Midpoint-displacement fractal fault A->B (or polyline path C)
        Vector2 pts[129];
        int pCount = 0;
        if (cfg->pathPointCount >= 2) {
            int nw = cfg->pathPointCount > 16 ? 16 : cfg->pathPointCount;
            for (int i = 0; i < nw; i++) {
                pts[pCount++] = (Vector2){ cfg->pathPoints[i].x, cfg->pathPoints[i].z };
            }
        } else {
            pts[0] = (Vector2){ cfg->source.x, cfg->source.z };
            pts[1] = (Vector2){ cfg->target.x, cfg->target.z };
            float d = hypotf(pts[1].x - pts[0].x, pts[1].y - pts[0].y);
            if (d < 0.2f) {
                pts[1].x = pts[0].x + fmaxf(cfg->length, 1.0f);
            }
            pCount = 2;
        }

        float totalL = 0.0f;
        for (int i = 1; i < pCount; i++) {
            totalL += hypotf(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y);
        }
        totalL = fmaxf(totalL, 0.3f);

        // Subdivide with midpoint displacement down to fine jagged facets
        float amp = totalL * 0.16f * jag;
        for (int lv = 0; lv < 6 && pCount < 65 && (totalL / (float)(pCount - 1)) > 0.14f; lv++) {
            Vector2 next[129];
            int nc = 0;
            next[nc++] = pts[0];
            for (int i = 1; i < pCount && nc < 127; i++) {
                Vector2 a = pts[i - 1];
                Vector2 b = pts[i];
                float dx = b.x - a.x, dy = b.y - a.y;
                float sl = hypotf(dx, dy);
                float off = (sl > 1e-4f) ? ((EarthCrack_Rand01(&rng) - 0.5f) * amp / sl) : 0.0f;
                next[nc++] = (Vector2){
                    (a.x + b.x) * 0.5f - dy * off,
                    (a.y + b.y) * 0.5f + dx * off
                };
                next[nc++] = b;
            }
            pCount = nc;
            for (int i = 0; i < pCount; i++) pts[i] = next[i];
            amp *= 0.52f;
        }

        int segN = pCount - 1;
        float mainAng = atan2f(pts[segN].y - pts[0].y, pts[segN].x - pts[0].x);
        for (int i = 0; i < segN; i++) {
            float u0 = (float)i / (float)segN;
            float u1 = (float)(i + 1) / (float)segN;
            float env0 = powf(fmaxf(0.0f, sinf(PI * Clamp(u0, 0.0f, 1.0f))), 0.65f);
            float env1 = powf(fmaxf(0.0f, sinf(PI * Clamp(u1, 0.0f, 1.0f))), 0.65f);
            float w0 = mainHalfW * (0.14f + 0.86f * env0) * (0.78f + 0.34f * sinf(u0 * 23.0f));
            float w1 = mainHalfW * (0.14f + 0.86f * env1) * (0.78f + 0.34f * sinf(u1 * 23.0f));
            float t0 = EarthCrack_ArrivalMap(u0, lin);
            float t1 = EarthCrack_ArrivalMap(u1, lin);
            EarthCrack_PushBakeSeg(fs, pts[i].x, pts[i].y, pts[i + 1].x, pts[i + 1].y,
                                   w0, w1, t0, t1, 0.35f + 0.4f * EarthCrack_Rand01(&rng));
            if (EarthCrack_Rand01(&rng) < brFactor * 0.24f) {
                float side = (EarthCrack_Rand01(&rng) < 0.5f) ? -1.0f : 1.0f;
                float bAng = mainAng + side * (0.46f + EarthCrack_Rand01(&rng) * 0.72f);
                float r2 = EarthCrack_Rand01(&rng);
                float bLen = (0.14f + r2 * r2 * 0.52f) * totalL * 0.45f;
                EarthCrack_BakeWalk(fs, &rng, pts[i + 1].x, pts[i + 1].y, bAng, bLen,
                                    w0 * 0.62f, u1, 1, totalL, brFactor, jag, lin);
            }
        }
        // Impact shatter starbursts at both origin A and terminal impact B
        for (int i = 0; i < 4; i++) {
            float lA = totalL * (0.06f + EarthCrack_Rand01(&rng) * 0.12f);
            float lB = totalL * (0.09f + EarthCrack_Rand01(&rng) * 0.16f);
            EarthCrack_BakeWalk(fs, &rng, pts[0].x, pts[0].y,
                                EarthCrack_Rand01(&rng) * kTau, lA, mainHalfW * 0.45f,
                                0.0f, 1, totalL, brFactor, jag, lin);
            EarthCrack_BakeWalk(fs, &rng, pts[segN].x, pts[segN].y,
                                EarthCrack_Rand01(&rng) * kTau, lB, mainHalfW * 0.55f,
                                0.88f, 1, totalL, brFactor, jag, lin);
        }
    }

    // Compute tight square world field bounds covering all baked segments + halo padding
    float bMinX = 1e9f, bMaxX = -1e9f, bMinZ = 1e9f, bMaxZ = -1e9f;
    float maxHW = 0.04f;
    for (int i = 0; i < fs->segCount; i++) {
        const EarthCrackBakeSeg *sg = &fs->segs[i];
        if (sg->x0 < bMinX) bMinX = sg->x0;
        if (sg->x1 < bMinX) bMinX = sg->x1;
        if (sg->x0 > bMaxX) bMaxX = sg->x0;
        if (sg->x1 > bMaxX) bMaxX = sg->x1;
        if (sg->z0 < bMinZ) bMinZ = sg->z0;
        if (sg->z1 < bMinZ) bMinZ = sg->z1;
        if (sg->z0 > bMaxZ) bMaxZ = sg->z0;
        if (sg->z1 > bMaxZ) bMaxZ = sg->z1;
        if (sg->w0 > maxHW) maxHW = sg->w0;
        if (sg->w1 > maxHW) maxHW = sg->w1;
    }

    float scaleF = Clamp(powf(maxHW / 0.065f, 0.55f), 0.78f, 2.60f);
    float pad = Clamp(maxHW * 2.75f + 0.14f, 0.28f, 0.68f);
    float spanX = bMaxX - bMinX;
    float spanZ = bMaxZ - bMinZ;
    float halfSpan = fmaxf(spanX, spanZ) * 0.5f + pad + 0.30f;

    inst->fieldSlot     = chosen;
    inst->fieldCenterX  = (bMinX + bMaxX) * 0.5f;
    inst->fieldCenterZ  = (bMinZ + bMaxZ) * 0.5f;
    inst->fieldHalfSpan = halfSpan;
    inst->fieldPad      = pad;
    inst->fieldMaxHalfW = maxHW;
    inst->fieldScale    = scaleF;
    inst->bakeSegCount  = fs->segCount;
    inst->fieldDirty    = true;

    EarthCrack_BuildParticlesFromBake(fs, &rng, fmaxf(cfg->spreadDuration, 0.1f), mainHalfW);
    inst->particleCount = fs->partCount;
}

// ── Physical Mathematical Ground Displacement Field ─────────────────────────

static float EarthCrack_CalcDisplacement(const VC_EarthCrackInstance *inst, float x, float z)
{
    // 1. Ultra-fast instance AABB culling
    if (x < inst->minX || x > inst->maxX || z < inst->minZ || z > inst->maxZ) {
        return 0.0f;
    }

    float currentFront = inst->activeFrontDist;
    if (currentFront <= 0.01f) return 0.0f;

    // Master lifecycle fade multiplier
    float spreadDur = fmaxf(inst->config.spreadDuration, 0.1f);
    float holdDur   = fmaxf(inst->config.holdDuration, 0.1f);
    float fadeDur   = fmaxf(inst->config.fadeDuration, 0.1f);
    float lifeScale = 1.0f;
    if (inst->timer > spreadDur + holdDur) {
        float fadeT = (inst->timer - (spreadDur + holdDur)) / fadeDur;
        lifeScale = Clamp(1.0f - fadeT, 0.0f, 1.0f);
    }
    if (lifeScale <= 0.001f) return 0.0f;

    float maxDepression = 0.0f;
    float maxUplift     = 0.0f;

    for (int i = 0; i < inst->segmentCount; i++) {
        const EarthCrackSegment *seg = &inst->segments[i];

        // 2. Fast check: segment active along propagating front
        if (seg->startArcDist > currentFront) continue;

        // 3. Fast segment AABB culling: 4 float comparisons reject 99% of segments
        if (x < seg->minX || x > seg->maxX || z < seg->minZ || z > seg->maxZ) continue;

        // 4. Point-to-segment distance using precomputed inverse length squared
        float dx = x - seg->a.x;
        float dz = z - seg->a.y;
        Vector2 ab = (Vector2){seg->b.x - seg->a.x, seg->b.y - seg->a.y};
        float t = (dx * ab.x + dz * ab.y) * seg->invLengthSq;
        t = Clamp(t, 0.0f, 1.0f);

        float arcAtPoint = seg->startArcDist + t * seg->length;
        if (arcAtPoint > currentFront) continue;

        float cx = seg->a.x + t * ab.x;
        float cz = seg->a.y + t * ab.y;
        float distSq = (x - cx) * (x - cx) + (z - cz) * (z - cz);
        float maxRSq = seg->maxRadius * seg->maxRadius;
        if (distSq >= maxRSq) continue;

        float d = sqrtf(distSq);

        // Front tapering at the needle tip
        float tipDist = currentFront - arcAtPoint;
        float tipTaper = Clamp(tipDist / 0.35f, 0.0f, 1.0f);

        float halfW = seg->halfWidthA + (seg->halfWidthB - seg->halfWidthA) * t;
        float depth = (seg->depthA + (seg->depthB - seg->depthA) * t) * lifeScale * tipTaper;

        // Profile across fissure:
        // Inside crack (d < halfW): sharp steep cleft depression
        if (d < halfW) {
            float q = d / halfW;
            float dep = depth * (1.0f - q * q);
            if (dep > maxDepression) maxDepression = dep;
        }
        // Uplifted shoulder (halfW <= d < maxRadius): slight tectonic lip heaving UP
        else {
            float qLip = (d - halfW) / (seg->maxRadius - halfW); // in [0, 1]
            float up = depth * 0.25f * sinf(PI * qLip);
            if (up > maxUplift) maxUplift = up;
        }
    }

    if (maxDepression > 0.0005f) {
        return -maxDepression;
    }
    return maxUplift;
}

// ── Global Ground Displacement Query (Queried by MapManager_GetGroundHeightAt) ──

float VC_EarthCrack_GetGroundDisplacementAt(float x, float z)
{
    float totalDY = 0.0f;
    for (int instIdx = 0; instIdx < VC_EARTH_CRACK_MAX_INSTANCES; instIdx++) {
        const VC_EarthCrackInstance *inst = &s_earthCrackInstances[instIdx];
        if (!inst->active) continue;
        if (x < inst->minX || x > inst->maxX || z < inst->minZ || z > inst->maxZ) continue;
        float dY = EarthCrack_CalcDisplacement(inst, x, z);
        if (fabsf(dY) > fabsf(totalDY)) totalDY = dY;
    }
    float swDY = VC_SeismicWave_GetGroundDisplacementAt(x, z);
    if (fabsf(swDY) > fabsf(totalDY)) totalDY = swDY;
    return totalDY;
}

// ── Primary Ground Wave Uniform Query ────────────────────────────────────────

bool VC_EarthCrack_GetPrimaryWaveData(Vector4 *outOriginDir, Vector4 *outWaveParams, Vector4 *outWaveProfile)
{
    // Do not activate waveActive on terrain shaders for earth cracks:
    // Terrain shaders use finite-difference normal shading over a wide radius (eps = 0.3m),
    // which turns localized sharp crack fissures into muddy, blurry 1.5m airbrushed smudges.
    // Sharp crack geometry is rendered crisply by VC_EarthCrack_Draw3D.
    // If a seismic wave is concurrently active, forward to it:
    return VC_SeismicWave_GetPrimaryWaveData(outOriginDir, outWaveParams, outWaveProfile);
}

// ── Public Trigger API ──────────────────────────────────────────────────────

int VFX_ComposeEarthCrack(const VFX_EarthCrackConfig *cfg)
{
    if (!cfg) return -1;

    // Register on displacement slot 1 so SeismicWave (slot 0) is never clobbered
    MapManager_RegisterGroundDisplacementHook(1, VC_EarthCrack_GetGroundDisplacementAt);
    MapManager_SetGroundWaveParamsHook(VC_EarthCrack_GetPrimaryWaveData);

    int slot = -1;
    for (int i = 0; i < VC_EARTH_CRACK_MAX_INSTANCES; i++) {
        if (!s_earthCrackInstances[i].active) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        float maxTimer = -1.0f;
        for (int i = 0; i < VC_EARTH_CRACK_MAX_INSTANCES; i++) {
            if (s_earthCrackInstances[i].timer > maxTimer) {
                maxTimer = s_earthCrackInstances[i].timer;
                slot = i;
            }
        }
    }
    if (slot < 0) return -1;

    VC_EarthCrackInstance *inst = &s_earthCrackInstances[slot];
    memset(inst, 0, sizeof(VC_EarthCrackInstance));
    inst->active = true;
    inst->id = s_earthCrackNextId++;
    inst->config = *cfg;

    // The handle varies repeated casts while keeping fixed-step fixtures reproducible.
    if (inst->config.seed <= 0 || inst->config.seed == 1337) {
        inst->config.seed = (int)(EarthCrack_Hash((unsigned int)inst->id ^ 0x85ebca6bu) & 0x3fffffffu) + 1;
    }

    inst->timer = 0.0f;
    inst->progress = 0.0f;
    inst->activeFrontDist = 0.0f;
    inst->fieldSlot = -1;
    inst->fieldDirty = false;

    EarthCrack_BakeSegments(inst);
    EarthCrack_BakeField(inst);
    s_activeEarthCrackCount++;

    return inst->id;
}

int VFX_ComposeEarthCrackRadial(Vector3 epicenter, float radius, const VFX_EarthCrackConfig *cfgOrNull)
{
    VFX_EarthCrackConfig cfg;
    if (cfgOrNull) cfg = *cfgOrNull;
    else cfg = VFX_EarthCrack_DefaultConfig();

    cfg.mode = VFX_EARTH_CRACK_MODE_RADIAL_POINT;
    cfg.source = epicenter;
    cfg.length = radius;
    return VFX_ComposeEarthCrack(&cfg);
}

int VFX_ComposeEarthCrackPath(const Vector3 *pathWaypoints, int count, float width, const VFX_EarthCrackConfig *cfgOrNull)
{
    if (!pathWaypoints || count < 2) return -1;
    VFX_EarthCrackConfig cfg;
    if (cfgOrNull) cfg = *cfgOrNull;
    else cfg = VFX_EarthCrack_DefaultConfig();

    cfg.mode = VFX_EARTH_CRACK_MODE_PATH_AB;
    if (width > 0.01f) cfg.mainWidth = width;
    cfg.pathPointCount = count > 16 ? 16 : count;
    for (int i = 0; i < cfg.pathPointCount; i++) cfg.pathPoints[i] = pathWaypoints[i];
    cfg.source = pathWaypoints[0];
    cfg.target = pathWaypoints[cfg.pathPointCount - 1];

    return VFX_ComposeEarthCrack(&cfg);
}

int VFX_ComposeEarthCrackAB(Vector3 start, Vector3 end, float width, const VFX_EarthCrackConfig *cfgOrNull)
{
    VFX_EarthCrackConfig cfg;
    if (cfgOrNull) cfg = *cfgOrNull;
    else cfg = VFX_EarthCrack_DefaultConfig();

    cfg.mode = VFX_EARTH_CRACK_MODE_PATH_AB;
    cfg.source = start;
    cfg.target = end;
    if (width > 0.01f) cfg.mainWidth = width;
    cfg.pathPointCount = 0;

    return VFX_ComposeEarthCrack(&cfg);
}

void VFX_KillEarthCrack(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_EARTH_CRACK_MAX_INSTANCES; i++) {
        if (s_earthCrackInstances[i].active && s_earthCrackInstances[i].id == handle) {
            int fslot = s_earthCrackInstances[i].fieldSlot;
            if (fslot >= 0 && fslot < VC_EARTH_CRACK_FIELD_SLOTS && s_earthCrackFields[fslot].ownerId == handle) {
                s_earthCrackFields[fslot].ownerId = 0;
            }
            s_earthCrackInstances[i].active = false;
            s_earthCrackInstances[i].fieldSlot = -1;
            break;
        }
    }
}

void VFX_EarthCrack_KillAll(void)
{
    for (int i = 0; i < VC_EARTH_CRACK_MAX_INSTANCES; i++) {
        s_earthCrackInstances[i].active = false;
        s_earthCrackInstances[i].fieldSlot = -1;
    }
    for (int i = 0; i < VC_EARTH_CRACK_FIELD_SLOTS; i++) {
        s_earthCrackFields[i].ownerId = 0;
    }
    s_activeEarthCrackCount = 0;
}

// ── Per-Frame Lifecycle Update ──────────────────────────────────────────────

void VC_EarthCrack_Update(float dt)
{
    if (dt <= 0.0f) return;

    // Ensure MapManager hooks remain bound
    MapManager_RegisterGroundDisplacementHook(1, VC_EarthCrack_GetGroundDisplacementAt);
    MapManager_SetGroundWaveParamsHook(VC_EarthCrack_GetPrimaryWaveData);

    int activeCount = 0;
    for (int i = 0; i < VC_EARTH_CRACK_MAX_INSTANCES; i++) {
        VC_EarthCrackInstance *inst = &s_earthCrackInstances[i];
        if (!inst->active) continue;

        inst->timer += dt;
        float spreadDur = fmaxf(inst->config.spreadDuration, 0.1f);
        float holdDur   = fmaxf(inst->config.holdDuration, 0.1f);
        float fadeDur   = fmaxf(inst->config.fadeDuration, 0.1f);
        float totalLife = spreadDur + holdDur + fadeDur;

        if (inst->timer >= totalLife) {
            if (inst->fieldSlot >= 0 && inst->fieldSlot < VC_EARTH_CRACK_FIELD_SLOTS &&
                s_earthCrackFields[inst->fieldSlot].ownerId == inst->id) {
                s_earthCrackFields[inst->fieldSlot].ownerId = 0;
            }
            inst->active = false;
            inst->fieldSlot = -1;
            continue;
        }

        // Upload dirty SDF crack fields prior to 3D rendering when GPU is ready.
        if (s_earthCrackGpuInit && inst->fieldDirty) {
            EarthCrack_UploadFieldSlot(inst);
        }

        activeCount++;
        float rawP = Clamp(inst->timer / spreadDur, 0.0f, 1.0f);
        inst->progress = inst->config.linearSpread ? rawP : EarthCrack_EaseOutCubic(rawP);
        inst->activeFrontDist = inst->totalLength * inst->progress;

        // Vegetation parting & aerodynamic ground shock along active fissure:
        if (inst->config.windShockwave && inst->timer < spreadDur + holdDur) {
            inst->windTimer += dt;
            // 1. Advancing needle tips parting grass as rupture expands:
            if (rawP < 1.0f && inst->windTimer >= 0.04f) {
                float curFront = inst->activeFrontDist;
                for (int s = 0; s < inst->segmentCount; s++) {
                    const EarthCrackSegment *seg = &inst->segments[s];
                    if (seg->startArcDist <= curFront && seg->startArcDist + seg->length >= curFront) {
                        float reach = curFront - seg->startArcDist;
                        float segT = (seg->length > 0.001f) ? reach / seg->length : 0.0f;
                        segT = Clamp(segT, 0.0f, 1.0f);
                        float tipX = seg->a.x + (seg->b.x - seg->a.x) * segT;
                        float tipZ = seg->a.y + (seg->b.y - seg->a.y) * segT;
                        float tipY = MapManager_GetGroundHeightAt(tipX, tipZ);
                        Wind_SpawnRadialBlast((Vector3){tipX, tipY, tipZ}, seg->halfWidthA * 3.8f + 0.35f, 6.0f, 0.25f);
                    }
                }
            }
            // 2. Continuous vegetation parting along opened fissure during hold:
            if (inst->windTimer >= 0.10f) {
                inst->windTimer = 0.0f;
                int step = (inst->segmentCount > 16) ? 3 : 2;
                for (int s = 0; s < inst->segmentCount; s += step) {
                    const EarthCrackSegment *seg = &inst->segments[s];
                    if (seg->startArcDist > inst->activeFrontDist) continue;
                    float midX = (seg->a.x + seg->b.x) * 0.5f;
                    float midZ = (seg->a.y + seg->b.y) * 0.5f;
                    float midY = MapManager_GetGroundHeightAt(midX, midZ);
                    Wind_SpawnRadialBlast((Vector3){midX, midY, midZ}, seg->halfWidthA * 3.2f + 0.30f, 4.2f, 0.22f);
                }
            }
        }
    }
    s_activeEarthCrackCount = activeCount;
}

// ── Ground Crack Rendering (Parallax SDF Chasm + Rock/Dust/Ember Particles) ─

static void EarthCrack_DrawFieldParticles(const VC_EarthCrackInstance *inst,
                                          Camera3D cam,
                                          Vector3 camR, Vector3 camU,
                                          float glowStrength, float lifeAlpha,
                                          Vector3 hotLin, Vector3 coreLin,
                                          Vector3 baseLin)
{
    if (!s_ecPartSh.shader.id || inst->fieldSlot < 0 || inst->fieldSlot >= VC_EARTH_CRACK_FIELD_SLOTS) return;
    const EarthCrackFieldSlot *fs = &s_earthCrackFields[inst->fieldSlot];
    if (fs->partCount <= 0) return;

    const VFX_EarthCrackConfig *cfg = &inst->config;
    bool drawRock  = cfg->emitDebris;
    bool drawDust  = cfg->emitDust;
    bool drawEmber = (glowStrength > 0.01f);
    if (!drawRock && !drawDust && !drawEmber) return;

    float scaleMul = Clamp(inst->fieldScale * 0.92f, 0.85f, 2.2f);
    float velMul   = Clamp(1.0f + (scaleMul - 1.0f) * 0.45f, 0.9f, 1.8f);
    const float g  = 8.8f;

    // Pass A: Body particles (faceted rock chips + volumetric dust puffs)
    if (drawRock || drawDust) {
        VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, false);
        if (scope.active) {
            rlDisableBackfaceCulling();
            rlEnableDepthTest();
            rlDisableDepthMask();
            rlSetTexture(0);
            BeginShaderMode(s_ecPartSh.shader);
            if (s_ecPartSh.locGlowStrength >= 0) SetShaderValue(s_ecPartSh.shader, s_ecPartSh.locGlowStrength, &glowStrength, SHADER_UNIFORM_FLOAT);
            if (s_ecPartSh.locHotColor >= 0)     SetShaderValue(s_ecPartSh.shader, s_ecPartSh.locHotColor, &hotLin, SHADER_UNIFORM_VEC3);
            if (s_ecPartSh.locCoreColor >= 0)    SetShaderValue(s_ecPartSh.shader, s_ecPartSh.locCoreColor, &coreLin, SHADER_UNIFORM_VEC3);

            if (drawRock) {
                int kindRock = 0;
                if (s_ecPartSh.locPartKind >= 0) SetShaderValue(s_ecPartSh.shader, s_ecPartSh.locPartKind, &kindRock, SHADER_UNIFORM_INT);
                rlBegin(RL_QUADS);
                for (int i = 0; i < fs->partCount; i++) {
                    const EarthCrackParticle *pt = &fs->parts[i];
                    if (pt->kind != 0) continue;
                    float age = inst->timer - pt->spawnTime;
                    if (age <= 0.0f) continue;

                    float r1 = EarthCrack_PartHash(pt->seed, 1.0f);
                    float r2 = EarthCrack_PartHash(pt->seed, 2.0f);
                    float r3 = EarthCrack_PartHash(pt->seed, 3.0f);
                    float r4 = EarthCrack_PartHash(pt->seed, 4.0f);
                    float r5 = EarthCrack_PartHash(pt->seed, 5.0f);
                    float r6 = EarthCrack_PartHash(pt->seed, 6.0f);
                    float r7 = EarthCrack_PartHash(pt->seed, 7.0f);
                    float r8 = EarthCrack_PartHash(pt->seed, 8.0f);

                    float dx = cosf(r1 * 6.2831853f);
                    float dz = sinf(r1 * 6.2831853f);
                    float vy = (1.15f + r2 * r8 * 3.8f) * velMul;
                    float tFlight = vy * 2.0f / g;
                    float t = fminf(age, tFlight);
                    float wx = pt->x + dx * (0.20f + r3 * 0.95f) * velMul * t;
                    float wz = pt->z + dz * (0.20f + r3 * 0.95f) * velMul * t;
                    float gY = EarthFracture_ReceiverY(wx, wz);
                    float wy = gY + fmaxf(0.03f, vy * t - 0.5f * g * t * t + 0.04f);
                    float sz = (0.014f + powf(r4, 3.0f) * 0.048f) * scaleMul;
                    float spin = r5 * 6.2831853f + t * (r6 - 0.5f) * 18.0f;
                    float cs = cosf(spin), sn = sinf(spin);
                    float shade = 0.45f + r7 * 0.72f;
                    unsigned char cr = (unsigned char)Clamp(baseLin.x * shade * 255.0f, 0.0f, 255.0f);
                    unsigned char cg = (unsigned char)Clamp(baseLin.y * shade * 255.0f, 0.0f, 255.0f);
                    unsigned char cb = (unsigned char)Clamp(baseLin.z * shade * 255.0f, 0.0f, 255.0f);
                    unsigned char ca = (unsigned char)Clamp(lifeAlpha * 255.0f, 0.0f, 255.0f);

                    Vector3 rx = Vector3Scale(Vector3Add(Vector3Scale(camR, cs), Vector3Scale(camU, -sn)), sz);
                    Vector3 ry = Vector3Scale(Vector3Add(Vector3Scale(camR, sn), Vector3Scale(camU,  cs)), sz);
                    Vector3 center = { wx, wy, wz };
                    rlCheckRenderBatchLimit(4);
                    rlColor4ub(cr, cg, cb, ca); rlTexCoord2f(-1.0f, -1.0f); rlVertex3f(center.x - rx.x - ry.x, center.y - rx.y - ry.y, center.z - rx.z - ry.z);
                    rlColor4ub(cr, cg, cb, ca); rlTexCoord2f( 1.0f, -1.0f); rlVertex3f(center.x + rx.x - ry.x, center.y + rx.y - ry.y, center.z + rx.z - ry.z);
                    rlColor4ub(cr, cg, cb, ca); rlTexCoord2f( 1.0f,  1.0f); rlVertex3f(center.x + rx.x + ry.x, center.y + rx.y + ry.y, center.z + rx.z + ry.z);
                    rlColor4ub(cr, cg, cb, ca); rlTexCoord2f(-1.0f,  1.0f); rlVertex3f(center.x - rx.x + ry.x, center.y - rx.y + ry.y, center.z - rx.z + ry.z);
                }
                rlEnd();
                rlDrawRenderBatchActive();
            }

            if (drawDust) {
                int kindDust = 1;
                if (s_ecPartSh.locPartKind >= 0) SetShaderValue(s_ecPartSh.shader, s_ecPartSh.locPartKind, &kindDust, SHADER_UNIFORM_INT);
                float dr = Clamp(baseLin.x * 1.25f + 0.14f, 0.0f, 1.0f);
                float dg = Clamp(baseLin.y * 1.25f + 0.14f, 0.0f, 1.0f);
                float db = Clamp(baseLin.z * 1.25f + 0.14f, 0.0f, 1.0f);
                unsigned char cr = (unsigned char)(dr * 255.0f);
                unsigned char cg = (unsigned char)(dg * 255.0f);
                unsigned char cb = (unsigned char)(db * 255.0f);
                rlBegin(RL_QUADS);
                for (int i = 0; i < fs->partCount; i++) {
                    const EarthCrackParticle *pt = &fs->parts[i];
                    if (pt->kind != 1) continue;
                    float age = inst->timer - pt->spawnTime;
                    if (age <= 0.0f) continue;

                    float r1 = EarthCrack_PartHash(pt->seed, 1.0f);
                    float r2 = EarthCrack_PartHash(pt->seed, 2.0f);
                    float r3 = EarthCrack_PartHash(pt->seed, 3.0f);
                    float r4 = EarthCrack_PartHash(pt->seed, 4.0f);
                    float life = 1.4f + r2 * 1.8f;
                    if (age >= life) continue;

                    float u = age / life;
                    float dx = cosf(r1 * 6.2831853f);
                    float dz = sinf(r1 * 6.2831853f);
                    float wx = pt->x + dx * 0.65f * scaleMul * (1.0f - expf(-age * 2.5f)) * r3;
                    float wz = pt->z + dz * 0.65f * scaleMul * (1.0f - expf(-age * 2.5f)) * r3;
                    float gY = EarthFracture_ReceiverY(wx, wz);
                    float wy = gY + 0.12f + 0.65f * scaleMul * (1.0f - expf(-age * 1.4f)) * r4;
                    float sz = (0.12f + 0.36f * sqrtf(u)) * scaleMul;
                    float a = fminf(age * 8.0f, 1.0f) * (1.0f - u) * (1.0f - u) * 0.22f * lifeAlpha;
                    unsigned char ca = (unsigned char)Clamp(a * 255.0f, 0.0f, 255.0f);
                    if (ca <= 1) continue;

                    Vector3 rx = Vector3Scale(camR, sz);
                    Vector3 ry = Vector3Scale(camU, sz);
                    Vector3 center = { wx, wy, wz };
                    rlCheckRenderBatchLimit(4);
                    rlColor4ub(cr, cg, cb, ca); rlTexCoord2f(-1.0f, -1.0f); rlVertex3f(center.x - rx.x - ry.x, center.y - rx.y - ry.y, center.z - rx.z - ry.z);
                    rlColor4ub(cr, cg, cb, ca); rlTexCoord2f( 1.0f, -1.0f); rlVertex3f(center.x + rx.x - ry.x, center.y + rx.y - ry.y, center.z + rx.z - ry.z);
                    rlColor4ub(cr, cg, cb, ca); rlTexCoord2f( 1.0f,  1.0f); rlVertex3f(center.x + rx.x + ry.x, center.y + rx.y + ry.y, center.z + rx.z + ry.z);
                    rlColor4ub(cr, cg, cb, ca); rlTexCoord2f(-1.0f,  1.0f); rlVertex3f(center.x - rx.x + ry.x, center.y - rx.y + ry.y, center.z - rx.z + ry.z);
                }
                rlEnd();
                rlDrawRenderBatchActive();
            }

            EndShaderMode();
            rlEnableDepthMask();
            rlEnableBackfaceCulling();
            VFXRender_EndDraw(&scope);
        }
    }

    // Pass B: Additive glowing ember sparks rising from molten/Qi fissures
    if (drawEmber) {
        VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_EMISSION, VFX_SURFACE_ADDITIVE, false);
        if (scope.active) {
            rlDisableBackfaceCulling();
            rlEnableDepthTest();
            rlDisableDepthMask();
            rlSetTexture(0);
            BeginShaderMode(s_ecPartSh.shader);
            int kindEmber = 2;
            if (s_ecPartSh.locPartKind >= 0)     SetShaderValue(s_ecPartSh.shader, s_ecPartSh.locPartKind, &kindEmber, SHADER_UNIFORM_INT);
            if (s_ecPartSh.locGlowStrength >= 0) SetShaderValue(s_ecPartSh.shader, s_ecPartSh.locGlowStrength, &glowStrength, SHADER_UNIFORM_FLOAT);
            if (s_ecPartSh.locHotColor >= 0)     SetShaderValue(s_ecPartSh.shader, s_ecPartSh.locHotColor, &hotLin, SHADER_UNIFORM_VEC3);
            if (s_ecPartSh.locCoreColor >= 0)    SetShaderValue(s_ecPartSh.shader, s_ecPartSh.locCoreColor, &coreLin, SHADER_UNIFORM_VEC3);

            rlBegin(RL_QUADS);
            for (int i = 0; i < fs->partCount; i++) {
                const EarthCrackParticle *pt = &fs->parts[i];
                if (pt->kind != 2) continue;
                float age = inst->timer - pt->spawnTime;
                if (age <= 0.0f) continue;

                float r1 = EarthCrack_PartHash(pt->seed, 1.0f);
                float r2 = EarthCrack_PartHash(pt->seed, 2.0f);
                float r3 = EarthCrack_PartHash(pt->seed, 3.0f);
                float r4 = EarthCrack_PartHash(pt->seed, 4.0f);
                float r6 = EarthCrack_PartHash(pt->seed, 6.0f);
                if (age > 3.0f && r6 < 0.70f) continue;

                float life = 0.70f + r2 * 1.80f;
                float m = fmodf(age, life);
                float u = m / life;
                float dx = cosf(r1 * 6.2831853f);
                float dz = sinf(r1 * 6.2831853f);
                float wx = pt->x + dx * 0.28f * scaleMul * m + sinf(m * 5.0f + pt->seed * 40.0f) * 0.08f * scaleMul * u;
                float wz = pt->z + dz * 0.28f * scaleMul * m + cosf(m * 4.0f + pt->seed * 30.0f) * 0.08f * scaleMul * u;
                float gY = EarthFracture_ReceiverY(wx, wz);
                float wy = gY + m * (0.28f + r3 * 1.15f) * scaleMul;
                float sz = (0.022f + r4 * 0.036f) * scaleMul;
                float a = (1.0f - u) * fminf(m * 9.0f, 1.0f) * lifeAlpha;
                unsigned char ca = (unsigned char)Clamp(a * 255.0f, 0.0f, 255.0f);
                if (ca <= 1) continue;

                Vector3 rx = Vector3Scale(camR, sz);
                Vector3 ry = Vector3Scale(camU, sz);
                Vector3 center = { wx, wy, wz };
                rlCheckRenderBatchLimit(4);
                rlColor4ub(255, 255, 255, ca); rlTexCoord2f(-1.0f, -1.0f); rlVertex3f(center.x - rx.x - ry.x, center.y - rx.y - ry.y, center.z - rx.z - ry.z);
                rlColor4ub(255, 255, 255, ca); rlTexCoord2f( 1.0f, -1.0f); rlVertex3f(center.x + rx.x - ry.x, center.y + rx.y - ry.y, center.z + rx.z - ry.z);
                rlColor4ub(255, 255, 255, ca); rlTexCoord2f( 1.0f,  1.0f); rlVertex3f(center.x + rx.x + ry.x, center.y + rx.y + ry.y, center.z + rx.z + ry.z);
                rlColor4ub(255, 255, 255, ca); rlTexCoord2f(-1.0f,  1.0f); rlVertex3f(center.x - rx.x + ry.x, center.y - rx.y + ry.y, center.z - rx.z + ry.z);
            }
            rlEnd();
            rlDrawRenderBatchActive();
            EndShaderMode();
            rlEnableDepthMask();
            rlEnableBackfaceCulling();
            VFXRender_EndDraw(&scope);
        }
    }
    (void)cam;
}

static void EarthCrack_EmitFieldGrid(const VC_EarthCrackInstance *inst)
{
    const int grid = 16;
    float cx = inst->fieldCenterX;
    float cz = inst->fieldCenterZ;
    float hs = inst->fieldHalfSpan;
    float step = (hs * 2.0f) / (float)grid;
    float ys[17][17];
    for (int gz = 0; gz <= grid; gz++) {
        float wz = (cz - hs) + (float)gz * step;
        for (int gx = 0; gx <= grid; gx++) {
            float wx = (cx - hs) + (float)gx * step;
            ys[gz][gx] = EarthFracture_ReceiverY(wx, wz) + 0.012f;
        }
    }
    rlBegin(RL_QUADS);
    for (int gz = 0; gz < grid; gz++) {
        float lz0 = -hs + (float)gz * step;
        float lz1 = lz0 + step;
        float wz0 = cz + lz0;
        float wz1 = cz + lz1;
        for (int gx = 0; gx < grid; gx++) {
            float lx0 = -hs + (float)gx * step;
            float lx1 = lx0 + step;
            float wx0 = cx + lx0;
            float wx1 = cx + lx1;
            rlCheckRenderBatchLimit(4);
            rlColor4ub(255, 255, 255, 255);
            rlTexCoord2f(lx0, lz0); rlVertex3f(wx0, ys[gz][gx],         wz0);
            rlTexCoord2f(lx0, lz1); rlVertex3f(wx0, ys[gz + 1][gx],     wz1);
            rlTexCoord2f(lx1, lz1); rlVertex3f(wx1, ys[gz + 1][gx + 1], wz1);
            rlTexCoord2f(lx1, lz0); rlVertex3f(wx1, ys[gz][gx + 1],     wz0);
        }
    }
    rlEnd();
}

void VC_EarthCrack_Draw3D(Camera3D cam)
{
    if (s_activeEarthCrackCount <= 0) return;
    EarthCrack_EnsureGpuResources();

    // Camera orthonormal world basis for exact world-space ray reconstruction
    // inside earth_crack_field.fs and billboard particle orientation.
    Vector3 camF = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    if (Vector3LengthSqr(camF) < 1e-6f) camF = (Vector3){ 0.0f, -0.7f, -0.7f };
    Vector3 camR = Vector3Normalize(Vector3CrossProduct(camF, cam.up));
    if (Vector3LengthSqr(camR) < 1e-6f) camR = (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 camU = Vector3Normalize(Vector3CrossProduct(camR, camF));

    Vector3 sunRaw = Environment_GetSunDirection();
    Vector3 sunToSky = (Vector3){ -sunRaw.x, -sunRaw.y, -sunRaw.z };
    if (Vector3LengthSqr(sunToSky) < 1e-5f || sunToSky.y < 0.18f) {
        sunToSky = Vector3Normalize((Vector3){ -0.60f, 0.55f, -0.35f });
    } else {
        sunToSky = Vector3Normalize(sunToSky);
    }

    // Upload any field slots queued after the last Update() before drawing.
    for (int instIdx = 0; instIdx < VC_EARTH_CRACK_MAX_INSTANCES; instIdx++) {
        VC_EarthCrackInstance *inst = &s_earthCrackInstances[instIdx];
        if (inst->active && inst->fieldDirty) {
            EarthCrack_UploadFieldSlot(inst);
        }
    }

    bool canUseField = (s_ecFieldSh.shader.id != 0 && s_earthCrackNoiseTex.id != 0);

    for (int instIdx = 0; instIdx < VC_EARTH_CRACK_MAX_INSTANCES; instIdx++) {
        const VC_EarthCrackInstance *inst = &s_earthCrackInstances[instIdx];
        if (!inst->active || inst->segmentCount <= 0) continue;

        float spreadDur = fmaxf(inst->config.spreadDuration, 0.1f);
        float holdDur   = fmaxf(inst->config.holdDuration, 0.1f);
        float fadeDur   = fmaxf(inst->config.fadeDuration, 0.1f);
        float totalLife = spreadDur + holdDur + fadeDur;
        if (inst->timer >= totalLife) continue;

        float lifeAlpha = 1.0f;
        if (inst->timer > spreadDur + holdDur) {
            float fadeT = (inst->timer - (spreadDur + holdDur)) / fadeDur;
            lifeAlpha = Clamp(1.0f - fadeT, 0.0f, 1.0f);
        }
        if (lifeAlpha <= 0.001f) continue;

        const VFX_EarthCrackConfig *cfg = &inst->config;
        bool useField = canUseField &&
                        inst->fieldSlot >= 0 &&
                        inst->fieldSlot < VC_EARTH_CRACK_FIELD_SLOTS &&
                        s_earthCrackFields[inst->fieldSlot].tex.id != 0;

        if (useField) {
            const EarthCrackFieldSlot *fs = &s_earthCrackFields[inst->fieldSlot];
            float glowStrength = (cfg->veinGlowIntensity > 0.05f) ? (cfg->veinGlowIntensity * 0.36f) : 0.0f;
            Vector3 baseLin = EarthCrack_ToLinearVec3(cfg->soilColor);
            Vector3 rockLin = EarthCrack_ToLinearVec3(cfg->rockColor);
            Vector3 hotLin  = EarthCrack_ToLinearVec3(cfg->glowColor);
            Vector3 coreLin = EarthCrack_ToLinearVec3(cfg->leadFrontColor);
            float visualDepth = Clamp(cfg->depth * 2.25f, 0.08f, 0.72f);
            float openDur = Clamp(spreadDur * 0.34f, 0.10f, 0.28f);
            float warpAmp = 0.046f * inst->fieldScale;
            float texelW = (inst->fieldHalfSpan * 2.0f) / (float)VC_EARTH_CRACK_FIELD_RES;
            float shockOn = (cfg->mode == VFX_EARTH_CRACK_MODE_RADIAL_POINT) ? 1.0f : 0.0f;
            Vector2 shockOrigin = {
                cfg->source.x - inst->fieldCenterX,
                cfg->source.z - inst->fieldCenterZ
            };
            float fieldParams[4] = { inst->fieldHalfSpan, inst->fieldPad, inst->fieldMaxHalfW, visualDepth };
            float timing[4]      = { inst->timer, spreadDur, openDur, lifeAlpha };
            float styleParams[4] = { glowStrength, (float)GetTime(), shockOn, fmaxf(cfg->length, 0.6f) };
            float passBody[4]    = { 0.0f, warpAmp, texelW, inst->fieldScale };
            float passEmit[4]    = { 1.0f, warpAmp, texelW, inst->fieldScale };

            // Pass 1: Unified parallax-marched rock chasm + molten/Qi interior + AO + shock ring
            {
                VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, false);
                if (scope.active) {
                    rlDisableBackfaceCulling();
                    rlEnableDepthTest();
                    rlDisableDepthMask();
                    BeginShaderMode(s_ecFieldSh.shader);
                    if (s_ecFieldSh.locCrackField >= 0)  SetShaderValueTexture(s_ecFieldSh.shader, s_ecFieldSh.locCrackField, fs->tex);
                    if (s_ecFieldSh.locRockNoise >= 0)   SetShaderValueTexture(s_ecFieldSh.shader, s_ecFieldSh.locRockNoise, s_earthCrackNoiseTex);
                    if (s_ecFieldSh.locFieldParams >= 0) SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locFieldParams, fieldParams, SHADER_UNIFORM_VEC4);
                    if (s_ecFieldSh.locTiming >= 0)      SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locTiming, timing, SHADER_UNIFORM_VEC4);
                    if (s_ecFieldSh.locCamR >= 0)        SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locCamR, &camR, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locCamU >= 0)        SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locCamU, &camU, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locCamF >= 0)        SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locCamF, &camF, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locSunDir >= 0)      SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locSunDir, &sunToSky, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locBaseColor >= 0)   SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locBaseColor, &baseLin, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locRockColor >= 0)   SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locRockColor, &rockLin, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locHotColor >= 0)    SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locHotColor, &hotLin, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locCoreColor >= 0)   SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locCoreColor, &coreLin, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locStyleParams >= 0) SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locStyleParams, styleParams, SHADER_UNIFORM_VEC4);
                    if (s_ecFieldSh.locPassParams >= 0)  SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locPassParams, passBody, SHADER_UNIFORM_VEC4);
                    if (s_ecFieldSh.locShockOrigin >= 0) SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locShockOrigin, &shockOrigin, SHADER_UNIFORM_VEC2);
                    rlSetTexture(fs->tex.id);
                    EarthCrack_EmitFieldGrid(inst);
                    rlDrawRenderBatchActive();
                    rlSetTexture(0);
                    EndShaderMode();
                    rlEnableDepthMask();
                    rlEnableBackfaceCulling();
                    VFXRender_EndDraw(&scope);
                }
            }

            // Pass 2: Additive soft outer glow halo & tearing front flash (glowing styles only)
            if (glowStrength > 0.01f) {
                VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_EMISSION, VFX_SURFACE_ADDITIVE, false);
                if (scope.active) {
                    rlDisableBackfaceCulling();
                    rlEnableDepthTest();
                    rlDisableDepthMask();
                    BeginShaderMode(s_ecFieldSh.shader);
                    if (s_ecFieldSh.locCrackField >= 0)  SetShaderValueTexture(s_ecFieldSh.shader, s_ecFieldSh.locCrackField, fs->tex);
                    if (s_ecFieldSh.locRockNoise >= 0)   SetShaderValueTexture(s_ecFieldSh.shader, s_ecFieldSh.locRockNoise, s_earthCrackNoiseTex);
                    if (s_ecFieldSh.locFieldParams >= 0) SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locFieldParams, fieldParams, SHADER_UNIFORM_VEC4);
                    if (s_ecFieldSh.locTiming >= 0)      SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locTiming, timing, SHADER_UNIFORM_VEC4);
                    if (s_ecFieldSh.locCamR >= 0)        SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locCamR, &camR, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locCamU >= 0)        SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locCamU, &camU, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locCamF >= 0)        SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locCamF, &camF, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locSunDir >= 0)      SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locSunDir, &sunToSky, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locBaseColor >= 0)   SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locBaseColor, &baseLin, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locRockColor >= 0)   SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locRockColor, &rockLin, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locHotColor >= 0)    SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locHotColor, &hotLin, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locCoreColor >= 0)   SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locCoreColor, &coreLin, SHADER_UNIFORM_VEC3);
                    if (s_ecFieldSh.locStyleParams >= 0) SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locStyleParams, styleParams, SHADER_UNIFORM_VEC4);
                    if (s_ecFieldSh.locPassParams >= 0)  SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locPassParams, passEmit, SHADER_UNIFORM_VEC4);
                    if (s_ecFieldSh.locShockOrigin >= 0) SetShaderValue(s_ecFieldSh.shader, s_ecFieldSh.locShockOrigin, &shockOrigin, SHADER_UNIFORM_VEC2);
                    rlSetTexture(fs->tex.id);
                    EarthCrack_EmitFieldGrid(inst);
                    rlDrawRenderBatchActive();
                    rlSetTexture(0);
                    EndShaderMode();
                    rlEnableDepthMask();
                    rlEnableBackfaceCulling();
                    VFXRender_EndDraw(&scope);
                }
            }

            // Pass 3: Synchronized rock chips, dust puffs, and rising embers along crack segments
            EarthCrack_DrawFieldParticles(inst, cam, camR, camU, glowStrength, lifeAlpha, hotLin, coreLin, baseLin);
            continue;
        }

        // ── Fallback Ribbon Renderer (if field slots exhausted or shader failed) ──
        float currentFront = inst->activeFrontDist;
        if (currentFront <= 0.01f) continue;

        Color colSoil  = cfg->soilColor;
        Color colRock  = cfg->rockColor;
        Color colAbyss = (Color){6, 5, 4, 255}; // Deep dark crevice abyss void
        Color colGlow  = cfg->glowColor;

        Vector3 sun = Environment_GetSunDirection();
        // Sun-side lip is pale broken rock, shade-side lip is dark rock —
        // strong cross-slope contrast is what sells the chasm depth.
        Color darkLip = ColorLerp(colRock, colSoil, 0.32f);
        Color lightLip = ColorLerp(colSoil, (Color){205, 172, 132, 255}, 0.30f);
        Color stainCol = ColorLerp(colSoil, colAbyss, 0.48f); // AO/soil stain skirt
        Shader fracture = EarthFracture_Begin();
        rlBegin(RL_QUADS);
        for (int i = 0; i < inst->segmentCount; i++) {
            const EarthCrackSegment *seg = &inst->segments[i];
            if (seg->startArcDist > currentFront) continue;

            float reach = currentFront - seg->startArcDist;
            float segP = (seg->length > 0.0001f) ? reach / seg->length : 1.0f;
            segP = Clamp(segP, 0.0f, 1.0f);
            if (segP <= 0.001f) continue;

            Vector2 pa = seg->a;
            Vector2 pb = (Vector2){
                seg->a.x + (seg->b.x - seg->a.x) * segP,
                seg->a.y + (seg->b.y - seg->a.y) * segP
            };

            float hwA = seg->halfWidthA * Clamp(reach / 0.13f, 0.0f, 1.0f);
            float endReach = reach - seg->length * segP;
            float hwB = Lerp(seg->halfWidthA, seg->halfWidthB, segP) *
                        Clamp(endReach / 0.13f, 0.0f, 1.0f);
            Vector2 normA = seg->normalA;
            Vector2 normB = seg->normalB;
            if (segP < 1.0f) {
                Vector2 nInterp = (Vector2){
                    seg->normalA.x + (seg->normalB.x - seg->normalA.x) * segP,
                    seg->normalA.y + (seg->normalB.y - seg->normalA.y) * segP
                };
                float nLen = sqrtf(nInterp.x * nInterp.x + nInterp.y * nInterp.y);
                if (nLen > 0.001f) normB = (Vector2){nInterp.x / nLen, nInterp.y / nLen};
            }

            float tipAlphaA = (hwA < 0.024f) ? Clamp(hwA / 0.024f, 0.0f, 1.0f) : 1.0f;
            float tipAlphaB = (hwB < 0.024f) ? Clamp(hwB / 0.024f, 0.0f, 1.0f) : 1.0f;

            float depthA = seg->depthA * lifeAlpha * tipAlphaA;
            float depthB = (seg->depthA + (seg->depthB - seg->depthA) * segP) * lifeAlpha * tipAlphaB;
            float heaveA = depthA * 0.30f;
            float heaveB = depthB * 0.30f;
            // Per-segment plate tilt: left/right lips heave independently so
            // the shoulders read as tilted rock plates, not a uniform ridge.
            float plateL = 0.70f + 0.60f * (EarthCrack_Noise2(i, 401, cfg->seed) * 0.5f + 0.5f);
            float plateR = 0.70f + 0.60f * (EarthCrack_Noise2(i, 402, cfg->seed) * 0.5f + 0.5f);

            // Keep the dark floor on the receiver. Raised outer shelves supply
            // relief while allowing grass, character and terrain depth to occlude it.
            // Outer skirt verts (index 0/7) carry the AO soil stain and REUSE
            // the Y of their inner neighbour — no extra height samples.
            static const float across[] = {-2.35f, -1.35f, -0.78f, -0.38f, 0.38f, 0.78f, 1.35f, 2.35f};
            const float liftA[] = {0.0f, 0.006f, heaveA * plateL + 0.014f, 0.004f, 0.004f, heaveA * plateR + 0.014f, 0.006f, 0.0f};
            const float liftB[] = {0.0f, 0.006f, heaveB * plateL + 0.014f, 0.004f, 0.004f, heaveB * plateR + 0.014f, 0.006f, 0.0f};
            Vector3 a[8], b[8];
            for (int j = 0; j < 8; j++) {
                a[j] = (Vector3){pa.x + normA.x * hwA * across[j], 0.0f,
                                 pa.y + normA.y * hwA * across[j]};
                b[j] = (Vector3){pb.x + normB.x * hwB * across[j], 0.0f,
                                 pb.y + normB.y * hwB * across[j]};
                if (j >= 1 && j <= 6) {
                    a[j].y = EarthFracture_ReceiverY(a[j].x, a[j].z) + liftA[j];
                    b[j].y = EarthFracture_ReceiverY(b[j].x, b[j].z) + liftB[j];
                }
            }
            a[0].y = a[1].y - 0.0015f; a[7].y = a[6].y - 0.0015f;
            b[0].y = b[1].y - 0.0015f; b[7].y = b[6].y - 0.0015f;

            float towardLeft = Clamp(normA.x * sun.x + normA.y * sun.z, -1.0f, 1.0f);
            Color left = ColorLerp(darkLip, lightLip, 0.5f + 0.46f * towardLeft);
            Color right = ColorLerp(darkLip, lightLip, 0.5f - 0.46f * towardLeft);
            Color cross[] = {stainCol, stainCol, left, colAbyss, colAbyss, right, stainCol, stainCol};
            const float opacity[] = {0.0f, 0.42f, 0.94f, 1.0f, 1.0f, 0.94f, 0.42f, 0.0f};
            float arcA = seg->startArcDist;
            float arcB = arcA + seg->length * segP;
            for (int j = 0; j < 7; j++) {
                Color a0 = Fade(cross[j], lifeAlpha * tipAlphaA * opacity[j]);
                Color a1 = Fade(cross[j+1], lifeAlpha * tipAlphaA * opacity[j+1]);
                Color b0 = Fade(cross[j], lifeAlpha * tipAlphaB * opacity[j]);
                Color b1 = Fade(cross[j+1], lifeAlpha * tipAlphaB * opacity[j+1]);
                EarthFracture_Vertex(a[j], a0, across[j] / 1.35f, arcA);
                EarthFracture_Vertex(a[j+1], a1, across[j+1] / 1.35f, arcA);
                EarthFracture_Vertex(b[j+1], b1, across[j+1] / 1.35f, arcB);
                EarthFracture_Vertex(b[j], b0, across[j] / 1.35f, arcB);
            }
        }
        rlEnd();
        EarthFracture_End(fracture);

        // ── PASS 2: Subterranean Vein Glow (Lõi Địa Khí - Additive Emission) ─
        if (cfg->veinGlowIntensity > 0.05f) {
            float pulse = 0.90f + 0.10f * sinf(inst->timer * cfg->pulseSpeed);
            float baseVeinAlpha = Clamp(cfg->veinGlowIntensity * 61.0f * pulse * lifeAlpha, 0.0f, 255.0f);

            if (baseVeinAlpha > 2.0f) {
                VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_EMISSION, VFX_SURFACE_ADDITIVE, false);
                rlDisableBackfaceCulling();
                rlEnableDepthTest();
                rlDisableDepthMask();
                rlBegin(RL_QUADS);

                for (int i = 0; i < inst->segmentCount; i++) {
                    const EarthCrackSegment *seg = &inst->segments[i];
                    if (seg->startArcDist > currentFront) continue;

                    float reach = currentFront - seg->startArcDist;
                    float segP = (seg->length > 0.0001f) ? reach / seg->length : 1.0f;
                    segP = Clamp(segP, 0.0f, 1.0f);
                    if (segP <= 0.001f) continue;

                    Vector2 pa = seg->a;
                    Vector2 pb = (Vector2){
                        seg->a.x + (seg->b.x - seg->a.x) * segP,
                        seg->a.y + (seg->b.y - seg->a.y) * segP
                    };

                    float hwA = seg->halfWidthA * Clamp(reach / 0.13f, 0.0f, 1.0f);
                    float endReach = reach - seg->length * segP;
                    float hwB = Lerp(seg->halfWidthA, seg->halfWidthB, segP) *
                                Clamp(endReach / 0.13f, 0.0f, 1.0f);
                    Vector2 normA = seg->normalA;
                    Vector2 normB = seg->normalB;
                    if (segP < 1.0f) {
                        Vector2 nInterp = (Vector2){
                            seg->normalA.x + (seg->normalB.x - seg->normalA.x) * segP,
                            seg->normalA.y + (seg->normalB.y - seg->normalA.y) * segP
                        };
                        float nLen = sqrtf(nInterp.x * nInterp.x + nInterp.y * nInterp.y);
                        if (nLen > 0.001f) normB = (Vector2){nInterp.x / nLen, nInterp.y / nLen};
                    }

                    float tipAlphaA = (hwA < 0.024f) ? Clamp(hwA / 0.024f, 0.0f, 1.0f) : 1.0f;
                    float tipAlphaB = (hwB < 0.024f) ? Clamp(hwB / 0.024f, 0.0f, 1.0f) : 1.0f;

                    // Narrow luminous vein nestled deep inside the sunken chasm floor (25% of halfWidth)
                    float gWidthA = hwA * 0.25f;
                    float gWidthB = hwB * 0.25f;
                    if (gWidthA < 0.0020f) gWidthA = 0.0020f;
                    if (gWidthB < 0.0020f) gWidthB = 0.0020f;

                    // Epicenter attenuation: prevents multi-branch additive blowout at center
                    float centerFadeA = 1.0f;
                    if (seg->startArcDist < 0.40f) {
                        centerFadeA = 0.25f + 0.75f * (seg->startArcDist / 0.40f);
                    }
                    float endDist = seg->startArcDist + seg->length * segP;
                    float centerFadeB = 1.0f;
                    if (endDist < 0.40f) {
                        centerFadeB = 0.25f + 0.75f * (endDist / 0.40f);
                    }

                    float nearFront = expf(-2.2f * fabsf(currentFront - endDist));
                    float mineral = 0.54f + 0.28f * EarthCrack_Noise2(i, 301, cfg->seed)
                                    + 0.34f * nearFront;
                    unsigned char vA_start = (unsigned char)Clamp(baseVeinAlpha * centerFadeA * tipAlphaA * mineral, 0.0f, 255.0f);
                    unsigned char vA_end = (unsigned char)Clamp(baseVeinAlpha * centerFadeB * tipAlphaB * mineral, 0.0f, 255.0f);
                    if (vA_start <= 1 && vA_end <= 1) continue;

                    // 1. Ambient Lava/Qi Glow on the sunken floor
                    unsigned char glowAlphaA = (unsigned char)(vA_start * 0.70f);
                    unsigned char glowAlphaB = (unsigned char)(vA_end * 0.70f);

                    float floorYa = EarthFracture_ReceiverY(pa.x, pa.y) + 0.0060f;
                    float floorYb = EarthFracture_ReceiverY(pb.x, pb.y) + 0.0060f;

                    Vector3 ga0 = { pa.x - normA.x * gWidthA, floorYa, pa.y - normA.y * gWidthA };
                    Vector3 ga1 = { pa.x + normA.x * gWidthA, floorYa, pa.y + normA.y * gWidthA };
                    Vector3 gb1 = { pb.x + normB.x * gWidthB, floorYb, pb.y + normB.y * gWidthB };
                    Vector3 gb0 = { pb.x - normB.x * gWidthB, floorYb, pb.y - normB.y * gWidthB };

                    rlColor4ub(colGlow.r, colGlow.g, colGlow.b, glowAlphaA); rlVertex3f(ga0.x, ga0.y, ga0.z);
                    rlColor4ub(colGlow.r, colGlow.g, colGlow.b, glowAlphaA); rlVertex3f(ga1.x, ga1.y, ga1.z);
                    rlColor4ub(colGlow.r, colGlow.g, colGlow.b, glowAlphaB); rlVertex3f(gb1.x, gb1.y, gb1.z);
                    rlColor4ub(colGlow.r, colGlow.g, colGlow.b, glowAlphaB); rlVertex3f(gb0.x, gb0.y, gb0.z);

                    // 2. Searing Hot Magma / Core Line
                    float cWidthA = gWidthA * 0.40f;
                    float cWidthB = gWidthB * 0.40f;
                    float coreYa = floorYa + 0.0012f;
                    float coreYb = floorYb + 0.0012f;

                    Vector3 ca0 = { pa.x - normA.x * cWidthA, coreYa, pa.y - normA.y * cWidthA };
                    Vector3 ca1 = { pa.x + normA.x * cWidthA, coreYa, pa.y + normA.y * cWidthA };
                    Vector3 cb1 = { pb.x + normB.x * cWidthB, coreYb, pb.y + normB.y * cWidthB };
                    Vector3 cb0 = { pb.x - normB.x * cWidthB, coreYb, pb.y - normB.y * cWidthB };

                    rlColor4ub(cfg->leadFrontColor.r, cfg->leadFrontColor.g, cfg->leadFrontColor.b, vA_start); rlVertex3f(ca0.x, ca0.y, ca0.z);
                    rlColor4ub(cfg->leadFrontColor.r, cfg->leadFrontColor.g, cfg->leadFrontColor.b, vA_start); rlVertex3f(ca1.x, ca1.y, ca1.z);
                    rlColor4ub(cfg->leadFrontColor.r, cfg->leadFrontColor.g, cfg->leadFrontColor.b, vA_end);   rlVertex3f(cb1.x, cb1.y, cb1.z);
                    rlColor4ub(cfg->leadFrontColor.r, cfg->leadFrontColor.g, cfg->leadFrontColor.b, vA_end);   rlVertex3f(cb0.x, cb0.y, cb0.z);
                }

                rlEnd();
                rlDrawRenderBatchActive();
                rlEnableDepthTest();
                rlEnableDepthMask();
                rlEnableBackfaceCulling();
                VFXRender_EndDraw(&scope);
            }
        }
    }
}

#endif // VC_EARTH_CRACK_INL
