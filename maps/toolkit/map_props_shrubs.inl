// Procedural 3D Biome Small Shrubs & Xerophytic Scrub System (GPU-Instanced, 100% Opaque Early-Z)
// Included into map_props.c — not a standalone compilation unit.

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <string.h>
#include <limits.h>

typedef struct
{
    Vector3 *pos;
    Vector3 *norm;
    Vector2 *uv;
    unsigned char *col;
    int count;
    int cap;
    bool failed; // Never upload a silently truncated botanical mesh.
} ShrubMeshBuilder;

static void ShrubBuilder_Free(ShrubMeshBuilder *b)
{
    if (!b)
        return;
    if (b->pos)
        MemFree(b->pos);
    if (b->norm)
        MemFree(b->norm);
    if (b->uv)
        MemFree(b->uv);
    if (b->col)
        MemFree(b->col);
    *b = (ShrubMeshBuilder){0};
}

static bool ShrubBuilder_Init(ShrubMeshBuilder *b, int maxVerts)
{
    if (!b || maxVerts <= 0 || (size_t)maxVerts > UINT_MAX / sizeof(Vector3))
        return false;
    *b = (ShrubMeshBuilder){0};
    b->pos = (Vector3 *)MemAlloc((unsigned int)maxVerts * (unsigned int)sizeof(Vector3));
    b->norm = (Vector3 *)MemAlloc((unsigned int)maxVerts * (unsigned int)sizeof(Vector3));
    b->uv = (Vector2 *)MemAlloc((unsigned int)maxVerts * (unsigned int)sizeof(Vector2));
    b->col = (unsigned char *)MemAlloc((unsigned int)maxVerts * 4u);
    if (!b->pos || !b->norm || !b->uv || !b->col)
    {
        ShrubBuilder_Free(b);
        return false;
    }
    b->count = 0;
    b->cap = maxVerts;
    return true;
}

static void ShrubBuilder_PushTri(ShrubMeshBuilder *b,
                                 Vector3 p0, Vector3 n0, Vector2 uv0, Color c0,
                                 Vector3 p1, Vector3 n1, Vector2 uv1, Color c1,
                                 Vector3 p2, Vector3 n2, Vector2 uv2, Color c2)
{
    if (!b || b->failed)
        return;
    if (b->count > INT_MAX - 3)
    {
        b->failed = true;
        return;
    }
    if (b->count + 3 > b->cap)
    {
        const size_t maxCap = UINT_MAX / sizeof(Vector3) < INT_MAX
                                  ? UINT_MAX / sizeof(Vector3) : INT_MAX;
        if ((size_t)b->count + 3u > maxCap)
        {
            b->failed = true;
            return;
        }
        size_t grown = b->cap > 0 ? (size_t)b->cap * 2u : 2048u;
        if (grown > maxCap) grown = maxCap;
        if (grown < (size_t)b->count + 3u) grown = (size_t)b->count + 3u;
        const int newCap = (int)grown;
        Vector3 *np = (Vector3 *)MemRealloc(b->pos, (unsigned int)newCap * (unsigned int)sizeof(Vector3));
        if (np)
            b->pos = np;
        Vector3 *nn = (Vector3 *)MemRealloc(b->norm, (unsigned int)newCap * (unsigned int)sizeof(Vector3));
        if (nn)
            b->norm = nn;
        Vector2 *nu = (Vector2 *)MemRealloc(b->uv, (unsigned int)newCap * (unsigned int)sizeof(Vector2));
        if (nu)
            b->uv = nu;
        unsigned char *nc = (unsigned char *)MemRealloc(b->col, (unsigned int)newCap * 4u);
        if (nc)
            b->col = nc;
        if (!np || !nn || !nu || !nc)
        {
            b->failed = true;
            return;
        }
        b->cap = newCap;
    }
    const int i0 = b->count;
    const int i1 = i0 + 1;
    const int i2 = i0 + 2;
    b->count = i0 + 3;

    b->pos[i0] = p0;
    b->norm[i0] = n0;
    b->uv[i0] = uv0;
    b->pos[i1] = p1;
    b->norm[i1] = n1;
    b->uv[i1] = uv1;
    b->pos[i2] = p2;
    b->norm[i2] = n2;
    b->uv[i2] = uv2;

    unsigned char *restrict col = b->col + (size_t)i0 * 4u;
    col[0] = c0.r;
    col[1] = c0.g;
    col[2] = c0.b;
    col[3] = c0.a;
    col[4] = c1.r;
    col[5] = c1.g;
    col[6] = c1.b;
    col[7] = c1.a;
    col[8] = c2.r;
    col[9] = c2.g;
    col[10] = c2.b;
    col[11] = c2.a;
}

static inline int Shrub_FastQuantize(float v, float scale)
{
    const float s = v * scale;
    return (int)(s >= 0.0f ? (s + 0.5f) : (s - 0.5f));
}

static inline unsigned int Shrub_HashVertKey(Vector3 p, Vector3 n, Vector2 uv, const unsigned char c[4])
{
    unsigned int h = 2166136261u;
    h = (h ^ (unsigned int)Shrub_FastQuantize(p.x, 2000.0f)) * 16777619u;
    h = (h ^ (unsigned int)Shrub_FastQuantize(p.y, 2000.0f)) * 16777619u;
    h = (h ^ (unsigned int)Shrub_FastQuantize(p.z, 2000.0f)) * 16777619u;
    h = (h ^ (unsigned int)Shrub_FastQuantize(n.x, 250.0f)) * 16777619u;
    h = (h ^ (unsigned int)Shrub_FastQuantize(n.y, 250.0f)) * 16777619u;
    h = (h ^ (unsigned int)Shrub_FastQuantize(n.z, 250.0f)) * 16777619u;
    h = (h ^ (unsigned int)Shrub_FastQuantize(uv.x, 500.0f)) * 16777619u;
    h = (h ^ (unsigned int)Shrub_FastQuantize(uv.y, 500.0f)) * 16777619u;
    const unsigned int colPacked = ((unsigned int)c[0]) | ((unsigned int)c[1] << 8u) |
                                   ((unsigned int)c[2] << 16u) | ((unsigned int)c[3] << 24u);
    return (h ^ colPacked) * 16777619u;
}

static inline bool Shrub_VertEqual(const ShrubMeshBuilder *b, int a, int idx,
                                   const float *restrict uPos, const float *restrict uNorm,
                                   const float *restrict uUv, const unsigned char *restrict uCol)
{
    const float epsP = 0.0006f;
    const float epsN = 0.006f;
    const float epsU = 0.003f;
    if (fabsf(b->pos[a].x - uPos[idx * 3 + 0]) > epsP ||
        fabsf(b->pos[a].y - uPos[idx * 3 + 1]) > epsP ||
        fabsf(b->pos[a].z - uPos[idx * 3 + 2]) > epsP)
        return false;
    if (fabsf(b->norm[a].x - uNorm[idx * 3 + 0]) > epsN ||
        fabsf(b->norm[a].y - uNorm[idx * 3 + 1]) > epsN ||
        fabsf(b->norm[a].z - uNorm[idx * 3 + 2]) > epsN)
        return false;
    if (fabsf(b->uv[a].x - uUv[idx * 2 + 0]) > epsU ||
        fabsf(b->uv[a].y - uUv[idx * 2 + 1]) > epsU)
        return false;
    return memcmp(&b->col[a * 4], &uCol[idx * 4], 4u) == 0;
}

// Welds duplicate vertices into a compact indexed uint16 mesh (cuts ~55-65% VS invocations & VBO RAM).
static Mesh ShrubBuilder_ToMesh(ShrubMeshBuilder *b)
{
    Mesh m = {0};
    if (!b || b->failed || b->count < 3 ||
        (size_t)b->count > UINT_MAX / (3u * sizeof(float)))
        return m;

    int hashSize = 1;
    while ((size_t)hashSize < (size_t)b->count * 2u &&
           hashSize <= INT_MAX / 2 && (size_t)hashSize <= UINT_MAX / (2u * sizeof(int)))
        hashSize *= 2;
    if ((size_t)hashSize < (size_t)b->count * 2u)
        return m;
    int *buckets = (int *)MemAlloc((unsigned int)hashSize * (unsigned int)sizeof(int));
    int *next = (int *)MemAlloc((unsigned int)b->count * (unsigned int)sizeof(int));
    float *uPos = (float *)MemAlloc((unsigned int)b->count * 3u * sizeof(float));
    float *uNorm = (float *)MemAlloc((unsigned int)b->count * 3u * sizeof(float));
    float *uUv = (float *)MemAlloc((unsigned int)b->count * 2u * sizeof(float));
    unsigned char *uCol = (unsigned char *)MemAlloc((unsigned int)b->count * 4u);
    unsigned short *indices = (unsigned short *)MemAlloc((unsigned int)b->count * (unsigned int)sizeof(unsigned short));

    bool indexedOk = (buckets && next && uPos && uNorm && uUv && uCol && indices);
    int uniqueCount = 0;
    if (indexedOk)
    {
        memset(buckets, 0xff, (size_t)hashSize * sizeof(int));
        const unsigned int mask = (unsigned int)(hashSize - 1);
        for (int i = 0; i < b->count; i++)
        {
            const unsigned int h = Shrub_HashVertKey(b->pos[i], b->norm[i], b->uv[i], &b->col[i * 4]) & mask;
            int found = -1;
            for (int cur = buckets[h]; cur >= 0; cur = next[cur])
            {
                if (Shrub_VertEqual(b, i, cur, uPos, uNorm, uUv, uCol))
                {
                    found = cur;
                    break;
                }
            }
            if (found < 0)
            {
                if (uniqueCount >= 65530)
                {
                    indexedOk = false;
                    break;
                }
                found = uniqueCount++;
                uPos[found * 3 + 0] = b->pos[i].x;
                uPos[found * 3 + 1] = b->pos[i].y;
                uPos[found * 3 + 2] = b->pos[i].z;
                uNorm[found * 3 + 0] = b->norm[i].x;
                uNorm[found * 3 + 1] = b->norm[i].y;
                uNorm[found * 3 + 2] = b->norm[i].z;
                uUv[found * 2 + 0] = b->uv[i].x;
                uUv[found * 2 + 1] = b->uv[i].y;
                memcpy(&uCol[found * 4], &b->col[i * 4], 4u);
                next[found] = buckets[h];
                buckets[h] = found;
            }
            indices[i] = (unsigned short)found;
        }
    }

    if (buckets)
        MemFree(buckets);
    if (next)
        MemFree(next);

    if (indexedOk && uniqueCount > 0)
    {
        float *sPos = (float *)MemRealloc(uPos, (unsigned int)uniqueCount * 3u * sizeof(float));
        float *sNorm = (float *)MemRealloc(uNorm, (unsigned int)uniqueCount * 3u * sizeof(float));
        float *sUv = (float *)MemRealloc(uUv, (unsigned int)uniqueCount * 2u * sizeof(float));
        unsigned char *sCol = (unsigned char *)MemRealloc(uCol, (unsigned int)uniqueCount * 4u);
        m.vertexCount = uniqueCount;
        m.triangleCount = b->count / 3;
        m.vertices = sPos ? sPos : uPos;
        m.normals = sNorm ? sNorm : uNorm;
        m.texcoords = sUv ? sUv : uUv;
        m.colors = sCol ? sCol : uCol;
        m.indices = indices;
        UploadMesh(&m, false);
        return m;
    }

    if (uPos)
        MemFree(uPos);
    if (uNorm)
        MemFree(uNorm);
    if (uUv)
        MemFree(uUv);
    if (uCol)
        MemFree(uCol);
    if (indices)
        MemFree(indices);

    m.vertexCount = b->count;
    m.triangleCount = b->count / 3;
    m.vertices = (float *)MemAlloc((unsigned int)m.vertexCount * 3u * sizeof(float));
    m.normals = (float *)MemAlloc((unsigned int)m.vertexCount * 3u * sizeof(float));
    m.texcoords = (float *)MemAlloc((unsigned int)m.vertexCount * 2u * sizeof(float));
    m.colors = (unsigned char *)MemAlloc((unsigned int)m.vertexCount * 4u);
    if (!m.vertices || !m.normals || !m.texcoords || !m.colors)
    {
        MemFree(m.vertices);
        MemFree(m.normals);
        MemFree(m.texcoords);
        MemFree(m.colors);
        return (Mesh){0};
    }
    memcpy(m.vertices, b->pos, (size_t)m.vertexCount * 3u * sizeof(float));
    memcpy(m.normals, b->norm, (size_t)m.vertexCount * 3u * sizeof(float));
    memcpy(m.texcoords, b->uv, (size_t)m.vertexCount * 2u * sizeof(float));
    memcpy(m.colors, b->col, (size_t)m.vertexCount * 4u);
    UploadMesh(&m, false);
    return m;
}

static void Shrub_AddBranchSeg(ShrubMeshBuilder *b, Vector3 a, Vector3 bPt,
                               float rA, float rB, int sides,
                               float hA, float hB, Color colA, Color colB)
{
    if (sides < 3)
        return;
    const Vector3 diff = Vector3Subtract(bPt, a);
    const float lenSq = Vector3DotProduct(diff, diff);
    if (lenSq < 1e-6f)
        return;
    const Vector3 dir = Vector3Scale(diff, Nature_FastInvSqrt(lenSq));
    const Vector3 ref = (fabsf(dir.y) < 0.94f) ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){1.0f, 0.0f, 0.0f};
    const Vector3 right = Vector3Normalize(Vector3CrossProduct(ref, dir));
    const Vector3 fwd = Vector3CrossProduct(dir, right);
    const float stepAng = (2.0f * PI) / (float)sides;
    const Vector2 uv0 = {hA, 0.0f};
    const Vector2 uv1 = {hB, 0.0f};

    float s0 = 0.0f, c0 = 1.0f;
    for (int i = 0; i < sides; i++)
    {
        float s1, c1;
        if (i + 1 == sides)
        {
            s1 = 0.0f;
            c1 = 1.0f;
        }
        else
        {
            Nature_FastSinCos((float)(i + 1) * stepAng, &s1, &c1);
        }
        const Vector3 n0 = Vector3Add(Vector3Scale(right, c0), Vector3Scale(fwd, s0));
        const Vector3 n1 = Vector3Add(Vector3Scale(right, c1), Vector3Scale(fwd, s1));

        const Vector3 p00 = Vector3Add(a, Vector3Scale(n0, rA));
        const Vector3 p01 = Vector3Add(a, Vector3Scale(n1, rA));
        const Vector3 p10 = Vector3Add(bPt, Vector3Scale(n0, rB));
        const Vector3 p11 = Vector3Add(bPt, Vector3Scale(n1, rB));

        ShrubBuilder_PushTri(b, p00, n0, uv0, colA, p10, n0, uv1, colB, p11, n1, uv1, colB);
        ShrubBuilder_PushTri(b, p00, n0, uv0, colA, p11, n1, uv1, colB, p01, n1, uv0, colA);
        s0 = s1;
        c0 = c1;
    }
}

