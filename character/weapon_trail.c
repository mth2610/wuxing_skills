#include "character/weapon_trail.h"
#include "core/vfx_render.h"
#include "core/path_spline.h"
#include "core/composition/visual_composer.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <string.h>

#define TRAIL_TEX_WIDTH    128
#define TRAIL_TEX_HEIGHT   128
#define TRAIL_SUBDIVISIONS 5 // Subdivisions per control point span for C1 spline smoothness
#define TRAIL_ENV_LUT_N    256

static Texture2D s_trailTex = {0};

// Sqrt-parameterized envelope LUTs: s = sqrt(x) makes s^1.4 and s^1.3 C1-smooth everywhere
// on [0, 1] (max error < 1.7e-5 vs powf, eliminating ~500 powf calls per draw).
static float s_lutS14[TRAIL_ENV_LUT_N + 1]; // s^1.4 = (1 - v)^0.70
static float s_lutS13[TRAIL_ENV_LUT_N + 1]; // s^1.3 = (v / 0.08)^0.65
static bool  s_envLutReady = false;

static void Trail_EnsureEnvLut(void) {
    if (s_envLutReady) return;
    const float invN = 1.0f / (float)TRAIL_ENV_LUT_N;
    for (int i = 0; i <= TRAIL_ENV_LUT_N; ++i) {
        float s = (float)i * invN;
        s_lutS14[i] = powf(s, 1.4f);
        s_lutS13[i] = powf(s, 1.3f);
    }
    s_lutS14[0] = 0.0f; s_lutS14[TRAIL_ENV_LUT_N] = 1.0f;
    s_lutS13[0] = 0.0f; s_lutS13[TRAIL_ENV_LUT_N] = 1.0f;
    s_envLutReady = true;
}

static inline float Trail_SampleLut(const float *lut, float s) {
    if (s <= 0.0f) return 0.0f;
    if (s >= 1.0f) return 1.0f;
    float f = s * (float)TRAIL_ENV_LUT_N;
    int idx = (int)f;
    if (idx >= TRAIL_ENV_LUT_N) return 1.0f;
    float frac = f - (float)idx;
    return lut[idx] + (lut[idx + 1] - lut[idx]) * frac;
}

