#ifndef WUXING_SHOCKWAVE_PROFILE_H
#define WUXING_SHOCKWAVE_PROFILE_H

#include <math.h>
#include <stdbool.h>

// Art-directed pressure motion over the caller's radius and duration. The
// release decelerates, and the inward cast accelerates toward its focus.
static inline float Shockwave_Front(float t, bool inward)
{
    return inward ? (1.0f - t) * (1.0f + 0.62f * t)
                  : t * (2.0f - t * (1.5f - 0.5f * t));
}

static inline float Shockwave_EchoDistanceDelay(float t, bool inward, float delay)
{
    float past = fmaxf(t - delay, 0.0f);
    return fabsf(Shockwave_Front(t, inward) - Shockwave_Front(past, inward));
}

static inline float Shockwave_EchoDistance(float t, bool inward)
{
    return Shockwave_EchoDistanceDelay(t, inward, 0.14f);
}

#ifndef PI
#define PI 3.1415926535f
#endif

// Front-shape multipliers (VFX_ShockwaveFrontShape order in visual_composer.h;
// kept as int here so this header stays dependency-free for headless tests).
// ROUND (0) returns 1.0f: the legacy per-variant lobe still shapes the front.
// OCTAGON (1) is apothem-normalized: face centres sit at cos(PI/8), corners at 1.
// LOTUS8 (2) and JAGGED (3) modulate around 1.0f and always stay positive.
static inline float Shockwave_OctagonMul(float angle)
{
    const float sector = PI * 0.25f;
    float x = fmodf(angle + sector * 0.5f, sector);
    if (x < 0.0f) x += sector;
    x -= sector * 0.5f;
    return cosf(PI * 0.125f) / cosf(x);
}

static inline float Shockwave_FrontShapeMul(int shape, float angle, float seed, float front)
{
    float a = angle + seed;
    (void)front;
    switch (shape) {
        case 1: return Shockwave_OctagonMul(a);
        case 2: return 1.0f + 0.16f * cosf(8.0f * a) - 0.03f * cosf(16.0f * a);
        case 3: return 1.0f + 0.20f * sinf(7.0f * a + 1.3f) + 0.11f * sinf(13.0f * a)
                        + 0.06f * sinf(23.0f * a + seed);
        default: return 1.0f;
    }
}

// Modulate front radius without a negative radius, exceeding the target or
// turning a lobe back toward its source. Lobes travel with the wave.
static inline float Shockwave_LobedFront(float front, float lobe)
{
    return front + 0.32f * front * (1.0f - front) * lobe;
}

static inline float Shockwave_Life(float t, float front, bool inward)
{
    float attack = fminf(t / 0.055f, 1.0f);
    attack *= attack * (3.0f - 2.0f * attack);
    float remaining = 1.0f - t;
    float spreading = inward ? 0.74f + 0.26f * front : 1.0f / (1.0f + 0.65f * front);
    return attack * powf(remaining, inward ? 0.85f : 0.72f) * spreading;
}

static inline int Shockwave_SliceCount(float arcFraction, int fullSlices)
{
    int slices = (int)ceilf(fminf(arcFraction, 1.0f) * (float)fullSlices);
    if (slices < 5) return 5;
    return slices > fullSlices ? fullSlices : slices;
}

// Distances are signed in the direction of travel, normalized by target
// radius. Clip the strip at the source rather than generating flipped faces.
static inline void Shockwave_StripBounds(float front, float direction, float wake, float lead,
                                         float *back, float *ahead)
{
    *back = direction > 0.0f ? -fminf(wake, front) : -wake;
    *ahead = direction < 0.0f ? fminf(lead, front) : lead;
}

// C1 cross section. The compression nose is shorter than the trailing skirt.
static inline float Shockwave_Arch(float d, float width, float *slope)
{
    float offset = d + 0.26f * width;
    float span = width * (offset < 0.0f ? 1.65f : 0.66f);
    float x = offset / span;
    if (fabsf(x) >= 1.0f) {
        *slope = 0.0f;
        return 0.0f;
    }
    float bulge = 1.0f - x * x;
    *slope = -4.0f * x * bulge / span;
    return bulge * bulge;
}

