// ============================================================================
// vc_volumetric_raymarch_shared.inl — Shared 64^3 3D Noise Atlas & Raymarch Base
// ============================================================================
// Shared zero-heap infrastructure for volumetric raymarching VFX:
//   - VOLUMETRIC QI CHARGE (vc_volumetric_qi_charge.inl)
//   - VOLUMETRIC ENERGY BURST (vc_volumetric_energy_burst.inl)
//
// Bakes the WebGL2 4-channel seamless tileable 64^3 3D noise volume ONCE into
// a 528x528 RGBA8 Texture2D (8x8 tiles of 66x66: 64x64 interior + 1px periodic
// wrap border on all 4 sides), ensuring exact seamless periodic trilinear 3D
// filtering identically on Vulkan 1.1 (rlvk), OpenGL 3.3 Core, and Android GLES.
// Included once by core/composition/visual_composer.c before the two effects.
// ============================================================================

#ifndef VC_VOLUMETRIC_RAYMARCH_SHARED_INL
#define VC_VOLUMETRIC_RAYMARCH_SHARED_INL

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "core/composition/visual_composer.h"
#include "core/composition/common/vc_params.h"
#include "core/vfx_render.h"
#include "core/scene_targets.h"
#include "core/resource_manager.h"
#include "core/gfx_quality.h"
#include "core/vfx_light.h"
#include "maps/map_manager.h"
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VR_ATLAS_N       64
#define VR_ATLAS_TILE    66
#define VR_ATLAS_TILES   8
#define VR_ATLAS_RES     (VR_ATLAS_TILE * VR_ATLAS_TILES)   /* 528 */

typedef struct {
    Vector3 core;
    Vector3 primary;
    Vector3 secondary;
    Vector3 smoke;
    Color   lightColor;
} VR_PaletteColors;

static const char *const k_vrPaletteNames[VFX_VOL_ENERGY_PALETTE_COUNT] = {
    "FIRE THUNDER",
    "FROST PLASMA",
    "VOID VIOLET",
    "JADE QI",
    "GOLDEN METAL",
    "EARTH MAGMA"
};

static const VR_PaletteColors k_vrPalettes[VFX_VOL_ENERGY_PALETTE_COUNT] = {
    // 0: FIRE THUNDER (Hỏa Lôi) — charcoal smoke, deep crimson, burnt amber, thin gold filaments
    {
        .core       = { 1.00f, 0.82f, 0.42f },
        .primary    = { 0.95f, 0.34f, 0.05f },
        .secondary  = { 0.58f, 0.06f, 0.02f },
        .smoke      = { 0.028f, 0.024f, 0.024f },
        .lightColor = { 255, 130, 42, 255 }
    },
    // 1: FROST PLASMA (Hàn Băng) — dark slate mist, deep sapphire, electric teal, pale-blue veins
    {
        .core       = { 0.68f, 0.92f, 1.00f },
        .primary    = { 0.06f, 0.62f, 0.88f },
        .secondary  = { 0.03f, 0.16f, 0.55f },
        .smoke      = { 0.018f, 0.026f, 0.042f },
        .lightColor = { 76, 196, 255, 255 }
    },
    // 2: VOID VIOLET (Hư Không) — obsidian smoke, deep indigo, rich magenta-violet cracks
    {
        .core       = { 0.96f, 0.72f, 1.00f },
        .primary    = { 0.76f, 0.12f, 0.88f },
        .secondary  = { 0.22f, 0.03f, 0.52f },
        .smoke      = { 0.022f, 0.014f, 0.034f },
        .lightColor = { 212, 92, 255, 255 }
    },
    // 3: JADE QI (Ngọc Khí) — dark ink-mist, deep emerald, luminous jade filaments
    {
        .core       = { 0.78f, 1.00f, 0.84f },
        .primary    = { 0.08f, 0.76f, 0.44f },
        .secondary  = { 0.02f, 0.28f, 0.18f },
        .smoke      = { 0.014f, 0.028f, 0.024f },
        .lightColor = { 72, 232, 152, 255 }
    },
    // 4: GOLDEN METAL (Canh Kim / Hoàng Kim Long Khí) — burnished antique gold, Imperial molten gold, cream-gold core
    {
        .core       = { 1.00f, 0.96f, 0.76f },
        .primary    = { 0.98f, 0.74f, 0.16f },
        .secondary  = { 0.46f, 0.29f, 0.05f },
        .smoke      = { 0.026f, 0.024f, 0.022f },
        .lightColor = { 255, 212, 92, 255 }
    },
    // 5: EARTH MAGMA (Hậu Thổ) — basalt ash, deep umber-ochre, molten amber-red, cream-gold core
    {
        .core       = { 1.00f, 0.86f, 0.52f },
        .primary    = { 0.86f, 0.40f, 0.08f },
        .secondary  = { 0.36f, 0.14f, 0.04f },
        .smoke      = { 0.032f, 0.026f, 0.020f },
        .lightColor = { 235, 148, 62, 255 }
    }
};

