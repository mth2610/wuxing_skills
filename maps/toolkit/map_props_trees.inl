// Procedural 3D Xianxia & Alpine AAA Trees System (GPU-Instanced, 3-LOD, Indexed)
// Decoupled 3-Stage Botanical Pipeline:
//   Stage 1: TreeSkeleton  (Bishop Parallel-Transport Spline Sweep, Root Buttresses, Pipe-Model Order 0..3)
//   Stage 2: TreeCanopy    (Species Ellipsoidal Cloud Lobes, Spherized Normals, 3D Volumetric AO, Drop Rank)
//   Stage 3: TreeLeaf      (individual leaf and flower blades, plus conifer sprigs in a shared cutout atlas)
// Zero-Rebuild GPU Lush -> Autumn -> Withered -> Bare Dry / Scorched transitions.
// Included into map_props.c — not a standalone compilation unit.

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <string.h>

typedef struct
{
    Vector3 *pos;
    Vector3 *norm;
    Vector2 *uv;
    unsigned char *col;
    int count;
    int cap;
    bool failed;
    bool distant; // Simplified landmark silhouettes.
    int instanceLod; // Landmark geometry in the forest pipeline: 1..3, zero for a standalone tree.
    MapTreeBarkStyle barkStyle;
} TreeMeshBuilder;

static void TreeBuilder_Free(TreeMeshBuilder *b)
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
    *b = (TreeMeshBuilder){0};
}

static bool TreeBuilder_Init(TreeMeshBuilder *b, int maxVerts)
{
    if (!b || maxVerts <= 0 || (size_t)maxVerts > INT_MAX / sizeof(Vector3))
        return false;
    *b = (TreeMeshBuilder){0};
    b->pos = (Vector3 *)MemAlloc((unsigned int)maxVerts * (unsigned int)sizeof(Vector3));
    b->norm = (Vector3 *)MemAlloc((unsigned int)maxVerts * (unsigned int)sizeof(Vector3));
    b->uv = (Vector2 *)MemAlloc((unsigned int)maxVerts * (unsigned int)sizeof(Vector2));
    b->col = (unsigned char *)MemAlloc((unsigned int)maxVerts * 4u);
    if (!b->pos || !b->norm || !b->uv || !b->col)
    {
        TreeBuilder_Free(b);
        return false;
    }
    b->count = 0;
    b->cap = maxVerts;
    return true;
}

static void TreeBuilder_PushTri(TreeMeshBuilder *b,
                                Vector3 p0, Vector3 n0, Vector2 uv0, Color c0,
                                Vector3 p1, Vector3 n1, Vector2 uv1, Color c1,
                                Vector3 p2, Vector3 n2, Vector2 uv2, Color c2)
{
    if (!b || b->failed) return;
    const int maxCap = (int)(INT_MAX / sizeof(Vector3));
    if (b->count > maxCap - 3)
    {
        b->failed = true;
        return;
    }
    if (b->count + 3 > b->cap)
    {
        int newCap = b->cap ? b->cap : 4096;
        while (newCap < b->count + 3)
            newCap = newCap > maxCap / 2 ? maxCap : newCap * 2;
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

static inline int Tree_FastQuantize(float v, float scale)
{
    const float s = v * scale;
    if (!(s > (float)INT_MIN)) return INT_MIN;
    if (s >= (float)INT_MAX) return INT_MAX;
    return (int)(s >= 0.0f ? (s + 0.5f) : (s - 0.5f));
}

static inline unsigned int Tree_HashVertKey(Vector3 p, Vector3 n, Vector2 uv, const unsigned char c[4])
{
    unsigned int h = 2166136261u;
    h = (h ^ (unsigned int)Tree_FastQuantize(p.x, 2000.0f)) * 16777619u;
    h = (h ^ (unsigned int)Tree_FastQuantize(p.y, 2000.0f)) * 16777619u;
    h = (h ^ (unsigned int)Tree_FastQuantize(p.z, 2000.0f)) * 16777619u;
    h = (h ^ (unsigned int)Tree_FastQuantize(n.x, 250.0f)) * 16777619u;
    h = (h ^ (unsigned int)Tree_FastQuantize(n.y, 250.0f)) * 16777619u;
    h = (h ^ (unsigned int)Tree_FastQuantize(n.z, 250.0f)) * 16777619u;
    h = (h ^ (unsigned int)Tree_FastQuantize(uv.x, 500.0f)) * 16777619u;
    h = (h ^ (unsigned int)Tree_FastQuantize(uv.y, 500.0f)) * 16777619u;
    const unsigned int colPacked = ((unsigned int)c[0]) | ((unsigned int)c[1] << 8u) |
                                   ((unsigned int)c[2] << 16u) | ((unsigned int)c[3] << 24u);
    return (h ^ colPacked) * 16777619u;
}

static inline bool Tree_VertEqual(const TreeMeshBuilder *b, int a, int idx,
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

static Mesh TreeBuilder_ToMeshEx(TreeMeshBuilder *b, int *outBarkIndexCount)
{
    Mesh m = {0};
    if (outBarkIndexCount)
        *outBarkIndexCount = 0;
    if (!b || b->failed || b->count < 3 || (size_t)b->count > INT_MAX / sizeof(Vector3))
        return m;

    int hashSize = 1;
    while (hashSize < b->count * 2)
        hashSize <<= 1;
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
            const unsigned int h = Tree_HashVertKey(b->pos[i], b->norm[i], b->uv[i], &b->col[i * 4]) & mask;
            int found = -1;
            for (int cur = buckets[h]; cur >= 0; cur = next[cur])
            {
                if (Tree_VertEqual(b, i, cur, uPos, uNorm, uUv, uCol))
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
        // Partition triangle indices: [0..barkIdx) solid opaque bark/fruit (Early-Z, no discard),
        // [barkIdx..b->count) cutout foliage. Only needed when caller requests the split offset.
        if (outBarkIndexCount)
        {
            unsigned short *part = (unsigned short *)MemAlloc((unsigned int)b->count * (unsigned int)sizeof(unsigned short));
            if (part)
            {
                int barkW = 0;
                const int triCount = b->count / 3;
                for (int t = 0; t < triCount; t++)
                {
                    const int k = t * 3;
                    const unsigned short i0 = indices[k + 0];
                    const unsigned short i1 = indices[k + 1];
                    const unsigned short i2 = indices[k + 2];
                    if (uUv[i0 * 2] < 0.0f && uUv[i1 * 2] < 0.0f && uUv[i2 * 2] < 0.0f)
                    {
                        part[barkW++] = i0;
                        part[barkW++] = i1;
                        part[barkW++] = i2;
                    }
                }
                int folW = barkW;
                for (int t = 0; t < triCount; t++)
                {
                    const int k = t * 3;
                    const unsigned short i0 = indices[k + 0];
                    const unsigned short i1 = indices[k + 1];
                    const unsigned short i2 = indices[k + 2];
                    if (!(uUv[i0 * 2] < 0.0f && uUv[i1 * 2] < 0.0f && uUv[i2 * 2] < 0.0f))
                    {
                        part[folW++] = i0;
                        part[folW++] = i1;
                        part[folW++] = i2;
                    }
                }
                MemFree(indices);
                indices = part;
                *outBarkIndexCount = barkW;
            }
        }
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

static Mesh TreeBuilder_ToMesh(TreeMeshBuilder *b)
{
    return TreeBuilder_ToMeshEx(b, NULL);
}

static inline float Tree_NextRand(unsigned int *state)
{
    return Nature_Random01(state);
}

static inline Color Tree_LerpColor(Color a, Color b, float t)
{
    const float u = (t > 0.0f) ? ((t < 1.0f) ? t : 1.0f) : 0.0f;
    return (Color){
        (unsigned char)((float)a.r + ((float)b.r - (float)a.r) * u),
        (unsigned char)((float)a.g + ((float)b.g - (float)a.g) * u),
        (unsigned char)((float)a.b + ((float)b.b - (float)a.b) * u),
        (unsigned char)((float)a.a + ((float)b.a - (float)a.a) * u)};
}

// Bit-exact 24-bit float32 instance state packing:
// bits [0..7]   phaseQ  (0..255)
// bits [8..15]  dryQ    (0..255)
// bits [16..19] scorchQ (0..15)
// bits [20..23] frostQ  (0..15)
static float Tree_PackInstanceState(float phase, float dryness, float scorch, float frost)
{
    const float pFrac = isfinite(phase) ? (phase - floorf(phase)) : 0.0f;
    const float dSafe = isfinite(dryness) ? dryness : 0.0f;
    const float sSafe = isfinite(scorch) ? scorch : 0.0f;
    const float fSafe = isfinite(frost) ? frost : 0.0f;
    const unsigned int pQ = (unsigned int)fminf(255.0f, fmaxf(0.0f, floorf(pFrac * 255.0f + 0.5f)));
    const unsigned int dQ = (unsigned int)fminf(255.0f, fmaxf(0.0f, floorf(dSafe * 255.0f + 0.5f)));
    const unsigned int sQ = (unsigned int)fminf(15.0f, fmaxf(0.0f, floorf(sSafe * 15.0f + 0.5f)));
    const unsigned int fQ = (unsigned int)fminf(15.0f, fmaxf(0.0f, floorf(fSafe * 15.0f + 0.5f)));
    const unsigned int packed = pQ | (dQ << 8u) | (sQ << 16u) | (fQ << 20u);
    return (float)packed;
}

// =========================================================================
// STAGE 3a: PROCEDURAL 2048x1024 (4x2 = 8-CELL) BOTANICAL SPRIG ATLAS
//   Cell 0 (0,   0):   Alpine Spruce / Fir Bough (preserved for mau_son)
//   Cell 1 (512, 0):   Columnar Taiga / Cedar Scale-Foliage (preserved)
//   Cell 2 (1024,0):   Huangshan / Coastal Pine Star-Fascicle Rosettes
//   Cell 3 (1536,0):   Peach blossom with five petals and stamens
//   Cell 4 (0,   512): Lobed oak blade
//   Cell 5 (512, 512): Serrated birch blade
//   Cell 6 (1024,512): Bamboo blade with longitudinal veins
//   Cell 7 (1536,512): Willow blade and acacia leaflet in separate half-tiles
// =========================================================================

#define TREE_ATLAS_W 2048
#define TREE_ATLAS_H 1024
#define TREE_CELL_SZ 512

typedef enum
{
    TREE_CELL_SPRUCE = 0,
    TREE_CELL_CEDAR = 1,
    TREE_CELL_PINE_ROSETTE = 2,
    TREE_CELL_PEACH_BLOSSOM = 3,
    TREE_CELL_OAK_BROADLEAF = 4,
    TREE_CELL_BIRCH_SPRIG = 5,
    TREE_CELL_BAMBOO_FAN = 6,
    TREE_CELL_WILLOW_WHIP = 7,
    TREE_CELL_ACACIA_LEAFLET = 8  // Shares the eighth tile with willow.
} TreeAtlasCell;

static inline void TreeAtlas_BlendPixel(unsigned char *restrict px, int w, int h, int x, int y,
                                        unsigned char r, unsigned char g, unsigned char b, float alpha)
{
    if ((unsigned int)x >= (unsigned int)w || (unsigned int)y >= (unsigned int)h || alpha <= 0.001f)
        return;
    const size_t idx = ((size_t)y * (size_t)w + (size_t)x) * 4u;
    const float aSrc = (alpha < 1.0f) ? alpha : 1.0f;
    const float aDst = (float)px[idx + 3] * (1.0f / 255.0f);
    const float invSrc = 1.0f - aSrc;
    const float aOut = aSrc + aDst * invSrc;
    if (aOut > 1e-4f)
    {
        const float invOut = 1.0f / aOut;
        const float dstW = aDst * invSrc;
        px[idx + 0] = (unsigned char)fminf(255.0f, ((float)r * aSrc + (float)px[idx + 0] * dstW) * invOut);
        px[idx + 1] = (unsigned char)fminf(255.0f, ((float)g * aSrc + (float)px[idx + 1] * dstW) * invOut);
        px[idx + 2] = (unsigned char)fminf(255.0f, ((float)b * aSrc + (float)px[idx + 2] * dstW) * invOut);
        px[idx + 3] = (unsigned char)fminf(255.0f, aOut * 255.0f);
    }
}

static void TreeAtlas_DrawStroke(unsigned char *px, int atlasW, int atlasH, int ox, int oy,
                                 float x0, float y0, float x1, float y1,
                                 float rad0, float rad1, Color c0, Color c1)
{
    const float pad = fmaxf(rad0, rad1) + 1.5f;
    const int ix0 = (int)fmaxf(12.0f, floorf(fminf(x0, x1) - pad));
    const int ix1 = (int)fminf(499.0f, ceilf(fmaxf(x0, x1) + pad));
    const int iy0 = (int)fmaxf(12.0f, floorf(fminf(y0, y1) - pad));
    const int iy1 = (int)fminf(499.0f, ceilf(fmaxf(y0, y1) + pad));

    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float lenSq = dx * dx + dy * dy;
    const float invLenSq = (lenSq > 1e-5f) ? (1.0f / lenSq) : 0.0f;
    const float dr = (float)c1.r - (float)c0.r;
    const float dg = (float)c1.g - (float)c0.g;
    const float db = (float)c1.b - (float)c0.b;
    const float dRad = rad1 - rad0;

    for (int y = iy0; y <= iy1; y++)
    {
        const float py = (float)y - y0;
        const float pyDy = py * dy;
        for (int x = ix0; x <= ix1; x++)
        {
            const float pxRel = (float)x - x0;
            float t = (pxRel * dx + pyDy) * invLenSq;
            t = (t > 0.0f) ? ((t < 1.0f) ? t : 1.0f) : 0.0f;
            const float ex = pxRel - dx * t;
            const float ey = py - dy * t;
            const float rad = rad0 + dRad * t;
            const float rMax = rad + 1.0f;
            const float dSq = ex * ex + ey * ey;
            if (dSq < rMax * rMax)
            {
                const float d = sqrtf(dSq);
                const float cov = fminf(1.0f, fmaxf(0.0f, rad + 0.8f - d));
                const unsigned char r = (unsigned char)((float)c0.r + dr * t);
                const unsigned char g = (unsigned char)((float)c0.g + dg * t);
                const unsigned char b = (unsigned char)((float)c0.b + db * t);
                TreeAtlas_BlendPixel(px, atlasW, atlasH, ox + x, oy + y, r, g, b, cov);
            }
        }
    }
}

static void TreeAtlas_DrawDisc(unsigned char *px, int atlasW, int atlasH, int ox, int oy,
                               float cx, float cy, float rad, Color cCenter, Color cEdge)
{
    const int ix0 = (int)fmaxf(12.0f, floorf(cx - rad - 1.5f));
    const int ix1 = (int)fminf(499.0f, ceilf(cx + rad + 1.5f));
    const int iy0 = (int)fmaxf(12.0f, floorf(cy - rad - 1.5f));
    const int iy1 = (int)fminf(499.0f, ceilf(cy + rad + 1.5f));
    const float rMaxSq = (rad + 1.0f) * (rad + 1.0f);
    const float invRad = 1.0f / fmaxf(rad, 1.0f);

    for (int y = iy0; y <= iy1; y++)
    {
        const float dy = (float)y - cy;
        const float dySq = dy * dy;
        for (int x = ix0; x <= ix1; x++)
        {
            const float dx = (float)x - cx;
            const float dSq = dx * dx + dySq;
            if (dSq < rMaxSq)
            {
                const float d = sqrtf(dSq);
                const float cov = fminf(1.0f, fmaxf(0.0f, rad + 0.7f - d));
                const float t = fminf(1.0f, d * invRad);
                const Color c = Tree_LerpColor(cCenter, cEdge, t);
                TreeAtlas_BlendPixel(px, atlasW, atlasH, ox + x, oy + y, c.r, c.g, c.b, cov);
            }
        }
    }
}

// Cell 0: Alpine Spruce / Fir Bough (preserved for mau_son snow conifers)
static void TreeAtlas_BakeSpruceCell(unsigned char *px, int w, int h, int ox, int oy)
{
    unsigned int rng = 4401u;
    const Color pal[6] = {
        {11, 30, 21, 255}, {16, 41, 28, 255}, {22, 54, 37, 255}, {29, 67, 46, 255}, {38, 80, 55, 255}, {47, 92, 65, 255}};
    const Color stemC0 = {58, 37, 24, 255};
    const Color stemC1 = {45, 28, 18, 255};
    const Color frostTip = {136, 168, 157, 255};

    typedef struct
    {
        float t;
        int side;
        float len;
        float ang;
    } SideShoot;
    const SideShoot shoots[10] = {
        {0.14f, -1, 162.0f, -0.78f}, {0.17f, 1, 158.0f, 0.76f}, {0.30f, -1, 180.0f, -0.70f}, {0.33f, 1, 178.0f, 0.68f}, {0.48f, -1, 154.0f, -0.62f}, {0.51f, 1, 152.0f, 0.60f}, {0.65f, -1, 120.0f, -0.54f}, {0.68f, 1, 118.0f, 0.52f}, {0.80f, -1, 84.0f, -0.46f}, {0.83f, 1, 82.0f, 0.44f}};

    const float sx0 = 256.0f, sy0 = 492.0f, sx1 = 256.0f, sy1 = 36.0f;
    for (int s = 0; s < 10; s++)
    {
        const float bx = sx0 + (sx1 - sx0) * shoots[s].t;
        const float by = sy0 + (sy1 - sy0) * shoots[s].t;
        const float angle = -PI * 0.5f + shoots[s].ang;
        float sa, ca;
        Nature_FastSinCos(angle, &sa, &ca);
        const float ex = bx + ca * shoots[s].len;
        const float ey = by + sa * shoots[s].len;
        TreeAtlas_DrawStroke(px, w, h, ox, oy, bx, by, ex, ey, 3.8f * (1.0f - shoots[s].t * 0.5f), 1.2f, stemC0, stemC1);

        const int nCount = (int)(shoots[s].len * 0.48f);
        const float invN = (nCount > 1) ? (1.0f / (float)(nCount - 1)) : 0.0f;
        for (int i = 0; i < nCount; i++)
        {
            const float t = (float)i * invN;
            const float nx = bx + (ex - bx) * t + (Tree_NextRand(&rng) - 0.5f) * 3.0f;
            const float ny = by + (ey - by) * t + (Tree_NextRand(&rng) - 0.5f) * 3.0f;
            const float side = (i & 1) ? -1.0f : 1.0f;
            const float nang = angle + side * (0.35f + Tree_NextRand(&rng) * 0.48f);
            const float nlen = (54.0f * (1.0f - shoots[s].t * 0.22f)) * (1.0f - t * 0.36f) * (0.78f + Tree_NextRand(&rng) * 0.44f);
            const int ci = (int)(Tree_NextRand(&rng) * 5.99f);
            const Color tipC = (Tree_NextRand(&rng) > 0.84f) ? frostTip : pal[ci < 5 ? ci + 1 : 5];
            float nsa, nca;
            Nature_FastSinCos(nang, &nsa, &nca);
            TreeAtlas_DrawStroke(px, w, h, ox, oy, nx, ny, nx + nca * nlen, ny + nsa * nlen, 3.0f, 1.7f, pal[0], tipC);
        }
    }
    TreeAtlas_DrawStroke(px, w, h, ox, oy, sx0, sy0, sx1, sy1, 6.2f, 1.8f, stemC0, stemC1);
    for (int i = 0; i < 115; i++)
    {
        const float t = (float)i * (1.0f / 114.0f);
        const float nx = sx0 + (Tree_NextRand(&rng) - 0.5f) * 4.5f;
        const float ny = (sy0 - 12.0f) + (sy1 - (sy0 - 12.0f)) * t;
        const float side = (i & 1) ? -1.0f : 1.0f;
        const float nang = -PI * 0.5f + side * (0.32f + Tree_NextRand(&rng) * 0.50f);
        const float nlen = 56.0f * (1.0f - t * 0.32f) * (0.78f + Tree_NextRand(&rng) * 0.44f);
        const int ci = 1 + (int)(Tree_NextRand(&rng) * 4.99f);
        float nsa, nca;
        Nature_FastSinCos(nang, &nsa, &nca);
        TreeAtlas_DrawStroke(px, w, h, ox, oy, nx, ny, nx + nca * nlen, ny + nsa * nlen, 3.2f, 1.8f, pal[0], pal[ci]);
    }
}

// Cell 1: Cedar / Taiga Scale-Foliage Spray (preserved)
static void TreeAtlas_BakeCedarCell(unsigned char *px, int w, int h, int ox, int oy)
{
    unsigned int rng = 5502u;
    const Color pal[5] = {
        {13, 36, 28, 255}, {18, 47, 37, 255}, {23, 58, 45, 255}, {30, 72, 56, 255}, {44, 96, 78, 255}};
    const float rayAngs[7] = {-0.56f, -0.34f, -0.14f, 0.02f, 0.18f, 0.38f, 0.58f};
    const float rayLens[7] = {280.0f, 352.0f, 415.0f, 440.0f, 405.0f, 338.0f, 264.0f};
    for (int r = 0; r < 7; r++)
    {
        const float ang = -PI * 0.5f + rayAngs[r];
        float sa, ca;
        Nature_FastSinCos(ang, &sa, &ca);
        const float bx = 256.0f, by = 488.0f;
        const float ex = bx + ca * rayLens[r];
        const float ey = by + sa * rayLens[r];
        TreeAtlas_DrawStroke(px, w, h, ox, oy, bx, by, ex, ey, 3.2f, 1.2f, (Color){45, 32, 24, 255}, pal[1]);
        for (int i = 0; i < 32; i++)
        {
            const float t = (float)i * (1.0f / 31.0f);
            const float sx = bx + (ex - bx) * t;
            const float sy = by + (ey - by) * t;
            for (int sd = -1; sd <= 1; sd += 2)
            {
                const float nang = ang + (float)sd * (0.38f + Tree_NextRand(&rng) * 0.42f);
                const float nlen = (38.0f + Tree_NextRand(&rng) * 24.0f) * (1.0f - t * 0.42f);
                const int ci = (int)(Tree_NextRand(&rng) * 4.99f);
                float nsa, nca;
                Nature_FastSinCos(nang, &nsa, &nca);
                TreeAtlas_DrawStroke(px, w, h, ox, oy, sx, sy, sx + nca * nlen, sy + nsa * nlen, 3.4f, 1.8f, pal[0], pal[ci]);
            }
        }
    }
}

// Cell 2: Huangshan / Coastal Pine Star-Fascicle Rosettes (Tung Chum Kim)
static void TreeAtlas_BakePineRosetteCell(unsigned char *px, int w, int h, int ox, int oy)
{
    unsigned int rng = 6109u;
    const Color twigA = {68, 46, 32, 255};
    const Color twigB = {86, 62, 44, 255};
    const Color nDark = {24, 54, 34, 255};
    const Color nMid = {46, 94, 52, 255};
    const Color nTip = {88, 146, 76, 255};

    const float bx = 256.0f, by = 486.0f;
    const float mx = 248.0f, my = 328.0f;
    TreeAtlas_DrawStroke(px, w, h, ox, oy, bx, by, mx, my, 5.5f, 3.6f, twigA, twigB);

    const float centers[6][3] = {
        {138.0f, 325.0f, 84.0f},
        {374.0f, 318.0f, 82.0f},
        {158.0f, 198.0f, 92.0f},
        {354.0f, 192.0f, 90.0f},
        {256.0f, 244.0f, 88.0f},
        {256.0f, 128.0f, 96.0f},
    };
    for (int k = 0; k < 6; k++)
    {
        const float cx = centers[k][0];
        const float cy = centers[k][1];
        const float rad = centers[k][2];
        TreeAtlas_DrawStroke(px, w, h, ox, oy, mx, my, cx, cy, 3.0f, 1.8f, twigA, twigB);

        const int needles = 34;
        for (int n = 0; n < needles; n++)
        {
            const float a = (float)n * (2.0f * PI / (float)needles) + (Tree_NextRand(&rng) - 0.5f) * 0.16f;
            const float nlen = rad * (0.74f + Tree_NextRand(&rng) * 0.34f);
            const Color tipC = (Tree_NextRand(&rng) > 0.35f) ? nTip : nMid;
            float sa, ca;
            Nature_FastSinCos(a, &sa, &ca);
            TreeAtlas_DrawStroke(px, w, h, ox, oy, cx, cy, cx + ca * nlen, cy + sa * nlen, 3.1f, 1.7f, nDark, tipC);
        }
        TreeAtlas_DrawDisc(px, w, h, ox, oy, cx, cy, 9.0f, twigA, nDark);
    }
}

// Broadleaf cells store a single organ. Every LOD and the depth pass
// use the same contour and color, with no lighting baked into the atlas.
static Rectangle TreeAtlas_LeafRect(TreeAtlasCell cell)
{
    const int tile = (cell == TREE_CELL_ACACIA_LEAFLET) ? TREE_CELL_WILLOW_WHIP : cell;
    const float x = (float)(tile & 3) * TREE_CELL_SZ;
    const float y = (float)(tile >> 2) * TREE_CELL_SZ;
    if (cell == TREE_CELL_ACACIA_LEAFLET)
        return (Rectangle){x + 256.0f, y, 256.0f, TREE_CELL_SZ};
    return (Rectangle){x, y, (cell == TREE_CELL_WILLOW_WHIP) ? 256.0f : TREE_CELL_SZ, TREE_CELL_SZ};
}

static void TreeAtlas_FillLeafRGB(unsigned char *px, Rectangle rect, Color color)
{
    for (int y = (int)rect.y; y < (int)(rect.y + rect.height); y++)
    {
        unsigned char *row = px + ((size_t)y * TREE_ATLAS_W + (size_t)rect.x) * 4u;
        for (int x = 0; x < (int)rect.width; x++, row += 4)
        {
            row[0] = color.r;
            row[1] = color.g;
            row[2] = color.b;
        }
    }
}

// Paint one botanical leaf onto the atlas cell with smooth anti-aliased alpha,
// central midrib, lateral veins, fine margin variation, and soft drop-shadow AO
// onto already-painted under-leaves so overlapping clusters have true 3D depth.
static void TreeAtlas_StampLeaf(unsigned char *px, Rectangle rect,
                                float cx, float cy, float angleRad,
                                float lenPx, float widPx, int shapeKind,
                                float shadeMul, float warmShift)
{
    float sa, ca;
    Nature_FastSinCos(angleRad, &sa, &ca);
    const int rw = (int)rect.width;
    const int rh = (int)rect.height;
    const float boundR = hypotf(lenPx * 0.60f, widPx * 0.65f) + 6.0f;
    const float midX = cx + ca * (lenPx * 0.48f);
    const float midY = cy + sa * (lenPx * 0.48f);
    int x0 = (int)floorf(midX - boundR);
    int x1 = (int)ceilf(midX + boundR);
    int y0 = (int)floorf(midY - boundR);
    int y1 = (int)ceilf(midY + boundR);
    if (x0 < 6) x0 = 6;
    if (y0 < 6) y0 = 6;
    if (x1 > rw - 6) x1 = rw - 6;
    if (y1 > rh - 6) y1 = rh - 6;
    const float invLen = 1.0f / fmaxf(lenPx, 1.0f);
    const float invHalfW = 2.0f / fmaxf(widPx, 1.0f);
    const float pxStep = invHalfW;

    for (int y = y0; y <= y1; y++)
    {
        for (int x = x0; x <= x1; x++)
        {
            const float dx = (float)x - cx;
            const float dy = (float)y - cy;
            const float along = dx * ca + dy * sa;
            const float across = -dx * sa + dy * ca;
            const float t = along * invLen;
            if (t < -0.04f || t > 1.04f) continue;
            const float tc = Clamp(t, 0.0f, 1.0f);
            const float bend = fmaxf(0.0f, sinf(tc * PI));
            float env;
            if (shapeKind == 0) {
                // Broadleaf ovate-acuminate (Vietnamese mulberry / tropical ficus / oak)
                env = powf(bend, 0.68f) * (1.14f - 0.34f * tc) * (0.94f + 0.06f * cosf(tc * 11.0f * PI));
            } else if (shapeKind == 1) {
                // Serrated birch ovate
                env = powf(bend, 0.78f) * (1.22f - 0.44f * tc) * (0.95f + 0.05f * cosf(tc * 22.0f * PI));
            } else if (shapeKind == 2) {
                // Slender pointed lanceolate bamboo / willow blade
                env = powf(bend, 0.72f) * (1.24f - 0.52f * tc);
            } else {
                // Smooth glossy elliptic-acuminate tropical banyan / acacia leaflet
                env = powf(bend, 0.58f) * (1.08f - 0.24f * tc);
            }
            const float curveMid = 0.05f * sinf(tc * PI * 1.4f);
            const float s = across * invHalfW - curveMid;
            const float side = fabsf(s);

            // Soft contact shadow cast onto under-leaves just outside this leaf silhouette
            const float edgeDist = env - side;
            const float cov = Clamp(edgeDist / fmaxf(pxStep, 0.008f) + 0.5f, 0.0f, 1.0f);
            unsigned char *dst = px + ((size_t)((int)rect.y + y) * TREE_ATLAS_W + (size_t)((int)rect.x + x)) * 4u;
            if (cov <= 0.001f) {
                if (dst[3] > 20 && edgeDist > -0.24f && t > 0.02f && t < 0.98f) {
                    const float sh = 1.0f - 0.22f * Clamp((edgeDist + 0.24f) * (1.0f / 0.24f), 0.0f, 1.0f);
                    dst[0] = (unsigned char)((float)dst[0] * sh);
                    dst[1] = (unsigned char)((float)dst[1] * sh);
                    dst[2] = (unsigned char)((float)dst[2] * sh);
                }
                continue;
            }

            const float rib = 1.0f - MapMath_SmoothStep01(0.015f, 0.062f - 0.03f * tc, side);
            const float veinCoord = (shapeKind == 2)
                ? (s * 4.5f)
                : ((tc - side * (0.24f + side * 0.14f)) * 8.0f + 0.18f * s);
            const float veinFrac = veinCoord - roundf(veinCoord);
            const float veinDark = (1.0f - MapMath_SmoothStep01(0.030f, 0.115f, fabsf(veinFrac)))
                                 * (1.0f - MapMath_SmoothStep01(0.26f, 0.88f, side)) * bend;
            const float veinHi   = (1.0f - MapMath_SmoothStep01(0.025f, 0.095f, fabsf(veinFrac - 0.11f)))
                                 * (1.0f - MapMath_SmoothStep01(0.26f, 0.86f, side)) * bend;
            const float margin = side / fmaxf(env, 0.001f);
            // Organic micro-mottling + crisp folded midrib halves (Dai_Ngan drawLeaf relief).
            const float mottle = sinf(along * 0.19f + across * 0.27f) * cosf(along * 0.13f - across * 0.23f) * 0.075f;
            const float halfShade = (s >= 0.0f) ? 1.08f : 0.90f;
            const float val = (0.56f + 0.42f * tc - 0.14f * margin * margin + 0.16f * rib + 0.11f * veinHi - 0.09f * veinDark + mottle)
                            * shadeMul * halfShade;
            // Cool muted petiole base -> warm sunlit leaf tip gradient.
            const float tipWarm = (tc - 0.42f) * 0.22f + warmShift;
            const float r = Clamp(val * (0.95f + 0.11f * tipWarm), 0.0f, 1.0f);
            const float g = Clamp(val * (1.00f + 0.04f * tipWarm), 0.0f, 1.0f);
            const float b = Clamp(val * (0.94f - 0.12f * tipWarm), 0.0f, 1.0f);
            TreeAtlas_BlendPixel(px, TREE_ATLAS_W, TREE_ATLAS_H, (int)rect.x + x, (int)rect.y + y,
                                 (unsigned char)(r * 255.0f),
                                 (unsigned char)(g * 255.0f),
                                 (unsigned char)(b * 255.0f), cov);
        }
    }
}

static void TreeAtlas_BakeLeafBlade(unsigned char *px, TreeAtlasCell cell)
{
    const Rectangle rect = TreeAtlas_LeafRect(cell);
    // Neutral muted green-brown RGB prevents pale halos during mip generation.
    TreeAtlas_FillLeafRGB(px, rect, (Color){132, 152, 108, 255});
    const int ox = (int)rect.x;
    const int oy = (int)rect.y;
    const Color twigDark = {82, 62, 42, 255};
    const Color twigLight = {130, 108, 68, 255};

    if (cell == TREE_CELL_OAK_BROADLEAF) {
        // Dai_Ngan-style airy branching shoot: curving central rachis + 7 alternating lateral twigs
        // with distinct, well-spaced individual leaves and ~50% open sky gaps (never a solid slab!).
        const float rachis[][2] = {
            {256, 492}, {252, 426}, {260, 358}, {249, 286}, {258, 214}, {252, 146}, {255, 86}
        };
        for (int i = 0; i < 6; i++) {
            TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy,
                rachis[i][0], rachis[i][1], rachis[i+1][0], rachis[i+1][1],
                5.0f - i * 0.6f, 4.4f - i * 0.6f, twigDark, twigLight);
        }
        static const float kLat[][6] = {
            // sx, sy, ex, ey, r0, r1
            {253, 434, 134, 382, 3.0f, 1.2f},
            {256, 396, 384, 344, 3.0f, 1.2f},
            {258, 336, 114, 276, 2.8f, 1.1f},
            {252, 294, 398, 232, 2.8f, 1.1f},
            {253, 232, 140, 168, 2.4f, 1.0f},
            {256, 198, 368, 138, 2.4f, 1.0f},
            {253, 146, 182,  92, 2.0f, 0.9f},
        };
        for (int i = 0; i < 7; i++) {
            TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy,
                kLat[i][0], kLat[i][1], kLat[i][2], kLat[i][3], kLat[i][4], kLat[i][5], twigDark, twigLight);
        }
        // Individual distinct leaves with open air between pairs, cooler interior -> warmer tips.
        static const float kBroad[][7] = {
            // cx, cy, angleDeg, len, wid, shade, warm
            {198, 412, -126, 108, 60, 0.72f, -0.35f},
            {138, 384, -158, 114, 64, 0.84f, -0.10f},
            {314, 372,  -48, 106, 58, 0.74f, -0.30f},
            {380, 346,  -22, 116, 66, 0.86f, -0.05f},
            {188, 306, -118, 110, 62, 0.80f, -0.15f},
            {118, 278, -162, 118, 64, 0.92f,  0.12f},
            {322, 262,  -56, 110, 60, 0.82f, -0.10f},
            {394, 234,  -18, 116, 64, 0.94f,  0.18f},
            {200, 204, -130, 106, 60, 0.90f,  0.15f},
            {142, 170, -154, 108, 60, 1.00f,  0.34f},
            {312, 168,  -46, 106, 60, 0.92f,  0.20f},
            {364, 140,  -26, 108, 60, 1.02f,  0.38f},
            {218, 118, -138, 100, 56, 0.98f,  0.30f},
            {182,  92, -148,  98, 54, 1.06f,  0.46f},
            {296, 112,  -54,  98, 56, 1.00f,  0.36f},
            {254,  86,  -90, 102, 58, 1.12f,  0.56f},
        };
        for (int i = 0; i < 16; i++) {
            TreeAtlas_StampLeaf(px, rect, kBroad[i][0], kBroad[i][1], kBroad[i][2] * DEG2RAD,
                                kBroad[i][3], kBroad[i][4], 0, kBroad[i][5], kBroad[i][6]);
        }
    } else if (cell == TREE_CELL_BAMBOO_FAN) {
        // Airy staggered bamboo branchlet with crisp separated narrow sword-blades and open sky pockets.
        const Color bambooTwig = {82, 102, 50, 255};
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 256, 490, 248, 138, 3.0f, 1.0f, bambooTwig, twigLight);
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 254, 404, 164, 336, 1.9f, 0.8f, bambooTwig, twigLight);
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 252, 332, 348, 266, 1.9f, 0.8f, bambooTwig, twigLight);
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 250, 232, 178, 174, 1.6f, 0.7f, bambooTwig, twigLight);
        static const float kBamboo[][7] = {
            {196, 362, -162, 152, 24, 0.72f, -0.22f},
            {168, 340, -132, 168, 26, 0.84f, -0.05f},
            {160, 326, -102, 150, 23, 0.90f,  0.08f},
            {312, 294,  -18, 158, 24, 0.76f, -0.18f},
            {344, 270,  -46, 170, 26, 0.88f,  0.06f},
            {348, 260,  -78, 148, 23, 0.94f,  0.14f},
            {208, 200, -148, 148, 23, 0.92f,  0.12f},
            {180, 178, -116, 152, 24, 1.00f,  0.26f},
            {268, 176,  -56, 148, 23, 0.98f,  0.24f},
            {248, 138,  -88, 138, 22, 1.10f,  0.42f},
        };
        for (int i = 0; i < 10; i++) {
            TreeAtlas_StampLeaf(px, rect, kBamboo[i][0], kBamboo[i][1], kBamboo[i][2] * DEG2RAD,
                                kBamboo[i][3], kBamboo[i][4], 2, kBamboo[i][5], kBamboo[i][6]);
        }
    } else if (cell == TREE_CELL_WILLOW_WHIP) {
        // Ultra-slender drooping willow frond (256x512 half-cell) with crisp air gaps between lance leaves.
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 128, 490, 128, 38, 2.8f, 1.0f, twigDark, twigLight);
        for (int i = 0; i < 9; i++) {
            const float f = (float)i / 8.0f;
            const float cy = 448.0f - f * 356.0f;
            const float side = (i & 1) ? 1.0f : -1.0f;
            const float ang = (-90.0f + side * (44.0f - 12.0f * f)) * DEG2RAD;
            const float len = 114.0f - 26.0f * f;
            TreeAtlas_StampLeaf(px, rect, 128.0f + side * 4.0f, cy, ang, len, 22.0f, 2,
                                0.74f + 0.34f * f, -0.20f + 0.62f * f);
        }
    } else if (cell == TREE_CELL_BIRCH_SPRIG) {
        // Delicate airy serrated birch branching twig with separated opposite leaves.
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 256, 488, 250, 94, 4.0f, 1.3f, twigDark, twigLight);
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 254, 404, 152, 336, 2.4f, 0.9f, twigDark, twigLight);
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 254, 344, 366, 272, 2.4f, 0.9f, twigDark, twigLight);
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 252, 240, 158, 168, 2.0f, 0.8f, twigDark, twigLight);
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 252, 200, 354, 134, 2.0f, 0.8f, twigDark, twigLight);
        static const float kBirch[][7] = {
            {202, 372, -134, 88, 52, 0.76f, -0.22f},
            {154, 338, -158, 92, 54, 0.86f, -0.04f},
            {306, 312,  -46, 86, 52, 0.78f, -0.18f},
            {364, 274,  -20, 94, 56, 0.88f,  0.04f},
            {204, 208, -126, 86, 50, 0.92f,  0.16f},
            {160, 170, -156, 88, 52, 1.00f,  0.30f},
            {304, 170,  -48, 86, 50, 0.94f,  0.22f},
            {352, 136,  -26, 88, 50, 1.04f,  0.38f},
            {250,  94,  -90, 90, 52, 1.12f,  0.52f},
        };
        for (int i = 0; i < 9; i++) {
            TreeAtlas_StampLeaf(px, rect, kBirch[i][0], kBirch[i][1], kBirch[i][2] * DEG2RAD,
                                kBirch[i][3], kBirch[i][4], 1, kBirch[i][5], kBirch[i][6]);
        }
    } else {
        // TREE_CELL_ACACIA_LEAFLET (256x512 half-cell): delicate pinnate ficus/acacia twig with open gaps.
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 128, 488, 128, 72, 3.2f, 1.1f, twigDark, twigLight);
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 128, 392,  66, 344, 1.7f, 0.7f, twigDark, twigLight);
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 128, 336, 194, 286, 1.7f, 0.7f, twigDark, twigLight);
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 128, 240,  72, 186, 1.5f, 0.7f, twigDark, twigLight);
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, oy, 128, 192, 186, 144, 1.5f, 0.7f, twigDark, twigLight);
        static const float kFicus[][7] = {
            { 98, 372, -138, 72, 36, 0.74f, -0.25f},
            { 66, 344, -154, 76, 38, 0.84f, -0.10f},
            {160, 314,  -40, 74, 36, 0.78f, -0.18f},
            {194, 286,  -24, 78, 38, 0.88f,  0.04f},
            { 98, 214, -136, 72, 36, 0.90f,  0.14f},
            { 72, 186, -152, 74, 36, 0.98f,  0.26f},
            {158, 168,  -42, 72, 36, 0.94f,  0.20f},
            {186, 144,  -28, 74, 36, 1.02f,  0.34f},
            {128,  72,  -90, 78, 38, 1.10f,  0.48f},
        };
        for (int i = 0; i < 9; i++) {
            TreeAtlas_StampLeaf(px, rect, kFicus[i][0], kFicus[i][1], kFicus[i][2] * DEG2RAD,
                                kFicus[i][3], kFicus[i][4], 3, kFicus[i][5], kFicus[i][6]);
        }
    }
}

