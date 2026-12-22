// ── vc_optical_flare.inl ─────────────────────────────────────────────────────
//
// VFX 1: Cinema-Grade Optical Lens Flare & Anamorphic Cine Streak.
// Multi-layered optical composition:
//   1. Blinding incandescent diamond core with soft spherical corona.
//   2. 8 razor-sharp diffraction blades + 8 micro-diffraction tertiary rays.
//   3. Secondary breathing starburst for organic optical scintillations.
//   4. Dual-layer horizontal anamorphic streak (electric cyan halo + needle core).
// The extracted pack has no separate aperture ring: its legacy-named "ring"
// file is the anamorphic streak used by layer 4.
// ─────────────────────────────────────────────────────────────────────────────

#include "raylib.h"
#include "rlgl.h"
#include "raymath.h"
#include "core/vfx_light.h"
#include "core/time_fx.h"
#include "core/vfx_surface_registry.h"
#include <math.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

static Texture2D s_optStreakTex = {0};
static Texture2D s_optStarburstTex = {0};

static Texture2D OptFlare_GetStreakTexture(void)
{
    if (s_optStreakTex.id == 0)
    {
        const VFX_SurfaceProfile *profile =
            VFX_SurfaceRegistry_Get(VFX_SURFACE_LENS_FLARE_STREAK_NIAGARA);
        if (profile != NULL && profile->body.id != 0)
        {
            s_optStreakTex = profile->body;
            return s_optStreakTex;
        }

        // Asset-free fallback for stripped/minimal builds.
        const int W = 512;
        const int H = 128;
        Image img = GenImageColor(W, H, BLANK);
        for (int y = 0; y < H; y++)
        {
            float v = (float)y / (float)(H - 1);
            float dy = fabsf(v - 0.5f) * 2.0f; // 0 at center line, 1 at top/bottom

            // Ultra-sharp needle core + mid glow + wide soft atmospheric wing
            float vCore = expf(-(dy * dy) * 450.0f) * 1.0f;
            float vMid  = expf(-(dy * dy) * 55.0f) * 0.45f;
            float vHalo = expf(-(dy * dy) * 10.0f) * 0.15f;
            float vFalloff = vCore + vMid + vHalo;

            for (int x = 0; x < W; x++)
            {
                float u = (float)x / (float)(W - 1);
                float dx = fabsf(u - 0.5f) * 2.0f; // 0 at center, 1 at ends

                // Smooth cinematic horizontal wing taper
                float hTaper = powf(fmaxf(0.0f, 1.0f - dx), 1.75f);
                float alpha = vFalloff * hTaper;
                if (alpha < 0.001f) continue;

                // Subtle chromatic tint: hot core is pure white, horizontal wings shift to soft electric cyan
                float cyanShift = dx * 0.45f;
                unsigned char rCol = (unsigned char)(Clamp((1.0f - cyanShift * 0.65f) * 255.0f, 0.0f, 255.0f));
                unsigned char gCol = (unsigned char)(Clamp((1.0f - cyanShift * 0.20f) * 255.0f, 0.0f, 255.0f));
                unsigned char bCol = 255;
                unsigned char aCol = (unsigned char)(Clamp(alpha, 0.0f, 1.0f) * 255.0f);

                ImageDrawPixel(&img, x, y, (Color){ rCol, gCol, bCol, aCol });
            }
        }
        s_optStreakTex = LoadTextureFromImage(img);
        UnloadImage(img);
        SetTextureFilter(s_optStreakTex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_optStreakTex, TEXTURE_WRAP_CLAMP);
    }
    return s_optStreakTex;
}

static Texture2D OptFlare_GetStarburstTexture(void)
{
    if (s_optStarburstTex.id == 0)
    {
        const VFX_SurfaceProfile *profile =
            VFX_SurfaceRegistry_Get(VFX_SURFACE_LENS_FLARE_STAR_NIAGARA);
        if (profile != NULL && profile->body.id != 0)
        {
            s_optStarburstTex = profile->body;
            return s_optStarburstTex;
        }

        // Asset-free fallback for stripped/minimal builds.
        const int S = 256;
        Image img = GenImageColor(S, S, BLANK);
        for (int y = 0; y < S; y++)
        {
            for (int x = 0; x < S; x++)
            {
                float u = ((float)x + 0.5f) / (float)S * 2.0f - 1.0f;
                float v = ((float)y + 0.5f) / (float)S * 2.0f - 1.0f;
                float r2 = u * u + v * v;
                if (r2 >= 1.0f) continue;
                float r = sqrtf(r2);
                float angle = atan2f(v, u);

                // 4 Razor-sharp cardinal diffraction spikes (horizontal & vertical)
                float c4 = fabsf(cosf(2.0f * angle));
                float spikeCardinal = powf(c4, 72.0f) * expf(-r * 2.2f);

                // 4 Diagonal secondary spikes (45 deg)
                float s4 = fabsf(sinf(2.0f * angle));
                float spikeDiagonal = powf(s4, 60.0f) * expf(-r * 3.4f) * 0.68f;

                // 8 Micro-diffraction tertiary shimmer rays
                float c8 = fabsf(cosf(4.0f * angle));
                float microRays = powf(c8, 45.0f) * expf(-r * 4.8f) * 0.32f;

                // Pinpoint central hot core + soft spherical iris corona
                float core = expf(-r2 * 180.0f) * 2.2f;
                float corona = expf(-r2 * 14.0f) * 0.42f;

                float envelope = 1.0f - r * r;
                float alpha = (core + corona + spikeCardinal + spikeDiagonal + microRays) * envelope;
                if (alpha < 0.001f) continue;

                // Chromatic rim: core white, outer edges soft azure
                float tint = r * 0.35f;
                unsigned char rCol = (unsigned char)(Clamp((1.0f - tint * 0.7f) * 255.0f, 0.0f, 255.0f));
                unsigned char gCol = (unsigned char)(Clamp((1.0f - tint * 0.25f) * 255.0f, 0.0f, 255.0f));
                unsigned char bCol = 255;
                unsigned char aCol = (unsigned char)(Clamp(alpha, 0.0f, 1.0f) * 255.0f);

                ImageDrawPixel(&img, x, y, (Color){ rCol, gCol, bCol, aCol });
            }
        }
        s_optStarburstTex = LoadTextureFromImage(img);
        UnloadImage(img);
        SetTextureFilter(s_optStarburstTex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_optStarburstTex, TEXTURE_WRAP_CLAMP);
    }
    return s_optStarburstTex;
}

