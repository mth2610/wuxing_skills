// ── E6.5 — VFX_ComposeSweepSlash (Thin wrapper over Unified VFX_Slash) ───────
// All slash rendering, 192x128 dual-sheet masks, and bright-background dual-pass
// shading now live in common/vc_slash.inl. This file retains the legacy immediate
// signature and Centripetal Catmull-Rom demo for backwards compatibility.

#include "core/tuning.h"

static float s_slashWidth = 1.0f;
static float s_slashTilt  = 0.45f;
static bool  s_slashInit  = false;

static void SweepSlash_InitShared(void)
{
    if (s_slashInit) return;
    Tuning_RegisterFloat("slash_width", &s_slashWidth, 1.0f);
    Tuning_RegisterFloat("slash_tilt",  &s_slashTilt,  0.45f);
    s_slashInit = true;
}

static VFX_SlashPreset SweepSlash_PresetFromMaterial(VC_MaterialId mat)
{
    switch (mat) {
        case VC_MAT_FIRE:      return VFX_SLASH_PRESET_FLAME_PLASMA;
        case VC_MAT_WATER:     return VFX_SLASH_PRESET_WATER_CAUSTICS;
        case VC_MAT_ICE:       return VFX_SLASH_PRESET_VORONOI_ICE;
        case VC_MAT_WOOD:      return VFX_SLASH_PRESET_JADE_WIND;
        case VC_MAT_EARTH:     return VFX_SLASH_PRESET_CRACKED_MAGMA;
        case VC_MAT_LIGHTNING: return VFX_SLASH_PRESET_LIGHTNING_ARCS;
        case VC_MAT_TAIJI:     return VFX_SLASH_PRESET_SUMIE_INK;
        case VC_MAT_METAL:
        default:               return VFX_SLASH_PRESET_AIR_MACH;
    }
}

void VFX_ComposeSweepSlashEx(Vector3 origin, Vector3 dir, Vector3 planeNormal,
                             VC_MaterialId mat, float length, float arcRad, float t01)
{
    SweepSlash_InitShared();
    if (length <= 0.0f) length = 1.5f;
    if (t01 <= 0.0f || t01 >= 1.0f) return;

    Vector3 d = (Vector3LengthSqr(dir) > 1e-5f) ? Vector3Normalize(dir) : (Vector3){ 0.0f, 0.0f, 1.0f };
    Vector3 n;
    if (Vector3LengthSqr(planeNormal) > 1e-5f) {
        n = Vector3Normalize(planeNormal);
    } else {
        Vector3 up   = { 0.0f, 1.0f, 0.0f };
        Vector3 side = Vector3CrossProduct(up, d);
        if (Vector3LengthSqr(side) < 1e-6f) side = (Vector3){ 1.0f, 0.0f, 0.0f };
        side = Vector3Normalize(side);
        n = Vector3Add(Vector3Scale(up, cosf(s_slashTilt)),
                       Vector3Scale(side, -sinf(s_slashTilt)));
    }

    float absArc = fabsf(arcRad);
    float arcDeg = (absArc > 6.3f) ? arcRad : (arcRad * RAD2DEG);
    if (fabsf(arcDeg) < 1.0f) arcDeg = 180.0f;

    VFX_SlashConfig cfg = VFX_Slash_DefaultConfig(SweepSlash_PresetFromMaterial(mat));
    cfg.shape       = VFX_SLASH_SHAPE_ARC;
    cfg.origin      = origin;
    cfg.dir         = d;
    cfg.planeNormal = n;
    cfg.radius      = length;
    cfg.width       = length * 0.48f * s_slashWidth;
    cfg.arcDeg      = arcDeg;
    cfg.scale       = 1.0f;
    VFX_Slash_DrawImmediate(&cfg, t01, camera);
}

// =============================================================================
// CENTRIPETAL CATMULL-ROM MARTIAL ARTS SLASH (MESSIAH ENGINE FOUNDATION)
// =============================================================================

static inline float VC_SlashEaseOut(float x)
{
    x = Clamp(x, 0.0f, 1.0f);
    return 1.0f - (1.0f - x) * (1.0f - x);
}

static Vector3 VC_EvaluateCrescentSpline(Vector3 c0, Vector3 c1, Vector3 c2, Vector3 c3, Vector3 c4, float t)
{
    t = Clamp(t, 0.0f, 1.0f);
    if (t < 0.5f) {
        return CatmullRom_Centripetal(c0, c1, c2, c3, t * 2.0f);
    } else {
        return CatmullRom_Centripetal(c1, c2, c3, c4, (t - 0.5f) * 2.0f);
    }
}