static void Shrub_AddCurvedBranch(ShrubMeshBuilder *b, Vector3 p0, Vector3 p1, Vector3 p2,
                                  float r0, float r2, int segs, int sides,
                                  float h0, float h2, Color col0, Color col2)
{
    if (segs < 1)
        return;
    Vector3 prev = p0;
    float prevR = r0;
    float prevH = h0;
    Color prevC = col0;
    const float invSegs = 1.0f / (float)segs;
    for (int s = 1; s <= segs; s++)
    {
        const float t = (float)s * invSegs;
        const float u = 1.0f - t;
        const Vector3 pt = {
            u * u * p0.x + 2.0f * u * t * p1.x + t * t * p2.x,
            u * u * p0.y + 2.0f * u * t * p1.y + t * t * p2.y,
            u * u * p0.z + 2.0f * u * t * p1.z + t * t * p2.z,
        };
        const float r = r0 + (r2 - r0) * powf(t, 0.85f);
        const float h = h0 + (h2 - h0) * t;
        const Color c = {
            (unsigned char)((float)col0.r + ((float)col2.r - (float)col0.r) * t),
            (unsigned char)((float)col0.g + ((float)col2.g - (float)col0.g) * t),
            (unsigned char)((float)col0.b + ((float)col2.b - (float)col0.b) * t),
            (unsigned char)((float)col0.a + ((float)col2.a - (float)col0.a) * t),
        };
        Shrub_AddBranchSeg(b, prev, pt, prevR, r, sides, prevH, h, prevC, c);
        prev = pt;
        prevR = r;
        prevH = h;
        prevC = c;
    }
}

static void Shrub_AddBladeLeaf(ShrubMeshBuilder *b, Vector3 root, Vector3 dir, Vector3 upAxis,
                               float length, float width, float archDrop,
                               float h0, float h1, float partMask,
                               Color baseCol, Color tipCol)
{
    const Vector3 fwd = Nature_FastNormalize(dir);
    Vector3 sideRaw = Vector3CrossProduct(upAxis, fwd);
    if (Vector3LengthSqr(sideRaw) < 1e-5f)
        sideRaw = Vector3CrossProduct((Vector3){1.0f, 0.0f, 0.0f}, fwd);
    const Vector3 side = Nature_FastNormalize(sideRaw);
    const Vector3 localUp = Nature_FastNormalize(Vector3CrossProduct(fwd, side));

    const Vector3 mid = Vector3Add(root, Vector3Add(Vector3Scale(fwd, length * 0.50f), Vector3Scale(localUp, length * 0.16f)));
    const Vector3 tip = Vector3Add(root, Vector3Add(Vector3Scale(fwd, length), Vector3Scale(localUp, length * 0.22f - archDrop)));

    // Slight V-fold camber along margins so 3D leaf blades catch directional sun & rim light
    const Vector3 p0L = Vector3Subtract(root, Vector3Scale(side, width * 0.36f));
    const Vector3 p0R = Vector3Add(root, Vector3Scale(side, width * 0.36f));
    const Vector3 p1L = Vector3Add(Vector3Subtract(mid, Vector3Scale(side, width * 0.68f)), Vector3Scale(localUp, width * 0.14f));
    const Vector3 p1R = Vector3Add(Vector3Add(mid, Vector3Scale(side, width * 0.68f)), Vector3Scale(localUp, width * 0.14f));

    const Vector3 nBase = Nature_FastNormalize(Vector3Add(localUp, Vector3Scale(fwd, 0.20f)));
    const Vector3 nMidL = Nature_FastNormalize(Vector3Subtract(localUp, Vector3Scale(side, 0.35f)));
    const Vector3 nMidR = Nature_FastNormalize(Vector3Add(localUp, Vector3Scale(side, 0.35f)));
    const Vector3 nTip = Nature_FastNormalize(Vector3Add(localUp, Vector3Scale(fwd, 0.45f)));
    const Vector2 uvBase = {h0, partMask};
    const Vector2 uvMid = {(h0 + h1) * 0.5f, partMask};
    const Vector2 uvTip = {h1, partMask};

    ShrubBuilder_PushTri(b, p0L, nBase, uvBase, baseCol, p1L, nMidL, uvMid, baseCol, mid, nBase, uvMid, baseCol);
    ShrubBuilder_PushTri(b, p0L, nBase, uvBase, baseCol, mid, nBase, uvMid, baseCol, p0R, nBase, uvBase, baseCol);
    ShrubBuilder_PushTri(b, p0R, nBase, uvBase, baseCol, mid, nBase, uvMid, baseCol, p1R, nMidR, uvMid, baseCol);
    ShrubBuilder_PushTri(b, p1L, nMidL, uvMid, baseCol, tip, nTip, uvTip, tipCol, mid, nBase, uvMid, baseCol);
    ShrubBuilder_PushTri(b, mid, nBase, uvMid, baseCol, tip, nTip, uvTip, tipCol, p1R, nMidR, uvMid, baseCol);
}

static void Shrub_AddLeafSprig(ShrubMeshBuilder *b, Vector3 center, float yaw, float pitch,
                               float leafLen, float leafWid, int blades,
                               float h0, float h1, Color baseCol, Color tipCol)
{
    if (blades < 1)
        return;
    const float invBladesMinus1 = (blades > 1) ? (1.0f / (float)(blades - 1)) : 0.0f;
    for (int i = 0; i < blades; i++)
    {
        const float fan = (blades > 1) ? (((float)i * invBladesMinus1) - 0.5f) * 1.35f : 0.0f;
        const float ang = yaw + fan;
        const float el = pitch + 0.18f * ((i & 1) ? 1.0f : -0.45f);
        float sa, ca, se, ce;
        Nature_FastSinCos(ang, &sa, &ca);
        Nature_FastSinCos(el, &se, &ce);
        const Vector3 dir = {ca * ce, se, sa * ce};
        const Vector3 upRef = {-sa * 0.25f, 0.96f, ca * 0.25f};
        Shrub_AddBladeLeaf(b, center, dir, upRef, leafLen, leafWid, leafLen * 0.16f,
                           h0, h1, 1.0f, baseCol, tipCol);
    }
}

static void Shrub_AddTipFloret(ShrubMeshBuilder *b, Vector3 pos, float radius, float hFrac,
                               Color baseCol, Color tipCol, int petals)
{
    if (petals < 1)
        return;
    const float step = (2.0f * PI) / (float)petals;
    for (int i = 0; i < petals; i++)
    {
        float sa, ca;
        Nature_FastSinCos((float)i * step, &sa, &ca);
        const Vector3 dir = {ca * 0.85f, 0.52f, sa * 0.85f};
        Shrub_AddBladeLeaf(b, pos, dir, (Vector3){0.0f, 1.0f, 0.0f},
                           radius, radius * 0.62f, radius * 0.12f,
                           hFrac, fminf(1.0f, hFrac + 0.12f), 0.72f, baseCol, tipCol);
    }
}

// Emits an ellipsoid pad with true analytical ellipsoid normals (x/rx, y/ry, z/rz) so flat
// cactus cladodes and elderberry umbrella corymbs catch crisp directional sunlight.
static void Shrub_AddEllipsoidPad(ShrubMeshBuilder *b, Vector3 center, Vector3 axisRight, Vector3 axisUp, Vector3 axisFwd,
                                  float rx, float ry, float rz, int rings, int segs,
                                  float hBase, float hTop, float partMask, Color baseCol, Color topCol)
{
    if (rings < 2 || segs < 3)
        return;
    const float invRx = 1.0f / fmaxf(rx, 1e-4f);
    const float invRy = 1.0f / fmaxf(ry, 1e-4f);
    const float invRz = 1.0f / fmaxf(rz, 1e-4f);
    const float invRings = 1.0f / (float)rings;
    const float stepAng = (2.0f * PI) / (float)segs;

    for (int r = 0; r < rings; r++)
    {
        const float t0 = (float)r * invRings;
        const float t1 = (float)(r + 1) * invRings;
        float y0, cr0, y1, cr1;
        Nature_FastSinCos(t0 * PI - PI * 0.5f, &y0, &cr0);
        Nature_FastSinCos(t1 * PI - PI * 0.5f, &y1, &cr1);
        const Color c0 = {
            (unsigned char)(baseCol.r + (topCol.r - baseCol.r) * t0),
            (unsigned char)(baseCol.g + (topCol.g - baseCol.g) * t0),
            (unsigned char)(baseCol.b + (topCol.b - baseCol.b) * t0),
            (unsigned char)(baseCol.a + (topCol.a - baseCol.a) * t0),
        };
        const Color c1 = {
            (unsigned char)(baseCol.r + (topCol.r - baseCol.r) * t1),
            (unsigned char)(baseCol.g + (topCol.g - baseCol.g) * t1),
            (unsigned char)(baseCol.b + (topCol.b - baseCol.b) * t1),
            (unsigned char)(baseCol.a + (topCol.a - baseCol.a) * t1),
        };
        const Vector2 uv0 = {hBase + (hTop - hBase) * t0, partMask};
        const Vector2 uv1 = {hBase + (hTop - hBase) * t1, partMask};

        float st0 = 0.0f, ct0 = 1.0f;
        for (int s = 0; s < segs; s++)
        {
            float st1, ct1;
            if (s + 1 == segs)
            {
                st1 = 0.0f;
                ct1 = 1.0f;
            }
            else
            {
                Nature_FastSinCos((float)(s + 1) * stepAng, &st1, &ct1);
            }

            const float nx00 = cr0 * ct0 * invRx, ny00 = y0 * invRy, nz00 = cr0 * st0 * invRz;
            const float nx01 = cr0 * ct1 * invRx, ny01 = y0 * invRy, nz01 = cr0 * st1 * invRz;
            const float nx10 = cr1 * ct0 * invRx, ny10 = y1 * invRy, nz10 = cr1 * st0 * invRz;
            const float nx11 = cr1 * ct1 * invRx, ny11 = y1 * invRy, nz11 = cr1 * st1 * invRz;

            const Vector3 n00 = Nature_FastNormalize((Vector3){
                axisRight.x * nx00 + axisUp.x * ny00 + axisFwd.x * nz00,
                axisRight.y * nx00 + axisUp.y * ny00 + axisFwd.y * nz00,
                axisRight.z * nx00 + axisUp.z * ny00 + axisFwd.z * nz00});
            const Vector3 n01 = Nature_FastNormalize((Vector3){
                axisRight.x * nx01 + axisUp.x * ny01 + axisFwd.x * nz01,
                axisRight.y * nx01 + axisUp.y * ny01 + axisFwd.y * nz01,
                axisRight.z * nx01 + axisUp.z * ny01 + axisFwd.z * nz01});
            const Vector3 n10 = Nature_FastNormalize((Vector3){
                axisRight.x * nx10 + axisUp.x * ny10 + axisFwd.x * nz10,
                axisRight.y * nx10 + axisUp.y * ny10 + axisFwd.y * nz10,
                axisRight.z * nx10 + axisUp.z * ny10 + axisFwd.z * nz10});
            const Vector3 n11 = Nature_FastNormalize((Vector3){
                axisRight.x * nx11 + axisUp.x * ny11 + axisFwd.x * nz11,
                axisRight.y * nx11 + axisUp.y * ny11 + axisFwd.y * nz11,
                axisRight.z * nx11 + axisUp.z * ny11 + axisFwd.z * nz11});

            const Vector3 p00 = {
                center.x + axisRight.x * cr0 * ct0 * rx + axisUp.x * y0 * ry + axisFwd.x * cr0 * st0 * rz,
                center.y + axisRight.y * cr0 * ct0 * rx + axisUp.y * y0 * ry + axisFwd.y * cr0 * st0 * rz,
                center.z + axisRight.z * cr0 * ct0 * rx + axisUp.z * y0 * ry + axisFwd.z * cr0 * st0 * rz};
            const Vector3 p01 = {
                center.x + axisRight.x * cr0 * ct1 * rx + axisUp.x * y0 * ry + axisFwd.x * cr0 * st1 * rz,
                center.y + axisRight.y * cr0 * ct1 * rx + axisUp.y * y0 * ry + axisFwd.y * cr0 * st1 * rz,
                center.z + axisRight.z * cr0 * ct1 * rx + axisUp.z * y0 * ry + axisFwd.z * cr0 * st1 * rz};
            const Vector3 p10 = {
                center.x + axisRight.x * cr1 * ct0 * rx + axisUp.x * y1 * ry + axisFwd.x * cr1 * st0 * rz,
                center.y + axisRight.y * cr1 * ct0 * rx + axisUp.y * y1 * ry + axisFwd.y * cr1 * st0 * rz,
                center.z + axisRight.z * cr1 * ct0 * rx + axisUp.z * y1 * ry + axisFwd.z * cr1 * st0 * rz};
            const Vector3 p11 = {
                center.x + axisRight.x * cr1 * ct1 * rx + axisUp.x * y1 * ry + axisFwd.x * cr1 * st1 * rz,
                center.y + axisRight.y * cr1 * ct1 * rx + axisUp.y * y1 * ry + axisFwd.y * cr1 * st1 * rz,
                center.z + axisRight.z * cr1 * ct1 * rx + axisUp.z * y1 * ry + axisFwd.z * cr1 * st1 * rz};

            if (r > 0)
                ShrubBuilder_PushTri(b, p00, n00, uv0, c0, p10, n10, uv1, c1, p11, n11, uv1, c1);
            if (r < rings - 1)
                ShrubBuilder_PushTri(b, p00, n00, uv0, c0, p11, n11, uv1, c1, p01, n01, uv0, c0);
            st0 = st1;
            ct0 = ct1;
        }
    }
}