void VFX_DrawOpticalStarburstStreak(Vector3 pos, Color coreCol, Color streakCol,
                                    float starRadius, float streakLength,
                                    float streakThickness, float intensity, Camera3D camera)
{
    if (intensity <= 0.001f) return;

    Vector3 camFwd = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    Vector3 camRight = Vector3Normalize(Vector3CrossProduct(camFwd, camera.up));
    Vector3 camUp = Vector3CrossProduct(camRight, camFwd);

    rlDrawRenderBatchActive();
    BeginBlendMode(BLEND_ADDITIVE);
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    rlDisableDepthTest();

    float time = TimeFX_Elapsed();

    // 2. Multi-Ray Razor Diffraction Starburst Billboard (Primary + Secondary breathing shimmer)
    if (starRadius > 0.001f)
    {
        Texture2D starTex = OptFlare_GetStarburstTexture();
        float curStarRadius = starRadius * (0.92f + 0.08f * sinf(time * 14.0f));
        Vector3 r = Vector3Scale(camRight, curStarRadius);
        Vector3 u = Vector3Scale(camUp, curStarRadius);

        Color sCol = ColorAlpha(coreCol, Clamp(intensity * 0.98f, 0.0f, 1.0f));

        // Primary starburst
        rlSetTexture(starTex.id);
        rlBegin(RL_QUADS);
        rlColor4ub(sCol.r, sCol.g, sCol.b, sCol.a);
        rlTexCoord2f(0.0f, 0.0f); rlVertex3f(pos.x - r.x - u.x, pos.y - r.y - u.y, pos.z - r.z - u.z);
        rlTexCoord2f(1.0f, 0.0f); rlVertex3f(pos.x + r.x - u.x, pos.y + r.y - u.y, pos.z + r.z - u.z);
        rlTexCoord2f(1.0f, 1.0f); rlVertex3f(pos.x + r.x + u.x, pos.y + r.y + u.y, pos.z + r.z + u.z);
        rlTexCoord2f(0.0f, 1.0f); rlVertex3f(pos.x - r.x + u.x, pos.y - r.y + u.y, pos.z - r.z + u.z);
        rlEnd();

        // Secondary counter-shimmer starburst offset by 22.5 degrees
        float rotAngle = 0.392699f; // 22.5 deg
        float cosA = cosf(rotAngle);
        float sinA = sinf(rotAngle);
        Vector3 rRot = Vector3Add(Vector3Scale(r, cosA * 0.72f), Vector3Scale(u, -sinA * 0.72f));
        Vector3 uRot = Vector3Add(Vector3Scale(r, sinA * 0.72f), Vector3Scale(u, cosA * 0.72f));
        Color sCol2 = ColorAlpha(streakCol, Clamp(intensity * 0.55f * (0.85f + 0.15f * cosf(time * 18.0f)), 0.0f, 1.0f));

        rlBegin(RL_QUADS);
        rlColor4ub(sCol2.r, sCol2.g, sCol2.b, sCol2.a);
        rlTexCoord2f(0.0f, 0.0f); rlVertex3f(pos.x - rRot.x - uRot.x, pos.y - rRot.y - uRot.y, pos.z - rRot.z - uRot.z);
        rlTexCoord2f(1.0f, 0.0f); rlVertex3f(pos.x + rRot.x - uRot.x, pos.y + rRot.y - uRot.y, pos.z + rRot.z - uRot.z);
        rlTexCoord2f(1.0f, 1.0f); rlVertex3f(pos.x + rRot.x + uRot.x, pos.y + rRot.y + uRot.y, pos.z + rRot.z + uRot.z);
        rlTexCoord2f(0.0f, 1.0f); rlVertex3f(pos.x - rRot.x + uRot.x, pos.y - rRot.y + uRot.y, pos.z - rRot.z + uRot.z);
        rlEnd();

        rlSetTexture(0);
    }

    // 3. Horizontal Anamorphic Cine Streak (Double-layer: broad electric cyan aura + needle white core)
    if (streakLength > 0.001f && streakThickness > 0.001f)
    {
        Texture2D streakTex = OptFlare_GetStreakTexture();
        Vector3 rH = Vector3Scale(camRight, streakLength * 0.5f);
        Vector3 uH = Vector3Scale(camUp, streakThickness * 0.5f);

        // Outer cyan bloom streak
        Color streakTint = ColorAlpha(streakCol, Clamp(intensity * 0.90f, 0.0f, 1.0f));
        rlSetTexture(streakTex.id);
        rlBegin(RL_QUADS);
        rlColor4ub(streakTint.r, streakTint.g, streakTint.b, streakTint.a);
        rlTexCoord2f(0.0f, 0.0f); rlVertex3f(pos.x - rH.x - uH.x, pos.y - rH.y - uH.y, pos.z - rH.z - uH.z);
        rlTexCoord2f(1.0f, 0.0f); rlVertex3f(pos.x + rH.x - uH.x, pos.y + rH.y - uH.y, pos.z + rH.z - uH.z);
        rlTexCoord2f(1.0f, 1.0f); rlVertex3f(pos.x + rH.x + uH.x, pos.y + rH.y + uH.y, pos.z + rH.z + uH.z);
        rlTexCoord2f(0.0f, 1.0f); rlVertex3f(pos.x - rH.x + uH.x, pos.y - rH.y + uH.y, pos.z - rH.z + uH.z);
        rlEnd();

        // Inner ultra-hot white needle core (half thickness, longer wings)
        Vector3 rHCore = Vector3Scale(camRight, streakLength * 0.65f);
        Vector3 uHCore = Vector3Scale(camUp, streakThickness * 0.28f);
        Color coreTint = ColorAlpha(coreCol, Clamp(intensity * 0.98f, 0.0f, 1.0f));

        rlBegin(RL_QUADS);
        rlColor4ub(coreTint.r, coreTint.g, coreTint.b, coreTint.a);
        rlTexCoord2f(0.0f, 0.0f); rlVertex3f(pos.x - rHCore.x - uHCore.x, pos.y - rHCore.y - uHCore.y, pos.z - rHCore.z - uHCore.z);
        rlTexCoord2f(1.0f, 0.0f); rlVertex3f(pos.x + rHCore.x - uHCore.x, pos.y + rHCore.y - uHCore.y, pos.z + rHCore.z - uHCore.z);
        rlTexCoord2f(1.0f, 1.0f); rlVertex3f(pos.x + rHCore.x + uHCore.x, pos.y + rHCore.y + uHCore.y, pos.z + rHCore.z + uHCore.z);
        rlTexCoord2f(0.0f, 1.0f); rlVertex3f(pos.x - rHCore.x + uHCore.x, pos.y - rHCore.y + uHCore.y, pos.z - rHCore.z + uHCore.z);
        rlEnd();

        rlSetTexture(0);
    }

    rlDrawRenderBatchActive();
    rlEnableDepthTest();
    rlEnableDepthMask();
    rlDrawRenderBatchActive();
    EndBlendMode();

    VFXLight_Spawn(pos, coreCol, 3.2f * intensity, 0.04f, VFX_PRIORITY_HIGH_ULTIMATE);
}