static inline float Trail_SmoothStep(float edge0, float edge1, float x) {
    float t = (x - edge0) / (edge1 - edge0);
    t = (t < 0.0f) ? 0.0f : ((t > 1.0f) ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

// -----------------------------------------------------------------------------
// Procedural Sweep Slash Mask (Hot outer razor rim + inward smear + striations)
// Precomputes u-only terms (128 expf/powf instead of 16,384) and writes RGBA directly.
// -----------------------------------------------------------------------------
static void WeaponTrail_EnsureTexture(void) {
    if (s_trailTex.id != 0) return;

    Image img = GenImageColor(TRAIL_TEX_WIDTH, TRAIL_TEX_HEIGHT, BLANK);
    if (!img.data) return;

    float baseMask[TRAIL_TEX_WIDTH];
    float uPhase1[TRAIL_TEX_WIDTH];
    float uPhase2[TRAIL_TEX_WIDTH];
    float uPulse[TRAIL_TEX_WIDTH];

    const float invW = 1.0f / (float)TRAIL_TEX_WIDTH;
    const float invH = 1.0f / (float)TRAIL_TEX_HEIGHT;
    for (int x = 0; x < TRAIL_TEX_WIDTH; ++x) {
        float u = ((float)x + 0.5f) * invW; // Across blade (0 = TIP, 1 = BASE)
        float e = 1.0f - u;                 // Outerness (1 at tip, 0 at base)
        float d = u * (1.0f / 0.065f);
        float rim = expf(-d * d);
        float body = powf(e, 2.2f);
        float shoulder = 1.0f - Trail_SmoothStep(0.982f, 1.0f, e);
        baseMask[x] = (0.38f * body + 0.72f * rim) * shoulder;
        uPhase1[x] = u * PI * 14.0f;
        uPhase2[x] = u * PI * 28.0f;
        uPulse[x]  = u * 2.6f;
    }

    const bool directRgba8 = (img.format == PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    Color *pixels = directRgba8 ? (Color *)img.data : NULL;

    for (int y = 0; y < TRAIL_TEX_HEIGHT; ++y) {
        float v = ((float)y + 0.5f) * invH; // Along sweep (0 = head, 1 = tail)
        float v1 = v * 2.2f;
        float v2 = -v * 0.9f;
        float vp = v * PI * 4.0f;
        Color *row = directRgba8 ? (pixels + y * TRAIL_TEX_WIDTH) : NULL;

        for (int x = 0; x < TRAIL_TEX_WIDTH; ++x) {
            float lines1 = 0.76f + 0.24f * sinf(uPhase1[x] + v1);
            float lines2 = 0.86f + 0.14f * sinf(uPhase2[x] + v2);
            float pulse  = 0.82f + 0.18f * sinf(vp + uPulse[x]);
            float alpha = baseMask[x] * lines1 * lines2 * pulse;
            if (alpha < 0.0f) alpha = 0.0f;
            else if (alpha > 1.0f) alpha = 1.0f;

            Color c = { 255, 255, 255, (unsigned char)(alpha * 255.0f) };
            if (directRgba8)
                row[x] = c;
            else
                ImageDrawPixel(&img, x, y, c);
        }
    }

    s_trailTex = LoadTextureFromImage(img);
    UnloadImage(img);

    if (s_trailTex.id != 0) {
        SetTextureFilter(s_trailTex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_trailTex, TEXTURE_WRAP_CLAMP);
    }
}

// -----------------------------------------------------------------------------
// Lifecycle & Configuration
// -----------------------------------------------------------------------------
void WeaponTrail_Init(WeaponTrail *trail) {
    if (!trail) return;
    memset(trail, 0, sizeof(WeaponTrail));
    trail->minSpeed    = 1.50f; // m/s (triggers on attacks and quick turns)
    trail->maxAge      = 0.28f; // ~280ms duration for wide crescent arc coverage
    trail->glowColor   = (Color){ 160, 220, 255, 255 }; // Metal sword cyan/silver aura
    trail->coreColor   = (Color){ 255, 255, 255, 255 }; // Pure white-hot cutting core
    trail->slashPreset = VFX_SLASH_PRESET_AIR_MACH;
    trail->widthScale  = 1.0f;
    trail->glowScale   = 1.0f;
    trail->enabled     = true;
}

void WeaponTrail_Reset(WeaponTrail *trail) {
    if (!trail) return;
    trail->count   = 0;
    trail->hasPrev = false;
}

void WeaponTrail_SetColors(WeaponTrail *trail, Color glowColor, Color coreColor) {
    if (!trail) return;
    trail->glowColor = glowColor;
    trail->coreColor = coreColor;
}

void WeaponTrail_SetPreset(WeaponTrail *trail, int slashPreset) {
    if (!trail) return;
    if (slashPreset < 0 || slashPreset >= VFX_SLASH_PRESET_COUNT)
        trail->slashPreset = -1;
    else
        trail->slashPreset = slashPreset;
}

void WeaponTrail_SetWidthScale(WeaponTrail *trail, float widthScale) {
    if (!trail) return;
    trail->widthScale = (isfinite(widthScale) && widthScale > 0.1f) ? Clamp(widthScale, 0.25f, 4.0f) : 1.0f;
}

void WeaponTrail_PushSkillOverride(WeaponTrail *trail, int slashPreset,
                                   float widthScale, float glowScale, float duration) {
    if (!trail || !isfinite(duration) || duration <= 0.0f) return;
    trail->overrideActive     = true;
    trail->overridePreset     = (slashPreset >= 0 && slashPreset < VFX_SLASH_PRESET_COUNT) ? slashPreset : trail->slashPreset;
    trail->overrideWidthScale = (isfinite(widthScale) && widthScale > 0.1f) ? Clamp(widthScale, 0.25f, 4.0f) : 1.0f;
    trail->overrideGlowScale  = (isfinite(glowScale)  && glowScale  > 0.0f) ? Clamp(glowScale,  0.10f, 3.0f) : 1.0f;
    trail->overrideTimer      = duration;
}

void WeaponTrail_ClearSkillOverride(WeaponTrail *trail) {
    if (!trail) return;
    trail->overrideActive = false;
    trail->overrideTimer  = 0.0f;
}

// -----------------------------------------------------------------------------
// Sampling & Motion Tracking
// -----------------------------------------------------------------------------
static inline bool Trail_FiniteVec(Vector3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static inline int Trail_Count(const WeaponTrail *trail) {
    return trail->count < 0 ? 0 : (trail->count > WEAPON_TRAIL_MAX_POINTS ? WEAPON_TRAIL_MAX_POINTS : trail->count);
}

static void WeaponTrail_PushNode(WeaponTrail *trail, Vector3 base, Vector3 tip, float age) {
    if (!isfinite(trail->maxAge) || trail->maxAge <= 0.0f) return;
    int n = Trail_Count(trail);
    if (n == WEAPON_TRAIL_MAX_POINTS) --n;
    if (n > 0)
        memmove(trail->points + 1, trail->points, (size_t)n * sizeof(trail->points[0]));
    float t = age / trail->maxAge;
    trail->points[0] = (WeaponTrailPoint){base, tip, age, fmaxf(0.0f, 1.0f - t * t)};
    trail->count = n + 1;
}

// Newest-first ordering is public and consumed by ModularInstance_GetBladeKinematics.
// Compact in one pass (no repeated shifts when multiple points expire).
static void WeaponTrail_Age(WeaponTrail *trail, float dt) {
    if (trail->overrideActive) {
        trail->overrideTimer -= dt;
        if (!isfinite(trail->overrideTimer) || trail->overrideTimer <= 0.0f) {
            trail->overrideActive = false;
            trail->overrideTimer  = 0.0f;
        }
    }
    if (!isfinite(trail->maxAge) || trail->maxAge <= 0.0f) {
        WeaponTrail_Reset(trail);
        return;
    }
    int n = Trail_Count(trail);
    int kept = 0;
    const float invAge = 1.0f / trail->maxAge;
    for (int i = 0; i < n; ++i) {
        WeaponTrailPoint point = trail->points[i];
        point.age += dt;
        if (!isfinite(point.age) || point.age < 0.0f || point.age >= trail->maxAge ||
            !Trail_FiniteVec(point.base) || !Trail_FiniteVec(point.tip))
            continue;
        float normAge = point.age * invAge;
        point.alpha = fmaxf(0.0f, 1.0f - normAge * normAge);
        trail->points[kept++] = point;
    }
    trail->count = kept;
}

void WeaponTrail_Sample(WeaponTrail *trail, Matrix weaponWorldMat, Vector3 localBase, Vector3 localTip, float dt, bool forceEmit) {
    if (!trail || !isfinite(dt) || dt <= 0.0f) return;
    if (!trail->enabled) { WeaponTrail_Reset(trail); return; }
    WeaponTrail_Age(trail, dt);
    if (!isfinite(trail->maxAge) || trail->maxAge <= 0.0f) return;

    Vector3 worldBase = Vector3Transform(localBase, weaponWorldMat);
    Vector3 worldTip  = Vector3Transform(localTip, weaponWorldMat);
    if (!Trail_FiniteVec(worldBase) || !Trail_FiniteVec(worldTip) ||
        Vector3DistanceSqr(worldBase, worldTip) < 1e-10f) {
        WeaponTrail_Reset(trail);
        return;
    }

    Vector3 prevBase = trail->prevBase;
    Vector3 prevTip  = trail->prevTip;
    bool hadPrev = trail->hasPrev;
    // Always track last frame, even if this frame emits nothing.
    trail->prevBase = worldBase;
    trail->prevTip  = worldTip;
    trail->hasPrev  = true;

    if (!hadPrev || !Trail_FiniteVec(prevBase) || !Trail_FiniteVec(prevTip) || dt >= trail->maxAge) {
        trail->count = 0;
        return;
    }

    float distSq = fmaxf(Vector3DistanceSqr(worldTip, prevTip), Vector3DistanceSqr(worldBase, prevBase));
    if (!isfinite(distSq) || distSq > 2.2f * 2.2f) { trail->count = 0; return; }

    float minSpeed = isfinite(trail->minSpeed) ? fmaxf(0.0f, trail->minSpeed) : 1.5f;
    float threshold = minSpeed * dt;
    bool shouldEmit = forceEmit || distSq >= threshold * threshold;
    // Force emission still requires real motion, preventing degenerate quads.
    if (!shouldEmit || distSq < 1e-8f) return;

    if (trail->count > 0) {
        WeaponTrailPoint *head = &trail->points[0];
        float travel = fmaxf(Vector3DistanceSqr(worldTip, head->tip), Vector3DistanceSqr(worldBase, head->base));
        if (travel < (forceEmit ? 1e-8f : 0.020f * 0.020f)) return;
        // Never connect a newly active swing to a distant or stale ribbon.
        if (travel > 2.2f * 2.2f || (head->age > 0.10f && travel > 0.10f * 0.10f)) trail->count = 0;
    }
    if (trail->count == 0) WeaponTrail_PushNode(trail, prevBase, prevTip, dt);
    WeaponTrail_PushNode(trail, worldBase, worldTip, 0.0f);
}

void WeaponTrail_Fade(WeaponTrail *trail, float dt) {
    if (!trail || !isfinite(dt) || dt <= 0.0f) return;
    WeaponTrail_Age(trail, dt);
    trail->hasPrev = false;
}

void WeaponTrail_ReleaseResources(void) {
    if (s_trailTex.id != 0) UnloadTexture(s_trailTex);
    s_trailTex = (Texture2D){0};
}

// -----------------------------------------------------------------------------
// Shared ribbon tessellation: evaluate spline & envelope once per section,
// then reuse the same cross sections for all three artistic layers.
// -----------------------------------------------------------------------------
#define TRAIL_MAX_SECTIONS ((WEAPON_TRAIL_MAX_POINTS - 1) * TRAIL_SUBDIVISIONS + 1)

typedef struct {
    Vector3 tip, base;
    float v, alpha, bodyEnv, emissionEnv;
} TrailSection;

static inline void Trail_FillEnvelopes(TrailSection *s, float v) {
    s->v = v;
    float taper = (v < 0.08f) ? Trail_SampleLut(s_lutS13, sqrtf(fmaxf(0.0f, v * (1.0f / 0.08f)))) : 1.0f;
    float rem = 1.0f - v;
    if (rem <= 0.0f) {
        s->bodyEnv = 0.0f;
        s->emissionEnv = 0.0f;
        return;
    }
    float sr = sqrtf(rem);
    s->bodyEnv = taper * (sr * sqrtf(sr));          // Exact (1-v)^0.75 without powf
    s->emissionEnv = taper * Trail_SampleLut(s_lutS14, sr); // (1-v)^0.70 via smooth sqrt LUT
}

static inline Vector3 Trail_EvalSpan(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3,
                                     bool degenerate, float t) {
    if (degenerate) return Vector3Lerp(p1, p2, t);
    Vector3 v = CatmullRom_Centripetal(p0, p1, p2, p3, t);
    return Trail_FiniteVec(v) ? v : Vector3Lerp(p1, p2, t);
}

static int Trail_BuildSections(const WeaponTrail *trail, TrailSection *sections) {
    int count = Trail_Count(trail);
    if (count < 2) return 0;

    for (int i = 0; i < count; ++i) {
        if (!Trail_FiniteVec(trail->points[i].base) ||
            !Trail_FiniteVec(trail->points[i].tip) ||
            !isfinite(trail->points[i].alpha))
            return 0;
    }

    Trail_EnsureEnvLut();

    static const float kSubT[TRAIL_SUBDIVISIONS] = { 0.0f, 0.2f, 0.4f, 0.6f, 0.8f };
    const int spans = (count - 1) * TRAIL_SUBDIVISIONS;
    const float invSpans = 1.0f / (float)spans;

    int j = 0;
    for (int i = 0; i < count - 1; ++i) {
        const WeaponTrailPoint *p0 = &trail->points[(i > 0) ? (i - 1) : 0];
        const WeaponTrailPoint *p1 = &trail->points[i];
        const WeaponTrailPoint *p2 = &trail->points[i + 1];
        const WeaponTrailPoint *p3 = &trail->points[(i + 2 < count) ? (i + 2) : (count - 1)];

        // Prepare extrapolated control knots once per span instead of per subdivision.
        Vector3 t0 = p0->tip, t1 = p1->tip, t2 = p2->tip, t3 = p3->tip;
        bool tipDeg = (Vector3DistanceSqr(t1, t2) < 1e-12f);
        if (!tipDeg) {
            if (Vector3DistanceSqr(t0, t1) < 1e-12f)
                t0 = (Vector3){ 2.0f * t1.x - t2.x, 2.0f * t1.y - t2.y, 2.0f * t1.z - t2.z };
            if (Vector3DistanceSqr(t2, t3) < 1e-12f)
                t3 = (Vector3){ 2.0f * t2.x - t1.x, 2.0f * t2.y - t1.y, 2.0f * t2.z - t1.z };
        }

        Vector3 b0 = p0->base, b1 = p1->base, b2 = p2->base, b3 = p3->base;
        bool baseDeg = (Vector3DistanceSqr(b1, b2) < 1e-12f);
        if (!baseDeg) {
            if (Vector3DistanceSqr(b0, b1) < 1e-12f)
                b0 = (Vector3){ 2.0f * b1.x - b2.x, 2.0f * b1.y - b2.y, 2.0f * b1.z - b2.z };
            if (Vector3DistanceSqr(b2, b3) < 1e-12f)
                b3 = (Vector3){ 2.0f * b2.x - b1.x, 2.0f * b2.y - b1.y, 2.0f * b2.z - b1.z };
        }

        const float a1 = p1->alpha;
        const float aDelta = p2->alpha - a1;

        // sub == 0: exact control point p1 (no spline call required)
        {
            TrailSection *s = &sections[j];
            s->tip = t1;
            s->base = b1;
            s->alpha = Clamp(a1, 0.0f, 1.0f);
            Trail_FillEnvelopes(s, (float)j * invSpans);
            ++j;
        }

        // sub == 1..TRAIL_SUBDIVISIONS-1
        for (int sub = 1; sub < TRAIL_SUBDIVISIONS; ++sub, ++j) {
            const float t = kSubT[sub];
            TrailSection *s = &sections[j];
            s->tip = Trail_EvalSpan(t0, t1, t2, t3, tipDeg, t);
            s->base = Trail_EvalSpan(b0, b1, b2, b3, baseDeg, t);
            s->alpha = Clamp(a1 + aDelta * t, 0.0f, 1.0f);
            Trail_FillEnvelopes(s, (float)j * invSpans);
        }
    }

    // Final endpoint (j == spans, v == 1.0f)
    {
        const WeaponTrailPoint *last = &trail->points[count - 1];
        TrailSection *s = &sections[j];
        s->tip = last->tip;
        s->base = last->base;
        s->v = 1.0f;
        s->alpha = Clamp(last->alpha, 0.0f, 1.0f);
        s->bodyEnv = 0.0f;
        s->emissionEnv = 0.0f;
        ++j;
    }

    return j;
}

typedef struct {
    Vector3 tip, base;
    float v;
    Color color;
} TrailDrawSection;

static inline TrailDrawSection Trail_Layer(const TrailSection *s, Color tint, int layer) {
    TrailDrawSection r;
    r.tip = s->tip;
    r.v = s->v;
    r.color = tint;

    const float env = (layer == 0) ? s->bodyEnv : s->emissionEnv;
    const float gain = (layer == 0) ? (150.0f / 255.0f) : ((layer == 1) ? 0.38f : 0.90f);
    if (layer == 1) {
        r.tip.x += (r.tip.x - s->base.x) * 0.12f;
        r.tip.y += (r.tip.y - s->base.y) * 0.12f;
        r.tip.z += (r.tip.z - s->base.z) * 0.12f;
    }
    const float baseLerp = env * ((layer == 0) ? 0.85f : 1.0f);
    r.base.x = r.tip.x + (s->base.x - r.tip.x) * baseLerp;
    r.base.y = r.tip.y + (s->base.y - r.tip.y) * baseLerp;
    r.base.z = r.tip.z + (s->base.z - r.tip.z) * baseLerp;
    r.color.a = (unsigned char)Clamp(s->alpha * env * gain * (float)tint.a, 0.0f, 255.0f);
    return r;
}

static inline void Trail_Vertex(const TrailDrawSection *s, bool tip) {
    const Vector3 *v = tip ? &s->tip : &s->base;
    rlColor4ub(s->color.r, s->color.g, s->color.b, s->color.a);
    rlTexCoord2f(tip ? 0.0f : 1.0f, s->v);
    rlVertex3f(v->x, v->y, v->z);
}

static void Trail_DrawLayer(const TrailSection *sections, int n, Color tint, int layer) {
    if (tint.a == 0 || n < 2) return;
    TrailDrawSection a = Trail_Layer(&sections[0], tint, layer);
    for (int i = 1; i < n; ++i) {
        TrailDrawSection b = Trail_Layer(&sections[i], tint, layer);
        if (a.color.a != 0 || b.color.a != 0) {
            if (layer == 0) {
                // Keep original body-pass winding and emission double-sided geometry.
                Trail_Vertex(&a, true);  Trail_Vertex(&a, false);
                Trail_Vertex(&b, false); Trail_Vertex(&b, true);
            } else {
                Trail_Vertex(&a, true);  Trail_Vertex(&b, true);
                Trail_Vertex(&b, false); Trail_Vertex(&a, false);
                Trail_Vertex(&a, false); Trail_Vertex(&b, false);
                Trail_Vertex(&b, true);  Trail_Vertex(&a, true);
            }
        }
        a = b;
    }
}

void WeaponTrail_Draw(const WeaponTrail *trail) {
    if (!trail || !trail->enabled || Trail_Count(trail) < 2) return;

    TrailSection sections[TRAIL_MAX_SECTIONS];
    int n = Trail_BuildSections(trail, sections);
    if (n < 2) return;

    // 1. Unified GPU Slash Shader path (12 VFX_SlashPreset styles)
    int activePreset = trail->overrideActive ? trail->overridePreset : trail->slashPreset;
    if (activePreset >= 0 && activePreset < VFX_SLASH_PRESET_COUNT) {
        float wScale = trail->overrideActive ? trail->overrideWidthScale : trail->widthScale;
        float gScale = trail->overrideActive ? trail->overrideGlowScale  : trail->glowScale;
        if (!isfinite(wScale) || wScale <= 0.1f) wScale = 1.0f;
        if (!isfinite(gScale) || gScale <= 0.0f) gScale = 1.0f;

        Vector3 bases[TRAIL_MAX_SECTIONS];
        Vector3 tips[TRAIL_MAX_SECTIONS];
        float   uCoords[TRAIL_MAX_SECTIONS];
        float   alphas[TRAIL_MAX_SECTIONS];

        for (int i = 0; i < n; ++i) {
            const TrailSection *s = &sections[i];
            Vector3 tip = s->tip;
            if (fabsf(wScale - 1.0f) > 1e-3f) {
                Vector3 blade = Vector3Subtract(s->tip, s->base);
                tip = Vector3Add(s->base, Vector3Scale(blade, wScale));
            }
            // Preserve razor-sharp trailing taper toward the tip as tail ages
            float taper = Clamp(s->emissionEnv, 0.0f, 1.0f);
            bases[i]   = Vector3Lerp(tip, s->base, taper);
            tips[i]    = tip;
            uCoords[i] = 1.0f - s->v; // slash_vfx.fs expects u=1 at head, u=0 at tail
            alphas[i]  = Clamp(s->alpha * (0.25f + 0.75f * taper), 0.0f, 1.0f);
        }

        VFX_SlashConfig cfg = VFX_Slash_DefaultConfig((VFX_SlashPreset)activePreset);
        cfg.shape = VFX_SLASH_SHAPE_WEAPON_RIBBON;
        cfg.glow *= gScale;
        if (cfg.shaderMode == 0 && cfg.airEdge < 0.72f) cfg.airEdge = 0.72f * gScale;
        if (VFX_Slash_DrawRibbonImmediate(&cfg, bases, tips, uCoords, alphas, n))
            return;
    }

    // 2. Legacy fixed-function fallback (when slashPreset == -1 or shader unavailable)
    if (trail->glowColor.a == 0 && trail->coreColor.a == 0) return;

    WeaponTrail_EnsureTexture();
    if (s_trailTex.id == 0) return;

    if (trail->glowColor.a != 0) {
        Color body = {
            (unsigned char)((float)trail->glowColor.r * 0.14f),
            (unsigned char)((float)trail->glowColor.g * 0.16f),
            (unsigned char)((float)trail->glowColor.b * 0.20f),
            trail->glowColor.a
        };
        VFXRenderScope bodyScope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, false);
        rlSetTexture(s_trailTex.id);
        rlBegin(RL_QUADS);
        Trail_DrawLayer(sections, n, body, 0);
        rlEnd();
        rlSetTexture(0);
        VFXRender_EndDraw(&bodyScope);
    }

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_EMISSION, VFX_SURFACE_ADDITIVE, false);
    rlSetTexture(s_trailTex.id);
    rlBegin(RL_QUADS);
    Trail_DrawLayer(sections, n, trail->glowColor, 1);
    Trail_DrawLayer(sections, n, trail->coreColor, 2);
    rlEnd();
    rlSetTexture(0);
    VFXRender_EndDraw(&scope);
}
