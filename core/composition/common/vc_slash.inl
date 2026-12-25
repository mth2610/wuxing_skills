// =============================================================================
// vc_slash.inl — Unified AAA Sword Slash VFX Engine
//
// Direct port of AAA Sword Slash VFX Studio Pro:
//   - 3D Cupped & Twisted Multi-Row Crescent Grid (48 x 8 = 384 smooth quads)
//     with static full-arc UVs so the GPU shader sweeps head -> tail with zero
//     UV swimming and true 3D curved scythe volume from every camera angle.
//   - 9 Seamless 256x256 3-Channel Procedural Textures (R=mask, G=erode/detail,
//     B=flow/height), generated lazily on first use per texture (0ms startup).
//   - 10 Distinct GPU Shader Modes (Air Mach, Flame Plasma, Sumi-e Ink, Void
//     Cosmos, Water Caustics, Lightning Arcs, Voronoi Ice, Blood Moon, Cracked
//     Magma, Jade Wind) + 5 Geometry Forms + Live Weapon-Bound Ribbon.
//   - 100% PURE SLASH ONLY — zero bundled particles, decals, or wake rings.
// =============================================================================
#ifndef VC_SLASH_INL
#define VC_SLASH_INL

#include "core/path_spline.h"
#include "core/resource_manager.h"
#include "core/motion/motion_fields.h"
#include <string.h>

#ifndef PI
#define PI 3.1415926535f
#endif

#define VC_SLASH_MAX            32
#define VC_SLASH_MAX_AUTO_WAKES 8
#define VC_SLASH_SEG_U          48
#define VC_SLASH_SEG_V      8
#define VC_SLASH_WEAPON_PTS 28
#define VC_SLASH_TEX_SIZE   256

typedef struct {
    Vector3 base;
    Vector3 tip;
    float   age;
} VC_SlashWeaponSample;

typedef struct {
    bool            active;
    int             id;
    VFX_SlashConfig cfg;
    Vector3         dir;
    Vector3         planeNormal;
    float           arcRad;      // signed: +CCW, -CW
    float           elapsed;
    float           delay;       // optional start delay (staggered X-Cross second cut)
    float           dist;        // advancing distance for CRESCENT_WAVE
    bool            weaponEnded;
    bool            forceSpawned;
    MotionFieldHandle wakeHandle;
    int             weaponCount;
    VC_SlashWeaponSample weaponPts[VC_SLASH_WEAPON_PTS];
} VC_SlashInst;

static VC_SlashInst    s_vfxSlashes[VC_SLASH_MAX];
static int             s_vfxSlashNextId = 1;
static int             s_vfxSlashWakeCount = 0;
static Texture2D       s_vfxSlashBank[VFX_SLASH_TEX_COUNT];
static Texture2D       s_vfxSlashFallbackTex = {0};
static Texture2D       s_vfxSlashHaloTex     = {0};
static VFX_SlashConfig s_vfxSlashLiveCfg;
static bool            s_vfxSlashLiveInit = false;
static VFX_SlashConfig s_vfxThrustLiveCfg;
static bool            s_vfxThrustLiveInit = false;

// GPU Slash Shader + cached uniform locations
static Shader s_slashShader        = {0};
static bool   s_slashShaderTried   = false;
static int    s_slLocProgress      = -1;
static int    s_slLocRenderPass    = -1;
static int    s_slLocMode          = -1;
static int    s_slLocTexScale      = -1;
static int    s_slLocTexContrast   = -1;
static int    s_slLocGlow          = -1;
static int    s_slLocAirEdge       = -1;
static int    s_slLocCoreColor     = -1;
static int    s_slLocMidColor      = -1;
static int    s_slLocEdgeColor     = -1;
static int    s_slLocSceneTex      = -1;
static int    s_slLocHasScene      = -1;
static int    s_slLocDistortion    = -1;
static int    s_slLocChromatic     = -1;
static int    s_slLocFullCrescent  = -1;

static const char *s_vfxSlashPresetLabels[VFX_SLASH_PRESET_COUNT] = {
    "1. Air Mach (Vo Anh)",
    "2. Flame Plasma (Hoa Diem)",
    "3. Sumi-e Ink (Thuy Mac)",
    "4. Void Cosmos (Hu Khong)",
    "5. Water Caustics (Thuy Trieu)",
    "6. Lightning Arcs (Loi Dien)",
    "7. Voronoi Ice (Bang Suong)",
    "8. Blood Moon (Huyet Nguyet)",
    "9. Sacred Runes (Thanh An)",
    "10. Cracked Magma (Dia Liet)",
    "11. Jade Wind (Phong Nhan)",
    "12. Glacial Ink (Han Mac)",
    "13. Forged Steel (Han Thiet)",
    "14. Azure Qi (Doc Co)"
};

static const char *s_vfxSlashFormLabels[6] = {
    "Crescent (Trang Khuyet)",
    "Cross X (Chu Thap)",
    "Whirlwind 360 (Xoay)",
    "Flying Wave (Kiem Khi)",
    "Sever Line (Doan Thien)",
    "Piercing Thrust (Kiem Thich)"
};

// -----------------------------------------------------------------------------
// Seamless Tileable Procedural 256x256 Texture Bank (Ported from WebGL Studio)
// R = Primary Mask, G = Erosion / Secondary Detail, B = Flow / Height
// -----------------------------------------------------------------------------
static inline float Slash_Fract(float x) { return x - floorf(x); }

static inline float Slash_Hash2(float x, float y)
{
    float p1 = Slash_Fract(x * 0.1031f);
    float p2 = Slash_Fract(y * 0.1031f);
    float d  = p1 * (p2 + 33.33f) + p2 * (p1 + 33.33f) + p1 * (p1 + 33.33f);
    p1 += d; p2 += d;
    return Slash_Fract((p1 + p2) * p1);
}

static float Slash_TileNoise(float u, float v, int px, int py, float seed)
{
    float x = u * (float)px, y = v * (float)py;
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - (float)ix, fy = y - (float)iy;
    float ux = fx * fx * (3.0f - 2.0f * fx);
    float uy = fy * fy * (3.0f - 2.0f * fy);
    int x0 = ((ix % px) + px) % px, x1 = (x0 + 1) % px;
    int y0 = ((iy % py) + py) % py, y1 = (y0 + 1) % py;
    float a = Slash_Hash2((float)x0 + seed, (float)y0 + seed);
    float b = Slash_Hash2((float)x1 + seed, (float)y0 + seed);
    float c = Slash_Hash2((float)x0 + seed, (float)y1 + seed);
    float d = Slash_Hash2((float)x1 + seed, (float)y1 + seed);
    return (a * (1.0f - ux) + b * ux) * (1.0f - uy) + (c * (1.0f - ux) + d * ux) * uy;
}

static float Slash_TileFBM(float u, float v, int px, int py, int octaves, float seed)
{
    float val = 0.0f, amp = 0.5f;
    int freq = 1;
    for (int i = 0; i < octaves; i++) {
        val += amp * Slash_TileNoise(u, v, px * freq, py * freq, seed + (float)i * 19.3f);
        freq *= 2;
        amp *= 0.5f;
    }
    return val;
}

static void Slash_TileVoronoi(float u, float v, int cxCount, int cyCount, float seed, float *outF1, float *outEdge)
{
    float x = u * (float)cxCount, y = v * (float)cyCount;
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - (float)ix, fy = y - (float)iy;
    float d1 = 99.0f, d2 = 99.0f;
    for (int j = -1; j <= 1; j++) {
        for (int i = -1; i <= 1; i++) {
            int cx = (((ix + i) % cxCount) + cxCount) % cxCount;
            int cy = (((iy + j) % cyCount) + cyCount) % cyCount;
            float ox = Slash_Hash2((float)cx + seed, (float)cy + seed * 1.7f);
            float oy = Slash_Hash2((float)cx + seed + 37.1f, (float)cy + seed + 11.3f);
            float dx = (float)i + ox - fx;
            float dy = (float)j + oy - fy;
            float dist = sqrtf(dx * dx + dy * dy);
            if (dist < d1) { d2 = d1; d1 = dist; }
            else if (dist < d2) { d2 = dist; }
        }
    }
    if (outF1)   *outF1   = d1;
    if (outEdge) *outEdge = d2 - d1;
}

