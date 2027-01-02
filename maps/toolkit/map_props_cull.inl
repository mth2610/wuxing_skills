// Shared CPU-side view-frustum culling for map props and water.
// #include'd once from map_props.c (before map_props_rocks.inl) — not a
// standalone translation unit.
//
// IMPORTANT: the view matrix must come from rlGetMatrixTransform(), not
// rlGetMatrixModelview(). Under rlvk the camera is baked into the software
// vertex transform, so rlGetMatrixModelview() is IDENTITY inside BeginMode3D
// and a frustum built from it culls against a camera at the origin — every
// object fails the test (see ENGINE_LANDMINES.md §28).

#include <float.h>

#if defined(__ARM_NEON) || defined(__aarch64__)
#include <arm_neon.h>
#define MAP_CULL_USE_NEON 1
#elif defined(__SSE__)
#include <xmmintrin.h>
#define MAP_CULL_USE_SSE 1
#endif

typedef struct
{
    float p[6][4];                      // AoS planes: inside when a*x + b*y + c*z + d >= 0
    float nx[8], ny[8], nz[8], d[8];    // SoA padded [0..5, 0, 1] for branchless 4-wide SIMD
    float absNx[8], absNy[8], absNz[8]; // |n| precomputed once per camera pass for AABB tests
} MapPropViewFrustum;

static Matrix s_cachedFrustumT = {0};
static Matrix s_cachedFrustumP = {0};
static MapPropViewFrustum s_cachedFrustum = {0};
static bool s_cachedFrustumValid = false;
static bool s_cachedFrustumResult = false;