// ── Unified WebGL2-derived 6-mesh × 4-style shockwave & cone geometry ──────
// Mesh IDs match the reference ShockwaveFX layout:
//   0 = Flat Ring (DISC)       1 = Ridged Ring (VOLUMETRIC)
//   2 = Crescent Arc           3 = Cylinder Wall
//   4 = Sphere / Hemisphere    5 = Truncated Cone (travel along +X)
// Style IDs:
//   0 = Original / Jade Qi     1 = Fire Ring / Inferno
//   2 = Thunder / Forked Arcs  3 = Wind Qi / Gale Wake
enum {
    SW_HTML_MESH_FLAT     = 0,
    SW_HTML_MESH_RIDGED   = 1,
    SW_HTML_MESH_CRESCENT = 2,
    SW_HTML_MESH_CYLINDER = 3,
    SW_HTML_MESH_SPHERE   = 4,
    SW_HTML_MESH_CONE     = 5,
    SW_HTML_MESH_COUNT    = 6
};

enum {
    SW_STYLE_ORIGINAL = 0,
    SW_STYLE_FIRE     = 1,
    SW_STYLE_THUNDER  = 2,
    SW_STYLE_WIND     = 3,
    SW_STYLE_COUNT    = 4
};

#ifndef TAU
#define TAU 6.28318530718f
#endif