static Texture2D VFXSlash_GetTexture(VFX_SlashTexId texId)
{
    if (texId < 0 || texId >= VFX_SLASH_TEX_COUNT) texId = VFX_SLASH_TEX_AIR_MACH;
    if (s_vfxSlashBank[texId].id != 0) return s_vfxSlashBank[texId];

    const int S = VC_SLASH_TEX_SIZE;
    Image img = GenImageColor(S, S, BLACK);
    Color *px = (Color *)img.data;

    for (int y = 0; y < S; y++) {
        float v = (float)y / (float)S;
        for (int x = 0; x < S; x++) {
            float u = (float)x / (float)S;
            float r = 0.0f, g = 0.0f, b = 0.0f;

            switch (texId) {
                case VFX_SLASH_TEX_AIR_MACH: {
                    float turb = Slash_TileFBM(u, v, 4, 8, 4, 1.1f);
                    float mach = 0.5f + 0.5f * sinf((v * 9.0f + turb * 2.8f) * 2.0f * PI);
                    float slip = Slash_TileFBM(u, v, 2, 24, 3, 5.4f);
                    r = powf(mach, 1.4f) * 0.75f + slip * 0.25f;
                    g = slip;
                    b = turb;
                    break;
                }
                case VFX_SLASH_TEX_SUMIE_BRUSH: {
                    float bristle = Slash_TileFBM(u, v, 2, 32, 4, 3.3f);
                    float coarse  = Slash_TileFBM(u, v, 4, 6, 3, 9.1f);
                    float dry     = Clamp((bristle * 0.70f + coarse * 0.50f - 0.18f) * 1.85f, 0.0f, 1.0f);
                    float splat   = (Slash_Hash2(floorf(u * 48.0f), floorf(v * 48.0f)) > 0.965f) ? 1.0f : 0.0f;
                    r = fminf(1.0f, dry + splat * 0.65f);
                    g = bristle;
                    b = coarse;
                    break;
                }
                case VFX_SLASH_TEX_WATER_CAUSTICS: {
                    float f1, e1, f2, e2;
                    Slash_TileVoronoi(u, v, 6, 6, 2.7f, &f1, &e1);
                    Slash_TileVoronoi(u + 0.15f, v + 0.15f, 10, 10, 8.2f, &f2, &e2);
                    float c1   = powf(1.0f - fminf(1.0f, e1 * 2.6f), 2.4f);
                    float c2   = powf(1.0f - fminf(1.0f, e2 * 2.4f), 2.0f);
                    float foam = Slash_TileFBM(u, v, 3, 14, 3, 12.0f);
                    r = fminf(1.0f, c1 * 0.85f + c2 * 0.45f);
                    g = foam;
                    b = 1.0f - fminf(1.0f, f1);
                    break;
                }
                case VFX_SLASH_TEX_FLAME_PLASMA: {
                    float w1 = Slash_TileFBM(u, v, 4, 4, 3, 2.2f);
                    float w2 = Slash_TileFBM(u + w1 * 0.22f, v + w1 * 0.18f, 6, 8, 4, 7.4f);
                    r = powf(fmaxf(0.0f, w2), 1.25f);
                    g = Slash_TileFBM(u + 0.3f, v, 8, 12, 3, 15.1f);
                    b = w1;
                    break;
                }
                case VFX_SLASH_TEX_LIGHTNING_ARCS: {
                    // 4 crisp high-voltage jagged plasma arcs running along u
                    static const float kY[4]   = { 0.62f, 0.42f, 0.74f, 0.28f };
                    static const float kAmp[4] = { 0.14f, 0.18f, 0.10f, 0.12f };
                    static const float kW[4]   = { 0.022f, 0.014f, 0.011f, 0.009f };
                    static const float kS[4]   = { 1.2f, 7.5f, 14.1f, 22.8f };
                    float bolt = 0.0f;
                    for (int k = 0; k < 4; k++) {
                        float j1 = sinf(u * 2.0f * PI * 3.0f + kS[k]) * kAmp[k] * 0.45f;
                        float j2 = (Slash_TileNoise(u, 0.3f, 16, 4, kS[k]) - 0.5f) * kAmp[k] * 1.4f;
                        float j3 = (Slash_TileNoise(u, 0.7f, 32, 4, kS[k] + 9.0f) - 0.5f) * kAmp[k] * 0.6f;
                        float dist = fabsf(v - (kY[k] + j1 + j2 + j3));
                        float glow = expf(-(dist / kW[k]) * (dist / kW[k]));
                        bolt = fmaxf(bolt, glow);
                    }
                    float crackle = Slash_TileFBM(u, v, 12, 12, 3, 17.3f);
                    r = fminf(1.0f, bolt + crackle * 0.16f);
                    g = fminf(1.0f, bolt * 0.7f + crackle * 0.5f);
                    b = crackle;
                    break;
                }
                case VFX_SLASH_TEX_VORONOI_ICE: {
                    float f1, edge;
                    Slash_TileVoronoi(u, v, 7, 7, 4.4f, &f1, &edge);
                    float facet = 1.0f - fminf(1.0f, f1 * 1.15f);
                    float crack = 1.0f - fminf(1.0f, edge * 8.0f);
                    float frost = Slash_TileFBM(u, v, 8, 16, 3, 19.2f);
                    r = fminf(1.0f, facet * 0.72f + crack * 0.65f);
                    g = crack;
                    b = fminf(1.0f, facet * 0.60f + frost * 0.40f);
                    break;
                }
                case VFX_SLASH_TEX_SACRED_RUNES: {
                    // Mandala ancient golden runes: double horizontal rails, 4 concentric
                    // mandala circles + hexagrams + calligraphy crossbars along u
                    float rune = 0.0f;
                    // Double horizontal rails
                    static const float kRails[6] = { 0.133f, 0.168f, 0.332f, 0.668f, 0.832f, 0.867f };
                    for (int k = 0; k < 6; k++) {
                        float rw = (k % 2 == 0) ? 0.010f : 0.0055f;
                        float d = fabsf(v - kRails[k]);
                        rune = fmaxf(rune, 1.0f - SmoothStep01(d / rw));
                    }
                    // 4 repeating Mandala medallions along u (each cell 0.25 wide)
                    float cellU = Slash_Fract(u * 4.0f) - 0.5f; // [-0.5..0.5] in cell
                    float dx = cellU * 0.25f;
                    float dy = v - 0.5f;
                    float dist = sqrtf(dx * dx + dy * dy);
                    // Outer & inner mandala rings
                    rune = fmaxf(rune, 1.0f - SmoothStep01(fabsf(dist - 0.094f) / 0.008f));
                    rune = fmaxf(rune, 1.0f - SmoothStep01(fabsf(dist - 0.070f) / 0.005f));
                    // 6-fold hexagram star inside ring
                    if (dist < 0.072f) {
                        float ang = atan2f(dy, dx);
                        float hex1 = cosf(ang * 3.0f) * dist;
                        float hex2 = cosf((ang + PI / 3.0f) * 3.0f) * dist;
                        rune = fmaxf(rune, 1.0f - SmoothStep01(fabsf(fabsf(hex1) - 0.036f) / 0.005f));
                        rune = fmaxf(rune, 1.0f - SmoothStep01(fabsf(fabsf(hex2) - 0.036f) / 0.005f));
                        // Center calligraphy seal strokes
                        if (fabsf(dx) < 0.028f && fabsf(dy + 0.024f) < 0.006f) rune = 1.0f;
                        if (fabsf(dx) < 0.006f && fabsf(dy) < 0.042f)          rune = 1.0f;
                        if (fabsf(dx) < 0.024f && fabsf(dy - 0.014f + dx * 0.45f) < 0.006f) rune = 1.0f;
                    }
                    // Flanking vertical glyph bars between rails
                    if ((v > 0.19f && v < 0.31f) || (v > 0.69f && v < 0.81f)) {
                        float gx = fabsf(Slash_Fract(u * 20.0f) - 0.5f);
                        if (gx < 0.09f) rune = fmaxf(rune, 0.92f);
                        float midY = (v < 0.5f) ? 0.25f : 0.75f;
                        if (gx < 0.28f && fabsf(v - midY) < 0.009f) rune = fmaxf(rune, 0.85f);
                    }
                    float gradY = 1.0f - fabsf(v - 0.5f) * 1.6f;
                    r = Clamp(rune, 0.0f, 1.0f);
                    g = Clamp(fmaxf(rune * 0.85f, gradY * 0.45f), 0.0f, 1.0f);
                    b = Clamp(gradY * 0.65f + rune * 0.35f, 0.0f, 1.0f);
                    break;
                }
                case VFX_SLASH_TEX_VOID_COSMOS: {
                    float swirl = Slash_TileFBM(u, v, 4, 6, 4, 13.7f);
                    float tear  = fabsf(swirl - 0.5f) * 2.0f;
                    float star  = (Slash_Hash2(floorf(u * 128.0f), floorf(v * 128.0f)) > 0.990f) ? 1.0f : 0.0f;
                    r = fminf(1.0f, (1.0f - tear) * 0.90f + star);
                    g = star;
                    b = swirl;
                    break;
                }
                case VFX_SLASH_TEX_CRACKED_MAGMA: {
                    float warp = Slash_TileFBM(u, v, 4, 4, 3, 6.1f) * 0.08f;
                    float f1, edge;
                    Slash_TileVoronoi(u + warp, v + warp, 6, 6, 11.3f, &f1, &edge);
                    float fissure = powf(1.0f - fminf(1.0f, edge * 5.2f), 2.6f);
                    float crust   = Slash_TileFBM(u, v, 10, 10, 3, 21.0f);
                    r = fissure;
                    g = fminf(1.0f, crust * 0.75f + fissure * 0.40f);
                    b = 1.0f - fminf(1.0f, f1);
                    break;
                }
                case VFX_SLASH_TEX_SILK_RIBBON:
                default: {
                    float wave  = 0.5f + 0.5f * sinf((v * 5.0f + sinf(u * 2.0f * PI) * 0.28f) * 2.0f * PI);
                    float sheen = 0.5f + 0.5f * sinf((v * 14.0f + u * 2.0f) * 2.0f * PI);
                    float soft  = Slash_TileFBM(u, v, 2, 8, 3, 4.8f);
                    r = powf(wave, 1.3f) * 0.70f + sheen * 0.30f;
                    g = soft;
                    b = wave;
                    break;
                }
            }

            px[y * S + x] = (Color){
                (unsigned char)(Clamp(r, 0.0f, 1.0f) * 255.0f),
                (unsigned char)(Clamp(g, 0.0f, 1.0f) * 255.0f),
                (unsigned char)(Clamp(b, 0.0f, 1.0f) * 255.0f),
                255
            };
        }
    }

    Texture2D tex = LoadTextureFromImage(img);
    UnloadImage(img);
    if (tex.id != 0) {
        SetTextureFilter(tex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(tex, TEXTURE_WRAP_REPEAT);
    }
    s_vfxSlashBank[texId] = tex;
    return tex;
}

static void VFXSlash_EnsureShader(void)
{
    if (s_slashShaderTried) return;
    s_slashShaderTried = true;
    s_slashShader = ResourceManager_LoadShader("core/shaders/slash_vfx.vs", "core/shaders/slash_vfx.fs");
    if (s_slashShader.id != 0 && s_slashShader.locs != NULL) {
        s_slLocProgress    = GetShaderLocation(s_slashShader, "u_progress");
        s_slLocRenderPass  = GetShaderLocation(s_slashShader, "u_renderPass");
        s_slLocMode        = GetShaderLocation(s_slashShader, "u_mode");
        s_slLocTexScale    = GetShaderLocation(s_slashShader, "u_texScale");
        s_slLocTexContrast = GetShaderLocation(s_slashShader, "u_texContrast");
        s_slLocGlow        = GetShaderLocation(s_slashShader, "u_glow");
        s_slLocAirEdge     = GetShaderLocation(s_slashShader, "u_airEdge");
        s_slLocCoreColor   = GetShaderLocation(s_slashShader, "u_coreColor");
        s_slLocMidColor    = GetShaderLocation(s_slashShader, "u_midColor");
        s_slLocEdgeColor   = GetShaderLocation(s_slashShader, "u_edgeColor");
        s_slLocSceneTex    = GetShaderLocation(s_slashShader, "u_sceneTex");
        s_slLocHasScene    = GetShaderLocation(s_slashShader, "u_hasScene");
        s_slLocDistortion   = GetShaderLocation(s_slashShader, "u_distortion");
        s_slLocChromatic    = GetShaderLocation(s_slashShader, "u_chromatic");
        s_slLocFullCrescent = GetShaderLocation(s_slashShader, "u_fullCrescent");
    }
}

// Legacy fallback masks for non-slash helpers (MetalIaidoCoil, FireCyclone)
static void VFXSlash_EnsureFallbackMask(void)
{
    if (s_vfxSlashFallbackTex.id != 0) return;
    const int W = 192, H = 128;
    Image img  = GenImageColor(W, H, BLANK);
    Image halo = GenImageColor(W, H, BLANK);
    for (int y = 0; y < H; y++) {
        float v = ((float)y + 0.5f) / (float)H;
        for (int x = 0; x < W; x++) {
            float u   = ((float)x + 0.5f) / (float)W;
            float e   = 1.0f - u;
            float aa  = 1.0f - SmoothStep01((e - 0.985f) / 0.015f);
            float d   = u / 0.05f;
            float rim = expf(-d * d);
            float lines = 0.74f + 0.26f * sinf(u * PI * 9.0f + v * 1.7f);
            float pulse = 0.82f + 0.18f * sinf(v * PI * 5.0f + u * 2.3f);
            float a = Clamp((0.40f * powf(e, 2.4f) + 0.72f * rim) * aa * lines * pulse, 0.0f, 1.0f);
            float h = Clamp(powf(e, 1.7f) * aa * pulse, 0.0f, 1.0f);
            ImageDrawPixel(&img,  x, y, (Color){ 255, 255, 255, (unsigned char)(a * 255.0f) });
            ImageDrawPixel(&halo, x, y, (Color){ 255, 255, 255, (unsigned char)(h * 255.0f) });
        }
    }
    s_vfxSlashFallbackTex = LoadTextureFromImage(img);
    s_vfxSlashHaloTex     = LoadTextureFromImage(halo);
    UnloadImage(img);
    UnloadImage(halo);
    if (s_vfxSlashFallbackTex.id != 0) {
        SetTextureFilter(s_vfxSlashFallbackTex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_vfxSlashFallbackTex, TEXTURE_WRAP_CLAMP);
    }
    if (s_vfxSlashHaloTex.id != 0) {
        SetTextureFilter(s_vfxSlashHaloTex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_vfxSlashHaloTex, TEXTURE_WRAP_CLAMP);
    }
}

Texture2D VFX_Slash_GetMask(void)
{
    VFXSlash_EnsureFallbackMask();
    return s_vfxSlashFallbackTex;
}

Texture2D VFX_Slash_GetHaloMask(void)
{
    VFXSlash_EnsureFallbackMask();
    return s_vfxSlashHaloTex;
}

static void VFXSlash_DrawDualRibbon(const RibbonPoint *bodyPts, const RibbonPoint *edgePts,
                                    const RibbonPoint *haloPts, int count, Camera3D cam,
                                    RibbonMode mode, Vector3 normal)
{
    VFXSlash_EnsureFallbackMask();
    if (count < 2) return;
    if (bodyPts) {
        VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        DrawRibbonStripEx(bodyPts, count, s_vfxSlashFallbackTex, cam, mode, normal);
        rlDrawRenderBatchActive();
        rlEnableBackfaceCulling();
        VFXRender_EndDraw(&scope);
    }
    if (edgePts || haloPts) {
        VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_EMISSION, VFX_SURFACE_PREMULTIPLIED, false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        if (haloPts && s_vfxSlashHaloTex.id != 0) {
            DrawRibbonStripEx(haloPts, count, s_vfxSlashHaloTex, cam, mode, normal);
        }
        if (edgePts) {
            DrawRibbonStripEx(edgePts, count, s_vfxSlashFallbackTex, cam, mode, normal);
        }
        rlDrawRenderBatchActive();
        rlEnableBackfaceCulling();
        VFXRender_EndDraw(&scope);
    }
}

// -----------------------------------------------------------------------------
// Live Config & Inspector Parameters
// -----------------------------------------------------------------------------
VFX_SlashConfig *VFX_Slash_GetLiveConfig(void)
{
    if (!s_vfxSlashLiveInit) {
        s_vfxSlashLiveCfg = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AIR_MACH);
        s_vfxSlashLiveInit = true;
    }
    return &s_vfxSlashLiveCfg;
}