static bool MapProp_BuildViewFrustum(MapPropViewFrustum *out)
{
    if (!out)
        return false;

    const Matrix T = rlGetMatrixTransform();  // camera view, raylib row-vector order
    const Matrix P = rlGetMatrixProjection(); // projection (raylib named matrix fields)

    if (s_cachedFrustumValid &&
        memcmp(&T, &s_cachedFrustumT, sizeof(Matrix)) == 0 &&
        memcmp(&P, &s_cachedFrustumP, sizeof(Matrix)) == 0)
    {
        if (s_cachedFrustumResult)
            *out = s_cachedFrustum;
        return s_cachedFrustumResult;
    }

    s_cachedFrustumT = T;
    s_cachedFrustumP = P;
    s_cachedFrustumValid = true;

    // No camera transform (called outside BeginMode3D, or a camera at the origin
    // looking down -Z): the frustum would be meaningless, so draw everything.
    // Check translation first so active cameras short-circuit on the first compare.
    if (T.m12 == 0.0f && T.m13 == 0.0f && T.m14 == 0.0f &&
        T.m0 == 1.0f && T.m5 == 1.0f && T.m10 == 1.0f && T.m15 == 1.0f &&
        T.m1 == 0.0f && T.m2 == 0.0f && T.m3 == 0.0f && T.m4 == 0.0f &&
        T.m6 == 0.0f && T.m7 == 0.0f && T.m8 == 0.0f && T.m9 == 0.0f &&
        T.m11 == 0.0f)
    {
        s_cachedFrustumResult = false;
        return false;
    }

    // Matrix fields are declared m0,m4,m8,m12,m1,... in raylib, not
    // m0,m1,m2,m3,... . Read named fields, never pointer-walk a struct.
    // An explicitly transposed custom backend may opt into its legacy layout.
#if defined(MAP_CULL_TRANSPOSED_PROJECTION) && MAP_CULL_TRANSPOSED_PROJECTION
    const float p[4][4] = {{P.m0,P.m1,P.m2,P.m3}, {P.m4,P.m5,P.m6,P.m7},
                           {P.m8,P.m9,P.m10,P.m11}, {P.m12,P.m13,P.m14,P.m15}};
#else
    const float p[4][4] = {{P.m0,P.m4,P.m8,P.m12}, {P.m1,P.m5,P.m9,P.m13},
                           {P.m2,P.m6,P.m10,P.m14}, {P.m3,P.m7,P.m11,P.m15}};
#endif
    const float Tx[4] = {T.m0, T.m4, T.m8, T.m12};
    const float Ty[4] = {T.m1, T.m5, T.m9, T.m13};
    const float Tz[4] = {T.m2, T.m6, T.m10, T.m14};
    const float Tw[4] = {T.m3, T.m7, T.m11, T.m15};

    float clipPlane[4][4];
    for (int r = 0; r < 4; r++)
    {
        const float rx = p[r][0], ry = p[r][1], rz = p[r][2], rw = p[r][3];
        clipPlane[r][0] = rx * Tx[0] + ry * Ty[0] + rz * Tz[0] + rw * Tw[0];
        clipPlane[r][1] = rx * Tx[1] + ry * Ty[1] + rz * Tz[1] + rw * Tw[1];
        clipPlane[r][2] = rx * Tx[2] + ry * Ty[2] + rz * Tz[2] + rw * Tw[2];
        clipPlane[r][3] = rx * Tx[3] + ry * Ty[3] + rz * Tz[3] + rw * Tw[3];
    }

    MapPropViewFrustum tmp = {0};
    for (int i = 0; i < 6; i++)
    {
        const int axis = i >> 1;                          // 0=x 1=y 2=z
        const float sign = ((i & 1) == 0) ? 1.0f : -1.0f; // w + / - clip
        const float a = clipPlane[3][0] + sign * clipPlane[axis][0];
        const float b = clipPlane[3][1] + sign * clipPlane[axis][1];
        const float c = clipPlane[3][2] + sign * clipPlane[axis][2];
        const float d = clipPlane[3][3] + sign * clipPlane[axis][3];
        const float lenSq = a * a + b * b + c * c;
        if (!(lenSq > 1e-12f) || !isfinite(lenSq) || !isfinite(d))
        {
            s_cachedFrustumResult = false;
            return false; // unset/NaN/Inf matrices: caller draws everything
        }
        const float inv = 1.0f / sqrtf(lenSq);
        const float na = a * inv;
        const float nb = b * inv;
        const float nc = c * inv;
        const float nd = d * inv;
        if (!isfinite(nd)) { s_cachedFrustumResult = false; return false; }

        tmp.p[i][0] = na;
        tmp.p[i][1] = nb;
        tmp.p[i][2] = nc;
        tmp.p[i][3] = nd;

        tmp.nx[i] = na;
        tmp.ny[i] = nb;
        tmp.nz[i] = nc;
        tmp.d[i] = nd;

        tmp.absNx[i] = fabsf(na);
        tmp.absNy[i] = fabsf(nb);
        tmp.absNz[i] = fabsf(nc);
    }

    // Pad lanes 6..7 with duplicates of planes 0..1 so 2x4-wide SIMD stays exact.
    for (int k = 0; k < 2; k++)
    {
        tmp.nx[6 + k] = tmp.nx[k];
        tmp.ny[6 + k] = tmp.ny[k];
        tmp.nz[6 + k] = tmp.nz[k];
        tmp.d[6 + k] = tmp.d[k];
        tmp.absNx[6 + k] = tmp.absNx[k];
        tmp.absNy[6 + k] = tmp.absNy[k];
        tmp.absNz[6 + k] = tmp.absNz[k];
    }

    s_cachedFrustum = tmp;
    s_cachedFrustumResult = true;
    *out = tmp;
    return true;
}