static void TreeAtlas_BakePeachFlower(unsigned char *px)
{
    const int ox = 3 * TREE_CELL_SZ;
    const Color throat = {160, 55, 86, 255};
    const Color petal = {255, 233, 243, 255};
    const Color filament = {241, 163, 181, 255};
    const Color anther = {249, 216, 140, 255};
    TreeAtlas_FillLeafRGB(px, TreeAtlas_LeafRect(TREE_CELL_PEACH_BLOSSOM), petal);
    for (int p = 0; p < 5; p++)
    {
        float sn, cs;
        Nature_FastSinCos(0.30f + (float)p * (2.0f * PI / 5.0f), &sn, &cs);
        const float centerX = 256.0f + cs * 114.0f;
        const float centerY = 256.0f + sn * 114.0f;
        const float radiusX = 2.0f + hypotf(104.0f * cs, 78.0f * sn);
        const float radiusY = 2.0f + hypotf(104.0f * sn, 78.0f * cs);
        for (int y = (int)(centerY - radiusY); y <= (int)(centerY + radiusY); y++)
        {
            for (int x = (int)(centerX - radiusX); x <= (int)(centerX + radiusX); x++)
            {
                const float dx = (float)x - 256.0f;
                const float dy = (float)y - 256.0f;
                const float along = dx * cs + dy * sn;
                const float across = -dx * sn + dy * cs;
                const float u = (along - 114.0f) * (1.0f / 104.0f);
                const float v = across * (1.0f / 78.0f);
                const float notch = fmaxf(0.0f, u) * 0.12f * fmaxf(0.0f, 1.0f - 4.0f * fabsf(v));
                const float edge = 1.0f - (u * u + v * v + notch);
                const float coverage = Clamp(edge * 44.0f, 0.0f, 1.0f);
                if (coverage > 0.0f)
                {
                    const float vein = 0.06f * sinf(19.0f * v / (1.45f + u)) * fmaxf(0.0f, 1.0f - u * u);
                    const float shade = MapMath_SmoothStep01(8.0f, 156.0f, along) + vein;
                    const Color col = Tree_LerpColor(throat, petal, shade);
                    TreeAtlas_BlendPixel(px, TREE_ATLAS_W, TREE_ATLAS_H, ox + x, y, col.r, col.g, col.b, coverage);
                }
            }
        }
    }
    TreeAtlas_DrawDisc(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, 0, 256.0f, 256.0f, 30.0f, throat, filament);
    for (int i = 0; i < 17; i++)
    {
        float sn, cs;
        Nature_FastSinCos((float)i * 2.399963f, &sn, &cs);
        const float radius = 24.0f + (float)(i % 5) * 7.2f;
        const float x = 256.0f + cs * radius;
        const float y = 256.0f + sn * radius;
        TreeAtlas_DrawStroke(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, 0, 256.0f, 256.0f, x, y, 1.8f, 0.8f, throat, filament);
        TreeAtlas_DrawDisc(px, TREE_ATLAS_W, TREE_ATLAS_H, ox, 0, x, y, 2.7f, anther, filament);
    }
}

// Zero-memcpy per-cell BFS wave RGB dilation into alpha==0 texels (AGENT_CODE_STANDARD.md §3).
// Runs independently per 512x512 cell: zero cross-cell bleed, ~25x faster, ~4.5x less peak RAM,
// and immune to dark (0,0,0) silhouette pixels.
static void TreeAtlas_DilateTransparentRGB(unsigned char *px, int w, int h, int passes)
{
    const int cw = TREE_CELL_SZ;
    const int ch = TREE_CELL_SZ;
    const int cellPx = cw * ch;
    unsigned char *valid = (unsigned char *)RL_MALLOC((size_t)cellPx);
    int *qA = (int *)RL_MALLOC((size_t)cellPx * sizeof(int));
    int *qB = (int *)RL_MALLOC((size_t)cellPx * sizeof(int));
    if (!valid || !qA || !qB)
    {
        RL_FREE(valid);
        RL_FREE(qA);
        RL_FREE(qB);
        return;
    }

    const int offs[4] = {-1, 1, -cw, cw};
    const int atlasOffs[4] = {-4, 4, -w * 4, w * 4};

    for (int cy = 0; cy < h; cy += ch)
    {
        for (int cx = 0; cx < w; cx += cw)
        {
            for (int y = 0; y < ch; y++)
            {
                const unsigned char *row = px + ((size_t)(cy + y) * (size_t)w + (size_t)cx) * 4u;
                unsigned char *vRow = valid + y * cw;
                for (int x = 0; x < cw; x++)
                    vRow[x] = (row[x * 4 + 3] > 8) ? 1u : 0u;
            }

            int *curQ = qA;
            int *nextQ = qB;
            int curCount = 0;

            for (int y = 1; y < ch - 1; y++)
            {
                const int rowBase = y * cw;
                for (int x = 1; x < cw - 1; x++)
                {
                    const int idx = rowBase + x;
                    if (valid[idx] == 0u &&
                        (valid[idx - 1] == 1u || valid[idx + 1] == 1u ||
                         valid[idx - cw] == 1u || valid[idx + cw] == 1u))
                    {
                        valid[idx] = 2u;
                        curQ[curCount++] = idx;
                    }
                }
            }

            for (int pass = 0; pass < passes && curCount > 0; pass++)
            {
                // Wave write: only reads valid==1 neighbors, so in-place writes to valid==2 are exact.
                for (int qi = 0; qi < curCount; qi++)
                {
                    const int idx = curQ[qi];
                    const int lx = idx & (TREE_CELL_SZ - 1);
                    const int ly = idx >> 9;
                    unsigned char *dst = px + ((size_t)(cy + ly) * (size_t)w + (size_t)(cx + lx)) * 4u;
                    int sr = 0, sg = 0, sb = 0, cnt = 0;
                    for (int k = 0; k < 4; k++)
                    {
                        if (valid[idx + offs[k]] == 1u)
                        {
                            const unsigned char *nb = dst + atlasOffs[k];
                            sr += nb[0];
                            sg += nb[1];
                            sb += nb[2];
                            cnt++;
                        }
                    }
                    if (cnt > 0)
                    {
                        dst[0] = (unsigned char)(sr / cnt);
                        dst[1] = (unsigned char)(sg / cnt);
                        dst[2] = (unsigned char)(sb / cnt);
                    }
                }

                for (int qi = 0; qi < curCount; qi++)
                    valid[curQ[qi]] = 1u;

                int nextCount = 0;
                if (pass + 1 < passes)
                {
                    for (int qi = 0; qi < curCount; qi++)
                    {
                        const int idx = curQ[qi];
                        const int lx = idx & (TREE_CELL_SZ - 1);
                        const int ly = idx >> 9;
                        if (lx > 1 && valid[idx - 1] == 0u)
                        {
                            valid[idx - 1] = 2u;
                            nextQ[nextCount++] = idx - 1;
                        }
                        if (lx < cw - 2 && valid[idx + 1] == 0u)
                        {
                            valid[idx + 1] = 2u;
                            nextQ[nextCount++] = idx + 1;
                        }
                        if (ly > 1 && valid[idx - cw] == 0u)
                        {
                            valid[idx - cw] = 2u;
                            nextQ[nextCount++] = idx - cw;
                        }
                        if (ly < ch - 2 && valid[idx + cw] == 0u)
                        {
                            valid[idx + cw] = 2u;
                            nextQ[nextCount++] = idx + cw;
                        }
                    }
                }
                int *tmpQ = curQ;
                curQ = nextQ;
                nextQ = tmpQ;
                curCount = nextCount;
            }
        }
    }

    RL_FREE(valid);
    RL_FREE(qA);
    RL_FREE(qB);
}

#if defined(__GNUC__) || defined(__clang__)
extern bool rlvkUploadTextureMipLevel(unsigned int id, int mipLevel, const void *rgbaData, int width, int height) __attribute__((weak));
#endif

// Ignacio Castano (2010) alpha-coverage-preserving mipmap chain for cutout foliage atlases.
// Preserves mip-0 solid coverage per 512x512 atlas cell at alphaRef so bamboo/broadleaf
// canopies never thin into fragmented 1-pixel specks against the sky at mid/far distances.
static void TreeAtlas_UploadCoverageMips(unsigned int texId, const unsigned char *mip0,
                                         int w, int h, int mipCount, float alphaRef)
{
#if defined(__GNUC__) || defined(__clang__)
    if (!rlvkUploadTextureMipLevel || texId == 0 || !mip0 || mipCount <= 1)
        return;

    const int refByte = (int)(alphaRef * 255.0f + 0.5f);
    // Precompute mip-0 coverage per 512x512 atlas cell (4x2 grid in 2048x1024)
    enum { CELL_COLS = 4, CELL_ROWS = 2 };
    float cellTargetCov[CELL_COLS * CELL_ROWS] = {0};
    float fullTargetCov = 0.0f;
    {
        int cw0 = w / CELL_COLS;
        int ch0 = h / CELL_ROWS;
        int totalSolid = 0;
        for (int cy = 0; cy < CELL_ROWS; ++cy)
        {
            for (int cx = 0; cx < CELL_COLS; ++cx)
            {
                int solid = 0;
                int y0 = cy * ch0, y1 = y0 + ch0;
                int x0 = cx * cw0, x1 = x0 + cw0;
                for (int y = y0; y < y1; ++y)
                {
                    const unsigned char *row = mip0 + ((size_t)y * (size_t)w + (size_t)x0) * 4u;
                    for (int x = x0; x < x1; ++x, row += 4)
                    {
                        if (row[3] >= refByte) solid++;
                    }
                }
                cellTargetCov[cy * CELL_COLS + cx] = (float)solid / (float)(cw0 * ch0);
                totalSolid += solid;
            }
        }
        fullTargetCov = (float)totalSolid / (float)(w * h);
    }

    int prevW = w, prevH = h;
    unsigned char *prevBuf = (unsigned char *)MemAlloc((unsigned int)((size_t)w * (size_t)h * 4u));
    unsigned char *curBuf  = (unsigned char *)MemAlloc((unsigned int)((size_t)((w + 1) / 2) * (size_t)((h + 1) / 2) * 4u));
    if (!prevBuf || !curBuf)
    {
        if (prevBuf) MemFree(prevBuf);
        if (curBuf) MemFree(curBuf);
        return;
    }
    memcpy(prevBuf, mip0, (size_t)w * (size_t)h * 4u);

    for (int m = 1; m < mipCount; ++m)
    {
        int curW = (prevW > 1) ? (prevW / 2) : 1;
        int curH = (prevH > 1) ? (prevH / 2) : 1;

        for (int y = 0; y < curH; ++y)
        {
            int sy0 = y * 2;
            int sy1 = (sy0 + 1 < prevH) ? (sy0 + 1) : sy0;
            for (int x = 0; x < curW; ++x)
            {
                int sx0 = x * 2;
                int sx1 = (sx0 + 1 < prevW) ? (sx0 + 1) : sx0;
                const unsigned char *p00 = prevBuf + ((size_t)sy0 * (size_t)prevW + (size_t)sx0) * 4u;
                const unsigned char *p10 = prevBuf + ((size_t)sy0 * (size_t)prevW + (size_t)sx1) * 4u;
                const unsigned char *p01 = prevBuf + ((size_t)sy1 * (size_t)prevW + (size_t)sx0) * 4u;
                const unsigned char *p11 = prevBuf + ((size_t)sy1 * (size_t)prevW + (size_t)sx1) * 4u;

                int aSum = p00[3] + p10[3] + p01[3] + p11[3];
                unsigned char *dst = curBuf + ((size_t)y * (size_t)curW + (size_t)x) * 4u;
                if (aSum > 0)
                {
                    dst[0] = (unsigned char)((p00[0] * p00[3] + p10[0] * p10[3] + p01[0] * p01[3] + p11[0] * p11[3] + aSum / 2) / aSum);
                    dst[1] = (unsigned char)((p00[1] * p00[3] + p10[1] * p10[3] + p01[1] * p01[3] + p11[1] * p11[3] + aSum / 2) / aSum);
                    dst[2] = (unsigned char)((p00[2] * p00[3] + p10[2] * p10[3] + p01[2] * p01[3] + p11[2] * p11[3] + aSum / 2) / aSum);
                }
                else
                {
                    dst[0] = (unsigned char)((p00[0] + p10[0] + p01[0] + p11[0] + 2) >> 2);
                    dst[1] = (unsigned char)((p00[1] + p10[1] + p01[1] + p11[1] + 2) >> 2);
                    dst[2] = (unsigned char)((p00[2] + p10[2] + p01[2] + p11[2] + 2) >> 2);
                }
                dst[3] = (unsigned char)((aSum + 2) >> 2);
            }
        }

        // Preserve alpha coverage per atlas cell when cells are >= 8x8, else whole atlas
        const int cols = (curW >= CELL_COLS * 8 && curH >= CELL_ROWS * 8) ? CELL_COLS : 1;
        const int rows = (cols == CELL_COLS) ? CELL_ROWS : 1;
        const int cw = curW / cols;
        const int ch = curH / rows;
        for (int cy = 0; cy < rows; ++cy)
        {
            for (int cx = 0; cx < cols; ++cx)
            {
                const float targetCov = (cols == CELL_COLS) ? cellTargetCov[cy * CELL_COLS + cx] : fullTargetCov;
                if (targetCov <= 0.001f) continue;
                const int x0 = cx * cw, x1 = x0 + cw;
                const int y0 = cy * ch, y1 = y0 + ch;
                const float invArea = 1.0f / (float)(cw * ch);

                float lo = 0.65f, hi = 3.60f;
                for (int iter = 0; iter < 10; ++iter)
                {
                    float mid = 0.5f * (lo + hi);
                    int solid = 0;
                    for (int y = y0; y < y1; ++y)
                    {
                        const unsigned char *row = curBuf + ((size_t)y * (size_t)curW + (size_t)x0) * 4u;
                        for (int x = x0; x < x1; ++x, row += 4)
                        {
                            if ((float)row[3] * mid >= (float)refByte) solid++;
                        }
                    }
                    float cov = (float)solid * invArea;
                    if (cov < targetCov) lo = mid;
                    else hi = mid;
                }
                const float scale = 0.5f * (lo + hi);
                for (int y = y0; y < y1; ++y)
                {
                    unsigned char *row = curBuf + ((size_t)y * (size_t)curW + (size_t)x0) * 4u;
                    for (int x = x0; x < x1; ++x, row += 4)
                    {
                        int a = (int)((float)row[3] * scale + 0.5f);
                        row[3] = (unsigned char)(a > 255 ? 255 : (a < 0 ? 0 : a));
                    }
                }
            }
        }

        rlvkUploadTextureMipLevel(texId, m, curBuf, curW, curH);
        memcpy(prevBuf, curBuf, (size_t)curW * (size_t)curH * 4u);
        prevW = curW;
        prevH = curH;
    }

    MemFree(prevBuf);
    MemFree(curBuf);
#else
    (void)texId; (void)mip0; (void)w; (void)h; (void)mipCount; (void)alphaRef;
#endif
}

static Texture2D s_treeFoliageAtlas = {0};

static Texture2D Tree_GetFoliageAtlas(void)
{
    if (s_treeFoliageAtlas.id != 0)
        return s_treeFoliageAtlas;

    unsigned char *px = (unsigned char *)MemAlloc((unsigned int)(TREE_ATLAS_W * TREE_ATLAS_H * 4));
    if (!px)
        return (Texture2D){0};
    memset(px, 0, (size_t)TREE_ATLAS_W * (size_t)TREE_ATLAS_H * 4u);

    TreeAtlas_BakeSpruceCell(px, TREE_ATLAS_W, TREE_ATLAS_H, 0, 0);
    TreeAtlas_BakeCedarCell(px, TREE_ATLAS_W, TREE_ATLAS_H, 512, 0);
    TreeAtlas_BakePineRosetteCell(px, TREE_ATLAS_W, TREE_ATLAS_H, 1024, 0);
    TreeAtlas_BakePeachFlower(px);
    TreeAtlas_BakeLeafBlade(px, TREE_CELL_OAK_BROADLEAF);
    TreeAtlas_BakeLeafBlade(px, TREE_CELL_BIRCH_SPRIG);
    TreeAtlas_BakeLeafBlade(px, TREE_CELL_BAMBOO_FAN);
    TreeAtlas_BakeLeafBlade(px, TREE_CELL_WILLOW_WHIP);
    TreeAtlas_BakeLeafBlade(px, TREE_CELL_ACACIA_LEAFLET);

    TreeAtlas_DilateTransparentRGB(px, TREE_ATLAS_W, TREE_ATLAS_H, 8);

    Image img = {
        .data = px,
        .width = TREE_ATLAS_W,
        .height = TREE_ATLAS_H,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
    };
    s_treeFoliageAtlas = LoadTextureFromImage(img);
    if (s_treeFoliageAtlas.id != 0)
    {
        GenTextureMipmaps(&s_treeFoliageAtlas);
        TreeAtlas_UploadCoverageMips(s_treeFoliageAtlas.id, px, TREE_ATLAS_W, TREE_ATLAS_H,
                                     s_treeFoliageAtlas.mipmaps, 0.42f);
        SetTextureFilter(s_treeFoliageAtlas, Ground_GetTerrainFilterMode());
        SetTextureWrap(s_treeFoliageAtlas, TEXTURE_WRAP_CLAMP);
    }
    MemFree(px);
    return s_treeFoliageAtlas;
}

// =========================================================================
// STAGE 1: TRUNK & MULTI-ORDER BRANCH SKELETON GENERATOR (TreeSkeleton)
//   - Bishop Parallel-Transport continuous swept spline tubes (zero banding!)
//   - Exponential root buttress flare & grounding root spurs
//   - Da Vinci pipe-model multi-order branching (Order 0..3)
// =========================================================================

#define TREE_MAX_TWIG_ANCHORS 384
#define TREE_MAX_CANOPY_LOBES 32

typedef struct
{
    Vector3 pos;
    Vector3 dir;
    Vector3 up;
    float radius;
    float crownHeight01;
    float compliance;
    int order;
    int lobeGroup;
} TreeTwigAnchor;

typedef struct
{
    Vector3 center;
    float rx;
    float ry;
    float rz;
    float normalBlend;
    int cell;
    Color colCore;
    Color colTip;
} TreeCanopyLobe;

typedef struct
{
    TreeTwigAnchor anchors[TREE_MAX_TWIG_ANCHORS];
    int anchorCount;
    TreeCanopyLobe lobes[TREE_MAX_CANOPY_LOBES];
    int lobeCount;
    Vector3 crownCenter;
    float crownHeight;
} TreeSkeleton;

static void TreeSkeleton_AddAnchor(TreeSkeleton *sk, Vector3 pos, Vector3 dir,
                                   float radius, float crownH01, float compliance,
                                   int order, int lobeGroup)
{
    if (!sk || sk->anchorCount >= TREE_MAX_TWIG_ANCHORS)
        return;
    const Vector3 d = Vector3LengthSqr(dir) > 1e-6f ? Vector3Normalize(dir) : (Vector3){0.0f, 1.0f, 0.0f};
    const Vector3 ref = (fabsf(d.y) < 0.92f) ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){1.0f, 0.0f, 0.0f};
    const Vector3 right = Vector3Normalize(Vector3CrossProduct(ref, d));
    const Vector3 up = Vector3CrossProduct(d, right);
    sk->anchors[sk->anchorCount++] = (TreeTwigAnchor){
        .pos = pos,
        .dir = d,
        .up = up,
        .radius = radius,
        .crownHeight01 = fminf(1.0f, fmaxf(0.0f, crownH01)),
        .compliance = fminf(1.0f, fmaxf(0.0f, compliance)),
        .order = order,
        .lobeGroup = lobeGroup};
}

static int TreeSkeleton_AddLobe(TreeSkeleton *sk, Vector3 center, float rx, float ry, float rz,
                                float normalBlend, int cell, Color colCore, Color colTip)
{
    if (!sk || sk->lobeCount >= TREE_MAX_CANOPY_LOBES)
        return (sk && sk->lobeCount > 0) ? (sk->lobeCount - 1) : 0;
    const int idx = sk->lobeCount++;
    sk->lobes[idx] = (TreeCanopyLobe){
        .center = center,
        .rx = fmaxf(0.25f, rx),
        .ry = fmaxf(0.25f, ry),
        .rz = fmaxf(0.25f, rz),
        .normalBlend = fminf(1.0f, fmaxf(0.0f, normalBlend)),
        .cell = cell,
        .colCore = colCore,
        .colTip = colTip};
    return idx;
}

static void Tree_BasisFromDir(Vector3 dir, Vector3 *outRight, Vector3 *outFwd)
{
    const Vector3 up = Vector3Normalize(dir);
    const Vector3 ref = (fabsf(up.y) < 0.92f) ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){1.0f, 0.0f, 0.0f};
    *outRight = Vector3Normalize(Vector3CrossProduct(ref, up));
    *outFwd = Vector3CrossProduct(up, *outRight);
}

// Minimal-twist Bishop parallel transport of (right, fwd) from oldT to newT
static void Tree_TransportFrame(Vector3 oldT, Vector3 newT, Vector3 *ioRight, Vector3 *ioFwd)
{
    const Vector3 axis = Vector3CrossProduct(oldT, newT);
    const float sinLen = Vector3Length(axis);
    const float cosAng = fminf(1.0f, fmaxf(-1.0f, Vector3DotProduct(oldT, newT)));
    if (sinLen > 1e-5f)
    {
        const Vector3 k = Vector3Scale(axis, 1.0f / sinLen);
        const float ca = cosAng;
        const float sa = sinLen;
        Vector3 r = *ioRight;
        const Vector3 kXr = Vector3CrossProduct(k, r);
        const float kDr = Vector3DotProduct(k, r);
        r = Vector3Add(Vector3Add(Vector3Scale(r, ca), Vector3Scale(kXr, sa)), Vector3Scale(k, kDr * (1.0f - ca)));
        r = Vector3Subtract(r, Vector3Scale(newT, Vector3DotProduct(r, newT)));
        if (Vector3LengthSqr(r) > 1e-6f)
            *ioRight = Vector3Normalize(r);
    }
    *ioFwd = Vector3Normalize(Vector3CrossProduct(newT, *ioRight));
}

// Continuous parallel-transport swept bark tube along pts[0..ptCount-1].
// Each negative U band stores a style and one to six turns. Valley wood
// reserves the last band for per-instance selection.
// Duplicate only the seam UV, keeping positions and normals identical across it.
static void Tree_SweepBranchSpline(TreeMeshBuilder *b, const Vector3 *pts, const float *rads, int ptCount,
                                   int sides, Color colRoot, Color colTip,
                                   float compRoot, float compTip,
                                   float vStart, float vEnd, int branchOrder,
                                   float rootFlare, float flareLobes, bool capTip)
{
    if (ptCount < 2 || sides < 3 || ptCount > 24 || sides > 24)
        return;

    Vector3 ringP[24][25];
    Vector3 ringN[24][25];
    Vector2 ringUV[24][25];
    Color ringC[24];

    // Precompute azimuthal trig tables once for all rings along this branch
    float cosTab[25], sinTab[25], angTab[25], flareTab[25];
    const bool hasFlare = (rootFlare > 0.01f);
    // All orders share one material. Only the distant standalone mesh welds
    // its UV seam, after the projected-detail fade has finished.
    const bool detailedWood = !b->distant || b->instanceLod;
    const int band = b->barkStyle == MAP_BARK_AUTO ? MAP_BARK_COUNT : b->barkStyle;
    // Reserve eight units per style. Integer turns close the longitudinal
    // seam and keep grain size comparable on trunks, limbs and aerial roots.
    const float barkOrigin = -8.0f * (float)(band + 1);
    const float turns = Clamp(floorf(rads[0] * 5.0f + 0.5f), 1.0f, 6.0f);
    for (int j = 0; j <= sides; j++)
    {
        const float ang = ((float)(j % sides) / (float)sides) * (2.0f * PI);
        angTab[j] = ang;
        Nature_FastSinCos(ang, &sinTab[j], &cosTab[j]);
        // Multi-harmonic organic buttress fluting (Dai_Ngan-style ancient ribs, never a single sine pipe).
        flareTab[j] = hasFlare
            ? (0.48f + 0.28f * cosf(ang * flareLobes + 0.4f)
                     + 0.16f * sinf(ang * (flareLobes + 2.0f) - 0.25f)
                     + 0.08f * cosf(ang * 3.0f + 0.8f))
            : 0.0f;
    }

    Vector3 tangents[24];
    for (int i = 0; i < ptCount; i++)
    {
        Vector3 d;
        if (i == 0)
            d = Vector3Subtract(pts[1], pts[0]);
        else if (i == ptCount - 1)
            d = Vector3Subtract(pts[i], pts[i - 1]);
        else
            d = Vector3Subtract(pts[i + 1], pts[i - 1]);
        tangents[i] = (Vector3LengthSqr(d) > 1e-6f) ? Vector3Normalize(d) : (Vector3){0.0f, 1.0f, 0.0f};
    }

    Vector3 right, fwd;
    Tree_BasisFromDir(tangents[0], &right, &fwd);
    const float barkSentinelX = -1.0f - 0.25f * (float)branchOrder;
    const float invSegs = 1.0f / (float)(ptCount - 1);
    const bool gnarlBark = (branchOrder <= 1 && flareLobes >= 4.5f);
    float arc = 0.0f;

    for (int i = 0; i < ptCount; i++)
    {
        if (i > 0)
            Tree_TransportFrame(tangents[i - 1], tangents[i], &right, &fwd);

        const float t = (float)i * invSegs;
        if (detailedWood && i > 0)
            arc += Vector3Distance(pts[i], pts[i - 1]);
        const float vCoord = detailedWood ? arc * 0.625f : vStart + (vEnd - vStart) * t;
        const float comp = compRoot + (compTip - compRoot) * t;
        Color c = Tree_LerpColor(colRoot, colTip, t);
        c.a = (unsigned char)fminf(255.0f, fmaxf(0.0f, comp * 255.0f));
        if (b->instanceLod)
            c.a = (unsigned char)(255.0f * Clamp((pts[i].y - 0.35f) * 0.12f, 0, 0.88f));
        ringC[i] = c;

        const float flareScale = hasFlare ? (rootFlare * expf(-t * 4.6f)) : 0.0f;
        const float gnarlAmp = gnarlBark ? (0.085f * (1.0f - t * 0.45f)) : 0.0f;
        for (int j = 0; j <= sides; j++)
        {
            ringUV[i][j] = (Vector2){detailedWood ? barkOrigin + turns * (float)j / (float)sides : barkSentinelX, vCoord};
            const float ca = cosTab[j], sa = sinTab[j];
            const Vector3 radial = Vector3Add(Vector3Scale(right, ca), Vector3Scale(fwd, sa));
            const Vector3 tangentTheta = Vector3Add(Vector3Scale(right, -sa), Vector3Scale(fwd, ca));
            const float flute = (flareScale > 0.01f) ? (1.0f + flareScale * flareTab[j]) : 1.0f;
            float gnarl = 1.0f;
            float dGnarl = 0.0f;
            if (gnarlAmp > 0.001f)
            {
                float s1, c1, s2, c2;
                Nature_FastSinCos(angTab[j] * 3.0f + t * 5.2f, &s1, &c1);
                Nature_FastSinCos(angTab[j] * 5.0f - t * 8.4f, &s2, &c2);
                gnarl = 1.0f + gnarlAmp * (0.62f * s1 + 0.38f * c2);
                dGnarl = gnarlAmp * (0.62f * 3.0f * c1 - 0.38f * 5.0f * s2);
            }
            const float rad = rads[i] * flute * gnarl;
            ringP[i][j] = Vector3Add(pts[i], Vector3Scale(radial, rad));
            const Vector3 perturbedN = Vector3Subtract(radial, Vector3Scale(tangentTheta, dGnarl * 0.55f));
            Vector3 nFinal = Vector3Normalize(perturbedN);
            // Blend branch-socket normals toward the outward trunk radial vector so forks merge seamlessly.
            if (branchOrder == 1 && t < 0.28f)
            {
                const float joint = (1.0f - t * (1.0f / 0.28f)) * 0.46f;
                const Vector3 trRad = {ringP[i][j].x, 0.15f, ringP[i][j].z};
                const float trLenSq = Vector3LengthSqr(trRad);
                if (trLenSq > 1e-4f)
                    nFinal = Vector3Normalize(Vector3Lerp(nFinal, Vector3Scale(trRad, 1.0f / sqrtf(trLenSq)), joint));
            }
            ringN[i][j] = nFinal;
        }
    }

    // Tangents of the displaced rings include taper, fluting and the changing axis.
    if (detailedWood && sides >= 5) {
        for (int i = 0; i < ptCount; ++i) {
            for (int j = 0; j < sides; ++j) {
                Vector3 around = Vector3Subtract(ringP[i][j + 1], ringP[i][j ? j - 1 : sides - 1]);
                Vector3 along = Vector3Subtract(ringP[i + 1 < ptCount ? i + 1 : i][j],
                                                ringP[i ? i - 1 : i][j]);
                Vector3 n = Vector3CrossProduct(around, along);
                if (Vector3DotProduct(n, ringN[i][j]) > 1e-8f)
                    ringN[i][j] = Vector3Normalize(n);
            }
            ringN[i][sides] = ringN[i][0];
        }
    }

    for (int i = 0; i < ptCount - 1; i++)
    {
        for (int j = 0; j < sides; j++)
        {
            // Outward CCW winding: cross(fwd, tangent) == +radial for hardware backface culling & Early-Z.
            TreeBuilder_PushTri(b,
                                ringP[i][j], ringN[i][j], ringUV[i][j], ringC[i],
                                ringP[i + 1][j + 1], ringN[i + 1][j + 1], ringUV[i + 1][j + 1], ringC[i + 1],
                                ringP[i + 1][j], ringN[i + 1][j], ringUV[i + 1][j], ringC[i + 1]);
            TreeBuilder_PushTri(b,
                                ringP[i][j], ringN[i][j], ringUV[i][j], ringC[i],
                                ringP[i][j + 1], ringN[i][j + 1], ringUV[i][j + 1], ringC[i],
                                ringP[i + 1][j + 1], ringN[i + 1][j + 1], ringUV[i + 1][j + 1], ringC[i + 1]);
        }
    }

    if (capTip)
    {
        const int last = ptCount - 1;
        const Vector3 apex = Vector3Add(pts[last], Vector3Scale(tangents[last], fmaxf(rads[last] * 2.2f, 0.04f)));
        for (int j = 0; j < sides; j++)
        {
            TreeBuilder_PushTri(b,
                                ringP[last][j], ringN[last][j], ringUV[last][j], ringC[last],
                                ringP[last][j + 1], ringN[last][j + 1], ringUV[last][j + 1], ringC[last],
                                apex, tangents[last], ringUV[last][j], ringC[last]);
        }
    }
}

static inline Vector3 Tree_EvalQuadBezier(Vector3 p0, Vector3 p1, Vector3 p2, float t)
{
    const float u = 1.0f - t;
    const float uu = u * u;
    const float ut2 = 2.0f * u * t;
    const float tt = t * t;
    return (Vector3){
        uu * p0.x + ut2 * p1.x + tt * p2.x,
        uu * p0.y + ut2 * p1.y + tt * p2.y,
        uu * p0.z + ut2 * p1.z + tt * p2.z};
}

static void Tree_BuildCurvedLimb(TreeMeshBuilder *b, TreeSkeleton *sk,
                                 Vector3 p0, Vector3 p1, Vector3 p2,
                                 float r0, float r1, int segs, int sides,
                                 Color barkA, Color barkB,
                                 float comp0, float comp1, float v0, float v1,
                                 int order, int lobeGroup, float crownH01)
{
    if (segs < 2)
        segs = 2;
    if (segs > 10)
        segs = 10;
    Vector3 pts[11];
    float rads[11];
    const Vector3 startTan = Vector3Normalize(Vector3Subtract(p1, p0));
    pts[0] = Vector3Subtract(p0, Vector3Scale(startTan, r0 * 0.45f));
    rads[0] = r0 * 1.12f;
    const float invSegs = 1.0f / (float)segs;
    for (int i = 1; i <= segs; i++)
    {
        const float t = (float)i * invSegs;
        pts[i] = Tree_EvalQuadBezier(p0, p1, p2, t);
        rads[i] = r0 + (r1 - r0) * powf(t, 0.85f);
    }
    Tree_SweepBranchSpline(b, pts, rads, segs + 1, sides, barkA, barkB,
                           comp0, comp1, v0, v1, order, 0.0f, 0.0f, order >= 2);
    if (sk)
    {
        const bool bladeSprig = lobeGroup >= 0 && lobeGroup < sk->lobeCount &&
                               sk->lobes[lobeGroup].cell >= TREE_CELL_PEACH_BLOSSOM;
        const Vector3 tipDir = bladeSprig ? Vector3Subtract(p2, p1)
                                        : Vector3Normalize(Vector3Subtract(pts[segs], pts[segs - 1]));
        TreeSkeleton_AddAnchor(sk, pts[segs], tipDir, r1, crownH01, comp1, order, lobeGroup);
    }
}

// =========================================================================
// STAGE 2 & 3b: CANOPY VOLUME SOLVER & 3D CUPPED SPRIG EMITTER
// =========================================================================

