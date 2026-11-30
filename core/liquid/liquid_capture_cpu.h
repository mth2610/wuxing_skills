#ifndef CORE_LIQUID_CAPTURE_CPU_H
#define CORE_LIQUID_CAPTURE_CPU_H

#include "raylib.h"
#include <math.h>
#include <stdbool.h>

/* Internal SSF capture helper. The caller owns the front/back targets, depth
 * test, blending and viewport. Both draws reuse one prepared vertex upload.
 * Matched to LIQUID_SURFACE_MAX_PARTICLES (4096) so admitted CPU particles are
 * never silently truncated without optical-scale compensation. */
#define LIQUID_CAPTURE_CPU_MAX_INSTANCES 4096

typedef struct LiquidCaptureCPUInstance
{
    Vector3 position;
    Vector3 radii; /* world-axis ellipsoid semiaxes, metres */
    int material;
} LiquidCaptureCPUInstance;

bool LiquidCaptureCPU_Init(void);
void LiquidCaptureCPU_Unload(void);
/* Returns the number of valid, screen-intersecting instances prepared. */
int LiquidCaptureCPU_Prepare(const LiquidCaptureCPUInstance *instances, int count,
                             Matrix view, Matrix projection);
void LiquidCaptureCPU_Draw(bool backDepth);
/* Optional front winner mask for material-consistent back envelopes. */
void LiquidCaptureCPU_SetFrontDepth(Texture2D frontDepth);
int LiquidCaptureCPU_GetPreparedCount(void);

/* Pure capture arithmetic kept here so headless tests exercise the production
 * bounds calculation. Ray roots use the same closest-approach formulation as
 * liquid_capture_ellipsoid.fs; these tests do not execute that GLSL stage. */
static inline Vector4 LiquidCaptureCPU_Transform4(Matrix m, Vector4 v)
{
    return (Vector4){m.m0 * v.x + m.m4 * v.y + m.m8 * v.z + m.m12 * v.w,
                     m.m1 * v.x + m.m5 * v.y + m.m9 * v.z + m.m13 * v.w,
                     m.m2 * v.x + m.m6 * v.y + m.m10 * v.z + m.m14 * v.w,
                     m.m3 * v.x + m.m7 * v.y + m.m11 * v.z + m.m15 * v.w};
}

/* Explicit column-major matrix product (out = a * b, so out*v == a*(b*v)). */
static inline Matrix LiquidCaptureCPU_MulMat4(Matrix a, Matrix b)
{
    Matrix r;
    r.m0 = a.m0 * b.m0 + a.m4 * b.m1 + a.m8 * b.m2 + a.m12 * b.m3;
    r.m1 = a.m1 * b.m0 + a.m5 * b.m1 + a.m9 * b.m2 + a.m13 * b.m3;
    r.m2 = a.m2 * b.m0 + a.m6 * b.m1 + a.m10 * b.m2 + a.m14 * b.m3;
    r.m3 = a.m3 * b.m0 + a.m7 * b.m1 + a.m11 * b.m2 + a.m15 * b.m3;

    r.m4 = a.m0 * b.m4 + a.m4 * b.m5 + a.m8 * b.m6 + a.m12 * b.m7;
    r.m5 = a.m1 * b.m4 + a.m5 * b.m5 + a.m9 * b.m6 + a.m13 * b.m7;
    r.m6 = a.m2 * b.m4 + a.m6 * b.m5 + a.m10 * b.m6 + a.m14 * b.m7;
    r.m7 = a.m3 * b.m4 + a.m7 * b.m5 + a.m11 * b.m6 + a.m15 * b.m7;

    r.m8 = a.m0 * b.m8 + a.m4 * b.m9 + a.m8 * b.m10 + a.m12 * b.m11;
    r.m9 = a.m1 * b.m8 + a.m5 * b.m9 + a.m9 * b.m10 + a.m13 * b.m11;
    r.m10 = a.m2 * b.m8 + a.m6 * b.m9 + a.m10 * b.m10 + a.m14 * b.m11;
    r.m11 = a.m3 * b.m8 + a.m7 * b.m9 + a.m11 * b.m10 + a.m15 * b.m11;

    r.m12 = a.m0 * b.m12 + a.m4 * b.m13 + a.m8 * b.m14 + a.m12 * b.m15;
    r.m13 = a.m1 * b.m12 + a.m5 * b.m13 + a.m9 * b.m14 + a.m13 * b.m15;
    r.m14 = a.m2 * b.m12 + a.m6 * b.m13 + a.m10 * b.m14 + a.m14 * b.m15;
    r.m15 = a.m3 * b.m12 + a.m7 * b.m13 + a.m11 * b.m14 + a.m15 * b.m15;
    return r;
}