static inline float Shockwave_Clamp(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline float Shockwave_Clamp01(float x)
{
    return Shockwave_Clamp(x, 0.0f, 1.0f);
}

static inline float Shockwave_Smooth01(float x)
{
    float s = Shockwave_Clamp01(x);
    return s * s * (3.0f - 2.0f * s);
}

static inline float Shockwave_Fract(float x)
{
    return x - floorf(x);
}

static inline float Shockwave_SeedHash(float x)
{
    float sx = Shockwave_Fract(x * 0.1031f);
    float sy = Shockwave_Fract(x * 0.11369f);
    float sz = Shockwave_Fract(x * 0.13787f);
    float d = sx * (sy + 19.19f) + sy * (sz + 19.19f) + sz * (sx + 19.19f);
    sx += d;
    sy += d;
    sz += d;
    return Shockwave_Fract((sx + sy) * sz);
}

static inline int Shockwave_ToHtmlMesh(int shape)
{
    switch (shape) {
        case 0:  return SW_HTML_MESH_RIDGED;   // VFX_SHOCKWAVE_SHAPE_VOLUMETRIC
        case 1:  return SW_HTML_MESH_SPHERE;   // VFX_SHOCKWAVE_SHAPE_SPHERE
        case 2:  return SW_HTML_MESH_FLAT;     // VFX_SHOCKWAVE_SHAPE_DISC
        case 3:  return SW_HTML_MESH_CRESCENT; // VFX_SHOCKWAVE_SHAPE_CRESCENT
        case 4:  return SW_HTML_MESH_CYLINDER; // VFX_SHOCKWAVE_SHAPE_CYLINDER
        case 5:  return SW_HTML_MESH_CONE;     // VFX_SHOCKWAVE_SHAPE_CONE
        default: return SW_HTML_MESH_RIDGED;
    }
}

static inline void Shockwave_HtmlMeshDefaults(int htmlMesh, float *width, float *height)
{
    static const float kW[SW_HTML_MESH_COUNT] = { 0.41f, 0.48f, 0.435f, 0.36f, 0.35f, 0.38f };
    static const float kH[SW_HTML_MESH_COUNT] = { 0.0f,  0.34f, 0.082f, 0.88f, 1.0f,  1.97f };
    int idx = (htmlMesh >= 0 && htmlMesh < SW_HTML_MESH_COUNT) ? htmlMesh : SW_HTML_MESH_RIDGED;
    if (width)  *width = kW[idx];
    if (height) *height = kH[idx];
}

static inline float Shockwave_StyleDuration(int style)
{
    static const float kDur[SW_STYLE_COUNT] = { 0.51f, 0.86f, 0.58f, 1.06f };
    return kDur[(style >= 0 && style < SW_STYLE_COUNT) ? style : 0];
}

static inline float Shockwave_StylePeak(int style)
{
    static const float kPeak[SW_STYLE_COUNT] = { 0.40f, 0.42f, 0.39f, 0.425f };
    return kPeak[(style >= 0 && style < SW_STYLE_COUNT) ? style : 0];
}

static inline float Shockwave_StylePower(int style)
{
    static const float kPow[SW_STYLE_COUNT] = { 1.10f, 1.04f, 1.20f, 1.05f };
    return kPow[(style >= 0 && style < SW_STYLE_COUNT) ? style : 0];
}

static inline float Shockwave_RadiusEase(float q, int style)
{
    q = Shockwave_Clamp01(q);
    return 1.0f - powf(1.0f - q, style == SW_STYLE_WIND ? 2.85f : 3.45f);
}

static inline float Shockwave_IntensityEnv(float q)
{
    q = Shockwave_Clamp01(q);
    return Shockwave_Smooth01(q / 0.056f) * (1.0f - Shockwave_Smooth01((q - 0.48f) / 0.52f));
}

static inline float Shockwave_TipFactor(float a, float arcRad)
{
    if (arcRad < 1e-4f) return 0.0f;
    return fmaxf(0.0f, cosf(a * PI / arcRad));
}

static inline void Shockwave_PointOn(int htmlMesh, float a, float v,
                                     float width, float height, float crest, float tip,
                                     float arcRad, float polarRad,
                                     float *ox, float *oy, float *oz)
{
    float azx = sinf(a);
    float azy = cosf(a);
    if (htmlMesh == SW_HTML_MESH_SPHERE) {
        float b = polarRad * (1.0f - v);
        float r = (v >= 1.0f || (v <= 0.0f && polarRad >= PI - 0.00001f)) ? 0.0f : sinf(b);
        *ox = azx * r;
        *oy = cosf(b);
        *oz = azy * r;
        return;
    }
    if (htmlMesh == SW_HTML_MESH_CONE) {
        float r = tip + (0.79f - tip) * v;
        *ox = height * v;
        *oy = azx * r;
        *oz = azy * r;
        return;
    }
    if (htmlMesh == SW_HTML_MESH_CYLINDER) {
        *ox = 0.90f * azx;
        *oy = height * (v - 0.5f);
        *oz = 0.90f * azy;
        return;
    }
    float safeCrest = Shockwave_Clamp(crest, 0.05f, 0.95f);
    float r = 1.0f - (1.0f - v) * width;
    float ramp = (v < safeCrest) ? powf(v / safeCrest, 2.08f)
                                 : (1.0f - (v - safeCrest) / (1.0f - safeCrest));
    if (htmlMesh == SW_HTML_MESH_CRESCENT) {
        float g = Shockwave_TipFactor(a, arcRad);
        if (fabsf(arcRad - PI) < 0.0001f) {
            float sag = fmaxf(0.001f, 1.0f - width);
            float delta = 0.5f * (1.0f / sag - sag);
            float inner = (g * g) / (sqrtf(delta * delta + g * g) + delta);
            *ox = azx;
            *oy = height * ramp * g;
            *oz = inner + (g - inner) * v;
            return;
        }
        float rho = 1.0f - (1.0f - v) * width * g;
        *ox = rho * azx;
        *oy = height * ramp * g;
        *oz = rho * azy;
        return;
    }
    *ox = azx * r;
    *oy = (htmlMesh == SW_HTML_MESH_FLAT) ? 0.0f : (height * ramp);
    *oz = azy * r;
}

static inline float Shockwave_Wriggle(float a, float t, int style)
{
    float f = a + t * (style == SW_STYLE_WIND ? 1.8f : 0.21f);
    return 0.49f * sinf(7.0f * f + t * 2.4f) +
           0.24f * sinf(13.0f * f - 4.0f * t) +
           0.17f * sinf(23.0f * f + 6.0f * t) +
           0.10f * sinf(41.0f * f - 11.0f * t);
}

static inline float Shockwave_Rumble(float px, float py, float pz, float t)
{
    return 0.48f * sinf(px * 7.0f + py * 11.0f - pz * 5.0f + t * 3.0f) +
           0.31f * sinf(px * 19.0f - py * 6.0f + pz * 13.0f - t * 6.0f) +
           0.21f * sinf(-px * 8.0f + py * 21.0f + pz * 28.0f + t * 4.0f);
}

#endif