static void Tree_EmitSprigCard(TreeMeshBuilder *b, Vector3 origin,
                               float yaw, float pitch, float roll,
                               float length, float width, float droop, float cup,
                               const TreeCanopyLobe *lobe, float leafRank,
                               float windFlex, int lenSegs, Color tintMod)
{
    const int cell = lobe ? lobe->cell : TREE_CELL_OAK_BROADLEAF;
    const int colIdx = cell & 3;
    const int rowIdx = cell >> 2;
    const float uMin = (float)colIdx * 0.25f + 0.0045f;
    const float uMax = (float)(colIdx + 1) * 0.25f - 0.0045f;
    const float vMin = (float)rowIdx * 0.50f + 0.0090f;
    const float vMax = (float)(rowIdx + 1) * 0.50f - 0.0090f;

    float sy, cy, sp, cp, sr, cr;
    Nature_FastSinCos(yaw, &sy, &cy);
    Nature_FastSinCos(pitch, &sp, &cp);
    Nature_FastSinCos(roll, &sr, &cr);

    const Vector3 fwd = {sy * cp, -sp, cy * cp};
    const Vector3 baseRight = {cy, 0.0f, -sy};
    const Vector3 baseUp = Vector3CrossProduct(fwd, baseRight);
    const Vector3 right = Vector3Add(Vector3Scale(baseRight, cr), Vector3Scale(baseUp, sr));
    const Vector3 up = Vector3Subtract(Vector3Scale(baseUp, cr), Vector3Scale(baseRight, sr));

    const int rankBucket = (int)fminf(63.0f, fmaxf(0.0f, floorf(leafRank * 63.99f)));
    Vector3 cardMid = Vector3Add(origin, Vector3Scale(fwd, length * 0.55f));
    cardMid.y -= droop * 0.30f;
    float shell01 = 0.65f;
    if (lobe)
    {
        const Vector3 rel = {
            (cardMid.x - lobe->center.x) / lobe->rx,
            (cardMid.y - lobe->center.y) / lobe->ry,
            (cardMid.z - lobe->center.z) / lobe->rz};
        const float rDist = fminf(1.0f, Vector3Length(rel));
        const float hBias = MapMath_SmoothStep01(-1.0f, 1.0f, rel.y);
        shell01 = fminf(1.0f, fmaxf(0.0f, rDist * 0.58f + hBias * 0.42f));
    }
    const int shellBucket = (int)fminf(63.0f, fmaxf(0.0f, floorf(shell01 * 63.99f)));

    Vector3 gridP[4][3];
    Vector3 gridN[4][3];
    Vector2 gridUV[4][3];
    Color gridC[4][3];

    const int rows = (lenSegs < 1) ? 1 : (lenSegs > 3 ? 3 : lenSegs);
    const float invRows = 1.0f / (float)rows;
    const Color baseCol = lobe ? Tree_LerpColor(lobe->colCore, lobe->colTip, shell01 * 0.55f) : WHITE;
    const Color tipCol = lobe ? Tree_LerpColor(lobe->colCore, lobe->colTip, fminf(1.0f, 0.45f + shell01 * 0.55f)) : WHITE;
    const float tintR = (float)tintMod.r * (1.0f / 255.0f);
    const float tintG = (float)tintMod.g * (1.0f / 255.0f);
    const float tintB = (float)tintMod.b * (1.0f / 255.0f);
    const float invRx = lobe ? (1.0f / lobe->rx) : 1.0f;
    const float invRy = lobe ? (1.0f / lobe->ry) : 1.0f;
    const float invRz = lobe ? (1.0f / lobe->rz) : 1.0f;

    for (int r = 0; r <= rows; r++)
    {
        const float t = (float)r * invRows;
        const float yDrop = -droop * t * t;
        const float flex = windFlex * (0.28f + 0.72f * t);
        const unsigned char ca = (unsigned char)fminf(255.0f, fmaxf(0.0f, flex * 255.0f));
        const Color rowC = Tree_LerpColor(baseCol, tipCol, t);
        const Color col = {
            (unsigned char)fminf(255.0f, (float)rowC.r * tintR),
            (unsigned char)fminf(255.0f, (float)rowC.g * tintG),
            (unsigned char)fminf(255.0f, (float)rowC.b * tintB),
            ca};
        const float vCoord = (float)shellBucket + vMax + (vMin - vMax) * t;
        const float cupArch = -cup * (0.35f + 0.65f * sinf(t * PI));
        const Vector3 rowBase = {
            origin.x + fwd.x * (length * t),
            origin.y + fwd.y * (length * t) + yDrop,
            origin.z + fwd.z * (length * t)};

        for (int c = 0; c <= 2; c++)
        {
            const float u = (float)c * 0.5f;
            const float s = u * 2.0f - 1.0f;
            const float cupLift = cupArch * (s * s);
            const Vector3 pos = {
                rowBase.x + right.x * (s * width * 0.5f) + up.x * cupLift,
                rowBase.y + right.y * (s * width * 0.5f) + up.y * cupLift,
                rowBase.z + right.z * (s * width * 0.5f) + up.z * cupLift};

            const Vector3 nGeom = Vector3Normalize(Vector3Add(up, Vector3Add(Vector3Scale(right, s * 0.25f), (Vector3){0.0f, 0.30f, 0.0f})));
            Vector3 nFinal = nGeom;
            if (lobe && lobe->normalBlend > 0.01f)
            {
                const Vector3 rel = {
                    (pos.x - lobe->center.x) * invRx,
                    (pos.y - lobe->center.y) * invRy,
                    (pos.z - lobe->center.z) * invRz};
                if (Vector3LengthSqr(rel) > 1e-4f)
                {
                    const Vector3 nLobe = Vector3Normalize(rel);
                    nFinal = Vector3Normalize(Vector3Lerp(nGeom, nLobe, lobe->normalBlend));
                }
            }

            gridP[r][c] = pos;
            gridN[r][c] = nFinal;
            gridUV[r][c] = (Vector2){
                (float)rankBucket + uMin + (uMax - uMin) * u,
                vCoord};
            gridC[r][c] = col;
        }
    }

    for (int r = 0; r < rows; r++)
    {
        for (int c = 0; c < 2; c++)
        {
            TreeBuilder_PushTri(b, gridP[r][c], gridN[r][c], gridUV[r][c], gridC[r][c],
                                gridP[r + 1][c], gridN[r + 1][c], gridUV[r + 1][c], gridC[r + 1][c],
                                gridP[r + 1][c + 1], gridN[r + 1][c + 1], gridUV[r + 1][c + 1], gridC[r + 1][c + 1]);
            TreeBuilder_PushTri(b, gridP[r][c], gridN[r][c], gridUV[r][c], gridC[r][c],
                                gridP[r + 1][c + 1], gridN[r + 1][c + 1], gridUV[r + 1][c + 1], gridC[r + 1][c + 1],
                                gridP[r][c + 1], gridN[r][c + 1], gridUV[r][c + 1], gridC[r][c + 1]);
        }
    }
}

static void Tree_EmitConiferBough(TreeMeshBuilder *b, Vector3 origin, float yaw, float pitch,
                                  float length, float width, float droop,
                                  const TreeCanopyLobe *lobe, float leafRank,
                                  Color tintMod, float windFlex, int lod, unsigned int *rng)
{
    const int segs = (lod == 0) ? 2 : 1;
    Tree_EmitSprigCard(b, origin, yaw, pitch, (Tree_NextRand(rng) - 0.5f) * 0.14f,
                       length, width, droop, width * 0.22f, lobe, leafRank, windFlex, segs, tintMod);
    if (lod <= 1)
    {
        float sy, cy;
        Nature_FastSinCos(yaw, &sy, &cy);
        for (int sd = -1; sd <= 1; sd += 2)
        {
            const Vector3 fOrig = {origin.x + sy * length * 0.14f, origin.y - 0.05f, origin.z + cy * length * 0.14f};
            const float subRank = fminf(0.99f, leafRank + (sd < 0 ? 0.08f : -0.05f));
            Tree_EmitSprigCard(b, fOrig,
                               yaw + (float)sd * (0.28f + Tree_NextRand(rng) * 0.16f),
                               pitch - 0.14f,
                               (float)sd * (0.48f + Tree_NextRand(rng) * 0.18f),
                               length * (0.82f + Tree_NextRand(rng) * 0.14f),
                               width * 0.84f, droop * 1.08f, width * 0.18f,
                               lobe, fmaxf(0.02f, subRank), windFlex, 1, tintMod);
        }
    }
}

static void Tree_EmitLeafBlade(TreeMeshBuilder *b, Vector3 root, Vector3 dir, Vector3 up,
                               float length, float width, TreeAtlasCell cell,
                               const TreeCanopyLobe *lobe, float rank,
                               float shell, Color base, Color tip, bool folded)
{
    const Vector3 right = Vector3Normalize(Vector3CrossProduct(up, dir));
    const Vector3 normal = Vector3CrossProduct(dir, right);
    const Vector3 baseCenter = Vector3Subtract(root, Vector3Scale(dir, 0.065f * length));
    const Vector3 tipCenter = Vector3Add(baseCenter, Vector3Add(Vector3Scale(dir, length),
                                                                Vector3Scale(normal, -0.18f * length)));
    const Rectangle rect = TreeAtlas_LeafRect(cell);
    const float rankBucket = floorf(Clamp(rank, 0.0f, 0.999f) * 64.0f);
    const float shellBucket = floorf(Clamp(shell, 0.0f, 0.999f) * 64.0f);
    const float u0 = rankBucket + (rect.x + 8.0f) / TREE_ATLAS_W;
    const float u1 = rankBucket + (rect.x + rect.width - 8.0f) / TREE_ATLAS_W;
    const float v0 = shellBucket + (rect.y + rect.height - 8.0f) / TREE_ATLAS_H;
    const float v1 = shellBucket + (rect.y + 8.0f) / TREE_ATLAS_H;
    const int halves = folded ? 2 : 1;
    const float foldSign = (((int)(rank * 127.0f)) & 1) ? 1.0f : -1.0f;
    const float lobeBlend = (lobe && lobe->normalBlend > 0.01f) ? lobe->normalBlend : 0.0f;
    const float invRx = lobe ? (1.0f / fmaxf(lobe->rx, 0.05f)) : 1.0f;
    const float invRy = lobe ? (1.0f / fmaxf(lobe->ry, 0.05f)) : 1.0f;
    const float invRz = lobe ? (1.0f / fmaxf(lobe->rz, 0.05f)) : 1.0f;

    // Distinct cool/dark base -> warm/bright tip per shoot (Dai_Ngan shootVS ramp: 0.778..1.186).
    const Color baseShaded = {
        (unsigned char)Clamp((float)base.r * 0.78f, 0.0f, 255.0f),
        (unsigned char)Clamp((float)base.g * 0.80f, 0.0f, 255.0f),
        (unsigned char)Clamp((float)base.b * 0.84f, 0.0f, 255.0f),
        base.a};
    const Color tipShaded = {
        (unsigned char)Clamp((float)tip.r * 1.12f, 0.0f, 255.0f),
        (unsigned char)Clamp((float)tip.g * 1.10f, 0.0f, 255.0f),
        (unsigned char)Clamp((float)tip.b * 1.02f, 0.0f, 255.0f),
        tip.a};

    Vector3 p[3][2];
    Vector3 n[3];
    Vector2 uv[3][2];
    for (int i = 0; i <= halves; i++)
    {
        const float column = (float)i / (float)halves;
        const float span = column - 0.5f;
        // Stronger V-fold along the central stalk so shoots never flatten into cardboard planes.
        const Vector3 edge = Vector3Add(Vector3Scale(right, width * span),
                                       Vector3Scale(normal, foldSign * -0.40f * width * fabsf(span)));
        p[i][0] = Vector3Add(baseCenter, edge);
        p[i][1] = Vector3Add(tipCenter, Vector3Add(edge, Vector3Scale(normal, foldSign * width * span * 0.24f)));
        // Preserve distinct left/right wing normals so one half catches sun while the other drops into shadow.
        Vector3 nGeom = Vector3Normalize(Vector3Add(normal, Vector3Scale(right, 0.96f * span)));
        if (nGeom.y < 0.0f)
            nGeom = Vector3Scale(nGeom, -1.0f);
        if (lobeBlend > 0.01f)
        {
            const Vector3 midP = Vector3Scale(Vector3Add(p[i][0], p[i][1]), 0.5f);
            const Vector3 rel = {
                (midP.x - lobe->center.x) * invRx,
                (midP.y - lobe->center.y) * invRy + 0.08f,
                (midP.z - lobe->center.z) * invRz};
            const float relSq = Vector3LengthSqr(rel);
            if (relSq > 1e-4f)
            {
                const Vector3 nLobe = Vector3Scale(rel, 1.0f / sqrtf(relSq));
                // Keep 72% real V-folded shoot normal (prevents flat sphere-shaded slabs!).
                const Vector3 blended = Vector3Lerp(nGeom, nLobe, lobeBlend * 0.28f);
                const float bSq = Vector3LengthSqr(blended);
                nGeom = (bSq > 1e-6f) ? Vector3Scale(blended, 1.0f / sqrtf(bSq)) : nLobe;
            }
        }
        else
        {
            const Vector3 lifted = Vector3Add(nGeom, (Vector3){0.0f, 0.14f, 0.0f});
            nGeom = Vector3Normalize(lifted);
        }
        n[i] = nGeom;
        const float u = u0 + (u1 - u0) * column;
        uv[i][0] = (Vector2){u, v0};
        uv[i][1] = (Vector2){u, v1};
    }

    for (int i = 0; i < halves; i++)
    {
        TreeBuilder_PushTri(b, p[i][0], n[i], uv[i][0], baseShaded,
                            p[i][1], n[i], uv[i][1], tipShaded,
                            p[i + 1][1], n[i + 1], uv[i + 1][1], tipShaded);
        TreeBuilder_PushTri(b, p[i][0], n[i], uv[i][0], baseShaded,
                            p[i + 1][1], n[i + 1], uv[i + 1][1], tipShaded,
                            p[i + 1][0], n[i + 1], uv[i + 1][0], baseShaded);
    }
}

static Vector3 Tree_SprigPoint(Vector3 root, Vector3 axis, Vector3 bend, float t)
{
    return Vector3Add(root, Vector3Add(Vector3Scale(axis, t), Vector3Scale(bend, t * t)));
}

// One set of leaf positions per shoot. Each lower LOD retains evenly
// spaced pairs from the same set, with a modest coverage compensation.
static void Tree_EmitLeafSpray(TreeMeshBuilder *b, Vector3 origin, float yaw, float pitch,
                               float length, float droop, const TreeCanopyLobe *lobe,
                               float rank, float windFlex, int lod, unsigned int seed)
{
    const TreeAtlasCell cell = (TreeAtlasCell)lobe->cell;
    const bool flower = cell == TREE_CELL_PEACH_BLOSSOM;
    const bool bamboo = cell == TREE_CELL_BAMBOO_FAN;
    const bool willow = cell == TREE_CELL_WILLOW_WHIP;
    const bool trailing = willow && pitch > 0.90f;
    const bool acacia = cell == TREE_CELL_ACACIA_LEAFLET;
    const bool birch = cell == TREE_CELL_BIRCH_SPRIG;
    const int pairs = trailing ? 4 : (acacia ? 4 : 3);
    const int stride = (lod == 0) ? 1 : ((lod == 1) ? 1 : 2);
    const float sizeGain = bamboo
        ? ((lod == 0) ? 1.04f : ((lod == 1) ? 1.24f : 1.48f))
        : ((lod == 0) ? 1.02f : ((lod == 1) ? 1.22f : 1.44f));
    const float bladeLength = flower ? 0.29f : (acacia ? 0.48f : (willow ? 0.62f : (bamboo ? 0.72f : 0.70f)));
    const float bladeRatio = flower ? 1.06f : (bamboo ? 0.64f : (willow ? 0.46f : (birch ? 0.88f : 0.90f)));
    float sy, cy, sp, cp;
    Nature_FastSinCos(yaw, &sy, &cy);
    Nature_FastSinCos(pitch, &sp, &cp);
    const Vector3 dir = {sy * cp, -sp, cy * cp};
    const Vector3 across = {cy, 0.0f, -sy};
    const Vector3 up = Vector3CrossProduct(dir, across);
    const Vector3 axis = Vector3Scale(dir, length);
    const Vector3 bend = {across.x * length * 0.10f, -droop, across.z * length * 0.10f};
    const Color twig = flower ? (Color){87, 56, 52, 255} : (Color){78, 89, 46, 255};

    if (lod == 0)
    {
        const Vector3 pts[3] = {origin, Tree_SprigPoint(origin, axis, bend, 0.50f),
                                        Tree_SprigPoint(origin, axis, bend, 1.0f)};
        const float radius = trailing ? 0.011f : 0.009f;
        const float radii[3] = {radius, radius * 0.56f, radius * 0.22f};
        Tree_SweepBranchSpline(b, pts, radii, 3, 3, twig, twig,
                               windFlex * 0.50f, windFlex * 0.86f, 0.78f, 0.97f, 3, 0.0f, 0.0f, false);
    }

    for (int pair = lod ? 1 : 0; pair < pairs; pair += stride)
    {
        for (int side = -1; side <= 1; side += 2)
        {
            unsigned int leafSeed = Nature_HashU32(seed ^ ((unsigned int)(pair * 2 + (side > 0)) * 0x9e3779b9u));
            const float t = (0.43f + (float)pair + 0.43f * Tree_NextRand(&leafSeed)) / (float)pairs;
            const Vector3 base = Tree_SprigPoint(origin, axis, bend, t);
            const float sideAngle = (float)side * (0.70f + Tree_NextRand(&leafSeed) * 0.89f);
            const float tilt = (Tree_NextRand(&leafSeed) - 0.48f) * 1.06f;
            const Vector3 direction = Vector3Normalize(Vector3Add(dir, Vector3Add(Vector3Scale(across, sideAngle),
                                                                                  Vector3Scale(up, tilt))));
            const float roll = (Tree_NextRand(&leafSeed) - 0.5f) * (flower ? 3.80f : 2.15f);
            const Vector3 leafUp = Vector3Normalize(Vector3Add(up, Vector3Scale(across, roll)));
            const Vector3 rel = {(base.x - lobe->center.x) / lobe->rx, (base.y - lobe->center.y) / lobe->ry,
                                 (base.z - lobe->center.z) / lobe->rz};
            const float shell = 0.58f * fminf(1.0f, Vector3Length(rel))
                              + 0.42f * MapMath_SmoothStep01(-1.0f, 1.0f, rel.y);
            const float leafRank = rank + (Tree_NextRand(&leafSeed) - 0.5f) * 0.32f;
            const float size = bladeLength * sizeGain * (0.80f + 0.47f * Tree_NextRand(&leafSeed))
                             * (0.95f + 0.10f * length);
            const float colorMix = 0.20f + shell * 0.42f + Tree_NextRand(&leafSeed) * 0.36f;
            Color a = Tree_LerpColor(lobe->colCore, lobe->colTip, colorMix);
            Color z = Tree_LerpColor(lobe->colCore, lobe->colTip, colorMix + 0.15f);
            a.a = (unsigned char)(windFlex * (0.52f + 0.30f * t) * 255.0f);
            z.a = (unsigned char)(windFlex * (0.62f + 0.38f * t) * 255.0f);
            Vector3 start = base;
            if (flower)
            {
                start = Vector3Subtract(base, Vector3Scale(direction, size * 0.30f));
                z.a = a.a;
            }
            // V-fold close-up LOD0 shoots (4 tris) while keeping LOD1/2 sleek (2 tris) for vista FPS.
            const bool folded = (lod == 0) && !flower;
            Tree_EmitLeafBlade(b, start, direction, leafUp, size, size * bladeRatio, cell, lobe, leafRank, shell, a, z, folded);
        }
    }
}

static void Tree_EmitTwigFan(TreeMeshBuilder *b, Vector3 root, float yaw, float span,
                             const TreeCanopyLobe *lobe, float rank, float flex, int lod, unsigned int seed)
{
    const bool blossom = lobe->cell == TREE_CELL_PEACH_BLOSSOM;
    const int shoots = blossom ? 5 : 3;
    const float turns[5] = {0.10f, -1.14f, 1.25f, 2.08f, -2.42f};
    const float pitches[5] = {-0.64f, 0.24f, -0.16f, -0.88f, 0.44f};
    for (int i = 0; i < shoots; i++)
    {
        const float angle = yaw + turns[i] + (Tree_NextRand(&seed) - 0.5f) * 0.54f;
        const float pitch = pitches[i] + (Tree_NextRand(&seed) - 0.5f) * 0.88f;
        if (lod == 2 && i == 1)
            continue;
        Tree_EmitLeafSpray(b, root, angle, pitch, span * (i == 0 ? 1.10f : 0.85f),
                           0.16f, lobe, rank, flex, lod, seed);
    }
}

static void Tree_BuildPeachBlossom(TreeMeshBuilder *b, TreeSkeleton *sk, int lod, unsigned int *rng)
{
    const int trunkSides = (lod == 0) ? 8 : (lod == 1 ? 6 : 4);
    const int boughSides = (lod == 0) ? 6 : 4;

    const Color barkA = {50, 32, 34, 255};
    const Color barkB = {78, 52, 50, 255};
    const Color colCore = {193, 139, 162, 255};
    const Color colTip = {255, 248, 250, 255};

    const int rings = 7;
    Vector3 spine[10];
    float spineR[10];
    const float trunkH = 2.35f;
    const float baseR = 0.35f;
    for (int s = 0; s < rings; s++)
    {
        const float t = (float)s / (float)(rings - 1);
        const float sx = 0.42f * t + 0.18f * sinf(t * PI * 1.4f);
        const float sz = 0.22f * sinf(t * PI * 1.1f);
        spine[s] = (Vector3){sx, -0.25f + t * (trunkH + 0.25f), sz};
        spineR[s] = baseR * powf(1.0f - t * 0.48f, 0.72f);
    }
    Tree_SweepBranchSpline(b, spine, spineR, rings, trunkSides, barkA, barkB,
                           0.0f, 0.20f, 0.0f, 0.42f, 0, 0.56f, 5.0f, false);

    if (lod <= 1)
    {
        unsigned int rootSeed = *rng;
        for (int r = 0; r < 4; r++)
        {
            const float a = (float)r * (PI * 0.5f) + 0.38f + (Tree_NextRand(&rootSeed) - 0.5f) * 0.25f;
            float sa, ca;
            Nature_FastSinCos(a, &sa, &ca);
            const Vector3 rp[4] = {
                {spine[0].x + ca * 0.16f, 0.34f, spine[0].z + sa * 0.16f},
                {spine[0].x + ca * 0.42f, 0.12f, spine[0].z + sa * 0.42f},
                {spine[0].x + ca * 0.70f, -0.06f, spine[0].z + sa * 0.70f},
                {spine[0].x + ca * 0.94f, -0.32f, spine[0].z + sa * 0.94f}};
            const float rr[4] = {0.14f, 0.095f, 0.055f, 0.022f};
            Tree_SweepBranchSpline(b, rp, rr, 4, 5, barkA, barkA, 0.0f, 0.0f, 0.0f, 0.14f, 1, 0.0f, 0.0f, true);
        }
    }

    const int macroLobeIdx = TreeSkeleton_AddLobe(sk, (Vector3){0.45f, 3.35f, 0.10f},
                                                  3.65f, 1.85f, 3.65f, 0.78f,
                                                  TREE_CELL_PEACH_BLOSSOM, colCore, colTip);
    const TreeCanopyLobe *macroLobe = &sk->lobes[macroLobeIdx];

    const int boughCount = 6;
    for (int i = 0; i < boughCount; i++)
    {
        const bool lowerTier = (i < 3);
        const float tTrunk = lowerTier ? (0.64f + 0.12f * (float)i) : (0.86f + 0.06f * (float)(i - 3));
        int idx0 = (int)(tTrunk * (float)(rings - 1));
        if (idx0 >= rings - 1)
            idx0 = rings - 2;
        const float subT = tTrunk * (float)(rings - 1) - (float)idx0;
        const Vector3 orig = Vector3Lerp(spine[idx0], spine[idx0 + 1], subT);
        const float rParent = spineR[idx0] + (spineR[idx0 + 1] - spineR[idx0]) * subT;

        const float ang = lowerTier
                              ? ((float)i * (2.0f * PI / 3.0f) + 0.25f + (Tree_NextRand(rng) - 0.5f) * 0.28f)
                              : ((float)(i - 3) * (2.0f * PI / 3.0f) + 1.32f + (Tree_NextRand(rng) - 0.5f) * 0.28f);
        const float reach = (lowerTier ? 3.25f : 2.35f) * (0.88f + Tree_NextRand(rng) * 0.24f);
        const float midLift = lowerTier ? (1.10f + Tree_NextRand(rng) * 0.30f) : (1.55f + Tree_NextRand(rng) * 0.35f);
        const float tipLift = lowerTier ? (1.28f + Tree_NextRand(rng) * 0.35f) : (2.15f + Tree_NextRand(rng) * 0.42f);

        float sa, ca;
        Nature_FastSinCos(ang, &sa, &ca);
        const Vector3 mid = {orig.x + ca * reach * 0.54f, orig.y + midLift, orig.z + sa * reach * 0.54f};
        const Vector3 tip = {orig.x + ca * reach, orig.y + tipLift, orig.z + sa * reach};

        const float r1Base = fmaxf(0.065f, rParent * 0.62f);
        const float r1Tip = fmaxf(0.022f, r1Base * 0.32f);
        Tree_BuildCurvedLimb(b, sk, orig, mid, tip, r1Base, r1Tip, (lod == 0) ? 5 : 3, boughSides,
                             barkA, barkB, 0.20f, 0.54f, 0.42f, 0.78f, 1, macroLobeIdx, lowerTier ? 0.55f : 0.82f);

        const float mainRank = 0.25f + 0.55f * Tree_NextRand(rng);
        Tree_EmitTwigFan(b, tip, PI * 0.5f - ang,
                         lowerTier ? 1.18f : 1.08f, macroLobe, mainRank, 0.82f, lod, *rng);

        const int secCount = 3;
        for (int s = 0; s < secCount; s++)
        {
            const float st = 0.30f + 0.26f * (float)s;
            const Vector3 sOrig = Tree_EvalQuadBezier(orig, mid, tip, st);
            const float side = (s == 1) ? -1.0f : 1.0f;
            const float sAng = ang + side * (0.64f + Tree_NextRand(rng) * 0.32f);
            const float sReach = reach * (0.46f - 0.05f * (float)s);
            const float sLift = (lowerTier ? 0.62f : 0.92f) + Tree_NextRand(rng) * 0.37f;
            float ssa, sca;
            Nature_FastSinCos(sAng, &ssa, &sca);
            const Vector3 sMid = {sOrig.x + sca * sReach * 0.52f, sOrig.y + sLift * 0.70f, sOrig.z + ssa * sReach * 0.52f};
            const Vector3 sTip = {sOrig.x + sca * sReach, sOrig.y + sLift, sOrig.z + ssa * sReach};
            const float r2Base = fmaxf(0.024f, r1Base * 0.46f * (1.0f - st * 0.30f));
            Tree_BuildCurvedLimb(b, sk, sOrig, sMid, sTip, r2Base, 0.010f, (lod == 0) ? 3 : 2, 4,
                                 barkB, barkB, 0.44f, 0.72f, 0.68f, 0.92f, 2, macroLobeIdx, lowerTier ? 0.62f : 0.88f);

            const float rank = 0.18f + 0.74f * Tree_NextRand(rng);
            Tree_EmitTwigFan(b, sTip, PI * 0.5f - sAng,
                             lowerTier ? 0.96f : 0.89f, macroLobe, rank, 0.86f, lod, *rng);
        }
    }

    const Vector3 topP = spine[rings - 1];
    for (int i = 0; i < 3; i++)
    {
        const float yaw = 0.55f + (float)i * (2.0f * PI / 3.0f);
        float sy, cy;
        Nature_FastSinCos(yaw, &sy, &cy);
        const Vector3 end = {topP.x + sy * 0.72f, topP.y + 1.18f, topP.z + cy * 0.72f};
        const Vector3 mid = {topP.x + sy * 0.21f, topP.y + 0.74f, topP.z + cy * 0.21f};
        Tree_BuildCurvedLimb(b, NULL, topP, mid, end, 0.042f, 0.010f, 2, 4,
                             barkA, barkB, 0.44f, 0.84f, 0.65f, 0.96f, 2, macroLobeIdx, 0.92f);
        Tree_EmitTwigFan(b, end, yaw, 1.04f, macroLobe, 0.18f + (float)i * 0.14f, 0.88f, lod, *rng + (unsigned int)i);
    }
}

// =========================================================================
// ARCHETYPE BUILDERS (USING THE 3-STAGE PIPELINE)
// =========================================================================

static void Tree_BuildAlpineConifer(TreeMeshBuilder *b, TreeSkeleton *sk, MapTreeArchetype archetype, int lod, unsigned int *rng)
{
    const bool isSlim = (archetype == MAP_TREE_COLUMNAR_TAIGA_SPRUCE);
    const bool isBroad = (archetype == MAP_TREE_OLD_GROWTH_FIR);
    const int cell = isSlim ? TREE_CELL_CEDAR : TREE_CELL_SPRUCE;
    const int trunkSides = (lod == 0) ? 7 : (lod == 1 ? 5 : 4);
    const int boughSides = (lod == 0) ? 5 : 4;

    const Color barkA = {54, 40, 30, 255};
    const Color barkB = {74, 58, 44, 255};
    const float H = isSlim ? 9.2f : (isBroad ? 8.2f : 8.6f);
    const float baseR = isSlim ? 0.24f : (isBroad ? 0.36f : 0.30f);

    const int trunkRings = (lod == 0) ? 9 : 6;
    Vector3 trunkPts[10];
    float trunkR[10];
    for (int i = 0; i < trunkRings; i++)
    {
        const float t = (float)i / (float)(trunkRings - 1);
        trunkPts[i] = (Vector3){sinf(t * 2.3f) * 0.09f, -0.25f + t * (H + 0.15f), cosf(t * 1.9f) * 0.07f - 0.07f};
        trunkR[i] = baseR * (1.0f - t * 0.93f);
    }
    Tree_SweepBranchSpline(b, trunkPts, trunkR, trunkRings, trunkSides, barkA, barkB,
                           0.0f, 0.45f, 0.0f, 1.0f, 0, 0.56f, 5.0f, true);

    if (lod <= 1)
    {
        for (int r = 0; r < 4; r++)
        {
            const float a = (float)r * (PI * 0.5f) + 0.35f;
            float sa, ca;
            Nature_FastSinCos(a, &sa, &ca);
            const Vector3 rp[3] = {
                {ca * 0.12f, 0.58f, sa * 0.12f},
                {ca * 0.48f, 0.12f, sa * 0.48f},
                {ca * 0.88f, -0.24f, sa * 0.88f}};
            const float rr[3] = {0.13f, 0.08f, 0.025f};
            Tree_SweepBranchSpline(b, rp, rr, 3, 4, barkA, barkA, 0.0f, 0.0f, 0.0f, 0.15f, 1, 0.0f, 0.0f, true);
        }
    }

    const int lobeIdx = TreeSkeleton_AddLobe(sk, (Vector3){0.0f, H * 0.48f, 0.0f},
                                             isSlim ? 1.8f : 2.8f, H * 0.46f, isSlim ? 1.8f : 2.8f,
                                             0.24f, cell, (Color){148, 168, 156, 255}, (Color){244, 255, 248, 255});
    const TreeCanopyLobe *lobe = &sk->lobes[lobeIdx];

    const int whorls = (lod == 0) ? 12 : (lod == 1 ? 8 : 5);
    const float invH = 1.0f / H;
    for (int wi = 0; wi < whorls; wi++)
    {
        const float t = (float)wi / (float)(whorls - 1);
        const float y = 0.85f + t * (H - 1.65f);
        const float tx = sinf((y * invH) * 2.3f) * 0.09f;
        const float tz = cosf((y * invH) * 1.9f) * 0.07f - 0.07f;
        const int bCount = (lod == 2) ? 4 : (wi < 4 ? 8 : (wi < 8 ? 7 : 5));
        const float bLen = (isSlim ? 1.75f : (isBroad ? 3.05f : 2.68f)) * (1.0f - powf(t, 0.88f) * 0.76f);
        const float bWid = (isSlim ? 1.12f : (isBroad ? 1.62f : 1.46f)) * (1.0f - powf(t, 0.82f) * 0.60f);
        const float droop = 0.55f * (1.0f - t * 0.78f);
        const float pitch = -0.22f + powf(t, 1.35f) * 0.46f;

        for (int bi = 0; bi < bCount; bi++)
        {
            const float yaw = (float)bi * (2.0f * PI / (float)bCount) + (float)wi * 0.68f + (Tree_NextRand(rng) - 0.5f) * 0.24f;
            const Vector3 orig = {tx, y + (Tree_NextRand(rng) - 0.5f) * 0.14f, tz};
            const float len = bLen * (0.86f + Tree_NextRand(rng) * 0.26f);

            if (lod == 0 && (bi & 1) == 0 && wi < whorls - 2)
            {
                float sy, cy;
                Nature_FastSinCos(yaw, &sy, &cy);
                const Vector3 bMid = {orig.x + sy * len * 0.40f, orig.y - droop * 0.48f, orig.z + cy * len * 0.40f};
                const Vector3 bTip = {orig.x + sy * len * 0.74f, orig.y - droop * 0.52f + 0.06f, orig.z + cy * len * 0.74f};
                Tree_BuildCurvedLimb(b, NULL, orig, bMid, bTip, 0.055f * (1.0f - t * 0.62f), 0.012f,
                                     3, boughSides, barkA, barkB, 0.18f + t * 0.18f, 0.42f + t * 0.25f,
                                     0.2f + t * 0.5f, 0.6f + t * 0.35f, 1, lobeIdx, t);
            }

            const float tv = 0.88f + Tree_NextRand(rng) * 0.20f;
            const Color tintMod = {
                (unsigned char)fminf(255.0f, 240.0f * tv),
                (unsigned char)fminf(255.0f, 255.0f * tv),
                (unsigned char)fminf(255.0f, 245.0f * tv),
                255};
            const float rank = fminf(0.96f, fmaxf(0.04f, 0.20f + 0.65f * t + (Tree_NextRand(rng) - 0.5f) * 0.24f));
            Tree_EmitConiferBough(b, (Vector3){orig.x, orig.y + 0.06f, orig.z}, yaw, pitch,
                                  len, bWid * (0.88f + Tree_NextRand(rng) * 0.22f), droop,
                                  lobe, rank, tintMod, 0.35f + t * 0.60f, lod, rng);
        }
    }

    const Vector3 apex = {sinf(2.3f) * 0.09f, H - 0.95f, cosf(1.9f) * 0.07f - 0.07f};
    for (int i = 0; i < 6; i++)
    {
        const float yaw = (float)i * (PI / 3.0f) + 0.3f;
        Tree_EmitSprigCard(b, (Vector3){apex.x, apex.y + (float)(i & 1) * 0.24f, apex.z},
                           yaw, -1.12f, 0.0f, 0.82f, 0.40f, 0.05f, 0.08f,
                           lobe, 0.18f + 0.12f * (float)i, 0.95f, 1, WHITE);
    }
}