static void Shrub_AddPricklyPadBranch(ShrubMeshBuilder *b, Vector3 basePos, float yaw, float tiltX, float rollZ,
                                      float h, float w, float th, int depth, int lod)
{
    float sy, cy, st, ct, sr, cr;
    Nature_FastSinCos(yaw, &sy, &cy);
    Nature_FastSinCos(tiltX, &st, &ct);
    Nature_FastSinCos(rollZ, &sr, &cr);

    Vector3 right = {cy * cr, sr, -sy * cr};
    const Vector3 up = Nature_FastNormalize((Vector3){-cy * sr + sy * st, cr * ct, sy * sr + cy * st});
    const Vector3 fwd = Nature_FastNormalize(Vector3CrossProduct(right, up));
    right = Nature_FastNormalize(Vector3CrossProduct(up, fwd));

    const Vector3 padCenter = Vector3Add(basePos, Vector3Scale(up, h * 0.48f));
    const Color padDark = {66, 118, 52, 60};
    const Color padBright = {104, 158, 72, 130};
    const int rings = (lod == 0) ? 5 : 3;
    const int segs = (lod == 0) ? 8 : 6;
    const float hBase = fminf(0.85f, (float)depth * 0.25f);
    Shrub_AddEllipsoidPad(b, padCenter, right, up, fwd, w * 0.5f, h * 0.5f, th * 0.5f,
                          rings, segs, hBase, fminf(0.95f, hBase + 0.30f), 1.0f, padDark, padBright);

    if (lod == 0)
    {
        const Color spineCol = {246, 228, 186, 110};
        for (int a = 0; a < 6; a++)
        {
            const float ang = (float)a * 1.047197f + (float)depth * 0.4f;
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            const float side = (a & 1) ? 1.0f : -1.0f;
            const Vector3 spPos = Vector3Add(padCenter,
                                             Vector3Add(Vector3Scale(right, ca * w * 0.24f),
                                                        Vector3Add(Vector3Scale(up, sa * h * 0.24f), Vector3Scale(fwd, side * th * 0.44f))));
            const Vector3 spDir = Nature_FastNormalize(Vector3Add(Vector3Scale(fwd, side * 0.85f), Vector3Scale(up, 0.45f)));
            Shrub_AddBladeLeaf(b, spPos, spDir, up, 0.048f, 0.008f, 0.0f, hBase + 0.1f, hBase + 0.2f, 0.5f, spineCol, spineCol);
        }
    }

    if (depth < ((lod == 0) ? 2 : 1))
    {
        const int children = (depth == 0) ? 3 : 2;
        for (int c = 0; c < children; c++)
        {
            const float edgeAng = (((float)c + 0.5f) / (float)children - 0.5f) * 1.35f;
            float se, ce;
            Nature_FastSinCos(edgeAng, &se, &ce);
            const Vector3 attach = Vector3Add(basePos,
                                              Vector3Add(Vector3Scale(right, se * w * 0.34f),
                                                         Vector3Scale(up, h * (0.72f + ce * 0.20f))));
            Shrub_AddPricklyPadBranch(b, attach,
                                      yaw + (float)(c - 1) * 0.55f,
                                      tiltX + ((c & 1) ? 0.22f : -0.18f),
                                      rollZ + ((float)c - 0.5f) * 0.28f,
                                      h * 0.82f, w * 0.82f, th * 0.86f, depth + 1, lod);
        }
    }
    else
    {
        const Color bloomBase = {255, 107, 61, 200};
        const Color bloomTip = {255, 208, 56, 255};
        const Color fruitDark = {152, 22, 48, 120};
        const Color fruitBright = {196, 38, 66, 175};
        const Vector3 topEdge = Vector3Add(basePos, Vector3Scale(up, h * 0.96f));
        Shrub_AddTipFloret(b, topEdge, 0.064f, 0.94f, bloomBase, bloomTip, (lod == 0) ? 5 : 3);
        if (lod == 0)
        {
            const Vector3 fruitPos = Vector3Add(basePos, Vector3Add(Vector3Scale(right, w * 0.28f), Vector3Scale(up, h * 0.86f)));
            Shrub_AddEllipsoidPad(b, fruitPos, right, up, fwd, 0.028f, 0.042f, 0.028f, 3, 5, 0.85f, 0.96f, 0.72f, fruitDark, fruitBright);
        }
    }
}

static void Shrub_AddAgaveTroughLeaf(ShrubMeshBuilder *b, float az, float elevRad,
                                     float length, float width, float arch,
                                     int segsL, bool addTeeth,
                                     Color baseCol, Color midCol, Color tipCol, Color spineCol)
{
    if (segsL < 1)
        return;
    float sa, ca, sinE, cosE;
    Nature_FastSinCos(az, &sa, &ca);
    Nature_FastSinCos(elevRad, &sinE, &cosE);
    const Vector3 fwd = {ca, 0.0f, sa};
    const Vector3 side = {-sa, 0.0f, ca};

    Vector3 prevL = {0}, prevC = {0}, prevR = {0};
    Vector3 prevNL = {0}, prevNC = {0}, prevNR = {0};
    Color prevCol = baseCol;
    float prevH = 0.08f;
    const float invSegsL = 1.0f / (float)segsL;
    const Vector3 nC = Nature_FastNormalize((Vector3){-fwd.x * sinE * 0.4f, cosE, -fwd.z * sinE * 0.4f});
    const Vector3 nL = Nature_FastNormalize(Vector3Add(nC, Vector3Scale(side, 0.38f)));
    const Vector3 nR = Nature_FastNormalize(Vector3Subtract(nC, Vector3Scale(side, 0.38f)));

    for (int i = 0; i <= segsL; i++)
    {
        const float v = (float)i * invSegsL;
        const float omv = fmaxf(0.0f, 1.0f - v);
        float wProf = (i == segsL) ? 0.002f : (sinf(powf(omv, 0.70f) * PI * 0.82f) * width);
        const float channelDepth = (1.0f - v * 0.65f) * width * 0.22f;

        const float localZ = v * length;
        const float localY = powf(v, 1.25f) * length * 0.16f - powf(v, 2.4f) * arch;
        const float rDist = localZ * cosE - localY * sinE;
        const float yPos = 0.04f + localZ * sinE + localY * cosE;

        const Vector3 center = {fwd.x * rDist, yPos, fwd.z * rDist};
        const Vector3 pL = Vector3Add(Vector3Subtract(center, Vector3Scale(side, wProf * 0.5f)), (Vector3){0, channelDepth, 0});
        const Vector3 pR = Vector3Add(Vector3Add(center, Vector3Scale(side, wProf * 0.5f)), (Vector3){0, channelDepth, 0});

        const Color c = (v < 0.5f)
                            ? (Color){
                                  (unsigned char)(baseCol.r + (midCol.r - baseCol.r) * (v * 2.0f)),
                                  (unsigned char)(baseCol.g + (midCol.g - baseCol.g) * (v * 2.0f)),
                                  (unsigned char)(baseCol.b + (midCol.b - baseCol.b) * (v * 2.0f)),
                                  (unsigned char)(baseCol.a + (midCol.a - baseCol.a) * (v * 2.0f))}
                            : (Color){(unsigned char)(midCol.r + (tipCol.r - midCol.r) * ((v - 0.5f) * 2.0f)), (unsigned char)(midCol.g + (tipCol.g - midCol.g) * ((v - 0.5f) * 2.0f)), (unsigned char)(midCol.b + (tipCol.b - midCol.b) * ((v - 0.5f) * 2.0f)), (unsigned char)(midCol.a + (tipCol.a - midCol.a) * ((v - 0.5f) * 2.0f))};
        const float hVal = 0.08f + 0.88f * v;

        if (i > 0)
        {
            const Vector2 uv0 = {prevH, 1.0f};
            const Vector2 uv1 = {hVal, 1.0f};
            ShrubBuilder_PushTri(b, prevL, prevNL, uv0, prevCol, pL, nL, uv1, c, center, nC, uv1, c);
            ShrubBuilder_PushTri(b, prevL, prevNL, uv0, prevCol, center, nC, uv1, c, prevC, prevNC, uv0, prevCol);
            ShrubBuilder_PushTri(b, prevC, prevNC, uv0, prevCol, center, nC, uv1, c, pR, nR, uv1, c);
            ShrubBuilder_PushTri(b, prevC, prevNC, uv0, prevCol, pR, nR, uv1, c, prevR, prevNR, uv0, prevCol);

            if (addTeeth && i >= 2 && i < segsL)
            {
                const Vector3 tDirL = Nature_FastNormalize(Vector3Add(Vector3Scale(side, -0.8f), Vector3Scale(fwd, 0.45f)));
                const Vector3 tDirR = Nature_FastNormalize(Vector3Add(Vector3Scale(side, 0.8f), Vector3Scale(fwd, 0.45f)));
                Shrub_AddBladeLeaf(b, pL, tDirL, (Vector3){0, 1, 0}, 0.028f, 0.014f, 0.0f, hVal, hVal, 0.5f, spineCol, spineCol);
                Shrub_AddBladeLeaf(b, pR, tDirR, (Vector3){0, 1, 0}, 0.028f, 0.014f, 0.0f, hVal, hVal, 0.5f, spineCol, spineCol);
            }
        }
        prevL = pL;
        prevC = center;
        prevR = pR;
        prevNL = nL;
        prevNC = nC;
        prevNR = nR;
        prevCol = c;
        prevH = hVal;
    }

    const Vector3 tipDir = Nature_FastNormalize((Vector3){fwd.x * cosE, sinE - arch * 0.4f, fwd.z * cosE});
    Shrub_AddBranchSeg(b, prevC, Vector3Add(prevC, Vector3Scale(tipDir, 0.065f)),
                       0.008f, 0.001f, 3, 0.94f, 1.0f, spineCol, spineCol);
}