void VFX_ComposeOpticalFlare(Vector3 pos, float starRadius, float streakLength, float intensity, Camera3D camera)
{
    Color coreCol = (Color){ 255, 255, 255, 255 };
    Color streakCol = (Color){ 215, 240, 255, 255 };
    VFX_DrawOpticalStarburstStreak(pos, coreCol, streakCol, starRadius, streakLength, 0.042f, intensity, camera);
}

static Shader s_optCoreShader     = {0};
static int    s_optCoreBodyLoc    = -1;
static int    s_optCoreGlowLoc    = -1;
static int    s_optCoreIntLoc     = -1;
static int    s_optCoreTimeLoc    = -1;
static int    s_optCorePassLoc    = -1;
static int    s_optCoreProgLoc    = -1;
static int    s_optCoreModeLoc    = -1;
static bool   s_optCoreShaderInit = false;

static VFX_OpticalFlareConfig s_liveOpticalFlareCfg;
static bool s_liveOpticalFlareInit = false;

static const char *const k_optFlareVariantNames[VFX_OPTICAL_FLARE_VARIANT_COUNT] = {
    "CINE STREAK",
    "IMPACT CORE",
    "TAIJI FLASH",
    "FLASH ORIGINAL",
    "FLASH CLASH",
    "FLASH HEAVY"
};

// ── WebGL2 FlashFX (Primary VFX 07) static baked instance pools ──────────────
typedef struct {
    unsigned char kind;
    float angle, L, W;
    float r, g, b, p;
    float delay, attack, half;
    float spin, offset, bend, shape;
} OptFlashItem;

#define OPT_FLASH_MAX_ITEMS 256
#define OPT_FLASH_POOL_MAX  8

static OptFlashItem s_optFlashItems[3][OPT_FLASH_MAX_ITEMS];
static int          s_optFlashCounts[3] = {0};
static bool         s_optFlashBaked = false;
static Shader       s_optFlashShader = {0};
static int          s_optFlashKindLoc = -1;
static int          s_optFlashBloomLoc = -1;
static bool         s_optFlashShaderInit = false;

typedef struct {
    bool active;
    Vector3 pos;
    VFX_OpticalFlareConfig cfg;
    float elapsed, duration;
} OptFlashSlot;

static OptFlashSlot s_optFlashPool[OPT_FLASH_POOL_MAX];

static float OptFlash_Rand(unsigned int *state)
{
    *state = (*state) * 1664525u + 1013904223u;
    return (float)(*state) * (1.0f / 4294967296.0f);
}

static float OptFlash_Jitter(unsigned int *state)
{
    return OptFlash_Rand(state) * 2.0f - 1.0f;
}

static void OptFlash_Add(int idx, int kind, float angle, float L, float W,
                         const float rgb[3], float p, float delay, float attack,
                         float half, float spin, float offset, float bend, float shape)
{
    if (s_optFlashCounts[idx] >= OPT_FLASH_MAX_ITEMS) return;
    s_optFlashItems[idx][s_optFlashCounts[idx]++] = (OptFlashItem){
        (unsigned char)kind, angle, L, W, rgb[0], rgb[1], rgb[2], p,
        delay, attack, half, spin, offset, bend, shape
    };
}

static void OptFlash_Pair(int idx, float angle, float L, float W, const float rgb[3],
                          float p, float delay, float attack, float half, float spin)
{
    OptFlash_Add(idx, 2, angle, L, W, rgb, p, delay, attack, half, spin, 0.0f, 0.0f, 0.0f);
    OptFlash_Add(idx, 2, angle + PI, L, W, rgb, p, delay, attack, half, spin, 0.0f, 0.0f, 0.0f);
}

static float OptFlash_Duration(int id)
{
    return id == 0 ? 0.678f : (id == 1 ? 0.285f : 0.376f);
}