// Extract planes from the exact world-space MVP uploaded by the caster.
// This matrix is already combined, independent of current rlgl view state.
static MapPropViewFrustum Nature_CasterFrustum(Matrix lightVP)
{
    const float rows[4][4] = {
        {lightVP.m0, lightVP.m4, lightVP.m8, lightVP.m12},
        {lightVP.m1, lightVP.m5, lightVP.m9, lightVP.m13},
        {lightVP.m2, lightVP.m6, lightVP.m10, lightVP.m14},
        {lightVP.m3, lightVP.m7, lightVP.m11, lightVP.m15},
    };
    MapPropViewFrustum frustum = {0};
    for (int i = 0; i < 8; i++)
    {
        const float *row = rows[(i % 6) / 2];
        const float sign = (i % 2 == 0) ? 1.0f : -1.0f;
        const float x = rows[3][0] + sign * row[0];
        const float y = rows[3][1] + sign * row[1];
        const float z = rows[3][2] + sign * row[2];
        const float d = rows[3][3] + sign * row[3];
        const float len = sqrtf(x * x + y * y + z * z);
        if (!(len > 0.0f) || !isfinite(len) || !isfinite(d))
            return (MapPropViewFrustum){0};
        frustum.nx[i] = x / len;
        frustum.ny[i] = y / len;
        frustum.nz[i] = z / len;
        frustum.d[i] = d / len;
        frustum.absNx[i] = fabsf(frustum.nx[i]);
        frustum.absNy[i] = fabsf(frustum.ny[i]);
        frustum.absNz[i] = fabsf(frustum.nz[i]);
    }
    return frustum;
}

// Conservative sphere test: cull only when the whole sphere is outside a plane.
// Evaluates all 6 planes branchlessly via 4-wide SIMD (NEON/SSE) to avoid
// branch mispredictions across scattered prop arrays. NaN inputs are never culled.
static inline bool MapProp_FrustumCullsSphere(const MapPropViewFrustum *f, Vector3 c, float radius)
{
    if (!f || !(radius >= 0.0f) || !isfinite(radius) ||
        !isfinite(c.x) || !isfinite(c.y) || !isfinite(c.z)) return false;
#if defined(MAP_CULL_USE_NEON)
    const float32x4_t cx = vdupq_n_f32(c.x);
    const float32x4_t cy = vdupq_n_f32(c.y);
    const float32x4_t cz = vdupq_n_f32(c.z);
    const float32x4_t negR = vdupq_n_f32(-radius);

    float32x4_t d0 = vld1q_f32(f->d);
    d0 = vmlaq_f32(d0, vld1q_f32(f->nx), cx);
    d0 = vmlaq_f32(d0, vld1q_f32(f->ny), cy);
    d0 = vmlaq_f32(d0, vld1q_f32(f->nz), cz);

    float32x4_t d1 = vld1q_f32(f->d + 4);
    d1 = vmlaq_f32(d1, vld1q_f32(f->nx + 4), cx);
    d1 = vmlaq_f32(d1, vld1q_f32(f->ny + 4), cy);
    d1 = vmlaq_f32(d1, vld1q_f32(f->nz + 4), cz);

    const uint32x4_t mask = vorrq_u32(vcltq_f32(d0, negR), vcltq_f32(d1, negR));
#if defined(__aarch64__)
    return vmaxvq_u32(mask) != 0u;
#else
    const uint64x2_t m64 = vreinterpretq_u64_u32(mask);
    return (vgetq_lane_u64(m64, 0) | vgetq_lane_u64(m64, 1)) != 0ull;
#endif
#elif defined(MAP_CULL_USE_SSE)
    const __m128 cx = _mm_set1_ps(c.x);
    const __m128 cy = _mm_set1_ps(c.y);
    const __m128 cz = _mm_set1_ps(c.z);
    const __m128 negR = _mm_set1_ps(-radius);

    const __m128 d0 = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(f->nx), cx), _mm_mul_ps(_mm_loadu_ps(f->ny), cy)),
        _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(f->nz), cz), _mm_loadu_ps(f->d)));

    const __m128 d1 = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(f->nx + 4), cx), _mm_mul_ps(_mm_loadu_ps(f->ny + 4), cy)),
        _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(f->nz + 4), cz), _mm_loadu_ps(f->d + 4)));

    const __m128 mask = _mm_or_ps(_mm_cmplt_ps(d0, negR), _mm_cmplt_ps(d1, negR));
    return _mm_movemask_ps(mask) != 0;