static Mesh Shrub_BuildArchetypeMesh(MapShrubArchetype arch, int lod)
{
    ShrubMeshBuilder b = {0};
    if (!ShrubBuilder_Init(&b, lod == 0 ? 4096 : 1536))
        return (Mesh){0};

    const int segSides = (lod == 0) ? 4 : 3;

    if (arch == MAP_SHRUB_XERIC_THORN)
    {
        const Color bark0 = {64, 48, 36, 0};
        const Color bark1 = {92, 72, 54, 55};
        const Color bark2 = {118, 96, 72, 115};
        const Color leafBase = {94, 118, 48, 175};
        const Color leafTop = {166, 176, 74, 245};
        const Color bloomBase = {216, 168, 36, 200};
        const Color bloomTip = {252, 218, 72, 255};
        const Color thornCol = {184, 166, 128, 140};

        const int canes = (lod == 0) ? 7 : 4;
        for (int k = 0; k < canes; k++)
        {
            const float ang = (float)k * (2.0f * PI / (float)canes) + 0.25f * (float)(k & 1);
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            const float reach = 0.44f + 0.14f * ((k & 1) ? 1.0f : -0.35f);
            const float hTop = 0.62f + 0.16f * ((k % 3) * 0.4f);

            const Vector3 p0 = {ca * 0.02f, -0.04f, sa * 0.02f};
            const Vector3 p1 = {ca * reach * 0.44f, hTop * 0.46f, sa * reach * 0.44f};
            const Vector3 p2 = {ca * reach, hTop, sa * reach};
            Shrub_AddCurvedBranch(&b, p0, p1, p2, 0.026f, 0.008f, (lod == 0) ? 4 : 2, segSides, 0.0f, 0.85f, bark0, bark2);

            const int twigs = (lod == 0) ? 3 : 2;
            for (int tw = 0; tw < twigs; tw++)
            {
                const float tFrac = 0.45f + 0.24f * (float)tw;
                const float subAz = ang + ((tw & 1) ? 0.58f : -0.58f);
                float tsa, tca;
                Nature_FastSinCos(subAz, &tsa, &tca);
                const Vector3 sp0 = {p0.x + (p2.x - p0.x) * tFrac, p0.y + (p2.y - p0.y) * tFrac, p0.z + (p2.z - p0.z) * tFrac};
                const Vector3 sp1 = {sp0.x + tca * 0.14f, sp0.y + 0.12f, sp0.z + tsa * 0.14f};
                const Vector3 sp2 = {sp0.x + tca * 0.26f, sp0.y + 0.22f, sp0.z + tsa * 0.26f};
                Shrub_AddCurvedBranch(&b, sp0, sp1, sp2, 0.011f, 0.004f, 2, 3, 0.45f, 0.88f, bark1, bark2);

                const int sprigs = (lod == 0) ? 3 : 1;
                for (int s = 0; s < sprigs; s++)
                {
                    const float u = (s == 0) ? 0.45f : ((s == 1) ? 0.78f : 1.0f);
                    const Vector3 lp = {sp0.x + (sp2.x - sp0.x) * u, sp0.y + (sp2.y - sp0.y) * u, sp0.z + (sp2.z - sp0.z) * u};
                    Shrub_AddLeafSprig(&b, lp, subAz + (float)s * 1.1f, 0.28f + 0.15f * (float)s,
                                       0.13f, 0.044f, (lod == 0) ? 3 : 2, 0.55f, 0.95f, leafBase, leafTop);
                }
                if (lod == 0 && (tw == 1 || (k & 1) == 0))
                    Shrub_AddTipFloret(&b, sp2, 0.048f, 0.92f, bloomBase, bloomTip, 4);
            }
            if (lod == 0 && (k & 1) == 0)
            {
                const Vector3 thDir = {-sa * 0.65f + ca * 0.45f, 0.45f, ca * 0.65f + sa * 0.45f};
                Shrub_AddBladeLeaf(&b, p1, thDir, (Vector3){0, 1, 0}, 0.11f, 0.015f, 0.0f, 0.45f, 0.65f, 0.5f, bark2, thornCol);
            }
        }
    }
    else if (arch == MAP_SHRUB_DESERT_SAGE)
    {
        const Color stem0 = {94, 86, 76, 0};
        const Color stem1 = {138, 132, 118, 95};
        const Color sageBase = {112, 134, 114, 175};
        const Color sageTop = {178, 198, 176, 255};
        const Color ochreBase = {196, 158, 62, 200};
        const Color ochreTip = {236, 204, 102, 255};

        const int stems = (lod == 0) ? 5 : 3;
        for (int k = 0; k < stems; k++)
        {
            const float az = (float)k * (2.0f * PI / (float)stems) + 0.22f * (float)(k & 1);
            float sa, ca, s1, c1, s2, c2;
            Nature_FastSinCos(az, &sa, &ca);
            Nature_FastSinCos(az + 0.35f, &s1, &c1);
            Nature_FastSinCos(az - 0.20f, &s2, &c2);
            const float lean = 0.26f + 0.10f * (float)(k & 1);
            const float h = 0.56f + 0.14f * (float)(k % 3);

            const Vector3 p0 = {ca * 0.03f, -0.04f, sa * 0.03f};
            const Vector3 p1 = {c1 * lean * 0.55f, h * 0.48f, s1 * lean * 0.55f};
            const Vector3 p2 = {c2 * lean * 1.25f, h, s2 * lean * 1.25f};
            Shrub_AddCurvedBranch(&b, p0, p1, p2, 0.030f, 0.010f, (lod == 0) ? 4 : 2, segSides, 0.0f, 0.78f, stem0, stem1);

            const int forks = (lod == 0) ? 3 : 2;
            for (int f = 0; f < forks; f++)
            {
                const float subAz = az + (float)(f - 1) * 0.68f;
                const float subLen = 0.24f + 0.06f * (float)f;
                float ssa, sca;
                Nature_FastSinCos(subAz, &ssa, &sca);
                const float pf = 0.35f + 0.25f * (float)f;
                const Vector3 sp0 = {p1.x + (p2.x - p1.x) * pf, p1.y + (p2.y - p1.y) * pf, p1.z + (p2.z - p1.z) * pf};
                const Vector3 sp1 = {sp0.x + sca * subLen * 0.55f, sp0.y + subLen * 0.45f, sp0.z + ssa * subLen * 0.55f};
                const Vector3 sp2 = {sp0.x + sca * subLen, sp0.y + subLen * 0.80f, sp0.z + ssa * subLen};
                Shrub_AddCurvedBranch(&b, sp0, sp1, sp2, 0.012f, 0.004f, 2, 3, 0.45f, 0.85f, stem0, stem1);

                const int clouds = (lod == 0) ? 4 : 2;
                const float invCloudsMinus1 = 1.0f / (float)(clouds - 1);
                for (int c = 0; c < clouds; c++)
                {
                    const float u = 0.35f + 0.65f * ((float)c * invCloudsMinus1);
                    const float cAng = subAz + (float)c * 2.399963f;
                    float csa, cca;
                    Nature_FastSinCos(cAng, &csa, &cca);
                    const Vector3 cp = {
                        sp0.x + (sp2.x - sp0.x) * u + cca * 0.07f,
                        sp0.y + (sp2.y - sp0.y) * u + 0.02f * (float)(c & 1),
                        sp0.z + (sp2.z - sp0.z) * u + csa * 0.07f,
                    };
                    Shrub_AddLeafSprig(&b, cp, cAng, 0.22f + 0.20f * (float)(c & 1),
                                       0.15f, 0.056f, (lod == 0) ? 3 : 2, 0.50f, 0.96f, sageBase, sageTop);
                }
                if (lod == 0)
                    Shrub_AddTipFloret(&b, (Vector3){sp2.x, sp2.y + 0.06f, sp2.z}, 0.052f, 0.95f, ochreBase, ochreTip, 3);
            }
        }
        Shrub_AddLeafSprig(&b, (Vector3){0.0f, 0.44f, 0.0f}, 0.5f, 0.45f, 0.16f, 0.062f, 3, 0.70f, 1.0f, sageBase, sageTop);
    }
    else if (arch == MAP_SHRUB_ARID_AGAVE)
    {
        const Color baseLeaf = {56, 94, 72, 40};
        const Color midLeaf = {94, 146, 118, 160};
        const Color tipLeaf = {132, 178, 146, 225};
        const Color spineCol = {78, 36, 22, 160};

        const int leafCount = (lod == 0) ? 26 : 14;
        const int segsL = (lod == 0) ? 6 : 4;
        const float goldenAngle = 2.39996323f;

        for (int i = 0; i < leafCount; i++)
        {
            const float t = (float)i / (float)(leafCount - 1);
            const float az = (float)i * goldenAngle;
            const float len = 0.38f + 0.36f * powf(t, 0.72f);
            const float wid = 0.068f + 0.062f * powf(t, 0.78f);
            const float archCurve = 0.03f + 0.24f * (t * t);
            const float elevRad = 1.18f - 0.88f * powf(t, 0.85f);
            Shrub_AddAgaveTroughLeaf(&b, az, elevRad, len, wid, archCurve, segsL,
                                     (lod == 0 && t > 0.35f),
                                     baseLeaf, midLeaf, tipLeaf, spineCol);
        }
    }
    else if (arch == MAP_SHRUB_GNARLED_DEADWOOD)
    {
        const Color wood0 = {62, 50, 42, 0};
        const Color wood2 = {132, 114, 96, 95};
        const Color caneLeafBase = {88, 118, 56, 150};
        const Color caneLeafTop = {124, 156, 76, 210};
        const Color scarletBase = {196, 44, 28, 220};
        const Color scarletTip = {252, 94, 48, 255};

        const int canes = (lod == 0) ? 11 : 6;
        for (int k = 0; k < canes; k++)
        {
            const float ang = (float)k * 2.39996323f + 0.15f;
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            const float spread = 0.22f + 0.24f * ((float)(k % 3) * 0.5f);
            const float hTop = 0.72f + 0.26f * ((float)((k * 7) % 5) * 0.25f);

            const Vector3 p0 = {ca * 0.03f, -0.04f, sa * 0.03f};
            const Vector3 p1 = {ca * spread * 0.38f, hTop * 0.52f, sa * spread * 0.38f};
            const Vector3 p2 = {ca * spread, hTop, sa * spread};
            Shrub_AddCurvedBranch(&b, p0, p1, p2, 0.022f, 0.006f, (lod == 0) ? 4 : 2, segSides, 0.0f, 0.92f, wood0, wood2);

            if (lod == 0)
            {
                const Vector3 midPt = {
                    0.25f * p0.x + 0.5f * p1.x + 0.25f * p2.x,
                    0.25f * p0.y + 0.5f * p1.y + 0.25f * p2.y,
                    0.25f * p0.z + 0.5f * p1.z + 0.25f * p2.z};
                Shrub_AddLeafSprig(&b, midPt, ang + 0.4f, 0.25f, 0.075f, 0.026f, 2, 0.45f, 0.70f, caneLeafBase, caneLeafTop);
            }
            Shrub_AddTipFloret(&b, p2, (lod == 0) ? 0.085f : 0.068f, 0.96f, scarletBase, scarletTip, (lod == 0) ? 4 : 3);
        }
    }
    else if (arch == MAP_SHRUB_LUSH_AZALEA)
    {
        const Color bark = {66, 50, 36, 0};
        const Color leafDark = {48, 88, 36, 155};
        const Color leafBright = {98, 152, 62, 235};
        const Color blossomBase = {228, 126, 158, 220};
        const Color blossomTip = {254, 198, 214, 255};

        const int lobes = (lod == 0) ? 7 : 4;
        for (int k = 0; k < lobes; k++)
        {
            const float ang = (float)k * (2.0f * PI / (float)lobes);
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            const Vector3 p0 = {ca * 0.02f, -0.04f, sa * 0.02f};
            const Vector3 p1 = {ca * 0.22f, 0.30f, sa * 0.22f};
            const Vector3 p2 = {ca * 0.38f, 0.52f + 0.08f * (float)(k & 1), sa * 0.38f};
            Shrub_AddCurvedBranch(&b, p0, p1, p2, 0.028f, 0.010f, 2, segSides, 0.0f, 0.55f, bark, bark);

            const int sprigs = (lod == 0) ? 3 : 2;
            for (int s = 0; s < sprigs; s++)
            {
                const float sAng = ang + (float)(s - 1) * 0.65f;
                Shrub_AddLeafSprig(&b, p2, sAng, 0.22f + 0.18f * (float)s,
                                   0.22f, 0.082f, (lod == 0) ? 3 : 2, 0.55f, 0.94f, leafDark, leafBright);
            }
            if (lod == 0)
            {
                const Vector3 stalkTop = {p2.x * 1.12f, p2.y + 0.20f, p2.z * 1.12f};
                Shrub_AddBranchSeg(&b, p2, stalkTop, 0.007f, 0.003f, 3, 0.75f, 0.92f, leafDark, leafBright);
                Shrub_AddTipFloret(&b, stalkTop, 0.085f, 0.98f, blossomBase, blossomTip, 5);
            }
        }
        Shrub_AddLeafSprig(&b, (Vector3){0.0f, 0.56f, 0.0f}, 0.4f, 0.52f, 0.22f, 0.082f, 3, 0.72f, 1.0f, leafDark, leafBright);
    }
    else if (arch == MAP_SHRUB_ALPINE_JUNIPER)
    {
        const Color bark = {68, 56, 48, 0};
        const Color needleBase = {36, 66, 52, 135};
        const Color needleTop = {82, 126, 94, 215};

        const int mats = (lod == 0) ? 6 : 3;
        for (int k = 0; k < mats; k++)
        {
            const float ang = (float)k * (2.0f * PI / (float)mats) + 0.28f;
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            const Vector3 p0 = {0.0f, -0.03f, 0.0f};
            const Vector3 p1 = {ca * 0.20f, 0.12f, sa * 0.20f};
            const Vector3 p2 = {ca * 0.40f, 0.22f + 0.05f * (float)(k & 1), sa * 0.40f};
            Shrub_AddCurvedBranch(&b, p0, p1, p2, 0.030f, 0.008f, 2, segSides, 0.0f, 0.45f, bark, bark);

            const int fans = (lod == 0) ? 3 : 2;
            const float invFansMinus1 = 1.0f / (float)(fans - 1);
            for (int f = 0; f < fans; f++)
            {
                const float u = 0.45f + 0.55f * ((float)f * invFansMinus1);
                const Vector3 fp = {p0.x + (p2.x - p0.x) * u, p0.y + (p2.y - p0.y) * u + 0.02f, p0.z + (p2.z - p0.z) * u};
                Shrub_AddLeafSprig(&b, fp, ang + (float)(f - 1) * 0.55f, 0.14f,
                                   0.20f, 0.072f, (lod == 0) ? 3 : 2, 0.45f, 0.92f, needleBase, needleTop);
            }
        }
        Shrub_AddLeafSprig(&b, (Vector3){0.0f, 0.22f, 0.0f}, 0.2f, 0.28f, 0.18f, 0.068f, 3, 0.65f, 0.98f, needleBase, needleTop);
    }
    else if (arch == MAP_SHRUB_PRICKLY_PEAR)
    {
        Shrub_AddPricklyPadBranch(&b, (Vector3){0.0f, -0.03f, 0.0f}, 0.2f, 0.06f, 0.04f, 0.34f, 0.26f, 0.072f, 0, lod);
        Shrub_AddPricklyPadBranch(&b, (Vector3){0.04f, -0.03f, 0.02f}, 2.4f, -0.10f, -0.14f, 0.30f, 0.23f, 0.066f, 1, lod);
    }
    else if (arch == MAP_SHRUB_MEADOW_HAWTHORN)
    {
        const Color bark0 = {68, 52, 40, 0};
        const Color bark1 = {104, 84, 68, 70};
        const Color leafDark = {46, 102, 42, 160};
        const Color leafBright = {98, 168, 72, 235};
        const Color whiteBase = {236, 224, 210, 210};
        const Color whiteTip = {255, 252, 246, 255};

        const int stems = (lod == 0) ? 6 : 3;
        for (int k = 0; k < stems; k++)
        {
            const float ang = (float)k * (2.0f * PI / (float)stems) + 0.18f;
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            const Vector3 p0 = {ca * 0.02f, -0.04f, sa * 0.02f};
            const Vector3 p1 = {ca * 0.24f, 0.42f, sa * 0.24f};
            const Vector3 p2 = {ca * 0.45f, 0.82f + 0.12f * (float)(k & 1), sa * 0.45f};
            Shrub_AddCurvedBranch(&b, p0, p1, p2, 0.030f, 0.010f, 3, segSides, 0.0f, 0.72f, bark0, bark1);
            Shrub_AddLeafSprig(&b, p2, ang, 0.22f, 0.22f, 0.078f, (lod == 0) ? 3 : 2, 0.55f, 0.94f, leafDark, leafBright);
            if (lod == 0)
            {
                Shrub_AddLeafSprig(&b, p1, ang + 0.6f, 0.28f, 0.19f, 0.070f, 3, 0.45f, 0.85f, leafDark, leafBright);
                Shrub_AddTipFloret(&b, (Vector3){p2.x * 1.06f, p2.y + 0.05f, p2.z * 1.06f}, 0.090f, 0.95f, whiteBase, whiteTip, 5);
            }
        }
        Shrub_AddLeafSprig(&b, (Vector3){0.0f, 0.68f, 0.0f}, 0.4f, 0.42f, 0.22f, 0.082f, 3, 0.72f, 0.98f, leafDark, leafBright);
    }
    else if (arch == MAP_SHRUB_MEADOW_LILAC)
    {
        const Color bark = {86, 76, 66, 0};
        const Color leafDark = {44, 96, 48, 155};
        const Color leafBright = {86, 154, 78, 230};
        const Color lilacBase = {126, 76, 168, 210};
        const Color lilacTip = {198, 154, 236, 255};

        const int stems = (lod == 0) ? 6 : 3;
        for (int k = 0; k < stems; k++)
        {
            const float ang = (float)k * (2.0f * PI / (float)stems);
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            const Vector3 p0 = {ca * 0.02f, -0.04f, sa * 0.02f};
            const Vector3 p1 = {ca * 0.16f, 0.48f, sa * 0.16f};
            const Vector3 p2 = {ca * 0.34f, 0.96f + 0.14f * (float)(k & 1), sa * 0.34f};
            Shrub_AddCurvedBranch(&b, p0, p1, p2, 0.026f, 0.008f, 3, segSides, 0.0f, 0.75f, bark, bark);
            Shrub_AddLeafSprig(&b, p1, ang + 0.4f, 0.25f, 0.21f, 0.082f, (lod == 0) ? 3 : 2, 0.45f, 0.85f, leafDark, leafBright);
            Shrub_AddLeafSprig(&b, p2, ang - 0.3f, 0.20f, 0.19f, 0.078f, (lod == 0) ? 3 : 2, 0.65f, 0.95f, leafDark, leafBright);
            Shrub_AddTipFloret(&b, (Vector3){p2.x, p2.y + 0.06f, p2.z}, 0.088f, 0.92f, lilacBase, lilacTip, 4);
            if (lod == 0)
                Shrub_AddTipFloret(&b, (Vector3){p2.x, p2.y + 0.14f, p2.z}, 0.058f, 0.98f, lilacBase, lilacTip, 3);
        }
    }
    else if (arch == MAP_SHRUB_MEADOW_DOG_ROSE)
    {
        const Color cane0 = {78, 92, 52, 0};
        const Color cane1 = {96, 118, 62, 85};
        const Color leafDark = {48, 98, 42, 160};
        const Color leafBright = {96, 162, 72, 235};
        const Color roseBase = {238, 128, 164, 215};
        const Color roseTip = {255, 216, 230, 255};

        const int canes = (lod == 0) ? 8 : 4;
        for (int k = 0; k < canes; k++)
        {
            const float ang = (float)k * (2.0f * PI / (float)canes) + 0.15f;
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            const float reach = 0.56f + 0.16f * (float)(k & 1);
            const float peakH = 0.78f + 0.18f * (float)(k % 3);
            const Vector3 p0 = {ca * 0.02f, -0.04f, sa * 0.02f};
            const Vector3 p1 = {ca * reach * 0.50f, peakH, sa * reach * 0.50f};
            const Vector3 p2 = {ca * reach * 1.15f, peakH * 0.72f, sa * reach * 1.15f};
            Shrub_AddCurvedBranch(&b, p0, p1, p2, 0.022f, 0.006f, (lod == 0) ? 4 : 2, segSides, 0.0f, 0.85f, cane0, cane1);

            Shrub_AddLeafSprig(&b, p1, ang + 0.35f, 0.18f, 0.21f, 0.074f, (lod == 0) ? 3 : 2, 0.60f, 0.92f, leafDark, leafBright);
            Shrub_AddLeafSprig(&b, p2, ang - 0.25f, -0.08f, 0.19f, 0.070f, 2, 0.55f, 0.88f, leafDark, leafBright);
            Shrub_AddTipFloret(&b, (Vector3){p1.x * 1.05f, p1.y + 0.06f, p1.z * 1.05f}, 0.092f, 0.96f, roseBase, roseTip, (lod == 0) ? 5 : 3);
            if (lod == 0 && (k & 1) == 0)
                Shrub_AddTipFloret(&b, p2, 0.080f, 0.90f, roseBase, roseTip, 4);
        }
    }
    else if (arch == MAP_SHRUB_MEADOW_ELDERBERRY)
    {
        const Color bark = {88, 78, 62, 0};
        const Color leafDark = {38, 86, 38, 165};
        const Color leafBright = {76, 138, 56, 235};
        const Color creamBase = {236, 228, 186, 210};
        const Color creamTip = {255, 252, 234, 255};

        const int stems = (lod == 0) ? 6 : 3;
        for (int k = 0; k < stems; k++)
        {
            const float ang = (float)k * (2.0f * PI / (float)stems) + 0.30f;
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            const Vector3 p0 = {ca * 0.02f, -0.04f, sa * 0.02f};
            const Vector3 p1 = {ca * 0.28f, 0.46f, sa * 0.28f};
            const Vector3 p2 = {ca * 0.52f, 0.82f + 0.12f * (float)(k & 1), sa * 0.52f};
            Shrub_AddCurvedBranch(&b, p0, p1, p2, 0.028f, 0.009f, 3, segSides, 0.0f, 0.78f, bark, bark);
            Shrub_AddLeafSprig(&b, p1, ang + 0.4f, 0.16f, 0.24f, 0.084f, (lod == 0) ? 3 : 2, 0.48f, 0.88f, leafDark, leafBright);
            Shrub_AddLeafSprig(&b, p2, ang - 0.3f, 0.10f, 0.22f, 0.078f, 2, 0.65f, 0.94f, leafDark, leafBright);
            Shrub_AddEllipsoidPad(&b, (Vector3){p2.x, p2.y + 0.08f, p2.z},
                                  (Vector3){1, 0, 0}, (Vector3){0, 1, 0}, (Vector3){0, 0, 1},
                                  0.14f, 0.042f, 0.14f, 2, (lod == 0) ? 6 : 4, 0.88f, 0.98f, 0.78f, creamBase, creamTip);
        }
    }
    else // MAP_SHRUB_MEADOW_ROWAN
    {
        const Color bark = {102, 86, 72, 0};
        const Color leafDark = {52, 108, 48, 160};
        const Color leafBright = {104, 168, 72, 235};
        const Color berryDark = {196, 46, 22, 150};
        const Color berryBright = {248, 92, 34, 210};

        const int trunks = (lod == 0) ? 6 : 3;
        for (int k = 0; k < trunks; k++)
        {
            const float ang = (float)k * (2.0f * PI / (float)trunks) + 0.22f;
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            const Vector3 p0 = {ca * 0.02f, -0.04f, sa * 0.02f};
            const Vector3 p1 = {ca * 0.24f, 0.52f, sa * 0.24f};
            const Vector3 p2 = {ca * 0.46f, 0.98f + 0.14f * (float)(k & 1), sa * 0.46f};
            Shrub_AddCurvedBranch(&b, p0, p1, p2, 0.026f, 0.008f, 3, segSides, 0.0f, 0.82f, bark, bark);
            Shrub_AddLeafSprig(&b, p1, ang + 0.3f, 0.20f, 0.22f, 0.072f, (lod == 0) ? 3 : 2, 0.50f, 0.88f, leafDark, leafBright);
            Shrub_AddLeafSprig(&b, p2, ang - 0.2f, 0.15f, 0.21f, 0.068f, 2, 0.70f, 0.95f, leafDark, leafBright);
            Shrub_AddEllipsoidPad(&b, (Vector3){p2.x * 1.05f, p2.y - 0.02f, p2.z * 1.05f},
                                  (Vector3){1, 0, 0}, (Vector3){0, 1, 0}, (Vector3){0, 0, 1},
                                  0.088f, 0.064f, 0.088f, 2, (lod == 0) ? 5 : 4, 0.85f, 0.96f, 0.72f, berryDark, berryBright);
        }
    }

    Mesh m = ShrubBuilder_ToMesh(&b);
    ShrubBuilder_Free(&b);
    return m;
}