static void Tree_BuildBonsaiPine(TreeMeshBuilder *b, TreeSkeleton *sk, MapTreeArchetype archetype, int lod, unsigned int *rng)
{
    const bool isSnow = (archetype == MAP_TREE_GNARLED_MOUNTAIN_PINE);
    const bool isCoastal = (archetype == MAP_TREE_COASTAL_PINE);
    const int trunkSides = (lod == 0) ? 8 : (lod == 1 ? 6 : 4);
    const int boughSides = (lod == 0) ? 6 : 4;

    const Color barkA = isSnow ? (Color){66, 56, 48, 255} : (Color){78, 54, 40, 255};
    const Color barkB = isSnow ? (Color){102, 88, 78, 255} : (Color){114, 82, 58, 255};
    const Color padCore = isSnow ? (Color){58, 86, 68, 255} : (Color){62, 98, 58, 255};
    const Color padTip = isSnow ? (Color){178, 206, 188, 255} : (Color){174, 212, 138, 255};

    const float lean = isCoastal ? 1.55f : (isSnow ? 0.88f : 1.12f);
    const float H = isCoastal ? 5.6f : 6.4f;
    const int rings = (lod == 0) ? 11 : 7;
    Vector3 spine[12];
    float spineR[12];
    for (int i = 0; i < rings; i++)
    {
        const float t = (float)i / (float)(rings - 1);
        const float sx = -0.32f + lean * (1.35f * t + 0.44f * sinf(t * PI * 1.65f));
        const float sz = 0.24f * sinf(t * PI * 2.0f + 0.4f);
        spine[i] = (Vector3){sx, -0.25f + t * (H + 0.25f), sz};
        spineR[i] = 0.38f * powf(1.0f - t * 0.84f, 0.90f);
    }
    Tree_SweepBranchSpline(b, spine, spineR, rings, trunkSides, barkA, barkB,
                           0.0f, 0.36f, 0.0f, 0.72f, 0, 0.62f, 5.0f, true);

    if (lod <= 1)
    {
        for (int r = 0; r < 4; r++)
        {
            const float a = (float)r * (PI * 0.5f) + 0.45f;
            float sa, ca;
            Nature_FastSinCos(a, &sa, &ca);
            const Vector3 rp[4] = {
                {spine[0].x + ca * 0.14f, 0.36f, spine[0].z + sa * 0.14f},
                {spine[0].x + ca * 0.42f, 0.12f, spine[0].z + sa * 0.42f},
                {spine[0].x + ca * 0.72f, -0.06f, spine[0].z + sa * 0.72f},
                {spine[0].x + ca * 0.98f, -0.32f, spine[0].z + sa * 0.98f}};
            const float rr[4] = {0.16f, 0.11f, 0.065f, 0.025f};
            Tree_SweepBranchSpline(b, rp, rr, 4, 5, barkA, barkA, 0.0f, 0.0f, 0.0f, 0.14f, 1, 0.0f, 0.0f, true);
        }
    }

    const int boughCount = (lod == 2) ? 4 : 6;
    for (int bi = 0; bi < boughCount; bi++)
    {
        const float frac = (float)bi / (float)(boughCount - 1);
        const float tTrunk = 0.34f + frac * 0.62f;
        int idx0 = (int)(tTrunk * (float)(rings - 1));
        if (idx0 >= rings - 1)
            idx0 = rings - 2;
        const float subT = tTrunk * (float)(rings - 1) - (float)idx0;
        const Vector3 orig = Vector3Lerp(spine[idx0], spine[idx0 + 1], subT);
        const float rParent = spineR[idx0] + (spineR[idx0 + 1] - spineR[idx0]) * subT;

        const float ang = isCoastal
                              ? (-0.55f + (float)bi * 0.42f + (Tree_NextRand(rng) - 0.5f) * 0.25f)
                              : ((float)bi * 2.28f + 0.35f + (Tree_NextRand(rng) - 0.5f) * 0.22f);
        const float reach = (2.65f - frac * 0.95f) * (0.90f + Tree_NextRand(rng) * 0.22f);
        float sa, ca;
        Nature_FastSinCos(ang, &sa, &ca);
        const Vector3 mid = {orig.x + ca * reach * 0.52f, orig.y - 0.16f + frac * 0.22f, orig.z + sa * reach * 0.52f};
        const Vector3 tip = {orig.x + ca * reach, orig.y + 0.34f + frac * 0.28f, orig.z + sa * reach};

        const float rB0 = fmaxf(0.065f, rParent * 0.62f);
        const float rB1 = rB0 * 0.34f;
        const int lobeIdx = TreeSkeleton_AddLobe(sk, (Vector3){tip.x, tip.y + 0.22f, tip.z},
                                                 1.35f - frac * 0.22f, 0.48f, 1.35f - frac * 0.22f,
                                                 0.74f, TREE_CELL_PINE_ROSETTE, padCore, padTip);

        Tree_BuildCurvedLimb(b, sk, orig, mid, tip, rB0, rB1, (lod == 0) ? 5 : 3, boughSides,
                             barkA, barkB, 0.22f + frac * 0.14f, 0.52f + frac * 0.22f,
                             0.42f, 0.82f, 1, lobeIdx, 0.40f + frac * 0.58f);

        const int subForks = (lod == 0) ? 3 : (lod == 1 ? 2 : 0);
        for (int sf = 0; sf < subForks; sf++)
        {
            const float st = 0.42f + 0.32f * (float)sf;
            const Vector3 fOrig = Tree_EvalQuadBezier(orig, mid, tip, st);
            const float fAng = ang + ((sf & 1) ? 0.72f : -0.72f) + (Tree_NextRand(rng) - 0.5f) * 0.22f;
            const float fReach = reach * (0.44f - 0.06f * (float)sf);
            float fsa, fca;
            Nature_FastSinCos(fAng, &fsa, &fca);
            const Vector3 fMid = {fOrig.x + fca * fReach * 0.55f, fOrig.y + 0.08f, fOrig.z + fsa * fReach * 0.55f};
            const Vector3 fTip = {fOrig.x + fca * fReach, fOrig.y + 0.32f, fOrig.z + fsa * fReach};
            Tree_BuildCurvedLimb(b, sk, fOrig, fMid, fTip, rB0 * 0.48f, 0.016f, 3, 4,
                                 barkB, barkB, 0.40f, 0.66f, 0.65f, 0.94f, 2, lobeIdx, 0.45f + frac * 0.52f);
        }
    }

    const Vector3 apex = spine[rings - 1];
    const int apexLobe = TreeSkeleton_AddLobe(sk, (Vector3){apex.x + 0.25f, apex.y + 0.32f, apex.z},
                                              1.42f, 0.52f, 1.42f, 0.76f, TREE_CELL_PINE_ROSETTE, padCore, padTip);
    TreeSkeleton_AddAnchor(sk, (Vector3){apex.x + 0.18f, apex.y + 0.14f, apex.z}, (Vector3){0.2f, 1.0f, 0.0f}, 0.03f, 0.98f, 0.72f, 2, apexLobe);

    for (int ai = 0; ai < sk->anchorCount; ai++)
    {
        const TreeTwigAnchor *a = &sk->anchors[ai];
        const TreeCanopyLobe *lobe = &sk->lobes[a->lobeGroup];
        const int rosettes = (lod == 0) ? 6 : (lod == 1 ? 3 : 2);
        for (int r = 0; r < rosettes; r++)
        {
            const float yaw = (float)r * (2.0f * PI / (float)rosettes) + (float)ai * 0.9f + (Tree_NextRand(rng) - 0.5f) * 0.35f;
            const float pitch = -0.20f - Tree_NextRand(rng) * 0.24f;
            const float roll = ((r & 1) ? 0.32f : -0.32f) + (Tree_NextRand(rng) - 0.5f) * 0.18f;
            const Vector3 orig = {
                a->pos.x + (Tree_NextRand(rng) - 0.5f) * 0.54f,
                a->pos.y + 0.08f + (Tree_NextRand(rng) - 0.3f) * 0.24f,
                a->pos.z + (Tree_NextRand(rng) - 0.5f) * 0.54f};
            const float rank = fminf(0.98f, fmaxf(0.04f, 0.15f + 0.75f * Tree_NextRand(rng)));
            Tree_EmitSprigCard(b, orig, yaw, pitch, roll,
                               1.06f + Tree_NextRand(rng) * 0.30f, 0.98f + Tree_NextRand(rng) * 0.26f,
                               0.16f, 0.22f, lobe, rank, fminf(0.95f, a->compliance + 0.22f),
                               lod == 0 ? 2 : 1, WHITE);
        }
    }
}

static void Tree_BuildBambooGrove(TreeMeshBuilder *b, TreeSkeleton *sk, int lod, unsigned int *rng)
{
    const int culmSides = (lod == 0) ? 7 : (lod == 1 ? 5 : 4);
    const Color culmBasePal[6] = {
        {38, 62, 30, 255}, {46, 68, 32, 255}, {34, 58, 32, 255},
        {52, 72, 34, 255}, {40, 64, 29, 255}, {44, 66, 33, 255}};
    const Color culmUpperPal[6] = {
        {82, 114, 52, 255}, {94, 122, 56, 255}, {76, 108, 54, 255},
        {104, 128, 60, 255}, {86, 116, 54, 255}, {80, 112, 56, 255}};
    const Color nodeRing = {32, 48, 22, 255};
    const Color nodeLip = {152, 162, 108, 255};
    const Color leafCore = {26, 54, 28, 255};
    const Color leafTip = {86, 124, 54, 255};

    // Six staggered slender culms rising cleanly through the open lower half and arching
    // gracefully outward into airy, separated feathery weeping bamboo fronds above.
    const int culms = 6;
    const float ox[6] = {0.02f, 0.36f, -0.32f, 0.24f, -0.40f, -0.06f};
    const float oz[6] = {0.02f, 0.24f, 0.32f, -0.34f, -0.18f, 0.42f};
    const float hs[6] = {8.8f, 7.7f, 6.9f, 8.2f, 6.1f, 7.2f};
    const float lx[6] = {2.05f, -1.85f, 1.56f, 1.72f, -1.68f, -0.82f};
    const float lz[6] = {0.92f, 1.32f, -1.72f, -1.26f, 1.06f, 1.82f};

    for (int c = 0; c < culms; c++)
    {
        const int segs = (lod == 0) ? 9 : ((lod == 1) ? 6 : 5);
        Vector3 pts[12];
        float rads[12];
        const float baseR = 0.066f - (float)c * 0.0040f;
        const float invSegs = 1.0f / (float)segs;
        for (int s = 0; s <= segs; s++)
        {
            const float t = (float)s * invSegs;
            const float bow = t * t * (0.34f + 0.66f * t);
            const float archDrop = (t > 0.70f) ? ((t - 0.70f) * (t - 0.70f) * 2.5f) : 0.0f;
            pts[s] = (Vector3){
                ox[c] + lx[c] * bow,
                -0.18f + hs[c] * t - archDrop,
                oz[c] + lz[c] * bow};
            rads[s] = baseR * (1.0f - t * 0.72f);
        }
        Tree_SweepBranchSpline(b, pts, rads, segs + 1, culmSides, culmBasePal[c], culmUpperPal[c],
                               0.04f, 0.90f, 0.0f, 1.0f, 0, 0.14f, 4.0f, true);

        if (lod <= 1)
        {
            for (int s = 1; s < segs; s++)
            {
                const Vector3 nPts[] = {Vector3Lerp(pts[s - 1], pts[s], 0.952f),
                                        Vector3Lerp(pts[s - 1], pts[s], 0.988f), pts[s]};
                const float nRad[] = {rads[s] * 1.10f, rads[s] * 1.20f, rads[s] * 1.03f};
                const float t = (float)s * invSegs;
                Tree_SweepBranchSpline(b, nPts, nRad, 3, culmSides, nodeRing, nodeLip,
                                       t * 0.80f, t * 0.82f, t, t + 0.02f, 1, 0.0f, 0.0f, false);
            }
        }

        const Vector3 lobeCtr = {ox[c] + lx[c] * 0.78f, hs[c] * 0.78f, oz[c] + lz[c] * 0.78f};
        const int lobeIdx = TreeSkeleton_AddLobe(sk, lobeCtr, 1.80f, hs[c] * 0.28f, 1.80f,
                                                 0.60f, TREE_CELL_BAMBOO_FAN, leafCore, leafTip);

        const float leanYaw = atan2f(lx[c], lz[c]);
        const int branchCount = (lod == 2) ? 6 : 9;
        for (int branch = 0; branch < branchCount; branch++)
        {
            const float bf = (float)branch / (float)(branchCount - 1);
            // Keep lower ~36% of culms readable while layering graceful side bamboo sprays mid-to-top.
            const float t = 0.36f + 0.60f * bf;
            const float bow = t * t * (0.34f + 0.66f * t);
            const float archDrop = (t > 0.70f) ? ((t - 0.70f) * (t - 0.70f) * 2.5f) : 0.0f;
            const Vector3 start = {ox[c] + lx[c] * bow, -0.18f + hs[c] * t - archDrop, oz[c] + lz[c] * bow};
            const float spiral = (float)c * 1.45f + (float)branch * 2.48f + (Tree_NextRand(rng) - 0.5f) * 0.42f;
            const float yaw = (bf > 0.55f) ? (leanYaw + ((branch & 1) ? 0.68f : -0.68f) + (Tree_NextRand(rng) - 0.5f) * 0.48f)
                                           : spiral;
            const float crownSpan = (0.52f + 0.48f * MapMath_SmoothStep01(0.0f, 1.0f, bf)) * (0.78f + 0.32f * sinf(bf * PI) + Tree_NextRand(rng) * 0.22f);
            const float droop = 0.28f + 0.28f * bf;
            const float rank = 0.14f + Tree_NextRand(rng) * 0.72f;
            const float flex = fminf(0.96f, t + 0.08f);
            Tree_EmitLeafSpray(b, start, yaw, -0.02f + 0.28f * bf, crownSpan, droop, &sk->lobes[lobeIdx], rank,
                               flex, lod, *rng);
            if (bf > 0.22f) {
                Tree_EmitLeafSpray(b, start, yaw + 1.32f, 0.28f + 0.24f * bf, crownSpan * 0.82f, droop * 1.18f, &sk->lobes[lobeIdx], rank,
                                   flex, lod, Nature_HashU32(*rng));
            }
        }

        // Graceful weeping apical plume at the arching tip of every culm
        const Vector3 tip = pts[segs];
        const int tipSprays = (lod == 2) ? 2 : 3;
        for (int ts = 0; ts < tipSprays; ts++)
        {
            const float tyaw = leanYaw + ((float)ts - 0.5f * (float)(tipSprays - 1)) * 0.88f;
            Tree_EmitLeafSpray(b, tip, tyaw, 0.44f + 0.12f * (float)ts, 0.96f, 0.48f,
                               &sk->lobes[lobeIdx], 0.74f + 0.08f * (float)ts, 0.96f, lod,
                               Nature_HashU32(*rng + (unsigned int)(c * 97 + ts * 31)));
        }
    }

}

static void Tree_BuildWeepingWillow(TreeMeshBuilder *b, TreeSkeleton *sk, int lod, unsigned int *rng)
{
    const int trunkSides = (lod == 0) ? 8 : (lod == 1 ? 6 : 4);
    const int boughSides = (lod == 0) ? 6 : 4;
    const Color barkA = {62, 50, 38, 255};
    const Color barkB = {88, 72, 54, 255};
    const Color leafCore = {68, 114, 48, 255};
    const Color leafTip = {166, 214, 102, 255};

    const Vector3 trunkPts[6] = {
        {0.00f, -0.25f, 0.00f},
        {0.10f, 0.48f, 0.06f},
        {0.24f, 1.22f, 0.14f},
        {0.40f, 1.95f, 0.20f},
        {0.52f, 2.65f, 0.24f},
        {0.58f, 3.18f, 0.26f}};
    const float trunkR[6] = {0.46f, 0.39f, 0.34f, 0.30f, 0.25f, 0.18f};
    Tree_SweepBranchSpline(b, trunkPts, trunkR, 6, trunkSides, barkA, barkB,
                           0.0f, 0.28f, 0.0f, 0.55f, 0, 0.58f, 6.0f, true);

    if (lod <= 1)
    {
        for (int r = 0; r < 4; r++)
        {
            const float a = (float)r * (PI * 0.5f) + 0.25f;
            float sa, ca;
            Nature_FastSinCos(a, &sa, &ca);
            const Vector3 rp[3] = {
                {ca * 0.22f, 0.55f, sa * 0.22f},
                {ca * 0.68f, 0.08f, sa * 0.68f},
                {ca * 1.18f, -0.26f, sa * 1.18f}};
            const float rr[3] = {0.16f, 0.09f, 0.025f};
            Tree_SweepBranchSpline(b, rp, rr, 3, 4, barkA, barkA, 0.0f, 0.0f, 0.0f, 0.14f, 1, 0.0f, 0.0f, true);
        }
    }

    const int crownLobeIdx = TreeSkeleton_AddLobe(sk, (Vector3){0.55f, 4.35f, 0.25f},
                                                  3.35f, 2.15f, 3.35f, 0.68f, TREE_CELL_WILLOW_WHIP, leafCore, leafTip);
    const int capLobeIdx = TreeSkeleton_AddLobe(sk, (Vector3){0.55f, 4.95f, 0.25f},
                                                2.65f, 1.35f, 2.65f, 0.78f, TREE_CELL_WILLOW_WHIP, leafCore, leafTip);

    const int boughs = 6;
    for (int i = 0; i < boughs; i++)
    {
        const float ang = (float)i * (2.0f * PI / (float)boughs) + 0.30f;
        const float reach = 2.65f + Tree_NextRand(rng) * 0.85f;
        float sa, ca;
        Nature_FastSinCos(ang, &sa, &ca);
        const Vector3 orig = trunkPts[4];
        const Vector3 mid = {orig.x + ca * reach * 0.52f, orig.y + 1.85f, orig.z + sa * reach * 0.52f};
        const Vector3 tip = {orig.x + ca * reach, orig.y + 1.15f, orig.z + sa * reach};
        Tree_BuildCurvedLimb(b, sk, orig, mid, tip, 0.16f, 0.045f, (lod == 0) ? 5 : 3, boughSides,
                             barkA, barkB, 0.28f, 0.66f, 0.50f, 0.88f, 1, crownLobeIdx, 0.72f);

        for (int sd = -1; sd <= 1; sd += 2)
        {
            const float fAng = ang + (float)sd * 0.46f;
            float fsa, fca;
            Nature_FastSinCos(fAng, &fsa, &fca);
            const Vector3 fOrig = Tree_EvalQuadBezier(orig, mid, tip, 0.48f);
            const Vector3 fMid = {fOrig.x + fca * 0.95f, fOrig.y + 0.55f, fOrig.z + fsa * 0.95f};
            const Vector3 fTip = {fOrig.x + fca * 1.65f, fOrig.y - 0.12f, fOrig.z + fsa * 1.65f};
            if (lod <= 1)
            {
                Tree_BuildCurvedLimb(b, sk, fOrig, fMid, fTip, 0.075f, 0.018f, 3, 4,
                                     barkB, barkB, 0.48f, 0.76f, 0.72f, 0.96f, 2, crownLobeIdx, 0.78f);
            }
            const float rank = 0.24f + Tree_NextRand(rng) * 0.48f;
            Tree_EmitLeafSpray(b, fTip, PI * 0.5f - fAng, 1.18f, 1.85f, 0.24f, &sk->lobes[crownLobeIdx],
                               rank, 0.86f, lod, *rng);
        }

        const Vector3 inner = Tree_EvalQuadBezier(orig, mid, tip, 0.55f);
        const float capRank = 0.20f + 0.50f * Tree_NextRand(rng);
        Tree_EmitTwigFan(b, inner, PI * 0.5f - ang, 1.06f, &sk->lobes[capLobeIdx],
                         capRank, 0.74f, lod, *rng);
        for (int c = 0; c < 6; c++)
        {
            const float t = 0.32f + 0.136f * (float)c;
            const Vector3 anchor = Tree_EvalQuadBezier(orig, mid, tip, t);
            const float rank = 0.12f + 0.82f * Tree_NextRand(rng);
            const float yaw = PI * 0.5f - ang + (Tree_NextRand(rng) - 0.5f) * 1.48f;
            const float length = (1.52f + Tree_NextRand(rng) * 0.86f) * (0.84f + t * 0.28f);
            Tree_EmitLeafSpray(b, anchor, yaw, 1.14f, length, 0.20f, &sk->lobes[crownLobeIdx],
                               rank, 0.92f, lod, *rng);
        }
    }
    const Vector3 leader = trunkPts[5];
    const Vector3 leaderMid = {leader.x + 0.11f, leader.y + 0.68f, leader.z - 0.32f};
    const Vector3 leaderTip = {leader.x + 0.52f, leader.y + 0.92f, leader.z - 0.55f};
    Tree_BuildCurvedLimb(b, NULL, leader, leaderMid, leaderTip, 0.094f, 0.018f, 3, 4,
                         barkA, barkB, 0.38f, 0.72f, 0.68f, 0.90f, 1, capLobeIdx, 0.88f);
    Tree_EmitTwigFan(b, leaderTip, 1.75f, 1.32f, &sk->lobes[capLobeIdx], 0.35f, 0.80f, lod, *rng);
}

// Build organic sub-tuft clusters radiating outward along phyllotaxis angles (Dai_Ngan fan()
// pattern) with open sky pockets between tufts and V-folded shoots instead of solid random blobs.
static void Tree_EmitValleyCrown(TreeMeshBuilder *b, const TreeCanopyLobe *lobe,
                                 int lod, unsigned int seed)
{
    const int subTufts = 7;
    const int shootsPerTuft = 28;
    const int stride = 1 << lod;
    const float lengthGain = lod == 0 ? 1.0f : lod == 1 ? 1.32f : 1.66f;
    for (int tu = 0; tu < subTufts; tu++)
    {
        unsigned int th = Nature_HashU32(seed + (unsigned int)tu * 7919u);
        const float tAz = (float)tu * 2.3999632f + Tree_NextRand(&th) * 0.45f;
        const float tElev = -0.35f + 1.05f * ((float)tu / (float)(subTufts - 1)) + (Tree_NextRand(&th) - 0.5f) * 0.30f;
        const float tRad = 0.28f + 0.38f * Tree_NextRand(&th);
        float sAz, cAz;
        Nature_FastSinCos(tAz, &sAz, &cAz);
        const Vector3 tuftCenter = {
            lobe->center.x + lobe->rx * cAz * tRad,
            lobe->center.y + lobe->ry * Clamp(tElev, -0.55f, 0.72f) * 0.75f,
            lobe->center.z + lobe->rz * sAz * tRad
        };
        const float tuftR = 0.52f + 0.24f * Tree_NextRand(&th);
        const Color twigCol = {68, 54, 38, 255};
        if (lod == 0 && tu < 4)
        {
            const Vector3 tPts[2] = {lobe->center, tuftCenter};
            const float tRadW[2] = {0.036f, 0.012f};
            Tree_SweepBranchSpline(b, tPts, tRadW, 2, 3, twigCol, twigCol,
                                   0.45f, 0.72f, 0.0f, 0.8f, 3, 0.0f, 0.0f, false);
        }

        for (int s = 0; s < shootsPerTuft; s += stride)
        {
            unsigned int h = Nature_HashU32(th + (unsigned int)s * 0x9e3779b9u);
            const float az = tAz + (float)s * 2.3999632f + (Tree_NextRand(&h) - 0.5f) * 0.55f;
            const float elev = -0.45f + 1.15f * Tree_NextRand(&h);
            const float radial = powf(Tree_NextRand(&h), 0.48f) * tuftR;
            float sa, ca;
            Nature_FastSinCos(az, &sa, &ca);
            const Vector3 origin = {
                tuftCenter.x + lobe->rx * ca * radial * 0.56f,
                tuftCenter.y + lobe->ry * elev * radial * 0.62f,
                tuftCenter.z + lobe->rz * sa * radial * 0.56f
            };
            const Vector3 dirOut = Vector3Normalize((Vector3){
                ca + (Tree_NextRand(&h) - 0.5f) * 0.52f,
                0.28f * elev + (Tree_NextRand(&h) - 0.36f) * 0.82f,
                sa + (Tree_NextRand(&h) - 0.5f) * 0.52f
            });
            const float roll = (Tree_NextRand(&h) - 0.5f) * 1.95f;
            const Vector3 up = Vector3Normalize((Vector3){-sa * roll, 1.0f, ca * roll});
            const float length = (0.68f + 0.36f * Tree_NextRand(&h)) * lengthGain;
            const Vector3 rel = {
                (origin.x - lobe->center.x) / lobe->rx,
                (origin.y - lobe->center.y) / lobe->ry,
                (origin.z - lobe->center.z) / lobe->rz
            };
            const float distN = fminf(1.0f, Vector3Length(rel));
            const float shell01 = Clamp(distN * 0.58f + MapMath_SmoothStep01(-1.0f, 1.0f, rel.y) * 0.42f, 0.0f, 1.0f);
            const float shade = Clamp(0.08f + 0.72f * shell01 + 0.22f * Tree_NextRand(&h), 0.0f, 1.0f);
            Color base = Tree_LerpColor(lobe->colCore, lobe->colTip, Clamp(shade * 0.82f, 0.0f, 1.0f));
            Color tip = Tree_LerpColor(lobe->colCore, lobe->colTip, Clamp(shade + 0.22f, 0.0f, 1.0f));
            base.a = (unsigned char)(144.0f + 45.0f * distN);
            tip.a = (unsigned char)(base.a + 18u);
            // V-fold close-up LOD0 shoots for 3D sunlit/shaded wings; keep LOD1/2 sleek 2-tri cards for hill FPS.
            Tree_EmitLeafBlade(b, origin, dirOut, up, length, length * 0.88f,
                               TREE_CELL_OAK_BROADLEAF, lobe, 0.24f + 0.52f * Tree_NextRand(&h),
                               shell01, base, tip, lod == 0);
        }
    }
}

// Unified Sympodial Deciduous & Deadwood Builder:
// Covers MEADOW_OAK, MEADOW_BIRCH, FROSTED_BIRCH, ARID_ACACIA, FROZEN_DEADWOOD
static void Tree_BuildSympodialTree(TreeMeshBuilder *b, TreeSkeleton *sk, MapTreeArchetype archetype, int lod, unsigned int *rng)
{
    const bool isValley = (archetype == MAP_TREE_VALLEY_BROADLEAF);
    const bool isPeach = (archetype == MAP_TREE_PEACH_BLOSSOM);
    const bool isBirch = (archetype == MAP_TREE_MEADOW_BIRCH || archetype == MAP_TREE_FROSTED_BIRCH);
    const bool isFrosted = (archetype == MAP_TREE_FROSTED_BIRCH);
    const bool isAcacia = (archetype == MAP_TREE_ARID_ACACIA);
    const bool isDead = (archetype == MAP_TREE_FROZEN_DEADWOOD);

    const int trunkSides = (lod == 0) ? 8 : (lod == 1 ? 6 : 4);
    const int boughSides = (lod == 0) ? 6 : 4;

    const Color barkA = isBirch ? (Color){204, 202, 196, 255}
                                : (isDead ? (Color){62, 58, 55, 255}
                                          : (isPeach ? (Color){58, 38, 36, 255}
                                                     : (isAcacia ? (Color){78, 64, 48, 255} : (Color){68, 50, 38, 255})));
    const Color barkB = isBirch ? (Color){238, 236, 230, 255}
                                : (isDead ? (Color){98, 92, 86, 255}
                                          : (isPeach ? (Color){84, 56, 52, 255}
                                                     : (isAcacia ? (Color){106, 88, 66, 255} : (Color){96, 72, 52, 255})));

    const int leafCell = isPeach ? TREE_CELL_PEACH_BLOSSOM
                                 : (isBirch ? TREE_CELL_BIRCH_SPRIG
                                            : (isAcacia ? TREE_CELL_ACACIA_LEAFLET : TREE_CELL_OAK_BROADLEAF));

    const Color colCore = isValley ? (Color){20, 44, 22, 255} : isPeach ? (Color){176, 82, 118, 255}
                                  : (isFrosted ? (Color){168, 108, 42, 255}
                                               : (isAcacia ? (Color){84, 96, 46, 255}
                                                           : (isBirch ? (Color){54, 96, 42, 255}
                                                                      : (Color){26, 56, 26, 255})));
    const Color colTip = isValley ? (Color){114, 154, 58, 255} : isPeach ? (Color){255, 206, 224, 255}
                                 : (isFrosted ? (Color){248, 194, 96, 255}
                                              : (isAcacia ? (Color){174, 182, 92, 255}
                                                          : (isBirch ? (Color){142, 188, 86, 255}
                                                                     : (Color){118, 162, 64, 255})));

    const float trunkH = isValley ? 3.55f : isBirch ? 6.8f : (isAcacia ? 2.6f : (isPeach ? 3.2f : (isDead ? 4.4f : 3.5f)));
    const float baseR = isBirch ? 0.22f : (isAcacia ? 0.28f : (isPeach ? 0.34f : (isDead ? 0.38f : 0.42f)));
    const int rings = isDead ? ((lod == 0) ? 9 : 6) : 7;
    Vector3 spine[10];
    float spineR[10];
    const float gnarl = isPeach ? 0.38f : (isDead ? 0.44f : (isBirch ? 0.22f : 0.28f));
    const float taperExp = isBirch ? 0.88f : 0.62f;
    for (int s = 0; s < rings; s++)
    {
        const float t = (float)s / (float)(rings - 1);
        const float sx = sinf(t * 2.5f + 0.2f) * gnarl + t * (isPeach ? 0.26f : 0.12f);
        const float sz = cosf(t * 2.1f) * gnarl * 0.72f - gnarl * 0.72f;
        spine[s] = (Vector3){sx, -0.25f + t * (trunkH + 0.25f), sz};
        spineR[s] = baseR * powf(1.0f - t * (isBirch ? 0.86f : 0.56f), taperExp);
    }
    Tree_SweepBranchSpline(b, spine, spineR, rings, trunkSides, barkA, barkB,
                           0.0f, isBirch ? 0.36f : 0.22f, 0.0f, 0.48f, 0,
                           isBirch ? 0.34f : 0.56f, 5.0f, isBirch || isDead);

    if (lod <= 1 && !isBirch)
    {
        unsigned int rootSeed = *rng;
        unsigned int *rootRng = isDead ? rng : &rootSeed;
        for (int r = 0; r < 4; r++)
        {
            const float a = (float)r * (PI * 0.5f) + 0.40f + (Tree_NextRand(rootRng) - 0.5f) * 0.30f;
            float sa, ca;
            Nature_FastSinCos(a, &sa, &ca);
            const Vector3 rp[4] = {
                {spine[0].x + ca * (baseR * 0.45f), 0.34f, spine[0].z + sa * (baseR * 0.45f)},
                {spine[0].x + ca * (baseR * 1.15f), 0.12f, spine[0].z + sa * (baseR * 1.15f)},
                {spine[0].x + ca * (baseR * 1.85f), -0.06f, spine[0].z + sa * (baseR * 1.85f)},
                {spine[0].x + ca * (baseR * 2.45f), -0.32f, spine[0].z + sa * (baseR * 2.45f)}};
            const float rr[4] = {baseR * 0.40f, baseR * 0.28f, baseR * 0.16f, 0.025f};
            Tree_SweepBranchSpline(b, rp, rr, 4, 5, barkA, barkA, 0.0f, 0.0f, 0.0f, 0.14f, 1, 0.0f, 0.0f, true);
        }
    }

    const int primaryCount = isDead && lod == 2 ? 4 : (isBirch ? 8 : (isAcacia ? 5 : 6));
    for (int i = 0; i < primaryCount; i++)
    {
        const float frac = (float)i / (float)(primaryCount > 1 ? primaryCount - 1 : 1);
        const float tTrunk = isBirch ? (0.34f + frac * 0.54f)
                                     : (isValley ? (0.48f + frac * 0.48f) : (0.58f + frac * 0.40f));
        int idx0 = (int)(tTrunk * (float)(rings - 1));
        if (idx0 >= rings - 1)
            idx0 = rings - 2;
        const float subT = tTrunk * (float)(rings - 1) - (float)idx0;
        const Vector3 orig = Vector3Lerp(spine[idx0], spine[idx0 + 1], subT);
        const float rParent = spineR[idx0] + (spineR[idx0 + 1] - spineR[idx0]) * subT;

        const float ang = (float)i * 2.399963f + 0.35f + (Tree_NextRand(rng) - 0.5f) * 0.26f;
        const float crownProf = sinf(0.32f + frac * 2.35f);
        const float reach = (isAcacia ? 3.15f : (isBirch ? 1.85f : (isPeach ? 2.55f : (isDead ? 2.35f : 2.85f)))) * (0.64f + 0.46f * crownProf) * (0.88f + Tree_NextRand(rng) * 0.24f);
        const float lift = (isAcacia ? 1.35f : (isBirch ? 1.85f : (isPeach ? 1.75f : (isDead ? 1.95f : 2.15f)))) * (0.72f + 0.36f * (1.0f - frac * 0.35f));

        float sa, ca;
        Nature_FastSinCos(ang, &sa, &ca);
        const Vector3 mid = {
            orig.x + ca * reach * 0.50f + (Tree_NextRand(rng) - 0.5f) * 0.56f,
            orig.y + lift * (isAcacia ? 0.76f : 0.48f) + (Tree_NextRand(rng) - 0.5f) * 0.36f,
            orig.z + sa * reach * 0.50f + (Tree_NextRand(rng) - 0.5f) * 0.56f};
        const Vector3 tip = {
            orig.x + ca * reach,
            orig.y + lift * (isAcacia ? 0.94f : 1.04f),
            orig.z + sa * reach};

        const float r1Base = fmaxf(0.055f, rParent * 0.64f);
        const float r1Tip = fmaxf(0.024f, r1Base * 0.36f);

        const float lobeRX = isValley ? 1.92f : isAcacia ? 1.65f : (isBirch ? 1.15f : (isPeach ? 1.38f : 1.58f));
        const float lobeRY = isValley ? 1.52f : isAcacia ? 0.56f : (isBirch ? 1.05f : (isPeach ? 0.96f : 1.16f));
        const int lobeIdx = TreeSkeleton_AddLobe(sk, (Vector3){(mid.x + tip.x) * 0.5f, tip.y + lobeRY * 0.16f, (mid.z + tip.z) * 0.5f},
                                                 lobeRX, lobeRY, lobeRX, 0.78f, leafCell, colCore, colTip);

        Tree_BuildCurvedLimb(b, sk, orig, mid, tip, r1Base, r1Tip, (lod == 0) ? 5 : 3, boughSides,
                             barkA, barkB, 0.20f + frac * 0.14f, 0.48f + frac * 0.16f,
                             0.42f, 0.76f, 1, lobeIdx, 0.42f + frac * 0.48f);

        const int secCount = isDead ? ((lod == 0) ? 3 : (lod == 1 ? 2 : 0)) : 2;
        for (int s = 0; s < secCount; s++)
        {
            const float st = 0.36f + 0.30f * (float)s;
            const Vector3 sOrig = Tree_EvalQuadBezier(orig, mid, tip, st);
            const float side = (s == 1) ? -1.0f : 1.0f;
            const float sAng = ang + side * (0.58f + Tree_NextRand(rng) * 0.34f);
            const float sReach = reach * (0.48f - 0.06f * (float)s);
            const float sLift = lift * (isAcacia ? 0.22f : (0.38f + Tree_NextRand(rng) * 0.20f));
            float ssa, sca;
            Nature_FastSinCos(sAng, &ssa, &sca);
            const Vector3 sMid = {sOrig.x + sca * sReach * 0.52f, sOrig.y + sLift * 0.65f, sOrig.z + ssa * sReach * 0.52f};
            const Vector3 sTip = {sOrig.x + sca * sReach, sOrig.y + sLift, sOrig.z + ssa * sReach};
            const float r2Base = fmaxf(0.026f, r1Base * 0.46f * (1.0f - st * 0.35f));
            const float r2Tip = fmaxf(0.011f, r2Base * 0.35f);

            Tree_BuildCurvedLimb(b, sk, sOrig, sMid, sTip, r2Base, r2Tip, (lod == 0) ? 3 : 2, 4,
                                 barkB, barkB, 0.42f, 0.68f, 0.68f, 0.90f, 2, lobeIdx, 0.52f + frac * 0.44f);

            if (lod == 0)
            {
                for (int tw = 0; tw < 2; tw++)
                {
                    const float twT = 0.48f + 0.44f * (float)tw;
                    const Vector3 twOrig = Tree_EvalQuadBezier(sOrig, sMid, sTip, twT);
                    unsigned int twigSeed = Nature_HashU32(*rng ^ (unsigned int)tw);
                    unsigned int *twigRng = isDead ? rng : &twigSeed;
                    const float twAng = sAng + ((tw == 0) ? 0.64f : -0.64f) + (Tree_NextRand(twigRng) - 0.5f) * 0.30f;
                    const float twLen = sReach * 0.46f;
                    float tsa, tca;
                    Nature_FastSinCos(twAng, &tsa, &tca);
                    const Vector3 twMid = {twOrig.x + tca * twLen * 0.52f, twOrig.y + 0.24f, twOrig.z + tsa * twLen * 0.52f};
                    const Vector3 twTip = {twOrig.x + tca * twLen, twOrig.y + (isAcacia ? 0.14f : 0.42f), twOrig.z + tsa * twLen};
                    Tree_BuildCurvedLimb(b, sk, twOrig, twMid, twTip, fmaxf(0.014f, r2Base * 0.48f), 0.006f,
                                         2, 3, barkB, barkB, 0.60f, 0.78f, 0.84f, 1.0f, 3, lobeIdx, 0.62f + frac * 0.36f);
                }
            }
        }
    }

    const Vector3 topP = spine[rings - 1];
    const int topLobe = TreeSkeleton_AddLobe(sk, (Vector3){topP.x, topP.y + (isAcacia ? 0.65f : 1.35f), topP.z},
                                             isValley ? 1.82f : (isAcacia ? 1.85f : (isBirch ? 1.15f : 1.60f)),
                                             isValley ? 1.34f : (isAcacia ? 0.58f : 1.15f),
                                             isValley ? 1.82f : (isAcacia ? 1.85f : (isBirch ? 1.15f : 1.60f)),
                                             0.80f, leafCell, colCore, colTip);
    if (!isBirch)
    {
        for (int u = 0; u < 3; u++)
        {
            const float ua = (float)u * (2.0f * PI / 3.0f) + 0.5f;
            const float uReach = isAcacia ? 1.25f : 1.05f;
            const float uLift = isAcacia ? 0.85f : 1.55f;
            float usa, uca;
            Nature_FastSinCos(ua, &usa, &uca);
            const Vector3 uMid = {topP.x + uca * uReach * 0.5f, topP.y + uLift * 0.62f, topP.z + usa * uReach * 0.5f};
            const Vector3 uTip = {topP.x + uca * uReach, topP.y + uLift, topP.z + usa * uReach};
            Tree_BuildCurvedLimb(b, sk, topP, uMid, uTip, fmaxf(0.045f, spineR[rings - 1] * 0.65f), 0.012f,
                                 3, 4, barkB, barkB, 0.36f, 0.72f, 0.65f, 0.96f, 2, topLobe, 0.94f);
        }
    }
    else
    {
        TreeSkeleton_AddAnchor(sk, (Vector3){topP.x, topP.y + 0.15f, topP.z}, (Vector3){0.0f, 1.0f, 0.0f}, 0.02f, 0.98f, 0.88f, 2, topLobe);
    }

    if (isDead)
        return;

    if (isValley)
    {
        for (int i = 0; i < sk->lobeCount; ++i)
            Tree_EmitValleyCrown(b, &sk->lobes[i], lod, 11699u + (unsigned int)i * 5179u);
    }

    const int anchorStride = isValley && lod > 0 ? 2 : 1;
    for (int ai = 0; ai < sk->anchorCount; ai += anchorStride)
    {
        const TreeTwigAnchor *a = &sk->anchors[ai];
        const TreeCanopyLobe *lobe = &sk->lobes[a->lobeGroup];
        const float yaw = atan2f(a->dir.x, a->dir.z);
        const unsigned int x = (unsigned int)(int)roundf(a->pos.x * 128.0f);
        const unsigned int y = (unsigned int)(int)roundf(a->pos.y * 128.0f);
        const unsigned int z = (unsigned int)(int)roundf(a->pos.z * 128.0f);
        unsigned int seed = Nature_HashU32(*rng ^ (x * 73856093u) ^ (y * 19349663u) ^ (z * 83492791u));
        const float rank = (a->order >= 3 ? 0.43f : 0.16f) + 0.48f * Tree_NextRand(&seed);
        const float flex = fminf(0.98f, a->compliance + 0.16f);
        if (a->order >= 3)
            Tree_EmitLeafSpray(b, a->pos, yaw, -0.25f, 0.58f, 0.10f, lobe, rank, flex, lod, seed);
        else
            Tree_EmitTwigFan(b, a->pos, yaw, isBirch ? 0.88f : 1.10f, lobe, rank, flex, lod, seed);
    }
}