#else
    const float negR = -radius;
    for (int i = 0; i < 6; i++)
    {
        const float dist = f->nx[i] * c.x + f->ny[i] * c.y + f->nz[i] * c.z + f->d[i];
        if (dist < negR) return true;
    }
    return false;
#endif
}

// Conservative AABB test (center + positive halfExtents): much tighter than a
// bounding sphere for flat ground/meadow chunks and tall cliffs under an
// isometric 35-deg camera.
static inline bool MapProp_FrustumCullsAABB(const MapPropViewFrustum *f, Vector3 center, Vector3 halfExtents)
{
    if (!f || !(halfExtents.x >= 0.0f) || !(halfExtents.y >= 0.0f) || !(halfExtents.z >= 0.0f) ||
        !isfinite(halfExtents.x) || !isfinite(halfExtents.y) || !isfinite(halfExtents.z) ||
        !isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z)) return false;
#if defined(MAP_CULL_USE_NEON)
    const float32x4_t cx = vdupq_n_f32(center.x);
    const float32x4_t cy = vdupq_n_f32(center.y);
    const float32x4_t cz = vdupq_n_f32(center.z);
    const float32x4_t hx = vdupq_n_f32(halfExtents.x);
    const float32x4_t hy = vdupq_n_f32(halfExtents.y);
    const float32x4_t hz = vdupq_n_f32(halfExtents.z);
    const float32x4_t zero = vdupq_n_f32(0.0f);

    float32x4_t d0 = vld1q_f32(f->d);
    d0 = vmlaq_f32(d0, vld1q_f32(f->nx), cx);
    d0 = vmlaq_f32(d0, vld1q_f32(f->ny), cy);
    d0 = vmlaq_f32(d0, vld1q_f32(f->nz), cz);
    d0 = vmlaq_f32(d0, vld1q_f32(f->absNx), hx);
    d0 = vmlaq_f32(d0, vld1q_f32(f->absNy), hy);
    d0 = vmlaq_f32(d0, vld1q_f32(f->absNz), hz);

    float32x4_t d1 = vld1q_f32(f->d + 4);
    d1 = vmlaq_f32(d1, vld1q_f32(f->nx + 4), cx);
    d1 = vmlaq_f32(d1, vld1q_f32(f->ny + 4), cy);
    d1 = vmlaq_f32(d1, vld1q_f32(f->nz + 4), cz);
    d1 = vmlaq_f32(d1, vld1q_f32(f->absNx + 4), hx);
    d1 = vmlaq_f32(d1, vld1q_f32(f->absNy + 4), hy);
    d1 = vmlaq_f32(d1, vld1q_f32(f->absNz + 4), hz);

    const uint32x4_t mask = vorrq_u32(vcltq_f32(d0, zero), vcltq_f32(d1, zero));
#if defined(__aarch64__)
    return vmaxvq_u32(mask) != 0u;
#else
    const uint64x2_t m64 = vreinterpretq_u64_u32(mask);
    return (vgetq_lane_u64(m64, 0) | vgetq_lane_u64(m64, 1)) != 0ull;
#endif
#elif defined(MAP_CULL_USE_SSE)
    const __m128 cx = _mm_set1_ps(center.x);
    const __m128 cy = _mm_set1_ps(center.y);
    const __m128 cz = _mm_set1_ps(center.z);
    const __m128 hx = _mm_set1_ps(halfExtents.x);
    const __m128 hy = _mm_set1_ps(halfExtents.y);
    const __m128 hz = _mm_set1_ps(halfExtents.z);
    const __m128 zero = _mm_setzero_ps();

    const __m128 dist0 = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(f->nx), cx), _mm_mul_ps(_mm_loadu_ps(f->ny), cy)),
        _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(f->nz), cz), _mm_loadu_ps(f->d)));
    const __m128 r0 = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(f->absNx), hx), _mm_mul_ps(_mm_loadu_ps(f->absNy), hy)),
        _mm_mul_ps(_mm_loadu_ps(f->absNz), hz));

    const __m128 dist1 = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(f->nx + 4), cx), _mm_mul_ps(_mm_loadu_ps(f->ny + 4), cy)),
        _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(f->nz + 4), cz), _mm_loadu_ps(f->d + 4)));
    const __m128 r1 = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(f->absNx + 4), hx), _mm_mul_ps(_mm_loadu_ps(f->absNy + 4), hy)),
        _mm_mul_ps(_mm_loadu_ps(f->absNz + 4), hz));

    const __m128 mask = _mm_or_ps(
        _mm_cmplt_ps(_mm_add_ps(dist0, r0), zero),
        _mm_cmplt_ps(_mm_add_ps(dist1, r1), zero));
    return _mm_movemask_ps(mask) != 0;