static Shader s_shrubShader = {0};
static unsigned int s_shrubShaderId = 0;
static int s_shrubLocInstTex = -1;
static int s_shrubLocWorldOffset = -1;
static int s_shrubLocLightVP = -1;
static int s_shrubLocStaticLightVP = -1;

static Shader Shrub_GetShader(void)
{
    s_shrubShader = ResourceManager_LoadShader(
        "maps/toolkit/shaders/shrub_instanced.vs",
        "maps/toolkit/shaders/shrub_foliage.fs");
    if (s_shrubShader.id != 0 && s_shrubShader.id != rlGetShaderIdDefault() &&
        s_shrubShaderId != s_shrubShader.id)
    {
        s_shrubLocInstTex = GetShaderLocation(s_shrubShader, "u_shrubInstanceTex");
        s_shrubLocWorldOffset = GetShaderLocation(s_shrubShader, "u_worldOffset");
        s_shrubLocLightVP = GetShaderLocation(s_shrubShader, "u_lightVP");
        s_shrubLocStaticLightVP = GetShaderLocation(s_shrubShader, "u_staticLightVP");
        VFXLight_RegisterShader(s_shrubShader);
        MapShadow_ConfigureShader(s_shrubShader);
        (void)Nature_GetCachedLocs(s_shrubShader);
        s_shrubShaderId = s_shrubShader.id;
    }
    return s_shrubShader;
}

typedef struct
{
    Vector3 position;
    float centerOffsetY;
    float boundRadius;
    float packedTexel0[4];
    float packedTexel1[4];
} ShrubInstanceRecord;

// Consecutive records retain their original ordering (including LOD compaction).
// Optional coarse root bounds: reject an entire block only by the same root-distance
// rule as the per-instance loop. No assumption about spatial sort or frustum shape.
#define SHRUB_CULL_BLOCK_SIZE 64

typedef struct
{
    Vector3 minRoot, maxRoot;
    bool valid;
} ShrubCullBlock;

static ShrubCullBlock *Shrub_BuildCullBlocks(const ShrubInstanceRecord *records, int count)
{
    if (count < SHRUB_CULL_BLOCK_SIZE) return NULL;
    const int n = 1 + (count - 1) / SHRUB_CULL_BLOCK_SIZE;
    if ((size_t)n > UINT_MAX / sizeof(ShrubCullBlock)) return NULL;
    ShrubCullBlock *blocks = (ShrubCullBlock *)MemAlloc((unsigned int)((size_t)n * sizeof(*blocks)));
    if (!blocks) return NULL; // optional acceleration, never lose instances
    for (int b = 0; b < n; ++b) {
        const int begin = b * SHRUB_CULL_BLOCK_SIZE;
        const int end = begin + ((count - begin < SHRUB_CULL_BLOCK_SIZE) ? count - begin : SHRUB_CULL_BLOCK_SIZE);
        ShrubCullBlock *box = &blocks[b];
        box->minRoot = box->maxRoot = records[begin].position;
        box->valid = true;
        for (int i = begin; i < end; ++i) {
            const Vector3 v = records[i].position;
            if (!isfinite(v.x) || !isfinite(v.y) || !isfinite(v.z)) {
                box->valid = false;
                break;
            }
            box->minRoot.x = fminf(box->minRoot.x, v.x);
            box->minRoot.y = fminf(box->minRoot.y, v.y);
            box->minRoot.z = fminf(box->minRoot.z, v.z);
            box->maxRoot.x = fmaxf(box->maxRoot.x, v.x);
            box->maxRoot.y = fmaxf(box->maxRoot.y, v.y);
            box->maxRoot.z = fmaxf(box->maxRoot.z, v.z);
        }
    }
    return blocks;
}

static inline float Shrub_BlockAxisDistance(float lo, float hi, float offset, float eye)
{
    // Same addition/subtraction order as the individual root test. This is
    // a lower bound even with floating-origin offsets and float rounding.
    const float a = (lo + offset) - eye;
    const float b = (hi + offset) - eye;
    if (a > 0.0f) return a;
    if (b < 0.0f) return -b;
    return 0.0f;
}

static inline bool Shrub_BlockOutsideDistance(const ShrubCullBlock *box,
                                              Vector3 offset, Vector3 eye, float maxDistSq)
{
    if (!box->valid) return false;
    const float dx = Shrub_BlockAxisDistance(box->minRoot.x, box->maxRoot.x, offset.x, eye.x);
    const float dy = Shrub_BlockAxisDistance(box->minRoot.y, box->maxRoot.y, offset.y, eye.y);
    const float dz = Shrub_BlockAxisDistance(box->minRoot.z, box->maxRoot.z, offset.z, eye.z);
    return dx*dx + dy*dy + dz*dz > maxDistSq;
}

typedef struct
{
    ShrubCullBlock *blocks[MAP_SHRUB_ARCHETYPE_COUNT];
    ShrubInstanceRecord *records[MAP_SHRUB_ARCHETYPE_COUNT];
    float *uploadScratch[MAP_SHRUB_ARCHETYPE_COUNT][2];
    int texRows[MAP_SHRUB_ARCHETYPE_COUNT];
    float preparedDrawDistance, preparedLodDistance;
    bool prepared;
    Camera3D preparedCamera;
    Vector3 preparedOffset;
    int preparedQuality;
    int preparedScreenW;
    int preparedScreenH;
    Texture2D shadowTextures[MAP_SHRUB_ARCHETYPE_COUNT];
    struct ShrubShadowBlock *shadowBlocks[MAP_SHRUB_ARCHETYPE_COUNT];
} ShrubInternalState;

// Small spatially coherent blocks let the caster use a few contiguous
// atlas ranges; geometry in blocks crossing the edge is clipped on the GPU.
#define SHRUB_SHADOW_BLOCK_SIZE 16

typedef struct ShrubShadowBlock
{
    Vector3 min, max;
} ShrubShadowBlock;

typedef struct
{
    uint32_t key;
    int source;
} ShrubShadowEntry;

static uint32_t ShrubShadow_SpreadBits(uint32_t n)
{
    n = (n | (n << 8)) & 0x00ff00ffu;
    n = (n | (n << 4)) & 0x0f0f0f0fu;
    n = (n | (n << 2)) & 0x33333333u;
    return (n | (n << 1)) & 0x55555555u;
}

static uint32_t ShrubShadow_Quantize(float x, float lo, float hi)
{
    if (!isfinite(x) || !(hi > lo))
        return 0;
    const double t = ((double)x - lo) / ((double)hi - lo);
    return (uint32_t)(65535.0 * fmin(fmax(t, 0.0), 1.0));
}

static int ShrubShadow_CompareEntries(const void *lhs, const void *rhs)
{
    const ShrubShadowEntry *a = lhs;
    const ShrubShadowEntry *b = rhs;
    if (a->key != b->key)
        return a->key < b->key ? -1 : 1;
    return (a->source > b->source) - (a->source < b->source);
}

static void ShrubShadow_Build(ShrubInternalState *state, int archetype,
                              const ShrubInstanceRecord *records, int count,
                              const Mesh *mesh, Image image)
{
    if (count <= 0)
        return;
    const size_t texelBytes = 512u * (size_t)image.height * 4u * sizeof(float);
    const size_t blockCount = 1u + (size_t)(count - 1) / SHRUB_SHADOW_BLOCK_SIZE;
    float *pixels = MemAlloc((unsigned int)texelBytes);
    ShrubShadowEntry *order = MemAlloc((unsigned int)((size_t)count * sizeof(*order)));
    ShrubShadowBlock *blocks = MemAlloc((unsigned int)(blockCount * sizeof(*blocks)));
    if (!pixels || !order || !blocks)
        goto cleanup;

    BoundingBox roots = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    for (int i = 0; i < count; i++)
    {
        const Vector3 p = records[i].position;
        // Preserve the existing treatment of invalid roots by leaving this
        // archetype on the CPU-visible fallback if a bad record is present.
        if (!isfinite(p.x) || !isfinite(p.y) || !isfinite(p.z))
            goto cleanup;
        roots.min = Vector3Min(roots.min, p);
        roots.max = Vector3Max(roots.max, p);
    }
    for (int i = 0; i < count; i++)
    {
        const Vector3 p = records[i].position;
        const uint32_t x = ShrubShadow_Quantize(p.x, roots.min.x, roots.max.x);
        const uint32_t z = ShrubShadow_Quantize(p.z, roots.min.z, roots.max.z);
        order[i] = (ShrubShadowEntry){ShrubShadow_SpreadBits(x) | (ShrubShadow_SpreadBits(z) << 1), i};
    }
    qsort(order, (size_t)count, sizeof(*order), ShrubShadow_CompareEntries);

    memset(pixels, 0, texelBytes);
    const NatureCasterMeshBounds meshBounds = Nature_GetCasterMeshBounds(mesh);
    for (int i = 0; i < count; i++)
    {
        const ShrubInstanceRecord *record = &records[order[i].source];
        float *dst = pixels + (size_t)i * 8u;
        memcpy(dst, record->packedTexel0, 4u * sizeof(float));
        memcpy(dst + 4, record->packedTexel1, 4u * sizeof(float));
        const Vector3 root = record->position;
        const float radius = meshBounds.radiusXZ * record->packedTexel1[0];
        const float heightScale = record->packedTexel1[1];
        const Vector3 low = {root.x - radius, root.y + meshBounds.minY * heightScale, root.z - radius};
        const Vector3 high = {root.x + radius, root.y + meshBounds.maxY * heightScale, root.z + radius};
        ShrubShadowBlock *block = &blocks[i / SHRUB_SHADOW_BLOCK_SIZE];
        if ((i % SHRUB_SHADOW_BLOCK_SIZE) == 0)
            *block = (ShrubShadowBlock){low, high};
        else
        {
            block->min = Vector3Min(block->min, low);
            block->max = Vector3Max(block->max, high);
        }
    }

    image.data = pixels;
    state->shadowTextures[archetype] = LoadTextureFromImage(image);
    if (state->shadowTextures[archetype].id != 0)
    {
        state->shadowBlocks[archetype] = blocks;
        blocks = NULL;
    }

cleanup:
    if (pixels)
        MemFree(pixels);
    if (order)
        MemFree(order);
    if (blocks)
        MemFree(blocks);
}