typedef struct TreeExposureField TreeExposureField;
static Mesh Landmark_BakeMeshEx(Vector3 ground, MapLandmarkTreeConfig cfg, bool distant, int instanceLod,
                                int *outBarkIndexCount, TreeExposureField *sharedExposure);
static Mesh Landmark_BakeMesh(Vector3 ground, MapLandmarkTreeConfig cfg, bool distant, int instanceLod);

static MapTreeBarkStyle Tree_SpeciesBark(MapTreeArchetype type)
{
    switch (type) {
        case MAP_TREE_BAMBOO: return MAP_BARK_BAMBOO;
        case MAP_TREE_VALLEY_BROADLEAF: return MAP_BARK_AUTO;
        case MAP_TREE_MEADOW_BIRCH:
        case MAP_TREE_FROSTED_BIRCH: return MAP_BARK_BANDED;
        case MAP_TREE_PEACH_BLOSSOM:
        case MAP_TREE_GUAVA: return MAP_BARK_PEELING;
        case MAP_TREE_WEEPING_WILLOW: return MAP_BARK_MOSSY;
        case MAP_TREE_BANYAN:
        case MAP_TREE_ARID_ACACIA:
        case MAP_TREE_FROZEN_DEADWOOD: return MAP_BARK_FURROWED;
        default: return MAP_BARK_PLATED;
    }
}

// Analytic top-down canopy sky-exposure field (Dai_Ngan cover[N*N] grid).
// Built once per archetype from LOD0 foliage triangles and sampled identically by LOD0/1/2
// so sunlit upper shelves and deep shadowed interior pockets never pop across LOD switches.
#define TREE_EXP_XZ 32
#define TREE_EXP_Y  16
struct TreeExposureField
{
    bool valid;
    float minX, minY, minZ;
    float invW, invH, invD;
    float shadeAbove[TREE_EXP_Y][TREE_EXP_XZ * TREE_EXP_XZ];
};

static void Tree_BuildExposureField(const TreeMeshBuilder *b, TreeExposureField *field)
{
    memset(field, 0, sizeof(*field));
    if (!b || b->count < 3)
        return;

    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f, minZ = 1e9f, maxZ = -1e9f;
    int folTris = 0;
    for (int t = 0; t + 2 < b->count; t += 3)
    {
        if (b->uv[t].x < 0.0f && b->uv[t + 1].x < 0.0f && b->uv[t + 2].x < 0.0f)
            continue;
        folTris++;
        for (int k = 0; k < 3; k++)
        {
            const Vector3 p = b->pos[t + k];
            if (p.x < minX) minX = p.x;
            if (p.x > maxX) maxX = p.x;
            if (p.y < minY) minY = p.y;
            if (p.y > maxY) maxY = p.y;
            if (p.z < minZ) minZ = p.z;
            if (p.z > maxZ) maxZ = p.z;
        }
    }
    if (folTris < 8 || maxX <= minX + 0.05f || maxY <= minY + 0.05f || maxZ <= minZ + 0.05f)
        return;

    const float pad = 0.25f;
    field->minX = minX - pad;
    field->minY = minY - pad;
    field->minZ = minZ - pad;
    field->invW = (float)(TREE_EXP_XZ - 1) / ((maxX - minX) + pad * 2.0f);
    field->invH = (float)(TREE_EXP_Y - 1) / ((maxY - minY) + pad * 2.0f);
    field->invD = (float)(TREE_EXP_XZ - 1) / ((maxZ - minZ) + pad * 2.0f);

    float *layer = field->shadeAbove[0];
    // Accumulate projected horizontal foliage area into each height slice.
    for (int t = 0; t + 2 < b->count; t += 3)
    {
        if (b->uv[t].x < 0.0f && b->uv[t + 1].x < 0.0f && b->uv[t + 2].x < 0.0f)
            continue;
        const Vector3 p0 = b->pos[t], p1 = b->pos[t + 1], p2 = b->pos[t + 2];
        const float cx = (p0.x + p1.x + p2.x) * (1.0f / 3.0f);
        const float cy = (p0.y + p1.y + p2.y) * (1.0f / 3.0f);
        const float cz = (p0.z + p1.z + p2.z) * (1.0f / 3.0f);
        const float e1x = p1.x - p0.x, e1z = p1.z - p0.z;
        const float e2x = p2.x - p0.x, e2z = p2.z - p0.z;
        const float areaXZ = 0.5f * fabsf(e1x * e2z - e1z * e2x);
        const float area = fminf(1.8f, areaXZ + 0.08f * Vector3Length(Vector3CrossProduct(
            Vector3Subtract(p1, p0), Vector3Subtract(p2, p0))));
        int u = (int)((cx - field->minX) * field->invW + 0.5f);
        int v = (int)((cz - field->minZ) * field->invD + 0.5f);
        int ly = (int)((cy - field->minY) * field->invH + 0.5f);
        if (u < 1) u = 1;
        if (u > TREE_EXP_XZ - 2) u = TREE_EXP_XZ - 2;
        if (v < 1) v = 1;
        if (v > TREE_EXP_XZ - 2) v = TREE_EXP_XZ - 2;
        if (ly < 0) ly = 0;
        if (ly >= TREE_EXP_Y) ly = TREE_EXP_Y - 1;
        const int idx = u + v * TREE_EXP_XZ;
        field->shadeAbove[ly][idx] += area * 0.44f;
        field->shadeAbove[ly][idx - 1] += area * 0.14f;
        field->shadeAbove[ly][idx + 1] += area * 0.14f;
        field->shadeAbove[ly][idx - TREE_EXP_XZ] += area * 0.14f;
        field->shadeAbove[ly][idx + TREE_EXP_XZ] += area * 0.14f;
    }

    // Prefix-sum top-down so shadeAbove[ly] stores total canopy mass strictly above slice ly.
    for (int cell = 0; cell < TREE_EXP_XZ * TREE_EXP_XZ; cell++)
    {
        float acc = 0.0f;
        for (int ly = TREE_EXP_Y - 1; ly >= 0; ly--)
        {
            const float here = field->shadeAbove[ly][cell];
            field->shadeAbove[ly][cell] = acc + here * 0.30f;
            acc += here;
        }
    }
    (void)layer;
    field->valid = true;
}

static void Tree_ApplyExposureField(TreeMeshBuilder *b, const TreeExposureField *field, bool gentle)
{
    if (!b || !field || !field->valid)
        return;
    const float lo = gentle ? 0.88f : 0.74f;
    const float span = gentle ? 0.20f : 0.36f;
    const float k = gentle ? 0.42f : 0.58f;
    for (int i = 0; i < b->count; i++)
    {
        if (b->uv[i].x < 0.0f)
            continue;
        const Vector3 p = b->pos[i];
        int u = (int)((p.x - field->minX) * field->invW + 0.5f);
        int v = (int)((p.z - field->minZ) * field->invD + 0.5f);
        int ly = (int)((p.y - field->minY) * field->invH + 0.5f);
        if (u < 0) u = 0;
        if (u >= TREE_EXP_XZ) u = TREE_EXP_XZ - 1;
        if (v < 0) v = 0;
        if (v >= TREE_EXP_XZ) v = TREE_EXP_XZ - 1;
        if (ly < 0) ly = 0;
        if (ly >= TREE_EXP_Y) ly = TREE_EXP_Y - 1;
        const float shade = field->shadeAbove[ly][u + v * TREE_EXP_XZ];
        const float t = 1.0f / (1.0f + k * shade);
        const float lum = lo + span * t;
        // Subtle cool-sky tint in deep shaded canopy pockets, warm lift on sunlit tops.
        const float rMul = lum * (0.95f + 0.07f * t);
        const float gMul = lum * (0.98f + 0.03f * t);
        const float bMul = lum * (1.04f - 0.05f * t);
        unsigned char *c = b->col + (size_t)i * 4u;
        const float r = (float)c[0] * rMul;
        const float g = (float)c[1] * gMul;
        const float bl = (float)c[2] * bMul;
        c[0] = (unsigned char)(r > 255.0f ? 255.0f : (r < 0.0f ? 0.0f : r));
        c[1] = (unsigned char)(g > 255.0f ? 255.0f : (g < 0.0f ? 0.0f : g));
        c[2] = (unsigned char)(bl > 255.0f ? 255.0f : (bl < 0.0f ? 0.0f : bl));
    }
}

static Mesh Tree_BuildArchetypeMeshEx(MapTreeArchetype archetype, int lod, int *outBarkIndexCount,
                                      TreeExposureField *sharedExposure)
{
    if (archetype == MAP_TREE_BANYAN || archetype == MAP_TREE_GUAVA) {
        const bool guava = archetype == MAP_TREE_GUAVA;
        return Landmark_BakeMeshEx((Vector3){0}, (MapLandmarkTreeConfig){
            .style = guava ? MAP_LANDMARK_TREE_GUAVA : MAP_LANDMARK_TREE_BANYAN,
            .barkStyle = Tree_SpeciesBark(archetype),
            .seed = guava ? 2119u : 831u,
        }, lod > 0, lod + 1, outBarkIndexCount, sharedExposure);
    }
    TreeMeshBuilder b = {0};
    if (!TreeBuilder_Init(&b, lod == 0 ? 12288 : (lod == 1 ? 4096 : 1536)))
        return (Mesh){0};

    b.barkStyle = Tree_SpeciesBark(archetype);
    TreeSkeleton *sk = (TreeSkeleton *)MemAlloc((unsigned int)sizeof(TreeSkeleton));
    if (!sk)
    {
        TreeBuilder_Free(&b);
        return (Mesh){0};
    }
    memset(sk, 0, sizeof(TreeSkeleton));

    unsigned int rng = 1101u + (unsigned int)archetype * 337u;

    if (archetype == MAP_TREE_ALPINE_SNOW_SPRUCE ||
        archetype == MAP_TREE_COLUMNAR_TAIGA_SPRUCE ||
        archetype == MAP_TREE_OLD_GROWTH_FIR)
    {
        Tree_BuildAlpineConifer(&b, sk, archetype, lod, &rng);
    }
    else if (archetype == MAP_TREE_ANCIENT_PINE ||
             archetype == MAP_TREE_GNARLED_MOUNTAIN_PINE ||
             archetype == MAP_TREE_COASTAL_PINE)
    {
        Tree_BuildBonsaiPine(&b, sk, archetype, lod, &rng);
    }
    else if (archetype == MAP_TREE_BAMBOO)
    {
        Tree_BuildBambooGrove(&b, sk, lod, &rng);
    }
    else if (archetype == MAP_TREE_WEEPING_WILLOW)
    {
        Tree_BuildWeepingWillow(&b, sk, lod, &rng);
    }
    else if (archetype == MAP_TREE_PEACH_BLOSSOM)
    {
        Tree_BuildPeachBlossom(&b, sk, lod, &rng);
    }
    else
    {
        Tree_BuildSympodialTree(&b, sk, archetype, lod, &rng);
    }

    if (!b.failed && sharedExposure)
    {
        if (lod == 0 && !sharedExposure->valid)
            Tree_BuildExposureField(&b, sharedExposure);
        Tree_ApplyExposureField(&b, sharedExposure, archetype == MAP_TREE_PEACH_BLOSSOM);
    }

    MemFree(sk);
    Mesh mesh = TreeBuilder_ToMeshEx(&b, outBarkIndexCount);
    TreeBuilder_Free(&b);
    return mesh;
}

static Mesh Tree_BuildArchetypeMesh(MapTreeArchetype archetype, int lod)
{
    return Tree_BuildArchetypeMeshEx(archetype, lod, NULL, NULL);
}

static void TreeImpostor_PushQuad(TreeMeshBuilder *b,
                                  Vector3 p0, Vector3 n0, Vector2 uv0, Color c0,
                                  Vector3 p1, Vector3 n1, Vector2 uv1, Color c1,
                                  Vector3 p2, Vector3 n2, Vector2 uv2, Color c2,
                                  Vector3 p3, Vector3 n3, Vector2 uv3, Color c3)
{
    TreeBuilder_PushTri(b, p0, n0, uv0, c0, p1, n1, uv1, c1, p2, n2, uv2, c2);
    TreeBuilder_PushTri(b, p0, n0, uv0, c0, p2, n2, uv2, c2, p3, n3, uv3, c3);
}

// Distant LOD3 Cross-Card Impostor (~20 triangles/tree) derived directly from the
// archetype's LOD2 silhouette, foliage atlas cell, and botanical colors. Includes
// angled dome caps so elevated hilltop/isometric vistas see full rounded crowns.
static Mesh Tree_BuildImpostorFromLod2(const Mesh *lod2, MapTreeArchetype archetype)
{
    TreeMeshBuilder b = {0};
    if (!lod2 || lod2->vertexCount <= 0 || !lod2->vertices || !lod2->texcoords || !TreeBuilder_Init(&b, 128))
        return (Mesh){0};

    b.barkStyle = Tree_SpeciesBark(archetype);

    float cMinX = 1e9f, cMaxX = -1e9f, cMinY = 1e9f, cMaxY = -1e9f, cMinZ = 1e9f, cMaxZ = -1e9f;
    double folR = 0.0, folG = 0.0, folB = 0.0;
    int folCount = 0;
    int cellCol = 0, cellRow = 1; // default oak broadleaf cell
    bool foundCell = false;

    float tMaxY = 0.0f, tMaxR = 0.0f;
    double barkR = 0.0, barkG = 0.0, barkB = 0.0;
    float barkBandU = -2.0f;
    int barkCount = 0;

    for (int v = 0; v < lod2->vertexCount; ++v)
    {
        const float x = lod2->vertices[v * 3 + 0];
        const float y = lod2->vertices[v * 3 + 1];
        const float z = lod2->vertices[v * 3 + 2];
        const float u = lod2->texcoords[v * 2 + 0];
        const float tv = lod2->texcoords[v * 2 + 1];
        const unsigned char r = lod2->colors ? lod2->colors[v * 4 + 0] : 220u;
        const unsigned char g = lod2->colors ? lod2->colors[v * 4 + 1] : 220u;
        const unsigned char bl = lod2->colors ? lod2->colors[v * 4 + 2] : 220u;

        if (u >= 0.0f)
        {
            if (x < cMinX) cMinX = x;
            if (x > cMaxX) cMaxX = x;
            if (y < cMinY) cMinY = y;
            if (y > cMaxY) cMaxY = y;
            if (z < cMinZ) cMinZ = z;
            if (z > cMaxZ) cMaxZ = z;
            folR += (double)r;
            folG += (double)g;
            folB += (double)bl;
            folCount++;
            if (!foundCell)
            {
                float fu = u - floorf(u);
                float fv = tv - floorf(tv);
                cellCol = (int)Clamp(floorf(fu * 4.0f), 0.0f, 3.0f);
                cellRow = (int)Clamp(floorf(fv * 2.0f), 0.0f, 1.0f);
                foundCell = true;
            }
        }
        else
        {
            if (y > tMaxY) tMaxY = y;
            if (y < 1.5f)
            {
                float rad = hypotf(x, z);
                if (rad > tMaxR) tMaxR = rad;
            }
            if (barkCount == 0) barkBandU = u;
            barkR += (double)r;
            barkG += (double)g;
            barkB += (double)bl;
            barkCount++;
        }
    }

    const Color barkCol = (barkCount > 0)
        ? (Color){
            (unsigned char)Clamp((float)(barkR / barkCount), 20.0f, 255.0f),
            (unsigned char)Clamp((float)(barkG / barkCount), 20.0f, 255.0f),
            (unsigned char)Clamp((float)(barkB / barkCount), 20.0f, 255.0f),
            28u}
        : (Color){92, 74, 58, 28};

    const float trunkTop = (folCount > 0) ? fmaxf(cMinY + (cMaxY - cMinY) * 0.36f, tMaxY * 0.68f) : fmaxf(tMaxY, 4.0f);
    const float trunkBotR = Clamp(tMaxR > 0.08f ? tMaxR * 0.70f : 0.19f, 0.12f, 0.62f);
    const float trunkTopR = trunkBotR * 0.38f;
    const float barkU = (barkBandU < -0.5f) ? barkBandU : -2.0f;

    // 2 crossed vertical tapered trunk cards (4 triangles)
    for (int k = 0; k < 2; ++k)
    {
        const float ang = (float)k * (PI * 0.5f);
        const float ca = cosf(ang), sa = sinf(ang);
        const Vector3 nA = { -sa, 0.15f, ca };
        const Vector3 nB = Vector3Normalize(nA);
        const Vector3 p0 = { -ca * trunkBotR, -0.25f, -sa * trunkBotR };
        const Vector3 p1 = {  ca * trunkBotR, -0.25f,  sa * trunkBotR };
        const Vector3 p2 = {  ca * trunkTopR, trunkTop, sa * trunkTopR };
        const Vector3 p3 = { -ca * trunkTopR, trunkTop, -sa * trunkTopR };
        const Color cBot = { (unsigned char)(barkCol.r * 0.68f), (unsigned char)(barkCol.g * 0.68f),
                             (unsigned char)(barkCol.b * 0.66f), 0u };
        const Color cTop = { (unsigned char)(barkCol.r * 0.84f), (unsigned char)(barkCol.g * 0.84f),
                             (unsigned char)(barkCol.b * 0.82f), 42u };
        TreeImpostor_PushQuad(&b,
            p0, nB, (Vector2){barkU, 0.0f}, cBot,
            p1, nB, (Vector2){barkU, 0.0f}, cBot,
            p2, nB, (Vector2){barkU, trunkTop * 0.5f}, cTop,
            p3, nB, (Vector2){barkU, trunkTop * 0.5f}, cTop);
    }

    if (folCount > 0)
    {
        const float cx = 0.5f * (cMinX + cMaxX);
        const float cy = 0.5f * (cMinY + cMaxY);
        const float cz = 0.5f * (cMinZ + cMaxZ);
        const float rx = fmaxf(0.5f * (cMaxX - cMinX), 0.9f);
        const float ry = fmaxf(0.5f * (cMaxY - cMinY), 0.9f);
        const float rz = fmaxf(0.5f * (cMaxZ - cMinZ), 0.9f);
        const float rXZ = 0.5f * (rx + rz);

        const float uMin = (float)cellCol * 0.25f + 0.005f;
        const float uMax = (float)(cellCol + 1) * 0.25f - 0.005f;
        const float vMin = (float)cellRow * 0.50f + 0.010f;
        const float vMax = (float)(cellRow + 1) * 0.50f - 0.010f;
        const float rankOff = 18.0f; // survives light dryness; sheds progressively on severe scorch/drought

        const float avgR = Clamp((float)(folR / folCount), 24.0f, 255.0f);
        const float avgG = Clamp((float)(folG / folCount), 24.0f, 255.0f);
        const float avgB = Clamp((float)(folB / folCount), 24.0f, 255.0f);
        const Color colBot = {
            (unsigned char)Clamp(avgR * 0.68f, 12.0f, 255.0f),
            (unsigned char)Clamp(avgG * 0.72f, 12.0f, 255.0f),
            (unsigned char)Clamp(avgB * 0.68f, 12.0f, 255.0f),
            92u
        };
        const Color colTop = {
            (unsigned char)Clamp(avgR * 1.08f, 16.0f, 255.0f),
            (unsigned char)Clamp(avgG * 1.08f, 16.0f, 255.0f),
            (unsigned char)Clamp(avgB * 1.03f, 16.0f, 255.0f),
            168u
        };

        // 3 asymmetric vertical crossed canopy cards (0, 62, 124 deg) with lowered foliage skirt
        // and staggered crown lobes so distant hillside groves merge into organic wooded masses
        // instead of identical round umbrellas perched on bare vertical sticks.
        static const float kCardWidthMul[3]  = { 1.18f, 1.06f, 1.12f };
        static const float kCardLowMul[3]    = { 1.48f, 1.56f, 1.32f };
        static const float kCardHighMul[3]   = { 1.12f, 0.96f, 1.18f };
        static const float kCardOffFrac[3]   = { 0.00f, 0.14f, -0.12f };
        for (int k = 0; k < 3; ++k)
        {
            const float ang = (float)k * 1.082f + 0.11f;
            const float ca = cosf(ang), sa = sinf(ang);
            const float halfW = rXZ * kCardWidthMul[k];
            const float y0 = fmaxf(0.28f, cy - ry * kCardLowMul[k]);
            const float y1 = cy + ry * kCardHighMul[k];
            const float ox = cx + ca * (rXZ * kCardOffFrac[k]);
            const float oz = cz + sa * (rXZ * kCardOffFrac[k]);

            const Vector3 p0 = { ox - ca * halfW, y0, oz - sa * halfW };
            const Vector3 p1 = { ox + ca * halfW, y0, oz + sa * halfW };
            const Vector3 p2 = { ox + ca * halfW, y1, oz + sa * halfW };
            const Vector3 p3 = { ox - ca * halfW, y1, oz - sa * halfW };

            const Vector3 n0 = Vector3Normalize((Vector3){ -ca * 0.85f, -0.32f, -sa * 0.85f });
            const Vector3 n1 = Vector3Normalize((Vector3){  ca * 0.85f, -0.32f,  sa * 0.85f });
            const Vector3 n2 = Vector3Normalize((Vector3){  ca * 0.62f,  0.78f,  sa * 0.62f });
            const Vector3 n3 = Vector3Normalize((Vector3){ -ca * 0.62f,  0.78f, -sa * 0.62f });

            const float shBot = 24.0f, shTop = 54.0f;
            TreeImpostor_PushQuad(&b,
                p0, n0, (Vector2){rankOff + uMin, shBot + vMax}, colBot,
                p1, n1, (Vector2){rankOff + uMax, shBot + vMax}, colBot,
                p2, n2, (Vector2){rankOff + uMax, shTop + vMin}, colTop,
                p3, n3, (Vector2){rankOff + uMin, shTop + vMin}, colTop);
        }

        // 2 asymmetric tilted crown dome caps so elevated hilltop views see irregular billowing groves
        for (int k = 0; k < 2; ++k)
        {
            const float ang = (float)k * (PI * 0.5f) + 0.35f;
            const float ca = cosf(ang), sa = sinf(ang);
            const float capR = rXZ * ((k == 0) ? 1.04f : 0.86f);
            const float capY = cy + ry * ((k == 0) ? 0.22f : 0.36f);
            const float tilt = ry * ((k == 0) ? 0.32f : -0.24f);
            const float capOx = cx + ((k == 0) ? -0.10f : 0.14f) * rXZ;
            const float capOz = cz + ((k == 0) ? 0.10f : -0.08f) * rXZ;

            const Vector3 rxV = { ca * capR, 0.0f, sa * capR };
            const Vector3 rzV = { -sa * capR, tilt, ca * capR };
            const Vector3 p0 = { capOx - rxV.x - rzV.x, capY - rzV.y, capOz - rxV.z - rzV.z };
            const Vector3 p1 = { capOx + rxV.x - rzV.x, capY - rzV.y, capOz + rxV.z - rzV.z };
            const Vector3 p2 = { capOx + rxV.x + rzV.x, capY + rzV.y, capOz + rxV.z + rzV.z };
            const Vector3 p3 = { capOx - rxV.x + rzV.x, capY + rzV.y, capOz - rxV.z + rzV.z };

            const Vector3 n0 = Vector3Normalize((Vector3){ (p0.x - cx) * 0.5f, ry * 0.95f, (p0.z - cz) * 0.5f });
            const Vector3 n1 = Vector3Normalize((Vector3){ (p1.x - cx) * 0.5f, ry * 0.95f, (p1.z - cz) * 0.5f });
            const Vector3 n2 = Vector3Normalize((Vector3){ (p2.x - cx) * 0.5f, ry * 1.15f, (p2.z - cz) * 0.5f });
            const Vector3 n3 = Vector3Normalize((Vector3){ (p3.x - cx) * 0.5f, ry * 1.15f, (p3.z - cz) * 0.5f });

            const float shMid = 44.0f, shHi = 58.0f;
            TreeImpostor_PushQuad(&b,
                p0, n0, (Vector2){rankOff + uMin, shMid + vMax}, colTop,
                p1, n1, (Vector2){rankOff + uMax, shMid + vMax}, colTop,
                p2, n2, (Vector2){rankOff + uMax, shHi  + vMin}, colTop,
                p3, n3, (Vector2){rankOff + uMin, shHi  + vMin}, colTop);
        }
    }

    Mesh mesh = TreeBuilder_ToMesh(&b);
    TreeBuilder_Free(&b);
    return mesh;
}

static Texture2D Tree_BarkMaterial(void)
{
    return ResourceManager_LoadTextureVariant("assets/textures/tree_bark_material.png", true,
                                              TEXTURE_FILTER_TRILINEAR, TEXTURE_WRAP_CLAMP);
}

typedef struct
{
    Shader shader;
    unsigned int id;
    uintptr_t locsKey;
    int locInstTex;
    int locBarkTex;
    int locAtlasTex;
    int locDrawDistSq;
    int locBaseOffset;
    int locSnowAmount;
    int locGlobalDryness;
    int locGlobalScorch;
    int locLodFade;
    int locLod3Fade;
} TreeShaderVars;

static TreeShaderVars s_treeBarkVars = {0};
static TreeShaderVars s_treeLeafVars = {0};
static TreeShaderVars s_treeCardVars = {0};
static TreeShaderVars s_treeBarkLeanVars = {0};
static TreeShaderVars s_treeLeafLeanVars = {0};
static TreeShaderVars s_treeCardLeanVars = {0};
static Shader s_treeShadowBarkShader = {0};
static Shader s_treeShadowLeafShader = {0};
static Shader s_treeVelShader = {0};
static unsigned int s_treeShadowBarkId = 0;
static unsigned int s_treeShadowLeafId = 0;
static unsigned int s_treeVelShaderId = 0;
static int s_treeShadowBarkLocInstTex = -1;
static int s_treeShadowBarkLocBaseOffset = -1;
static int s_treeShadowBarkLocGlobalDryness = -1;
static int s_treeShadowBarkLocGlobalScorch = -1;
static int s_treeShadowLeafLocInstTex = -1;
static int s_treeShadowLeafLocAtlasTex = -1;
static int s_treeShadowLeafLocBaseOffset = -1;
static int s_treeShadowLeafLocGlobalDryness = -1;
static int s_treeShadowLeafLocGlobalScorch = -1;
static int s_treeVelLocInstTex = -1;
static int s_treeVelLocAtlasTex = -1;
static int s_treeVelLocDrawDistSq = -1;
static int s_treeVelLocBaseOffset = -1;
static int s_treeVelLocGlobalDryness = -1;
static int s_treeVelLocGlobalScorch = -1;
static int s_treeVelLocLodFade = -1;
static int s_treeVelLocCurrVP = -1;
static int s_treeVelLocPrevVP = -1;
static int s_treeVelLocPrevTime = -1;

typedef struct
{
    const MapTreeSystem *sys;
    float time;
    float prevTime;
    Vector2 windDirection;
    float windStrength;
} TreeVelEntry;

enum { TREE_VEL_MAX_SYSTEMS = 16 };
static TreeVelEntry s_velTreeQueue[TREE_VEL_MAX_SYSTEMS];

static Shader Tree_GetVelShader(void)
{
    s_treeVelShader = ResourceManager_LoadShader("maps/toolkit/shaders/tree_velocity_instanced.vs",
                                                 "maps/toolkit/shaders/tree_velocity.fs");
    static uintptr_t locsKey = 0;
    if (!s_treeVelShader.id || !s_treeVelShader.locs || s_treeVelShader.id == rlGetShaderIdDefault())
    {
        s_treeVelShaderId = 0;
        return (Shader){0};
    }
    if (s_treeVelShaderId != s_treeVelShader.id || locsKey != (uintptr_t)s_treeVelShader.locs)
    {
        s_treeVelLocInstTex = GetShaderLocation(s_treeVelShader, "u_treeInstanceTex");
        s_treeVelLocAtlasTex = GetShaderLocation(s_treeVelShader, "u_treeFoliageAtlas");
        s_treeVelLocDrawDistSq = GetShaderLocation(s_treeVelShader, "u_treeDrawDistSq");
        s_treeVelLocBaseOffset = GetShaderLocation(s_treeVelShader, "u_instanceBaseOffset");
        s_treeVelLocGlobalDryness = GetShaderLocation(s_treeVelShader, "u_treeGlobalDryness");
        s_treeVelLocGlobalScorch = GetShaderLocation(s_treeVelShader, "u_treeGlobalScorch");
        s_treeVelLocLodFade = GetShaderLocation(s_treeVelShader, "u_treeLodFade");
        s_treeVelLocCurrVP = GetShaderLocation(s_treeVelShader, "u_currViewProjNoJitter");
        s_treeVelLocPrevVP = GetShaderLocation(s_treeVelShader, "u_prevViewProjNoJitter");
        s_treeVelLocPrevTime = GetShaderLocation(s_treeVelShader, "u_prevTime");
        s_treeVelShader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(s_treeVelShader, "mvp");
        (void)Nature_GetCachedLocs(s_treeVelShader);
        s_treeVelShaderId = s_treeVelShader.id;
        locsKey = (uintptr_t)s_treeVelShader.locs;
    }
    if (s_treeFoliageAtlas.id == 0)
        Tree_GetFoliageAtlas();
    return s_treeVelShader;
}

static void Tree_RefreshShaderVars(TreeShaderVars *v, const char *defines)
{
    v->shader = ResourceManager_LoadShaderVariant("maps/toolkit/shaders/tree_instanced.vs",
                                                  "maps/toolkit/shaders/tree_foliage.fs",
                                                  defines);
    if (!v->shader.id || !v->shader.locs || v->shader.id == rlGetShaderIdDefault())
    {
        *v = (TreeShaderVars){0};
        return;
    }
    if (v->id != v->shader.id || v->locsKey != (uintptr_t)v->shader.locs)
    {
        v->locInstTex = GetShaderLocation(v->shader, "u_treeInstanceTex");
        v->locBarkTex = GetShaderLocation(v->shader, "u_treeBarkMaterial");
        v->locAtlasTex = GetShaderLocation(v->shader, "u_treeFoliageAtlas");
        v->locDrawDistSq = GetShaderLocation(v->shader, "u_treeDrawDistSq");
        v->locBaseOffset = GetShaderLocation(v->shader, "u_instanceBaseOffset");
        v->locSnowAmount = GetShaderLocation(v->shader, "u_treeSnowAmount");
        v->locGlobalDryness = GetShaderLocation(v->shader, "u_treeGlobalDryness");
        v->locGlobalScorch = GetShaderLocation(v->shader, "u_treeGlobalScorch");
        v->locLodFade = GetShaderLocation(v->shader, "u_treeLodFade");
        v->locLod3Fade = GetShaderLocation(v->shader, "u_treeLod3Fade");
        v->id = v->shader.id;
        v->locsKey = (uintptr_t)v->shader.locs;
    }
}

// Tracks live shader IDs so hot-reloads re-bind uniform locations cleanly and transient failures recover.
static Shader Tree_GetShader(void)
{
    Tree_RefreshShaderVars(&s_treeBarkVars, "#define TREE_PASS_BARK 1\n");
    Tree_RefreshShaderVars(&s_treeLeafVars, "#define TREE_PASS_FOLIAGE 1\n");
    Tree_RefreshShaderVars(&s_treeCardVars, "#define TREE_PASS_CARD 1\n");
    Tree_RefreshShaderVars(&s_treeBarkLeanVars,
                           "#define TREE_PASS_BARK 1\n#define TREE_NO_DYNAMIC_LIGHTS 1\n#define TREE_NO_DEBUG 1\n");
    Tree_RefreshShaderVars(&s_treeLeafLeanVars,
                           "#define TREE_PASS_FOLIAGE 1\n#define TREE_NO_DYNAMIC_LIGHTS 1\n#define TREE_NO_DEBUG 1\n");
    Tree_RefreshShaderVars(&s_treeCardLeanVars,
                           "#define TREE_PASS_CARD 1\n#define TREE_NO_DYNAMIC_LIGHTS 1\n#define TREE_NO_DEBUG 1\n");

    return s_treeLeafVars.shader;
}

// Resolve shadow variants only in the caster pass.
static void Tree_RefreshShadowShaders(void)
{
    static uintptr_t oldBark = 0;
    static uintptr_t oldLeaf = 0;
    s_treeShadowBarkShader = ResourceManager_LoadShaderVariant(
        "maps/toolkit/shaders/tree_shadow_instanced.vs",
        "maps/toolkit/shaders/tree_shadow.fs",
        "#define TREE_PASS_BARK 1\n");
    if (s_treeShadowBarkShader.id && s_treeShadowBarkShader.locs &&
        s_treeShadowBarkShader.id != rlGetShaderIdDefault() &&
        (s_treeShadowBarkId != s_treeShadowBarkShader.id || oldBark != (uintptr_t)s_treeShadowBarkShader.locs))
    {
        s_treeShadowBarkLocInstTex = GetShaderLocation(s_treeShadowBarkShader, "u_treeInstanceTex");
        s_treeShadowBarkLocBaseOffset = GetShaderLocation(s_treeShadowBarkShader, "u_instanceBaseOffset");
        s_treeShadowBarkLocGlobalDryness = GetShaderLocation(s_treeShadowBarkShader, "u_treeGlobalDryness");
        s_treeShadowBarkLocGlobalScorch = GetShaderLocation(s_treeShadowBarkShader, "u_treeGlobalScorch");
        s_treeShadowBarkId = s_treeShadowBarkShader.id;
        oldBark = (uintptr_t)s_treeShadowBarkShader.locs;
    }

    s_treeShadowLeafShader = ResourceManager_LoadShaderVariant(
        "maps/toolkit/shaders/tree_shadow_instanced.vs",
        "maps/toolkit/shaders/tree_shadow.fs",
        "#define TREE_PASS_FOLIAGE 1\n");
    if (s_treeShadowLeafShader.id && s_treeShadowLeafShader.locs &&
        s_treeShadowLeafShader.id != rlGetShaderIdDefault() &&
        (s_treeShadowLeafId != s_treeShadowLeafShader.id || oldLeaf != (uintptr_t)s_treeShadowLeafShader.locs))
    {
        s_treeShadowLeafLocInstTex = GetShaderLocation(s_treeShadowLeafShader, "u_treeInstanceTex");
        s_treeShadowLeafLocAtlasTex = GetShaderLocation(s_treeShadowLeafShader, "u_treeFoliageAtlas");
        s_treeShadowLeafLocBaseOffset = GetShaderLocation(s_treeShadowLeafShader, "u_instanceBaseOffset");
        s_treeShadowLeafLocGlobalDryness = GetShaderLocation(s_treeShadowLeafShader, "u_treeGlobalDryness");
        s_treeShadowLeafLocGlobalScorch = GetShaderLocation(s_treeShadowLeafShader, "u_treeGlobalScorch");
        s_treeShadowLeafId = s_treeShadowLeafShader.id;
        oldLeaf = (uintptr_t)s_treeShadowLeafShader.locs;
    }

}

// Direct vector-basis Camera3D frustum test (safe outside BeginMode3D; supports both Perspective & Orthographic)
typedef struct
{
    Vector3 pos;
    Vector3 fwd;
    Vector3 right;
    Vector3 up;
    float tanY;
    float secY;
    float tanX;
    float secX;
    float orthoHalfY;
    float orthoHalfX;
    float maxDist;
    bool isOrtho;
} TreeCameraBasis;

