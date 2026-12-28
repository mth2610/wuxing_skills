#include <stddef.h>
#if defined(__APPLE__)
#include <dispatch/dispatch.h>
#endif

typedef struct {
    float x, z, dx, dz, invLenSq;
    int left, right, top, bottom;
} EarthCrackSpan;

typedef struct {
    const EarthCrackBakeSeg *segments;
    unsigned char *rgba;
    int count;
    float pad, invMaxW;
    float coord[VC_EARTH_CRACK_FIELD_RES];
    EarthCrackSpan bounds[VC_EARTH_CRACK_MAX_BAKE_SEGS];
} EarthCrackRaster;

enum { EC_ROWS_PER_JOB = 32 };

static void EarthCrack_RasterRows(void *context, size_t job)
{
    enum { res = VC_EARTH_CRACK_FIELD_RES };
    const EarthCrackRaster *field = context;
    int first = (int)job * EC_ROWS_PER_JOB;
    int end = first + EC_ROWS_PER_JOB;
    if (end > res) end = res;
    unsigned char *rgba = field->rgba + first * res * 4;
    float pad = field->pad, invPad = 1.0f / pad, invMaxW = field->invMaxW;
    for (int y = first; y < end; ++y) {
        float best[res], fraction[res], distance[res];
        int winner[res];
        for (int x = 0; x < res; ++x) {
            best[x] = pad;
            winner[x] = -1;
            fraction[x] = distance[x] = 0;
        }
        for (int i = 0; i < field->count; ++i) {
            const EarthCrackSpan *b = &field->bounds[i];
            if (y < b->top || y >= b->bottom) continue;
            const EarthCrackBakeSeg *s = &field->segments[i];
            float dz = field->coord[y] - b->z;
            // Independent lanes let the compiler vectorize projection and
            // selection. Strict comparison preserves first-segment ties.
#if defined(__clang__)
#pragma clang loop vectorize_width(4)
#endif
            for (int x = b->left; x < b->right; ++x) {
                float dx = field->coord[x] - b->x;
                float h = (dx*b->dx + dz*b->dz) * b->invLenSq;
                h = h < 0.0f ? 0.0f : (h > 1.0f ? 1.0f : h);
                float rx = dx - b->dx*h, rz = dz - b->dz*h;
                float d2 = rx*rx + rz*rz;
                float d = sqrtf(d2);
                float sdf = d - (s->w0 + (s->w1 - s->w0)*h);
                bool closer = (d2 < pad*pad) & (sdf < best[x]);
                best[x] = closer ? sdf : best[x];
                winner[x] = closer ? i : winner[x];
                fraction[x] = closer ? h : fraction[x];
                distance[x] = closer ? d : distance[x];
            }
        }
        for (int x = 0; x < res; ++x, rgba += 4) {
            if (winner[x] < 0) {
                rgba[0] = rgba[1] = 255;
                rgba[2] = 0;
                rgba[3] = 128;
                continue;
            }
            const EarthCrackBakeSeg *s = &field->segments[winner[x]];
            float h = fraction[x];
            float w = s->w0 + (s->w1 - s->w0)*h;
            float t = s->t0 + (s->t1 - s->t0)*h;
            rgba[0] = (unsigned char)Clamp(distance[x]*invPad*255.0f + 0.5f, 0, 255);
            rgba[1] = (unsigned char)Clamp(t*255.0f + 0.5f, 0, 255);
            rgba[2] = (unsigned char)Clamp(w*invMaxW*255.0f + 0.5f, 0, 255);
            rgba[3] = (unsigned char)Clamp(s->plate*255.0f + 0.5f, 0, 255);
        }
    }
}

// Shared by the renderer and the scalar-reference test. Keep the nearest
// signed distance per scanline. Pack only the winner, once per texel.
static void EarthCrack_RasterField(const EarthCrackBakeSeg *segments, int count,
                                   float cx, float cz, float halfSpan, float pad,
                                   float maxW, unsigned char *rgba)
{
    enum { res = VC_EARTH_CRACK_FIELD_RES };
    EarthCrackRaster field;
    field.count = count;
    field.segments = segments;
    field.rgba = rgba;
    field.pad = pad;
    field.invMaxW = 1.0f / maxW;
    const float pixels = (float)res / (2.0f * halfSpan);
    for (int i = 0; i < res; ++i)
        field.coord[i] = (((float)i + 0.5f) / res - 0.5f) * (2.0f * halfSpan);

    for (int i = 0; i < count; ++i) {
        const EarthCrackBakeSeg *s = &segments[i];
        EarthCrackSpan *b = &field.bounds[i];
        b->x = s->x0 - cx;
        b->z = s->z0 - cz;
        float x1 = s->x1 - cx, z1 = s->z1 - cz;
        b->dx = x1 - b->x;
        b->dz = z1 - b->z;
        float lenSq = b->dx*b->dx + b->dz*b->dz;
        b->invLenSq = lenSq > 1e-7f ? 1.0f / lenSq : 0.0f;
        b->left   = (int)fmaxf(0, floorf((fminf(b->x, x1) - pad) * pixels + res/2));
        b->right  = (int)fminf(res, ceilf((fmaxf(b->x, x1) + pad) * pixels + res/2));
        b->top    = (int)fmaxf(0, floorf((fminf(b->z, z1) - pad) * pixels + res/2));
        b->bottom = (int)fminf(res, ceilf((fmaxf(b->z, z1) + pad) * pixels + res/2));
    }

    const size_t jobs = (res + EC_ROWS_PER_JOB - 1) / EC_ROWS_PER_JOB;
#if defined(__APPLE__)
    // Synchronous join. Only disjoint RGBA rows touch shared storage.
    // Texture allocation and upload remain on the render thread.
    dispatch_apply_f(jobs, DISPATCH_APPLY_AUTO, &field, EarthCrack_RasterRows);
#else
    for (size_t job = 0; job < jobs; ++job) EarthCrack_RasterRows(&field, job);
#endif
}