const char *VFX_VolumetricEnergyPalette_Name(VFX_VolumetricEnergyPalette palette)
{
    int idx = (int)palette;
    if (idx < 0 || idx >= VFX_VOL_ENERGY_PALETTE_COUNT) idx = 0;
    return k_vrPaletteNames[idx];
}

VFX_VolumetricEnergyPalette VFX_VolumetricEnergyPalette_FromMaterial(VC_MaterialId mat)
{
    switch (mat)
    {
        case VC_MAT_WATER:
        case VC_MAT_ICE:
            return VFX_VOL_ENERGY_PALETTE_FROST_PLASMA;
        case VC_MAT_WOOD:
        case VC_MAT_QI:
        case VC_MAT_POISON:
            return VFX_VOL_ENERGY_PALETTE_JADE_QI;
        case VC_MAT_METAL:
        case VC_MAT_HOLY:
            return VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
        case VC_MAT_EARTH:
            return VFX_VOL_ENERGY_PALETTE_EARTH_MAGMA;
        case VC_MAT_VOID:
        case VC_MAT_TAIJI:
        case VC_MAT_LIGHTNING:
            return VFX_VOL_ENERGY_PALETTE_VOID_VIOLET;
        case VC_MAT_FIRE:
        default:
            return VFX_VOL_ENERGY_PALETTE_FIRE_THUNDER;
    }
}

static VR_PaletteColors VR_GetPalette(VFX_VolumetricEnergyPalette palette)
{
    int idx = (int)palette;
    if (idx < 0 || idx >= VFX_VOL_ENERGY_PALETTE_COUNT) idx = 0;
    return k_vrPalettes[idx];
}

// ── Static Zero-Heap 64^3 3D Noise Atlas Baker ──────────────────────────────

static unsigned char s_vrAtlasPixels[VR_ATLAS_RES * VR_ATLAS_RES * 4];
static Texture2D     s_vrNoiseTex = { 0 };
static bool          s_vrNoiseReady = false;
static unsigned int  s_vrFrameCounter = 0;

// Small periodic lookup tables to bake 64^3 RGBA8 in <10 ms with zero heap usage
static float s_vrValGrid4[4 * 4 * 4];
static float s_vrValGrid6[6 * 6 * 6];
static float s_vrValGrid8[8 * 8 * 8];
static float s_vrValGrid12[12 * 12 * 12];
static float s_vrValGrid14[14 * 14 * 14];
static float s_vrValGrid16[16 * 16 * 16];
static float s_vrValGrid24[24 * 24 * 24];
static float s_vrWorley6[6 * 6 * 6 * 3];
static float s_vrWorley12[12 * 12 * 12 * 3];

static inline float VR_Hash3(int x, int y, int z, int seed)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u +
                 (uint32_t)z * 2147483647u + (uint32_t)seed * 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h = h ^ (h >> 16);
    return (float)h / 4294967295.0f;
}