#else
    for (int i = 0; i < 6; i++)
    {
        const float dist = f->nx[i] * center.x + f->ny[i] * center.y + f->nz[i] * center.z + f->d[i];
        const float effR = f->absNx[i] * halfExtents.x + f->absNy[i] * halfExtents.y + f->absNz[i] * halfExtents.z;
        if (dist + effR < 0.0f) return true;
    }
    return false;
#endif
}

// Apply a world-space offset and bound dynamic displacement before the
// light-plane test. An invalid extent keeps the caster conservatively.
static bool Nature_CasterCullsBox(const MapPropViewFrustum *f, BoundingBox bounds,
                                  Vector3 offset, float padXZ, float padBelow, float padAbove)
{
    const Vector3 halfMin = Vector3Scale(bounds.min, 0.5f);
    const Vector3 halfMax = Vector3Scale(bounds.max, 0.5f);
    Vector3 center = Vector3Add(Vector3Add(halfMin, halfMax), offset);
    center.y += (padAbove - padBelow) * 0.5f;
    Vector3 extents = Vector3Subtract(halfMax, halfMin);
    const float scale = fmaxf(
        fmaxf(fmaxf(fabsf(center.x), fabsf(center.y)), fabsf(center.z)),
        fmaxf(fmaxf(fabsf(offset.x), fabsf(offset.y)), fabsf(offset.z)));
    const float epsilon = 0.01f + 8.0f * FLT_EPSILON * scale;
    extents.x += padXZ + epsilon;
    extents.y += (padBelow + padAbove) * 0.5f + epsilon;
    extents.z += padXZ + epsilon;
    return MapProp_FrustumCullsAABB(f, center, extents);
}