VFX_SlashConfig *VFX_Slash_GetThrustLiveConfig(void)
{
    if (!s_vfxThrustLiveInit) {
        s_vfxThrustLiveCfg = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AIR_MACH);
        s_vfxThrustLiveCfg.shape   = VFX_SLASH_SHAPE_THRUST;
        s_vfxThrustLiveCfg.width   = 0.45f;
        s_vfxThrustLiveCfg.airEdge = 0.35f;
        s_vfxThrustLiveInit = true;
    }
    return &s_vfxThrustLiveCfg;
}

void VFX_Slash_ApplyPreset(VFX_SlashConfig *cfg, VFX_SlashPreset preset)
{
    if (!cfg) return;
    if (preset < 0 || preset >= VFX_SLASH_PRESET_COUNT) preset = VFX_SLASH_PRESET_AIR_MACH;
    VFX_SlashShape keepShape = cfg->shape;
    *cfg = VFX_Slash_DefaultConfig(preset);
    if (keepShape >= VFX_SLASH_SHAPE_ARC && keepShape <= VFX_SLASH_SHAPE_THRUST) {
        cfg->shape = keepShape;
    }
    if (cfg->shape == VFX_SLASH_SHAPE_THRUST) {
        cfg->width = 0.45f;
    }
}

int VFX_Slash_GetParams(VFX_SlashConfig *cfg, VFX_ParamDef *out, int maxCount)
{
    if (!cfg || !out || maxCount <= 0) return 0;
    int n = 0;
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Preset", .group = "Slash", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->preset, .minInt = 0, .maxInt = VFX_SLASH_PRESET_COUNT - 1,
        .enumNames = s_vfxSlashPresetLabels, .enumCount = VFX_SLASH_PRESET_COUNT
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Form", .group = "Slash", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->shape, .minInt = 0, .maxInt = 5,
        .enumNames = s_vfxSlashFormLabels, .enumCount = 6
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Distortion", .group = "Slash", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->distortion, .minFloat = 0.0f, .maxFloat = 3.0f, .stepFloat = 0.1f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Chromatic", .group = "Slash", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->chromatic, .minFloat = 0.0f, .maxFloat = 2.5f, .stepFloat = 0.05f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Air Edge", .group = "Slash", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->airEdge, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Radius (m)", .group = "Slash", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->radius, .minFloat = 1.0f, .maxFloat = 4.5f, .stepFloat = 0.1f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Blade Width", .group = "Slash", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->width, .minFloat = 0.40f, .maxFloat = 2.20f, .stepFloat = 0.05f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Arc (deg)", .group = "Slash", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->arcDeg, .minFloat = 90.0f, .maxFloat = 350.0f, .stepFloat = 5.0f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Tilt (deg)", .group = "Slash", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->tiltDeg, .minFloat = -85.0f, .maxFloat = 85.0f, .stepFloat = 5.0f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Glow", .group = "Slash", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->glow, .minFloat = 0.0f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Duration (s)", .group = "Slash", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->duration, .minFloat = 0.25f, .maxFloat = 1.20f, .stepFloat = 0.05f
    };
    return n;
}

const char *VFX_SlashPreset_Name(VFX_SlashPreset preset)
{
    if (preset < 0 || preset >= VFX_SLASH_PRESET_COUNT) preset = VFX_SLASH_PRESET_AIR_MACH;
    return s_vfxSlashPresetLabels[preset];
}