static void OptFlash_Bake(void)
{
    if (s_optFlashBaked) return;
    s_optFlashBaked = true;

    const float pale[3]   = {0.82f, 1.03f, 1.28f};
    const float blue[3]   = {0.026f, 0.31f, 1.34f};
    const float cyan[3]   = {0.12f, 0.86f, 1.28f};
    const float violet[3] = {0.362f, 0.072f, 1.12f};
    const float fire[3]   = {1.54f, 0.159f, 0.009f};
    const float sun[3]    = {1.36f, 0.52f, 0.048f};
    const float cream[3]  = {1.21f, 1.0f, 0.54f};
    const float red[3]    = {1.29f, 0.031f, 0.011f};

    // Preset 0: Nguyên bản (dual crossed optical flare)
    {
        const float c0[3] = {0.91f, 1.0f, 0.97f};
        const float c1[3] = {1.95f, 0.72f, 0.133f};
        OptFlash_Add(0, 0,  0.55f, 3.48f, 1.28f, c0, 5.0f,  0.0f,   0.021f, 9.3f, 0, 0, 0, 0);
        OptFlash_Add(0, 0, -0.59f, 4.15f, 0.0f,  c1, 2.46f, 0.022f, 0.026f, 5.3f, 0, 0, 0, 0);
    }

    // Preset 1: Giao kiếm (blade clash cross)
    {
        unsigned int rng = 956128u + 2u * 1781u;
        OptFlash_Add(1, 1, 0, 5.9f,  3.2f,   blue, 0.18f, 0,      0.014f, 0.063f, 0, 0, 0, 0);
        OptFlash_Add(1, 1, 0, 2.4f,  1.37f,  cyan, 0.68f, 0,      0.010f, 0.038f, 0, 0, 0, 0);
        OptFlash_Add(1, 1, 0, 1.03f, 0.94f,  pale, 4.50f, 0,      0.009f, 0.027f, 0, 0, 0, 0);
        OptFlash_Add(1, 1, 0, 7.9f,  0.53f,  blue, 0.72f, 0.003f, 0.016f, 0.050f, 0, 0, 0, 0);
        OptFlash_Add(1, 1, 0, 7.46f, 0.068f, cyan, 0.77f, 0.002f, 0.013f, 0.061f, 0, 0, 0, 0);
        OptFlash_Pair(1,  0.0f,   7.14f, 0.067f, pale, 3.60f, 0.002f, 0.015f, 0.057f,  0.0f);
        OptFlash_Pair(1,  0.011f, 6.15f, 0.042f, blue, 1.55f, 0.004f, 0.031f, 0.043f,  0.0f);
        OptFlash_Pair(1, -0.016f, 4.18f, 0.062f, cyan, 0.98f, 0.0f,   0.027f, 0.059f,  0.0f);
        OptFlash_Pair(1,  1.28f,  3.13f, 0.163f, cyan, 2.84f, 0.004f, 0.016f, 0.040f, -0.095f);
        OptFlash_Pair(1,  1.28f,  3.68f, 0.043f, pale, 3.13f, 0.005f, 0.017f, 0.042f, -0.095f);
        OptFlash_Pair(1, -0.74f,  2.09f, 0.073f, blue, 2.32f, 0.009f, 0.018f, 0.043f,  0.11f);
        OptFlash_Pair(1,  0.51f,  1.79f, 0.047f, cyan, 0.64f, 0.004f, 0.022f, 0.042f,  0.13f);
        const float warmAccent[3] = {1.13f, 0.31f, 0.12f};
        const float coolMid[3]    = {0.26f, 0.43f, 1.41f};
        const float coolHi[3]     = {0.46f, 0.91f, 1.20f};
        for (int sIdx = 0; sIdx < 2; ++sIdx) {
            float sign = sIdx == 0 ? -1.0f : 1.0f;
            float da = sign < 0.0f ? PI : 0.0f;
            OptFlash_Add(1, 3, da,         5.29f, 0.09f,  pale,       2.34f, 0.004f, 0.012f, 0.028f,  0.0f,   0.0f,          0.034f, 0.19f);
            OptFlash_Add(1, 3, da + 1.28f, 2.81f, 0.169f, pale,       3.32f, 0.006f, 0.018f, 0.036f, -0.095f, 0.0f,         -0.067f, 0.07f);
            OptFlash_Add(1, 1, 0,          0.72f, 0.102f, blue,       1.42f, 0.009f, 0.022f, 0.065f,  0.0f,   sign * 4.21f,  0.0f,   0.0f);
            OptFlash_Add(1, 1, 0,          0.26f, 0.062f, cyan,       1.75f, 0.011f, 0.019f, 0.064f,  0.0f,   sign * 4.55f,  0.0f,   0.0f);
            OptFlash_Add(1, 1, 0,          0.121f,0.067f, cyan,       1.92f, 0.012f, 0.019f, 0.062f,  0.0f,   sign * 4.97f,  0.0f,   0.0f);
            OptFlash_Add(1, 1, 0,          0.365f,0.119f, violet,     0.87f, 0.011f, 0.024f, 0.068f,  0.0f,   sign * 5.41f,  0.0f,   0.0f);
            OptFlash_Add(1, 1, 0,          0.085f,0.048f, warmAccent, 0.69f, 0.013f, 0.022f, 0.058f,  0.0f,   sign * 5.93f,  0.0f,   0.0f);
            OptFlash_Add(1, 1, 0,          0.085f,0.062f, blue,       1.46f, 0.017f, 0.024f, 0.054f,  0.0f,   sign * 6.32f,  0.0f,   0.0f);
            OptFlash_Add(1, 1, 1.28f,      0.35f, 0.328f, blue,       0.51f, 0.012f, 0.016f, 0.049f, -0.095f, sign * 1.55f,  0.0f,   0.0f);
            OptFlash_Add(1, 2, da + 0.971f,2.75f, 0.063f, cyan,       0.83f, 0.004f, 0.027f, 0.036f, -0.37f,  0.0f,          0.0f,   0.0f);
            OptFlash_Add(1, 2, da + 1.542f,2.04f, 0.075f, coolMid,    1.68f, 0.006f, 0.023f, 0.033f, -0.25f,  0.0f,          0.0f,   0.0f);
            OptFlash_Add(1, 2, da + 1.488f,1.97f, 0.039f, coolHi,     1.95f, 0.007f, 0.031f, 0.032f, -0.13f,  0.0f,          0.0f,   0.0f);
            OptFlash_Add(1, 1, 0,          0.30f, 0.045f, cyan,       1.24f, 0.021f, 0.036f, 0.054f,  0.0f,   sign * 3.89f,  0.0f,   0.0f);
            OptFlash_Add(1, 1, 0,          0.35f, 0.045f, violet,     0.83f, 0.009f, 0.027f, 0.038f,  0.0f,   sign * 5.03f,  0.0f,   0.0f);
            for (int j = 0; j < 14; ++j) {
                float b = OptFlash_Rand(&rng);
                float f = OptFlash_Rand(&rng);
                float ang = da + 1.26f + 0.78f * OptFlash_Jitter(&rng);
                float dly = 0.004f + 0.014f * OptFlash_Rand(&rng);
                float hlf = 0.021f + 0.029f * OptFlash_Rand(&rng);
                OptFlash_Add(1, 2, ang, 0.76f + 2.15f * b, 0.018f + 0.048f * f,
                             (j % 3) ? blue : cyan, 0.21f + 1.47f * f,
                             dly, 0.014f + 0.014f * f, hlf, -0.15f, 0.0f, 0.0f, 0.0f);
            }
        }
    }

    // Preset 2: Trọng kích (heavy blunt strike burst)
    {
        unsigned int rng = 956128u + 3u * 1781u;
        OptFlash_Add(2, 1, 0.19f, 6.23f, 4.68f, fire,  0.29f, 0,      0.019f, 0.067f, 0,  0.0f,  0, 0);
        OptFlash_Add(2, 1, 0.19f, 3.33f, 2.73f, sun,   0.82f, 0,      0.013f, 0.048f, 0,  0.0f,  0, 0);
        OptFlash_Add(2, 1, 0.19f, 1.56f, 1.23f, cream, 5.51f, 0,      0.010f, 0.038f, 0,  0.0f,  0, 0);
        OptFlash_Add(2, 1, 0.19f, 2.79f, 0.46f, sun,   1.67f, 0,      0.018f, 0.051f, 0,  0.85f, 0, 0);
        OptFlash_Add(2, 1, 0.19f, 2.42f, 1.61f, red,   0.78f, 0.018f, 0.027f, 0.063f, 0, -1.14f, 0, 0);
        static const float kCrown[13][3] = {
            {0.18f, 5.34f, 0.276f}, {0.45f, 3.10f, 0.130f}, {0.83f, 4.19f, 0.224f}, {1.43f, 2.03f, 0.130f},
            {1.98f, 3.14f, 0.082f}, {2.56f, 2.36f, 0.123f}, {2.92f, 4.39f, 0.073f}, {3.50f, 3.05f, 0.248f},
            {3.93f, 2.17f, 0.117f}, {4.40f, 2.50f, 0.102f}, {4.98f, 1.65f, 0.166f}, {5.55f, 4.41f, 0.165f},
            {5.92f, 3.10f, 0.169f}
        };
        for (int i = 0; i < 13; ++i) {
            float axis = kCrown[i][0], l = kCrown[i][1], w = kCrown[i][2];
            float v = OptFlash_Jitter(&rng) * 0.20f;
            float birth = 0.004f + OptFlash_Rand(&rng) * 0.013f;
            OptFlash_Add(2, 2, axis, l * 1.16f, w * 2.18f, fire, 1.58f, birth, 0.019f, 0.045f, v, 0, 0, 0);
            float bend = OptFlash_Jitter(&rng) * 0.41f;
            float shp = 0.23f * OptFlash_Rand(&rng);
            OptFlash_Add(2, 3, axis, l, w * 1.13f, (i % 3) ? sun : cream, 3.1f, birth, 0.025f, 0.041f, v, 0, bend, shp);
            OptFlash_Add(2, 2, axis + 0.027f, l * 1.21f, 0.052f, cream, 2.90f, birth + 0.003f, 0.026f, 0.038f, v, 0, 0, 0);
            for (int j = 0; j < 5; ++j) {
                float u = OptFlash_Rand(&rng);
                float f = OptFlash_Rand(&rng);
                float da = 0.19f * OptFlash_Jitter(&rng);
                float dly = 0.005f + 0.023f * OptFlash_Rand(&rng);
                float hlf = 0.021f + 0.034f * OptFlash_Rand(&rng);
                float sp = v + 0.19f * OptFlash_Jitter(&rng);
                float bd = 0.67f * OptFlash_Jitter(&rng);
                float sh = 0.36f * OptFlash_Rand(&rng);
                OptFlash_Add(2, (j % 3) ? 3 : 2, axis + da, l * (0.36f + 0.72f * u), 0.029f + 0.13f * f,
                             (j % 2) ? sun : fire, 0.34f + 2.56f * f, dly, 0.014f + 0.023f * f, hlf, sp, 0, bd, sh);
            }
        }
        for (int i = 0; i < 78; ++i) {
            float x = 2.0f * PI * OptFlash_Rand(&rng);
            float throwDist = 0.34f + 2.38f * OptFlash_Rand(&rng);
            float w = 0.012f + 0.035f * OptFlash_Rand(&rng);
            float l = 0.09f + 0.79f * OptFlash_Rand(&rng);
            float p = 0.34f + 1.76f * OptFlash_Rand(&rng);
            float dly = 0.012f + OptFlash_Rand(&rng) * 0.022f;
            float atk = 0.014f + 0.015f * OptFlash_Rand(&rng);
            float hlf = 0.026f + 0.025f * OptFlash_Rand(&rng);
            float bd = 0.11f * OptFlash_Jitter(&rng);
            float sh = 0.11f * OptFlash_Rand(&rng);
            OptFlash_Add(2, 4, x, l, w, (i % 3) ? sun : cream, p, dly, atk, hlf, 0, throwDist, bd, sh);
        }
        for (int i = 0; i < 66; ++i) {
            float a = OptFlash_Rand(&rng) * 2.0f * PI;
            float l = 0.89f + 2.9f * OptFlash_Rand(&rng);
            float w = 0.021f + 0.055f * OptFlash_Rand(&rng);
            float p = 0.17f + 0.97f * OptFlash_Rand(&rng);
            float dly = 0.011f * OptFlash_Rand(&rng);
            float atk = 0.012f + 0.024f * OptFlash_Rand(&rng);
            float hlf = 0.027f + 0.037f * OptFlash_Rand(&rng);
            float sp = 0.22f * OptFlash_Jitter(&rng);
            OptFlash_Add(2, 2, a, l, w, (i % 3) ? fire : sun, p, dly, atk, hlf, sp, 0, 0, 0);
        }
    }
}