static void Shrub_PackInstance(const MapShrubPlacement *p, ShrubInstanceRecord *out)
{
    const Color tint = (p->foliageTint.a > 0) ? p->foliageTint : WHITE;
    const int packedRGB = ((int)tint.r << 16) | ((int)tint.g << 8) | (int)tint.b;
    const float scaleXZ = (isfinite(p->scaleXZ) && p->scaleXZ > 0.1f) ? p->scaleXZ : 1.0f;
    const float scaleY = (isfinite(p->scaleY) && p->scaleY > 0.1f) ? p->scaleY : 1.0f;
    float phase = isfinite(p->phase) ? (p->phase - floorf(p->phase)) : 0.0f;
    if (phase < 0.0f)
        phase += 1.0f;
    if (phase > 0.999f)
        phase = 0.999f;

    const float dSafe = isfinite(p->dryness) ? fminf(fmaxf(p->dryness, 0.0f), 1.0f) : 0.0f;
    const float sSafe = isfinite(p->scorch) ? fminf(fmaxf(p->scorch, 0.0f), 1.0f) : 0.0f;
    const float fSafe = isfinite(p->frost) ? fminf(fmaxf(p->frost, 0.0f), 1.0f) : 0.0f;
    const float dryQ = floorf(dSafe * 15.0f + 0.5f);
    const float scorchQ = floorf(sSafe * 15.0f + 0.5f);
    const float frostQ = floorf(fSafe * 15.0f + 0.5f);
    const float packedState = phase + dryQ * 16.0f + scorchQ * 256.0f + frostQ * 4096.0f;

    out->position = p->position;
    out->centerOffsetY = scaleY * 0.45f;
    out->boundRadius = fmaxf(scaleXZ, scaleY) * 1.15f;
    out->packedTexel0[0] = p->position.x;
    out->packedTexel0[1] = p->position.y;
    out->packedTexel0[2] = p->position.z;
    out->packedTexel0[3] = isfinite(p->rotationDeg) ? (p->rotationDeg * DEG2RAD) : 0.0f;
    out->packedTexel1[0] = scaleXZ;
    out->packedTexel1[1] = scaleY;
    out->packedTexel1[2] = packedState;
    out->packedTexel1[3] = (float)packedRGB;
}

#define SHRUB_HASH_MIN_BUCKETS 2048u
#define SHRUB_HASH_MAX_BUCKETS (1u << 22)

static inline unsigned int Shrub_CellHash(int gx, int gz, unsigned int bucketMask)
{
    const unsigned int h = ((unsigned int)gx * 73856093u) ^ ((unsigned int)gz * 19349663u);
    return Nature_HashU32(h) & bucketMask;
}

static bool Shrub_RockShelterBounds(const void *source, int id, InfluenceBounds *bounds)
{
    const MapRockItem *rock = (const MapRockItem *)source + id;
    if (rock->archetype == MAP_ROCK_SCREE) return false;
    const float reach = rock->radiusScale + 4.5f;
    if (reach < 0.0f) return false;
    const double pad = nextafterf(reach, INFINITY);
    *bounds = (InfluenceBounds){
        rock->position.x - pad, rock->position.z - pad,
        rock->position.x + pad, rock->position.z + pad
    };
    return true;
}

int MapFlora_GenerateShrubPlacements(
    MapShrubPlacement *outPlacements,
    const MapGroundSurface *ground,
    Vector3 groundCenter,
    MapShrubDistributionConfig config)
{
    if (!outPlacements || config.maxCount <= 0 || !ground)
        return 0;

    unsigned int rng = config.seed ? config.seed : 0x54B2A9u;
    unsigned int selectRng = rng ^ 0x9E3779B9u;
    const float minSpacing = (isfinite(config.minSpacing) && config.minSpacing > 0.25f) ? config.minSpacing : 2.20f;
    const float minSpacingSq = minSpacing * minSpacing;
    const float invCellSize = 1.0f / minSpacing;
    int count = 0;
    unsigned int accepted = 0;

    const float spanX = config.maxBounds.x - config.minBounds.x;
    const float spanZ = config.maxBounds.y - config.minBounds.y;
    if (!isfinite(spanX) || !isfinite(spanZ) || !(spanX > 1.0f) || !(spanZ > 1.0f) ||
        !isfinite(minSpacingSq) || (size_t)config.maxCount > UINT_MAX / sizeof(int))
        return 0;

    const bool useGrid = config.useStratifiedGrid ||
                         ((spanX * spanZ) > (float)config.maxCount * minSpacingSq * 2.5f);
    float gridStep = 1.0f;
    int cols = 1, rows = 1;
    uint64_t candidateCount = (uint64_t)config.maxCount * 28u;
    if (useGrid)
    {
        const float targetSamples = (float)config.maxCount * 8.0f;
        // Preserve the original float arithmetic for ordinary map sizes.
        float area = spanX * spanZ;
        if (!isfinite(area)) return 0;
        gridStep = fmaxf(minSpacing * 1.15f, sqrtf(area / fmaxf(targetSamples, 1.0f)));
        if (config.focalCount > 0 && gridStep > 10.0f) gridStep = 10.0f;
        const float cf = ceilf(spanX / gridStep), rf = ceilf(spanZ / gridStep);
        if (!isfinite(cf) || !isfinite(rf) || (double)cf > INT_MAX || (double)rf > INT_MAX)
            return 0;
        cols = cf > 1.0f ? (int)cf : 1;
        rows = rf > 1.0f ? (int)rf : 1;
        candidateCount = (uint64_t)cols * (uint64_t)rows;
    }
    if (candidateCount > INT_MAX) return 0;
    const int totalCandidates = (int)candidateCount;

    // Power-of-two table sized for the retained reservoir, bounded to 16 MiB.
    unsigned int bucketCount = SHRUB_HASH_MIN_BUCKETS;
    while (bucketCount < (unsigned int)config.maxCount && bucketCount < SHRUB_HASH_MAX_BUCKETS)
        bucketCount *= 2u;
    const unsigned int bucketMask = bucketCount - 1u;
    int *hashHeads = (int *)MemAlloc(bucketCount * (unsigned int)sizeof(int));
    int *hashNext = (int *)MemAlloc((unsigned int)config.maxCount * (unsigned int)sizeof(int));
    int *cellBucket = (int *)MemAlloc((unsigned int)config.maxCount * (unsigned int)sizeof(int));
    if (!hashHeads || !hashNext || !cellBucket)
    {
        if (hashHeads) MemFree(hashHeads);
        if (hashNext) MemFree(hashNext);
        if (cellBucket) MemFree(cellBucket);
        return 0;
    }
    memset(hashHeads, 0xff, (size_t)bucketCount * sizeof(int));

    InfluenceIndex rockShelterIndex = {0};
    if (config.rockCount >= 16)
    {
        int side = 8;
        while (side < 128 && side * side < config.rockCount) side *= 2;
        Influence_Build(&rockShelterIndex, config.rocks, config.rockCount, side, NULL,
                        Shrub_RockShelterBounds, 1048576u);
    }

    const int fc = (config.focalCount > 0) ? ((config.focalCount < 4) ? config.focalCount : 4) : 0;
    const float focalCoreR = (config.focalCoreRadius > 1.0f) ? config.focalCoreRadius : 55.0f;
    const float focalCoreRSq = focalCoreR * focalCoreR;

    for (int iter = 0; iter < totalCandidates; iter++)
    {
        if (!useGrid && count >= config.maxCount)
            break;

        float x, z;
        if (useGrid)
        {
            const int r = iter / cols;
            const int c = iter - r * cols;
            x = config.minBounds.x + ((float)c + 0.12f + 0.76f * Nature_Random01(&rng)) * gridStep;
            z = config.minBounds.y + ((float)r + 0.12f + 0.76f * Nature_Random01(&rng)) * gridStep;
            if (x > config.maxBounds.x || z > config.maxBounds.y)
                continue;
        }
        else
        {
            x = config.minBounds.x + Nature_Random01(&rng) * spanX;
            z = config.minBounds.y + Nature_Random01(&rng) * spanZ;
        }

        if (!isfinite(x) || !isfinite(z)) continue;
        Vector3 pos, normal;
        if (!MapProp_SampleGroundSurface(ground, groundCenter, x, z, &pos, &normal))
            continue;
        if (!isfinite(normal.y) || !isfinite(pos.x) || !isfinite(pos.y) || !isfinite(pos.z) ||
            normal.y < 0.68f || pos.y < -0.15f)
            continue;

        if (config.sampleWaterClearance)
        {
            const float clearance = config.sampleWaterClearance(x, z, config.ctx);
            if (clearance < 0.35f)
                continue;
        }

        float rockShelter = 0.0f;
        if (config.rocks && config.rockCount > 0)
        {
            bool insideRock = false;
            int candidateCount;
            const int *ids = Influence_Query(&rockShelterIndex, config.rocks, config.rockCount,
                                             x, z, false, &candidateCount);
            for (int r = 0; r < candidateCount; r++)
            {
                const MapRockItem *rk = &config.rocks[ids ? ids[r] : r];
                if (rk->archetype == MAP_ROCK_SCREE)
                    continue;
                const float leeMax = rk->radiusScale + 4.5f;
                const float dx = x - rk->position.x;
                if (dx > leeMax || dx < -leeMax)
                    continue;
                const float dz = z - rk->position.z;
                if (dz > leeMax || dz < -leeMax)
                    continue;
                const float d2 = dx * dx + dz * dz;
                const float minClear = rk->radiusScale * 0.95f + 0.45f;
                if (d2 < minClear * minClear)
                {
                    insideRock = true;
                    break;
                }
                if (d2 < leeMax * leeMax)
                {
                    const float w = 1.0f - (sqrtf(d2) - minClear) / fmaxf(leeMax - minClear, 0.5f);
                    if (w > rockShelter)
                        rockShelter = w;
                }
            }
            if (insideRock)
                continue;
        }

        float focalBoost = 1.0f;
        if (fc > 0)
        {
            float minFocalD2 = 1e20f;
            for (int f = 0; f < fc; f++)
            {
                const float fdx = x - config.focalPoints[f].x;
                const float fdz = z - config.focalPoints[f].y;
                const float d2 = fdx * fdx + fdz * fdz;
                if (d2 < minFocalD2)
                    minFocalD2 = d2;
            }
            focalBoost = (minFocalD2 > focalCoreRSq) ? 0.28f : 1.45f;
        }

        float density = (0.09f + rockShelter * 0.86f) * focalBoost;
        if (config.customDensityFn)
        {
            const float custom = config.customDensityFn(x, z, config.ctx);
            if (!isfinite(custom) || custom <= 0.0f)
                continue;
            density *= custom;
        }
        if (Nature_Random01(&rng) > fminf(1.0f, density))
            continue;

        // 2D spatial hash check for minimum spacing (expected short chains).
        const float cellX = floorf(x * invCellSize), cellZ = floorf(z * invCellSize);
        if (!isfinite(cellX) || !isfinite(cellZ) ||
            (double)cellX < (double)INT_MIN + 1.0 || (double)cellX > (double)INT_MAX - 1.0 ||
            (double)cellZ < (double)INT_MIN + 1.0 || (double)cellZ > (double)INT_MAX - 1.0) continue;
        const int gx = (int)cellX;
        const int gz = (int)cellZ;
        bool tooClose = false;
        for (int oz = -1; oz <= 1 && !tooClose; oz++)
        {
            for (int ox = -1; ox <= 1 && !tooClose; ox++)
            {
                int idx = hashHeads[Shrub_CellHash(gx + ox, gz + oz, bucketMask)];
                while (idx >= 0)
                {
                    const float dx = x - outPlacements[idx].position.x;
                    const float dz = z - outPlacements[idx].position.z;
                    if (dx * dx + dz * dz < minSpacingSq)
                    {
                        tooClose = true;
                        break;
                    }
                    idx = hashNext[idx];
                }
            }
        }
        if (tooClose)
            continue;

        const float roll = Nature_Random01(&rng);
        MapShrubArchetype arch = MAP_SHRUB_LUSH_AZALEA;
        float dry = 0.0f, scorch = 0.0f, frost = 0.0f;
        Color fTint = WHITE;

        if (config.volcanicWeight > 0.45f)
        {
            if (roll < 0.45f)
            {
                arch = MAP_SHRUB_GNARLED_DEADWOOD;
                scorch = 0.55f + 0.35f * Nature_Random01(&rng);
                dry = 0.90f;
            }
            else if (roll < 0.80f)
            {
                arch = MAP_SHRUB_DESERT_SAGE;
                dry = 0.85f;
                scorch = 0.22f * Nature_Random01(&rng);
                fTint = (Color){185, 178, 162, 255};
            }
            else
            {
                arch = MAP_SHRUB_XERIC_THORN;
                dry = 0.88f;
                scorch = 0.18f;
                fTint = (Color){176, 158, 122, 255};
            }
        }
        else if (config.alpineWeight > 0.45f)
        {
            arch = (roll < 0.78f) ? MAP_SHRUB_ALPINE_JUNIPER : MAP_SHRUB_GNARLED_DEADWOOD;
            frost = 0.68f + 0.30f * Nature_Random01(&rng);
            dry = 0.25f;
            fTint = (Color){210, 228, 238, 255};
        }
        else if (config.aridWeight > 0.45f)
        {
            dry = 0.78f + 0.20f * Nature_Random01(&rng);
            if (roll < 0.24f)
            {
                arch = MAP_SHRUB_PRICKLY_PEAR;
                dry = 0.52f + 0.25f * Nature_Random01(&rng);
                fTint = (Color){216, 232, 188, 255};
            }
            else if (roll < 0.50f)
            {
                arch = MAP_SHRUB_XERIC_THORN;
                fTint = (Color){218, 206, 156, 255};
            }
            else if (roll < 0.76f)
            {
                arch = MAP_SHRUB_DESERT_SAGE;
                fTint = (Color){222, 226, 210, 255};
            }
            else if (roll < 0.90f)
            {
                arch = MAP_SHRUB_ARID_AGAVE;
                fTint = (Color){192, 218, 174, 255};
            }
            else
            {
                arch = MAP_SHRUB_GNARLED_DEADWOOD;
                fTint = (Color){204, 188, 166, 255};
            }
        }
        else if (config.metallicWeight > 0.45f)
        {
            if (roll < 0.25f)
                arch = MAP_SHRUB_LUSH_AZALEA;
            else if (roll < 0.48f)
                arch = MAP_SHRUB_MEADOW_HAWTHORN;
            else if (roll < 0.68f)
                arch = MAP_SHRUB_MEADOW_DOG_ROSE;
            else if (roll < 0.85f)
                arch = MAP_SHRUB_XERIC_THORN;
            else
                arch = MAP_SHRUB_PRICKLY_PEAR;
            dry = 0.30f + 0.25f * Nature_Random01(&rng);
            fTint = (Color){218, 222, 192, 255};
        }
        else
        {
            if (roll < 0.18f)
                arch = MAP_SHRUB_LUSH_AZALEA;
            else if (roll < 0.36f)
                arch = MAP_SHRUB_MEADOW_HAWTHORN;
            else if (roll < 0.52f)
                arch = MAP_SHRUB_MEADOW_LILAC;
            else if (roll < 0.70f)
                arch = MAP_SHRUB_MEADOW_DOG_ROSE;
            else if (roll < 0.86f)
                arch = MAP_SHRUB_MEADOW_ELDERBERRY;
            else
                arch = MAP_SHRUB_MEADOW_ROWAN;
            fTint = (Color){226, 242, 212, 255};
        }

        const MapShrubPlacement cand = {
            .position = pos,
            .scaleXZ = 0.82f + 0.48f * Nature_Random01(&rng),
            .scaleY = 0.80f + 0.44f * Nature_Random01(&rng),
            .rotationDeg = Nature_Random01(&rng) * 360.0f,
            .phase = Nature_Random01(&rng),
            .dryness = dry,
            .scorch = scorch,
            .frost = frost,
            .foliageTint = fTint,
            .accentTint = WHITE,
            .archetype = arch,
        };

        accepted++;
        if (count < config.maxCount)
        {
            const int idx = count++;
            outPlacements[idx] = cand;
            const unsigned int b = Shrub_CellHash(gx, gz, bucketMask);
            cellBucket[idx] = (int)b;
            hashNext[idx] = hashHeads[b];
            hashHeads[b] = idx;
        }
        else
        {
            const unsigned int slot = (unsigned int)(((uint64_t)Nature_NextRandom(&selectRng) * (uint64_t)accepted) >> 32);
            if (slot < (unsigned int)config.maxCount)
            {
                // Keep spatial hash consistent when reservoir sampling replaces an existing shrub
                int *pp = &hashHeads[cellBucket[slot]];
                while (*pp >= 0)
                {
                    if (*pp == (int)slot)
                    {
                        *pp = hashNext[slot];
                        break;
                    }
                    pp = &hashNext[*pp];
                }
                outPlacements[slot] = cand;
                const unsigned int b = Shrub_CellHash(gx, gz, bucketMask);
                cellBucket[slot] = (int)b;
                hashNext[slot] = hashHeads[b];
                hashHeads[b] = (int)slot;
            }
        }
    }

    MemFree(hashHeads);
    MemFree(hashNext);
    MemFree(cellBucket);
    Influence_Clear(&rockShelterIndex);
    return count;
}

