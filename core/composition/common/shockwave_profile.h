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

#endif