// -----------------------------------------------------------------------------
// 10 Exact Presets from AAA Sword Slash VFX Studio Pro
// -----------------------------------------------------------------------------
VFX_SlashConfig VFX_Slash_DefaultConfig(VFX_SlashPreset preset)
{
    VFX_SlashConfig c;
    memset(&c, 0, sizeof(c));

    c.preset      = preset;
    c.shape       = VFX_SLASH_SHAPE_ARC;
    c.texId       = VFX_SLASH_TEX_AIR_MACH;
    c.shaderMode  = 0;
    c.dir         = (Vector3){ 0.0f, 0.0f, 1.0f };
    c.planeNormal = (Vector3){ 0.0f, 0.0f, 0.0f };
    c.radius      = 2.55f;
    c.width       = 1.25f;
    c.arcDeg      = 225.0f;
    c.range       = 6.0f;
    c.tiltDeg     = 16.0f;
    c.twist       = 0.24f;
    c.duration    = 0.62f;
    c.scale       = 1.0f;
    c.texScale    = 1.15f;
    c.texContrast = 1.25f;
    c.glow        = 0.00f;
    c.airEdge     = 0.00f;
    c.distortion  = 0.00f;
    c.chromatic   = 0.45f;
    c.coreColor   = (Color){ 235, 250, 255, 255 };
    c.midColor    = (Color){ 140, 217, 255, 255 };
    c.edgeColor   = (Color){  38,  89, 153, 255 };

    switch (preset) {
        case VFX_SLASH_PRESET_AIR_MACH:
            c.texId       = VFX_SLASH_TEX_AIR_MACH;
            c.shaderMode  = 0;
            c.coreColor   = (Color){ 235, 250, 255, 255 };
            c.midColor    = (Color){ 140, 217, 255, 255 };
            c.edgeColor   = (Color){  38,  89, 153, 255 };
            c.texScale    = 1.15f;
            c.texContrast = 1.25f;
            c.glow        = 0.00f;
            c.airEdge     = 0.00f; // 100% pure invisible optical distortion!
            c.distortion  = 1.65f;
            c.chromatic   = 0.45f;
            c.duration    = 0.62f;
            break;

        case VFX_SLASH_PRESET_FLAME_PLASMA:
            c.texId       = VFX_SLASH_TEX_FLAME_PLASMA;
            c.shaderMode  = 3;
            c.coreColor   = (Color){ 255, 250, 209, 255 };
            c.midColor    = (Color){ 255,  92,  10, 255 };
            c.edgeColor   = (Color){ 107,   8,   3, 255 };
            c.texScale    = 1.20f;
            c.texContrast = 1.35f;
            c.glow        = 1.65f;
            c.airEdge     = 0.12f;
            c.distortion  = 0.00f;
            c.chromatic   = 0.45f;
            c.duration    = 0.62f;
            break;

        case VFX_SLASH_PRESET_SUMIE_INK:
            c.texId       = VFX_SLASH_TEX_SUMIE_BRUSH;
            c.shaderMode  = 1;
            c.coreColor   = (Color){   5,   5,   8, 255 };
            c.midColor    = (Color){ 242, 242, 235, 255 };
            c.edgeColor   = (Color){ 224,  36,  26, 255 };
            c.texScale    = 1.10f;
            c.texContrast = 1.55f;
            c.glow        = 0.55f;
            c.airEdge     = 0.05f;
            c.distortion  = 0.00f;
            c.chromatic   = 0.20f;
            c.duration    = 0.66f;
            break;

        case VFX_SLASH_PRESET_VOID_COSMOS:
            c.texId       = VFX_SLASH_TEX_VOID_COSMOS;
            c.shaderMode  = 7;
            c.coreColor   = (Color){   0,   0,   5, 255 };
            c.midColor    = (Color){ 204,  36, 255, 255 };
            c.edgeColor   = (Color){  61,   5, 133, 255 };
            c.texScale    = 1.15f;
            c.texContrast = 1.40f;
            c.glow        = 1.55f;
            c.airEdge     = 0.22f;
            c.distortion  = 0.00f;
            c.chromatic   = 1.45f;
            c.duration    = 0.72f;
            break;

        case VFX_SLASH_PRESET_WATER_CAUSTICS:
            c.texId       = VFX_SLASH_TEX_WATER_CAUSTICS;
            c.shaderMode  = 2;
            c.coreColor   = (Color){ 235, 252, 255, 255 };
            c.midColor    = (Color){  26, 199, 250, 255 };
            c.edgeColor   = (Color){   5,  71, 158, 255 };
            c.texScale    = 1.25f;
            c.texContrast = 1.30f;
            c.glow        = 1.15f;
            c.airEdge     = 0.25f;
            c.distortion  = 0.00f;
            c.chromatic   = 0.75f;
            c.duration    = 0.65f;
            break;

        case VFX_SLASH_PRESET_LIGHTNING_ARCS:
            c.texId       = VFX_SLASH_TEX_LIGHTNING_ARCS;
            c.shaderMode  = 4;
            c.coreColor   = (Color){ 245, 255, 255, 255 };
            c.midColor    = (Color){  56, 194, 255, 255 };
            c.edgeColor   = (Color){ 115,  36, 250, 255 };
            c.texScale    = 1.05f;
            c.texContrast = 1.50f;
            c.glow        = 1.95f;
            c.airEdge     = 0.20f;
            c.distortion  = 0.00f;
            c.chromatic   = 1.25f;
            c.duration    = 0.48f;
            break;

        case VFX_SLASH_PRESET_VORONOI_ICE:
            c.texId       = VFX_SLASH_TEX_VORONOI_ICE;
            c.shaderMode  = 6;
            c.coreColor   = (Color){ 240, 252, 255, 255 };
            c.midColor    = (Color){  76, 219, 255, 255 };
            c.edgeColor   = (Color){  20,  87, 184, 255 };
            c.texScale    = 1.35f;
            c.texContrast = 1.40f;
            c.glow        = 1.25f;
            c.airEdge     = 0.30f;
            c.distortion  = 0.00f;
            c.chromatic   = 1.10f;
            c.duration    = 0.66f;
            break;

        case VFX_SLASH_PRESET_BLOOD_MOON:
            c.texId       = VFX_SLASH_TEX_SUMIE_BRUSH;
            c.shaderMode  = 5;
            c.coreColor   = (Color){   5,   0,   3, 255 };
            c.midColor    = (Color){ 245,  13,  26, 255 };
            c.edgeColor   = (Color){  97,   0,  10, 255 };
            c.texScale    = 1.25f;
            c.texContrast = 1.45f;
            c.glow        = 1.45f;
            c.airEdge     = 0.10f;
            c.distortion  = 0.00f;
            c.chromatic   = 0.65f;
            c.duration    = 0.64f;
            break;

        case VFX_SLASH_PRESET_SACRED_RUNES:
            c.texId       = VFX_SLASH_TEX_SACRED_RUNES;
            c.shaderMode  = 3; // Golden energy ramp
            c.coreColor   = (Color){ 255, 250, 217, 255 };
            c.midColor    = (Color){ 255, 194,  46, 255 };
            c.edgeColor   = (Color){ 173,  82,  10, 255 };
            c.texScale    = 1.00f;
            c.texContrast = 1.45f;
            c.glow        = 1.65f;
            c.airEdge     = 0.16f;
            c.distortion  = 0.00f;
            c.chromatic   = 0.40f;
            c.duration    = 0.68f;
            break;

        case VFX_SLASH_PRESET_CRACKED_MAGMA:
            c.texId       = VFX_SLASH_TEX_CRACKED_MAGMA;
            c.shaderMode  = 8;
            c.coreColor   = (Color){ 255, 240, 166, 255 };
            c.midColor    = (Color){ 255,  82,   5, 255 };
            c.edgeColor   = (Color){  23,  15,  15, 255 };
            c.texScale    = 1.30f;
            c.texContrast = 1.55f;
            c.glow        = 1.65f;
            c.airEdge     = 0.10f;
            c.distortion  = 0.00f;
            c.chromatic   = 0.55f;
            c.duration    = 0.70f;
            break;

        case VFX_SLASH_PRESET_JADE_WIND:
            c.texId       = VFX_SLASH_TEX_SILK_RIBBON;
            c.shaderMode  = 9;
            c.coreColor   = (Color){ 230, 255, 245, 255 };
            c.midColor    = (Color){  56, 235, 173, 255 };
            c.edgeColor   = (Color){  15, 107,  92, 255 };
            c.texScale    = 1.15f;
            c.texContrast = 1.15f;
            c.glow        = 1.05f;
            c.airEdge     = 0.22f;
            c.distortion  = 0.00f;
            c.chromatic   = 0.70f;
            c.duration    = 0.54f;
            break;

        case VFX_SLASH_PRESET_GLACIAL_INK:
            /* High-contrast Ink-Glacier calligraphy stroke: opaque midnight-indigo
             * core (mode 5) edged in blazing diamond-cyan frost so every slash pops
             * cleanly on BOTH dark arenas and bright daylight sand/snow. */
            c.texId       = VFX_SLASH_TEX_SUMIE_BRUSH;
            c.shaderMode  = 5;
            c.coreColor   = (Color){   7,  22,  58, 255 };
            c.midColor    = (Color){  92, 232, 255, 255 };
            c.edgeColor   = (Color){  18,  84, 186, 255 };
            c.texScale    = 1.22f;
            c.texContrast = 1.42f;
            c.glow        = 1.45f;
            c.airEdge     = 0.14f;
            c.distortion  = 0.00f;
            c.chromatic   = 0.72f;
            c.duration    = 0.62f;
            break;

        case VFX_SLASH_PRESET_FORGED_STEEL:
            /* Exquisite Wuxia Metal swordsmanship (Hàn Thiết Ngân Mang):
             * Bold gunmetal calligraphy body + burnished platinum-silver rim +
             * incandescent pale champagne-gold cutting wire + whisper of refraction. */
            c.texId       = VFX_SLASH_TEX_SUMIE_BRUSH;
            c.shaderMode  = 10;
            c.coreColor   = (Color){  12,  16,  26, 255 };
            c.midColor    = (Color){ 205, 224, 245, 255 };
            c.edgeColor   = (Color){ 255, 240, 188, 255 };
            c.texScale    = 1.22f;
            c.texContrast = 1.25f;
            c.glow        = 1.65f;
            c.airEdge     = 0.24f;
            c.distortion  = 0.00f;
            c.chromatic   = 0.00f;
            c.duration    = 0.44f;
            break;

        case VFX_SLASH_PRESET_AZURE_QI:
            /* Độc Cô Cửu Kiếm blazing single-core sword-qi silk: smooth AIR_MACH
             * single razor white-hot core + electric cobalt-azure glow (zero 3-stripe bands). */
            c.texId       = VFX_SLASH_TEX_AIR_MACH;
            c.shaderMode  = 6;
            c.coreColor   = (Color){ 250, 254, 255, 255 };
            c.midColor    = (Color){  46, 168, 255, 255 };
            c.edgeColor   = (Color){  10,  46, 172, 255 };
            c.texScale    = 1.00f;
            c.texContrast = 0.88f;
            c.glow        = 2.15f;
            c.airEdge     = 0.34f;
            c.distortion  = 0.00f;
            c.chromatic   = 0.90f;
            c.duration    = 0.54f;
            break;

        default:
            break;
    }
    return c;
}

// -----------------------------------------------------------------------------
// Spawn / Kill / Weapon-Linked Helpers
// -----------------------------------------------------------------------------
static int VFXSlash_AllocSlot(void)
{
    for (int i = 0; i < VC_SLASH_MAX; i++) {
        if (!s_vfxSlashes[i].active) return i;
    }
    return 0;
}

static Vector3 VFXSlash_ResolvePlaneNormal(Vector3 dir, Vector3 planeNormal, float tiltDeg)
{
    Vector3 n;
    if (Vector3LengthSqr(planeNormal) > 1e-5f) {
        n = Vector3Normalize(planeNormal);
    } else {
        Vector3 up   = { 0.0f, 1.0f, 0.0f };
        Vector3 side = Vector3CrossProduct(up, dir);
        if (Vector3LengthSqr(side) < 1e-5f) side = (Vector3){ 1.0f, 0.0f, 0.0f };
        side = Vector3Normalize(side);
        float tilt = tiltDeg * DEG2RAD;
        n = Vector3Add(Vector3Scale(up, cosf(tilt)), Vector3Scale(side, -sinf(tilt)));
    }
    n = Vector3Subtract(n, Vector3Scale(dir, Vector3DotProduct(n, dir)));
    return (Vector3LengthSqr(n) > 1e-5f) ? Vector3Normalize(n) : (Vector3){ 0.0f, 1.0f, 0.0f };
}

static void VFXSlash_ReleaseWake(VC_SlashInst *inst)
{
    if (!inst || inst->wakeHandle == MOTION_FIELD_INVALID) return;
    MotionFields_EndWake(inst->wakeHandle);
    inst->wakeHandle = MOTION_FIELD_INVALID;
    if (s_vfxSlashWakeCount > 0) s_vfxSlashWakeCount--;
}

static void VFXSlash_ActivateAutoForce(VC_SlashInst *inst)
{
    if (!inst || inst->forceSpawned) return;
    inst->forceSpawned = true;
    const VFX_SlashConfig *cfg = &inst->cfg;
    if (cfg->shape == VFX_SLASH_SHAPE_WEAPON_RIBBON) return;

    float sc = (cfg->scale > 0.05f) ? cfg->scale : 1.0f;
    if (cfg->shape == VFX_SLASH_SHAPE_CRESCENT_WAVE) {
        if (s_vfxSlashWakeCount < VC_SLASH_MAX_AUTO_WAKES) {
            MotionWakeDesc wd = {
                .radiusM             = Clamp(cfg->width * sc * 1.85f, 1.90f, 3.00f),
                .tailLifetimeSec     = 0.72f,
                .emissionDurationSec = cfg->duration + 0.16f,
                .velocityScale       = 0.85f,
                .swirlMps            = 4.2f,
                .priority            = 10,
                .receiverMask        = MOTION_RECEIVER_ALL_ENV
            };
            MotionFieldHandle h = MotionFields_CreateWake(&wd);
            if (h != MOTION_FIELD_INVALID) {
                inst->wakeHandle = h;
                s_vfxSlashWakeCount++;
                Vector3 adv = Vector3Add(cfg->origin, Vector3Scale(inst->dir, inst->dist));
                float gY = VFX_GroundHeightFromMap(adv.x, adv.z, NULL);
                if (!isfinite(gY) || gY < -1000.0f) gY = 0.0f;
                if (adv.y > gY + 0.85f) adv.y = gY + 0.85f;
                float spd = (cfg->range - 0.80f) * 2.0f / fmaxf(cfg->duration, 0.10f);
                MotionFields_RecordWake(h, adv,
                                        Vector3Add(Vector3Scale(inst->dir, spd),
                                                   (Vector3){ 0.0f, 2.0f, 0.0f }),
                                        false);
            }
        }
        return;
    }

    if (cfg->shape == VFX_SLASH_SHAPE_THRUST) {
        float spd = Clamp(cfg->range / fmaxf(cfg->duration, 0.10f), 12.0f, 28.0f);
        MotionDirectionalWaveDesc dw = {
            .origin         = cfg->origin,
            .axis           = inst->dir,
            .speedMps       = spd,
            .halfWidthM     = Clamp(1.10f * sc, 0.70f, 1.80f),
            .peakForceN     = 28.0f * Clamp(sc, 0.5f, 1.8f),
            .decayDistanceM = fmaxf(cfg->range * 1.15f, 3.5f),
            .startRadiusM   = 1.15f * sc,
            .endRadiusM     = 2.15f * sc,
            .durationSec    = Clamp(cfg->duration + 0.18f, 0.28f, 0.55f),
            .attackSec      = 0.04f,
            .fadeSec        = 0.14f,
            .receiverMask   = MOTION_RECEIVER_ALL_ENV
        };
        MotionFields_SpawnDirectionalPressureWave(&dw);
        return;
    }

    if (cfg->shape == VFX_SLASH_SHAPE_WHIRLWIND) {
        float r = Clamp(cfg->radius * sc * 1.65f, 2.8f, 5.4f);
        Wind_SpawnVortex(cfg->origin, (Vector3){ 0.0f, 1.0f, 0.0f }, r, 13.5f, 3.2f, 0.55f);
        return;
    }

    if (cfg->shape == VFX_SLASH_SHAPE_SEVER_LINE) {
        Vector3 mid = Vector3Lerp(cfg->origin, cfg->endPos, 0.5f);
        float len = Vector3Distance(cfg->origin, cfg->endPos);
        float r = Clamp(len * 0.75f + 1.4f, 2.6f, 4.2f);
        Wind_SpawnGust(mid, inst->dir, r, 11.0f, 0.38f);
        return;
    }

    /* VFX_SLASH_SHAPE_ARC */
    float r = Clamp(cfg->radius * sc * 1.65f, 2.6f, 5.0f);
    Wind_SpawnGust(cfg->origin, inst->dir, r, 11.5f, 0.42f);
}