// Bounding AABB (center + halfExtents) and tight enclosing sphere of a mesh in model space.
// Any output pointer may be NULL. Ignores non-finite vertices so corrupt geometry cannot poison bounds.
static void MapProp_MeshBoundsAABB(const Mesh *mesh, Vector3 *outCenter, Vector3 *outHalfExtents, float *outRadius)
{
    if (outCenter)
        *outCenter = (Vector3){0};
    if (outHalfExtents)
        *outHalfExtents = (Vector3){0};
    if (outRadius)
        *outRadius = 0.0f;
    if (!mesh || !mesh->vertices || mesh->vertexCount < 1)
        return;

    const float *restrict v = mesh->vertices;
    const int count = mesh->vertexCount;
    float minX = FLT_MAX, maxX = -FLT_MAX;
    float minY = FLT_MAX, maxY = -FLT_MAX;
    float minZ = FLT_MAX, maxZ = -FLT_MAX;
    bool have = false;

    for (int i = 0; i < count; i++, v += 3)
    {
        const float x = v[0], y = v[1], z = v[2];
        if (!isfinite(x) || !isfinite(y) || !isfinite(z))
            continue;
        have = true;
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
    if (!have)
        return;

    const float cx = minX * 0.5f + maxX * 0.5f;
    const float cy = minY * 0.5f + maxY * 0.5f;
    const float cz = minZ * 0.5f + maxZ * 0.5f;
    if (outCenter)
        *outCenter = (Vector3){cx, cy, cz};
    if (outHalfExtents)
        *outHalfExtents = (Vector3){maxX * 0.5f - minX * 0.5f, maxY * 0.5f - minY * 0.5f, maxZ * 0.5f - minZ * 0.5f};

    if (outRadius)
    {
        float rSq = 0.0f;
        v = mesh->vertices;
        for (int i = 0; i < count; i++, v += 3)
        {
            const float x = v[0], y = v[1], z = v[2];
            if (!isfinite(x) || !isfinite(y) || !isfinite(z))
                continue;
            const float dx = x - cx;
            const float dy = y - cy;
            const float dz = z - cz;
            const float d = dx * dx + dy * dy + dz * dz;
            if (d > rSq)
                rSq = d;
        }
        *outRadius = sqrtf(rSq);
    }
}

// Bounding sphere of a mesh in model space: the AABB centre and the farthest
// vertex from it, so the sphere encloses every vertex by construction.
static void MapProp_MeshBounds(const Mesh *mesh, Vector3 *outCenter, float *outRadius)
{
    if (!outCenter || !outRadius)
        return;
    MapProp_MeshBoundsAABB(mesh, outCenter, NULL, outRadius);
}

static bool Nature_BuildCasterMeshBounds(const Model *model, BoundingBox *out)
{
    if (!model || !model->meshes || model->meshCount <= 0)
        return false;

    BoundingBox bounds = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    for (int i = 0; i < model->meshCount; i++)
    {
        const Mesh *mesh = &model->meshes[i];
        if (!mesh->vertices || mesh->vertexCount <= 0)
            return false;
        for (int v = 0; v < mesh->vertexCount; v++)
        {
            const float *point = mesh->vertices + (size_t)v * 3u;
            const Vector3 p = {point[0], point[1], point[2]};
            if (!isfinite(p.x) || !isfinite(p.y) || !isfinite(p.z))
                return false;
            bounds.min = Vector3Min(bounds.min, p);
            bounds.max = Vector3Max(bounds.max, p);
        }
    }
    *out = bounds;
    return true;
}

// Tight conservative bounding sphere of a whole Model (all meshes) in model space.
// Computes the exact vertex AABB center and farthest vertex distance across all meshes,
// avoiding the ~1.73x AABB-diagonal over-inflation that causes off-screen mobile draws.
static void MapProp_ModelBoundsBox(const Model *model, Vector3 *outCenter,
                                   Vector3 *outHalfExtents, float *outRadius)
{
    if (outHalfExtents) *outHalfExtents = (Vector3){0};
    if (!outCenter || !outRadius)
        return;
    *outRadius = 0.0f;
    *outCenter = (Vector3){0};
    if (!model || !model->meshes || model->meshCount < 1)
        return;

    float minX = FLT_MAX, maxX = -FLT_MAX;
    float minY = FLT_MAX, maxY = -FLT_MAX;
    float minZ = FLT_MAX, maxZ = -FLT_MAX;
    bool have = false;

    for (int m = 0; m < model->meshCount; m++)
    {
        const Mesh *mesh = &model->meshes[m];
        if (!mesh->vertices || mesh->vertexCount < 1)
            continue;
        const float *restrict v = mesh->vertices;
        const int count = mesh->vertexCount;
        for (int i = 0; i < count; i++, v += 3)
        {
            const float x = v[0], y = v[1], z = v[2];
            if (!isfinite(x) || !isfinite(y) || !isfinite(z))
                continue;
            have = true;
            if (x < minX) minX = x;
            if (x > maxX) maxX = x;
            if (y < minY) minY = y;
            if (y > maxY) maxY = y;
            if (z < minZ) minZ = z;
            if (z > maxZ) maxZ = z;
        }
    }
    if (!have)
        return;

    const float cx = minX * 0.5f + maxX * 0.5f;
    const float cy = minY * 0.5f + maxY * 0.5f;
    const float cz = minZ * 0.5f + maxZ * 0.5f;
    if (outHalfExtents)
        *outHalfExtents = (Vector3){(maxX - minX) * 0.5f, (maxY - minY) * 0.5f, (maxZ - minZ) * 0.5f};
    float rSq = 0.0f;

    for (int m = 0; m < model->meshCount; m++)
    {
        const Mesh *mesh = &model->meshes[m];
        if (!mesh->vertices || mesh->vertexCount < 1)
            continue;
        const float *restrict v = mesh->vertices;
        const int count = mesh->vertexCount;
        for (int i = 0; i < count; i++, v += 3)
        {
            const float x = v[0], y = v[1], z = v[2];
            if (!isfinite(x) || !isfinite(y) || !isfinite(z))
                continue;
            const float dx = x - cx;
            const float dy = y - cy;
            const float dz = z - cz;
            const float d = dx * dx + dy * dy + dz * dz;
            if (d > rSq)
                rSq = d;
        }
    }

    *outCenter = (Vector3){cx, cy, cz};
    *outRadius = sqrtf(rSq);
}

static void MapProp_ModelBounds(const Model *model, Vector3 *outCenter, float *outRadius)
{
    MapProp_ModelBoundsBox(model, outCenter, NULL, outRadius);
}

bool MapProp_IsBoxVisible(BoundingBox bounds)
{
    MapPropViewFrustum frustum;
    if (!MapProp_BuildViewFrustum(&frustum)) return true;
    Vector3 center = Vector3Scale(Vector3Add(bounds.min, bounds.max), 0.5f);
    Vector3 extent = Vector3Scale(Vector3Subtract(bounds.max, bounds.min), 0.5f);
    return !MapProp_FrustumCullsAABB(&frustum, center, extent);
}

bool MapProp_IsBoxInLight(BoundingBox bounds, Matrix lightVP)
{
    const MapPropViewFrustum frustum = Nature_CasterFrustum(lightVP);
    return !Nature_CasterCullsBox(&frustum, bounds, (Vector3){0}, 0.0f, 0.0f, 0.0f);
}

void MapProp_AddSolidCollider(MapSolidColliderSet *set, float x, float z,
                              float rx, float rz, float top, bool round)
{
    if (!set || !set->items || rx <= 0.0f || rz <= 0.0f || set->count >= set->capacity)
        return;
    set->items[set->count++] = (MapSolidCollider){x, z, rx, rz, top, round};
}

void MapProp_ResolveSolidCollisions(const MapSolidColliderSet *set,
                                    Vector3 *pos, float agentRadius, float stepHeight,
                                    float *inOutGroundY,
                                    float (*sampleGroundY)(float x, float z, void *ctx), void *ctx)
{
    if (!set || !set->items || set->count <= 0 || !pos) return;
    const float radius = fmaxf(0.0f, agentRadius);
    const float step = fmaxf(0.0f, stepHeight);
    for (int i = 0; i < set->count; ++i) {
        const MapSolidCollider *solid = &set->items[i];
        if (pos->y >= solid->top - 0.025f) continue;
        const float dx = pos->x - solid->x;
        const float dz = pos->z - solid->z;
        if (solid->round) {
            const float limit = solid->rx + radius;
            const float distance = sqrtf(dx * dx + dz * dz);
            if (distance >= limit) continue;
            if (distance > 0.0001f) {
                pos->x = solid->x + limit * dx / distance;
                pos->z = solid->z + limit * dz / distance;
            } else {
                pos->x = solid->x + limit;
            }
        } else {
            const float overlapX = solid->rx + radius - fabsf(dx);
            const float overlapZ = solid->rz + radius - fabsf(dz);
            if (overlapX <= 0.0f || overlapZ <= 0.0f) continue;
            if (inOutGroundY && sampleGroundY &&
                solid->top - sampleGroundY(pos->x, pos->z, ctx) <= step) {
                *inOutGroundY = fmaxf(*inOutGroundY, solid->top);
                continue;
            }
            if (overlapX < overlapZ) pos->x += (dx >= 0.0f) ? overlapX : -overlapX;
            else pos->z += (dz >= 0.0f) ? overlapZ : -overlapZ;
        }
    }
}