static InfluenceIndex s_shrubInfluence;

static float Shrub_InfluenceRadius(const MapShrubPlacement *shrub)
{
    return shrub->scaleXZ * 1.45f + 0.85f;
}

static bool Shrub_InfluenceBounds(const void *source, int id, InfluenceBounds *bounds)
{
    const MapShrubPlacement *shrub = (const MapShrubPlacement *)source + id;
    const float radius = Shrub_InfluenceRadius(shrub);
    if (!isfinite(radius) || radius <= 0.0f) return false;
    const double reach = nextafterf(radius, INFINITY);
    *bounds = (InfluenceBounds){
        shrub->position.x - reach, shrub->position.z - reach,
        shrub->position.x + reach, shrub->position.z + reach
    };
    return true;
}

bool MapFlora_BeginShrubInfluenceIndex(const MapShrubPlacement *shrubs, int count)
{
    int side = 8;
    while (side < 128 && side * side < count) side *= 2;
    return Influence_Build(&s_shrubInfluence, shrubs, count, side, NULL,
                           Shrub_InfluenceBounds, 1048576u);
}

void MapFlora_EndShrubInfluenceIndex(void)
{
    Influence_Clear(&s_shrubInfluence);
}

float MapFlora_EvaluateShrubUnderstorey(
    float x, float z,
    const MapShrubPlacement *shrubs,
    int shrubCount)
{
    if (!shrubs || shrubCount <= 0 || !isfinite(x) || !isfinite(z))
        return 0.0f;
    float best = 0.0f;
    int candidateCount;
    const int *ids = Influence_Query(&s_shrubInfluence, shrubs, shrubCount, x, z,
                                     false, &candidateCount);
    for (int i = 0; i < candidateCount; i++)
    {
        const MapShrubPlacement *shrub = &shrubs[ids ? ids[i] : i];
        const float maxR = Shrub_InfluenceRadius(shrub);
        if (!isfinite(maxR) || maxR <= 0.0f) continue;
        const float dx = x - shrub->position.x;
        if (fabsf(dx) >= maxR)
            continue;
        const float dz = z - shrub->position.z;
        if (fabsf(dz) >= maxR)
            continue;
        const float d2 = dx * dx + dz * dz;
        if (d2 < maxR * maxR)
        {
            const float w = 1.0f - sqrtf(d2) / maxR;
            if (w > best)
                best = w;
            if (best == 1.0f) return best;
        }
    }
    return best;
}

MapShrubSystem MapProp_CreateShrubSystem(
    const MapShrubPlacement *placements, int count,
    const MapGroundSurface *ground, Vector3 worldCenter,
    float drawDistance)
{
    MapShrubSystem sys = {0};
    if (!placements || count <= 0)
        return sys;

    sys.drawDistance = (isfinite(drawDistance) && drawDistance > 10.0f) ? drawDistance : 95.0f;
    sys.lodDistance = 28.0f;

    Shader sh = Shrub_GetShader();
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault())
        return sys;

    ShrubInternalState *state = (ShrubInternalState *)MemAlloc((unsigned int)sizeof(ShrubInternalState));
    if (!state)
        return sys;
    memset(state, 0, sizeof(*state));

    int typeCounts[MAP_SHRUB_ARCHETYPE_COUNT] = {0};
    for (int i = 0; i < count; i++)
    {
        const int a = (int)placements[i].archetype;
        if (a >= 0 && a < MAP_SHRUB_ARCHETYPE_COUNT)
            typeCounts[a]++;
    }

    for (int a = 0; a < MAP_SHRUB_ARCHETYPE_COUNT; a++)
    {
        const int typeCount = typeCounts[a];
        if (typeCount <= 0)
            continue;

        const size_t rowsWide = ((size_t)typeCount + 255u) / 256u;
        if (rowsWide > UINT_MAX / (512u * 4u * sizeof(float)) ||
            (size_t)typeCount > UINT_MAX / sizeof(ShrubInstanceRecord)) continue;
        const int rows = (int)rowsWide;
        Mesh m0 = Shrub_BuildArchetypeMesh((MapShrubArchetype)a, 0);
        Mesh m1 = Shrub_BuildArchetypeMesh((MapShrubArchetype)a, 1);
        if (!m0.vertices || !m1.vertices)
        {
            if (m0.vertices)
                UnloadMesh(m0);
            if (m1.vertices)
                UnloadMesh(m1);
            continue;
        }

        const size_t scratchFloats = (size_t)512 * (size_t)rows * 4u;

        ShrubInstanceRecord *recs = (ShrubInstanceRecord *)MemAlloc((unsigned int)((size_t)typeCount * sizeof(ShrubInstanceRecord)));
        float *scratch0 = (float *)MemAlloc((unsigned int)(scratchFloats * sizeof(float)));
        float *scratch1 = (float *)MemAlloc((unsigned int)(scratchFloats * sizeof(float)));
        if (!recs || !scratch0 || !scratch1)
        {
            if (recs)
                MemFree(recs);
            if (scratch0)
                MemFree(scratch0);
            if (scratch1)
                MemFree(scratch1);
            UnloadMesh(m0);
            UnloadMesh(m1);
            continue;
        }
        memset(scratch0, 0, scratchFloats * sizeof(float));
        memset(scratch1, 0, scratchFloats * sizeof(float));

        int k = 0;
        for (int i = 0; i < count; i++)
        {
            if (placements[i].archetype != (MapShrubArchetype)a)
                continue;
            MapShrubPlacement p = placements[i];
            if (ground && ground->ready)
            {
                Vector3 gp, gn;
                if (MapProp_SampleGroundSurface(ground, worldCenter, p.position.x, p.position.z, &gp, &gn))
                    p.position.y = gp.y - 0.03f;
            }
            Shrub_PackInstance(&p, &recs[k]);
            memcpy(scratch0 + (size_t)k * 8u, recs[k].packedTexel0, 4u * sizeof(float));
            memcpy(scratch0 + (size_t)k * 8u + 4u, recs[k].packedTexel1, 4u * sizeof(float));
            k++;
        }

        Image img0 = {
            .data = scratch0,
            .width = 512,
            .height = rows,
            .mipmaps = 1,
            .format = PIXELFORMAT_UNCOMPRESSED_R32G32B32A32,
        };
        Texture2D tex0 = LoadTextureFromImage(img0);
        Image img1 = img0;
        img1.data = scratch1; // Match the persistent CPU mirror from the first frame.
        Texture2D tex1 = LoadTextureFromImage(img1);
        if (tex0.id == 0 || tex1.id == 0)
        {
            if (tex0.id != 0)
                UnloadTexture(tex0);
            if (tex1.id != 0)
                UnloadTexture(tex1);
            MemFree(recs);
            MemFree(scratch0);
            MemFree(scratch1);
            UnloadMesh(m0);
            UnloadMesh(m1);
            continue;
        }
        SetTextureFilter(tex0, TEXTURE_FILTER_POINT);
        SetTextureWrap(tex0, TEXTURE_WRAP_CLAMP);
        SetTextureFilter(tex1, TEXTURE_FILTER_POINT);
        SetTextureWrap(tex1, TEXTURE_WRAP_CLAMP);

        sys.lod0Models[a] = LoadModelFromMesh(m0);
        sys.lod1Models[a] = LoadModelFromMesh(m1);
        if (sys.lod0Models[a].materialCount > 0)
            sys.lod0Models[a].materials[0].shader = sh;
        if (sys.lod1Models[a].materialCount > 0)
            sys.lod1Models[a].materials[0].shader = sh;
        sys.instanceTextures[a][0] = tex0;
        sys.instanceTextures[a][1] = tex1;
        sys.modelLoaded[a] = true;
        sys.totalCounts[a] = typeCount;
        sys.visibleCounts[a][0] = typeCount;
        sys.visibleCounts[a][1] = 0;

        state->records[a] = recs;
        state->blocks[a] = Shrub_BuildCullBlocks(recs, typeCount);
        state->uploadScratch[a][0] = scratch0;
        state->uploadScratch[a][1] = scratch1;
        state->texRows[a] = rows;
        if (!Nature_UseLegacyCasterPath())
            ShrubShadow_Build(state, a, recs, typeCount, &m1, img0);

    }

    bool anyLoaded = false;
    for (int a = 0; a < MAP_SHRUB_ARCHETYPE_COUNT; ++a)
        anyLoaded |= sys.modelLoaded[a];
    if (!anyLoaded) {
        MemFree(state);
        return (MapShrubSystem){0};
    }
    sys.internalState = state;
    sys.ready = true;
    return sys;
}

// Instance atlas: 256 records/row (two RGBA32F texels per record).
// CPU staging mirrors the uploaded texture. Only changed rows need uploading.
static void Shrub_UploadDirtyRows(Texture2D tex, const float *pixels, int first, int last)
{
    if (first > last || tex.id == 0) return;
    // Some custom backends may only support row-zero subimage uploads.
#if defined(MAP_VEGETATION_UPLOAD_FROM_ZERO) && MAP_VEGETATION_UPLOAD_FROM_ZERO
    const int y0 = 0;
#else
    const int y0 = first / 256;
#endif
    const int y1 = last / 256;
    const Rectangle rec = {0.0f, (float)y0, 512.0f, (float)(y1 - y0 + 1)};
    UpdateTextureRec(tex, rec, pixels + (size_t)y0 * 512u * 4u);
}