static void OptFlash_EnsureShader(void)
{
    if (s_optFlashShaderInit) return;
    s_optFlashShaderInit = true;
    OptFlash_Bake();
    s_optFlashShader = ResourceManager_LoadShader("core/shaders/flash_fx.vs",
                                                  "core/shaders/flash_fx.fs");
    if (s_optFlashShader.id == 0 || s_optFlashShader.id == rlGetShaderIdDefault()) return;
    s_optFlashKindLoc  = GetShaderLocation(s_optFlashShader, "u_kind");
    s_optFlashBloomLoc = GetShaderLocation(s_optFlashShader, "u_bloomBoost");
}

static float OptFlash_Smooth(float x)
{
    x = Clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

static void OptFlash_Draw(Vector3 pos, int flashId, float age, const VFX_OpticalFlareConfig *cfg,
                          Camera3D camera)
{
    OptFlash_EnsureShader();
    if (s_optFlashShader.id == 0 || s_optFlashShader.id == rlGetShaderIdDefault()) return;
    float dur = OptFlash_Duration(flashId);
    if (!(age > 0.0f && age < dur)) return;

    float scale = fmaxf(cfg->starRadius, 0.05f) * 0.42f;
    float intensity = fmaxf(cfg->intensity, 0.0f);
    float bloom = cfg->bloomBoost > 0.0f ? cfg->bloomBoost : 1.0f;
    if (intensity <= 0.001f) return;

    // Optional element tinting when caller specifies a material other than VC_MAT_COUNT/QI/TAIJI.
    bool tintMat = ((unsigned int)cfg->material < VC_MAT_COUNT &&
                    cfg->material != VC_MAT_QI && cfg->material != VC_MAT_TAIJI &&
                    !(flashId == 1 && cfg->material == VC_MAT_ICE) &&
                    !(flashId == 2 && cfg->material == VC_MAT_FIRE));
    Vector3 tintRgb = {1.0f, 1.0f, 1.0f};
    if (tintMat) {
        Vector4 g = ColorNormalize(VFX_Material(cfg->material)->glow);
        tintRgb = (Vector3){g.x, g.y, g.z};
    }

    Vector3 camFwd = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    Vector3 camRight = Vector3Normalize(Vector3CrossProduct(camFwd, camera.up));
    Vector3 camUp = Vector3CrossProduct(camRight, camFwd);
    float dist = fmaxf(Vector3DotProduct(Vector3Subtract(pos, camera.position), camFwd), 0.1f);
    float fovyRad = Clamp(camera.fovy, 10.0f, 120.0f) * (PI / 180.0f);
    float viewH = fmaxf((float)GetRenderHeight(), 1.0f);
    float pixelWorld = (2.0f * dist * tanf(fovyRad * 0.5f)) / viewH;

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;
    if (!cfg->depthTest) rlDisableDepthTest();
    rlDisableBackfaceCulling();
    SkillManager_BeginShader(s_optFlashShader);
    if (s_optFlashBloomLoc >= 0)
        SetShaderValue(s_optFlashShader, s_optFlashBloomLoc, &bloom, SHADER_UNIFORM_FLOAT);
    rlSetTexture(0);

    int count = s_optFlashCounts[flashId];
    for (int kindPass = 0; kindPass < 5; ++kindPass) {
        bool started = false;
        for (int i = 0; i < count; ++i) {
            const OptFlashItem *it = &s_optFlashItems[flashId][i];
            if ((int)it->kind != kindPass) continue;
            float localAge = age - it->delay;
            float phi = it->angle + cfg->rollRad;
            float power = 0.0f;
            float u0 = 0.0f, u1 = 1.0f, v0 = -1.0f, v1 = 1.0f;
            float px0 = 0.0f, px1 = 0.0f, halfW = 0.0f;

            if (it->kind == 0) {
                float dt = fmaxf(0.0f, age - 0.008f);
                power = it->p * OptFlash_Smooth(localAge / it->attack) * expf(-dt * it->half);
                float r = it->L + it->W * power;
                if (power <= 0.016f) power = 0.0f;
                power *= 1.0f - OptFlash_Smooth((age - 0.61f) / 0.068f);
                if (power < 0.0007f) continue;
                u0 = -1.0f; u1 = 1.0f;
                px0 = -r * scale; px1 = r * scale; halfW = r * scale;
            } else {
                float b = (flashId == 1) ? 0.24f : 0.331f;
                float fade = 1.0f - OptFlash_Smooth((age - b) / 0.045f);
                float u = fmaxf(localAge, 0.0f);
                float atk = OptFlash_Smooth(u / it->attack);
                float trail = exp2f(-fmaxf(0.0f, u - it->attack) / it->half);
                power = it->p * atk * trail * fade;
                float travel = 1.0f - exp2f(-1.72f * u / it->attack);
                float release = 1.0f - exp2f(-fmaxf(0.0f, u - it->attack) / it->half);
                phi += it->spin * (0.42f * travel + release - 0.36f);
                float opening = 0.13f + 0.91f * travel;
                float rad = 0.41f + 0.59f * travel;
                float offset = it->offset * (0.1f + 0.90f * travel);
                if (it->kind == 1) {
                    float glow = rad * (1.0f - 0.28f * release);
                    if (flashId == 1 && fabsf(it->offset) > 3.0f) {
                        offset *= 1.0f - 0.24f * release;
                        power *= 1.0f - OptFlash_Smooth((u - 0.035f) / 0.085f);
                    }
                    if (power < 0.0007f) continue;
                    u0 = -1.0f; u1 = 1.0f;
                    px0 = (offset - it->L * glow) * scale;
                    px1 = (offset + it->L * glow) * scale;
                    halfW = it->W * glow * scale;
                } else {
                    if (power < 0.0007f) continue;
                    float len = it->L * opening * (1.0f - (it->kind == 2 ? 0.27f : 0.37f) * release) * scale;
                    float w = it->W * rad * (1.0f - 0.38f * release) * scale;
                    halfW = fmaxf(w, 1.62f * pixelWorld);
                    power *= w / halfW;
                    if (power < 0.0007f) continue;
                    u0 = 0.0f; u1 = 1.0f;
                    float startX = (it->kind == 4) ? (offset * (0.88f + 0.23f * release) * scale) : 0.0f;
                    px0 = startX;
                    px1 = startX + len;
                }
            }

            float radR = it->r * power * intensity * (tintMat ? (0.45f + 0.55f * tintRgb.x) : 1.0f);
            float radG = it->g * power * intensity * (tintMat ? (0.45f + 0.55f * tintRgb.y) : 1.0f);
            float radB = it->b * power * intensity * (tintMat ? (0.45f + 0.55f * tintRgb.z) : 1.0f);
            float peak = fmaxf(radR, fmaxf(radG, radB));
            if (peak <= 0.0002f) continue;

            if (!started) {
                if (s_optFlashKindLoc >= 0)
                    SetShaderValue(s_optFlashShader, s_optFlashKindLoc, &kindPass, SHADER_UNIFORM_INT);
                rlBegin(RL_QUADS);
                started = true;
            }

            float cs = cosf(phi), sn = sinf(phi);
            Vector3 dirX = Vector3Add(Vector3Scale(camRight, cs), Vector3Scale(camUp, sn));
            Vector3 dirY = Vector3Add(Vector3Scale(camRight, -sn), Vector3Scale(camUp, cs));
            Vector3 p00 = Vector3Add(pos, Vector3Add(Vector3Scale(dirX, px0), Vector3Scale(dirY, -halfW)));
            Vector3 p10 = Vector3Add(pos, Vector3Add(Vector3Scale(dirX, px1), Vector3Scale(dirY, -halfW)));
            Vector3 p11 = Vector3Add(pos, Vector3Add(Vector3Scale(dirX, px1), Vector3Scale(dirY,  halfW)));
            Vector3 p01 = Vector3Add(pos, Vector3Add(Vector3Scale(dirX, px0), Vector3Scale(dirY,  halfW)));

            // Encode linear RGB in vertexColor (untransformed) and exact HDR peak
            // in length(vertexNormal) (invariant under rlvk's view-matrix normal rotation).
            unsigned char cR = (unsigned char)(Clamp(radR / peak, 0.0f, 1.0f) * 255.0f + 0.5f);
            unsigned char cG = (unsigned char)(Clamp(radG / peak, 0.0f, 1.0f) * 255.0f + 0.5f);
            unsigned char cB = (unsigned char)(Clamp(radB / peak, 0.0f, 1.0f) * 255.0f + 0.5f);
            unsigned char cBend = (unsigned char)(Clamp(it->bend * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f + 0.5f);

            rlCheckRenderBatchLimit(4);
            rlColor4ub(cR, cG, cB, cBend);
            rlNormal3f(peak, 0.0f, 0.0f);
            rlTexCoord2f(u0, v0); rlVertex3f(p00.x, p00.y, p00.z);
            rlTexCoord2f(u1, v0); rlVertex3f(p10.x, p10.y, p10.z);
            rlTexCoord2f(u1, v1); rlVertex3f(p11.x, p11.y, p11.z);
            rlTexCoord2f(u0, v1); rlVertex3f(p01.x, p01.y, p01.z);
        }
        if (started) {
            rlEnd();
            rlDrawRenderBatchActive();
        }
    }
    SkillManager_EndShader();
    rlEnableBackfaceCulling();
    if (!cfg->depthTest) rlEnableDepthTest();
    VFXRender_EndDraw(&scope);
}

int VFX_OpticalFlare_Spawn(Vector3 pos, const VFX_OpticalFlareConfig *cfg, float duration)
{
    int slot = 0;
    float best = -1.0f;
    for (int i = 0; i < OPT_FLASH_POOL_MAX; ++i) {
        if (!s_optFlashPool[i].active) { slot = i; break; }
        float p = s_optFlashPool[i].duration > 0.0f ? s_optFlashPool[i].elapsed / s_optFlashPool[i].duration : 1.0f;
        if (p > best) { best = p; slot = i; }
    }
    VFX_OpticalFlareConfig c = cfg ? *cfg : VFX_OpticalFlare_DefaultConfig();
    float defDur = (c.variant >= VFX_OPTICAL_FLARE_FLASH_ORIGINAL && c.variant <= VFX_OPTICAL_FLARE_FLASH_HEAVY)
                 ? OptFlash_Duration((int)(c.variant - VFX_OPTICAL_FLARE_FLASH_ORIGINAL))
                 : 0.28f;
    s_optFlashPool[slot] = (OptFlashSlot){
        .active = true, .pos = pos, .cfg = c,
        .elapsed = 0.0f,
        .duration = (isfinite(duration) && duration > 0.0f) ? duration : defDur
    };
    return slot + 1;
}

static void VC_OpticalFlare_Update(float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    for (int i = 0; i < OPT_FLASH_POOL_MAX; ++i) {
        if (!s_optFlashPool[i].active) continue;
        s_optFlashPool[i].elapsed += dt;
        if (s_optFlashPool[i].elapsed >= s_optFlashPool[i].duration)
            s_optFlashPool[i].active = false;
    }
}

static void VC_OpticalFlare_Draw3D(Camera3D cam)
{
    for (int i = 0; i < OPT_FLASH_POOL_MAX; ++i) {
        OptFlashSlot *s = &s_optFlashPool[i];
        if (!s->active) continue;
        VFX_OpticalFlareConfig c = s->cfg;
        if (c.variant >= VFX_OPTICAL_FLARE_FLASH_ORIGINAL && c.variant <= VFX_OPTICAL_FLARE_FLASH_HEAVY) {
            float dur = OptFlash_Duration((int)(c.variant - VFX_OPTICAL_FLARE_FLASH_ORIGINAL));
            c.ageSeconds = (s->elapsed / s->duration) * dur;
        } else {
            c.intensity *= Clamp(1.0f - s->elapsed / s->duration, 0.0f, 1.0f);
        }
        VFX_ComposeOpticalFlareEx(s->pos, &c, cam);
    }
}

static void OptFlare_EnsureCoreShader(void)
{
    if (s_optCoreShaderInit) return;
    s_optCoreShaderInit = true;
    s_optCoreShader = ResourceManager_LoadShader(NULL, "core/shaders/radiant_starburst.fs");
    if (s_optCoreShader.id == 0) return;
    s_optCoreBodyLoc = GetShaderLocation(s_optCoreShader, "u_bodyColor");
    s_optCoreGlowLoc = GetShaderLocation(s_optCoreShader, "u_glowColor");
    s_optCoreIntLoc  = GetShaderLocation(s_optCoreShader, "u_intensity");
    s_optCoreTimeLoc = GetShaderLocation(s_optCoreShader, "u_starTime");
    s_optCorePassLoc = GetShaderLocation(s_optCoreShader, "u_pass");
    s_optCoreProgLoc = GetShaderLocation(s_optCoreShader, "u_progress");
    s_optCoreModeLoc = GetShaderLocation(s_optCoreShader, "u_mode");
}

const char *VFX_OpticalFlareVariant_Name(VFX_OpticalFlareVariant variant)
{
    if ((int)variant < 0 || variant >= VFX_OPTICAL_FLARE_VARIANT_COUNT)
        return k_optFlareVariantNames[0];
    return k_optFlareVariantNames[variant];
}

VFX_OpticalFlareConfig VFX_OpticalFlare_DefaultConfig(void)
{
    return (VFX_OpticalFlareConfig){
        .variant = VFX_OPTICAL_FLARE_CINE_STREAK,
        .material = VC_MAT_QI,
        .starRadius = 0.55f,
        .streakLength = 2.4f,
        .streakThickness = 0.042f,
        .intensity = 1.0f,
        .ageSeconds = -1.0f,
        .rollRad = 0.0f,
        .bloomBoost = 1.0f,
        .depthTest = false
    };
}

VFX_OpticalFlareConfig *VFX_OpticalFlare_GetLiveConfig(void)
{
    if (!s_liveOpticalFlareInit) {
        s_liveOpticalFlareCfg = VFX_OpticalFlare_DefaultConfig();
        s_liveOpticalFlareInit = true;
    }
    return &s_liveOpticalFlareCfg;
}

int VFX_OpticalFlare_GetParams(VFX_OpticalFlareConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Variant", .group = "Flare", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->variant, .minInt = 0, .maxInt = VFX_OPTICAL_FLARE_VARIANT_COUNT - 1,
            .enumNames = k_optFlareVariantNames, .enumCount = VFX_OPTICAL_FLARE_VARIANT_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Star Radius", .group = "Shape", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->starRadius, .minFloat = 0.15f, .maxFloat = 2.5f, .stepFloat = 0.05f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Streak Len", .group = "Shape", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->streakLength, .minFloat = 0.2f, .maxFloat = 5.0f, .stepFloat = 0.2f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Intensity", .group = "Optics", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->intensity, .minFloat = 0.1f, .maxFloat = 2.5f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams && cfg->variant >= VFX_OPTICAL_FLARE_FLASH_ORIGINAL) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Bloom Boost", .group = "Optics", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->bloomBoost, .minFloat = 0.2f, .maxFloat = 2.5f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams && cfg->variant >= VFX_OPTICAL_FLARE_FLASH_ORIGINAL) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Roll (rad)", .group = "Shape", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->rollRad, .minFloat = -3.14f, .maxFloat = 3.14f, .stepFloat = 0.15f
        };
    }
    if (n < maxParams && cfg->variant >= VFX_OPTICAL_FLARE_FLASH_ORIGINAL) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Depth Test", .group = "Optics", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->depthTest
        };
    }
    return n;
}