static TreeCameraBasis Tree_MakeCameraBasis(Camera3D cam, float maxDist)
{
    TreeCameraBasis b = {0};
    b.pos = cam.position;
    const Vector3 viewDir = Vector3Subtract(cam.target, cam.position);
    b.fwd = (Vector3LengthSqr(viewDir) > 1e-6f) ? Vector3Normalize(viewDir) : (Vector3){0.0f, 0.0f, -1.0f};
    const Vector3 upRef = (Vector3LengthSqr(cam.up) > 1e-6f) ? cam.up : (Vector3){0.0f, 1.0f, 0.0f};
    Vector3 right = Vector3CrossProduct(b.fwd, upRef);
    if (Vector3LengthSqr(right) < 1e-4f)
        right = (Vector3){1.0f, 0.0f, 0.0f};
    else
        right = Vector3Normalize(right);
    b.right = right;
    b.up = Vector3CrossProduct(b.right, b.fwd);

    const float sw = (float)GetScreenWidth();
    const float sh = (float)GetScreenHeight();
    const float aspect = (sh > 1.0f) ? (sw / sh) : (16.0f / 9.0f);
    b.isOrtho = (cam.projection == CAMERA_ORTHOGRAPHIC);
    if (b.isOrtho)
    {
        b.orthoHalfY = fmaxf(1.0f, cam.fovy * 0.5f);
        b.orthoHalfX = b.orthoHalfY * aspect;
    }
    else
    {
        const float halfFovY = fminf(1.50f, fmaxf(0.10f, cam.fovy * 0.5f * DEG2RAD));
        b.tanY = tanf(halfFovY);
        b.secY = sqrtf(1.0f + b.tanY * b.tanY);
        b.tanX = b.tanY * aspect;
        b.secX = sqrtf(1.0f + b.tanX * b.tanX);
    }
    b.maxDist = maxDist;
    return b;
}

static inline bool Tree_SphereInCameraView(const TreeCameraBasis *b, Vector3 center, float radius)
{
    const float dx = center.x - b->pos.x;
    const float dy = center.y - b->pos.y;
    const float dz = center.z - b->pos.z;
    const float z = dx * b->fwd.x + dy * b->fwd.y + dz * b->fwd.z;
    if (z < -radius || z > b->maxDist + radius)
        return false;
    const float y = dx * b->up.x + dy * b->up.y + dz * b->up.z;
    const float x = dx * b->right.x + dy * b->right.y + dz * b->right.z;
    if (b->isOrtho)
        return (fabsf(y) <= b->orthoHalfY + radius) && (fabsf(x) <= b->orthoHalfX + radius);
    if (fabsf(y) > z * b->tanY + radius * b->secY)
        return false;
    if (fabsf(x) > z * b->tanX + radius * b->secX)
        return false;
    return true;
}

static inline bool Tree_IsSnowArchetype(int a)
{
    return (a == MAP_TREE_ALPINE_SNOW_SPRUCE ||
            a == MAP_TREE_GNARLED_MOUNTAIN_PINE ||
            a == MAP_TREE_FROSTED_BIRCH ||
            a == MAP_TREE_COLUMNAR_TAIGA_SPRUCE ||
            a == MAP_TREE_OLD_GROWTH_FIR ||
            a == MAP_TREE_FROZEN_DEADWOOD);
}

static bool Tree_HasGeometricFoliage(int archetype)
{
    return archetype == MAP_TREE_BAMBOO || archetype == MAP_TREE_PEACH_BLOSSOM ||
           archetype == MAP_TREE_WEEPING_WILLOW || archetype == MAP_TREE_MEADOW_OAK ||
           archetype == MAP_TREE_MEADOW_BIRCH || archetype == MAP_TREE_FROSTED_BIRCH ||
           archetype == MAP_TREE_ARID_ACACIA || archetype == MAP_TREE_VALLEY_BROADLEAF ||
           archetype == MAP_TREE_BANYAN || archetype == MAP_TREE_GUAVA;
}

typedef struct
{
    float radiusXZ, minY, maxY;
} NatureCasterMeshBounds;

static NatureCasterMeshBounds Nature_GetCasterMeshBounds(const Mesh *mesh)
{
    NatureCasterMeshBounds bounds = {0};
    if (!mesh || !mesh->vertices)
        return bounds;
    float radiusSq = 0.0f;
    for (int i = 0; i < mesh->vertexCount; i++)
    {
        const float *v = mesh->vertices + (size_t)i * 3u;
        radiusSq = fmaxf(radiusSq, v[0] * v[0] + v[2] * v[2]);
        bounds.minY = fminf(bounds.minY, v[1]);
        bounds.maxY = fmaxf(bounds.maxY, v[1]);
    }
    bounds.radiusXZ = sqrtf(radiusSq);
    return bounds;
}

#define TREE_SHADOW_BLOCK_SIZE 32

// Contiguous records keep the atlas offsets and draw order unchanged. Enclose
// both caster LODs, including the maximum seismic tilt, once at bake time.
static BoundingBox Tree_CasterBlockBounds(const float *src, int count, const NatureCasterMeshBounds bounds[2])
{
    const float radius = fmaxf(bounds[0].radiusXZ, bounds[1].radiusXZ);
    const float low = fminf(bounds[0].minY, bounds[1].minY);
    const float high = fmaxf(bounds[0].maxY, bounds[1].maxY);
    const float tilt = 0.45f * 0.65f * fmaxf(fabsf(low), fabsf(high));
    BoundingBox box = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    for (int i = 0; i < count; ++i, src += 8)
    {
        const float r = radius * src[4] + tilt * src[5];
        box.min = Vector3Min(box.min, (Vector3){src[0] - r, src[1] + (low - 0.14f) * src[5], src[2] - r});
        box.max = Vector3Max(box.max, (Vector3){src[0] + r, src[1] + high * src[5], src[2] + r});
    }
    return box;
}

static bool Tree_CasterBlockCulled(const MapPropViewFrustum *frustum, BoundingBox box,
                                   float bend, float seismic, float flutter)
{
    return Nature_CasterCullsBox(frustum, box, (Vector3){0}, 0.4f * bend + flutter,
                                 0.06f * bend * bend + 0.12f * seismic, 1.92f * seismic);
}

typedef struct
{
    Texture2D textures[MAP_TREE_ARCHETYPE_COUNT];
    BoundingBox *blocks[MAP_TREE_ARCHETYPE_COUNT];
    unsigned char *casterLods[MAP_TREE_ARCHETYPE_COUNT];
    NatureCasterMeshBounds meshBounds[MAP_TREE_ARCHETYPE_COUNT][2];
} TreeShadowState;

static bool Nature_ShouldTraceCasters(void)
{
    static int enabled = -1;
    if (enabled < 0)
    {
        const char *trace = getenv("WUXING_VEGETATION_SHADOW_TRACE");
        enabled = trace && strcmp(trace, "1") == 0;
    }
    return enabled && s_natureRenderFrameId % 60u == 0u;
}

typedef struct
{
    unsigned int lightSpace, fallback, draws;
} NatureCasterCounters;

static void Nature_TraceCasters(const char *kind, NatureCasterCounters counts)
{
    TraceLog(LOG_INFO, "VEGETATION_SHADOW kind=%s frame=%u light_instances=%u fallback_instances=%u draws=%u",
             kind, s_natureRenderFrameId, counts.lightSpace, counts.fallback, counts.draws);
}

// Per-archetype 36m spatial tile index for O(visible tiles) culling (Dai_Ngan world.tiles pattern).
// Leaves allTexels[a] strictly untouched so shadow->textures[a] / shadow->blocks[a] remain immutable.
#define TREE_TILE_SIZE 36.0f
typedef struct
{
    Vector3 center;
    float radius;
    int start;
    int count;
} TreeSpatialTile;

typedef struct
{
    TreeSpatialTile *tiles;
    int tileCount;
    int *order; // Placement indices [0..n) grouped contiguously by tile.
} TreeArchetypeTiles;

typedef struct
{
    TreeArchetypeTiles arch[MAP_TREE_ARCHETYPE_COUNT];
    float preparedLod2Distance;
} TreeSpatialState;

typedef struct
{
    int index;
    float tileX, tileZ;
} TreeTileBuildEntry;

static int Tree_CmpTileKey(const void *a, const void *b)
{
    const TreeTileBuildEntry *ea = a, *eb = b;
    if (ea->tileX != eb->tileX) return ea->tileX < eb->tileX ? -1 : 1;
    if (ea->tileZ != eb->tileZ) return ea->tileZ < eb->tileZ ? -1 : 1;
    return (ea->index > eb->index) - (ea->index < eb->index);
}

static inline bool Tree_SameTile(TreeTileBuildEntry a, TreeTileBuildEntry b)
{
    return a.tileX == b.tileX && a.tileZ == b.tileZ;
}

static void Tree_BuildArchetypeTiles(TreeArchetypeTiles *out, const float *allPx, int count, float viewRadius)
{
    memset(out, 0, sizeof(*out));
    if (!allPx || count <= 0)
        return;
    TreeTileBuildEntry *tmp = (TreeTileBuildEntry *)MemAlloc((unsigned int)count * (unsigned int)sizeof(TreeTileBuildEntry));
    int *order = (int *)MemAlloc((unsigned int)count * (unsigned int)sizeof(int));
    if (!tmp || !order)
    {
        if (tmp) MemFree(tmp);
        if (order) MemFree(order);
        return;
    }
    const float invTile = 1.0f / TREE_TILE_SIZE;
    for (int i = 0; i < count; i++)
    {
        const float *s = allPx + (size_t)i * 8u;
        // Avoid signed shifts and collisions outside the old 15-bit grid.
        tmp[i] = (TreeTileBuildEntry){i, floorf(s[0] * invTile), floorf(s[2] * invTile)};
    }
    qsort(tmp, (size_t)count, sizeof(TreeTileBuildEntry), Tree_CmpTileKey);

    int tileCount = 0;
    for (int i = 0; i < count; )
    {
        const TreeTileBuildEntry key = tmp[i];
        while (i < count && Tree_SameTile(tmp[i], key))
            i++;
        tileCount++;
    }
    TreeSpatialTile *tiles = (TreeSpatialTile *)MemAlloc((unsigned int)tileCount * (unsigned int)sizeof(TreeSpatialTile));
    if (!tiles)
    {
        MemFree(tmp);
        MemFree(order);
        return;
    }
    int ti = 0;
    for (int i = 0; i < count; )
    {
        const TreeTileBuildEntry key = tmp[i];
        const int start = i;
        float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f, minZ = 1e9f, maxZ = -1e9f;
        float maxPad = viewRadius;
        while (i < count && Tree_SameTile(tmp[i], key))
        {
            const int idx = tmp[i].index;
            order[i] = idx;
            const float *s = allPx + (size_t)idx * 8u;
            const float sxz = s[4], sy = s[5];
            const float pad = ((sxz > sy) ? sxz : sy) * viewRadius;
            if (pad > maxPad) maxPad = pad;
            if (s[0] < minX) minX = s[0];
            if (s[0] > maxX) maxX = s[0];
            if (s[1] < minY) minY = s[1];
            const float centerY = s[1] + 3.5f * sy;
            if (centerY > maxY) maxY = centerY;
            if (s[2] < minZ) minZ = s[2];
            if (s[2] > maxZ) maxZ = s[2];
            i++;
        }
        const float cx = 0.5f * (minX + maxX);
        const float cy = 0.5f * (minY + maxY);
        const float cz = 0.5f * (minZ + maxZ);
        const float hx = 0.5f * (maxX - minX);
        const float hy = 0.5f * (maxY - minY);
        const float hz = 0.5f * (maxZ - minZ);
        tiles[ti++] = (TreeSpatialTile){
            .center = {cx, cy, cz},
            .radius = sqrtf(hx * hx + hy * hy + hz * hz) + maxPad,
            .start = start,
            .count = i - start,
        };
    }
    MemFree(tmp);
    out->tiles = tiles;
    out->tileCount = ti;
    out->order = order;
}

static void Tree_FreeSpatialState(TreeSpatialState *st)
{
    if (!st)
        return;
    for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
    {
        if (st->arch[a].tiles) MemFree(st->arch[a].tiles);
        if (st->arch[a].order) MemFree(st->arch[a].order);
    }
    MemFree(st);
}

MapTreeSystem MapProp_CreateTreeSystem(const MapTreePlacement *placements, int count,
                                       const MapGroundSurface *ground, Vector3 worldCenter,
                                       float drawDistance)
{
    MapTreeSystem sys = {0};
    sys.drawDistance = (isfinite(drawDistance) && drawDistance > 10.0f) ? drawDistance : 180.0f;
    sys.lod0Distance = 42.0f;
    sys.lod1Distance = 96.0f;
    sys.lod2Distance = 225.0f;
    sys.snowCoverage = -1.0f;
    sys.globalDryness = 0.0f;
    sys.globalScorch = 0.0f;
    if (!placements || count <= 0 || (size_t)count > UINT_MAX / sizeof(MapTreePlacement))
        return sys;

    for (int i = 0; i < count; ++i)
    {
        const Vector3 p = placements[i].position;
        if (!isfinite(p.x) || !isfinite(p.y) || !isfinite(p.z)) return sys;
    }
    sys.barkMaterial = Tree_BarkMaterial();
    Shader sh = Tree_GetShader();
    if (sh.id == 0)
        return sys;
    // Build the shared atlas at load time instead of on the first visible frame.
    if (!s_treeFoliageAtlas.id) (void)Tree_GetFoliageAtlas();
    TreeShadowState *shadow = Nature_UseLegacyCasterPath() ? NULL : MemAlloc((unsigned int)sizeof(*shadow));
    if (shadow)
        *shadow = (TreeShadowState){0};
    sys.shadowState = shadow;

    TreeSpatialState *spatial = (TreeSpatialState *)MemAlloc((unsigned int)sizeof(TreeSpatialState));
    if (spatial)
        memset(spatial, 0, sizeof(*spatial));
    sys.spatialTiles = spatial;

    sys.placements = (MapTreePlacement *)MemAlloc((unsigned int)count * (unsigned int)sizeof(MapTreePlacement));
    if (sys.placements)
    {
        for (int i = 0; i < count; i++)
        {
            MapTreePlacement p = placements[i];
            if (ground && ground->ready)
            {
                Vector3 sp = {0}, sn = {0};
                if (MapProp_SampleGroundSurface(ground, worldCenter, p.position.x, p.position.z, &sp, &sn) && isfinite(sp.y))
                    p.position.y = sp.y;
            }
            sys.placements[i] = p;
        }
        sys.totalPlacements = count;
    }

    int counts[MAP_TREE_ARCHETYPE_COUNT] = {0};
    for (int i = 0; i < count; i++)
    {
        const int a = (int)placements[i].archetype;
        if (a >= 0 && a < MAP_TREE_ARCHETYPE_COUNT)
            counts[a]++;
    }

    TreeExposureField *sharedExposure = (TreeExposureField *)MemAlloc((unsigned int)sizeof(*sharedExposure));

    for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
    {
        if (counts[a] <= 0)
            continue;
        const int typeCount = counts[a];
        // Reserve two slots per tree for the visible LOD cross-fade.
        const size_t rowsWide = ((size_t)typeCount + 127u) / 128u;
        if (rowsWide > UINT_MAX / (512u * 4u * sizeof(float)))
            continue;
        const int rows = (int)rowsWide;
        bool allLodsOk = true;
        int loadedLods = 0;
        if (sharedExposure)
            memset(sharedExposure, 0, sizeof(*sharedExposure));
        for (int lod = 0; lod < 4; lod++)
        {
            int barkIdxCount = 0;
            Mesh m = (lod < 3)
                ? Tree_BuildArchetypeMeshEx((MapTreeArchetype)a, lod, &barkIdxCount, sharedExposure)
                : Tree_BuildImpostorFromLod2(&sys.models[a][2].meshes[0], (MapTreeArchetype)a);
            if (m.vertexCount <= 0)
            {
                allLodsOk = false;
                break;
            }
            sys.barkIndexCount[a][lod] = barkIdxCount;
            // Cover the actual crown of every LOD about the shared culling
            // centre, including per-instance organic crown flex (1.15x + 0.28m).
            float radiusSq = 0.0f;
            for (int v = 0; v < m.vertexCount; ++v) {
                const float *pos = m.vertices + 3 * v;
                const float y = pos[1] - 3.5f;
                const float fx = pos[0] * 1.15f;
                const float fz = pos[2] * 1.15f;
                radiusSq = fmaxf(radiusSq, fx*fx + y*y + fz*fz);
            }
            sys.viewRadius[a] = fmaxf(sys.viewRadius[a], fmaxf(5.2f, sqrtf(radiusSq) + 0.78f));
            sys.models[a][lod] = LoadModelFromMesh(m);
            loadedLods = lod + 1;
            if (sys.models[a][lod].materialCount > 0)
                sys.models[a][lod].materials[0].shader = sh;
        }
        if (!allLodsOk)
        {
            for (int lod = 0; lod < loadedLods; lod++)
            {
                UnloadModel(sys.models[a][lod]);
                sys.models[a][lod] = (Model){0};
            }
            continue;
        }

        const size_t allFloats = (size_t)typeCount * 8u;
        const size_t visFloats = (size_t)512 * (size_t)rows * 4u;
        float *allPx = (float *)MemAlloc((unsigned int)(allFloats * sizeof(float)));
        float *visPx = (float *)MemAlloc((unsigned int)(visFloats * sizeof(float)));
        if (!allPx || !visPx)
        {
            if (allPx)
                MemFree(allPx);
            if (visPx)
                MemFree(visPx);
            for (int lod = 0; lod < 4; lod++)
            {
                UnloadModel(sys.models[a][lod]);
                sys.models[a][lod] = (Model){0};
            }
            continue;
        }
        memset(visPx + allFloats, 0, (visFloats - allFloats) * sizeof(float));

        int k = 0;
        for (int i = 0; i < count; i++)
        {
            const MapTreePlacement *p = sys.placements ? &sys.placements[i] : &placements[i];
            if ((int)p->archetype != a)
                continue;
            const int b = k * 8;
            Color tint = p->canopyTint;
            if (tint.r == 0 && tint.g == 0 && tint.b == 0)
                tint = WHITE;
            const int packedRGB = ((int)tint.r << 16) | ((int)tint.g << 8) | (int)tint.b;
            allPx[b + 0] = p->position.x;
            allPx[b + 1] = p->position.y;
            allPx[b + 2] = p->position.z;
            allPx[b + 3] = isfinite(p->rotationDeg) ? p->rotationDeg * DEG2RAD : 0.0f;
            allPx[b + 4] = (isfinite(p->scaleXZ) && p->scaleXZ > 0.1f) ? p->scaleXZ : 1.0f;
            allPx[b + 5] = (isfinite(p->scaleY) && p->scaleY > 0.1f) ? p->scaleY : 1.0f;
            allPx[b + 6] = Tree_PackInstanceState(p->phase, p->dryness, p->scorch, 0.0f);
            allPx[b + 7] = (float)packedRGB;
            k++;
        }
        memcpy(visPx, allPx, allFloats * sizeof(float));

        Image instImg = {
            .data = visPx,
            .width = 512,
            .height = rows,
            .mipmaps = 1,
            .format = PIXELFORMAT_UNCOMPRESSED_R32G32B32A32,
        };
        sys.instanceTextures[a] = LoadTextureFromImage(instImg);
        if (sys.instanceTextures[a].id != 0)
        {
            SetTextureFilter(sys.instanceTextures[a], TEXTURE_FILTER_POINT);
            SetTextureWrap(sys.instanceTextures[a], TEXTURE_WRAP_CLAMP);
            sys.modelLoaded[a] = true;
            sys.instanceCounts[a] = typeCount;
            sys.allTexels[a] = allPx;
            sys.visibleTexels[a] = visPx;
            sys.texWidth[a] = 512;
            sys.texHeight[a] = rows;
            sys.lodOffsets[a][0] = 0;
            sys.lodCounts[a][0] = typeCount;
            sys.lastUploadedHash[a] = 0u; // Forces first PrepareTreeSystem to sync culled LOD ranges
            sys.lastLod[a] = (unsigned char *)MemAlloc((unsigned int)typeCount);
            if (sys.lastLod[a])
                memset(sys.lastLod[a], 255, (size_t)typeCount);
            if (spatial)
                Tree_BuildArchetypeTiles(&spatial->arch[a], allPx, typeCount, sys.viewRadius[a]);
            if (shadow)
            {
                // The visible atlas starts with each original record once.
                // Keep those rows immutable for light-space caster selection.
                instImg.height = 1 + (typeCount - 1) / 256;
                shadow->textures[a] = LoadTextureFromImage(instImg);
                for (int lod = 1; lod <= 2; lod++)
                {
                    shadow->meshBounds[a][lod - 1] =
                        Nature_GetCasterMeshBounds(sys.models[a][lod].meshes);
                    // Cover per-instance asymmetric elliptical crown flex (1.14x).
                    shadow->meshBounds[a][lod - 1].radiusXZ *= 1.15f;
                }
                if (shadow->textures[a].id)
                    shadow->casterLods[a] = MemAlloc((unsigned int)typeCount);
                if (shadow->textures[a].id && typeCount >= TREE_SHADOW_BLOCK_SIZE)
                {
                    const int blocks = 1 + (typeCount - 1) / TREE_SHADOW_BLOCK_SIZE;
                    shadow->blocks[a] = MemAlloc((unsigned int)blocks * sizeof(BoundingBox));
                    for (int b = 0; shadow->blocks[a] && b < blocks; ++b)
                    {
                        const int start = b * TREE_SHADOW_BLOCK_SIZE;
                        const int left = typeCount - start;
                        shadow->blocks[a][b] = Tree_CasterBlockBounds(allPx + (size_t)start * 8u,
                            left < TREE_SHADOW_BLOCK_SIZE ? left : TREE_SHADOW_BLOCK_SIZE, shadow->meshBounds[a]);
                    }
                }
            }
        }
        else
        {
            MemFree(allPx);
            MemFree(visPx);
            for (int lod = 0; lod < 4; lod++)
            {
                UnloadModel(sys.models[a][lod]);
                sys.models[a][lod] = (Model){0};
            }
        }
    }

    if (sharedExposure)
        MemFree(sharedExposure);
    for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; ++a)
        if (sys.modelLoaded[a]) { sys.ready = true; break; }
    if (!sys.ready)
    {
        Tree_FreeSpatialState(spatial);
        MemFree(shadow);
        MemFree(sys.placements);
        return (MapTreeSystem){0};
    }
    return sys;
}

void MapProp_SetTreeSnowCoverage(MapTreeSystem *sys, float coverage)
{
    if (!sys)
        return;
    sys->snowCoverage = fminf(1.0f, fmaxf(0.0f, coverage));
}

void MapProp_SetTreeCondition(MapTreeSystem *sys, float globalDryness, float globalScorch)
{
    if (!sys)
        return;
    sys->globalDryness = fminf(1.0f, fmaxf(0.0f, globalDryness));
    sys->globalScorch = fminf(1.0f, fmaxf(0.0f, globalScorch));
}

void MapProp_SetTreeState(MapTreeSystem *sys, MapTreeState state)
{
    if (!sys)
        return;
    switch (state)
    {
    case MAP_TREE_STATE_LUSH:
        MapProp_SetTreeCondition(sys, 0.0f, 0.0f);
        break;
    case MAP_TREE_STATE_AUTUMN:
        MapProp_SetTreeCondition(sys, 0.36f, 0.0f);
        break;
    case MAP_TREE_STATE_WITHERED:
        MapProp_SetTreeCondition(sys, 0.68f, 0.0f);
        break;
    case MAP_TREE_STATE_DRY_BARE:
        MapProp_SetTreeCondition(sys, 1.0f, 0.0f);
        break;
    case MAP_TREE_STATE_SCORCHED:
        MapProp_SetTreeCondition(sys, 1.0f, 0.85f);
        break;
    default:
        break;
    }
}

typedef struct
{
    int index;
    float distSq;
    unsigned char lodMask; // bit 0 = LOD0, bit 1 = LOD1, bit 2 = LOD2
} TreeVisEntry;

static int Tree_CmpVisFrontToBack(const void *a, const void *b)
{
    const TreeVisEntry *ea = (const TreeVisEntry *)a;
    const TreeVisEntry *eb = (const TreeVisEntry *)b;
    return (ea->distSq > eb->distSq) - (ea->distSq < eb->distSq);
}

static TreeVisEntry *s_treeVisScratch = NULL;
static int s_treeVisScratchCap = 0;

static inline void Tree_WriteVisible(float *dst, const float *src, int index,
                                     int *firstDirty, int *lastDirty)
{
    float *record = dst + (size_t)index * 8u;
    if (memcmp(record, src, 8u * sizeof(float)) == 0) return;
    memcpy(record, src, 8u * sizeof(float));
    if (index < *firstDirty) *firstDirty = index;
    if (index > *lastDirty) *lastDirty = index;
}

static bool Tree_EnsureVisScratch(int needed)
{
    if (needed <= s_treeVisScratchCap)
        return true;
    int newCap = (s_treeVisScratchCap > 0) ? s_treeVisScratchCap : 256;
    while (newCap < needed)
        newCap *= 2;
    TreeVisEntry *buf = (TreeVisEntry *)MemRealloc(s_treeVisScratch, (unsigned int)newCap * (unsigned int)sizeof(TreeVisEntry));
    if (!buf)
        return false;
    s_treeVisScratch = buf;
    s_treeVisScratchCap = newCap;
    return true;
}

// Single-pass frustum cull + LOD bucket classification + index-hash change detection.
// Avoids duplicate frustum tests and skips both memcpy & GPU texture upload when visible sets are unchanged.
void MapProp_PrepareTreeSystem(MapTreeSystem *sys, Camera3D cam)
{
    if (!sys || !sys->ready)
        return;

    // Epsilon early-out (same pattern as MapProp_PrepareShrubSystem): the
    // per-archetype scan over every placement is wasted work when the camera
    // has not moved perceptibly since the last prepare.
    TreeSpatialState *spatial = sys->spatialTiles;
    const int quality = GfxQuality_Get();
    if (sys->prepareCached && spatial && spatial->preparedLod2Distance == sys->lod2Distance &&
        (int)sys->preparedQuality == quality &&
        sys->preparedScreenW == GetScreenWidth() &&
        sys->preparedScreenH == GetScreenHeight() &&
        sys->preparedDrawDistance == sys->drawDistance &&
        sys->preparedLod0Distance == sys->lod0Distance &&
        sys->preparedLod1Distance == sys->lod1Distance &&
        sys->preparedCamera.projection == cam.projection &&
        Vector3DistanceSqr(sys->preparedCamera.position, cam.position) < 0.0049f &&
        Vector3DistanceSqr(sys->preparedCamera.target, cam.target) < 0.0049f &&
        Vector3DistanceSqr(sys->preparedCamera.up, cam.up) < 0.0001f &&
        fabsf(sys->preparedCamera.fovy - cam.fovy) < 0.05f)
    {
        sys->preparedThisFrame = true;
        return;
    }

    const TreeCameraBasis camBasis = Tree_MakeCameraBasis(cam, sys->drawDistance + 28.0f);
    const float fdx = cam.position.x - cam.target.x;
    const float fdz = cam.position.z - cam.target.z;
    const float focalDist = sqrtf(fdx * fdx + fdz * fdz);
    const float zoomFactor = (cam.projection == CAMERA_ORTHOGRAPHIC)
                                 ? 1.0f
                                 : (tanf(22.5f * DEG2RAD) / fmaxf(tanf(cam.fovy * 0.5f * DEG2RAD), 0.15f));
    const float lod0Dist = focalDist + sys->lod0Distance * zoomFactor;
    const float lod1Dist = fmaxf(lod0Dist + 8.0f, focalDist + sys->lod1Distance * zoomFactor);
    const float fadeHalf = 3.0f; // 6m IGN screen-door cross-fade band
    const float lod2FadeHalf = 14.0f;
    const float drawDistSq = sys->drawDistance * sys->drawDistance;
    sys->effectiveLod0Dist = lod0Dist;
    sys->effectiveLod1Dist = lod1Dist;
    // Keep near hero geometry crisp through courtyard/midground views while offloading
    // distant hillside forests cleanly to LOD2 and ultra-light LOD3 impostor cross-cards.
    const float leafNear = (quality >= GFX_HIGH) ? 18.0f : 12.0f;
    sys->effectiveLeafLod0Dist = fminf(lod0Dist, leafNear * zoomFactor);
    const float lod1Cap = (quality >= GFX_HIGH)  ? 64.0f * zoomFactor
                                                          : 40.0f * zoomFactor;
    sys->effectiveLod1Dist = fminf(lod1Dist, fmaxf(sys->effectiveLeafLod0Dist + 18.0f, lod1Cap));
    const float baseLod2 = (sys->lod2Distance > 20.0f) ? sys->lod2Distance : 225.0f;
    const float lod2Target = (quality >= GFX_HIGH) ? (baseLod2 * zoomFactor) : (145.0f * zoomFactor);
    sys->effectiveLod2Dist = fmaxf(sys->effectiveLod1Dist + 55.0f, lod2Target);
    const bool useLod3 = (sys->drawDistance > sys->effectiveLod2Dist + lod2FadeHalf);

    // Instance compaction and the shader must cross-fade at the same distance.
    const float lod1Lo = fmaxf(0.0f, sys->effectiveLod1Dist - fadeHalf);
    const float lod1Hi = sys->effectiveLod1Dist + fadeHalf;
    const float lod1LoSq = lod1Lo * lod1Lo;
    const float lod2Lo = fmaxf(0.0f, sys->effectiveLod2Dist - lod2FadeHalf);
    const float lod2Hi = sys->effectiveLod2Dist + lod2FadeHalf;
    const float lod2LoSq = lod2Lo * lod2Lo;

    const float camX = cam.position.x;
    const float camY = cam.position.y;
    const float camZ = cam.position.z;

    for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
    {
        const int n = sys->instanceCounts[a];
        if (!sys->modelLoaded[a] || n <= 0 || !sys->allTexels[a] || !sys->visibleTexels[a] || sys->instanceTextures[a].id == 0)
            continue;
        if (!Tree_EnsureVisScratch(n))
        {
            // Keep the last valid atlas and force another attempt next frame.
            sys->prepareCached = false;
            sys->preparedThisFrame = false;
            return;
        }

        const float nearDist = Tree_HasGeometricFoliage(a) ? sys->effectiveLeafLod0Dist : fminf(lod0Dist, sys->effectiveLod1Dist - 8.0f);
        const float lod0Lo = fmaxf(0.0f, nearDist - fadeHalf);
        const float lod0Hi = nearDist + fadeHalf;
        const float lod0LoSq = lod0Lo * lod0Lo;
        const float *restrict allSrc = sys->allTexels[a];
        unsigned char *restrict lastLodArr = sys->lastLod[a];
        TreeArchetypeTiles *tileSet = spatial ? &spatial->arch[a] : NULL;
        TreeVisEntry *restrict vis = s_treeVisScratch;
        int visCount = 0;
        int counts[4] = {0, 0, 0, 0};
        unsigned int h = 2166136261u;

        // Keep traversal order stable. Visible instances are sorted once after
        // classification, so tile reordering only invalidated the upload hash.
        const int totalTiles = (tileSet && tileSet->tileCount > 0) ? tileSet->tileCount : 1;
        for (int ti = 0; ti < totalTiles; ti++)
        {
            int tStart = 0, tCount = n;
            const int *order = NULL;
            if (tileSet && tileSet->tileCount > 0)
            {
                const TreeSpatialTile *tile = &tileSet->tiles[ti];
                const float tx = tile->center.x - camX;
                const float tz = tile->center.z - camZ;
                const float tdSq = tx * tx + tz * tz;
                const float maxTileD = sys->drawDistance + tile->radius;
                if (tdSq > maxTileD * maxTileD)
                    continue;
                if (!Tree_SphereInCameraView(&camBasis, tile->center, tile->radius))
                    continue;
                tStart = tile->start;
                tCount = tile->count;
                order = tileSet->order;
            }
            for (int oi = 0; oi < tCount; oi++)
            {
                const int i = order ? order[tStart + oi] : (tStart + oi);
                const float *src = allSrc + (size_t)i * 8u;
                const float px = src[0];
                const float py = src[1];
                const float pz = src[2];
                const float dx = px - camX;
                const float dy = py - camY;
                const float dz = pz - camZ;
                const float dSq = dx * dx + dy * dy + dz * dz;
                if (dSq > drawDistSq)
                    continue;

                const float sxz = src[4];
                const float sy = src[5];
                const float boundR = ((sxz > sy) ? sxz : sy) * sys->viewRadius[a];
                const Vector3 center = {px, py + sy * 3.5f, pz};
                if (!Tree_SphereInCameraView(&camBasis, center, boundR))
                    continue;

                // Small LOD hysteresis prevents boundary thrashing & redundant GPU atlas uploads.
                const unsigned char prev = lastLodArr ? lastLodArr[i] : 255u;
                const float h0 = (prev == 0u) ? 2.0f : 0.0f;
                const float h1 = (prev == 1u) ? 4.5f : 0.0f;
                const float h2 = (prev == 2u) ? 10.0f : 0.0f;
                const float l0Hi = lod0Hi + h0;
                const float l1Hi = lod1Hi + h1;
                const float l2Hi = lod2Hi + h2;

                unsigned char mask = 0u;
                unsigned char primary = 3u;
                if (dSq <= l0Hi * l0Hi)
                {
                    mask |= 1u;
                    counts[0]++;
                    primary = 0u;
                }
                if (dSq >= lod0LoSq && dSq <= l1Hi * l1Hi)
                {
                    mask |= 2u;
                    counts[1]++;
                    if (primary == 3u) primary = 1u;
                }
                if (dSq >= lod1LoSq && (!useLod3 || dSq <= l2Hi * l2Hi))
                {
                    mask |= 4u;
                    counts[2]++;
                    if (primary == 3u) primary = 2u;
                }
                if (useLod3 && dSq >= lod2LoSq)
                {
                    mask |= 8u;
                    counts[3]++;
                }
                if (lastLodArr)
                    lastLodArr[i] = primary;
                if (mask != 0u)
                {
                    vis[visCount++] = (TreeVisEntry){i, dSq, mask};
                    h = (h ^ (((unsigned int)i << 4u) | (unsigned int)mask)) * 16777619u;
                }
            }
        }

        const int maxInstCap = (sys->texWidth[a] * sys->texHeight[a]) / 2;
        int totalVis = counts[0] + counts[1] + counts[2] + counts[3];
        if (totalVis > maxInstCap)
        {
            for (int dropLod = 3; dropLod >= 1 && totalVis > maxInstCap; --dropLod)
            {
                if (counts[dropLod] > 0)
                {
                    const int excess = totalVis - maxInstCap;
                    counts[dropLod] = (counts[dropLod] > excess) ? (counts[dropLod] - excess) : 0;
                    totalVis = counts[0] + counts[1] + counts[2] + counts[3];
                }
            }
            if (totalVis > maxInstCap)
            {
                counts[0] = maxInstCap;
                totalVis = maxInstCap;
            }
        }

        sys->lodOffsets[a][0] = 0;
        sys->lodOffsets[a][1] = counts[0];
        sys->lodOffsets[a][2] = counts[0] + counts[1];
        sys->lodOffsets[a][3] = counts[0] + counts[1] + counts[2];
        sys->lodCounts[a][0] = counts[0];
        sys->lodCounts[a][1] = counts[1];
        sys->lodCounts[a][2] = counts[2];
        sys->lodCounts[a][3] = counts[3];

        if (totalVis <= 0)
            continue;

        h = Nature_HashU32(h ^ ((unsigned int)counts[0] * 73856093u) ^
                           ((unsigned int)counts[1] * 19349663u) ^
                           ((unsigned int)counts[2] * 83492791u) ^
                           ((unsigned int)counts[3] * 2654435761u));
        if (h == 0u)
            h = 1u;

        if (h != sys->lastUploadedHash[a])
        {
            // Sort front-to-back once per visibility change so near trunks and
            // canopies establish Z before occluded back groves run discard/shadow shading.
            if (visCount > 1)
                qsort(vis, (size_t)visCount, sizeof(TreeVisEntry), Tree_CmpVisFrontToBack);
            float *restrict dstTex = sys->visibleTexels[a];
            int writeIdx[4] = {
                sys->lodOffsets[a][0], sys->lodOffsets[a][1],
                sys->lodOffsets[a][2], sys->lodOffsets[a][3]};
            const int endIdx[4] = {
                sys->lodOffsets[a][0] + counts[0],
                sys->lodOffsets[a][1] + counts[1],
                sys->lodOffsets[a][2] + counts[2],
                sys->lodOffsets[a][3] + counts[3]};

            int firstDirty = totalVis, lastDirty = -1;
            for (int vi = 0; vi < visCount; vi++)
            {
                const float *src = allSrc + (size_t)vis[vi].index * 8u;
                const unsigned char mask = vis[vi].lodMask;
                if ((mask & 1u) && writeIdx[0] < endIdx[0])
                    Tree_WriteVisible(dstTex, src, writeIdx[0]++, &firstDirty, &lastDirty);
                if ((mask & 2u) && writeIdx[1] < endIdx[1])
                    Tree_WriteVisible(dstTex, src, writeIdx[1]++, &firstDirty, &lastDirty);
                if ((mask & 4u) && writeIdx[2] < endIdx[2])
                    Tree_WriteVisible(dstTex, src, writeIdx[2]++, &firstDirty, &lastDirty);
                if ((mask & 8u) && writeIdx[3] < endIdx[3])
                    Tree_WriteVisible(dstTex, src, writeIdx[3]++, &firstDirty, &lastDirty);
            }

            Nature_UploadAtlasRange(sys->instanceTextures[a], dstTex, 256, firstDirty, lastDirty);
            sys->lastUploadedHash[a] = h;
        }
    }
    if (spatial) spatial->preparedLod2Distance = sys->lod2Distance;
    sys->prepareCached = true;
    sys->preparedCamera = cam;
    sys->preparedDrawDistance = sys->drawDistance;
    sys->preparedLod0Distance = sys->lod0Distance;
    sys->preparedLod1Distance = sys->lod1Distance;
    sys->preparedQuality = quality;
    sys->preparedScreenW = GetScreenWidth();
    sys->preparedScreenH = GetScreenHeight();
    sys->preparedThisFrame = true;
}