void MapProp_PrepareShrubSystem(MapShrubSystem *sys, Vector3 worldOffset)
{
    if (!sys || !sys->ready || !sys->internalState)
        return;

    ShrubInternalState *state = (ShrubInternalState *)sys->internalState;
    const int quality = GfxQuality_Get();
    const int sw = GetScreenWidth();
    const int sh = GetScreenHeight();

    if (state->prepared &&
        state->preparedQuality == quality &&
        state->preparedDrawDistance == sys->drawDistance &&
        state->preparedLodDistance == sys->lodDistance &&
        state->preparedScreenW == sw &&
        state->preparedScreenH == sh &&
        state->preparedCamera.projection == camera.projection &&
        Vector3DistanceSqr(state->preparedCamera.position, camera.position) < 0.0049f &&
        Vector3DistanceSqr(state->preparedCamera.target, camera.target) < 0.0049f &&
        Vector3DistanceSqr(state->preparedCamera.up, camera.up) < 0.0001f &&
        state->preparedOffset.x == worldOffset.x &&
        state->preparedOffset.y == worldOffset.y &&
        state->preparedOffset.z == worldOffset.z &&
        fabsf(state->preparedCamera.fovy - camera.fovy) < 0.05f)
    {
        return;
    }

    Nature_RefreshFrustumCache();

    const float rangeScale = (quality >= GFX_HIGH) ? 1.0f : ((quality == GFX_MED) ? 0.85f : 0.72f);
    const float lodScale = (quality >= GFX_HIGH) ? 1.0f : ((quality == GFX_MED) ? 0.82f : 0.65f);
    const float fdx = camera.position.x - camera.target.x;
    const float fdz = camera.position.z - camera.target.z;
    const float focalDist = sqrtf(fdx * fdx + fdz * fdz);
    const float zoomFactor = (camera.projection == CAMERA_ORTHOGRAPHIC)
                                 ? 1.0f
                                 : (tanf(22.5f * DEG2RAD) / fmaxf(tanf(camera.fovy * 0.5f * DEG2RAD), 0.15f));
    const float maxDist = sys->drawDistance * rangeScale;
    const float maxDistSq = maxDist * maxDist;
    const float lodDist = focalDist + sys->lodDistance * lodScale * zoomFactor;
    const float lodDistSq = lodDist * lodDist;
    const float camX = camera.position.x;
    const float camY = camera.position.y;
    const float camZ = camera.position.z;

    for (int a = 0; a < MAP_SHRUB_ARCHETYPE_COUNT; a++)
    {
        if (!sys->modelLoaded[a] || sys->totalCounts[a] <= 0 || !state->records[a])
            continue;

        int vis0 = 0;
        int vis1 = 0;
        int firstDirty[2] = {sys->totalCounts[a], sys->totalCounts[a]};
        int lastDirty[2] = {-1, -1};
        float *restrict dst0 = state->uploadScratch[a][0];
        float *restrict dst1 = state->uploadScratch[a][1];
        const ShrubInstanceRecord *restrict recs = state->records[a];
        const int total = sys->totalCounts[a];

        const ShrubCullBlock *blocks = state->blocks[a];
        for (int i = 0; i < total; i++)
        {
            if (blocks && (i % SHRUB_CULL_BLOCK_SIZE) == 0 &&
                Shrub_BlockOutsideDistance(&blocks[i / SHRUB_CULL_BLOCK_SIZE], worldOffset,
                                           camera.position, maxDistSq)) {
                const int remaining = total - i;
                i += (remaining < SHRUB_CULL_BLOCK_SIZE ? remaining : SHRUB_CULL_BLOCK_SIZE) - 1;
                continue;
            }
            const float wx = recs[i].position.x + worldOffset.x;
            const float wy = recs[i].position.y + worldOffset.y;
            const float wz = recs[i].position.z + worldOffset.z;
            if (!isfinite(wx) || !isfinite(wy) || !isfinite(wz)) continue;
            const float dx = wx - camX;
            const float dy = wy - camY;
            const float dz = wz - camZ;
            const float distSq = dx * dx + dy * dy + dz * dz;
            if (distSq > maxDistSq)
                continue;

            const Vector3 sphereCenter = {wx, wy + recs[i].centerOffsetY, wz};
            if (!Nature_IsChunkVisibleFast(sphereCenter, recs[i].boundRadius))
                continue;

            const int lod = distSq <= lodDistSq ? 0 : 1;
            const int slot = lod == 0 ? vis0++ : vis1++;
            float *dst = (lod == 0 ? dst0 : dst1) + (size_t)slot * 8u;
            if (memcmp(dst, recs[i].packedTexel0, 4u * sizeof(float)) != 0 ||
                memcmp(dst + 4, recs[i].packedTexel1, 4u * sizeof(float)) != 0)
            {
                memcpy(dst, recs[i].packedTexel0, 4u * sizeof(float));
                memcpy(dst + 4, recs[i].packedTexel1, 4u * sizeof(float));
                if (slot < firstDirty[lod]) firstDirty[lod] = slot;
                lastDirty[lod] = slot; // slots are emitted in increasing order per LOD
            }
        }
        sys->visibleCounts[a][0] = vis0;
        sys->visibleCounts[a][1] = vis1;
        Shrub_UploadDirtyRows(sys->instanceTextures[a][0], dst0, firstDirty[0], lastDirty[0]);
        Shrub_UploadDirtyRows(sys->instanceTextures[a][1], dst1, firstDirty[1], lastDirty[1]);

    }

    state->prepared = true;
    state->preparedCamera = camera;
    state->preparedOffset = worldOffset;
    state->preparedQuality = quality;
    state->preparedDrawDistance = sys->drawDistance;
    state->preparedLodDistance = sys->lodDistance;
    state->preparedScreenW = sw;
    state->preparedScreenH = sh;
}

static inline void Shrub_DrawMeshInstanced(const Mesh *mesh, int count)
{
    if (!mesh || count <= 0)
        return;
    rlEnableVertexArray(mesh->vaoId);
    if (mesh->indices)
        rlDrawVertexArrayElementsInstanced(0, mesh->triangleCount * 3, NULL, count);
    else
        rlDrawVertexArrayInstanced(0, mesh->vertexCount, count);
    rlDisableVertexArray();
}

void MapProp_DrawShrubSystem(const MapShrubSystem *sys, Vector3 worldOffset,
                             float time, Vector2 windDirection, float windStrength)
{
    if (!sys || !sys->ready)
        return;

    bool anyVisible = false;
    for (int a = 0; a < MAP_SHRUB_ARCHETYPE_COUNT; a++)
    {
        if (sys->modelLoaded[a] && (sys->visibleCounts[a][0] > 0 || sys->visibleCounts[a][1] > 0))
        {
            anyVisible = true;
            break;
        }
    }
    if (!anyVisible)
        return;

    Shader sh = Shrub_GetShader();
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault())
        return;

    Nature_BeginWindReceiverShader(sh);
    Nature_UpdateShader(sh, time, windDirection, windStrength,
                        false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
    if (s_shrubLocWorldOffset >= 0)
        SetShaderValue(sh, s_shrubLocWorldOffset, &worldOffset, SHADER_UNIFORM_VEC3);

    const Matrix lightVP = EnvShadow_GetLightVP();
    const Matrix staticLightVP = EnvShadow_GetStaticLightVP();
    if (s_shrubLocLightVP >= 0)
        SetShaderValueMatrix(sh, s_shrubLocLightVP, lightVP);
    if (s_shrubLocStaticLightVP >= 0)
        SetShaderValueMatrix(sh, s_shrubLocStaticLightVP, staticLightVP);
    MapShadow_UpdateShader(sh);

    const Matrix mvp = MatrixMultiply(MatrixMultiply(rlGetMatrixTransform(), rlGetMatrixModelview()), rlGetMatrixProjection());
    SetShaderValueMatrix(sh, sh.locs[SHADER_LOC_MATRIX_MVP], mvp);

    if (s_shrubLocInstTex >= 0)
    {
        int unit0 = 0;
        SetShaderValue(sh, s_shrubLocInstTex, &unit0, SHADER_UNIFORM_INT);
    }

    rlDisableBackfaceCulling();
    for (int a = 0; a < MAP_SHRUB_ARCHETYPE_COUNT; a++)
    {
        if (!sys->modelLoaded[a])
            continue;
        for (int lod = 0; lod < 2; lod++)
        {
            const int visCount = sys->visibleCounts[a][lod];
            if (visCount <= 0 || sys->instanceTextures[a][lod].id == 0)
                continue;
            const Model *mdl = (lod == 0) ? &sys->lod0Models[a] : &sys->lod1Models[a];
            if (mdl->meshCount < 1 || !mdl->meshes)
                continue;
            rlActiveTextureSlot(0);
            rlEnableTexture(sys->instanceTextures[a][lod].id);
            Shrub_DrawMeshInstanced(&mdl->meshes[0], visCount);
        }
    }
    rlActiveTextureSlot(0);
    rlDisableTexture();
    rlEnableBackfaceCulling();
    Nature_EndWindReceiverShader();
}

static Shader s_shrubShadowShader = {0};
static unsigned int s_shrubShadowShaderId = 0;
static int s_shrubShadowLocInstTex = -1;
static int s_shrubShadowLocBaseOffset = -1;
static int s_shrubShadowLocWorldOffset = -1;

static bool ShrubShadow_BlockCulled(const MapPropViewFrustum *frustum, const ShrubShadowBlock *block,
                                    Vector3 offset, float maxBend, float seismicAmplitude)
{
    Vector3 low = Vector3Add(block->min, offset);
    Vector3 high = Vector3Add(block->max, offset);
    low.y -= 0.14f * maxBend * maxBend + 0.12f * seismicAmplitude;
    high.y += 1.92f * seismicAmplitude;
    const Vector3 halfHigh = Vector3Scale(high, 0.5f);
    const Vector3 halfLow = Vector3Scale(low, 0.5f);
    const Vector3 center = Vector3Add(halfHigh, halfLow);
    const Vector3 radii = Vector3Subtract(halfHigh, halfLow);
    const Vector3 extent = {radii.x + maxBend + 0.01f, radii.y + 0.01f, radii.z + maxBend + 0.01f};
    return MapProp_FrustumCullsAABB(frustum, center, extent);
}

void MapProp_DrawShrubShadowCasters(const MapShrubSystem *sys, Vector3 worldOffset,
                                    float time, Vector2 windDirection, float windStrength)
{
    if (!sys || !sys->ready || GfxQuality_Get() < GFX_HIGH)
        return;

    const ShrubInternalState *state = sys->internalState;
    bool anyShadow = false;
    for (int a = 0; a < MAP_SHRUB_ARCHETYPE_COUNT; a++)
    {
        if (sys->modelLoaded[a] &&
            ((state && state->shadowTextures[a].id != 0) ||
             (sys->visibleCounts[a][0] > 0 && sys->instanceTextures[a][0].id != 0)))
        {
            anyShadow = true;
            break;
        }
    }
    if (!anyShadow)
    {
        if (Nature_ShouldTraceCasters())
            Nature_TraceCasters("shrub", (NatureCasterCounters){0});
        return;
    }

    s_shrubShadowShader = ResourceManager_LoadShader("maps/toolkit/shaders/shrub_shadow_instanced.vs",
                                                     "maps/toolkit/shaders/nature_shadow.fs");
    if (s_shrubShadowShader.id == 0 || s_shrubShadowShader.id == rlGetShaderIdDefault())
        return;
    if (s_shrubShadowShaderId != s_shrubShadowShader.id)
    {
        s_shrubShadowLocInstTex = GetShaderLocation(s_shrubShadowShader, "u_shrubInstanceTex");
        s_shrubShadowLocBaseOffset = GetShaderLocation(s_shrubShadowShader, "u_instanceBaseOffset");
        s_shrubShadowLocWorldOffset = GetShaderLocation(s_shrubShadowShader, "u_worldOffset");
        s_shrubShadowShaderId = s_shrubShadowShader.id;
    }

    Nature_BeginWindReceiverShader(s_shrubShadowShader);
    Nature_UpdateShadowShader(s_shrubShadowShader, time, windDirection, windStrength,
                              false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
    rlDisableBackfaceCulling();
    if (s_shrubShadowLocInstTex >= 0)
    {
        int unit0 = 0;
        SetShaderValue(s_shrubShadowShader, s_shrubShadowLocInstTex, &unit0, SHADER_UNIFORM_INT);
    }
    // New shadow VS evaluates deformation in absolute world coordinates.
    // Preserve the old local-space MVP only when loading a legacy shader.
    const Matrix lightVP = EnvShadow_GetLightVP();
    Matrix mvp = lightVP;
    if (s_shrubShadowLocWorldOffset >= 0)
        SetShaderValue(s_shrubShadowShader, s_shrubShadowLocWorldOffset, &worldOffset, SHADER_UNIFORM_VEC3);
    else
        mvp = MatrixMultiply(MatrixTranslate(worldOffset.x, worldOffset.y, worldOffset.z), mvp);
    SetShaderValueMatrix(s_shrubShadowShader, s_shrubShadowShader.locs[SHADER_LOC_MATRIX_MVP], mvp);
    const MapPropViewFrustum frustum = Nature_CasterFrustum(lightVP);
    const float seismicAmplitude = Nature_CasterSeismicAmplitude();
    const float maxBend = fmaxf(kNatureInteractionMaxBend * 0.72f, 0.04f);
    NatureCasterCounters counters = {0};

    for (int a = 0; a < MAP_SHRUB_ARCHETYPE_COUNT; a++)
    {
        if (!sys->modelLoaded[a] || sys->lod1Models[a].meshCount < 1 || !sys->lod1Models[a].meshes)
            continue;
        if (state && state->shadowTextures[a].id != 0 && s_shrubShadowLocBaseOffset >= 0)
        {
            rlActiveTextureSlot(0);
            rlEnableTexture(state->shadowTextures[a].id);
            const int count = sys->totalCounts[a];
            const int blockCount = 1 + (count - 1) / SHRUB_SHADOW_BLOCK_SIZE;
            int runStart = -1;
            for (int b = 0; b <= blockCount; b++)
            {
                const int first = b < blockCount ? b * SHRUB_SHADOW_BLOCK_SIZE : count;
                if (b < blockCount && !ShrubShadow_BlockCulled(&frustum,
                        &state->shadowBlocks[a][b], worldOffset, maxBend, seismicAmplitude))
                {
                    if (runStart < 0)
                        runStart = first;
                }
                else if (runStart >= 0)
                {
                    SetShaderValue(s_shrubShadowShader, s_shrubShadowLocBaseOffset, &runStart, SHADER_UNIFORM_INT);
                    Shrub_DrawMeshInstanced(&sys->lod1Models[a].meshes[0], first - runStart);
                    counters.lightSpace += (unsigned int)(first - runStart);
                    counters.draws++;
                    runStart = -1;
                }
            }
            continue;
        }
        const int visCount = sys->visibleCounts[a][0];
        if (visCount <= 0 || sys->instanceTextures[a][0].id == 0)
            continue;
        rlActiveTextureSlot(0);
        rlEnableTexture(sys->instanceTextures[a][0].id);
        if (s_shrubShadowLocBaseOffset >= 0)
        {
            const int zero = 0;
            SetShaderValue(s_shrubShadowShader, s_shrubShadowLocBaseOffset, &zero, SHADER_UNIFORM_INT);
        }
        Shrub_DrawMeshInstanced(&sys->lod1Models[a].meshes[0], visCount);
        counters.fallback += (unsigned int)visCount;
        counters.draws++;
    }
    if (Nature_ShouldTraceCasters())
        Nature_TraceCasters("shrub", counters);
    rlActiveTextureSlot(0);
    rlDisableTexture();
    rlEnableBackfaceCulling();
    Nature_EndWindReceiverShader();
}

void MapProp_UnloadShrubSystem(MapShrubSystem *sys)
{
    if (!sys || !sys->ready)
        return;
    ShrubInternalState *state = (ShrubInternalState *)sys->internalState;
    for (int a = 0; a < MAP_SHRUB_ARCHETYPE_COUNT; a++)
    {
        if (sys->modelLoaded[a])
        {
            UnloadModel(sys->lod0Models[a]);
            UnloadModel(sys->lod1Models[a]);
            sys->lod0Models[a] = (Model){0};
            sys->lod1Models[a] = (Model){0};
            sys->modelLoaded[a] = false;
        }
        for (int lod = 0; lod < 2; lod++)
        {
            if (sys->instanceTextures[a][lod].id != 0)
            {
                UnloadTexture(sys->instanceTextures[a][lod]);
                sys->instanceTextures[a][lod] = (Texture2D){0};
            }
        }
        if (state)
        {
            if (state->shadowTextures[a].id != 0)
                UnloadTexture(state->shadowTextures[a]);
            if (state->shadowBlocks[a])
                MemFree(state->shadowBlocks[a]);
            if (state->blocks[a])
                MemFree(state->blocks[a]);
            if (state->records[a])
                MemFree(state->records[a]);
            if (state->uploadScratch[a][0])
                MemFree(state->uploadScratch[a][0]);
            if (state->uploadScratch[a][1])
                MemFree(state->uploadScratch[a][1]);
        }
        sys->totalCounts[a] = 0;
        sys->visibleCounts[a][0] = 0;
        sys->visibleCounts[a][1] = 0;
    }
    if (state)
    {
        MemFree(state);
        sys->internalState = NULL;
    }
    sys->ready = false;
}