static int VFXSlash_SpawnInternal(const VFX_SlashConfig *cfg, float startDelay)
{
    int slot = VFXSlash_AllocSlot();
    VC_SlashInst *inst = &s_vfxSlashes[slot];
    VFXSlash_ReleaseWake(inst);
    memset(inst, 0, sizeof(*inst));

    inst->active = true;
    inst->id     = s_vfxSlashNextId++;
    inst->cfg    = *cfg;
    inst->delay  = startDelay;

    if (inst->cfg.duration <= 0.05f) inst->cfg.duration = 0.58f;
    if (inst->cfg.scale <= 0.05f)    inst->cfg.scale    = 1.0f;
    if (inst->cfg.width <= 0.05f)    inst->cfg.width    = 1.15f;
    if (inst->cfg.radius <= 0.15f)   inst->cfg.radius   = 2.4f;
    if (inst->cfg.range <= 0.4f)     inst->cfg.range    = 5.8f;

    Vector3 d = (Vector3LengthSqr(cfg->dir) > 1e-5f)
                    ? Vector3Normalize(cfg->dir)
                    : (Vector3){ 0.0f, 0.0f, 1.0f };
    if (cfg->shape == VFX_SLASH_SHAPE_CRESCENT_WAVE && fabsf(d.y) <= 0.05f) {
        d.y = 0.0f;
        d = (Vector3LengthSqr(d) > 1e-5f) ? Vector3Normalize(d) : (Vector3){ 0.0f, 0.0f, 1.0f };
    }

    float arcDeg = cfg->arcDeg;
    if (cfg->shape == VFX_SLASH_SHAPE_WHIRLWIND) {
        arcDeg = 350.0f;
        inst->cfg.tiltDeg = 4.0f;
    }

    float sgn    = (arcDeg < 0.0f) ? -1.0f : 1.0f;
    float maxArc = (cfg->shape == VFX_SLASH_SHAPE_CRESCENT_WAVE) ? 165.0f : 355.0f;
    float mag    = Clamp(fabsf(arcDeg), 35.0f, maxArc);

    inst->dir         = d;
    inst->planeNormal = VFXSlash_ResolvePlaneNormal(d, cfg->planeNormal, inst->cfg.tiltDeg);
    inst->arcRad      = sgn * mag * DEG2RAD;
    inst->dist        = (cfg->shape == VFX_SLASH_SHAPE_CRESCENT_WAVE) ? 0.80f : 0.0f;
    if (startDelay <= 0.0f) {
        VFXSlash_ActivateAutoForce(inst);
    }
    return inst->id;
}

int VFX_Slash_Spawn(const VFX_SlashConfig *cfg)
{
    if (!cfg) return -1;
    if (cfg->shape == VFX_SLASH_SHAPE_CROSS) {
        VFX_SlashConfig c1 = *cfg;
        c1.shape       = VFX_SLASH_SHAPE_ARC;
        c1.tiltDeg     = 38.0f;
        c1.arcDeg      = 205.0f;
        c1.planeNormal = (Vector3){ 0.0f, 0.0f, 0.0f };
        int id = VFXSlash_SpawnInternal(&c1, 0.0f);

        VFX_SlashConfig c2 = c1;
        c2.tiltDeg = -38.0f;
        c2.arcDeg  = -205.0f;
        VFXSlash_SpawnInternal(&c2, 0.065f);
        return id;
    }
    return VFXSlash_SpawnInternal(cfg, 0.0f);
}

void VFX_Slash_Kill(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_SLASH_MAX; i++) {
        if (s_vfxSlashes[i].active && s_vfxSlashes[i].id == handle) {
            VFXSlash_ReleaseWake(&s_vfxSlashes[i]);
            s_vfxSlashes[i].active = false;
            return;
        }
    }
}

int VFX_Slash_SpawnFromWeapon(VFX_SlashPreset preset, Vector3 worldBase, Vector3 worldTip,
                              Vector3 swingDir, Vector3 planeNormal,
                              float arcDeg, float duration, float scale)
{
    VFX_SlashConfig cfg = VFX_Slash_DefaultConfig(preset);
    cfg.shape = VFX_SLASH_SHAPE_ARC;
    Vector3 bladeVec = Vector3Subtract(worldTip, worldBase);
    float bladeLen   = Vector3Length(bladeVec);
    cfg.origin       = worldBase;
    cfg.dir          = (Vector3LengthSqr(swingDir) > 1e-5f) ? Vector3Normalize(swingDir)
                       : ((bladeLen > 1e-4f) ? Vector3Scale(bladeVec, 1.0f / bladeLen) : (Vector3){ 0.0f, 0.0f, 1.0f });
    cfg.planeNormal  = planeNormal;
    cfg.radius       = fmaxf(1.25f, bladeLen * 1.65f);
    cfg.width        = fmaxf(0.70f, bladeLen * 0.95f);
    if (fabsf(arcDeg) > 1.0f) cfg.arcDeg = arcDeg;
    if (duration > 0.05f)     cfg.duration = duration;
    if (scale > 0.05f)        cfg.scale = scale;
    return VFX_Slash_Spawn(&cfg);
}

int VFX_Slash_SpawnThrust(VFX_SlashPreset preset, Vector3 origin, Vector3 dir,
                          float length, float radius, float duration, float scale)
{
    VFX_SlashConfig cfg = VFX_Slash_DefaultConfig(preset);
    cfg.shape    = VFX_SLASH_SHAPE_THRUST;
    cfg.origin   = origin;
    cfg.dir      = (Vector3LengthSqr(dir) > 1e-5f) ? Vector3Normalize(dir) : (Vector3){ 0.0f, 0.0f, 1.0f };
    cfg.range    = (length > 0.3f) ? length : 3.2f;
    cfg.width    = (radius > 0.01f) ? (radius / 0.24f) : 0.45f;
    cfg.duration = (duration > 0.05f) ? duration : 0.28f;
    cfg.scale    = (scale > 0.05f) ? scale : 1.0f;
    if (preset == VFX_SLASH_PRESET_AIR_MACH && cfg.airEdge < 0.35f) cfg.airEdge = 0.35f;
    return VFX_Slash_Spawn(&cfg);
}

int VFX_Slash_BeginWeaponRibbon(VFX_SlashPreset preset, float duration, float scale)
{
    VFX_SlashConfig cfg = VFX_Slash_DefaultConfig(preset);
    cfg.shape    = VFX_SLASH_SHAPE_WEAPON_RIBBON;
    cfg.duration = (duration > 0.05f) ? duration : 0.30f;
    cfg.scale    = (scale > 0.05f) ? scale : 1.0f;
    return VFX_Slash_Spawn(&cfg);
}

void VFX_Slash_FeedWeaponSample(int handle, Vector3 worldBase, Vector3 worldTip)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_SLASH_MAX; i++) {
        VC_SlashInst *inst = &s_vfxSlashes[i];
        if (!inst->active || inst->id != handle || inst->cfg.shape != VFX_SLASH_SHAPE_WEAPON_RIBBON) continue;
        if (inst->weaponEnded) return;
        if (inst->weaponCount > 0) {
            if (Vector3Distance(inst->weaponPts[0].tip, worldTip) < 0.025f) return;
        }
        int keep = (inst->weaponCount < VC_SLASH_WEAPON_PTS) ? inst->weaponCount : (VC_SLASH_WEAPON_PTS - 1);
        for (int k = keep; k > 0; k--) {
            inst->weaponPts[k] = inst->weaponPts[k - 1];
        }
        inst->weaponPts[0].base = worldBase;
        inst->weaponPts[0].tip  = worldTip;
        inst->weaponPts[0].age  = 0.0f;
        inst->weaponCount       = keep + 1;
        return;
    }
}