static inline void Tree_DrawMeshRangeInstanced(const Mesh *mesh, int indexOffset, int indexCount, int instances)
{
    if (!mesh || instances <= 0 || indexCount <= 0)
        return;
    rlEnableVertexArray(mesh->vaoId);
    if (mesh->indices)
        rlDrawVertexArrayElementsInstanced(indexOffset, indexCount, NULL, instances);
    else if (indexOffset == 0)
        rlDrawVertexArrayInstanced(0, mesh->vertexCount, instances);
    rlDisableVertexArray();
}

static inline void Tree_DrawMeshInstanced(const Mesh *mesh, int count)
{
    if (!mesh || count <= 0)
        return;
    Tree_DrawMeshRangeInstanced(mesh, 0, mesh->indices ? (mesh->triangleCount * 3) : mesh->vertexCount, count);
}

static void Tree_BindPassUniforms(const TreeShaderVars *v, const MapTreeSystem *sys, Matrix mvp,
                                  float time, Vector2 windDirection, float windStrength,
                                  const float lod3Fade[4], bool bindBark, bool bindAtlas,
                                  bool bindClustered, Texture2D atlas)
{
    Nature_BeginInstanceReceiver(v->shader);
    Nature_UpdateShader(v->shader, time, windDirection, windStrength,
                        false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
    IBL_BindSHOnly(v->shader);
    if (bindClustered)
        ClusteredLights_BindUniforms(v->shader);

    const float distSq = sys->drawDistance * sys->drawDistance;
    const float gDry = sys->globalDryness;
    const float gSco = sys->globalScorch;
    if (v->locDrawDistSq >= 0)
        SetShaderValue(v->shader, v->locDrawDistSq, &distSq, SHADER_UNIFORM_FLOAT);
    if (v->locGlobalDryness >= 0)
        SetShaderValue(v->shader, v->locGlobalDryness, &gDry, SHADER_UNIFORM_FLOAT);
    if (v->locGlobalScorch >= 0)
        SetShaderValue(v->shader, v->locGlobalScorch, &gSco, SHADER_UNIFORM_FLOAT);
    if (v->locInstTex >= 0)
    {
        int unit0 = 0;
        SetShaderValue(v->shader, v->locInstTex, &unit0, SHADER_UNIFORM_INT);
    }
    if (bindBark && v->locBarkTex >= 0)
    {
        int unit7 = 7;
        rlActiveTextureSlot(7);
        rlEnableTexture(sys->barkMaterial.id ? sys->barkMaterial.id : rlGetTextureIdDefault());
        SetShaderValue(v->shader, v->locBarkTex, &unit7, SHADER_UNIFORM_INT);
        rlActiveTextureSlot(0);
    }
    if (bindAtlas && v->locAtlasTex >= 0)
    {
        int unit6 = 6;
        rlActiveTextureSlot(6);
        rlEnableTexture(atlas.id ? atlas.id : rlGetTextureIdDefault());
        SetShaderValue(v->shader, v->locAtlasTex, &unit6, SHADER_UNIFORM_INT);
        rlActiveTextureSlot(0);
    }
    if (v->locLod3Fade >= 0)
        SetShaderValue(v->shader, v->locLod3Fade, lod3Fade, SHADER_UNIFORM_VEC4);
    SetShaderValueMatrix(v->shader, v->shader.locs[SHADER_LOC_MATRIX_MVP], mvp);
}

void MapProp_DrawTreeSystem(const MapTreeSystem *sys, float time, Vector2 windDirection, float windStrength)
{
    if (!sys || !sys->ready)
        return;

    bool anyVisible = false;
    for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; ++a)
    {
        if (sys->modelLoaded[a] && (sys->lodCounts[a][0] || sys->lodCounts[a][1] ||
            sys->lodCounts[a][2] || sys->lodCounts[a][3])) { anyVisible = true; break; }
    }
    if (!anyVisible) return;
    Tree_GetShader();
    const bool useLean = !ClusteredLights_IsActive() && !VFXLight_HasActiveOrDebug() &&
                         GfxDebug_GetView() == 0 && GfxDebug_GetShaderFlags() == 0 &&
                         s_treeBarkLeanVars.id != 0 && s_treeLeafLeanVars.id != 0;
    const TreeShaderVars *barkV = useLean ? &s_treeBarkLeanVars : &s_treeBarkVars;
    const TreeShaderVars *leafV = useLean ? &s_treeLeafLeanVars : &s_treeLeafVars;
    const TreeShaderVars *cardV = (useLean && s_treeCardLeanVars.id != 0) ? &s_treeCardLeanVars : &s_treeCardVars;
    if (barkV->id == 0 || leafV->id == 0)
        return;

    const Texture2D atlas = Tree_GetFoliageAtlas();
    const Matrix mvp = MatrixMultiply(MatrixMultiply(rlGetMatrixTransform(), rlGetMatrixModelview()), rlGetMatrixProjection());
    const float globalSnow = MapProp_GetSnow();
    const float eLod0 = (sys->effectiveLod0Dist > 1.0f) ? sys->effectiveLod0Dist : sys->lod0Distance;
    const float eLod1 = (sys->effectiveLod1Dist > 1.0f) ? sys->effectiveLod1Dist : sys->lod1Distance;
    const float eLod2 = (sys->effectiveLod2Dist > 1.0f) ? sys->effectiveLod2Dist : sys->lod2Distance;
    const bool useLod3 = (sys->drawDistance > eLod2 + 14.0f);
    const float lod3Fade[4] = {
        useLod3 ? eLod2 : 0.0f,
        14.0f,
        sys->drawDistance * 0.80f,
        sys->drawDistance
    };

    // Pass 1: Solid opaque bark (LOD0..LOD2, backface culling ON, zero discard -> full Hardware Early-Z/HSR).
    Tree_BindPassUniforms(barkV, sys, mvp, time, windDirection, windStrength, lod3Fade, true, false, !useLean, atlas);
    rlEnableBackfaceCulling();
    float lastSnowAmt = -1.0f;
    for (int lod = 0; lod < 3; lod++)
    {
        for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
        {
            if (!sys->modelLoaded[a] || sys->instanceCounts[a] <= 0 || sys->instanceTextures[a].id == 0)
                continue;
            const int count = sys->lodCounts[a][lod];
            const Mesh *m = &sys->models[a][lod].meshes[0];
            const int totalIdx = m->indices ? (m->triangleCount * 3) : m->vertexCount;
            const int barkIdx = (sys->barkIndexCount[a][lod] > 0 && sys->barkIndexCount[a][lod] <= totalIdx)
                                    ? sys->barkIndexCount[a][lod] : 0;
            if (count <= 0 || barkIdx <= 0)
                continue;

            const float nearDist = Tree_HasGeometricFoliage(a) && sys->effectiveLeafLod0Dist > 0.0f
                                      ? sys->effectiveLeafLod0Dist : fminf(eLod0, eLod1 - 8.0f);
            const float snowAmt = (sys->snowCoverage >= 0.0f)
                                      ? sys->snowCoverage
                                      : (Tree_IsSnowArchetype(a) ? fmaxf(0.70f, globalSnow) : (globalSnow * 0.55f));
            if (barkV->locSnowAmount >= 0 && snowAmt != lastSnowAmt)
            {
                SetShaderValue(barkV->shader, barkV->locSnowAmount, &snowAmt, SHADER_UNIFORM_FLOAT);
                lastSnowAmt = snowAmt;
            }
            rlActiveTextureSlot(0);
            rlEnableTexture(sys->instanceTextures[a].id);
            const int offset = sys->lodOffsets[a][lod];
            if (barkV->locBaseOffset >= 0)
                SetShaderValue(barkV->shader, barkV->locBaseOffset, &offset, SHADER_UNIFORM_INT);
            if (barkV->locLodFade >= 0)
            {
                float lodFade[4] = {nearDist, eLod1, 3.0f, (float)lod};
                SetShaderValue(barkV->shader, barkV->locLodFade, lodFade, SHADER_UNIFORM_VEC4);
            }
            Tree_DrawMeshRangeInstanced(m, 0, barkIdx, count);
        }
    }
    if (barkV->locBarkTex >= 0)
    {
        rlActiveTextureSlot(7);
        rlDisableTexture();
    }
    rlActiveTextureSlot(0);
    Nature_EndWindReceiverShader();

    // Pass 2: Cutout foliage (LOD0..LOD2, backface culling OFF, zero bark texture/surface ALU).
    Tree_BindPassUniforms(leafV, sys, mvp, time, windDirection, windStrength, lod3Fade, false, true, !useLean, atlas);
    rlDisableBackfaceCulling();
    lastSnowAmt = -1.0f;
    for (int lod = 0; lod < 3; lod++)
    {
        for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
        {
            if (!sys->modelLoaded[a] || sys->instanceCounts[a] <= 0 || sys->instanceTextures[a].id == 0)
                continue;
            const int count = sys->lodCounts[a][lod];
            const Mesh *m = &sys->models[a][lod].meshes[0];
            const int totalIdx = m->indices ? (m->triangleCount * 3) : m->vertexCount;
            const int barkIdx = (sys->barkIndexCount[a][lod] > 0 && sys->barkIndexCount[a][lod] <= totalIdx)
                                    ? sys->barkIndexCount[a][lod] : 0;
            const int folIdx = totalIdx - barkIdx;
            if (count <= 0 || folIdx <= 0)
                continue;

            const float nearDist = Tree_HasGeometricFoliage(a) && sys->effectiveLeafLod0Dist > 0.0f
                                      ? sys->effectiveLeafLod0Dist : fminf(eLod0, eLod1 - 8.0f);
            const float snowAmt = (sys->snowCoverage >= 0.0f)
                                      ? sys->snowCoverage
                                      : (Tree_IsSnowArchetype(a) ? fmaxf(0.70f, globalSnow) : (globalSnow * 0.55f));
            if (leafV->locSnowAmount >= 0 && snowAmt != lastSnowAmt)
            {
                SetShaderValue(leafV->shader, leafV->locSnowAmount, &snowAmt, SHADER_UNIFORM_FLOAT);
                lastSnowAmt = snowAmt;
            }
            rlActiveTextureSlot(0);
            rlEnableTexture(sys->instanceTextures[a].id);
            const int offset = sys->lodOffsets[a][lod];
            if (leafV->locBaseOffset >= 0)
                SetShaderValue(leafV->shader, leafV->locBaseOffset, &offset, SHADER_UNIFORM_INT);
            if (leafV->locLodFade >= 0)
            {
                float lodFade[4] = {nearDist, eLod1, 3.0f, (float)lod};
                SetShaderValue(leafV->shader, leafV->locLodFade, lodFade, SHADER_UNIFORM_VEC4);
            }
            Tree_DrawMeshRangeInstanced(m, barkIdx, folIdx, count);
        }
    }
    Nature_EndWindReceiverShader();

    // Pass 3: Ultra-light LOD3 impostor cards (skips noise, bark relief, shadow PCF, SSS, SpecAA, clustered lights).
    if (useLod3 && cardV->id)
    {
        bool boundCard = false;
        for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
        {
            if (!sys->modelLoaded[a] || sys->instanceCounts[a] <= 0 || sys->instanceTextures[a].id == 0)
                continue;
            const int count = sys->lodCounts[a][3];
            if (count <= 0)
                continue;
            if (!boundCard)
            {
                Tree_BindPassUniforms(cardV, sys, mvp, time, windDirection, windStrength, lod3Fade, false, true, !useLean, atlas);
                rlDisableBackfaceCulling();
                boundCard = true;
            }
            const float nearDist = Tree_HasGeometricFoliage(a) && sys->effectiveLeafLod0Dist > 0.0f
                                      ? sys->effectiveLeafLod0Dist : fminf(eLod0, eLod1 - 8.0f);
            rlActiveTextureSlot(0);
            rlEnableTexture(sys->instanceTextures[a].id);
            const int offset = sys->lodOffsets[a][3];
            if (cardV->locBaseOffset >= 0)
                SetShaderValue(cardV->shader, cardV->locBaseOffset, &offset, SHADER_UNIFORM_INT);
            if (cardV->locLodFade >= 0)
            {
                float lodFade[4] = {nearDist, eLod1, 3.0f, 3.0f};
                SetShaderValue(cardV->shader, cardV->locLodFade, lodFade, SHADER_UNIFORM_VEC4);
            }
            Tree_DrawMeshInstanced(&sys->models[a][3].meshes[0], count);
        }
        if (boundCard)
            Nature_EndWindReceiverShader();
    }

    if (leafV->locAtlasTex >= 0 || (useLod3 && cardV->id && cardV->locAtlasTex >= 0))
    {
        rlActiveTextureSlot(6);
        rlDisableTexture();
    }
    rlActiveTextureSlot(0);
    rlDisableTexture();
    rlEnableBackfaceCulling();

    bool hasLod0Trees = false;
    for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; ++a)
    {
        if (sys->modelLoaded[a] && sys->instanceCounts[a] > 0 && sys->lodCounts[a][0] > 0)
        {
            hasLod0Trees = true;
            break;
        }
    }
    if (hasLod0Trees && s_velTreeCount < TREE_VEL_MAX_SYSTEMS)
    {
        float prevTime = Nature_ResolveVelPrevTime(sys, time);
        s_velTreeQueue[s_velTreeCount++] = (TreeVelEntry){
            .sys = sys,
            .time = time,
            .prevTime = prevTime,
            .windDirection = windDirection,
            .windStrength = windStrength
        };
    }
}

static void Tree_DrawDynamicVelocityPass(Matrix currViewProjNoJitter, Matrix prevViewProjNoJitter)
{
    if (s_velTreeCount <= 0)
        return;
    Shader sh = Tree_GetVelShader();
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault() || !sh.locs)
        return;

    const Texture2D atlas = Tree_GetFoliageAtlas();
    const bool atlasBound = (s_treeVelLocAtlasTex >= 0);
    const Matrix mvp = MatrixMultiply(MatrixMultiply(rlGetMatrixTransform(), rlGetMatrixModelview()), rlGetMatrixProjection());

    Nature_BeginInstanceReceiver(sh);
    if (s_treeVelLocCurrVP >= 0)
        SetShaderValueMatrix(sh, s_treeVelLocCurrVP, currViewProjNoJitter);
    if (s_treeVelLocPrevVP >= 0)
        SetShaderValueMatrix(sh, s_treeVelLocPrevVP, prevViewProjNoJitter);
    SetShaderValueMatrix(sh, sh.locs[SHADER_LOC_MATRIX_MVP], mvp);
    if (s_treeVelLocInstTex >= 0)
    {
        int unit0 = 0;
        SetShaderValue(sh, s_treeVelLocInstTex, &unit0, SHADER_UNIFORM_INT);
    }
    if (atlasBound)
    {
        int unit6 = 6;
        rlActiveTextureSlot(6);
        rlEnableTexture(atlas.id ? atlas.id : rlGetTextureIdDefault());
        SetShaderValue(sh, s_treeVelLocAtlasTex, &unit6, SHADER_UNIFORM_INT);
        rlActiveTextureSlot(0);
    }
    rlDisableBackfaceCulling();

    for (int i = 0; i < s_velTreeCount; ++i)
    {
        const TreeVelEntry *e = &s_velTreeQueue[i];
        const MapTreeSystem *sys = e->sys;
        if (!sys || !sys->ready)
            continue;

        Nature_UpdateShader(sh, e->time, e->windDirection, e->windStrength,
                            false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
        if (s_treeVelLocPrevTime >= 0)
            SetShaderValue(sh, s_treeVelLocPrevTime, &e->prevTime, SHADER_UNIFORM_FLOAT);

        const float eLod0 = (sys->effectiveLod0Dist > 1.0f) ? sys->effectiveLod0Dist : sys->lod0Distance;
        const float eLod1 = (sys->effectiveLod1Dist > 1.0f) ? sys->effectiveLod1Dist : sys->lod1Distance;
        const float velDist = fminf(sys->drawDistance, fmaxf(eLod1 + 8.0f, 80.0f));
        const float distSq = velDist * velDist;
        const float gDry = sys->globalDryness;
        const float gSco = sys->globalScorch;
        if (s_treeVelLocDrawDistSq >= 0)
            SetShaderValue(sh, s_treeVelLocDrawDistSq, &distSq, SHADER_UNIFORM_FLOAT);
        if (s_treeVelLocGlobalDryness >= 0)
            SetShaderValue(sh, s_treeVelLocGlobalDryness, &gDry, SHADER_UNIFORM_FLOAT);
        if (s_treeVelLocGlobalScorch >= 0)
            SetShaderValue(sh, s_treeVelLocGlobalScorch, &gSco, SHADER_UNIFORM_FLOAT);

        // Only near hero LOD 0 trees exhibit multi-pixel branch/leaf wind sway;
        // mid/far LOD 1 trees have sub-pixel sway handled by TAA camera reprojection + YCoCg clamp.
        const int lod = 0;
        {
            for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; ++a)
            {
                if (!sys->modelLoaded[a] || sys->instanceCounts[a] <= 0 || sys->instanceTextures[a].id == 0)
                    continue;
                const int count = sys->lodCounts[a][lod];
                if (count <= 0)
                    continue;
                const float nearDist = Tree_HasGeometricFoliage(a) && sys->effectiveLeafLod0Dist > 0.0f
                                           ? sys->effectiveLeafLod0Dist : fminf(eLod0, eLod1 - 8.0f);
                rlActiveTextureSlot(0);
                rlEnableTexture(sys->instanceTextures[a].id);
                const int offset = sys->lodOffsets[a][lod];
                if (s_treeVelLocBaseOffset >= 0)
                    SetShaderValue(sh, s_treeVelLocBaseOffset, &offset, SHADER_UNIFORM_INT);
                if (s_treeVelLocLodFade >= 0)
                {
                    float lodFade[4] = {nearDist, eLod1, 3.0f, (float)lod};
                    SetShaderValue(sh, s_treeVelLocLodFade, lodFade, SHADER_UNIFORM_VEC4);
                }
                Tree_DrawMeshInstanced(&sys->models[a][lod].meshes[0], count);
            }
        }
    }

    if (atlasBound)
    {
        rlActiveTextureSlot(6);
        rlDisableTexture();
    }
    rlActiveTextureSlot(0);
    rlDisableTexture();
    rlEnableBackfaceCulling();
    Nature_EndWindReceiverShader();
}

static int Tree_ClassifyCaster(const float *src, const NatureCasterMeshBounds bounds[2],
                               const MapPropViewFrustum *frustum, Vector3 eye, float lodDistanceSq,
                               float maxBend, float seismicAmplitude, float flutterPad)
{
    const Vector3 root = {src[0], src[1], src[2]};
    const int lod = Vector3DistanceSqr(root, eye) <= lodDistanceSq ? 1 : 2;
    const NatureCasterMeshBounds meshBounds = bounds[lod - 1];
    const float minY = meshBounds.minY * src[5];
    const float maxY = meshBounds.maxY * src[5];
    // Keep in step with tree_shadow_instanced.vs. Seismic tilt is clamped
    // per world axis, whereas wind deflection is bounded by vector length.
    const float tiltPad = (seismicAmplitude > 0.0f) ? 0.45f * 0.65f *
                                                   fmaxf(fabsf(minY), fabsf(maxY)) : 0.0f;
    const float radius = meshBounds.radiusXZ * src[4] + 0.4f * maxBend + tiltPad + flutterPad;
    const float bottom = minY - (0.14f * src[5] + 0.06f * maxBend * maxBend + 0.12f * seismicAmplitude);
    const float top = maxY + 1.92f * seismicAmplitude; // Sum of the three seismic crest bounds.
    const float halfTop = top * 0.5f;
    const float halfBottom = bottom * 0.5f;
    const Vector3 center = {root.x, root.y + halfBottom + halfTop, root.z};
    const Vector3 extent = {radius + 0.01f, halfTop - halfBottom + 0.01f, radius + 0.01f};
    return MapProp_FrustumCullsAABB(frustum, center, extent) ? 0 : lod;
}