void VFX_ComposeCentripetalSlashEx(Vector3 origin, float yaw, Color coreColor, Color rimColor,
                                   float progress, float duration, Camera3D cam)
{
    if (progress < 0.0f || progress >= 1.0f || duration <= 0.001f) return;

    float slashTime = duration * 0.51f;
    float cutPhase  = Clamp(progress * duration / slashTime, 0.0f, 1.0f);
    float headT, tailT, alphaFade;

    if (cutPhase < 1.0f) {
        headT = VC_SlashEaseOut(cutPhase);
        tailT = fmaxf(0.0f, headT - 0.65f);
        alphaFade = 1.0f;
    } else {
        headT = 1.0f;
        float dissolvePhase = (progress * duration - slashTime) / (duration - slashTime);
        tailT = 0.35f + dissolvePhase * 0.65f;
        alphaFade = 1.0f - Clamp(dissolvePhase, 0.0f, 1.0f);
    }

    if (headT <= tailT || alphaFade <= 0.001f) return;

    Vector3 fwd = (Vector3){ sinf(yaw), 0.0f, cosf(yaw) };
    Vector3 rgt = (Vector3){ cosf(yaw), 0.0f, -sinf(yaw) };
    Vector3 basePos = origin;
    basePos.y += 0.95f;

    Vector3 c0 = Vector3Add(basePos, Vector3Add(Vector3Scale(rgt,  0.6f), Vector3Add(Vector3Scale(fwd, -0.4f), (Vector3){ 0.0f,  0.45f, 0.0f })));
    Vector3 c1 = Vector3Add(basePos, Vector3Add(Vector3Scale(rgt,  1.3f), Vector3Add(Vector3Scale(fwd,  0.3f), (Vector3){ 0.0f,  0.28f, 0.0f })));
    Vector3 c2 = Vector3Add(basePos, Vector3Add(Vector3Scale(rgt,  0.0f), Vector3Add(Vector3Scale(fwd,  1.7f), (Vector3){ 0.0f,  0.05f, 0.0f })));
    Vector3 c3 = Vector3Add(basePos, Vector3Add(Vector3Scale(rgt, -1.3f), Vector3Add(Vector3Scale(fwd,  0.4f), (Vector3){ 0.0f, -0.20f, 0.0f })));
    Vector3 c4 = Vector3Add(basePos, Vector3Add(Vector3Scale(rgt, -0.6f), Vector3Add(Vector3Scale(fwd, -0.3f), (Vector3){ 0.0f, -0.35f, 0.0f })));

    const int pointCount = 48;
    static RibbonPoint outerPts[48];
    static RibbonPoint innerPts[48];
    Texture2D ribbonTex = VFX_Slash_GetMask();

    for (int i = 0; i < pointCount; i++) {
        float u = (float)i / (float)(pointCount - 1);
        float t = tailT + (headT - tailT) * u;
        Vector3 pos = VC_EvaluateCrescentSpline(c0, c1, c2, c3, c4, t);

        float trailEnv = powf(sinf(u * PI), 0.75f);
        float globalArc = sinf(Clamp(t, 0.02f, 0.98f) * PI);
        float shape = trailEnv * (0.55f + 0.45f * globalArc);
        float headGlow = 0.65f + 0.35f * u;

        outerPts[i].position  = pos;
        outerPts[i].halfWidth = 0.28f * shape;
        outerPts[i].tint      = ColorAlpha(rimColor, Clamp(alphaFade * 0.90f * trailEnv * headGlow, 0.0f, 1.0f));
        outerPts[i].v         = u;

        innerPts[i].position  = pos;
        innerPts[i].halfWidth = 0.09f * shape;
        innerPts[i].tint      = VC_Premultiply(coreColor, Clamp(alphaFade * 0.98f * trailEnv * headGlow, 0.0f, 1.0f));
        innerPts[i].v         = u;
    }

    Vector3 slashPlaneNormal = Vector3Normalize((Vector3){ 0.22f, 0.95f, 0.20f });
    {
        VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        DrawRibbonStripEx(outerPts, pointCount, ribbonTex, cam, RIBBON_FIXED_NORMAL, slashPlaneNormal);
        rlDrawRenderBatchActive();
        rlEnableBackfaceCulling();
        VFXRender_EndDraw(&scope);
    }
    {
        VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_EMISSION, VFX_SURFACE_PREMULTIPLIED, false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        DrawRibbonStripEx(innerPts, pointCount, ribbonTex, cam, RIBBON_FIXED_NORMAL, slashPlaneNormal);
        rlDrawRenderBatchActive();
        rlEnableBackfaceCulling();
        VFXRender_EndDraw(&scope);
    }
}

void VFX_ComposeSweepSlash(Vector3 origin, Vector3 dir, VC_MaterialId mat,
                           float length, float arcRad, float t01)
{
    VFX_ComposeSweepSlashEx(origin, dir, (Vector3){ 0.0f, 0.0f, 0.0f }, mat, length, arcRad, t01);
}

void VFX_ComposeCentripetalSlash(Vector3 origin, float yaw, VC_MaterialId mat,
                                 float progress, float duration, Camera3D cam)
{
    const VFX_ElementMaterial *m = VFX_Material(mat);
    VFX_ComposeCentripetalSlashEx(origin, yaw, m->glow, m->body, progress, duration, cam);
}
