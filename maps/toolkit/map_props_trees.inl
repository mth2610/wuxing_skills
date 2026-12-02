// Procedural 3D Xianxia & Alpine AAA Trees System (GPU-Instanced, 3-LOD, Indexed)
// Decoupled 3-Stage Botanical Pipeline:
//   Stage 1: TreeSkeleton  (Bishop Parallel-Transport Spline Sweep, Root Buttresses, Pipe-Model Order 0..3)
//   Stage 2: TreeCanopy    (Species Ellipsoidal Cloud Lobes, Spherized Normals, 3D Volumetric AO, Drop Rank)
//   Stage 3: TreeLeaf      (2048x1024 8-Cell Dilated Botanical Sprig Atlas + 3D Cupped Cross-Tufts)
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
    if (!b || maxVerts <= 0)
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
    if (b->count + 3 > b->cap)
    {
        int newCap = (b->cap > 0) ? (b->cap * 2) : 4096;
        while (newCap < b->count + 3)
            newCap *= 2;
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
            return;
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

static Mesh TreeBuilder_ToMesh(TreeMeshBuilder *b)
{
    Mesh m = {0};
    if (!b || b->count < 3)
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
//   Cell 3 (1536,0):   Xianxia Peach Blossom 5-Petal Twig Spray
//   Cell 4 (0,   512): Broadleaf Oak / Banyan Airy Lobed Twig Cluster
//   Cell 5 (512, 512): Birch / Poplar Dainty Diamond-Leaf Sprig
//   Cell 6 (1024,512): Bamboo Radiating Hand-Fan Rosette (Mac Truc)
//   Cell 7 (1536,512): Weeping Willow / Acacia Pendulous Feather Spray
// =========================================================================

#define TREE_ATLAS_W 2048
#define TREE_ATLAS_H 1024
#define TREE_CELL_SZ 512
#define TREE_LEAF_ENV_LUT_N 256

typedef enum
{
    TREE_CELL_SPRUCE = 0,
    TREE_CELL_CEDAR = 1,
    TREE_CELL_PINE_ROSETTE = 2,
    TREE_CELL_PEACH_BLOSSOM = 3,
    TREE_CELL_OAK_BROADLEAF = 4,
    TREE_CELL_BIRCH_SPRIG = 5,
    TREE_CELL_BAMBOO_FAN = 6,
    TREE_CELL_WILLOW_WHIP = 7
} TreeAtlasCell;

static float s_treeLeafEnvLut[TREE_LEAF_ENV_LUT_N + 1];
static bool s_treeLeafEnvLutInit = false;

static void TreeAtlas_InitLeafEnvLut(void)
{
    if (s_treeLeafEnvLutInit)
        return;
    for (int i = 0; i <= TREE_LEAF_ENV_LUT_N; i++)
    {
        const float u = (float)i / (float)TREE_LEAF_ENV_LUT_N;
        const float s = fmaxf(0.0f, sinf(u * PI));
        s_treeLeafEnvLut[i] = (s > 0.0f) ? powf(s, 0.78f) : 0.0f;
    }
    s_treeLeafEnvLut[0] = 0.0f;
    s_treeLeafEnvLut[TREE_LEAF_ENV_LUT_N] = 0.0f;
    s_treeLeafEnvLutInit = true;
}

static inline float TreeAtlas_SampleLeafEnv(float u)
{
    const float f = u * (float)TREE_LEAF_ENV_LUT_N;
    int i0 = (int)f;
    if (i0 < 0)
        return 0.0f;
    if (i0 >= TREE_LEAF_ENV_LUT_N)
        return 0.0f;
    const float frac = f - (float)i0;
    return s_treeLeafEnvLut[i0] + (s_treeLeafEnvLut[i0 + 1] - s_treeLeafEnvLut[i0]) * frac;
}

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

static void TreeAtlas_DrawLeaf(unsigned char *px, int atlasW, int atlasH, int ox, int oy,
                               float cx, float cy, float ang, float len, float wid,
                               float lobeFreq, float lobeAmp, Color cBase, Color cTip)
{
    float sa, ca;
    Nature_FastSinCos(ang, &sa, &ca);
    const float invLen = 1.0f / fmaxf(len, 1.0f);
    const float maxHalfW = wid * (1.0f + fabsf(lobeAmp)) + 1.5f;
    const float padL = 1.5f;

    // Tight rotated AABB around the leaf blade (cuts ~4.8x..20x pixel iterations vs square bounds)
    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
    const float lxEnds[2] = {-padL, len + padL};
    const float lyEnds[2] = {-maxHalfW, maxHalfW};
    for (int a = 0; a < 2; a++)
    {
        for (int b = 0; b < 2; b++)
        {
            const float wx = cx + lxEnds[a] * ca - lyEnds[b] * sa;
            const float wy = cy + lxEnds[a] * sa + lyEnds[b] * ca;
            if (wx < minX)
                minX = wx;
            if (wx > maxX)
                maxX = wx;
            if (wy < minY)
                minY = wy;
            if (wy > maxY)
                maxY = wy;
        }
    }
    const int ix0 = (int)fmaxf(12.0f, floorf(minX));
    const int ix1 = (int)fminf(499.0f, ceilf(maxX));
    const int iy0 = (int)fmaxf(12.0f, floorf(minY));
    const int iy1 = (int)fminf(499.0f, ceilf(maxY));

    const float dr = (float)cTip.r - (float)cBase.r;
    const float dg = (float)cTip.g - (float)cBase.g;
    const float db = (float)cTip.b - (float)cBase.b;
    const bool hasLobes = (lobeAmp > 0.001f);
    const float lobeK = lobeFreq * PI;

    for (int y = iy0; y <= iy1; y++)
    {
        const float ry = (float)y - cy;
        const float rySa = ry * sa;
        const float ryCa = ry * ca;
        for (int x = ix0; x <= ix1; x++)
        {
            const float rx = (float)x - cx;
            const float lx = rx * ca + rySa;
            const float u = lx * invLen;
            if (u < 0.0f || u > 1.0f)
                continue;
            const float ly = -rx * sa + ryCa;
            const float ad = fabsf(ly);
            if (ad > maxHalfW)
                continue;

            float env = TreeAtlas_SampleLeafEnv(u);
            if (hasLobes)
                env *= (1.0f + lobeAmp * sinf(u * lobeK));
            const float maxW = wid * env;
            if (ad < maxW + 1.0f)
            {
                const float cov = fminf(1.0f, fmaxf(0.0f, maxW + 0.75f - ad));
                const float rib = (ad < 1.35f) ? 0.86f : 1.0f;
                const float edgeLight = 0.94f + 0.10f * (ad / fmaxf(maxW, 1.0f));
                const float shade = rib * edgeLight;
                const unsigned char r = (unsigned char)fminf(255.0f, ((float)cBase.r + dr * u) * shade);
                const unsigned char g = (unsigned char)fminf(255.0f, ((float)cBase.g + dg * u) * shade);
                const unsigned char b = (unsigned char)fminf(255.0f, ((float)cBase.b + db * u) * shade);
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

static void TreeAtlas_DrawBlossom(unsigned char *px, int atlasW, int atlasH, int ox, int oy,
                                  float cx, float cy, float radius, float rot,
                                  Color petalCore, Color petalTip, Color stamenCol)
{
    for (int p = 0; p < 5; p++)
    {
        const float a = rot + (float)p * (2.0f * PI / 5.0f);
        float sa, ca;
        Nature_FastSinCos(a, &sa, &ca);
        const float px0 = cx + ca * (radius * 0.16f);
        const float py0 = cy + sa * (radius * 0.16f);
        TreeAtlas_DrawLeaf(px, atlasW, atlasH, ox, oy, px0, py0, a,
                           radius * 0.96f, radius * 0.44f, 0.0f, 0.0f, petalCore, petalTip);
    }
    TreeAtlas_DrawDisc(px, atlasW, atlasH, ox, oy, cx, cy, radius * 0.28f, stamenCol, petalCore);
    TreeAtlas_DrawDisc(px, atlasW, atlasH, ox, oy, cx, cy, radius * 0.11f, (Color){248, 214, 132, 255}, stamenCol);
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

// Cell 3: Xianxia Peach Blossom 5-Petal Bouquet Spray (Dao Hoa / Mai Hoa)
static void TreeAtlas_BakePeachBlossomCell(unsigned char *px, int w, int h, int ox, int oy)
{
    unsigned int rng = 6617u;
    const Color twigA = {72, 46, 48, 255};
    const Color twigB = {96, 62, 64, 255};
    const Color petalCore = {232, 110, 152, 255};
    const Color petalMid = {248, 166, 196, 255};
    const Color petalTip = {255, 246, 250, 255};
    const Color stamenCol = {158, 30, 74, 255};
    const Color budCore = {192, 44, 92, 255};
    const Color budTip = {244, 138, 174, 255};
    const Color leafBase = {92, 146, 58, 255};
    const Color leafTip = {156, 204, 96, 255};

    const float p0x = 256.0f, p0y = 480.0f;
    const float p1x = 244.0f, p1y = 338.0f;
    const float p2x = 266.0f, p2y = 204.0f;
    const float p3x = 254.0f, p3y = 92.0f;
    TreeAtlas_DrawStroke(px, w, h, ox, oy, p0x, p0y, p1x, p1y, 4.2f, 3.0f, twigA, twigB);
    TreeAtlas_DrawStroke(px, w, h, ox, oy, p1x, p1y, p2x, p2y, 3.0f, 2.0f, twigA, twigB);
    TreeAtlas_DrawStroke(px, w, h, ox, oy, p2x, p2y, p3x, p3y, 2.0f, 1.1f, twigB, twigB);

    const float branches[4][4] = {
        {246.0f, 356.0f, 114.0f, 282.0f},
        {254.0f, 326.0f, 396.0f, 266.0f},
        {262.0f, 224.0f, 128.0f, 154.0f},
        {262.0f, 206.0f, 384.0f, 142.0f},
    };
    for (int b = 0; b < 4; b++)
        TreeAtlas_DrawStroke(px, w, h, ox, oy, branches[b][0], branches[b][1], branches[b][2], branches[b][3], 2.4f, 1.1f, twigA, twigB);

    const float shoots[7][4] = {
        {178.0f, 320.0f, -2.35f, 44.0f},
        {332.0f, 296.0f, -0.72f, 42.0f},
        {192.0f, 198.0f, -2.10f, 38.0f},
        {322.0f, 182.0f, -0.95f, 40.0f},
        {248.0f, 392.0f, -1.95f, 44.0f},
        {268.0f, 378.0f, -1.12f, 40.0f},
        {256.0f, 126.0f, -1.55f, 36.0f},
    };
    for (int s = 0; s < 7; s++)
        TreeAtlas_DrawLeaf(px, w, h, ox, oy, shoots[s][0], shoots[s][1], shoots[s][2], shoots[s][3], 12.0f, 0.0f, 0.0f, leafBase, leafTip);

    const float clusterCenters[7][3] = {
        {148.0f, 294.0f, 76.0f},
        {362.0f, 276.0f, 76.0f},
        {164.0f, 174.0f, 74.0f},
        {348.0f, 162.0f, 74.0f},
        {256.0f, 114.0f, 78.0f},
        {256.0f, 232.0f, 84.0f},
        {252.0f, 354.0f, 68.0f},
    };
    for (int c = 0; c < 7; c++)
    {
        const float cx = clusterCenters[c][0];
        const float cy = clusterCenters[c][1];
        const float spread = clusterCenters[c][2];
        const int perCluster = (c == 5) ? 8 : 6;
        for (int k = 0; k < perCluster; k++)
        {
            const float ang = (float)k * (2.0f * PI / (float)perCluster) + (Tree_NextRand(&rng) - 0.5f) * 0.55f;
            const float dist = (k == 0) ? (Tree_NextRand(&rng) * 12.0f) : (spread * (0.34f + 0.58f * Tree_NextRand(&rng)));
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            const float fx = cx + ca * dist;
            const float fy = cy + sa * dist;
            const float rad = 20.0f + Tree_NextRand(&rng) * 14.0f;
            const float rot = Tree_NextRand(&rng) * 2.0f * PI;
            const Color pCore = (Tree_NextRand(&rng) > 0.42f) ? petalCore : petalMid;
            TreeAtlas_DrawBlossom(px, w, h, ox, oy, fx, fy, rad, rot, pCore, petalTip, stamenCol);
        }
    }

    for (int i = 0; i < 16; i++)
    {
        const int ci = i % 7;
        const float a = Tree_NextRand(&rng) * 2.0f * PI;
        const float d = clusterCenters[ci][2] * (0.65f + 0.42f * Tree_NextRand(&rng));
        float sa, ca;
        Nature_FastSinCos(a, &sa, &ca);
        TreeAtlas_DrawDisc(px, w, h, ox, oy,
                           clusterCenters[ci][0] + ca * d,
                           clusterCenters[ci][1] + sa * d,
                           7.5f + Tree_NextRand(&rng) * 4.5f, budCore, budTip);
    }
}

// Cell 4: Broadleaf Oak / Banyan Airy Lobed Twig Cluster (neutral tintable)
static void TreeAtlas_BakeOakBroadleafCell(unsigned char *px, int w, int h, int ox, int oy)
{
    unsigned int rng = 6603u;
    const Color twigC = {94, 80, 68, 255};
    const Color leafCore = {152, 162, 144, 255};
    const Color leafMid = {206, 214, 196, 255};
    const Color leafTip = {248, 252, 242, 255};

    const float sx0 = 256.0f, sy0 = 486.0f, sx1 = 256.0f, sy1 = 68.0f;
    TreeAtlas_DrawStroke(px, w, h, ox, oy, sx0, sy0, sx1, sy1, 4.4f, 1.4f, twigC, twigC);

    for (int b = 0; b < 6; b++)
    {
        const float t = 0.16f + 0.74f * ((float)b * 0.2f);
        const float side = (b & 1) ? 1.0f : -1.0f;
        const float bx = sx0 + (Tree_NextRand(&rng) - 0.5f) * 6.0f;
        const float by = sy0 + (sy1 - sy0) * t;
        const float ang = -PI * 0.5f + side * (0.52f + Tree_NextRand(&rng) * 0.34f);
        const float blen = 158.0f * (1.0f - t * 0.32f) * (0.88f + Tree_NextRand(&rng) * 0.22f);
        float sa, ca;
        Nature_FastSinCos(ang, &sa, &ca);
        const float ex = bx + ca * blen;
        const float ey = by + sa * blen;
        TreeAtlas_DrawStroke(px, w, h, ox, oy, bx, by, ex, ey, 2.6f, 1.1f, twigC, twigC);

        for (int l = 0; l < 5; l++)
        {
            const float lt = 0.22f + 0.78f * ((float)l * 0.25f);
            const float lx = bx + (ex - bx) * lt;
            const float ly = by + (ey - by) * lt;
            const float lside = (l == 4) ? 0.0f : ((l & 1) ? 1.0f : -1.0f);
            const float lang = ang + lside * (0.68f + (Tree_NextRand(&rng) - 0.5f) * 0.24f);
            const float llen = 48.0f + Tree_NextRand(&rng) * 20.0f;
            const float lwid = 22.0f + Tree_NextRand(&rng) * 9.0f;
            const Color cA = (lt < 0.45f) ? leafCore : leafMid;
            TreeAtlas_DrawLeaf(px, w, h, ox, oy, lx, ly, lang, llen, lwid, 5.0f, 0.14f, cA, leafTip);
        }
    }
    for (int l = 0; l < 5; l++)
    {
        const float lang = -PI * 0.5f + ((float)l - 2.0f) * 0.48f;
        TreeAtlas_DrawLeaf(px, w, h, ox, oy, sx1, sy1 + 14.0f, lang, 54.0f, 24.0f, 5.0f, 0.14f, leafMid, leafTip);
    }
}

// Cell 5: Birch / Poplar Dainty Serrated Diamond-Leaf Sprig (very airy)
static void TreeAtlas_BakeBirchSprigCell(unsigned char *px, int w, int h, int ox, int oy)
{
    unsigned int rng = 7105u;
    const Color twigC = {82, 74, 70, 255};
    const Color leafCore = {166, 174, 152, 255};
    const Color leafTip = {250, 252, 240, 255};

    const float sx0 = 256.0f, sy0 = 486.0f, sx1 = 248.0f, sy1 = 56.0f;
    TreeAtlas_DrawStroke(px, w, h, ox, oy, sx0, sy0, sx1, sy1, 3.2f, 1.0f, twigC, twigC);

    for (int b = 0; b < 8; b++)
    {
        const float t = 0.12f + 0.80f * ((float)b * (1.0f / 7.0f));
        const float side = (b & 1) ? 1.0f : -1.0f;
        const float bx = sx0 + (sx1 - sx0) * t;
        const float by = sy0 + (sy1 - sy0) * t;
        const float ang = -PI * 0.5f + side * (0.48f + Tree_NextRand(&rng) * 0.36f);
        const float blen = 148.0f * (1.0f - t * 0.35f);
        float sa, ca;
        Nature_FastSinCos(ang, &sa, &ca);
        const float ex = bx + ca * blen;
        const float ey = by + sa * blen;
        TreeAtlas_DrawStroke(px, w, h, ox, oy, bx, by, ex, ey, 1.8f, 0.9f, twigC, twigC);

        for (int l = 0; l < 4; l++)
        {
            const float lt = 0.28f + 0.72f * ((float)l * (1.0f / 3.0f));
            const float lx = bx + (ex - bx) * lt;
            const float ly = by + (ey - by) * lt;
            const float lside = (l == 3) ? 0.0f : ((l & 1) ? 1.0f : -1.0f);
            const float lang = ang + lside * 0.58f + (Tree_NextRand(&rng) - 0.5f) * 0.25f;
            TreeAtlas_DrawLeaf(px, w, h, ox, oy, lx, ly, lang, 38.0f + Tree_NextRand(&rng) * 14.0f,
                               17.0f + Tree_NextRand(&rng) * 6.0f, 7.0f, 0.08f, leafCore, leafTip);
        }
    }
}

// Cell 6: Bamboo Slender Lanceolate Leaf Spray (Mac Truc — separated sword-like blades)
static void TreeAtlas_BakeBambooFanCell(unsigned char *px, int w, int h, int ox, int oy)
{
    unsigned int rng = 7704u;
    const Color twigA = {52, 78, 38, 255};
    const Color twigB = {72, 102, 50, 255};
    const Color leafBase = {92, 134, 68, 255};
    const Color leafTip = {178, 208, 128, 255};

    const float p0x = 256.0f, p0y = 486.0f;
    const float p1x = 248.0f, p1y = 336.0f;
    const float p2x = 262.0f, p2y = 198.0f;
    const float p3x = 254.0f, p3y = 92.0f;
    TreeAtlas_DrawStroke(px, w, h, ox, oy, p0x, p0y, p1x, p1y, 4.4f, 3.2f, twigA, twigB);
    TreeAtlas_DrawStroke(px, w, h, ox, oy, p1x, p1y, p2x, p2y, 3.2f, 2.4f, twigA, twigB);
    TreeAtlas_DrawStroke(px, w, h, ox, oy, p2x, p2y, p3x, p3y, 2.4f, 1.6f, twigB, twigB);

    typedef struct
    {
        float sx, sy, ex, ey;
        float baseAng;
    } BambooShoot;
    const BambooShoot shoots[5] = {
        {249.0f, 354.0f, 146.0f, 326.0f, -2.55f},
        {254.0f, 314.0f, 366.0f, 286.0f, -0.58f},
        {258.0f, 224.0f, 152.0f, 196.0f, -2.42f},
        {260.0f, 192.0f, 360.0f, 168.0f, -0.70f},
        {254.0f, 98.0f, 254.0f, 92.0f, -1.57f},
    };
    const float bladeOffs[3] = {-0.62f, 0.0f, 0.62f};
    const float bladeLens[3] = {122.0f, 146.0f, 118.0f};

    for (int s = 0; s < 5; s++)
    {
        if (s < 4)
            TreeAtlas_DrawStroke(px, w, h, ox, oy, shoots[s].sx, shoots[s].sy, shoots[s].ex, shoots[s].ey, 2.8f, 1.8f, twigA, twigB);
        for (int l = 0; l < 3; l++)
        {
            const float ang = shoots[s].baseAng + bladeOffs[l] + (Tree_NextRand(&rng) - 0.5f) * 0.10f;
            const float len = bladeLens[l] * (0.90f + Tree_NextRand(&rng) * 0.16f);
            const float halfW = 8.2f + Tree_NextRand(&rng) * 2.0f;
            float sa, ca;
            Nature_FastSinCos(ang, &sa, &ca);
            TreeAtlas_DrawLeaf(px, w, h, ox, oy, shoots[s].ex + ca * 8.0f, shoots[s].ey + sa * 8.0f,
                               ang, len, halfW, 0.0f, 0.0f, leafBase, leafTip);
        }
    }
}

// Cell 7: Weeping Willow / Acacia Pendulous Feather Spray
static void TreeAtlas_BakeWillowWhipCell(unsigned char *px, int w, int h, int ox, int oy)
{
    unsigned int rng = 8211u;
    const Color stemC = {98, 126, 62, 255};
    const Color leafBase = {148, 186, 104, 255};
    const Color leafTip = {224, 240, 168, 255};

    const float startX[3] = {144.0f, 256.0f, 368.0f};
    for (int s = 0; s < 3; s++)
    {
        const float x0 = startX[s];
        const float x1 = x0 + (Tree_NextRand(&rng) - 0.5f) * 44.0f;
        TreeAtlas_DrawStroke(px, w, h, ox, oy, x0, 26.0f, x1, 486.0f, 2.6f, 1.1f, stemC, stemC);
        for (int l = 0; l < 16; l++)
        {
            const float t = (float)l * (1.0f / 15.0f);
            const float lx = x0 + (x1 - x0) * t;
            const float ly = 36.0f + t * 430.0f;
            const float side = (l & 1) ? 1.0f : -1.0f;
            const float lang = PI * 0.5f + side * (0.38f + Tree_NextRand(&rng) * 0.28f);
            TreeAtlas_DrawLeaf(px, w, h, ox, oy, lx, ly, lang,
                               58.0f + Tree_NextRand(&rng) * 20.0f,
                               11.0f + Tree_NextRand(&rng) * 3.5f,
                               0.0f, 0.0f, leafBase, leafTip);
        }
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

static Texture2D s_treeFoliageAtlas = {0};

static Texture2D Tree_GetFoliageAtlas(void)
{
    if (s_treeFoliageAtlas.id != 0)
        return s_treeFoliageAtlas;

    TreeAtlas_InitLeafEnvLut();

    unsigned char *px = (unsigned char *)MemAlloc((unsigned int)(TREE_ATLAS_W * TREE_ATLAS_H * 4));
    if (!px)
        return (Texture2D){0};
    memset(px, 0, (size_t)TREE_ATLAS_W * (size_t)TREE_ATLAS_H * 4u);

    TreeAtlas_BakeSpruceCell(px, TREE_ATLAS_W, TREE_ATLAS_H, 0, 0);
    TreeAtlas_BakeCedarCell(px, TREE_ATLAS_W, TREE_ATLAS_H, 512, 0);
    TreeAtlas_BakePineRosetteCell(px, TREE_ATLAS_W, TREE_ATLAS_H, 1024, 0);
    TreeAtlas_BakePeachBlossomCell(px, TREE_ATLAS_W, TREE_ATLAS_H, 1536, 0);
    TreeAtlas_BakeOakBroadleafCell(px, TREE_ATLAS_W, TREE_ATLAS_H, 0, 512);
    TreeAtlas_BakeBirchSprigCell(px, TREE_ATLAS_W, TREE_ATLAS_H, 512, 512);
    TreeAtlas_BakeBambooFanCell(px, TREE_ATLAS_W, TREE_ATLAS_H, 1024, 512);
    TreeAtlas_BakeWillowWhipCell(px, TREE_ATLAS_W, TREE_ATLAS_H, 1536, 512);

    TreeAtlas_DilateTransparentRGB(px, TREE_ATLAS_W, TREE_ATLAS_H, 5);

    Image img = {
        .data = px,
        .width = TREE_ATLAS_W,
        .height = TREE_ATLAS_H,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
    };
    s_treeFoliageAtlas = LoadTextureFromImage(img);
    MemFree(px);
    if (s_treeFoliageAtlas.id != 0)
    {
        GenTextureMipmaps(&s_treeFoliageAtlas);
        SetTextureFilter(s_treeFoliageAtlas, Ground_GetTerrainFilterMode());
        SetTextureWrap(s_treeFoliageAtlas, TEXTURE_WRAP_CLAMP);
    }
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
// uv.x = -1.0 - 0.25 * branchOrder (bark sentinel + order); uv.y = continuous vStart..vEnd.
static void Tree_SweepBranchSpline(TreeMeshBuilder *b, const Vector3 *pts, const float *rads, int ptCount,
                                   int sides, Color colRoot, Color colTip,
                                   float compRoot, float compTip,
                                   float vStart, float vEnd, int branchOrder,
                                   float rootFlare, float flareLobes, bool capTip)
{
    if (ptCount < 2 || sides < 3 || ptCount > 24 || sides > 12)
        return;

    Vector3 ringP[24][13];
    Vector3 ringN[24][13];
    Vector2 ringUV[24];
    Color ringC[24];

    // Precompute azimuthal trig tables once for all rings along this branch
    float cosTab[13], sinTab[13], angTab[13], flareTab[13];
    const bool hasFlare = (rootFlare > 0.01f);
    for (int j = 0; j <= sides; j++)
    {
        const float ang = ((float)(j % sides) / (float)sides) * (2.0f * PI);
        angTab[j] = ang;
        Nature_FastSinCos(ang, &sinTab[j], &cosTab[j]);
        flareTab[j] = hasFlare ? (0.58f + 0.42f * cosf(ang * flareLobes + 0.4f)) : 0.0f;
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

    for (int i = 0; i < ptCount; i++)
    {
        if (i > 0)
            Tree_TransportFrame(tangents[i - 1], tangents[i], &right, &fwd);

        const float t = (float)i * invSegs;
        const float vCoord = vStart + (vEnd - vStart) * t;
        const float comp = compRoot + (compTip - compRoot) * t;
        Color c = Tree_LerpColor(colRoot, colTip, t);
        c.a = (unsigned char)fminf(255.0f, fmaxf(0.0f, comp * 255.0f));
        ringC[i] = c;
        ringUV[i] = (Vector2){barkSentinelX, vCoord};

        const float flareScale = hasFlare ? (rootFlare * expf(-t * 4.6f)) : 0.0f;
        const float gnarlAmp = gnarlBark ? (0.085f * (1.0f - t * 0.45f)) : 0.0f;
        for (int j = 0; j <= sides; j++)
        {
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
            ringN[i][j] = Vector3Normalize(perturbedN);
        }
    }

    for (int i = 0; i < ptCount - 1; i++)
    {
        for (int j = 0; j < sides; j++)
        {
            TreeBuilder_PushTri(b,
                                ringP[i][j], ringN[i][j], ringUV[i], ringC[i],
                                ringP[i + 1][j], ringN[i + 1][j], ringUV[i + 1], ringC[i + 1],
                                ringP[i + 1][j + 1], ringN[i + 1][j + 1], ringUV[i + 1], ringC[i + 1]);
            TreeBuilder_PushTri(b,
                                ringP[i][j], ringN[i][j], ringUV[i], ringC[i],
                                ringP[i + 1][j + 1], ringN[i + 1][j + 1], ringUV[i + 1], ringC[i + 1],
                                ringP[i][j + 1], ringN[i][j + 1], ringUV[i], ringC[i]);
        }
    }

    if (capTip)
    {
        const int last = ptCount - 1;
        const Vector3 apex = Vector3Add(pts[last], Vector3Scale(tangents[last], fmaxf(rads[last] * 2.2f, 0.04f)));
        for (int j = 0; j < sides; j++)
        {
            TreeBuilder_PushTri(b,
                                ringP[last][j], ringN[last][j], ringUV[last], ringC[last],
                                apex, tangents[last], ringUV[last], ringC[last],
                                ringP[last][j + 1], ringN[last][j + 1], ringUV[last], ringC[last]);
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
        const Vector3 tipDir = Vector3Normalize(Vector3Subtract(pts[segs], pts[segs - 1]));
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
            const float s = (float)c - 1.0f;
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
                (float)rankBucket + uMin + (uMax - uMin) * ((float)c * 0.5f),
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

static void Tree_EmitVolumetricSprigTuft(TreeMeshBuilder *b, Vector3 anchor, float baseYaw,
                                         float cardLen, float cardWid, float droop,
                                         const TreeCanopyLobe *lobe, float baseRank,
                                         float windFlex, int lod, unsigned int *rng)
{
    const int count = (lod == 0) ? 4 : (lod == 1 ? 2 : 1);
    const int segs = (lod == 0) ? 2 : 1;
    for (int i = 0; i < count; i++)
    {
        const float yaw = baseYaw + (float)i * (2.0f * PI / (float)count) + (Tree_NextRand(rng) - 0.5f) * 0.42f;
        const float pitch = (i == 0) ? (-0.08f + (Tree_NextRand(rng) - 0.5f) * 0.14f)
                                     : (-0.34f + (float)(i & 1) * 0.48f + (Tree_NextRand(rng) - 0.5f) * 0.22f);
        const float roll = ((i == 0) ? 0.14f : ((i == 1) ? -0.58f : ((i == 2) ? 0.62f : -0.32f))) + (Tree_NextRand(rng) - 0.5f) * 0.16f;
        const Vector3 orig = {
            anchor.x + (Tree_NextRand(rng) - 0.5f) * cardLen * 0.24f,
            anchor.y + (Tree_NextRand(rng) - 0.42f) * cardLen * 0.20f,
            anchor.z + (Tree_NextRand(rng) - 0.5f) * cardLen * 0.24f};
        const float len = cardLen * (0.92f + Tree_NextRand(rng) * 0.28f);
        const float wid = cardWid * (0.90f + Tree_NextRand(rng) * 0.26f);
        const unsigned char tvByte = (unsigned char)fminf(255.0f, (0.90f + Tree_NextRand(rng) * 0.16f) * 255.0f);
        const Color tintMod = {tvByte, tvByte, tvByte, 255};
        const float rank = fminf(0.98f, fmaxf(0.02f, baseRank + (Tree_NextRand(rng) - 0.5f) * 0.16f));
        Tree_EmitSprigCard(b, orig, yaw, pitch, roll, len, wid, droop, wid * 0.26f,
                           lobe, rank, windFlex, segs, tintMod);
    }
}

static void Tree_EmitBlossomPuff(TreeMeshBuilder *b, Vector3 puffCenter, float puffRad,
                                 const TreeCanopyLobe *macroLobe, float baseRank,
                                 float windFlex, int lod, unsigned int *rng)
{
    const int cards = (lod == 0) ? 6 : (lod == 1 ? 3 : 2);
    const int segs = (lod == 0) ? 2 : 1;
    const float sizeScale = (lod == 0) ? 1.0f : ((lod == 1) ? 1.24f : 1.52f);

    for (int i = 0; i < cards; i++)
    {
        const float yaw = (float)i * (2.0f * PI / (float)cards) + (Tree_NextRand(rng) - 0.5f) * 0.45f;
        float pitch, roll, yOff, rOff;
        if (i == 0)
        {
            pitch = -0.05f + (Tree_NextRand(rng) - 0.5f) * 0.14f;
            roll = (Tree_NextRand(rng) - 0.5f) * 0.22f;
            yOff = puffRad * 0.26f;
            rOff = puffRad * 0.18f;
        }
        else if (i == 1 && cards >= 4)
        {
            pitch = 0.12f + (Tree_NextRand(rng) - 0.5f) * 0.16f;
            roll = 0.28f + (Tree_NextRand(rng) - 0.5f) * 0.18f;
            yOff = puffRad * 0.18f;
            rOff = puffRad * 0.26f;
        }
        else
        {
            pitch = -0.36f + (float)(i & 1) * 0.62f + (Tree_NextRand(rng) - 0.5f) * 0.22f;
            roll = ((i & 1) ? 0.54f : -0.54f) + (Tree_NextRand(rng) - 0.5f) * 0.20f;
            yOff = (Tree_NextRand(rng) - 0.55f) * puffRad * 0.34f;
            rOff = puffRad * (0.20f + 0.26f * Tree_NextRand(rng));
        }

        float sy, cy;
        Nature_FastSinCos(yaw, &sy, &cy);
        const Vector3 orig = {
            puffCenter.x - sy * (puffRad * 0.36f) + cy * (rOff * 0.4f),
            puffCenter.y + yOff,
            puffCenter.z - cy * (puffRad * 0.36f) - sy * (rOff * 0.4f)};
        const float len = puffRad * (1.28f + Tree_NextRand(rng) * 0.28f) * sizeScale;
        const float wid = puffRad * (1.16f + Tree_NextRand(rng) * 0.26f) * sizeScale;
        const unsigned char tvByte = (unsigned char)fminf(255.0f, (0.92f + Tree_NextRand(rng) * 0.14f) * 255.0f);
        const Color tintMod = {tvByte, tvByte, tvByte, 255};
        const float rank = fminf(0.98f, fmaxf(0.02f, baseRank + (Tree_NextRand(rng) - 0.5f) * 0.18f));
        Tree_EmitSprigCard(b, orig, yaw, pitch, roll, len, wid, 0.18f, wid * 0.28f,
                           macroLobe, rank, windFlex, segs, tintMod);
    }
}

static void Tree_BuildPeachBlossom(TreeMeshBuilder *b, TreeSkeleton *sk, int lod, unsigned int *rng)
{
    const int trunkSides = (lod == 0) ? 8 : (lod == 1 ? 6 : 4);
    const int boughSides = (lod == 0) ? 5 : 4;

    const Color barkA = {50, 32, 34, 255};
    const Color barkB = {78, 52, 50, 255};
    const Color colCore = {174, 116, 144, 255};
    const Color colTip = {255, 248, 250, 255};

    const int rings = (lod == 0) ? 9 : 6;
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
        for (int r = 0; r < 4; r++)
        {
            const float a = (float)r * (PI * 0.5f) + 0.38f + (Tree_NextRand(rng) - 0.5f) * 0.25f;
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

    const int boughCount = (lod == 2) ? 4 : 6;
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

        Tree_EmitBlossomPuff(b, (Vector3){tip.x, tip.y + 0.22f, tip.z},
                             lowerTier ? 1.18f : 1.08f, macroLobe,
                             0.25f + 0.55f * Tree_NextRand(rng), 0.82f, lod, rng);

        const int secCount = (lod == 0) ? 3 : (lod == 1 ? 2 : 1);
        for (int s = 0; s < secCount; s++)
        {
            const float st = 0.34f + 0.28f * (float)s;
            const Vector3 sOrig = Tree_EvalQuadBezier(orig, mid, tip, st);
            const float side = (s == 1) ? -1.0f : 1.0f;
            const float sAng = ang + side * (0.64f + Tree_NextRand(rng) * 0.32f);
            const float sReach = reach * (0.46f - 0.05f * (float)s);
            const float sLift = (lowerTier ? 0.52f : 0.72f) + Tree_NextRand(rng) * 0.28f;
            float ssa, sca;
            Nature_FastSinCos(sAng, &ssa, &sca);
            const Vector3 sMid = {sOrig.x + sca * sReach * 0.52f, sOrig.y + sLift * 0.70f, sOrig.z + ssa * sReach * 0.52f};
            const Vector3 sTip = {sOrig.x + sca * sReach, sOrig.y + sLift, sOrig.z + ssa * sReach};
            const float r2Base = fmaxf(0.024f, r1Base * 0.46f * (1.0f - st * 0.30f));
            Tree_BuildCurvedLimb(b, sk, sOrig, sMid, sTip, r2Base, 0.010f, (lod == 0) ? 3 : 2, 4,
                                 barkB, barkB, 0.44f, 0.72f, 0.68f, 0.92f, 2, macroLobeIdx, lowerTier ? 0.62f : 0.88f);

            if (lod == 0)
            {
                for (int tw = 0; tw < 2; tw++)
                {
                    const float twT = 0.50f + 0.42f * (float)tw;
                    const Vector3 twOrig = Tree_EvalQuadBezier(sOrig, sMid, sTip, twT);
                    const float twAng = sAng + ((tw == 0) ? 0.58f : -0.58f);
                    const float twLen = sReach * 0.44f;
                    float tsa, tca;
                    Nature_FastSinCos(twAng, &tsa, &tca);
                    const Vector3 twMid = {twOrig.x + tca * twLen * 0.5f, twOrig.y + 0.22f, twOrig.z + tsa * twLen * 0.5f};
                    const Vector3 twTip = {twOrig.x + tca * twLen, twOrig.y + 0.34f, twOrig.z + tsa * twLen};
                    Tree_BuildCurvedLimb(b, NULL, twOrig, twMid, twTip, fmaxf(0.012f, r2Base * 0.46f), 0.005f,
                                         2, 3, barkB, barkB, 0.62f, 0.80f, 0.86f, 1.0f, 3, macroLobeIdx, 0.75f);
                }
            }

            Tree_EmitBlossomPuff(b, (Vector3){sTip.x, sTip.y + 0.18f, sTip.z},
                                 lowerTier ? 1.02f : 0.96f, macroLobe,
                                 0.18f + 0.74f * Tree_NextRand(rng), 0.86f, lod, rng);
        }
    }

    const Vector3 topP = spine[rings - 1];
    Tree_EmitBlossomPuff(b, (Vector3){topP.x + 0.25f, topP.y + 2.05f, topP.z + 0.15f},
                         1.32f, macroLobe, 0.14f, 0.90f, lod, rng);
    Tree_EmitBlossomPuff(b, (Vector3){topP.x - 0.65f, topP.y + 1.65f, topP.z - 0.45f},
                         1.15f, macroLobe, 0.28f, 0.88f, lod, rng);
    Tree_EmitBlossomPuff(b, (Vector3){topP.x + 0.78f, topP.y + 1.55f, topP.z - 0.55f},
                         1.12f, macroLobe, 0.38f, 0.88f, lod, rng);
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
    const int boughSides = (lod == 0) ? 5 : 4;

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
    const Color culmBase = {44, 78, 36, 255};
    const Color culmUpper = {86, 134, 58, 255};
    const Color nodeRing = {34, 58, 26, 255};
    const Color leafCore = {36, 74, 38, 255};
    const Color leafTip = {108, 158, 72, 255};

    const int culms = (lod == 2) ? 3 : 5;
    const float ox[5] = {0.00f, 0.42f, -0.34f, 0.22f, -0.44f};
    const float oz[5] = {0.00f, 0.28f, 0.36f, -0.38f, -0.22f};
    const float hs[5] = {7.8f, 6.9f, 6.1f, 7.3f, 5.4f};
    const float lx[5] = {0.95f, -0.82f, 0.65f, 0.72f, -0.68f};
    const float lz[5] = {0.38f, 0.56f, -0.74f, -0.52f, 0.44f};

    for (int c = 0; c < culms; c++)
    {
        const int segs = (lod == 0) ? 10 : 6;
        Vector3 pts[12];
        float rads[12];
        const float baseR = 0.086f - (float)c * 0.007f;
        const float invSegs = 1.0f / (float)segs;
        for (int s = 0; s <= segs; s++)
        {
            const float t = (float)s * invSegs;
            const float bow = t * t * (0.45f + 0.55f * t);
            pts[s] = (Vector3){
                ox[c] + lx[c] * bow,
                -0.18f + hs[c] * t,
                oz[c] + lz[c] * bow};
            rads[s] = baseR * (1.0f - t * 0.62f);
        }
        Tree_SweepBranchSpline(b, pts, rads, segs + 1, culmSides, culmBase, culmUpper,
                               0.05f, 0.85f, 0.0f, 1.0f, 0, 0.16f, 4.0f, true);

        if (lod <= 1)
        {
            for (int s = 1; s < segs; s++)
            {
                const Vector3 nPts[2] = {Vector3Lerp(pts[s - 1], pts[s], 0.94f), pts[s]};
                const float nRad[2] = {rads[s] * 1.22f, rads[s] * 1.15f};
                const float t = (float)s * invSegs;
                Tree_SweepBranchSpline(b, nPts, nRad, 2, culmSides, nodeRing, nodeRing,
                                       t * 0.80f, t * 0.82f, t, t + 0.02f, 1, 0.0f, 0.0f, false);
            }
        }

        const Vector3 lobeCtr = {ox[c] + lx[c] * 0.68f, hs[c] * 0.72f, oz[c] + lz[c] * 0.68f};
        const int lobeIdx = TreeSkeleton_AddLobe(sk, lobeCtr, 1.35f, hs[c] * 0.34f, 1.35f,
                                                 0.55f, TREE_CELL_BAMBOO_FAN, leafCore, leafTip);

        for (int s = 4; s <= segs; s++)
        {
            const float t = (float)s * invSegs;
            if (t < 0.42f)
                continue;
            const int twigs = (lod == 0) ? 2 : 1;
            for (int tw = 0; tw < twigs; tw++)
            {
                const float yaw = (float)c * 1.35f + (float)s * 2.15f + (float)tw * PI + (Tree_NextRand(rng) - 0.5f) * 0.35f;
                const float tLen = (0.52f + Tree_NextRand(rng) * 0.24f) * (1.12f - t * 0.36f);
                float sy, cy;
                Nature_FastSinCos(yaw, &sy, &cy);
                const Vector3 tMid = {pts[s].x + cy * tLen * 0.55f, pts[s].y + 0.14f, pts[s].z + sy * tLen * 0.55f};
                const Vector3 tTip = {pts[s].x + cy * tLen, pts[s].y + 0.04f, pts[s].z + sy * tLen};
                if (lod == 0)
                {
                    Tree_BuildCurvedLimb(b, NULL, pts[s], tMid, tTip, 0.018f, 0.007f, 2, 4,
                                         nodeRing, culmUpper, t * 0.78f, fminf(0.95f, t * 0.90f),
                                         t, fminf(1.0f, t + 0.12f), 2, lobeIdx, t);
                }
                TreeSkeleton_AddAnchor(sk, Vector3Lerp(pts[s], tTip, 0.42f), Vector3Subtract(tTip, pts[s]),
                                       0.012f, t, fminf(0.95f, t * 0.88f), 2, lobeIdx);
            }
        }
    }

    for (int ai = 0; ai < sk->anchorCount; ai++)
    {
        const TreeTwigAnchor *a = &sk->anchors[ai];
        const TreeCanopyLobe *lobe = &sk->lobes[a->lobeGroup];
        const float baseYaw = atan2f(a->dir.x, a->dir.z);
        const int sprays = (lod == 0) ? 2 : 1;
        for (int f = 0; f < sprays; f++)
        {
            const float yaw = baseYaw + ((f == 0) ? 0.28f : -0.32f) + (Tree_NextRand(rng) - 0.5f) * 0.30f;
            const float pitch = 0.12f + (float)f * 0.26f + (Tree_NextRand(rng) - 0.5f) * 0.18f;
            const float roll = ((f & 1) ? 0.48f : -0.48f) + (Tree_NextRand(rng) - 0.5f) * 0.18f;
            const float rank = fminf(0.97f, fmaxf(0.04f, 0.12f + 0.80f * Tree_NextRand(rng)));
            Tree_EmitSprigCard(b, a->pos, yaw, pitch, roll,
                               1.08f + Tree_NextRand(rng) * 0.24f, 0.72f + Tree_NextRand(rng) * 0.18f,
                               0.38f, 0.16f, lobe, rank, fminf(0.98f, a->compliance + 0.12f),
                               lod == 0 ? 2 : 1, WHITE);
        }
    }
}

static void Tree_BuildWeepingWillow(TreeMeshBuilder *b, TreeSkeleton *sk, int lod, unsigned int *rng)
{
    const int trunkSides = (lod == 0) ? 8 : (lod == 1 ? 6 : 4);
    const int boughSides = (lod == 0) ? 5 : 4;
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
                                                2.65f, 1.35f, 2.65f, 0.78f, TREE_CELL_OAK_BROADLEAF, leafCore, leafTip);

    const int boughs = (lod == 2) ? 4 : 6;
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

        if (lod <= 1)
        {
            for (int sd = -1; sd <= 1; sd += 2)
            {
                const float fAng = ang + (float)sd * 0.46f;
                float fsa, fca;
                Nature_FastSinCos(fAng, &fsa, &fca);
                const Vector3 fOrig = Tree_EvalQuadBezier(orig, mid, tip, 0.48f);
                const Vector3 fMid = {fOrig.x + fca * 0.95f, fOrig.y + 0.55f, fOrig.z + fsa * 0.95f};
                const Vector3 fTip = {fOrig.x + fca * 1.65f, fOrig.y - 0.12f, fOrig.z + fsa * 1.65f};
                Tree_BuildCurvedLimb(b, sk, fOrig, fMid, fTip, 0.075f, 0.018f, 3, 4,
                                     barkB, barkB, 0.48f, 0.76f, 0.72f, 0.96f, 2, crownLobeIdx, 0.78f);
            }
        }

        Tree_EmitVolumetricSprigTuft(b, (Vector3){mid.x, mid.y + 0.25f, mid.z}, ang,
                                     1.15f, 1.05f, 0.28f, &sk->lobes[capLobeIdx],
                                     0.20f + 0.50f * Tree_NextRand(rng), 0.74f, lod, rng);

        const int curtains = (lod == 0) ? 7 : (lod == 1 ? 4 : 2);
        const float invCurtains = (curtains > 1) ? (1.0f / (float)(curtains - 1)) : 0.0f;
        for (int c = 0; c < curtains; c++)
        {
            const float frac = 0.22f + 0.78f * ((float)c * invCurtains);
            Vector3 anc = Tree_EvalQuadBezier(orig, mid, tip, frac);
            anc.y += 0.22f;
            const float rank = fminf(0.98f, fmaxf(0.05f, 0.12f + 0.82f * Tree_NextRand(rng)));
            Tree_EmitSprigCard(b, anc, ang + (Tree_NextRand(rng) - 0.5f) * 0.75f, 1.34f,
                               (Tree_NextRand(rng) - 0.5f) * 0.65f,
                               2.45f + Tree_NextRand(rng) * 0.95f, 0.88f, 0.12f, 0.14f,
                               &sk->lobes[crownLobeIdx], rank, 0.92f, lod == 0 ? 2 : 1, WHITE);
        }
    }
    Tree_EmitVolumetricSprigTuft(b, (Vector3){0.55f, 4.95f, 0.25f}, 0.5f, 1.35f, 1.25f, 0.24f,
                                 &sk->lobes[capLobeIdx], 0.35f, 0.80f, lod, rng);
}

// Unified Sympodial Deciduous & Deadwood Builder:
// Covers MEADOW_OAK, MEADOW_BIRCH, FROSTED_BIRCH, ARID_ACACIA, FROZEN_DEADWOOD
static void Tree_BuildSympodialTree(TreeMeshBuilder *b, TreeSkeleton *sk, MapTreeArchetype archetype, int lod, unsigned int *rng)
{
    const bool isPeach = (archetype == MAP_TREE_PEACH_BLOSSOM);
    const bool isBirch = (archetype == MAP_TREE_MEADOW_BIRCH || archetype == MAP_TREE_FROSTED_BIRCH);
    const bool isFrosted = (archetype == MAP_TREE_FROSTED_BIRCH);
    const bool isAcacia = (archetype == MAP_TREE_ARID_ACACIA);
    const bool isDead = (archetype == MAP_TREE_FROZEN_DEADWOOD);

    const int trunkSides = (lod == 0) ? 8 : (lod == 1 ? 6 : 4);
    const int boughSides = (lod == 0) ? 5 : 4;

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
                                            : (isAcacia ? TREE_CELL_WILLOW_WHIP : TREE_CELL_OAK_BROADLEAF));

    const Color colCore = isPeach ? (Color){176, 82, 118, 255}
                                  : (isFrosted ? (Color){168, 108, 42, 255}
                                               : (isAcacia ? (Color){84, 96, 46, 255}
                                                           : (isBirch ? (Color){66, 114, 48, 255}
                                                                      : (Color){44, 88, 42, 255})));
    const Color colTip = isPeach ? (Color){255, 206, 224, 255}
                                 : (isFrosted ? (Color){248, 194, 96, 255}
                                              : (isAcacia ? (Color){174, 182, 92, 255}
                                                          : (isBirch ? (Color){164, 218, 104, 255}
                                                                     : (Color){126, 188, 82, 255})));

    const float trunkH = isBirch ? 6.8f : (isAcacia ? 2.6f : (isPeach ? 3.2f : (isDead ? 4.4f : 3.5f)));
    const float baseR = isBirch ? 0.22f : (isAcacia ? 0.28f : (isPeach ? 0.34f : (isDead ? 0.38f : 0.42f)));
    const int rings = (lod == 0) ? 9 : 6;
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
        for (int r = 0; r < 4; r++)
        {
            const float a = (float)r * (PI * 0.5f) + 0.40f + (Tree_NextRand(rng) - 0.5f) * 0.30f;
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

    const int primaryCount = (lod == 2) ? 4 : (isBirch ? 8 : (isAcacia ? 5 : 6));
    for (int i = 0; i < primaryCount; i++)
    {
        const float frac = (float)i / (float)(primaryCount > 1 ? primaryCount - 1 : 1);
        const float tTrunk = isBirch ? (0.34f + frac * 0.54f) : (0.58f + frac * 0.40f);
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
            orig.x + ca * reach * 0.50f + (Tree_NextRand(rng) - 0.5f) * 0.28f,
            orig.y + lift * (isAcacia ? 0.76f : 0.58f),
            orig.z + sa * reach * 0.50f + (Tree_NextRand(rng) - 0.5f) * 0.28f};
        const Vector3 tip = {
            orig.x + ca * reach,
            orig.y + lift * (isAcacia ? 0.94f : 1.04f),
            orig.z + sa * reach};

        const float r1Base = fmaxf(0.055f, rParent * 0.64f);
        const float r1Tip = fmaxf(0.024f, r1Base * 0.36f);

        const float lobeRX = isAcacia ? 1.65f : (isBirch ? 1.15f : (isPeach ? 1.38f : 1.52f));
        const float lobeRY = isAcacia ? 0.56f : (isBirch ? 1.05f : (isPeach ? 0.96f : 1.12f));
        const int lobeIdx = TreeSkeleton_AddLobe(sk, (Vector3){(mid.x + tip.x) * 0.5f, tip.y + lobeRY * 0.22f, (mid.z + tip.z) * 0.5f},
                                                 lobeRX, lobeRY, lobeRX, 0.76f, leafCell, colCore, colTip);

        Tree_BuildCurvedLimb(b, sk, orig, mid, tip, r1Base, r1Tip, (lod == 0) ? 5 : 3, boughSides,
                             barkA, barkB, 0.20f + frac * 0.14f, 0.48f + frac * 0.16f,
                             0.42f, 0.76f, 1, lobeIdx, 0.42f + frac * 0.48f);

        const int secCount = (lod == 0) ? 3 : (lod == 1 ? 2 : 0);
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
                    const float twAng = sAng + ((tw == 0) ? 0.64f : -0.64f) + (Tree_NextRand(rng) - 0.5f) * 0.30f;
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
                                             isAcacia ? 1.85f : (isBirch ? 1.15f : 1.55f),
                                             isAcacia ? 0.58f : 1.15f,
                                             isAcacia ? 1.85f : (isBirch ? 1.15f : 1.55f),
                                             0.78f, leafCell, colCore, colTip);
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

    float cardLen = isPeach ? 0.86f : (isBirch ? 0.82f : (isAcacia ? 0.96f : 0.94f));
    float cardWid = isPeach ? 0.82f : (isBirch ? 0.74f : (isAcacia ? 0.92f : 0.88f));
    const float droop = isBirch ? 0.28f : (isAcacia ? 0.12f : 0.20f);
    if (lod == 1)
    {
        cardLen *= 1.22f;
        cardWid *= 1.20f;
    }
    if (lod == 2)
    {
        cardLen *= 1.55f;
        cardWid *= 1.52f;
    }

    for (int ai = 0; ai < sk->anchorCount; ai++)
    {
        const TreeTwigAnchor *a = &sk->anchors[ai];
        const TreeCanopyLobe *lobe = &sk->lobes[a->lobeGroup];
        const float baseYaw = atan2f(a->dir.x, a->dir.z);
        const float baseRank = fminf(0.96f, fmaxf(0.05f, (a->order >= 3 ? 0.45f : 0.15f) + 0.48f * Tree_NextRand(rng)));
        const float scaleByOrder = (a->order >= 3) ? 0.84f : 1.04f;
        Tree_EmitVolumetricSprigTuft(b, a->pos, baseYaw,
                                     cardLen * scaleByOrder, cardWid * scaleByOrder, droop,
                                     lobe, baseRank, fminf(0.98f, a->compliance + 0.16f), lod, rng);
    }
}

static Mesh Tree_BuildArchetypeMesh(MapTreeArchetype archetype, int lod)
{
    TreeMeshBuilder b = {0};
    if (!TreeBuilder_Init(&b, lod == 0 ? 12288 : (lod == 1 ? 4096 : 1536)))
        return (Mesh){0};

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

    MemFree(sk);
    Mesh mesh = TreeBuilder_ToMesh(&b);
    TreeBuilder_Free(&b);
    return mesh;
}

static Shader s_treeShader = {0};
static Shader s_treeShadowShader = {0};
static unsigned int s_treeShaderId = 0;
static unsigned int s_treeShadowShaderId = 0;
static int s_treeLocInstTex = -1;
static int s_treeLocAtlasTex = -1;
static int s_treeLocDrawDistSq = -1;
static int s_treeLocBaseOffset = -1;
static int s_treeLocSnowAmount = -1;
static int s_treeLocGlobalDryness = -1;
static int s_treeLocGlobalScorch = -1;
static int s_treeLocLodFade = -1;
static int s_treeShadowLocInstTex = -1;
static int s_treeShadowLocAtlasTex = -1;
static int s_treeShadowLocBaseOffset = -1;
static int s_treeShadowLocGlobalDryness = -1;
static int s_treeShadowLocGlobalScorch = -1;

// Tracks live shader IDs so hot-reloads re-bind uniform locations cleanly and transient failures recover.
static Shader Tree_GetShader(void)
{
    s_treeShader = ResourceManager_LoadShader("maps/toolkit/shaders/tree_instanced.vs",
                                              "maps/toolkit/shaders/tree_foliage.fs");
    if (s_treeShader.id != 0 && s_treeShaderId != s_treeShader.id)
    {
        s_treeLocInstTex = GetShaderLocation(s_treeShader, "u_treeInstanceTex");
        s_treeLocAtlasTex = GetShaderLocation(s_treeShader, "u_treeFoliageAtlas");
        s_treeLocDrawDistSq = GetShaderLocation(s_treeShader, "u_treeDrawDistSq");
        s_treeLocBaseOffset = GetShaderLocation(s_treeShader, "u_instanceBaseOffset");
        s_treeLocSnowAmount = GetShaderLocation(s_treeShader, "u_treeSnowAmount");
        s_treeLocGlobalDryness = GetShaderLocation(s_treeShader, "u_treeGlobalDryness");
        s_treeLocGlobalScorch = GetShaderLocation(s_treeShader, "u_treeGlobalScorch");
        s_treeLocLodFade = GetShaderLocation(s_treeShader, "u_treeLodFade");
        s_treeShaderId = s_treeShader.id;
    }

    s_treeShadowShader = ResourceManager_LoadShader("maps/toolkit/shaders/tree_shadow_instanced.vs",
                                                    "maps/toolkit/shaders/tree_shadow.fs");
    if (s_treeShadowShader.id != 0 && s_treeShadowShaderId != s_treeShadowShader.id)
    {
        s_treeShadowLocInstTex = GetShaderLocation(s_treeShadowShader, "u_treeInstanceTex");
        s_treeShadowLocAtlasTex = GetShaderLocation(s_treeShadowShader, "u_treeFoliageAtlas");
        s_treeShadowLocBaseOffset = GetShaderLocation(s_treeShadowShader, "u_instanceBaseOffset");
        s_treeShadowLocGlobalDryness = GetShaderLocation(s_treeShadowShader, "u_treeGlobalDryness");
        s_treeShadowLocGlobalScorch = GetShaderLocation(s_treeShadowShader, "u_treeGlobalScorch");
        s_treeShadowShaderId = s_treeShadowShader.id;
    }

    if (s_treeFoliageAtlas.id == 0)
        Tree_GetFoliageAtlas();
    return s_treeShader;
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

static float Nature_CasterSeismicAmplitude(void)
{
    Vector4 params, profile;
    MapManager_GetGroundWaveParams(NULL, &params, &profile);
    return (profile.w > 0.5f && params.z > 0.0001f) ? params.z : 0.0f;
}

typedef struct
{
    Texture2D textures[MAP_TREE_ARCHETYPE_COUNT];
    NatureCasterMeshBounds meshBounds[MAP_TREE_ARCHETYPE_COUNT][2];
} TreeShadowState;

static bool Nature_UseLegacyCasterPath(void)
{
    static int legacy = -1;
    if (legacy < 0)
    {
        const char *path = getenv("WUXING_VEGETATION_SHADOW_PATH");
        legacy = path && strcmp(path, "legacy") == 0;
    }
    return legacy != 0;
}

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

MapTreeSystem MapProp_CreateTreeSystem(const MapTreePlacement *placements, int count,
                                       const MapGroundSurface *ground, Vector3 worldCenter,
                                       float drawDistance)
{
    MapTreeSystem sys = {0};
    sys.drawDistance = (drawDistance > 10.0f) ? drawDistance : 180.0f;
    sys.lod0Distance = 40.0f;
    sys.lod1Distance = 88.0f;
    sys.snowCoverage = -1.0f;
    sys.globalDryness = 0.0f;
    sys.globalScorch = 0.0f;
    if (!placements || count <= 0 || (size_t)count > UINT_MAX / sizeof(MapTreePlacement))
        return sys;

    Shader sh = Tree_GetShader();
    if (sh.id == 0)
        return sys;
    TreeShadowState *shadow = Nature_UseLegacyCasterPath() ? NULL : MemAlloc((unsigned int)sizeof(*shadow));
    if (shadow)
        *shadow = (TreeShadowState){0};
    sys.shadowState = shadow;

    sys.placements = (MapTreePlacement *)MemAlloc((unsigned int)count * (unsigned int)sizeof(MapTreePlacement));
    if (sys.placements)
    {
        for (int i = 0; i < count; i++)
        {
            MapTreePlacement p = placements[i];
            if (ground && ground->ready)
            {
                Vector3 sp = {0}, sn = {0};
                if (MapProp_SampleGroundSurface(ground, worldCenter, p.position.x, p.position.z, &sp, &sn))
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
        for (int lod = 0; lod < 3; lod++)
        {
            Mesh m = Tree_BuildArchetypeMesh((MapTreeArchetype)a, lod);
            if (m.vertexCount <= 0)
            {
                allLodsOk = false;
                break;
            }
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
            for (int lod = 0; lod < 3; lod++)
            {
                UnloadModel(sys.models[a][lod]);
                sys.models[a][lod] = (Model){0};
            }
            continue;
        }
        memset(allPx, 0, allFloats * sizeof(float));
        memset(visPx, 0, visFloats * sizeof(float));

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
            allPx[b + 3] = p->rotationDeg * DEG2RAD;
            allPx[b + 4] = (p->scaleXZ > 0.1f) ? p->scaleXZ : 1.0f;
            allPx[b + 5] = (p->scaleY > 0.1f) ? p->scaleY : 1.0f;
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
                }
            }
        }
        else
        {
            MemFree(allPx);
            MemFree(visPx);
            for (int lod = 0; lod < 3; lod++)
            {
                UnloadModel(sys.models[a][lod]);
                sys.models[a][lod] = (Model){0};
            }
        }
    }

    sys.ready = true;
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
    unsigned char lodMask; // bit 0 = LOD0, bit 1 = LOD1, bit 2 = LOD2
} TreeVisEntry;

static TreeVisEntry *s_treeVisScratch = NULL;
static int s_treeVisScratchCap = 0;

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

    const TreeCameraBasis camBasis = Tree_MakeCameraBasis(cam, sys->drawDistance + 28.0f);
    const float fdx = cam.position.x - cam.target.x;
    const float fdz = cam.position.z - cam.target.z;
    const float focalDist = sqrtf(fdx * fdx + fdz * fdz);
    const float zoomFactor = (cam.projection == CAMERA_ORTHOGRAPHIC)
                                 ? 1.0f
                                 : (tanf(22.5f * DEG2RAD) / fmaxf(tanf(cam.fovy * 0.5f * DEG2RAD), 0.15f));
    const float lod0Dist = focalDist + sys->lod0Distance * zoomFactor;
    const float lod1Dist = fmaxf(lod0Dist + 8.0f, focalDist + sys->lod1Distance * zoomFactor);
    const float fadeHalf = 3.0f; // 6m Bayer screen-door cross-fade band
    const float drawDistSq = sys->drawDistance * sys->drawDistance;
    const float lod0Lo = fmaxf(0.0f, lod0Dist - fadeHalf);
    const float lod0Hi = lod0Dist + fadeHalf;
    const float lod1Lo = fmaxf(0.0f, lod1Dist - fadeHalf);
    const float lod1Hi = lod1Dist + fadeHalf;
    const float lod0LoSq = lod0Lo * lod0Lo;
    const float lod0HiSq = lod0Hi * lod0Hi;
    const float lod1LoSq = lod1Lo * lod1Lo;
    const float lod1HiSq = lod1Hi * lod1Hi;

    sys->effectiveLod0Dist = lod0Dist;
    sys->effectiveLod1Dist = lod1Dist;

    const float camX = cam.position.x;
    const float camY = cam.position.y;
    const float camZ = cam.position.z;

    for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
    {
        const int n = sys->instanceCounts[a];
        if (!sys->modelLoaded[a] || n <= 0 || !sys->allTexels[a] || !sys->visibleTexels[a] || sys->instanceTextures[a].id == 0)
            continue;
        if (!Tree_EnsureVisScratch(n))
            continue;

        const float *restrict allSrc = sys->allTexels[a];
        TreeVisEntry *restrict vis = s_treeVisScratch;
        int visCount = 0;
        int counts[3] = {0, 0, 0};
        unsigned int h = 2166136261u;

        for (int i = 0; i < n; i++)
        {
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
            const float boundR = ((sxz > sy) ? sxz : sy) * 5.2f;
            const Vector3 center = {px, py + sy * 3.5f, pz};
            if (!Tree_SphereInCameraView(&camBasis, center, boundR))
                continue;

            unsigned char mask = 0u;
            if (dSq <= lod0HiSq)
            {
                mask |= 1u;
                counts[0]++;
            }
            if (dSq >= lod0LoSq && dSq <= lod1HiSq)
            {
                mask |= 2u;
                counts[1]++;
            }
            if (dSq >= lod1LoSq)
            {
                mask |= 4u;
                counts[2]++;
            }
            if (mask != 0u)
            {
                vis[visCount++] = (TreeVisEntry){i, mask};
                h = (h ^ (((unsigned int)i << 3u) | (unsigned int)mask)) * 16777619u;
            }
        }

        const int maxInstCap = (sys->texWidth[a] * sys->texHeight[a]) / 2;
        int totalVis = counts[0] + counts[1] + counts[2];
        if (totalVis > maxInstCap)
        {
            // Safety clamp against extreme FOV overlap so writes can never exceed instanceTextures bounds.
            if (counts[2] > 0)
            {
                const int excess = totalVis - maxInstCap;
                counts[2] = (counts[2] > excess) ? (counts[2] - excess) : 0;
                totalVis = counts[0] + counts[1] + counts[2];
            }
            if (totalVis > maxInstCap && counts[1] > 0)
            {
                const int excess = totalVis - maxInstCap;
                counts[1] = (counts[1] > excess) ? (counts[1] - excess) : 0;
                totalVis = counts[0] + counts[1] + counts[2];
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
        sys->lodCounts[a][0] = counts[0];
        sys->lodCounts[a][1] = counts[1];
        sys->lodCounts[a][2] = counts[2];

        if (totalVis <= 0)
            continue;

        h = Nature_HashU32(h ^ ((unsigned int)counts[0] * 73856093u) ^
                           ((unsigned int)counts[1] * 19349663u) ^
                           ((unsigned int)counts[2] * 83492791u));
        if (h == 0u)
            h = 1u;

        if (h != sys->lastUploadedHash[a])
        {
            float *restrict dstTex = sys->visibleTexels[a];
            int writeIdx[3] = {sys->lodOffsets[a][0], sys->lodOffsets[a][1], sys->lodOffsets[a][2]};
            const int endIdx[3] = {
                sys->lodOffsets[a][0] + counts[0],
                sys->lodOffsets[a][1] + counts[1],
                sys->lodOffsets[a][2] + counts[2]};

            for (int vi = 0; vi < visCount; vi++)
            {
                const float *src = allSrc + (size_t)vis[vi].index * 8u;
                const unsigned char mask = vis[vi].lodMask;
                if ((mask & 1u) && writeIdx[0] < endIdx[0])
                    memcpy(dstTex + (size_t)(writeIdx[0]++) * 8u, src, 8u * sizeof(float));
                if ((mask & 2u) && writeIdx[1] < endIdx[1])
                    memcpy(dstTex + (size_t)(writeIdx[1]++) * 8u, src, 8u * sizeof(float));
                if ((mask & 4u) && writeIdx[2] < endIdx[2])
                    memcpy(dstTex + (size_t)(writeIdx[2]++) * 8u, src, 8u * sizeof(float));
            }

            int rowsToUpload = (totalVis * 2 + 511) / 512;
            if (rowsToUpload < 1)
                rowsToUpload = 1;
            if (rowsToUpload > sys->texHeight[a])
                rowsToUpload = sys->texHeight[a];
            const Rectangle rec = {0.0f, 0.0f, 512.0f, (float)rowsToUpload};
            UpdateTextureRec(sys->instanceTextures[a], rec, dstTex);
            sys->lastUploadedHash[a] = h;
        }
    }
    sys->preparedThisFrame = true;
}

static inline void Tree_DrawMeshInstanced(const Mesh *mesh, int count)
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

void MapProp_DrawTreeSystem(const MapTreeSystem *sys, float time, Vector2 windDirection, float windStrength)
{
    if (!sys || !sys->ready)
        return;

    Shader sh = Tree_GetShader();
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault())
        return;

    Nature_BeginWindReceiverShader(sh);
    Nature_UpdateShader(sh, time, windDirection, windStrength,
                        false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
    MapShadow_UpdateShader(sh);
    rlDisableBackfaceCulling();

    const float distSq = sys->drawDistance * sys->drawDistance;
    const float gDry = sys->globalDryness;
    const float gSco = sys->globalScorch;
    if (s_treeLocDrawDistSq >= 0)
        SetShaderValue(sh, s_treeLocDrawDistSq, &distSq, SHADER_UNIFORM_FLOAT);
    if (s_treeLocGlobalDryness >= 0)
        SetShaderValue(sh, s_treeLocGlobalDryness, &gDry, SHADER_UNIFORM_FLOAT);
    if (s_treeLocGlobalScorch >= 0)
        SetShaderValue(sh, s_treeLocGlobalScorch, &gSco, SHADER_UNIFORM_FLOAT);
    if (s_treeLocInstTex >= 0)
    {
        int unit0 = 0;
        SetShaderValue(sh, s_treeLocInstTex, &unit0, SHADER_UNIFORM_INT);
    }

    const Texture2D atlas = Tree_GetFoliageAtlas();
    const bool atlasBound = (s_treeLocAtlasTex >= 0 && atlas.id != 0);
    if (atlasBound)
    {
        int unit6 = 6;
        rlActiveTextureSlot(6);
        rlEnableTexture(atlas.id);
        SetShaderValue(sh, s_treeLocAtlasTex, &unit6, SHADER_UNIFORM_INT);
        rlActiveTextureSlot(0);
    }

    const Matrix mvp = MatrixMultiply(MatrixMultiply(rlGetMatrixTransform(), rlGetMatrixModelview()), rlGetMatrixProjection());
    SetShaderValueMatrix(sh, sh.locs[SHADER_LOC_MATRIX_MVP], mvp);

    const float globalSnow = MapProp_GetSnow();
    const float eLod0 = (sys->effectiveLod0Dist > 1.0f) ? sys->effectiveLod0Dist : sys->lod0Distance;
    const float eLod1 = (sys->effectiveLod1Dist > 1.0f) ? sys->effectiveLod1Dist : sys->lod1Distance;
    float lastSnowAmt = -1.0f;

    for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
    {
        if (!sys->modelLoaded[a] || sys->instanceCounts[a] <= 0 || sys->instanceTextures[a].id == 0)
            continue;
        const int totalVis = sys->lodCounts[a][0] + sys->lodCounts[a][1] + sys->lodCounts[a][2];
        if (totalVis <= 0)
            continue;

        const float snowAmt = (sys->snowCoverage >= 0.0f)
                                  ? sys->snowCoverage
                                  : (Tree_IsSnowArchetype(a) ? fmaxf(0.70f, globalSnow) : (globalSnow * 0.55f));
        if (s_treeLocSnowAmount >= 0 && snowAmt != lastSnowAmt)
        {
            SetShaderValue(sh, s_treeLocSnowAmount, &snowAmt, SHADER_UNIFORM_FLOAT);
            lastSnowAmt = snowAmt;
        }

        rlActiveTextureSlot(0);
        rlEnableTexture(sys->instanceTextures[a].id);
        for (int lod = 0; lod < 3; lod++)
        {
            const int count = sys->lodCounts[a][lod];
            if (count <= 0)
                continue;
            const int offset = sys->lodOffsets[a][lod];
            if (s_treeLocBaseOffset >= 0)
                SetShaderValue(sh, s_treeLocBaseOffset, &offset, SHADER_UNIFORM_INT);
            if (s_treeLocLodFade >= 0)
            {
                float lodFade[4] = {eLod0, eLod1, 3.0f, (float)lod};
                SetShaderValue(sh, s_treeLocLodFade, lodFade, SHADER_UNIFORM_VEC4);
            }
            Tree_DrawMeshInstanced(&sys->models[a][lod].meshes[0], count);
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
                               float maxBend, float seismicAmplitude)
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
    const float radius = meshBounds.radiusXZ * src[4] + 0.4f * maxBend + tiltPad;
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

    Tree_GetShader();
    Shader sh = s_treeShadowShader;
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault())
        return;

    Nature_BeginWindReceiverShader(sh);
    Nature_UpdateShadowShader(sh, time, windDirection, windStrength,
                              false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
    rlDisableBackfaceCulling();

    const float gDry = sys->globalDryness;
    const float gSco = sys->globalScorch;
    if (s_treeShadowLocGlobalDryness >= 0)
        SetShaderValue(sh, s_treeShadowLocGlobalDryness, &gDry, SHADER_UNIFORM_FLOAT);
    if (s_treeShadowLocGlobalScorch >= 0)
        SetShaderValue(sh, s_treeShadowLocGlobalScorch, &gSco, SHADER_UNIFORM_FLOAT);
    if (s_treeShadowLocInstTex >= 0)
    {
        int unit0 = 0;
        SetShaderValue(sh, s_treeShadowLocInstTex, &unit0, SHADER_UNIFORM_INT);
    }

    const Texture2D atlas = Tree_GetFoliageAtlas();
    const bool atlasBound = (s_treeShadowLocAtlasTex >= 0 && atlas.id != 0);
    if (atlasBound)
    {
        int unit6 = 6;
        rlActiveTextureSlot(6);
        rlEnableTexture(atlas.id);
        SetShaderValue(sh, s_treeShadowLocAtlasTex, &unit6, SHADER_UNIFORM_INT);
        rlActiveTextureSlot(0);
    }

    const Matrix mvp = EnvShadow_GetLightVP();
    SetShaderValueMatrix(sh, sh.locs[SHADER_LOC_MATRIX_MVP], mvp);
    const TreeShadowState *shadow = sys->shadowState;
    const MapPropViewFrustum frustum = Nature_CasterFrustum(mvp);
    const float seismicAmplitude = Nature_CasterSeismicAmplitude();
    const float maxBend = 0.90f + fabsf(s_natureWindImpactStrength);
    const float lodDistance = sys->preparedThisFrame ? sys->effectiveLod1Dist : sys->lod1Distance;
    const float lodDistanceSq = lodDistance * lodDistance;
    NatureCasterCounters counters = {0};

    for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
    {
        if (!sys->modelLoaded[a] || sys->instanceCounts[a] <= 0 || sys->instanceTextures[a].id == 0)
            continue;
        if (shadow && shadow->textures[a].id != 0 && s_treeShadowLocBaseOffset >= 0)
        {
            rlActiveTextureSlot(0);
            rlEnableTexture(shadow->textures[a].id);
            const int count = sys->instanceCounts[a];
            int first = 0;
            int runLod = 0;
            for (int i = 0; i <= count; i++)
            {
                // Flush the final run with a sentinel. Each source record is
                // classified once, so the visible LOD fade cannot duplicate it.
                const int lod = i < count ? Tree_ClassifyCaster(sys->allTexels[a] + (size_t)i * 8u,
                    shadow->meshBounds[a], &frustum, camera.position, lodDistanceSq,
                    maxBend, seismicAmplitude) : 0;
                if (lod == runLod)
                    continue;
                if (runLod != 0)
                {
                    SetShaderValue(sh, s_treeShadowLocBaseOffset, &first, SHADER_UNIFORM_INT);
                    Tree_DrawMeshInstanced(&sys->models[a][runLod].meshes[0], i - first);
                    counters.lightSpace += (unsigned int)(i - first);
                    counters.draws++;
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

        // Cast shadows with LOD1 for close/mid trees and lightweight LOD2 for distant trees (~65% fewer shadow tris).
        if (nearMidCount > 0)
        {
            int offset = 0;
            if (s_treeShadowLocBaseOffset >= 0)
                SetShaderValue(sh, s_treeShadowLocBaseOffset, &offset, SHADER_UNIFORM_INT);
            Tree_DrawMeshInstanced(&sys->models[a][1].meshes[0], nearMidCount);
            counters.fallback += (unsigned int)nearMidCount;
            counters.draws++;
        }
        if (farCount > 0)
        {
            int offset = sys->lodOffsets[a][2];
            if (s_treeShadowLocBaseOffset >= 0)
                SetShaderValue(sh, s_treeShadowLocBaseOffset, &offset, SHADER_UNIFORM_INT);
            Tree_DrawMeshInstanced(&sys->models[a][2].meshes[0], farCount);
            counters.fallback += (unsigned int)farCount;
            counters.draws++;
        }
    }
    if (Nature_ShouldTraceCasters())
        Nature_TraceCasters("tree", counters);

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
        const float trunkR = (p->archetype == MAP_TREE_BAMBOO)                                                   ? (0.45f * sxz)
                             : (p->archetype == MAP_TREE_MEADOW_BIRCH || p->archetype == MAP_TREE_FROSTED_BIRCH) ? (0.30f * sxz)
                                                                                                                 : (0.48f * sxz);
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
    return 3.2f * ((tree->scaleXZ > 0.1f) ? tree->scaleXZ : 1.0f);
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
    TreeShadowState *shadow = sys->shadowState;
    for (int a = 0; a < MAP_TREE_ARCHETYPE_COUNT; a++)
    {
        if (shadow && shadow->textures[a].id != 0)
            UnloadTexture(shadow->textures[a]);
        if (sys->modelLoaded[a])
        {
            for (int lod = 0; lod < 3; lod++)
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
        sys->instanceCounts[a] = 0;
        sys->lodOffsets[a][0] = sys->lodOffsets[a][1] = sys->lodOffsets[a][2] = 0;
        sys->lodCounts[a][0] = sys->lodCounts[a][1] = sys->lodCounts[a][2] = 0;
        sys->lastUploadedHash[a] = 0u;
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
