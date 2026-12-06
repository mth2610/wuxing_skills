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
    "TAIJI FLASH"
};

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
        .intensity = 1.0f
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
    return n;
}

void VFX_ComposeOpticalFlareEx(Vector3 pos, const VFX_OpticalFlareConfig *cfgIn, Camera3D camera)
{
    VFX_OpticalFlareConfig cfg = cfgIn ? *cfgIn : VFX_OpticalFlare_DefaultConfig();
    if (cfg.intensity <= 0.001f) return;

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