static inline bool LiquidCaptureCPU_UnprojectNDC(Matrix inverseProjection,
                                                 Vector3 ndc, Vector3 *outView)
{
    if (!outView)
        return false;
    Vector4 point = LiquidCaptureCPU_Transform4(inverseProjection,
                                                (Vector4){ndc.x, ndc.y, ndc.z, 1.0f});
    if (!isfinite(point.w) || fabsf(point.w) <= 1e-20f)
        return false;
    float invW = 1.0f / point.w;
    *outView = (Vector3){point.x * invW, point.y * invW, point.z * invW};
    return isfinite(outView->x) && isfinite(outView->y) && isfinite(outView->z);
}

static inline bool LiquidCaptureCPU_ValidRadii(Vector3 radii)
{
    return isfinite(radii.x) && isfinite(radii.y) && isfinite(radii.z) &&
           radii.x > 0.0f && radii.y > 0.0f && radii.z > 0.0f;
}

/* Fast incremental AABB projection using precomputed viewProj = projection * view:
 * evaluates the 8 clip-space corners via c +/- dx +/- dy +/- dz (1 mat4*vec4
 * instead of 16) and culls boxes strictly outside the [-1, 1] NDC Z clip range
 * (fixing orthographic behind-camera leaks as well as far-plane overdraw). */