void MapProp_DrawTreeSystemShadowCasters(const MapTreeSystem *sys, Shader depthShader,
                                         float time, Vector2 windDirection, float windStrength)
{
    (void)depthShader;
    if (!sys || !sys->ready || GfxQuality_Get() < GFX_HIGH)
        return;

    Tree_RefreshShadowShaders();
    Shader shBark = s_treeShadowBarkShader;
    Shader shLeaf = s_treeShadowLeafShader;
    if (!shLeaf.locs || shLeaf.id == 0 || shLeaf.id == rlGetShaderIdDefault())
        return;
    const bool useSplitBark = (shBark.id != 0 && shBark.locs && shBark.id != rlGetShaderIdDefault());

    const float gDry = sys->globalDryness;
    const float gSco = sys->globalScorch;
    const Texture2D atlas = Tree_GetFoliageAtlas();
    const bool atlasBound = (s_treeShadowLeafLocAtlasTex >= 0);
    const Matrix mvp = EnvShadow_GetActiveLightVP();
    const TreeShadowState *shadow = sys->shadowState;
    const MapPropViewFrustum frustum = Nature_CasterFrustum(mvp);
    const float seismicAmplitude = Nature_CasterSeismicAmplitude();
    const float maxBend = 0.90f + fabsf(s_natureWindImpactStrength);
    // Bound horizontal oscillation terms at full leaf compliance + 0.28m per-instance crown flex.
    const float bladeFlutterPad = fminf(maxBend * 0.35f, 0.24f) * (0.32f + 0.20f) * 1.414214f + 0.28f;
    const float lodDistance = sys->preparedThisFrame ? sys->effectiveLod1Dist : sys->lod1Distance;
    const float lodDistanceSq = lodDistance * lodDistance;
    NatureCasterCounters counters = {0};
    unsigned int candidates = 0, blockRejected = 0;

    // Two-pass shadow casters: solid bark (no discard, no atlas, culling ON) then cutout foliage.
    for (int pass = useSplitBark ? 0 : 1; pass < 2; ++pass)
    {
        const bool barkPass = (pass == 0);
        Shader sh = barkPass ? shBark : shLeaf;
        const int locInst = barkPass ? s_treeShadowBarkLocInstTex : s_treeShadowLeafLocInstTex;
        const int locBase = barkPass ? s_treeShadowBarkLocBaseOffset : s_treeShadowLeafLocBaseOffset;
        const int locDry = barkPass ? s_treeShadowBarkLocGlobalDryness : s_treeShadowLeafLocGlobalDryness;
        const int locSco = barkPass ? s_treeShadowBarkLocGlobalScorch : s_treeShadowLeafLocGlobalScorch;

        Nature_BeginInstanceReceiver(sh);
        Nature_UpdateShadowShader(sh, time, windDirection, windStrength,
                                  false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
        if (barkPass) rlEnableBackfaceCulling();
        else rlDisableBackfaceCulling();

        if (locDry >= 0) SetShaderValue(sh, locDry, &gDry, SHADER_UNIFORM_FLOAT);
        if (locSco >= 0) SetShaderValue(sh, locSco, &gSco, SHADER_UNIFORM_FLOAT);
        if (locInst >= 0)
        {
            int unit0 = 0;
            SetShaderValue(sh, locInst, &unit0, SHADER_UNIFORM_INT);
        }
        if (!barkPass && atlasBound)
        {
            int unit6 = 6;
            rlActiveTextureSlot(6);
            rlEnableTexture(atlas.id ? atlas.id : rlGetTextureIdDefault());
            SetShaderValue(sh, s_treeShadowLeafLocAtlasTex, &unit6, SHADER_UNIFORM_INT);
            rlActiveTextureSlot(0);
        }
        SetShaderValueMatrix(sh, sh.locs[SHADER_LOC_MATRIX_MVP], mvp);

        for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
        {
            if (!sys->modelLoaded[a] || sys->instanceCounts[a] <= 0 || sys->instanceTextures[a].id == 0)
                continue;
            if (shadow && shadow->textures[a].id != 0 && locBase >= 0)
            {
                rlActiveTextureSlot(0);
                rlEnableTexture(shadow->textures[a].id);
                const float flutterPad = (Tree_HasGeometricFoliage(a) ? bladeFlutterPad : 0.28f);
                const int count = sys->instanceCounts[a];
                // Both split passes have identical bounds. Only replay this capture's
                // classifications if bark used the same light-space instance list.
                unsigned char *lods = shadow->casterLods[a];
                const bool reuse = !barkPass && useSplitBark && s_treeShadowBarkLocBaseOffset >= 0 && lods;
                if (pass == (useSplitBark ? 0 : 1))
                    candidates += (unsigned int)count;
                int first = 0;
                int runLod = 0;
                int step;
                for (int i = 0; i <= count; i += step)
                {
                    const bool skip = i < count && (reuse ? lods[i] == 255 :
                        (shadow->blocks[a] && i % TREE_SHADOW_BLOCK_SIZE == 0 &&
                         Tree_CasterBlockCulled(&frustum, shadow->blocks[a][i / TREE_SHADOW_BLOCK_SIZE],
                                                maxBend, seismicAmplitude, flutterPad)));
                    step = skip ? TREE_SHADOW_BLOCK_SIZE : 1;
                    if (skip && pass == (useSplitBark ? 0 : 1))
                        blockRejected += (unsigned int)(count - i < step ? count - i : step);
                    const int lod = i < count && !skip ? (reuse ? lods[i] : Tree_ClassifyCaster(sys->allTexels[a] + (size_t)i * 8u,
                        shadow->meshBounds[a], &frustum, camera.position, lodDistanceSq,
                        maxBend, seismicAmplitude, flutterPad)) : 0;
                    if (barkPass && lods && i < count)
                        lods[i] = skip ? 255 : (unsigned char)lod;
                    if (lod == runLod)
                        continue;
                    if (runLod != 0)
                    {
                        const Mesh *m = &sys->models[a][runLod].meshes[0];
                        const int totalIdx = m->indices ? (m->triangleCount * 3) : m->vertexCount;
                        const int barkIdx = (useSplitBark && sys->barkIndexCount[a][runLod] > 0 && sys->barkIndexCount[a][runLod] <= totalIdx)
                                                ? sys->barkIndexCount[a][runLod] : 0;
                        const int off = barkPass ? 0 : barkIdx;
                        const int cnt = barkPass ? barkIdx : (totalIdx - barkIdx);
                        if (cnt > 0)
                        {
                            SetShaderValue(sh, locBase, &first, SHADER_UNIFORM_INT);
                            Tree_DrawMeshRangeInstanced(m, off, cnt, i - first);
                            if (pass == 1) counters.lightSpace += (unsigned int)(i - first);
                            counters.draws++;
                        }
                    }
                    first = i;
                    runLod = lod;
                }
                continue;
            }
            const int nearMidCount = sys->lodCounts[a][0] + sys->lodCounts[a][1];
            const int farCount = sys->lodCounts[a][2];
            if (nearMidCount + farCount <= 0)
                continue;
            rlActiveTextureSlot(0);
            rlEnableTexture(sys->instanceTextures[a].id);
            for (int r = 0; r < 2; ++r)
            {
                const int lod = r == 0 ? 1 : 2;
                const int cntInst = r == 0 ? nearMidCount : farCount;
                if (cntInst <= 0) continue;
                const Mesh *m = &sys->models[a][lod].meshes[0];
                const int totalIdx = m->indices ? (m->triangleCount * 3) : m->vertexCount;
                const int barkIdx = (useSplitBark && sys->barkIndexCount[a][lod] > 0 && sys->barkIndexCount[a][lod] <= totalIdx)
                                        ? sys->barkIndexCount[a][lod] : 0;
                const int off = barkPass ? 0 : barkIdx;
                const int cnt = barkPass ? barkIdx : (totalIdx - barkIdx);
                if (cnt > 0)
                {
                    int offset = r == 0 ? 0 : sys->lodOffsets[a][2];
                    if (locBase >= 0) SetShaderValue(sh, locBase, &offset, SHADER_UNIFORM_INT);
                    Tree_DrawMeshRangeInstanced(m, off, cnt, cntInst);
                    if (pass == 1) counters.fallback += (unsigned int)cntInst;
                    counters.draws++;
                }
            }
        }
        Nature_EndWindReceiverShader();
    }

    if (Nature_ShouldTraceCasters())
    {
        Nature_TraceCasters("tree", counters);
        TraceLog(LOG_INFO, "TREE_SHADOW: candidates=%u block_rejected=%u individual_tests=%u",
                 candidates, blockRejected, candidates - blockRejected);
    }

    if (atlasBound)
    {
        rlActiveTextureSlot(6);
        rlDisableTexture();
    }
    rlActiveTextureSlot(0);
    rlDisableTexture();
    rlEnableBackfaceCulling();
}

Vector3 MapProp_ResolveTreeSystemCollision(const MapTreeSystem *sys, Vector3 pos, float radius)
{
    if (!sys || !sys->ready || !sys->placements || sys->totalPlacements <= 0)
        return pos;
    const MapTreePlacement *restrict items = sys->placements;
    const int total = sys->totalPlacements;
    for (int i = 0; i < total; i++)
    {
        const MapTreePlacement *p = &items[i];
        const float sxz = (p->scaleXZ > 0.1f) ? p->scaleXZ : 1.0f;
        float trunkR = 0.48f * sxz;
        if (p->archetype == MAP_TREE_BANYAN) trunkR = 1.12f * sxz;
        if (p->archetype == MAP_TREE_GUAVA || p->archetype == MAP_TREE_BAMBOO) trunkR = 0.45f * sxz;
        if (p->archetype == MAP_TREE_MEADOW_BIRCH || p->archetype == MAP_TREE_FROSTED_BIRCH) trunkR = 0.30f * sxz;
        const float minDist = trunkR + radius;
        const float dx = pos.x - p->position.x;
        const float dz = pos.z - p->position.z;
        if (fabsf(dx) >= minDist || fabsf(dz) >= minDist)
            continue;
        const float dSq = dx * dx + dz * dz;
        if (dSq < minDist * minDist)
        {
            if (dSq > 1e-6f)
            {
                const float d = sqrtf(dSq);
                const float push = (minDist - d) / d;
                pos.x += dx * push;
                pos.z += dz * push;
            }
            else
            {
                pos.x += minDist;
            }
        }
    }
    return pos;
}

static InfluenceIndex s_treeInfluence;

static float Tree_CanopyRadius(const MapTreePlacement *tree)
{
    const float radius = tree->archetype == MAP_TREE_BANYAN ? 5.8f : 3.2f;
    return radius * ((tree->scaleXZ > 0.1f) ? tree->scaleXZ : 1.0f);
}

static bool Tree_InfluenceBounds(const void *source, int id, InfluenceBounds *bounds)
{
    const MapTreePlacement *tree = (const MapTreePlacement *)source + id;
    const double reach = nextafterf(Tree_CanopyRadius(tree) * 1.48f, INFINITY);
    *bounds = (InfluenceBounds){
        tree->position.x - reach, tree->position.z - reach,
        tree->position.x + reach, tree->position.z + reach
    };
    return true;
}

bool MapFlora_BeginTreeInfluenceIndex(const MapTreePlacement *trees, int count)
{
    int side = 8;
    while (side < 128 && side * side < count) side *= 2;
    return Influence_Build(&s_treeInfluence, trees, count, side, NULL,
                           Tree_InfluenceBounds, 1048576u);
}

void MapFlora_EndTreeInfluenceIndex(void)
{
    Influence_Clear(&s_treeInfluence);
}

void MapFlora_EvaluateTreeUnderstorey(float x, float z,
                                      const MapTreePlacement *trees, int treeCount,
                                      float *outGrassDensityScale, float *outGrassHeightScale,
                                      float *outShrubBoost)
{
    float dens = 1.0f;
    float hScale = 1.0f;
    float shrubBoost = 1.0f;
    if (trees && treeCount > 0 && isfinite(x) && isfinite(z))
    {
        int candidateCount;
        const int *ids = Influence_Query(&s_treeInfluence, trees, treeCount, x, z,
                                         false, &candidateCount);
        for (int i = 0; i < candidateCount; i++)
        {
            const MapTreePlacement *t = &trees[ids ? ids[i] : i];
            const float canopyR = Tree_CanopyRadius(t);
            const float outerR = canopyR * 1.48f;
            const float dx = x - t->position.x;
            if (fabsf(dx) >= outerR)
                continue;
            const float dz = z - t->position.z;
            if (fabsf(dz) >= outerR)
                continue;
            const float dSq = dx * dx + dz * dz;
            if (dSq >= outerR * outerR)
                continue;
            const float d = sqrtf(dSq);
            const float rn = d / fmaxf(canopyR, 0.5f);
            const float collar = MapMath_SmoothStep01(0.10f, 0.34f, rn);
            const float shade = 1.0f - MapMath_SmoothStep01(0.30f, 1.12f, rn);
            const float dry = fminf(1.0f, fmaxf(0.0f, t->dryness));
            dens = fminf(dens, collar * (1.0f - (0.55f - 0.29f * dry) * shade));
            hScale = fminf(hScale, (0.64f + 0.36f * collar) * (1.0f - 0.38f * shade));
            const float edge = MapMath_SmoothStep01(0.70f, 1.08f, rn) *
                               (1.0f - MapMath_SmoothStep01(1.08f, 1.45f, rn));
            shrubBoost = fmaxf(shrubBoost, 1.0f + 2.2f * edge);
        }
    }
    if (outGrassDensityScale)
        *outGrassDensityScale = dens;
    if (outGrassHeightScale)
        *outGrassHeightScale = hScale;
    if (outShrubBoost)
        *outShrubBoost = shrubBoost;
}

void MapProp_UnloadTreeSystem(MapTreeSystem *sys)
{
    if (!sys || !sys->ready)
        return;
    Nature_ForgetVelTime(sys);
    int kept = 0;
    for (int i = 0; i < s_velTreeCount; ++i)
        if (s_velTreeQueue[i].sys != sys)
            s_velTreeQueue[kept++] = s_velTreeQueue[i];
    s_velTreeCount = kept;
    TreeShadowState *shadow = sys->shadowState;
    for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
    {
        if (shadow && shadow->textures[a].id != 0)
            UnloadTexture(shadow->textures[a]);
        if (shadow && shadow->blocks[a])
            MemFree(shadow->blocks[a]);
        if (shadow && shadow->casterLods[a])
            MemFree(shadow->casterLods[a]);
        if (sys->modelLoaded[a])
        {
            for (int lod = 0; lod < 4; lod++)
            {
                UnloadModel(sys->models[a][lod]);
                sys->models[a][lod] = (Model){0};
            }
            sys->modelLoaded[a] = false;
        }
        if (sys->instanceTextures[a].id != 0)
        {
            UnloadTexture(sys->instanceTextures[a]);
            sys->instanceTextures[a] = (Texture2D){0};
        }
        if (sys->allTexels[a])
        {
            MemFree(sys->allTexels[a]);
            sys->allTexels[a] = NULL;
        }
        if (sys->visibleTexels[a])
        {
            MemFree(sys->visibleTexels[a]);
            sys->visibleTexels[a] = NULL;
        }
        if (sys->lastLod[a])
        {
            MemFree(sys->lastLod[a]);
            sys->lastLod[a] = NULL;
        }
        sys->barkIndexCount[a][0] = sys->barkIndexCount[a][1] = sys->barkIndexCount[a][2] = sys->barkIndexCount[a][3] = 0;
        sys->instanceCounts[a] = 0;
        sys->lodOffsets[a][0] = sys->lodOffsets[a][1] = sys->lodOffsets[a][2] = sys->lodOffsets[a][3] = 0;
        sys->lodCounts[a][0] = sys->lodCounts[a][1] = sys->lodCounts[a][2] = sys->lodCounts[a][3] = 0;
        sys->lastUploadedHash[a] = 0u;
    }
    if (sys->spatialTiles)
    {
        Tree_FreeSpatialState((TreeSpatialState *)sys->spatialTiles);
        sys->spatialTiles = NULL;
    }
    if (sys->placements)
    {
        MemFree(sys->placements);
        sys->placements = NULL;
    }
    sys->totalPlacements = 0;
    if (shadow)
        MemFree(shadow);
    sys->shadowState = NULL;
    sys->preparedThisFrame = false;
    sys->ready = false;
}

// =========================================================================
// SHARED SPECIES (Bamboo groves, banyan and guava trees)
// =========================================================================
static float Tree_UnitHash(uint32_t value)
{
    return (float)(Nature_HashU32(value) & 0xffffu) / 65535.0f;
}

int MapFlora_AppendBambooGrove(MapTreePlacement *out, int capacity, Vector2 center, uint32_t groveSeed,
                               bool (*sampleGround)(float x, float z, Vector3 *ground))
{
    if (!out || !sampleGround) return 0;
    int count = 0;
    for (int stem = 0; stem < 3 && count < capacity; ++stem) {
        const uint32_t seed = groveSeed + (uint32_t)stem * 19u;
        const float x = center.x + 1.8f * (Tree_UnitHash(seed + 73u) - 0.5f);
        const float z = center.y + 1.8f * (Tree_UnitHash(seed + 26u) - 0.5f);
        Vector3 ground;
        if (!sampleGround(x, z, &ground)) continue;
        out[count++] = (MapTreePlacement){
            .position = ground,
            .scaleXZ = 0.70f + 0.23f * Tree_UnitHash(seed + 87u),
            .scaleY = 0.84f + 0.36f * Tree_UnitHash(seed + 139u),
            .rotationDeg = 360.0f * Tree_UnitHash(seed),
            .phase = Tree_UnitHash(seed + 805u),
            .canopyTint = {191, 222, 157, 255},
            .archetype = MAP_TREE_BAMBOO,
        };
    }
    return count;
}

// Insert arc samples at the woody joints. The smoothed sweep passes through
// the original endpoints, so planted roots keep their terrain contacts.
static void Landmark_Wood(TreeMeshBuilder *tree, const Vector3 *path, const float *radii,
                          int count, int sides, Color base, Color end, int order, float flare)
{
    if (count < 3 || count > 13) return;
    if (tree->distant) {
        Tree_SweepBranchSpline(tree, path, radii, count, sides / 2, base, end, 1, 1, 0, 1,
                               order, flare, order ? 5 : 7, true);
        return;
    }
    Vector3 pts[24];
    float widths[24];
    int n = 0;
    pts[n] = path[0];
    widths[n++] = radii[0];
    for (int i = 1; i + 1 < count; ++i) {
        const Vector3 a = Vector3Lerp(path[i], path[i - 1], 0.39f);
        const Vector3 b = Vector3Lerp(path[i], path[i + 1], 0.39f);
        pts[n] = a;
        widths[n++] = radii[i] * 0.61f + radii[i - 1] * 0.39f;
        pts[n] = Tree_EvalQuadBezier(a, path[i], b, 0.5f);
        widths[n++] = radii[i];
    }
    pts[n] = path[count - 1];
    widths[n++] = radii[count - 1];
    Tree_SweepBranchSpline(tree, pts, widths, n, sides, base, end, 1, 1, 0, 1,
                           order, flare, order ? 5 : 7, true);
}

// Blades share the midrib and blend 62% toward the outward crown-lobe dome normal
// so the whole canopy shades as sculpted 3D sunlit foliage pillows rather than
// chaotic faceted confetti. Exposed outer tips add shoulder curvature.
static void Landmark_Leaf(TreeMeshBuilder *tree, Vector3 crownCenter, Vector3 base, Vector3 dir, Vector3 up,
                          float length, float width, Color root, Color tip, bool exposed)
{
    const Vector3 across = Vector3Normalize(Vector3CrossProduct(up, dir));
    const Vector3 nRaw = Vector3CrossProduct(dir, across);
    const Vector3 axis = Vector3Scale(dir, length);
    const Vector3 end = Vector3Add(base, Vector3Subtract(axis, Vector3Scale(nRaw, length * 0.19f)));
    const Vector3 midLeaf = Vector3Scale(Vector3Add(base, end), 0.5f);
    Vector3 dome = Vector3Subtract(midLeaf, crownCenter);
    dome.y += 0.35f;
    const float domeSq = Vector3LengthSqr(dome);
    const Vector3 nDome = (domeSq > 1e-6f) ? Vector3Scale(dome, 1.0f / sqrtf(domeSq)) : (Vector3){0.0f, 1.0f, 0.0f};
    const Vector3 nFlat = (nRaw.y < 0.0f) ? Vector3Scale(nRaw, -1.0f) : nRaw;
    // Keep 72% real individual leaf normal so adjacent blades show crisp sunlit/shaded contrast.
    const Vector3 n = Vector3Normalize(Vector3Lerp(nFlat, nDome, 0.28f));
    const Vector3 tipN = Vector3Normalize(Vector3Lerp(Vector3Normalize(Vector3Add(nFlat, Vector3Scale(dir, 0.43f))), nDome, 0.28f));
    const Vector2 uv0 = {0.5f, 0.0f}, uv1 = {0.5f, 1.0f};
    for (int i = -1; i <= 1; i += 2) {
        const Vector3 side = Vector3Scale(across, (float)i);
        const Vector3 edge = Vector3Add(Vector3Scale(side, width), Vector3Scale(nRaw, -width * 0.30f));
        if (tree->distant) {
            // Keep every leaf, matching the projected area of the two shoulders.
            const Vector3 p = Vector3Add(base, Vector3Add(Vector3Scale(axis, 0.43f), Vector3Scale(edge, 0.57f)));
            const Vector2 uv = {0.50f + 0.49f * i, 0.43f};
            const Color middle = Tree_LerpColor(root, tip, 0.43f);
            if (i > 0)
                TreeBuilder_PushTri(tree, base,n,uv0,root, end,tipN,uv1,tip, p,n,uv,middle);
            else
                TreeBuilder_PushTri(tree, base,n,uv0,root, p,n,uv,middle, end,tipN,uv1,tip);
            continue;
        }
        Vector3 prev = end, prevN = tipN;
        Vector2 prevUV = uv1;
        Color prevColor = tip;
        for (int j = exposed ? 2 : 1; j >= 0; --j) {
            const float t = exposed ? 0.22f + 0.25f * j : 0.28f + 0.36f * j;
            const float span = exposed ? (j == 1 ? 0.50f : (j == 2 ? 0.33f : 0.39f)) : 0.43f;
            const Vector3 center = Vector3Add(base, Vector3Scale(axis, t));
            const Vector3 p = Vector3Add(center, Vector3Subtract(Vector3Scale(edge, span),
                                                                 Vector3Scale(nRaw, length * 0.19f * t * t)));
            const Vector3 localN = Vector3Normalize(Vector3Add(Vector3Add(nFlat, Vector3Scale(side, 0.52f)),
                                                                Vector3Scale(dir, 0.38f * t)));
            const Vector3 normal = Vector3Normalize(Vector3Lerp(localN, nDome, 0.28f));
            const Vector2 uv = {0.50f + span * i, t};
            const Color color = Tree_LerpColor(root, tip, t);
            if (i > 0)
                TreeBuilder_PushTri(tree, base,n,uv0,root, prev,prevN,prevUV,prevColor, p,normal,uv,color);
            else
                TreeBuilder_PushTri(tree, base,n,uv0,root, p,normal,uv,color, prev,prevN,prevUV,prevColor);
            prev = p;
            prevN = normal;
            prevUV = uv;
            prevColor = color;
        }
    }
}

static void Landmark_Crown(TreeMeshBuilder *tree, Vector3 center, float radius, int shoots,
                           float length, Color dark, Color light, uint32_t seed)
{
    const Color twig = Tree_LerpColor((Color){92, 66, 40, 255}, dark, 0.42f);
    const float phase = 2 * PI * Tree_UnitHash(seed);
    for (int i = 0; i < shoots; ++i) {
        const uint32_t h = seed + 197u * (uint32_t)i;
        const float angle = 2.3999632f * i + phase + 0.46f * Tree_UnitHash(h);
        const Vector3 out = {cosf(angle), 0, sinf(angle)};
        const Vector3 across = {-out.z, 0, out.x};
        const float level = 2.0f * ((float)i + Tree_UnitHash(h + 1u)) / shoots - 1.0f;
        const float span = radius * (0.76f + 0.30f * Tree_UnitHash(h + 2u)) * sqrtf(1.0f - level * level);
        const Vector3 bowDir = out;
        // Group shoots into 3 organically offset sub-tufts so twigs never radiate from one bicycle-wheel hub.
        const int tuft = i % 3;
        const float tuftAng = phase + (float)tuft * 2.094395f;
        const Vector3 shootOrigin = {
            center.x + cosf(tuftAng) * radius * (0.14f + 0.16f * Tree_UnitHash(h + 5u)),
            center.y + (Tree_UnitHash(h + 6u) - 0.5f) * radius * 0.26f,
            center.z + sinf(tuftAng) * radius * (0.14f + 0.16f * Tree_UnitHash(h + 5u)),
        };
        Vector3 axis = Vector3Scale(bowDir, span);
        axis.y = radius * (0.20f + level * 0.62f);
        Vector3 bow = Vector3Scale(across, radius * (Tree_UnitHash(h + 3u) - 0.5f) * 0.42f);
        bow.y = -radius * (0.14f + 0.24f * Tree_UnitHash(h + 4u));
        const Vector3 points[] = {shootOrigin, Tree_SprigPoint(shootOrigin, axis, bow, 0.5f),
                                  Tree_SprigPoint(shootOrigin, axis, bow, 1.0f)};
        const float radii[] = {length * 0.044f, length * 0.024f, length * 0.008f};
        if (!tree->distant)
            Tree_SweepBranchSpline(tree, points, radii, 3, 3, twig, twig, 1, 1, 0, radius, 3, 0, 0, false);
        for (int k = 0; k < 10; ++k) {
            // Nested subsets keep the surviving leaf anchors fixed at LOD changes.
            if (tree->instanceLod >= 2 && k % 3 == 1) continue;
            if (tree->instanceLod == 3 && k % 3 == 2) continue;
            const uint32_t f = h + 11u + 13u * (uint32_t)k;
            const float t = 0.14f + 0.092f * k + 0.04f * Tree_UnitHash(f);
            const Vector3 base = t < 0.5f ? Vector3Lerp(points[0], points[1], t * 2)
                                         : Vector3Lerp(points[1], points[2], t * 2 - 1);
            Vector3 d = Vector3Add(out, Vector3Scale(across, (k & 1 ? 1 : -1) *
                (0.55f + 1.08f * Tree_UnitHash(f + 1u))));
            d.y = level * 0.58f + 1.24f * (Tree_UnitHash(f + 2u) - 0.51f) - t * t * 0.30f;
            const Vector3 up = Vector3Add((Vector3){0, 1, 0},
                                          Vector3Scale(across, 2.0f * Tree_UnitHash(f + 3u) - 1.0f));
            const float size = length * (0.76f + 0.48f * Tree_UnitHash(f + 4u));
            // Deep volumetric interior shadow core -> luminous sunlit outer crown pillows
            const float shell01 = Clamp(0.52f * t + 0.48f * (0.5f + 0.5f * level), 0.0f, 1.0f);
            const float shade = Clamp(0.06f + 0.72f * shell01 + 0.24f * Tree_UnitHash(f + 5u), 0.0f, 1.0f);
            const float width = size * (0.56f + 0.16f * Tree_UnitHash(f + 6u));
            Color root = Tree_LerpColor(dark, light, Clamp(shade * 0.86f - 0.08f, 0.0f, 1.0f));
            Color tip = Tree_LerpColor(dark, light, Clamp(shade + 0.20f, 0.0f, 1.0f));
            // Deepen deep-crown interior core leaves so outer sunlit clusters pop in 3D
            const float coreAO = 0.62f + 0.42f * shell01;
            root = (Color){
                (unsigned char)Clamp((float)root.r * coreAO, 0.0f, 255.0f),
                (unsigned char)Clamp((float)root.g * coreAO, 0.0f, 255.0f),
                (unsigned char)Clamp((float)root.b * (coreAO * 1.06f), 0.0f, 255.0f),
                255};
            tip = (Color){
                (unsigned char)Clamp((float)tip.r * (coreAO + 0.06f), 0.0f, 255.0f),
                (unsigned char)Clamp((float)tip.g * (coreAO + 0.06f), 0.0f, 255.0f),
                (unsigned char)Clamp((float)tip.b * (coreAO + 0.02f), 0.0f, 255.0f),
                255};
            if (tree->instanceLod) {
                const float cover = tree->instanceLod == 3 ? 1.50f : (tree->instanceLod == 2 ? 1.17f : 1.0f);
                root.a = (unsigned char)(255.0f * Clamp((base.y - 0.35f) * 0.12f, 0, 0.88f));
                tip.a = 242;
                Tree_EmitLeafBlade(tree, base, Vector3Normalize(d), up, size * cover * 1.48f, width * cover * 1.38f,
                                   TREE_CELL_ACACIA_LEAFLET, NULL, Tree_UnitHash(f + 7u), shell01, root, tip,
                                   tree->instanceLod <= 2 && k >= 4);
            } else {
                Landmark_Leaf(tree, center, base, Vector3Normalize(d), up, size, width, root, tip, k >= 6);
            }
        }
    }
}

static void Landmark_Fruit(TreeMeshBuilder *tree, Vector3 center, float size, Color color)
{
    const Vector3 up = {0, 1, 0}, down = {0, -1, 0};
    const Vector3 top = Vector3Add(center, Vector3Scale(up, size * 0.93f));
    const Vector3 bottom = Vector3Add(center, Vector3Scale(down, size * 1.12f));
    const Vector2 uv = {-1, 0};
    if (tree->instanceLod)
        color.a = (unsigned char)(255.0f * Clamp((center.y - 0.35f) * 0.12f, 0, 0.88f));
    for (int i = 0; i < 7; ++i) {
        const float a = 2 * PI * i / 7, b = 2 * PI * ((i + 1) % 7) / 7;
        const Vector3 n = {cosf(a), 0, sinf(a)}, m = {cosf(b), 0, sinf(b)};
        const Vector3 p = Vector3Add(center, Vector3Scale(n, size));
        const Vector3 q = Vector3Add(center, Vector3Scale(m, size));
        TreeBuilder_PushTri(tree, top,up,uv,color, q,m,uv,color, p,n,uv,color);
        TreeBuilder_PushTri(tree, bottom,down,uv,color, p,n,uv,color, q,m,uv,color);
    }
}

static void Landmark_Roots(TreeMeshBuilder *tree, const MapLandmarkTreeConfig *cfg, Vector3 ground,
                           Vector3 bend, Vector3 out, Vector3 elbow, Vector3 tip, Color bark,
                           float size, bool pillar, uint32_t h)
{
    const Vector3 side = {-out.z, 0, out.x};
    const float reach = size * (1.55f + 0.64f * Tree_UnitHash(h));
    Vector3 root[6];
    for (int k = 0; k < 6; ++k) {
        const float t = (float)k / 5;
        root[k] = Vector3Add(Vector3Lerp(bend, ground, t), Vector3Scale(out, reach * (0.07f + 0.93f * t)));
        root[k] = Vector3Add(root[k], Vector3Scale(side, size * 0.14f * sinf(5 * t + h % 13)));
        const float y = cfg->sampleGroundY ? cfg->sampleGroundY(root[k].x, root[k].z, cfg->sampleCtx) : ground.y;
        root[k].y = y + (bend.y - ground.y) * (1 - t) * (1 - t) - size * 0.085f;
    }
    const float rr[] = {0.19f*size, 0.31f*size, 0.28f*size, 0.21f*size, 0.13f*size, 0.045f*size};
    Landmark_Wood(tree, root, rr, 6, 10, bark, ColorBrightness(bark, -0.24f), 1, 0);

    const int count = 3 + (int)(Tree_UnitHash(h + 1u) * 3.0f);
    for (int j = 0; j < count; ++j) {
        const uint32_t f = h + (uint32_t)j * 17u;
        const bool planted = pillar && j == 0;
        // Anchor planted prop-roots nearly vertically beneath the inner trunk-bough fork
        // with a gentle organic S-bow so they read as true banyan pillars, not diagonal tent-poles.
        const float t = planted ? (0.04f + 0.16f * Tree_UnitHash(f + 2u))
                                : (0.18f + 0.68f * Tree_UnitHash(f + 2u));
        const Vector3 top = Vector3Lerp(elbow, tip, t);
        Vector3 bottom = Vector3Add(top, Vector3Scale(side, size * (Tree_UnitHash(f + 3u) - 0.5f) * (planted ? 0.18f : 0.42f)));
        if (planted) {
            bottom = Vector3Lerp(bottom, ground, 0.08f);
            bottom.y = cfg->sampleGroundY ? cfg->sampleGroundY(bottom.x, bottom.z, cfg->sampleCtx) : ground.y;
            bottom.y -= 0.09f * size;
        } else {
            bottom.y -= size * (0.75f + 1.95f * Tree_UnitHash(f + 4u));
        }
        const float r = size * (planted ? 0.115f : 0.015f + 0.019f * Tree_UnitHash(f + 5u));
        Vector3 hanging[6];
        float radii[6];
        for (int k = 0; k < 6; ++k) {
            const float u = (float)k / 5;
            // S-curve sweep: emerges outward from bough underside, then descends vertically into soil
            const float sx = u * u * (3.0f - 2.0f * u);
            hanging[k] = (Vector3){
                Lerp(top.x, bottom.x, sx),
                Lerp(top.y, bottom.y, u),
                Lerp(top.z, bottom.z, sx),
            };
            hanging[k] = Vector3Add(hanging[k], Vector3Scale(out, size * (planted ? 0.10f * sinf(u * PI) : 0.055f * sinf(u * 5.2f + j + h % 9))));
            radii[k] = r * (planted ? (0.74f + 0.68f * u * u + 0.18f * (u - 0.45f) * (u - 0.45f)) : 1.0f - 0.88f * u);
        }
        Tree_SweepBranchSpline(tree, hanging, radii, 6, planted ? 8 : 4, bark, ColorBrightness(bark, -0.15f),
                               1, 1, 0, top.y - bottom.y, 2, 0, 0, !planted);
        if (planted && !tree->distant) {
            // Younger aerial strands wind into the established support.
            for (int strand = -1; strand <= 1; strand += 2) {
                Vector3 vine[6];
                float thin[6];
                for (int k = 0; k < 6; ++k) {
                    const float a = 1.07f * k + h % 17;
                    const Vector3 radial = Vector3Add(Vector3Scale(side, sinf(a)), Vector3Scale(out, cosf(a)));
                    vine[k] = Vector3Add(hanging[k], Vector3Scale(radial, strand * radii[k]));
                    thin[k] = r * (0.21f + 0.05f * k);
                }
                Tree_SweepBranchSpline(tree, vine, thin, 6, 5, bark, bark, 1, 1, 0, top.y - bottom.y,
                                       2, 0, 0, false);
            }
        }
    }
}

static MapTreeBarkStyle Landmark_BarkStyle(MapLandmarkTreeConfig cfg, uint32_t seed)
{
    if (cfg.barkStyle > MAP_BARK_AUTO && cfg.barkStyle < MAP_BARK_COUNT)
        return cfg.barkStyle;
    if (cfg.style == MAP_LANDMARK_TREE_GUAVA) return MAP_BARK_PEELING;
    const float pick = Tree_UnitHash(seed ^ 0x915b83eu);
    return pick < 0.50f ? MAP_BARK_FURROWED : (pick < 0.75f ? MAP_BARK_PLATED : MAP_BARK_MOSSY);
}

static Mesh Landmark_BakeMeshEx(Vector3 ground, MapLandmarkTreeConfig cfg, bool distant, int instanceLod,
                                int *outBarkIndexCount, TreeExposureField *sharedExposure)
{
    TreeMeshBuilder tree = {0};
    const bool fruitTree = (cfg.style == MAP_LANDMARK_TREE_GUAVA);
    const int capacity = distant ? (fruitTree ? 21000 : 42000) : (fruitTree ? 54000 : 111000);
    if (!TreeBuilder_Init(&tree, capacity)) return (Mesh){0};
    tree.distant = distant;
    tree.instanceLod = instanceLod;
    const float size = (cfg.scale > 0.05f) ? cfg.scale : 1.0f;
    const uint32_t seed = cfg.seed ? cfg.seed : 831u;
    // Bake the same base color into both LODs and all fine branches.
    static const Color barkPalette[MAP_BARK_COUNT] = {
        [MAP_BARK_FURROWED] = {104, 92, 72, 255},
        [MAP_BARK_PLATED]   = {120, 81, 58, 255},
        [MAP_BARK_PEELING]  = {159, 132, 94, 255},
        [MAP_BARK_BANDED]   = {179, 169, 146, 255},
        [MAP_BARK_MOSSY]    = {88, 87, 63, 255},
        [MAP_BARK_BAMBOO]   = {107, 132, 64, 255},
    };
    const MapTreeBarkStyle style = Landmark_BarkStyle(cfg, seed);
    tree.barkStyle = style;
    const Color bark = cfg.barkColor.a ? cfg.barkColor : barkPalette[style];
    const Color leafDark = (cfg.leafDarkColor.a > 0) ? cfg.leafDarkColor
        : (fruitTree ? (Color){36, 72, 28, 255} : (Color){24, 54, 24, 255});
    const Color leafLight = (cfg.leafLightColor.a > 0) ? cfg.leafLightColor
        : (fruitTree ? (Color){142, 178, 66, 255} : (Color){120, 158, 58, 255});
    const Color fruitA = (cfg.fruitColorA.a > 0) ? cfg.fruitColorA : (Color){108, 132, 53, 255};
    const Color fruitB = (cfg.fruitColorB.a > 0) ? cfg.fruitColorB : (Color){188, 174, 72, 255};

    const float forkY = (fruitTree ? 1.85f : 3.35f) * size;
    const float trunk = (fruitTree ? 0.40f : 0.90f) * size;
    const Vector3 foot = {ground.x, ground.y - 0.18f * size, ground.z};
    const Vector3 bend = Vector3Add(foot, (Vector3){-0.22f * size, forkY * 0.53f, 0.18f * size});
    const Vector3 fork = Vector3Add(foot, (Vector3){0.12f * size, forkY, -0.17f * size});
    const Vector3 peak = Vector3Add(fork, (Vector3){-0.24f * size, (fruitTree ? 2.13f : 3.24f) * size, 0.48f * size});
    const Vector3 spine[] = {
        foot, Vector3Lerp(foot, bend, 0.26f), Vector3Lerp(foot, bend, 0.62f), bend,
        Vector3Lerp(bend, fork, 0.46f), Vector3Lerp(bend, fork, 0.83f), fork,
        Vector3Add(Vector3Lerp(fork, peak, 0.32f), Vector3Scale((Vector3){0.27f,0,0.17f}, size)),
        Vector3Lerp(fork, peak, 0.63f), peak
    };
    const float radii[] = {trunk, trunk*0.90f, trunk*0.82f, trunk*0.74f, trunk*0.68f,
                           trunk*0.73f, trunk*0.68f, trunk*0.42f, trunk*0.23f, trunk*0.045f};
    Landmark_Wood(&tree, spine, radii, 10, 24, ColorBrightness(bark, -0.11f), bark, 0, 0.45f);
    const int branches = fruitTree ? 6 : 8;
    const float blade = size * (fruitTree ? 0.27f : 0.365f);
    for (int i = 0; i < branches; ++i) {
        const uint32_t h = seed + 8017u * (uint32_t)(i + 1);
        const float angle = 2 * PI * (i + 0.51f * Tree_UnitHash(h)) / branches;
        const Vector3 out = {cosf(angle), 0, sinf(angle)};
        const Vector3 side = {-out.z, 0, out.x};
        const float reach = (fruitTree ? 2.45f : 4.65f) * size * (0.78f + 0.40f * Tree_UnitHash(h + 1u));
        const Vector3 start = Vector3Lerp(spine[4], spine[7], 0.12f + 0.58f * Tree_UnitHash(h + 3u));
        Vector3 elbow = Vector3Add(fork, Vector3Scale(out, reach * 0.51f));
        elbow = Vector3Add(elbow, Vector3Scale(side, size * (Tree_UnitHash(h + 4u) - 0.5f)));
        elbow.y += size * (0.55f + 0.95f * Tree_UnitHash(h + 5u));
        Vector3 tip = Vector3Add(fork, Vector3Scale(out, reach));
        tip.y += size * (1.28f + 1.05f * Tree_UnitHash(h + 2u));
        Vector3 shoulder = Vector3Lerp(start, elbow, 0.52f);
        shoulder.y += size * 0.26f;
        const Vector3 limb[] = {start, shoulder, elbow, Vector3Lerp(elbow, tip, 0.25f), tip};
        const float widths[] = {trunk*0.46f, trunk*0.39f, trunk*0.24f, trunk*0.19f, trunk*0.048f};
        Landmark_Wood(&tree, limb, widths, 5, 11, bark, ColorBrightness(bark, -0.07f), 1, 0.09f);
        for (int sub = -1; sub <= 1; ++sub) {
            const uint32_t lobe = h + 1879u * (uint32_t)(sub + 2);
            const float spread = size * (fruitTree ? 0.80f : 1.44f);
            Vector3 crown = Vector3Add(Vector3Lerp(elbow, tip, sub ? 0.55f : 1.0f),
                                       Vector3Scale(side, spread * sub));
            crown.y += spread * (0.10f + 0.52f * Tree_UnitHash(lobe));
            const Vector3 joint = Vector3Lerp(elbow, tip, sub ? 0.18f : 0.85f);
            Vector3 control = Vector3Lerp(joint, crown, 0.56f);
            control.y += 0.24f * size;
            Tree_BuildCurvedLimb(&tree, NULL, joint, control, crown, trunk * 0.12f, trunk * 0.027f,
                                 3, 6, bark, bark, 1, 1, 0, spread, 2, -1, 1);
            Landmark_Crown(&tree, crown, size * (fruitTree ? 1.12f : 1.76f), fruitTree ? 17 : 22,
                           blade, leafDark, leafLight, lobe);
        }
        if (fruitTree) {
            for (int fruit = 0; fruit < 3; ++fruit) {
                const uint32_t shade = h + 1217u * (uint32_t)(fruit + 1);
                Vector3 at = Vector3Lerp(elbow, tip, 0.58f + 0.16f * fruit);
                const float r = size * (0.058f + 0.024f * Tree_UnitHash(shade + 2u));
                at.y -= r + trunk * (0.12f - 0.03f * fruit);
                Landmark_Fruit(&tree, at, r, Tree_LerpColor(fruitA, fruitB, Tree_UnitHash(shade)));
            }
        } else {
            Landmark_Roots(&tree, &cfg, ground, bend, out, elbow, tip, bark, size, i % 3 == 0, h + 71u);
        }
    }
    for (int i = 0; i < 3; ++i) {
        const float a = i * (2 * PI / 3) + 0.63f;
        const float spread = size * (fruitTree ? 0.65f : 1.24f);
        const Vector3 crown = Vector3Add(peak, Vector3Scale((Vector3){cosf(a), 0.14f - 0.12f*i, sinf(a)}, spread));
        Tree_BuildCurvedLimb(&tree, NULL, spine[8], peak, crown, trunk * 0.15f, trunk * 0.027f,
                             4, 6, bark, bark, 1, 1, 0, spread, 2, -1, 1);
        Landmark_Crown(&tree, crown, spread * 1.56f, fruitTree ? 18 : 22,
                       blade, leafDark, leafLight, seed + 79u * (i + 1));
    }
    if (!tree.failed && sharedExposure && instanceLod > 0)
    {
        if (instanceLod == 1 && !sharedExposure->valid)
            Tree_BuildExposureField(&tree, sharedExposure);
        Tree_ApplyExposureField(&tree, sharedExposure, false);
    }
    Mesh mesh = TreeBuilder_ToMeshEx(&tree, outBarkIndexCount);
    TreeBuilder_Free(&tree);
    if (!mesh.vertexCount || instanceLod) return mesh;
    TraceLog(LOG_INFO, "LANDMARK_TREE: seed=%u lod=%d vertices=%d triangles=%d indexed=%d bark=%d",
             seed, distant, mesh.vertexCount, mesh.triangleCount, mesh.indices != NULL, (int)style);
    return mesh;
}

static Mesh Landmark_BakeMesh(Vector3 ground, MapLandmarkTreeConfig cfg, bool distant, int instanceLod)
{
    return Landmark_BakeMeshEx(ground, cfg, distant, instanceLod, NULL, NULL);
}

static Model Landmark_Bake(Vector3 ground, MapLandmarkTreeConfig cfg, bool distant)
{
    Mesh mesh = Landmark_BakeMesh(ground, cfg, distant, 0);
    return mesh.vertexCount ? LoadModelFromMesh(mesh) : (Model){0};
}

Model MapProp_BakeLandmarkTree(Vector3 ground, MapLandmarkTreeConfig cfg)
{
    return Landmark_Bake(ground, cfg, false);
}

MapLandmarkTree MapProp_BakeLandmarkTreeLods(Vector3 ground, MapLandmarkTreeConfig cfg)
{
    MapLandmarkTree tree = {0};
    tree.detail = MapProp_BakeLandmarkTree(ground, cfg);
    if (!tree.detail.meshCount) return tree;
    tree.barkMaterial = Tree_BarkMaterial();
    tree.bounds = GetModelBoundingBox(tree.detail);
    tree.distant = Landmark_Bake(ground, cfg, true);
    if (tree.distant.meshCount) {
        const BoundingBox farBox = GetModelBoundingBox(tree.distant);
        tree.bounds.min = Vector3Min(tree.bounds.min, farBox.min);
        tree.bounds.max = Vector3Max(tree.bounds.max, farBox.max);
    }
    tree.leafLength = (cfg.style == MAP_LANDMARK_TREE_GUAVA ? 0.25f : 0.365f)
                    * (cfg.scale > 0.05f ? cfg.scale : 1.0f);
    return tree;
}

void MapProp_PrepareLandmarkTree(MapLandmarkTree *tree, Camera3D camera)
{
    if (!tree || !tree->distant.meshCount) return;
    // Switch once a typical blade projects to about 6 px at 720p. Hysteresis
    // prevents alternating geometry when the camera rests on the boundary.
    const Vector3 center = Vector3Lerp(tree->bounds.min, tree->bounds.max, 0.5f);
    const float span = camera.projection == CAMERA_ORTHOGRAPHIC ? camera.fovy :
        2.0f * Vector3Distance(center, camera.position) * tanf(Clamp(camera.fovy, 1, 175) * DEG2RAD * 0.5f);
    tree->useDistant = span > tree->leafLength * (tree->useDistant ? 75.0f : 85.0f);
}

void MapProp_UnloadLandmarkTree(MapLandmarkTree *tree)
{
    if (!tree) return;
    if (tree->detail.meshCount) UnloadModel(tree->detail);
    if (tree->distant.meshCount) UnloadModel(tree->distant);
    *tree = (MapLandmarkTree){0};
}

void MapProp_DrawLandmarkTree(const MapLandmarkTree *tree, Color tint, Shader receiver, Shader depth, bool staticPass)
{
    if (!tree || !tree->detail.meshCount) return;
    // The cached static shadow layer stays camera-independent (detail). Dynamic
    // shadow capture uses the simplified silhouette (distant) when available to cut
    // depth-test-less BLEND_OP_MIN overdraw on the 2048^2 R32F target.
    const bool useDistantShadow = (depth.id != 0 && !staticPass && tree->distant.meshCount > 0);
    const Model model = (useDistantShadow || (tree->useDistant && !staticPass && tree->distant.meshCount > 0))
                            ? tree->distant : tree->detail;
    rlDisableBackfaceCulling();
    if (depth.id) {
        Material material = model.materials[0];
        material.shader = depth;
        DrawMesh(model.meshes[0], material, model.transform);
    } else {
        MapSurface_DrawModel(model, tint, receiver, tree->barkMaterial);
    }
    rlEnableBackfaceCulling();
}

// =========================================================================
// GENERALIZED PROCEDURAL TREE SCATTER (Clusters + Uniform + Exclusion Rules)
// =========================================================================
int MapFlora_GenerateTreePlacements(MapTreePlacement *outTrees, int maxCount,
                                    const MapGroundSurface *ground, Vector3 groundCenter,
                                    const MapDemIsland *dem, MapTreeScatterConfig cfg)
{
    if (!outTrees || maxCount <= 0 || !ground || !ground->ready || !dem || !dem->ready)
        return 0;

    const float scaleXZ = (cfg.scaleXZ > 0.0f) ? cfg.scaleXZ : 1.0f;
    const float margin = (cfg.margin > 0.0f) ? cfg.margin : (16.0f * scaleXZ);
    const float minX = margin;
    const float maxX = fmaxf(minX + 1.0f, dem->mapWidth - margin);
    const float minZ = margin;
    const float maxZ = fmaxf(minZ + 1.0f, dem->mapDepth - margin);
    const float minNormalY = (cfg.minNormalY > 0.0f) ? cfg.minNormalY : 0.78f;
    const float minTreeSep = (cfg.minTreeSpacing > 0.5f) ? cfg.minTreeSpacing : 8.5f;
    const float minTreeSepSq = minTreeSep * minTreeSep;
    const float rockPad = (cfg.rockClearPadding > 0.0f) ? cfg.rockClearPadding : 1.5f;
    const float arenaClearSq = cfg.arenaClearRadius * cfg.arenaClearRadius;
    const int attempts = (cfg.maxAttempts > 0) ? cfg.maxAttempts : (maxCount * 14);
    const int clusterAttempts = (cfg.clusterCount > 0 && cfg.clusterCenters)
        ? ((cfg.clusterAttempts > 0) ? cfg.clusterAttempts : (attempts * 2 / 3)) : 0;
    const float clusterMinR = (cfg.clusterMinRadius > 0.0f) ? cfg.clusterMinRadius : (2.5f * scaleXZ);
    const float clusterMaxR = (cfg.clusterMaxRadius > clusterMinR) ? cfg.clusterMaxRadius : (clusterMinR + 18.0f * scaleXZ);
    const float scaleXZMin = (cfg.scaleXZMin > 0.1f) ? cfg.scaleXZMin : 0.88f;
    const float scaleXZRange = (cfg.scaleXZRange > 0.0f) ? cfg.scaleXZRange : 0.40f;
    const float scaleYMin = (cfg.scaleYMin > 0.1f) ? cfg.scaleYMin : 0.86f;
    const float scaleYRange = (cfg.scaleYRange > 0.0f) ? cfg.scaleYRange : 0.40f;

    unsigned int trng = cfg.seed ? cfg.seed : 0x50F8C1u;
    int treeCount = 0;

    for (int attempt = 0; attempt < attempts && treeCount < maxCount; ++attempt) {
        trng = trng * 1664525u + 1013904223u;
        const float u0 = (float)((trng >> 16) & 0xFFFFu) / 65535.0f;
        trng = trng * 1664525u + 1013904223u;
        const float u1 = (float)((trng >> 16) & 0xFFFFu) / 65535.0f;
        trng = trng * 1664525u + 1013904223u;
        const float u2 = (float)((trng >> 16) & 0xFFFFu) / 65535.0f;

        float tx, tz;
        if (attempt < clusterAttempts) {
            const int ci = attempt % cfg.clusterCount;
            const float ang = u0 * 2.0f * PI;
            const float rad = clusterMinR + sqrtf(u1) * (clusterMaxR - clusterMinR);
            tx = cfg.clusterCenters[ci].x + cosf(ang) * rad;
            tz = cfg.clusterCenters[ci].y + sinf(ang) * rad;
        } else {
            tx = minX + u0 * (maxX - minX);
            tz = minZ + u1 * (maxZ - minZ);
        }

        if (tx < minX || tx > maxX || tz < minZ || tz > maxZ) continue;
        if (arenaClearSq > 0.0f) {
            const float dxA = tx - cfg.arenaCenter.x;
            const float dzA = tz - cfg.arenaCenter.y;
            if (dxA * dxA + dzA * dzA < arenaClearSq) continue;
        }

        Vector3 gp = {0}, gn = {0};
        if (!MapProp_SampleGroundSurface(ground, groundCenter, tx, tz, &gp, &gn)) continue;
        if (gp.y < cfg.minGroundY || gn.y < minNormalY) continue;

        if (MapDem_GetWaterInfo(dem, ground, tx, tz, NULL, NULL)) continue;
        if (cfg.dryShoreBuffer > 0.0f) {
            bool nearWet = false;
            for (int k = 0; k < 8 && !nearWet; ++k) {
                const float ka = (float)k * (PI * 0.25f);
                if (MapDem_GetWaterInfo(dem, ground,
                        tx + cosf(ka) * cfg.dryShoreBuffer,
                        tz + sinf(ka) * cfg.dryShoreBuffer, NULL, NULL))
                    nearWet = true;
            }
            if (nearWet) continue;
        }

        bool blocked = false;
        for (int j = 0; j < treeCount && !blocked; ++j) {
            const float ddx = tx - outTrees[j].position.x;
            const float ddz = tz - outTrees[j].position.z;
            if (ddx * ddx + ddz * ddz < minTreeSepSq) blocked = true;
        }
        for (int r = 0; r < cfg.rockCount && !blocked; ++r) {
            const float ddx = tx - cfg.rocks[r].position.x;
            const float ddz = tz - cfg.rocks[r].position.z;
            const float clearR = cfg.rocks[r].radiusScale + rockPad;
            if (ddx * ddx + ddz * ddz < clearR * clearR) blocked = true;
        }
        if (blocked) continue;

        MapTreePlacement item = {
            .position = {tx, 0.0f, tz},
            .scaleXZ = scaleXZMin + u0 * scaleXZRange,
            .scaleY = scaleYMin + u1 * scaleYRange,
            .rotationDeg = u2 * 360.0f,
            .phase = u1,
            .canopyTint = (cfg.defaultTint.a > 0) ? cfg.defaultTint : (Color){228, 232, 214, 255},
            .archetype = MAP_TREE_ANCIENT_PINE,
            .dryness = 0.0f,
            .scorch = 0.0f,
        };
        if (cfg.speciesCount > 0) {
            int spIdx = (int)(u2 * (float)cfg.speciesCount);
            if (spIdx >= cfg.speciesCount) spIdx = cfg.speciesCount - 1;
            item.archetype = cfg.species[spIdx];
        }
        if (cfg.customizeFn && !cfg.customizeFn(&item, gp, u0, u1, u2, cfg.customizeCtx))
            continue;
        outTrees[treeCount++] = item;
    }
    return treeCount;
}
