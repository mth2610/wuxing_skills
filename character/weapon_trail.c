#include "character/weapon_trail.h"
#include "core/vfx_render.h"
#include "core/path_spline.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <string.h>

#define TRAIL_TEX_WIDTH  128
#define TRAIL_TEX_HEIGHT 128
#define TRAIL_SUBDIVISIONS 5 // Subdivisions per control point span for C1 spline smoothness

static Texture2D s_trailTex = {0};

static inline float Trail_SmoothStep(float edge0, float edge1, float x) {
    float t = (x - edge0) / (edge1 - edge0);
    t = (t < 0.0f) ? 0.0f : ((t > 1.0f) ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

// -----------------------------------------------------------------------------
// Procedural Sweep Slash Mask (Hot outer razor rim + inward smear + striations)
// -----------------------------------------------------------------------------
static void WeaponTrail_EnsureTexture(void) {
    if (s_trailTex.id != 0) return;

    Image img = GenImageColor(TRAIL_TEX_WIDTH, TRAIL_TEX_HEIGHT, BLANK);
    if (!img.data) return;

    for (int y = 0; y < TRAIL_TEX_HEIGHT; y++) {
        float v = ((float)y + 0.5f) / (float)TRAIL_TEX_HEIGHT; // Along sweep (0 = head, 1 = tail)
        for (int x = 0; x < TRAIL_TEX_WIDTH; x++) {
            float u = ((float)x + 0.5f) / (float)TRAIL_TEX_WIDTH; // Across blade (0 = TIP, 1 = BASE)
            float e = 1.0f - u;                                   // Outerness (1 at tip, 0 at base)

            // 1. Sharp razor cutting rim at tip (u ~ 0)
            float d = u / 0.065f;
            float rim = expf(-d * d);

            // 2. Body smear fading fast inward towards hilt
            float body = powf(e, 2.2f);

            // 3. Energetic striations along the sweep
            float lines1 = 0.76f + 0.24f * sinf(u * PI * 14.0f + v * 2.2f);
            float lines2 = 0.86f + 0.14f * sinf(u * PI * 28.0f - v * 0.9f);

            // 4. Longitudinal energy pulse
            float pulse = 0.82f + 0.18f * sinf(v * PI * 4.0f + u * 2.6f);

            // 5. Antialiasing shoulder at the very tip to prevent pixel staircasing
            float shoulder = 1.0f - Trail_SmoothStep(0.982f, 1.0f, e);

            float alpha = (0.38f * body + 0.72f * rim) * lines1 * lines2 * pulse * shoulder;
            if (alpha < 0.0f) alpha = 0.0f;
            if (alpha > 1.0f) alpha = 1.0f;

            ImageDrawPixel(&img, x, y, (Color){ 255, 255, 255, (unsigned char)(alpha * 255.0f) });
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
    trail->minSpeed  = 1.50f; // m/s (triggers on attacks and quick turns)
    trail->maxAge    = 0.28f; // ~280ms duration for wide crescent arc coverage
    trail->glowColor = (Color){ 160, 220, 255, 255 }; // Metal sword cyan/silver aura
    trail->coreColor = (Color){ 255, 255, 255, 255 }; // Pure white-hot cutting core
    trail->enabled   = true;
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

// -----------------------------------------------------------------------------
// Sampling & Motion Tracking
// -----------------------------------------------------------------------------
static bool Trail_FiniteVec(Vector3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static int Trail_Count(const WeaponTrail *trail) {
    return trail->count < 0 ? 0 : (trail->count > WEAPON_TRAIL_MAX_POINTS ? WEAPON_TRAIL_MAX_POINTS : trail->count);
}

static void WeaponTrail_PushNode(WeaponTrail *trail, Vector3 base, Vector3 tip, float age) {
    int n = Trail_Count(trail);
    if (n == WEAPON_TRAIL_MAX_POINTS) --n;
    memmove(trail->points + 1, trail->points, (size_t)n * sizeof(trail->points[0]));
    float t = age / trail->maxAge;
    trail->points[0] = (WeaponTrailPoint){base, tip, age, fmaxf(0.0f, 1.0f-t*t)};
    trail->count = n + 1;
}

// Newest-first ordering is public and consumed by ModularInstance_GetBladeKinematics.
// Compact in one pass (no repeated shifts when multiple points expire).
static void WeaponTrail_Age(WeaponTrail *trail, float dt) {
    if (!isfinite(trail->maxAge) || trail->maxAge <= 0.0f) {
        WeaponTrail_Reset(trail); return;
    }
    int n = Trail_Count(trail), kept = 0;
    float invAge = 1.0f / trail->maxAge;
    for (int i = 0; i < n; ++i) {
        WeaponTrailPoint point = trail->points[i];
        point.age += dt;
        if (!isfinite(point.age) || point.age < 0.0f || point.age >= trail->maxAge ||
            !Trail_FiniteVec(point.base) || !Trail_FiniteVec(point.tip)) continue;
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
    Vector3 worldTip = Vector3Transform(localTip, weaponWorldMat);
    if (!Trail_FiniteVec(worldBase) || !Trail_FiniteVec(worldTip) ||
        Vector3DistanceSqr(worldBase, worldTip) < 1e-10f) {
        WeaponTrail_Reset(trail); return;
    }
    Vector3 prevBase = trail->prevBase, prevTip = trail->prevTip;
    bool hadPrev = trail->hasPrev;
    // Always track last frame, even if this frame emits nothing.
    trail->prevBase = worldBase; trail->prevTip = worldTip; trail->hasPrev = true;
    if (!hadPrev || !Trail_FiniteVec(prevBase) || !Trail_FiniteVec(prevTip) || dt >= trail->maxAge) {
        trail->count = 0; return;
    }
    float distSq = fmaxf(Vector3DistanceSqr(worldTip, prevTip), Vector3DistanceSqr(worldBase, prevBase));
    if (!isfinite(distSq) || distSq > 2.2f*2.2f) { trail->count = 0; return; }
    float minSpeed = isfinite(trail->minSpeed) ? fmaxf(0.0f, trail->minSpeed) : 1.5f;
    float threshold = minSpeed * dt;
    bool shouldEmit = forceEmit || distSq >= threshold*threshold;
    // Force emission still requires real motion, preventing degenerate quads.
    if (!shouldEmit || distSq < 1e-8f) return;
    if (trail->count > 0) {
        WeaponTrailPoint *head = &trail->points[0];
        float travel = fmaxf(Vector3DistanceSqr(worldTip, head->tip), Vector3DistanceSqr(worldBase, head->base));
        if (travel < (forceEmit ? 1e-8f : 0.020f*0.020f)) return;
        // Never connect a newly active swing to a distant or stale ribbon.
        if (travel > 2.2f*2.2f || (head->age > 0.10f && travel > 0.10f*0.10f)) trail->count = 0;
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
// Shared ribbon tessellation: evaluate the spline and envelope once, then reuse
// the same cross sections for all three artistic layers.
// -----------------------------------------------------------------------------
#define TRAIL_MAX_SECTIONS ((WEAPON_TRAIL_MAX_POINTS - 1) * TRAIL_SUBDIVISIONS + 1)
typedef struct {
    Vector3 tip, base;
    float v, alpha, bodyEnv, emissionEnv;
} TrailSection;

static Vector3 TrailSpline(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t) {
    if (t <= 0.0f) return p1;
    if (t >= 1.0f) return p2;
    // Avoid zero knot intervals in external CatmullRom implementations.
    if (Vector3DistanceSqr(p1, p2) < 1e-12f || Vector3DistanceSqr(p0, p1) < 1e-12f ||
        Vector3DistanceSqr(p2, p3) < 1e-12f) {
        // Extrapolate endpoint knots; if the central span is degenerate, use linear.
        if (Vector3DistanceSqr(p1, p2) < 1e-12f) return Vector3Lerp(p1, p2, t);
        if (Vector3DistanceSqr(p0, p1) < 1e-12f) p0 = Vector3Subtract(Vector3Scale(p1, 2.0f), p2);
        if (Vector3DistanceSqr(p2, p3) < 1e-12f) p3 = Vector3Subtract(Vector3Scale(p2, 2.0f), p1);
    }
    Vector3 v = CatmullRom_Centripetal(p0, p1, p2, p3, t);
    return Trail_FiniteVec(v) ? v : Vector3Lerp(p1, p2, t);
}

static int Trail_BuildSections(const WeaponTrail *trail, TrailSection *sections) {
    int count = Trail_Count(trail);
    if (count < 2) return 0;
    for (int i = 0; i < count; ++i)
        if (!Trail_FiniteVec(trail->points[i].base) || !Trail_FiniteVec(trail->points[i].tip) || !isfinite(trail->points[i].alpha)) return 0;
    int spans = (count-1)*TRAIL_SUBDIVISIONS;
    for (int j = 0; j <= spans; ++j) {
        int i = j / TRAIL_SUBDIVISIONS;
        float t = (float)(j % TRAIL_SUBDIVISIONS) / TRAIL_SUBDIVISIONS;
        if (i == count-1) { --i; t = 1.0f; }
        const WeaponTrailPoint *p0 = &trail->points[i > 0 ? i-1 : 0];
        const WeaponTrailPoint *p1 = &trail->points[i], *p2 = &trail->points[i+1];
        const WeaponTrailPoint *p3 = &trail->points[i+2 < count ? i+2 : count-1];
        TrailSection *s = &sections[j];
        s->tip = TrailSpline(p0->tip,p1->tip,p2->tip,p3->tip,t);
        s->base = TrailSpline(p0->base,p1->base,p2->base,p3->base,t);
        s->v = (float)j/(float)spans;
        s->alpha = Clamp(p1->alpha+(p2->alpha-p1->alpha)*t,0.0f,1.0f);
        float taper = s->v < 0.08f ? powf(s->v/0.08f,0.65f) : 1.0f;
        s->bodyEnv = taper * powf(1.0f-s->v,0.75f);
        s->emissionEnv = taper * powf(1.0f-s->v,0.70f);
    }
    return spans+1;
}

typedef struct { Vector3 tip, base; float v; Color color; } TrailDrawSection;
static TrailDrawSection Trail_Layer(const TrailSection *s, Color tint, int layer) {
    TrailDrawSection r = {s->tip,s->base,s->v,tint};
    float env = layer == 0 ? s->bodyEnv : s->emissionEnv;
    float gain = layer == 0 ? 150.0f/255.0f : (layer == 1 ? 0.38f : 0.90f);
    if (layer == 1) r.tip = Vector3Add(r.tip,Vector3Scale(Vector3Subtract(r.tip,r.base),0.12f));
    r.base = Vector3Lerp(r.tip,r.base,env*(layer == 0 ? 0.85f : 1.0f));
    r.color.a = (unsigned char)Clamp(s->alpha*env*gain*tint.a,0.0f,255.0f);
    return r;
}
static void Trail_Vertex(const TrailDrawSection *s, bool tip) {
    Vector3 v = tip ? s->tip : s->base;
    rlColor4ub(s->color.r,s->color.g,s->color.b,s->color.a);
    rlTexCoord2f(tip ? 0.0f : 1.0f,s->v);
    rlVertex3f(v.x,v.y,v.z);
}
static void Trail_DrawLayer(const TrailSection *sections,int n,Color tint,int layer) {
    TrailDrawSection a = Trail_Layer(&sections[0],tint,layer);
    for (int i = 1; i < n; ++i) {
        TrailDrawSection b = Trail_Layer(&sections[i],tint,layer);
        if (layer == 0) {
            // Keep original body-pass winding and emission double-sided geometry.
            Trail_Vertex(&a,true); Trail_Vertex(&a,false); Trail_Vertex(&b,false); Trail_Vertex(&b,true);
        } else {
            Trail_Vertex(&a,true); Trail_Vertex(&b,true); Trail_Vertex(&b,false); Trail_Vertex(&a,false);
            Trail_Vertex(&a,false); Trail_Vertex(&b,false); Trail_Vertex(&b,true); Trail_Vertex(&a,true);
        }
        a = b;
    }
}

void WeaponTrail_Draw(const WeaponTrail *trail) {
    if (!trail || !trail->enabled || Trail_Count(trail) < 2) return;
    TrailSection sections[TRAIL_MAX_SECTIONS];
    int n = Trail_BuildSections(trail,sections);
    if (n < 2) return;
    WeaponTrail_EnsureTexture();
    if (s_trailTex.id == 0) return;
    Color body = {(unsigned char)(trail->glowColor.r*0.14f),(unsigned char)(trail->glowColor.g*0.16f),
                  (unsigned char)(trail->glowColor.b*0.20f),trail->glowColor.a};
    VFXRenderScope bodyScope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY,VFX_SURFACE_ALPHA,false);
    rlSetTexture(s_trailTex.id); rlBegin(RL_QUADS);
    Trail_DrawLayer(sections,n,body,0);
    rlEnd(); rlSetTexture(0); VFXRender_EndDraw(&bodyScope);
    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_EMISSION,VFX_SURFACE_ADDITIVE,false);
    rlSetTexture(s_trailTex.id); rlBegin(RL_QUADS);
    Trail_DrawLayer(sections,n,trail->glowColor,1);
    Trail_DrawLayer(sections,n,trail->coreColor,2);
    rlEnd(); rlSetTexture(0); VFXRender_EndDraw(&scope);
}