static inline bool LiquidCaptureCPU_ProjectBoundsVP(Vector3 center, Vector3 radii,
                                                    Matrix viewProj, Vector4 *outBounds)
{
    if (!outBounds || !LiquidCaptureCPU_ValidRadii(radii) ||
        !isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z))
        return false;

    Vector4 c0 = LiquidCaptureCPU_Transform4(viewProj,
                                             (Vector4){center.x, center.y, center.z, 1.0f});
    Vector4 dx = {viewProj.m0 * radii.x, viewProj.m1 * radii.x,
                  viewProj.m2 * radii.x, viewProj.m3 * radii.x};
    Vector4 dy = {viewProj.m4 * radii.y, viewProj.m5 * radii.y,
                  viewProj.m6 * radii.y, viewProj.m7 * radii.y};
    Vector4 dz = {viewProj.m8 * radii.z, viewProj.m9 * radii.z,
                  viewProj.m10 * radii.z, viewProj.m11 * radii.z};

    float minX = 1e30f, minY = 1e30f, minZ = 1e30f;
    float maxX = -1e30f, maxY = -1e30f, maxZ = -1e30f;
    bool behindEye = false, inFrontOfEye = false;

    for (int sx = -1; sx <= 1; sx += 2)
    {
        float fx = (float)sx;
        Vector4 px = {c0.x + fx * dx.x, c0.y + fx * dx.y,
                      c0.z + fx * dx.z, c0.w + fx * dx.w};
        for (int sy = -1; sy <= 1; sy += 2)
        {
            float fy = (float)sy;
            Vector4 pxy = {px.x + fy * dy.x, px.y + fy * dy.y,
                           px.z + fy * dy.z, px.w + fy * dy.w};
            for (int sz = -1; sz <= 1; sz += 2)
            {
                float fz = (float)sz;
                float xw = pxy.x + fz * dz.x;
                float yw = pxy.y + fz * dz.y;
                float zw = pxy.z + fz * dz.z;
                float w = pxy.w + fz * dz.w;
                if (!isfinite(xw) || !isfinite(yw) || !isfinite(zw) || !isfinite(w))
                    return false;
                if (w <= 1e-6f)
                {
                    behindEye = true;
                    continue;
                }
                inFrontOfEye = true;
                float invW = 1.0f / w;
                float x = xw * invW;
                float y = yw * invW;
                float z = zw * invW;
                if (x < minX)
                    minX = x;
                if (x > maxX)
                    maxX = x;
                if (y < minY)
                    minY = y;
                if (y > maxY)
                    maxY = y;
                if (z < minZ)
                    minZ = z;
                if (z > maxZ)
                    maxZ = z;
            }
        }
    }

    if (!inFrontOfEye)
        return false;
    /* Perspective projection is unbounded across the eye plane. Clipping the
     * centre billboard or projecting only its front corners can lose visible
     * ellipsoid roots, so rasterize the complete viewport in this rare case. */
    if (behindEye)
    {
        *outBounds = (Vector4){-1.0f, -1.0f, 1.0f, 1.0f};
        return true;
    }
    if (maxX < -1.0f || minX > 1.0f ||
        maxY < -1.0f || minY > 1.0f ||
        maxZ < -1.0f || minZ > 1.0f)
        return false;
    /* Linear-fractional extrema over this positive-w world AABB occur at its
     * corners. The enclosed ellipsoid therefore cannot project outside it. */
    *outBounds = (Vector4){fmaxf(-1.0f, minX - 1e-6f), fmaxf(-1.0f, minY - 1e-6f),
                           fminf(1.0f, maxX + 1e-6f), fminf(1.0f, maxY + 1e-6f)};
    return outBounds->z > outBounds->x && outBounds->w > outBounds->y;
}

static inline bool LiquidCaptureCPU_ProjectBounds(Vector3 center, Vector3 radii,
                                                  Matrix view, Matrix projection,
                                                  Vector4 *outBounds)
{
    Matrix viewProj = LiquidCaptureCPU_MulMat4(projection, view);
    return LiquidCaptureCPU_ProjectBoundsVP(center, radii, viewProj, outBounds);
}

static inline bool LiquidCaptureCPU_RayEllipsoid(Vector3 origin, Vector3 direction,
                                                 Vector3 center, Vector3 radii,
                                                 float *nearRoot, float *farRoot)
{
    if (!nearRoot || !farRoot || !LiquidCaptureCPU_ValidRadii(radii))
        return false;
    float invRx = 1.0f / radii.x;
    float invRy = 1.0f / radii.y;
    float invRz = 1.0f / radii.z;
    Vector3 o = {(origin.x - center.x) * invRx,
                 (origin.y - center.y) * invRy,
                 (origin.z - center.z) * invRz};
    Vector3 d = {direction.x * invRx, direction.y * invRy, direction.z * invRz};
    float a = d.x * d.x + d.y * d.y + d.z * d.z;
    if (!isfinite(a) || a <= 1e-20f)
        return false;
    float invA = 1.0f / a;
    float closest = -(o.x * d.x + o.y * d.y + o.z * d.z) * invA;
    Vector3 residual = {o.x + d.x * closest, o.y + d.y * closest, o.z + d.z * closest};
    float chordMetric = 1.0f - (residual.x * residual.x + residual.y * residual.y + residual.z * residual.z);
    if (!isfinite(chordMetric) || chordMetric < 0.0f)
        return false;
    float halfChord = sqrtf(chordMetric * invA);
    *nearRoot = closest - halfChord;
    *farRoot = closest + halfChord;
    return isfinite(*nearRoot) && isfinite(*farRoot);
}

#endif