static inline float VR_Fade(float t)
{
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

static inline float VR_Lerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

static void VR_FillValueGrid(float *grid, int period, int seed)
{
    int idx = 0;
    for (int z = 0; z < period; z++) {
        for (int y = 0; y < period; y++) {
            for (int x = 0; x < period; x++) {
                grid[idx++] = VR_Hash3(x, y, z, seed);
            }
        }
    }
}

static float VR_SampleValueGrid(const float *grid, int period, float px, float py, float pz)
{
    float fx = px * (float)period;
    float fy = py * (float)period;
    float fz = pz * (float)period;

    int ix = (int)floorf(fx);
    int iy = (int)floorf(fy);
    int iz = (int)floorf(fz);

    float tx = VR_Fade(fx - (float)ix);
    float ty = VR_Fade(fy - (float)iy);
    float tz = VR_Fade(fz - (float)iz);

    int x0 = ix % period; if (x0 < 0) x0 += period;
    int y0 = iy % period; if (y0 < 0) y0 += period;
    int z0 = iz % period; if (z0 < 0) z0 += period;
    int x1 = (x0 + 1 == period) ? 0 : (x0 + 1);
    int y1 = (y0 + 1 == period) ? 0 : (y0 + 1);
    int z1 = (z0 + 1 == period) ? 0 : (z0 + 1);

    int p2 = period * period;
    int row00 = z0 * p2 + y0 * period;
    int row10 = z0 * p2 + y1 * period;
    int row01 = z1 * p2 + y0 * period;
    int row11 = z1 * p2 + y1 * period;

    float nx00 = VR_Lerp(grid[row00 + x0], grid[row00 + x1], tx);
    float nx10 = VR_Lerp(grid[row10 + x0], grid[row10 + x1], tx);
    float nx01 = VR_Lerp(grid[row01 + x0], grid[row01 + x1], tx);
    float nx11 = VR_Lerp(grid[row11 + x0], grid[row11 + x1], tx);

    float nxy0 = VR_Lerp(nx00, nx10, ty);
    float nxy1 = VR_Lerp(nx01, nx11, ty);
    return VR_Lerp(nxy0, nxy1, tz);
}

static void VR_FillWorleyGrid(float *pts, int period, int seed)
{
    int idx = 0;
    for (int z = 0; z < period; z++) {
        for (int y = 0; y < period; y++) {
            for (int x = 0; x < period; x++) {
                pts[idx++] = VR_Hash3(x, y, z, seed);
                pts[idx++] = VR_Hash3(x, y, z, seed + 17);
                pts[idx++] = VR_Hash3(x, y, z, seed + 31);
            }
        }
    }
}

static float VR_SampleWorleyGrid(const float *pts, int period, float px, float py, float pz)
{
    float fx = px * (float)period;
    float fy = py * (float)period;
    float fz = pz * (float)period;

    int ix = (int)floorf(fx);
    int iy = (int)floorf(fy);
    int iz = (int)floorf(fz);

    float minDistSq = 999.0f;
    int p2 = period * period;

    for (int dz = -1; dz <= 1; dz++) {
        int cz = iz + dz;
        int wz = cz % period; if (wz < 0) wz += period;
        int zOff = wz * p2;
        for (int dy = -1; dy <= 1; dy++) {
            int cy = iy + dy;
            int wy = cy % period; if (wy < 0) wy += period;
            int yzOff = zOff + wy * period;
            for (int dx = -1; dx <= 1; dx++) {
                int cx = ix + dx;
                int wx = cx % period; if (wx < 0) wx += period;
                const float *o = &pts[(yzOff + wx) * 3];
                float ddx = ((float)cx + o[0]) - fx;
                float ddy = ((float)cy + o[1]) - fy;
                float ddz = ((float)cz + o[2]) - fz;
                float d2 = ddx * ddx + ddy * ddy + ddz * ddz;
                if (d2 < minDistSq) minDistSq = d2;
            }
        }
    }
    float dist = sqrtf(minDistSq);
    return dist < 1.0f ? dist : 1.0f;
}

static void VR_BakeNoiseAtlasPixels(void)
{
    // Exact seeds & periods matching webgl2_volumetric_energy_burst_vfx.html
    VR_FillValueGrid(s_vrValGrid4,  4,  11);
    VR_FillValueGrid(s_vrValGrid8,  8,  23);
    VR_FillValueGrid(s_vrValGrid16, 16, 37);

    VR_FillWorleyGrid(s_vrWorley6,  6,  157);
    VR_FillWorleyGrid(s_vrWorley12, 12, 193);

    // Channel B (warp) grids
    VR_FillValueGrid(s_vrValGrid6,  6,  53);
    VR_FillValueGrid(s_vrValGrid12, 12, 71);
    VR_FillValueGrid(s_vrValGrid24, 24, 89);

    const float invN = 1.0f / (float)VR_ATLAS_N;

    // Pass 1: Fill R, G, B into interior [1..64] of each 66x66 tile
    for (int z = 0; z < VR_ATLAS_N; z++) {
        float pz = (float)z * invN;
        int tileX = z % VR_ATLAS_TILES;
        int tileY = z / VR_ATLAS_TILES;
        int baseX = tileX * VR_ATLAS_TILE;
        int baseY = tileY * VR_ATLAS_TILE;

        for (int y = 0; y < VR_ATLAS_N; y++) {
            float py = (float)y * invN;
            int atlasRow = (baseY + y + 1) * VR_ATLAS_RES;
            for (int x = 0; x < VR_ATLAS_N; x++) {
                float px = (float)x * invN;

                // R: Smooth tileable 3D fBm (large billowing volume & smoke)
                float fbmLow =
                    VR_SampleValueGrid(s_vrValGrid4,  4,  px, py, pz) * 0.57f +
                    VR_SampleValueGrid(s_vrValGrid8,  8,  px, py, pz) * 0.29f +
                    VR_SampleValueGrid(s_vrValGrid16, 16, px, py, pz) * 0.14f;

                // G: High-frequency tileable Worley / cellular noise (energetic veins & pockets)
                float w1 = 1.0f - VR_SampleWorleyGrid(s_vrWorley6,  6,  px, py, pz);
                float w2 = 1.0f - VR_SampleWorleyGrid(s_vrWorley12, 12, px, py, pz);
                float worley = Clamp(w1 * 0.62f + w2 * 0.38f, 0.0f, 1.0f);

                // B: Curl / turbulence warp offset
                float warp =
                    VR_SampleValueGrid(s_vrValGrid6,  6,  px, py, pz) * 0.55f +
                    VR_SampleValueGrid(s_vrValGrid12, 12, px, py, pz) * 0.30f +
                    VR_SampleValueGrid(s_vrValGrid24, 24, px, py, pz) * 0.15f;

                int dst = (atlasRow + baseX + x + 1) * 4;
                s_vrAtlasPixels[dst + 0] = (unsigned char)Clamp(fbmLow * 255.0f, 0.0f, 255.0f);
                s_vrAtlasPixels[dst + 1] = (unsigned char)Clamp(worley * 255.0f, 0.0f, 255.0f);
                s_vrAtlasPixels[dst + 2] = (unsigned char)Clamp(warp   * 255.0f, 0.0f, 255.0f);
                s_vrAtlasPixels[dst + 3] = 255;
            }
        }
    }

    // Pass 2: Reuse s_vrValGrid6 + s_vrValGrid14 for Channel A (ridged plasma filaments)
    VR_FillValueGrid(s_vrValGrid6,  6,  101);
    VR_FillValueGrid(s_vrValGrid14, 14, 131);

    for (int z = 0; z < VR_ATLAS_N; z++) {
        float pz = (float)z * invN;
        int tileX = z % VR_ATLAS_TILES;
        int tileY = z / VR_ATLAS_TILES;
        int baseX = tileX * VR_ATLAS_TILE;
        int baseY = tileY * VR_ATLAS_TILE;

        for (int y = 0; y < VR_ATLAS_N; y++) {
            float py = (float)y * invN;
            int atlasRow = (baseY + y + 1) * VR_ATLAS_RES;
            for (int x = 0; x < VR_ATLAS_N; x++) {
                float px = (float)x * invN;

                float r1 = 1.0f - fabsf(VR_SampleValueGrid(s_vrValGrid6,  6,  px, py, pz) * 2.0f - 1.0f);
                float r2 = 1.0f - fabsf(VR_SampleValueGrid(s_vrValGrid14, 14, px, py, pz) * 2.0f - 1.0f);
                float ridged = powf(Clamp(r1 * 0.62f + r2 * 0.38f, 0.0f, 1.0f), 1.8f);

                int dst = (atlasRow + baseX + x + 1) * 4;
                s_vrAtlasPixels[dst + 3] = (unsigned char)Clamp(ridged * 255.0f, 0.0f, 255.0f);
            }
        }

        // Copy 1px periodic wrap borders around this 64x64 tile for exact hardware bilinear XY wrap
        for (int y = 0; y < VR_ATLAS_N; y++) {
            int row = (baseY + y + 1) * VR_ATLAS_RES;
            memcpy(&s_vrAtlasPixels[(row + baseX + 0) * 4],
                   &s_vrAtlasPixels[(row + baseX + VR_ATLAS_N) * 4], 4);
            memcpy(&s_vrAtlasPixels[(row + baseX + VR_ATLAS_N + 1) * 4],
                   &s_vrAtlasPixels[(row + baseX + 1) * 4], 4);
        }
        int topBorder    = (baseY + 0) * VR_ATLAS_RES + baseX;
        int lastInterior = (baseY + VR_ATLAS_N) * VR_ATLAS_RES + baseX;
        int botBorder    = (baseY + VR_ATLAS_N + 1) * VR_ATLAS_RES + baseX;
        int firstInter   = (baseY + 1) * VR_ATLAS_RES + baseX;
        memcpy(&s_vrAtlasPixels[topBorder * 4], &s_vrAtlasPixels[lastInterior * 4], VR_ATLAS_TILE * 4);
        memcpy(&s_vrAtlasPixels[botBorder * 4], &s_vrAtlasPixels[firstInter * 4],   VR_ATLAS_TILE * 4);
    }
}

static Texture2D VR_EnsureNoiseAtlas(void)
{
    if (!s_vrNoiseReady) {
        s_vrNoiseReady = true;
        VR_BakeNoiseAtlasPixels();
        Image img = {
            .data    = s_vrAtlasPixels,
            .width   = VR_ATLAS_RES,
            .height  = VR_ATLAS_RES,
            .mipmaps = 1,
            .format  = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
        };
        s_vrNoiseTex = LoadTextureFromImage(img);
        if (s_vrNoiseTex.id != 0) {
            SetTextureFilter(s_vrNoiseTex, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(s_vrNoiseTex, TEXTURE_WRAP_CLAMP);
        }
    }
    return s_vrNoiseTex;
}

// Compute camera orthonormal basis matching surface_freeze / MyBeginMode3D convention
static void VR_ComputeCameraBasis(Camera3D cam, Vector3 *outR, Vector3 *outU, Vector3 *outF)
{
    Vector3 f = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    if (Vector3LengthSqr(f) < 1e-6f) f = (Vector3){ 0.0f, -0.45f, -0.89f };
    Vector3 r = Vector3Normalize(Vector3CrossProduct(f, cam.up));
    if (Vector3LengthSqr(r) < 1e-6f) r = (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 u = Vector3Normalize(Vector3CrossProduct(r, f));
    *outR = r;
    *outU = u;
    *outF = f;
}

// Quality-tier adaptive step clamp
static int VR_ResolveStepCount(int requestedSteps)
{
    int steps = requestedSteps;
    if (steps < 16) steps = 16;
    if (steps > 72) steps = 72;
    GfxQuality tier = GfxQuality_Get();
    if (tier == GFX_LOW && steps > 24) steps = 24;
    else if (tier == GFX_MED && steps > 32) steps = 32;
    return steps;
}

// Deterministic noise phase offset from user seed (keeps default seed=0 reproducible)
static Vector3 VR_SeedOffset(unsigned int seed)
{
    if (seed == 0u) return (Vector3){ 0.0f, 0.0f, 0.0f };
    unsigned int h = seed * 2654435761u;
    float ox = (float)(h & 0xFFu) / 255.0f;
    float oy = (float)((h >> 8) & 0xFFu) / 255.0f;
    float oz = (float)((h >> 16) & 0xFFu) / 255.0f;
    return (Vector3){ ox, oy, oz };
}

// Emit 6 outward-CCW quads of an axis-aligned bounding box [bmin..bmax].
// Drawn with RL_CULL_FACE_FRONT + depth test disabled so both exterior and interior
// camera views rasterize every pixel covering the bounds exactly once.
static void VR_EmitBoundingBox(Vector3 bmin, Vector3 bmax)
{
    float x0 = bmin.x, x1 = bmax.x;
    float y0 = bmin.y, y1 = bmax.y;
    float z0 = bmin.z, z1 = bmax.z;

    rlCheckRenderBatchLimit(24);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);

    // +Y top (outward CCW)
    rlVertex3f(x0, y1, z0);
    rlVertex3f(x0, y1, z1);
    rlVertex3f(x1, y1, z1);
    rlVertex3f(x1, y1, z0);

    // -Y bottom
    rlVertex3f(x0, y0, z0);
    rlVertex3f(x1, y0, z0);
    rlVertex3f(x1, y0, z1);
    rlVertex3f(x0, y0, z1);

    // +X right
    rlVertex3f(x1, y0, z0);
    rlVertex3f(x1, y1, z0);
    rlVertex3f(x1, y1, z1);
    rlVertex3f(x1, y0, z1);

    // -X left
    rlVertex3f(x0, y0, z0);
    rlVertex3f(x0, y0, z1);
    rlVertex3f(x0, y1, z1);
    rlVertex3f(x0, y1, z0);

    // +Z front
    rlVertex3f(x0, y0, z1);
    rlVertex3f(x1, y0, z1);
    rlVertex3f(x1, y1, z1);
    rlVertex3f(x0, y1, z1);

    // -Z back
    rlVertex3f(x0, y0, z0);
    rlVertex3f(x0, y1, z0);
    rlVertex3f(x1, y1, z0);
    rlVertex3f(x1, y0, z0);

    rlEnd();
}

// Emit 6 outward-CCW quads of an oriented bounding box [bmin..bmax] in a
// strictly right-handed orthonormal frame (cross(axisR, axisU) == axisF)
// anchored at `origin`. Matches RL_CULL_FACE_FRONT winding identically to
// VR_EmitBoundingBox so long diagonal A->B volumes stay tightly bounded.
static void VR_EmitOrientedBoundingBox(Vector3 origin, Vector3 axisR, Vector3 axisU, Vector3 axisF,
                                       Vector3 bmin, Vector3 bmax)
{
    Vector3 c[8];
    const float xs[2] = { bmin.x, bmax.x };
    const float ys[2] = { bmin.y, bmax.y };
    const float zs[2] = { bmin.z, bmax.z };
    for (int i = 0; i < 8; i++) {
        float lx = xs[(i & 1) ? 1 : 0];
        float ly = ys[(i & 2) ? 1 : 0];
        float lz = zs[(i & 4) ? 1 : 0];
        c[i] = (Vector3){
            origin.x + axisR.x * lx + axisU.x * ly + axisF.x * lz,
            origin.y + axisR.y * lx + axisU.y * ly + axisF.y * lz,
            origin.z + axisR.z * lx + axisU.z * ly + axisF.z * lz
        };
    }

    // Corner indices: bit0 = x(0:x0,1:x1), bit1 = y(0:y0,2:y1), bit2 = z(0:z0,4:z1)
    rlCheckRenderBatchLimit(24);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);

    // +Y top (outward CCW): (x0,y1,z0), (x0,y1,z1), (x1,y1,z1), (x1,y1,z0)
    rlVertex3f(c[2].x, c[2].y, c[2].z);
    rlVertex3f(c[6].x, c[6].y, c[6].z);
    rlVertex3f(c[7].x, c[7].y, c[7].z);
    rlVertex3f(c[3].x, c[3].y, c[3].z);

    // -Y bottom: (x0,y0,z0), (x1,y0,z0), (x1,y0,z1), (x0,y0,z1)
    rlVertex3f(c[0].x, c[0].y, c[0].z);
    rlVertex3f(c[1].x, c[1].y, c[1].z);
    rlVertex3f(c[5].x, c[5].y, c[5].z);
    rlVertex3f(c[4].x, c[4].y, c[4].z);

    // +X right: (x1,y0,z0), (x1,y1,z0), (x1,y1,z1), (x1,y0,z1)
    rlVertex3f(c[1].x, c[1].y, c[1].z);
    rlVertex3f(c[3].x, c[3].y, c[3].z);
    rlVertex3f(c[7].x, c[7].y, c[7].z);
    rlVertex3f(c[5].x, c[5].y, c[5].z);

    // -X left: (x0,y0,z0), (x0,y0,z1), (x0,y1,z1), (x0,y1,z0)
    rlVertex3f(c[0].x, c[0].y, c[0].z);
    rlVertex3f(c[4].x, c[4].y, c[4].z);
    rlVertex3f(c[6].x, c[6].y, c[6].z);
    rlVertex3f(c[2].x, c[2].y, c[2].z);

    // +Z front: (x0,y0,z1), (x1,y0,z1), (x1,y1,z1), (x0,y1,z1)
    rlVertex3f(c[4].x, c[4].y, c[4].z);
    rlVertex3f(c[5].x, c[5].y, c[5].z);
    rlVertex3f(c[7].x, c[7].y, c[7].z);
    rlVertex3f(c[6].x, c[6].y, c[6].z);

    // -Z back: (x0,y0,z0), (x0,y1,z0), (x1,y1,z0), (x1,y0,z0)
    rlVertex3f(c[0].x, c[0].y, c[0].z);
    rlVertex3f(c[2].x, c[2].y, c[2].z);
    rlVertex3f(c[3].x, c[3].y, c[3].z);
    rlVertex3f(c[1].x, c[1].y, c[1].z);

    rlEnd();
}

// Emit 6 outward-CCW quads of an axis-aligned bounding cube around `center`.
static void VR_EmitBoundingCube(Vector3 center, float halfExtent)
{
    float h = fmaxf(halfExtent, 0.25f);
    VR_EmitBoundingBox((Vector3){ center.x - h, center.y - h, center.z - h },
                       (Vector3){ center.x + h, center.y + h, center.z + h });
}

// ── Shared Zero-Heap 512x256 4-Point Star / Radiant Glow Atlas ───────────────
// Shared by VOLUMETRIC QI TRANSFER (helical motes & surge flares) and
// VOLUMETRIC ARCANE NODE (anamorphic flares & 3D orbital embers).
// Tile 0: crisp 4-point diamond star; Tile 1: soft radiant glow / ember streak.

#define VR_SPRITE_ATLAS_W    512
#define VR_SPRITE_ATLAS_H    256
#define VR_SPRITE_TILE_SIZE  256
#define VR_SPECK_COUNT       512

static unsigned char s_vrSpritePixels[VR_SPRITE_ATLAS_W * VR_SPRITE_ATLAS_H * 4];
static Texture2D     s_vrSpriteAtlas = { 0 };
static bool          s_vrSpriteAtlasReady = false;
static float         s_vrSpecks[VR_SPECK_COUNT * 6];
static bool          s_vrSpecksReady = false;

typedef struct {
    bool   tried;
    Shader shader;
    int    locAtlasTex;
    int    locSceneTex;
    int    locDepthTex;
    int    locEnvParams;
    int    locOverlayParams;
    int    locColSmoke;
} VR_OverlayShader;

static VR_OverlayShader s_vrOverlaySh = { 0 };

static inline float VR_Smoothstep(float edge0, float edge1, float x)
{
    float u = Clamp((x - edge0) / fmaxf(edge1 - edge0, 1e-5f), 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

static inline Vector3 VR_Vec3Lerp(Vector3 a, Vector3 b, float t)
{
    return (Vector3){ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
}

static inline Color VR_ColorFromVec3(Vector3 c)
{
    return (Color){
        (unsigned char)Clamp(c.x * 255.0f, 0.0f, 255.0f),
        (unsigned char)Clamp(c.y * 255.0f, 0.0f, 255.0f),
        (unsigned char)Clamp(c.z * 255.0f, 0.0f, 255.0f),
        255
    };
}

static void VR_EnsureSpecks(void)
{
    if (s_vrSpecksReady) return;
    s_vrSpecksReady = true;
    uint32_t seed = 127u;
    for (int i = 0; i < VR_SPECK_COUNT * 6; i++) {
        seed = seed * 1664525u + 1013904223u;
        s_vrSpecks[i] = (float)seed / 4294967296.0f;
    }
}

static void VR_PutSpriteTilePixel(int tx, int x, int y, float alpha)
{
    int ax = tx * VR_SPRITE_TILE_SIZE + x;
    int dst = (y * VR_SPRITE_ATLAS_W + ax) * 4;
    // Neutral white RGB everywhere (AGENT_CODE_STANDARD §3: zero dark halos on alpha borders)
    s_vrSpritePixels[dst + 0] = 255;
    s_vrSpritePixels[dst + 1] = 255;
    s_vrSpritePixels[dst + 2] = 255;
    s_vrSpritePixels[dst + 3] = (unsigned char)Clamp(alpha * 255.0f + 0.5f, 0.0f, 255.0f);
}

static void VR_BakeSpriteAtlasPixels(void)
{
    const float aa = 1.35f / 128.0f;

    // Tile 0: Crisp 4-Point Diamond Star + Blazing Core
    for (int j = 0; j < VR_SPRITE_TILE_SIZE; j++) {
        float y = ((float)j + 0.5f) * (2.0f / (float)VR_SPRITE_TILE_SIZE) - 1.0f;
        for (int i = 0; i < VR_SPRITE_TILE_SIZE; i++) {
            float x = ((float)i + 0.5f) * (2.0f / (float)VR_SPRITE_TILE_SIZE) - 1.0f;
            float r = sqrtf(x * x + y * y);
            float a = 0.0f;
            if (r < 0.99f) {
                float core = expf(-r * r * 58.0f);
                float halo = expf(-r * r * 9.5f) * 0.42f * (1.0f - VR_Smoothstep(0.65f, 0.98f, r));
                float ax = fabsf(x), ay = fabsf(y);
                float wX = 0.070f * powf(fmaxf(0.0f, 1.0f - ax / 0.96f), 2.35f);
                float wY = 0.070f * powf(fmaxf(0.0f, 1.0f - ay / 0.96f), 2.35f);
                float spX = (ax < 0.96f) ? (1.0f - VR_Smoothstep(wX * 0.35f, wX + aa * 1.4f, ay)) * (1.0f - ax * 0.65f) : 0.0f;
                float spY = (ay < 0.96f) ? (1.0f - VR_Smoothstep(wY * 0.35f, wY + aa * 1.4f, ax)) * (1.0f - ay * 0.65f) : 0.0f;
                a = Clamp(core + halo + 0.92f * fmaxf(spX, spY), 0.0f, 1.0f);
            }
            VR_PutSpriteTilePixel(0, i, j, a);
        }
    }

    // Tile 1: Soft Radiant Glow / Stretched Ember / Anamorphic Flare
    for (int j = 0; j < VR_SPRITE_TILE_SIZE; j++) {
        float y = ((float)j + 0.5f) * (2.0f / (float)VR_SPRITE_TILE_SIZE) - 1.0f;
        for (int i = 0; i < VR_SPRITE_TILE_SIZE; i++) {
            float x = ((float)i + 0.5f) * (2.0f / (float)VR_SPRITE_TILE_SIZE) - 1.0f;
            float r = sqrtf(x * x + y * y);
            float a = (r < 1.0f) ? powf(1.0f - r, 2.85f) : 0.0f;
            VR_PutSpriteTilePixel(1, i, j, a);
        }
    }
}

static Texture2D VR_EnsureStarGlowAtlas(void)
{
    if (!s_vrSpriteAtlasReady) {
        s_vrSpriteAtlasReady = true;
        VR_BakeSpriteAtlasPixels();
        Image img = {
            .data    = s_vrSpritePixels,
            .width   = VR_SPRITE_ATLAS_W,
            .height  = VR_SPRITE_ATLAS_H,
            .mipmaps = 1,
            .format  = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
        };
        s_vrSpriteAtlas = LoadTextureFromImage(img);
        if (s_vrSpriteAtlas.id != 0) {
            SetTextureFilter(s_vrSpriteAtlas, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(s_vrSpriteAtlas, TEXTURE_WRAP_CLAMP);
        }
    }
    return s_vrSpriteAtlas;
}

static void VR_UnloadStarGlowAtlas(void)
{
    if (s_vrSpriteAtlas.id != 0) {
        UnloadTexture(s_vrSpriteAtlas);
        s_vrSpriteAtlas = (Texture2D){ 0 };
    }
    s_vrSpriteAtlasReady = false;
}

static void VR_EnsureOverlayShader(void)
{
    if (s_vrOverlaySh.tried) return;
    s_vrOverlaySh.tried = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/volumetric_qi_transfer_overlay.vs",
                                           "core/shaders/volumetric_qi_transfer_overlay.fs");
    if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
        s_vrOverlaySh.shader           = sh;
        s_vrOverlaySh.locAtlasTex      = GetShaderLocation(sh, "texture0");
        s_vrOverlaySh.locSceneTex      = GetShaderLocation(sh, "u_sceneTex");
        s_vrOverlaySh.locDepthTex      = GetShaderLocation(sh, "u_depthTex");
        s_vrOverlaySh.locEnvParams     = GetShaderLocation(sh, "u_envParams");
        s_vrOverlaySh.locOverlayParams = GetShaderLocation(sh, "u_overlayParams");
        s_vrOverlaySh.locColSmoke      = GetShaderLocation(sh, "u_colSmoke");
    }
}

// Emit one rotated 3D quad in any orthonormal plane (axisR, axisU) from s_vrSpriteAtlas
// tileIndex: 0 = 4-point diamond star, 1 = soft radiant glow/ember
static inline void VR_EmitQuadInPlane(Vector3 center, Vector3 axisR, Vector3 axisU,
                                      float halfW, float halfH, float rotRad,
                                      int tileIndex, Vector3 tint, float alpha)
{
    if (alpha <= 0.015f || halfW <= 0.002f || halfH <= 0.002f) return;
    float c = cosf(rotRad), s = sinf(rotRad);
    Vector3 rAxis = {
        (axisR.x * c + axisU.x * s) * halfW,
        (axisR.y * c + axisU.y * s) * halfW,
        (axisR.z * c + axisU.z * s) * halfW
    };
    Vector3 uAxis = {
        (-axisR.x * s + axisU.x * c) * halfH,
        (-axisR.y * s + axisU.y * c) * halfH,
        (-axisR.z * s + axisU.z * c) * halfH
    };

    float padU = 1.5f / (float)VR_SPRITE_ATLAS_W;
    float padV = 1.5f / (float)VR_SPRITE_ATLAS_H;
    float u0 = (float)(tileIndex & 1) * 0.5f + padU;
    float u1 = u0 + 0.5f - 2.0f * padU;
    float v0 = padV;
    float v1 = 1.0f - padV;

    unsigned char cr = (unsigned char)Clamp(tint.x * 255.0f, 0.0f, 255.0f);
    unsigned char cg = (unsigned char)Clamp(tint.y * 255.0f, 0.0f, 255.0f);
    unsigned char cb = (unsigned char)Clamp(tint.z * 255.0f, 0.0f, 255.0f);
    unsigned char ca = (unsigned char)Clamp(alpha  * 255.0f, 0.0f, 255.0f);

    rlCheckRenderBatchLimit(4);
    rlColor4ub(cr, cg, cb, ca);
    rlNormal3f(0.0f, 1.0f, 0.0f);

    rlTexCoord2f(u0, v0);
    rlVertex3f(center.x - rAxis.x - uAxis.x, center.y - rAxis.y - uAxis.y, center.z - rAxis.z - uAxis.z);
    rlTexCoord2f(u1, v0);
    rlVertex3f(center.x + rAxis.x - uAxis.x, center.y + rAxis.y - uAxis.y, center.z + rAxis.z - uAxis.z);
    rlTexCoord2f(u1, v1);
    rlVertex3f(center.x + rAxis.x + uAxis.x, center.y + rAxis.y + uAxis.y, center.z + rAxis.z + uAxis.z);
    rlTexCoord2f(u0, v1);
    rlVertex3f(center.x - rAxis.x + uAxis.x, center.y - rAxis.y + uAxis.y, center.z - rAxis.z + uAxis.z);
}

#endif // VC_VOLUMETRIC_RAYMARCH_SHARED_INL