void VFX_Slash_EndWeaponRibbon(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_SLASH_MAX; i++) {
        if (s_vfxSlashes[i].active && s_vfxSlashes[i].id == handle) {
            s_vfxSlashes[i].weaponEnded = true;
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// Update (Pure Slash Kinematics Only)
// -----------------------------------------------------------------------------
static void VC_Slash_Update(float dt)
{
    bool needSnapshot = false;
    for (int i = 0; i < VC_SLASH_MAX; i++) {
        VC_SlashInst *inst = &s_vfxSlashes[i];
        if (!inst->active) continue;

        if (inst->delay > 0.0f) {
            inst->delay -= dt;
            if (inst->delay <= 0.0f) VFXSlash_ActivateAutoForce(inst);
            continue;
        }
        if (!inst->forceSpawned) VFXSlash_ActivateAutoForce(inst);
        inst->elapsed += dt;

        if (inst->cfg.shape == VFX_SLASH_SHAPE_WEAPON_RIBBON) {
            float maxAge = inst->cfg.duration;
            int write = 0;
            for (int k = 0; k < inst->weaponCount; k++) {
                inst->weaponPts[k].age += dt;
                if (inst->weaponPts[k].age < maxAge) {
                    inst->weaponPts[write++] = inst->weaponPts[k];
                }
            }
            inst->weaponCount = write;
            if ((inst->weaponEnded && inst->weaponCount < 2) ||
                (!inst->weaponEnded && inst->elapsed > maxAge * 6.0f && inst->weaponCount < 2)) {
                inst->active = false;
            } else if (inst->cfg.distortion > 0.01f) {
                needSnapshot = true;
            }
            continue;
        }

        if (inst->cfg.shape == VFX_SLASH_SHAPE_CRESCENT_WAVE) {
            float t01  = Clamp(inst->elapsed / inst->cfg.duration, 0.0f, 1.0f);
            float ease = 1.0f - powf(1.0f - t01, 2.0f);
            inst->dist = 0.80f + (inst->cfg.range - 0.80f) * ease;
            if (inst->wakeHandle != MOTION_FIELD_INVALID) {
                Vector3 adv = Vector3Add(inst->cfg.origin, Vector3Scale(inst->dir, inst->dist));
                float gY = VFX_GroundHeightFromMap(adv.x, adv.z, NULL);
                if (!isfinite(gY) || gY < -1000.0f) gY = 0.0f;
                if (adv.y > gY + 0.85f) adv.y = gY + 0.85f;
                float spd = (inst->cfg.range - 0.80f) * 2.0f * (1.0f - t01)
                          / fmaxf(inst->cfg.duration, 0.10f);
                MotionFields_RecordWake(inst->wakeHandle, adv,
                                        Vector3Add(Vector3Scale(inst->dir, spd),
                                                   (Vector3){ 0.0f, 2.0f, 0.0f }),
                                        false);
            }
        }

        if (inst->elapsed >= inst->cfg.duration) {
            VFXSlash_ReleaseWake(inst);
            inst->active = false;
        } else if (inst->cfg.distortion > 0.01f) {
            needSnapshot = true;
        }
    }
    if (needSnapshot) {
        SceneTargets_RequestSceneSnapshot();
    }
}

// -----------------------------------------------------------------------------
// Shared Shader Bind Helper
// -----------------------------------------------------------------------------
static bool VFXSlash_BeginPass(int pass, const VFX_SlashConfig *cfg, float t01,
                               Texture2D tex, VFXRenderScope *outScope)
{
    VFXSlash_EnsureShader();
    if (s_slashShader.id == 0 || s_slashShader.locs == NULL) return false;

    Texture2D sceneTex = (pass == 2) ? SceneTargets_GetSceneSnapshotTexture() : (Texture2D){0};
    int hasScene = (pass == 2 && sceneTex.id != 0) ? 1 : 0;
    if (pass == 2 && !hasScene) return false;

    VFXRenderPass rPass    = (pass == 1) ? VFX_RENDER_PASS_EMISSION : VFX_RENDER_PASS_BODY;
    VFXSurfaceMode rBlend  = (pass == 1) ? VFX_SURFACE_PREMULTIPLIED : VFX_SURFACE_ALPHA;
    *outScope = VFXRender_BeginDraw(rPass, rBlend, false);
    SkillManager_BeginShader(s_slashShader);

    float passF = (float)pass;
    float modeF = (float)cfg->shaderMode;
    float coreRGB[3] = { cfg->coreColor.r / 255.0f, cfg->coreColor.g / 255.0f, cfg->coreColor.b / 255.0f };
    float midRGB[3]  = { cfg->midColor.r  / 255.0f, cfg->midColor.g  / 255.0f, cfg->midColor.b  / 255.0f };
    float edgeRGB[3] = { cfg->edgeColor.r / 255.0f, cfg->edgeColor.g / 255.0f, cfg->edgeColor.b / 255.0f };

    if (s_slLocProgress    >= 0) SetShaderValue(s_slashShader, s_slLocProgress,    &t01,              SHADER_UNIFORM_FLOAT);
    if (s_slLocRenderPass  >= 0) SetShaderValue(s_slashShader, s_slLocRenderPass,  &passF,            SHADER_UNIFORM_FLOAT);
    if (s_slLocMode        >= 0) SetShaderValue(s_slashShader, s_slLocMode,        &modeF,            SHADER_UNIFORM_FLOAT);
    if (s_slLocTexScale    >= 0) SetShaderValue(s_slashShader, s_slLocTexScale,    &cfg->texScale,    SHADER_UNIFORM_FLOAT);
    if (s_slLocTexContrast >= 0) SetShaderValue(s_slashShader, s_slLocTexContrast, &cfg->texContrast, SHADER_UNIFORM_FLOAT);
    if (s_slLocGlow        >= 0) SetShaderValue(s_slashShader, s_slLocGlow,        &cfg->glow,        SHADER_UNIFORM_FLOAT);
    if (s_slLocAirEdge     >= 0) SetShaderValue(s_slashShader, s_slLocAirEdge,     &cfg->airEdge,     SHADER_UNIFORM_FLOAT);
    if (s_slLocDistortion   >= 0) SetShaderValue(s_slashShader, s_slLocDistortion,   &cfg->distortion,  SHADER_UNIFORM_FLOAT);
    if (s_slLocChromatic    >= 0) SetShaderValue(s_slashShader, s_slLocChromatic,    &cfg->chromatic,   SHADER_UNIFORM_FLOAT);
    float fullCrescentF = (cfg->shape == VFX_SLASH_SHAPE_CRESCENT_WAVE ||
                           cfg->shape == VFX_SLASH_SHAPE_THRUST ||
                           cfg->shape == VFX_SLASH_SHAPE_WEAPON_RIBBON) ? 1.0f : 0.0f;
    if (s_slLocFullCrescent >= 0) SetShaderValue(s_slashShader, s_slLocFullCrescent, &fullCrescentF,    SHADER_UNIFORM_FLOAT);
    if (s_slLocHasScene    >= 0) SetShaderValue(s_slashShader, s_slLocHasScene,    &hasScene,         SHADER_UNIFORM_INT);
    if (s_slLocCoreColor   >= 0) SetShaderValue(s_slashShader, s_slLocCoreColor,   coreRGB,           SHADER_UNIFORM_VEC3);
    if (s_slLocMidColor    >= 0) SetShaderValue(s_slashShader, s_slLocMidColor,    midRGB,            SHADER_UNIFORM_VEC3);
    if (s_slLocEdgeColor   >= 0) SetShaderValue(s_slashShader, s_slLocEdgeColor,   edgeRGB,           SHADER_UNIFORM_VEC3);
    if (hasScene && s_slLocSceneTex >= 0) {
        SetShaderValueTexture(s_slashShader, s_slLocSceneTex, sceneTex);
    }

    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlSetTexture(tex.id);
    return true;
}

static void VFXSlash_EndPass(VFXRenderScope *scope)
{
    rlSetTexture(0);
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    SkillManager_EndShader();
    VFXRender_EndDraw(scope);
}

// -----------------------------------------------------------------------------
// Exact WebGL Studio 3D Cupped & Twisted Multi-Row Crescent Grid (48 x 8)
// -----------------------------------------------------------------------------
static void VFXSlash_DrawCuppedGrid(const VFX_SlashConfig *cfg, Vector3 origin,
                                    Vector3 dir, Vector3 planeNormal, float arcRad,
                                    float radius, float width, float t01, bool refractionOnly)
{
    static Vector3 gridPos[(VC_SLASH_SEG_U + 1) * (VC_SLASH_SEG_V + 1)];
    static Vector3 gridNrm[(VC_SLASH_SEG_U + 1) * (VC_SLASH_SEG_V + 1)];
    const int row = VC_SLASH_SEG_V + 1;

    Vector3 right = Vector3Normalize(Vector3CrossProduct(planeNormal, dir));
    float twist = (cfg->twist > 0.0f) ? cfg->twist : 0.24f;

    for (int iu = 0; iu <= VC_SLASH_SEG_U; iu++) {
        float u = (float)iu / (float)VC_SLASH_SEG_U;
        float angle = (u - 0.5f) * arcRad;
        float taper = powf(fmaxf(0.0f, sinf(u * PI)), 0.62f);
        float localW = width * taper;
        float localTwist = (u - 0.5f) * twist;
        float sinTwist = sinf(localTwist);

        Vector3 radial = Vector3Add(Vector3Scale(dir, cosf(angle)), Vector3Scale(right, sinf(angle)));
        Vector3 nrm = Vector3Normalize(Vector3Add(Vector3Scale(planeNormal, 0.96f), Vector3Scale(radial, 0.22f)));

        for (int iv = 0; iv <= VC_SLASH_SEG_V; iv++) {
            float v = (float)iv / (float)VC_SLASH_SEG_V; // 0 = inner edge, 1 = outer razor edge
            float r = fmaxf(0.06f, radius - localW * (1.0f - v));
            float yCup = sinf(v * PI) * 0.14f * taper * cfg->scale + (v - 0.5f) * localW * sinTwist;

            int idx = iu * row + iv;
            gridPos[idx] = Vector3Add(origin, Vector3Add(Vector3Scale(radial, r), Vector3Scale(planeNormal, yCup)));
            gridNrm[idx] = nrm;
        }
    }

    Texture2D tex = VFXSlash_GetTexture(cfg->texId);
    int pStart = refractionOnly ? 2 : 0;
    int pEnd   = refractionOnly ? 3 : 2;
    for (int pass = pStart; pass < pEnd; pass++) {
        VFXRenderScope scope;
        if (!VFXSlash_BeginPass(pass, cfg, t01, tex, &scope)) continue;

        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);
        for (int iu = 0; iu < VC_SLASH_SEG_U; iu++) {
            float u0 = (float)iu / (float)VC_SLASH_SEG_U;
            float u1 = (float)(iu + 1) / (float)VC_SLASH_SEG_U;
            for (int iv = 0; iv < VC_SLASH_SEG_V; iv++) {
                float v0 = (float)iv / (float)VC_SLASH_SEG_V;
                float v1 = (float)(iv + 1) / (float)VC_SLASH_SEG_V;
                int a = iu * row + iv;
                int b = (iu + 1) * row + iv;
                int c = (iu + 1) * row + (iv + 1);
                int d = iu * row + (iv + 1);

                rlNormal3f(gridNrm[a].x, gridNrm[a].y, gridNrm[a].z);
                rlTexCoord2f(u0, v0); rlVertex3f(gridPos[a].x, gridPos[a].y, gridPos[a].z);
                rlTexCoord2f(u1, v0); rlVertex3f(gridPos[b].x, gridPos[b].y, gridPos[b].z);
                rlTexCoord2f(u0, v1); rlVertex3f(gridPos[d].x, gridPos[d].y, gridPos[d].z);

                rlTexCoord2f(u1, v0); rlVertex3f(gridPos[b].x, gridPos[b].y, gridPos[b].z);
                rlTexCoord2f(u1, v1); rlVertex3f(gridPos[c].x, gridPos[c].y, gridPos[c].z);
                rlTexCoord2f(u0, v1); rlVertex3f(gridPos[d].x, gridPos[d].y, gridPos[d].z);
            }
        }
        rlEnd();
        VFXSlash_EndPass(&scope);
    }
}

static void VFXSlash_DrawSeverLine(const VC_SlashInst *inst, Camera3D cam, bool refractionOnly)
{
    const VFX_SlashConfig *cfg = &inst->cfg;
    float t01 = Clamp(inst->elapsed / cfg->duration, 0.0f, 1.0f);
    Vector3 lineDir = Vector3Subtract(cfg->endPos, cfg->origin);
    float len = Vector3Length(lineDir);
    if (len < 0.05f) return;
    lineDir = Vector3Scale(lineDir, 1.0f / len);

    Vector3 toCam = Vector3Normalize(Vector3Subtract(cam.position, Vector3Lerp(cfg->origin, cfg->endPos, 0.5f)));
    Vector3 side  = Vector3CrossProduct(lineDir, toCam);
    if (Vector3LengthSqr(side) < 1e-5f) side = (Vector3){ 0.0f, 1.0f, 0.0f };
    else side = Vector3Normalize(side);

    float halfW = cfg->width * 0.35f * cfg->scale;
    Texture2D tex = VFXSlash_GetTexture(cfg->texId);

    int pStart = refractionOnly ? 2 : 0;
    int pEnd   = refractionOnly ? 3 : 2;
    for (int pass = pStart; pass < pEnd; pass++) {
        VFXRenderScope scope;
        if (!VFXSlash_BeginPass(pass, cfg, t01, tex, &scope)) continue;

        rlBegin(RL_TRIANGLES);
        rlNormal3f(toCam.x, toCam.y, toCam.z);
        rlColor4ub(255, 255, 255, 255);
        const int N = 24;
        for (int i = 0; i < N - 1; i++) {
            float u0 = (float)i / (float)(N - 1);
            float u1 = (float)(i + 1) / (float)(N - 1);
            Vector3 p0 = Vector3Lerp(cfg->origin, cfg->endPos, u0);
            Vector3 p1 = Vector3Lerp(cfg->origin, cfg->endPos, u1);
            float e0 = powf(sinf(u0 * PI), 0.55f);
            float e1 = powf(sinf(u1 * PI), 0.55f);

            Vector3 i0 = Vector3Subtract(p0, Vector3Scale(side, halfW * e0));
            Vector3 o0 = Vector3Add(p0,      Vector3Scale(side, halfW * e0));
            Vector3 i1 = Vector3Subtract(p1, Vector3Scale(side, halfW * e1));
            Vector3 o1 = Vector3Add(p1,      Vector3Scale(side, halfW * e1));

            rlTexCoord2f(u0, 0.0f); rlVertex3f(i0.x, i0.y, i0.z);
            rlTexCoord2f(u1, 0.0f); rlVertex3f(i1.x, i1.y, i1.z);
            rlTexCoord2f(u0, 1.0f); rlVertex3f(o0.x, o0.y, o0.z);

            rlTexCoord2f(u1, 0.0f); rlVertex3f(i1.x, i1.y, i1.z);
            rlTexCoord2f(u1, 1.0f); rlVertex3f(o1.x, o1.y, o1.z);
            rlTexCoord2f(u0, 1.0f); rlVertex3f(o0.x, o0.y, o0.z);
        }
        rlEnd();
        VFXSlash_EndPass(&scope);
    }
}

static inline float Slash_Smoothstep(float e0, float e1, float x)
{
    float t = Clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static void VFXSlash_DrawThrust(const VC_SlashInst *inst, Camera3D cam, bool refractionOnly)
{
    (void)cam;
    const VFX_SlashConfig *cfg = &inst->cfg;
    float t01 = Clamp(inst->elapsed / cfg->duration, 0.0f, 1.0f);

    Vector3 fwd = (Vector3LengthSqr(inst->dir) > 1e-5f) ? Vector3Normalize(inst->dir) : (Vector3){ 0.0f, 0.0f, 1.0f };
    Vector3 upRef = (fabsf(fwd.y) < 0.92f) ? (Vector3){ 0.0f, 1.0f, 0.0f } : (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 right = Vector3Normalize(Vector3CrossProduct(upRef, fwd));
    Vector3 up    = Vector3CrossProduct(fwd, right);

    float length    = ((cfg->range > 0.3f) ? cfg->range : 3.4f) * cfg->scale;
    // Ultra-sleek razor needle thickness (default width=0.45 -> ~0.10m half-width core, never a chunky paddle)
    float coreHalfW = fmaxf(0.045f, cfg->width * 0.22f) * cfg->scale;

    // Fast explosive piercing lunge over first 20% of lifetime, then sleek forward slip
    float punchT    = Clamp(t01 / 0.20f, 0.0f, 1.0f);
    float punch     = 1.0f - powf(1.0f - punchT, 3.0f);
    float curLen    = length * (0.25f + 0.75f * punch);
    float slide     = length * 0.16f * t01;
    Vector3 startPt = Vector3Add(cfg->origin, Vector3Scale(fwd, slide));

    Texture2D tex = VFXSlash_GetTexture(cfg->texId);
    int pStart = refractionOnly ? 2 : 0;
    int pEnd   = refractionOnly ? 3 : 2;

    const int SEG_Z = 20;

    for (int pass = pStart; pass < pEnd; pass++) {
        VFXRenderScope scope;
        if (!VFXSlash_BeginPass(pass, cfg, t01, tex, &scope)) continue;

        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);

        // 1. Razor-slender central piercing needle (2 orthogonal crossed planes, hot spine at center, soft feathered outer edge)
        for (int fin = 0; fin < 2; fin++) {
            Vector3 finAxis = (fin == 0) ? right : up;
            Vector3 finNorm = (fin == 0) ? up    : right;
            rlNormal3f(finNorm.x, finNorm.y, finNorm.z);

            for (int iz = 0; iz < SEG_Z; iz++) {
                float u0 = (float)iz / (float)SEG_Z;
                float u1 = (float)(iz + 1) / (float)SEG_Z;

                // Sleek needle profile: thin whip tail -> crisp piercing shoulder at u=0.76 -> needle tip at u=1.0
                float prof0 = (u0 < 0.76f)
                    ? (0.15f + 0.85f * powf(u0 / 0.76f, 0.65f)) * Slash_Smoothstep(0.0f, 0.18f, u0)
                    : powf(Clamp((1.0f - u0) / 0.24f, 0.0f, 1.0f), 0.78f);
                float prof1 = (u1 < 0.76f)
                    ? (0.15f + 0.85f * powf(u1 / 0.76f, 0.65f)) * Slash_Smoothstep(0.0f, 0.18f, u1)
                    : powf(Clamp((1.0f - u1) / 0.24f, 0.0f, 1.0f), 0.78f);
                if (iz == SEG_Z - 1) prof1 = 0.0f;

                float w0 = coreHalfW * prof0;
                float w1 = coreHalfW * prof1;

                Vector3 c0 = Vector3Add(startPt, Vector3Scale(fwd, u0 * curLen));
                Vector3 c1 = Vector3Add(startPt, Vector3Scale(fwd, u1 * curLen));

                for (int side = -1; side <= 1; side += 2) {
                    Vector3 e0 = Vector3Add(c0, Vector3Scale(finAxis, (float)side * w0));
                    Vector3 e1 = Vector3Add(c1, Vector3Scale(finAxis, (float)side * w1));

                    // Hot blazing spine strictly at the center axis (v=0.86), feathered smoothly to zero at outer edge (v=0.02)
                    rlTexCoord2f(u0, 0.86f); rlVertex3f(c0.x, c0.y, c0.z);
                    rlTexCoord2f(u1, 0.86f); rlVertex3f(c1.x, c1.y, c1.z);
                    rlTexCoord2f(u0, 0.02f); rlVertex3f(e0.x, e0.y, e0.z);

                    rlTexCoord2f(u1, 0.86f); rlVertex3f(c1.x, c1.y, c1.z);
                    rlTexCoord2f(u1, 0.02f); rlVertex3f(e1.x, e1.y, e1.z);
                    rlTexCoord2f(u0, 0.02f); rlVertex3f(e0.x, e0.y, e0.z);
                }
            }
        }

        // 2. Four delicate flanking air-shear speed-lines (offset fine piercing needles conveying supersonic velocity)
        static const float kAng[4]   = { 0.45f, 2.05f, 3.60f, 5.15f };
        static const float kRad[4]   = { 1.55f, 1.95f, 1.65f, 2.15f };
        static const float kStart[4] = { 0.08f, 0.18f, 0.12f, 0.24f };
        static const float kEnd[4]   = { 0.88f, 0.94f, 0.84f, 0.96f };
        const int SEG_S = 10;

        for (int s = 0; s < 4; s++) {
            float ca = cosf(kAng[s]), sa = sinf(kAng[s]);
            Vector3 radDir  = Vector3Add(Vector3Scale(right, ca), Vector3Scale(up, sa));
            Vector3 tanDir  = Vector3Add(Vector3Scale(right, -sa), Vector3Scale(up, ca));
            float   offR    = coreHalfW * kRad[s] * (0.90f + 0.35f * t01);
            float   lineW   = coreHalfW * 0.34f;
            float   zStart  = curLen * kStart[s];
            float   zSpan   = curLen * (kEnd[s] - kStart[s]);

            rlNormal3f(radDir.x, radDir.y, radDir.z);
            for (int iz = 0; iz < SEG_S; iz++) {
                float u0 = (float)iz / (float)SEG_S;
                float u1 = (float)(iz + 1) / (float)SEG_S;
                float env0 = powf(sinf(Clamp(u0, 0.0f, 1.0f) * PI), 0.70f);
                float env1 = powf(sinf(Clamp(u1, 0.0f, 1.0f) * PI), 0.70f);
                // Taper radially inward toward tip so the speed-lines converge gracefully toward the spear point
                float r0 = offR * (1.0f - 0.58f * u0);
                float r1 = offR * (1.0f - 0.58f * u1);

                Vector3 p0 = Vector3Add(Vector3Add(startPt, Vector3Scale(fwd, zStart + u0 * zSpan)), Vector3Scale(radDir, r0));
                Vector3 p1 = Vector3Add(Vector3Add(startPt, Vector3Scale(fwd, zStart + u1 * zSpan)), Vector3Scale(radDir, r1));
                Vector3 a0 = Vector3Add(p0, Vector3Scale(tanDir,  lineW * env0));
                Vector3 b0 = Vector3Add(p0, Vector3Scale(tanDir, -lineW * env0));
                Vector3 a1 = Vector3Add(p1, Vector3Scale(tanDir,  lineW * env1));
                Vector3 b1 = Vector3Add(p1, Vector3Scale(tanDir, -lineW * env1));

                rlColor4ub(255, 255, 255, 215);
                rlTexCoord2f(u0, 0.84f); rlVertex3f(p0.x, p0.y, p0.z);
                rlTexCoord2f(u1, 0.84f); rlVertex3f(p1.x, p1.y, p1.z);
                rlTexCoord2f(u0, 0.04f); rlVertex3f(a0.x, a0.y, a0.z);

                rlTexCoord2f(u1, 0.84f); rlVertex3f(p1.x, p1.y, p1.z);
                rlTexCoord2f(u1, 0.04f); rlVertex3f(a1.x, a1.y, a1.z);
                rlTexCoord2f(u0, 0.04f); rlVertex3f(a0.x, a0.y, a0.z);

                rlTexCoord2f(u0, 0.84f); rlVertex3f(p0.x, p0.y, p0.z);
                rlTexCoord2f(u0, 0.04f); rlVertex3f(b0.x, b0.y, b0.z);
                rlTexCoord2f(u1, 0.84f); rlVertex3f(p1.x, p1.y, p1.z);

                rlTexCoord2f(u1, 0.84f); rlVertex3f(p1.x, p1.y, p1.z);
                rlTexCoord2f(u0, 0.04f); rlVertex3f(b0.x, b0.y, b0.z);
                rlTexCoord2f(u1, 0.04f); rlVertex3f(b1.x, b1.y, b1.z);
            }
        }

        rlEnd();
        VFXSlash_EndPass(&scope);
    }
}

static void VFXSlash_DrawWeaponRibbon(const VC_SlashInst *inst, Camera3D cam, bool refractionOnly)
{
    (void)cam;
    if (inst->weaponCount < 2) return;
    const VFX_SlashConfig *cfg = &inst->cfg;
    const int n = inst->weaponCount;
    const int sub = 4;
    const int total = (n - 1) * sub + 1;
    static Vector3 sTip[VC_SLASH_WEAPON_PTS * 4 + 2];
    static Vector3 sBase[VC_SLASH_WEAPON_PTS * 4 + 2];
    static float   sU[VC_SLASH_WEAPON_PTS * 4 + 2];
    static float   sAlpha[VC_SLASH_WEAPON_PTS * 4 + 2];

    float maxAge = (cfg->duration > 0.05f) ? cfg->duration : 0.28f;
    int out = 0;
    for (int i = 0; i < n - 1; i++) {
        int i0 = (i > 0) ? (i - 1) : 0;
        int i1 = i;
        int i2 = i + 1;
        int i3 = (i + 2 < n) ? (i + 2) : (n - 1);
        int steps = (i == n - 2) ? (sub + 1) : sub;
        for (int k = 0; k < steps; k++) {
            float t = (float)k / (float)sub;
            sBase[out]  = CatmullRom_Centripetal(inst->weaponPts[i0].base, inst->weaponPts[i1].base,
                                                 inst->weaponPts[i2].base, inst->weaponPts[i3].base, t);
            sTip[out]   = CatmullRom_Centripetal(inst->weaponPts[i0].tip, inst->weaponPts[i1].tip,
                                                 inst->weaponPts[i2].tip, inst->weaponPts[i3].tip, t);
            float age   = inst->weaponPts[i1].age + (inst->weaponPts[i2].age - inst->weaponPts[i1].age) * t;
            sU[out]     = 1.0f - (float)out / (float)(total - 1);
            sAlpha[out] = Clamp(1.0f - age / maxAge, 0.0f, 1.0f);
            out++;
        }
    }
    if (out < 2) return;

    Texture2D tex = VFXSlash_GetTexture(cfg->texId);
    int pStart = refractionOnly ? 2 : 0;
    int pEnd   = refractionOnly ? 3 : 2;
    for (int pass = pStart; pass < pEnd; pass++) {
        VFXRenderScope scope;
        if (!VFXSlash_BeginPass(pass, cfg, 0.35f, tex, &scope)) continue;

        rlBegin(RL_TRIANGLES);
        rlNormal3f(0.0f, 1.0f, 0.0f);
        for (int i = 0; i < out - 1; i++) {
            unsigned char a0 = (unsigned char)(sAlpha[i] * 255.0f);
            unsigned char a1 = (unsigned char)(sAlpha[i + 1] * 255.0f);
            rlColor4ub(255, 255, 255, a0);
            rlTexCoord2f(sU[i], 0.0f);     rlVertex3f(sBase[i].x,     sBase[i].y,     sBase[i].z);
            rlColor4ub(255, 255, 255, a1);
            rlTexCoord2f(sU[i + 1], 0.0f); rlVertex3f(sBase[i + 1].x, sBase[i + 1].y, sBase[i + 1].z);
            rlColor4ub(255, 255, 255, a0);
            rlTexCoord2f(sU[i], 1.0f);     rlVertex3f(sTip[i].x,      sTip[i].y,      sTip[i].z);

            rlColor4ub(255, 255, 255, a1);
            rlTexCoord2f(sU[i + 1], 0.0f); rlVertex3f(sBase[i + 1].x, sBase[i + 1].y, sBase[i + 1].z);
            rlTexCoord2f(sU[i + 1], 1.0f); rlVertex3f(sTip[i + 1].x,  sTip[i + 1].y,  sTip[i + 1].z);
            rlColor4ub(255, 255, 255, a0);
            rlTexCoord2f(sU[i], 1.0f);     rlVertex3f(sTip[i].x,      sTip[i].y,      sTip[i].z);
        }
        rlEnd();
        VFXSlash_EndPass(&scope);
    }
}

void VFX_Slash_DrawImmediate(const VFX_SlashConfig *cfg, float t01, Camera3D cam)
{
    (void)cam;
    if (!cfg || t01 <= 0.0f || t01 >= 1.0f) return;
    Vector3 d = (Vector3LengthSqr(cfg->dir) > 1e-5f) ? Vector3Normalize(cfg->dir) : (Vector3){ 0.0f, 0.0f, 1.0f };
    Vector3 n = VFXSlash_ResolvePlaneNormal(d, cfg->planeNormal, cfg->tiltDeg);
    float sgn = (cfg->arcDeg < 0.0f) ? -1.0f : 1.0f;
    float mag = Clamp(fabsf(cfg->arcDeg), 35.0f, 355.0f);
    VFXSlash_DrawCuppedGrid(cfg, cfg->origin, d, n, sgn * mag * DEG2RAD,
                            cfg->radius * cfg->scale, cfg->width * cfg->scale, t01, false);
}

void VFX_Slash_DrawThrustImmediate(const VFX_SlashConfig *cfg, float t01, Camera3D cam)
{
    if (!cfg || t01 <= 0.0f || t01 >= 1.0f) return;
    VC_SlashInst tmp = { 0 };
    tmp.active   = true;
    tmp.cfg      = *cfg;
    tmp.cfg.shape = VFX_SLASH_SHAPE_THRUST;
    if (tmp.cfg.duration <= 0.05f) tmp.cfg.duration = 0.35f;
    tmp.elapsed  = t01 * tmp.cfg.duration;
    tmp.dir      = (Vector3LengthSqr(cfg->dir) > 1e-5f) ? Vector3Normalize(cfg->dir) : (Vector3){ 1.0f, 0.0f, 0.0f };
    VFXSlash_DrawThrust(&tmp, cam, false);
}

bool VFX_Slash_DrawRibbonImmediate(const VFX_SlashConfig *cfg,
                                   const Vector3 *bases, const Vector3 *tips,
                                   const float *uCoords, const float *alphas,
                                   int sectionCount)
{
    if (!cfg || !bases || !tips || !uCoords || !alphas || sectionCount < 2) return false;
    VFXSlash_EnsureShader();
    if (s_slashShader.id == 0 || s_slashShader.locs == NULL) return false;

    VFX_SlashConfig ribbonCfg = *cfg;
    ribbonCfg.shape = VFX_SLASH_SHAPE_WEAPON_RIBBON;
    Texture2D tex = VFXSlash_GetTexture(ribbonCfg.texId);

    bool drew = false;
    for (int pass = 0; pass < 2; pass++) {
        VFXRenderScope scope;
        if (!VFXSlash_BeginPass(pass, &ribbonCfg, 0.35f, tex, &scope)) continue;
        drew = true;

        rlBegin(RL_TRIANGLES);
        rlNormal3f(0.0f, 1.0f, 0.0f);
        for (int i = 0; i < sectionCount - 1; i++) {
            unsigned char a0 = (unsigned char)Clamp(alphas[i] * 255.0f, 0.0f, 255.0f);
            unsigned char a1 = (unsigned char)Clamp(alphas[i + 1] * 255.0f, 0.0f, 255.0f);
            if (a0 == 0 && a1 == 0) continue;

            rlColor4ub(255, 255, 255, a0);
            rlTexCoord2f(uCoords[i], 0.0f);     rlVertex3f(bases[i].x,     bases[i].y,     bases[i].z);
            rlColor4ub(255, 255, 255, a1);
            rlTexCoord2f(uCoords[i + 1], 0.0f); rlVertex3f(bases[i + 1].x, bases[i + 1].y, bases[i + 1].z);
            rlColor4ub(255, 255, 255, a0);
            rlTexCoord2f(uCoords[i], 1.0f);     rlVertex3f(tips[i].x,      tips[i].y,      tips[i].z);

            rlColor4ub(255, 255, 255, a1);
            rlTexCoord2f(uCoords[i + 1], 0.0f); rlVertex3f(bases[i + 1].x, bases[i + 1].y, bases[i + 1].z);
            rlTexCoord2f(uCoords[i + 1], 1.0f); rlVertex3f(tips[i + 1].x,  tips[i + 1].y,  tips[i + 1].z);
            rlColor4ub(255, 255, 255, a0);
            rlTexCoord2f(uCoords[i], 1.0f);     rlVertex3f(tips[i].x,      tips[i].y,      tips[i].z);
        }
        rlEnd();
        VFXSlash_EndPass(&scope);
    }
    return drew;
}

static void VC_Slash_DrawPass(Camera3D cam, bool refractionOnly)
{
    for (int i = 0; i < VC_SLASH_MAX; i++) {
        const VC_SlashInst *inst = &s_vfxSlashes[i];
        if (!inst->active || inst->delay > 0.0f) continue;
        if (refractionOnly && inst->cfg.distortion <= 0.01f) continue;
        float t01 = Clamp(inst->elapsed / inst->cfg.duration, 0.0f, 1.0f);

        switch (inst->cfg.shape) {
            case VFX_SLASH_SHAPE_ARC:
            case VFX_SLASH_SHAPE_CROSS:
            case VFX_SLASH_SHAPE_WHIRLWIND:
                VFXSlash_DrawCuppedGrid(&inst->cfg, inst->cfg.origin, inst->dir, inst->planeNormal,
                                        inst->arcRad, inst->cfg.radius * inst->cfg.scale,
                                        inst->cfg.width * inst->cfg.scale, t01, refractionOnly);
                break;

            case VFX_SLASH_SHAPE_CRESCENT_WAVE: {
                Vector3 advOrigin = Vector3Add(inst->cfg.origin, Vector3Scale(inst->dir, inst->dist));
                float gY = VFX_GroundHeightFromMap(advOrigin.x, advOrigin.z, NULL);
                if (fabsf(inst->dir.y) > 0.05f) {
                    if (advOrigin.y < gY + 0.30f) advOrigin.y = gY + 0.30f;
                } else {
                    advOrigin.y = gY + 0.95f;
                }
                VFXSlash_DrawCuppedGrid(&inst->cfg, advOrigin, inst->dir, inst->planeNormal,
                                        inst->arcRad, inst->cfg.radius * 0.88f * inst->cfg.scale,
                                        inst->cfg.width * inst->cfg.scale, t01, refractionOnly);
                break;
            }

            case VFX_SLASH_SHAPE_SEVER_LINE:
                VFXSlash_DrawSeverLine(inst, cam, refractionOnly);
                break;

            case VFX_SLASH_SHAPE_THRUST:
                VFXSlash_DrawThrust(inst, cam, refractionOnly);
                break;

            case VFX_SLASH_SHAPE_WEAPON_RIBBON:
                VFXSlash_DrawWeaponRibbon(inst, cam, refractionOnly);
                break;
        }
    }
}

static void VC_Slash_Draw3D(Camera3D cam)
{
    VC_Slash_DrawPass(cam, false);
}

static void VC_Slash_DrawRefraction(Camera3D cam)
{
    VC_Slash_DrawPass(cam, true);
}

#endif // VC_SLASH_INL