void VFX_ComposeOpticalFlareEx(Vector3 pos, const VFX_OpticalFlareConfig *cfgIn, Camera3D camera)
{
    VFX_OpticalFlareConfig cfg = cfgIn ? *cfgIn : VFX_OpticalFlare_DefaultConfig();
    if (cfg.intensity <= 0.001f) return;

    if (cfg.variant >= VFX_OPTICAL_FLARE_FLASH_ORIGINAL && cfg.variant <= VFX_OPTICAL_FLARE_FLASH_HEAVY) {
        int flashId = (int)(cfg.variant - VFX_OPTICAL_FLARE_FLASH_ORIGINAL);
        float dur = OptFlash_Duration(flashId);
        float age = cfg.ageSeconds >= 0.0f ? cfg.ageSeconds : fmodf(TimeFX_Elapsed() * 0.55f, dur + 0.25f);
        OptFlash_Draw(pos, flashId, age, &cfg, camera);
        Color lightCol = flashId == 2 ? (Color){255, 165, 65, 255}
                       : flashId == 1 ? (Color){120, 210, 255, 255}
                                      : (Color){230, 245, 255, 255};
        float peakFade = 1.0f - Clamp(age / dur, 0.0f, 1.0f);
        VFXLight_Spawn(pos, lightCol, 3.4f * cfg.intensity * peakFade, 0.04f, VFX_PRIORITY_HIGH_ULTIMATE);
        return;
    }

    if (cfg.variant == VFX_OPTICAL_FLARE_CINE_STREAK) {
        const VFX_ElementMaterial *mat = VFX_Material(cfg.material);
        Color coreCol = WHITE;
        Color streakCol = (cfg.material == VC_MAT_QI || cfg.material == VC_MAT_TAIJI)
            ? (Color){ 215, 240, 255, 255 }
            : (mat ? VC_Whiten(mat->glow, 0.55f) : (Color){ 215, 240, 255, 255 });
        VFX_DrawOpticalStarburstStreak(pos, coreCol, streakCol,
                                       cfg.starRadius, cfg.streakLength,
                                       cfg.streakThickness > 0.001f ? cfg.streakThickness : 0.042f,
                                       cfg.intensity, camera);
        return;
    }

    OptFlare_EnsureCoreShader();
    if (s_optCoreShader.id == 0) {
        VFX_ComposeOpticalFlare(pos, cfg.starRadius, cfg.streakLength, cfg.intensity, camera);
        return;
    }

    Vector3 camFwd = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    Vector3 camRight = Vector3Normalize(Vector3CrossProduct(camFwd, camera.up));
    Vector3 camUp = Vector3CrossProduct(camRight, camFwd);
    bool isTaiji = (cfg.variant == VFX_OPTICAL_FLARE_TAIJI_FLASH);
    float rad = fmaxf(cfg.starRadius * (isTaiji ? 3.80f : 1.45f), 0.25f);
    Vector3 rVec = Vector3Scale(camRight, rad);
    Vector3 uVec = Vector3Scale(camUp, rad);
    const VFX_ElementMaterial *mat = VFX_Material(cfg.material);
    Vector4 bodyCol = isTaiji
        ? ColorNormalize((Color){ 16, 18, 22, 255 })
        : (mat ? ColorNormalize(mat->body) : ColorNormalize((Color){ 32, 42, 64, 255 }));
    Vector4 glowCol = isTaiji
        ? ColorNormalize((Color){ 235, 242, 255, 255 })
        : (mat ? ColorNormalize(mat->glow) : ColorNormalize(WHITE));

    float t = TimeFX_Elapsed();
    float prog = fmodf(t, 2.0f) * 0.5f;
    int mode = isTaiji ? 2 : 1;

    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlDisableDepthTest();
    for (int pass = 0; pass < 2; ++pass) {
        VFXRenderScope scope = VFXRender_BeginDraw(
            pass == 0 ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
            pass == 0 ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED,
            false);
        BeginShaderMode(s_optCoreShader);
        if (s_optCoreBodyLoc >= 0) SetShaderValue(s_optCoreShader, s_optCoreBodyLoc, &bodyCol, SHADER_UNIFORM_VEC4);
        if (s_optCoreGlowLoc >= 0) SetShaderValue(s_optCoreShader, s_optCoreGlowLoc, &glowCol, SHADER_UNIFORM_VEC4);
        if (s_optCoreIntLoc  >= 0) SetShaderValue(s_optCoreShader, s_optCoreIntLoc,  &cfg.intensity, SHADER_UNIFORM_FLOAT);
        if (s_optCoreTimeLoc >= 0) SetShaderValue(s_optCoreShader, s_optCoreTimeLoc, &t, SHADER_UNIFORM_FLOAT);
        if (s_optCorePassLoc >= 0) SetShaderValue(s_optCoreShader, s_optCorePassLoc, &pass, SHADER_UNIFORM_INT);
        if (s_optCoreProgLoc >= 0) SetShaderValue(s_optCoreShader, s_optCoreProgLoc, &prog, SHADER_UNIFORM_FLOAT);
        if (s_optCoreModeLoc >= 0) SetShaderValue(s_optCoreShader, s_optCoreModeLoc, &mode, SHADER_UNIFORM_INT);
        rlSetTexture(0);
        rlBegin(RL_QUADS);
        rlColor4ub(255, 255, 255, 255);
        rlTexCoord2f(0.0f, 0.0f); rlVertex3f(pos.x - rVec.x - uVec.x, pos.y - rVec.y - uVec.y, pos.z - rVec.z - uVec.z);
        rlTexCoord2f(1.0f, 0.0f); rlVertex3f(pos.x + rVec.x - uVec.x, pos.y + rVec.y - uVec.y, pos.z + rVec.z - uVec.z);
        rlTexCoord2f(1.0f, 1.0f); rlVertex3f(pos.x + rVec.x + uVec.x, pos.y + rVec.y + uVec.y, pos.z + rVec.z + uVec.z);
        rlTexCoord2f(0.0f, 1.0f); rlVertex3f(pos.x - rVec.x + uVec.x, pos.y - rVec.y + uVec.y, pos.z - rVec.z + uVec.z);
        rlEnd();
        rlDrawRenderBatchActive();
        EndShaderMode();
        VFXRender_EndDraw(&scope);
    }
    rlEnableDepthTest();
    rlEnableBackfaceCulling();

    VFXLight_Spawn(pos, isTaiji ? (Color){ 235, 242, 255, 255 } : (mat ? mat->glow : WHITE),
                   2.6f * cfg.intensity, 0.04f, VFX_PRIORITY_HIGH_ULTIMATE);
}
