// Rock props (one mesh/texture set, many placements) — plain-textured or
// prop_lit (maps/toolkit/prop_lit.h) depending on whether normal/roughness
// paths are given. #include'd once from map_props.c — not a standalone
// translation unit.
#include <float.h>

static inline float Rock_Smoothstep(float edge0, float edge1, float x)
{
    const float span = edge1 - edge0;
    if (!(span > 1e-6f))
        return (x >= edge0) ? 1.0f : 0.0f;
    float t = (x - edge0) / span;
    t = (t > 0.0f) ? ((t < 1.0f) ? t : 1.0f) : 0.0f;
    return t * t * (3.0f - 2.0f * t);
}

static inline float Rock_Mix(float a, float b, float t)
{
    return a + (b - a) * t;
}

static inline int32_t Rock_FastFloorI32(float v)
{
    if (!isfinite(v) || v < -2147483000.0f || v > 2147483000.0f)
        return 0;
    return (int32_t)floorf(v);
}

// --- Geodesic Icosahedron Mesh Generator (Zero Polar Singularities) ---
typedef struct
{
    unsigned int key;
    int mid;
} RockEdgeMidpoint;

static inline Vector3 Rock_VNorm(Vector3 v)
{
    const float lenSq = v.x * v.x + v.y * v.y + v.z * v.z;
    if (lenSq > 1e-12f)
    {
        const float inv = 1.0f / sqrtf(lenSq);
        return (Vector3){v.x * inv, v.y * inv, v.z * inv};
    }
    return (Vector3){0.0f, 1.0f, 0.0f};
}

static int Rock_GetMidpoint(int v1, int v2, Vector3 *verts, int *vCount,
                            RockEdgeMidpoint *hashTable, int hashMask)
{
    const unsigned int a = (unsigned int)(v1 < v2 ? v1 : v2);
    const unsigned int b = (unsigned int)(v1 < v2 ? v2 : v1);
    const unsigned int key = (a << 16u) | b;
    unsigned int h = (key * 2654435761u) & (unsigned int)hashMask;

    while (hashTable[h].key != 0u)
    {
        if (hashTable[h].key == key)
            return hashTable[h].mid;
        h = (h + 1u) & (unsigned int)hashMask;
    }

    const int midIdx = (*vCount)++;
    const Vector3 p1 = verts[a];
    const Vector3 p2 = verts[b];
    const Vector3 m = {(p1.x + p2.x) * 0.5f, (p1.y + p2.y) * 0.5f, (p1.z + p2.z) * 0.5f};
    verts[midIdx] = Rock_VNorm(m);

    hashTable[h].key = key;
    hashTable[h].mid = midIdx;
    return midIdx;
}

// Unit directions intersect a rounded set of fracture planes. A single radial
// distance per direction keeps each shell closed and the two LODs registered.
typedef struct
{
    Vector3 extent;
    float rounding, taper, dip, chip;
    int sides;
} RockProfile;

static const RockProfile kRockProfiles[MAP_ROCK_ARCHETYPE_COUNT] = {
    //                                 X     Y     Z      bevel  taper  dip   chip  sides
    [MAP_ROCK_BOULDER]     = {{1.14f,0.93f,0.94f}, 0.15f,0.09f,0.20f,0.14f, 6},
    [MAP_ROCK_CRAG]        = {{1.04f,1.66f,0.76f}, 0.07f,0.32f,0.22f,0.18f, 5},
    [MAP_ROCK_RIVER_STONE] = {{1.10f,0.46f,0.83f}, 0.44f,0.03f,0.05f,0.01f, 8},
    [MAP_ROCK_GRANITE]     = {{1.12f,0.95f,0.92f}, 0.095f,0.10f,0.18f,0.14f, 5},
    [MAP_ROCK_BASALT]      = {{1.02f,1.10f,0.94f}, 0.045f,0.06f,0.08f,0.09f, 6},
    [MAP_ROCK_SANDSTONE]   = {{1.22f,0.63f,0.94f}, 0.13f,0.16f,0.14f,0.09f, 5},
    [MAP_ROCK_LIMESTONE]   = {{1.02f,1.32f,0.86f}, 0.12f,0.22f,0.23f,0.17f, 6},
    [MAP_ROCK_OBSIDIAN]    = {{1.06f,1.42f,0.69f}, 0.03f,0.53f,0.25f,0.13f, 4},
    [MAP_ROCK_SLATE]       = {{1.30f,0.50f,0.84f}, 0.06f,0.08f,0.18f,0.08f, 5},
    [MAP_ROCK_SCREE]       = {{1.08f,0.49f,0.76f}, 0.05f,0.23f,0.20f,0.12f, 4},
};

typedef struct
{
    RockProfile profile;
    Vector3 planes[17]; // side joints, broken shoulders and cap
    int count, type;
    float lean, notch, strike, slip;
} RockShape;

static RockShape Rock_MakeShape(int type, int variant)
{
    RockShape s = {.profile = kRockProfiles[type], .type = type};
    RockProfile *p = &s.profile;
    const unsigned int seed = 149u * (unsigned int)type + 37u * (unsigned int)variant;
    const float jitter = type == MAP_ROCK_BASALT ? 0.25f : 1.0f;
    const float length = (float[]){1.0f, 1.13f, 0.90f, 1.05f}[variant];
    p->extent.x *= length;
    p->extent.z /= length;
    p->extent.y *= 0.90f + 0.20f * Nature_Hash01(seed + 71u);
    s.lean = (Nature_Hash01(seed + 72u) - 0.5f) * (0.16f + p->taper);
    s.strike = Nature_Hash01(seed + 73u) * 1.4f - 0.7f;
    s.notch = Nature_Hash01(seed + 74u) * 0.94f - 0.47f;
    s.slip = (variant & 1) ? -1.0f : 1.0f;
    for (int i = 0; i < p->sides; i++)
    {
        const unsigned int key = seed + 4u * (unsigned int)i;
        const float angle = (2.0f * PI / p->sides) * (i + 0.17f * variant +
                            jitter * (Nature_Hash01(key) - 0.5f) * 0.42f);
        const float x = cosf(angle), z = sinf(angle);
        const float depth = 1.0f + jitter * (Nature_Hash01(key + 1u) - 0.5f) * 0.34f;
        const float slope = jitter * (Nature_Hash01(key + 2u) - 0.5f) * 0.34f;
        s.planes[s.count++] = (Vector3){x * depth, slope, z * depth};
        if (type != MAP_ROCK_BASALT)
        {
            const float cut = 0.32f + 0.64f * Nature_Hash01(key + 3u);
            s.planes[s.count++] = (Vector3){x * cut, 1.24f - cut * 0.62f, z * cut};
        }
    }
    s.planes[s.count++] = (Vector3){s.strike * p->dip, 1.04f + 0.19f * Nature_Hash01(seed + 75u), s.slip * p->dip};
    return s;
}

static Vector3 Rock_ShapePoint(const RockShape *shape, Vector3 d)
{
    const RockProfile *p = &shape->profile;
    // Smooth maximum of inverse distances bevels the edges without displacing
    // the interior of a large flat facet. The sphere limits open corners.
    float invR = shape->type == MAP_ROCK_RIVER_STONE ? 0.99f : 0.79f;
    for (int i = 0; i < shape->count; i++)
    {
        Vector3 n = shape->planes[i];
        float plane = d.x*n.x + d.y*n.y + d.z*n.z;
        float k = fmaxf(0.0f, p->rounding - fabsf(plane - invR));
        invR = fmaxf(invR, plane) + 0.25f * k*k / p->rounding;
    }
    invR = fmaxf(invR, -d.y * 1.08f);
    // Offset two sides of one broken joint. A second, oblique fracture
    // stops part-way down the flank instead of wrapping around the rock.
    float joint = d.x + shape->strike*d.z - shape->notch + 0.16f*fabsf(d.y-d.z);
    float chip = 1.0f - Rock_Smoothstep(0.0f, 0.24f, fabsf(joint));
    float crown = Rock_Smoothstep(-0.32f, 0.62f, d.y + d.z*0.38f);
    float slip = Rock_Smoothstep(-0.13f, 0.16f, joint * shape->slip);
    float bedCut = fabsf(d.y + shape->strike*d.x*0.52f + 0.18f*d.z - 0.34f);
    float flake = (1.0f - Rock_Smoothstep(0.0f, 0.20f, bedCut)) *
                  Rock_Smoothstep(-0.22f, 0.57f, shape->slip*d.z - 0.44f*d.x);
    float r = (1.0f - p->chip * ((chip + 0.60f*slip)*crown + flake)) / invR;
    if (shape->type == MAP_ROCK_SANDSTONE || shape->type == MAP_ROCK_SLATE)
    {
        // Unequal bedding ledges, fading into the unbroken opposite flank.
        float bed = d.y + p->dip * d.z + 0.08f * d.x;
        float seam = 1.0f - Rock_Smoothstep(0.03f, 0.22f, fabsf(bed - 0.27f));
        r *= 1.0f - seam * (0.06f + 0.045f * d.x);
    }
    float y = d.y * r;
    float flank = 1.0f - p->taper * fmaxf(y, -0.30f);
    // Shallow notches along the footprint break up straight polygon edges.
    float nick = fabsf(0.66f*d.x - 0.72f*d.z + 0.31f*d.y + shape->notch);
    flank *= 1.0f - p->chip * 0.75f * (1.0f - Rock_Smoothstep(0.01f, 0.28f, nick));
    return (Vector3){(d.x * r * flank + shape->lean * y) * p->extent.x,
                     y * p->extent.y, d.z * r * flank * p->extent.z};
}

static Mesh Rock_BuildShell(float radius, int subdivisions, bool needsUV, const RockShape *shape)
{
    Mesh mesh = {0};
    if (subdivisions < 0)
        subdivisions = 0;
    if (subdivisions > 5)
        subdivisions = 5;

    const float t = (1.0f + sqrtf(5.0f)) * 0.5f;
    const Vector3 baseV[12] = {
        {-1.0f, t, 0.0f}, {1.0f, t, 0.0f}, {-1.0f, -t, 0.0f}, {1.0f, -t, 0.0f}, {0.0f, -1.0f, t}, {0.0f, 1.0f, t}, {0.0f, -1.0f, -t}, {0.0f, 1.0f, -t}, {t, 0.0f, -1.0f}, {t, 0.0f, 1.0f}, {-t, 0.0f, -1.0f}, {-t, 0.0f, 1.0f}};

    int maxV = 12;
    int maxT = 20;
    for (int s = 0; s < subdivisions; s++)
    {
        maxV += (maxT * 3) / 2;
        maxT *= 4;
    }

    Vector3 *verts = (Vector3 *)RL_MALLOC((size_t)maxV * sizeof(Vector3));
    if (!verts)
        return mesh;
    for (int i = 0; i < 12; i++)
        verts[i] = Rock_VNorm(baseV[i]);
    int vCount = 12;

    int (*tris)[3] = (int (*)[3])RL_MALLOC((size_t)maxT * sizeof(int[3]));
    int (*newTris)[3] = (int (*)[3])RL_MALLOC((size_t)maxT * sizeof(int[3]));
    if (!tris || !newTris)
    {
        RL_FREE(verts);
        if (tris)
            RL_FREE(tris);
        if (newTris)
            RL_FREE(newTris);
        return mesh;
    }

    static const int baseTri[20][3] = {
        {0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
    memcpy(tris, baseTri, 20 * sizeof(int[3]));
    int tCount = 20;

    int hashSize = 4096;
    while (hashSize < maxT * 4)
        hashSize *= 2;
    RockEdgeMidpoint *edgeHash = (RockEdgeMidpoint *)RL_CALLOC((size_t)hashSize, sizeof(RockEdgeMidpoint));
    if (!edgeHash)
    {
        RL_FREE(verts);
        RL_FREE(tris);
        RL_FREE(newTris);
        return mesh;
    }

    for (int s = 0; s < subdivisions; s++)
    {
        memset(edgeHash, 0, (size_t)hashSize * sizeof(RockEdgeMidpoint));
        int newTCount = 0;
        for (int i = 0; i < tCount; i++)
        {
            const int i1 = tris[i][0];
            const int i2 = tris[i][1];
            const int i3 = tris[i][2];
            const int m12 = Rock_GetMidpoint(i1, i2, verts, &vCount, edgeHash, hashSize - 1);
            const int m23 = Rock_GetMidpoint(i2, i3, verts, &vCount, edgeHash, hashSize - 1);
            const int m31 = Rock_GetMidpoint(i3, i1, verts, &vCount, edgeHash, hashSize - 1);

            newTris[newTCount][0] = i1;
            newTris[newTCount][1] = m12;
            newTris[newTCount][2] = m31;
            newTCount++;
            newTris[newTCount][0] = i2;
            newTris[newTCount][1] = m23;
            newTris[newTCount][2] = m12;
            newTCount++;
            newTris[newTCount][0] = i3;
            newTris[newTCount][1] = m31;
            newTris[newTCount][2] = m23;
            newTCount++;
            newTris[newTCount][0] = m12;
            newTris[newTCount][1] = m23;
            newTris[newTCount][2] = m31;
            newTCount++;
        }
        int (*tmp)[3] = tris;
        tris = newTris;
        newTris = tmp;
        tCount = newTCount;
    }

    const int finalVCount = tCount * 3;
    mesh.vertexCount = finalVCount;
    mesh.triangleCount = tCount;
    mesh.vertices = (float *)RL_MALLOC((size_t)finalVCount * 3u * sizeof(float));
    mesh.texcoords = needsUV ? (float *)RL_MALLOC((size_t)finalVCount * 2u * sizeof(float)) : NULL;
    mesh.normals = (float *)RL_MALLOC((size_t)finalVCount * 3u * sizeof(float));

    if (mesh.vertices && mesh.normals && (!needsUV || mesh.texcoords))
    {
        float *restrict outV = mesh.vertices;
        float *restrict outN = mesh.normals;
        float *restrict outUV = mesh.texcoords;
        // Lit meshes use world projection and can deform each unique point once.
        if (shape && !needsUV)
            for (int i = 0; i < vCount; i++)
                verts[i] = Rock_ShapePoint(shape, verts[i]);
        for (int tIdx = 0; tIdx < tCount; tIdx++)
        {
            for (int c = 0; c < 3; c++)
            {
                const int vi = tris[tIdx][c];
                const Vector3 dir = verts[vi];
                const Vector3 p = shape && needsUV ? Rock_ShapePoint(shape, dir) : dir;
                const int outIdx = tIdx * 3 + c;
                outV[outIdx * 3 + 0] = p.x * radius;
                outV[outIdx * 3 + 1] = p.y * radius;
                outV[outIdx * 3 + 2] = p.z * radius;

                outN[outIdx * 3 + 0] = p.x;
                outN[outIdx * 3 + 1] = p.y;
                outN[outIdx * 3 + 2] = p.z;

                if (needsUV)
                {
                    outUV[outIdx * 2 + 0] = atan2f(dir.z, dir.x) * (0.5f / PI) + 0.5f;
                    outUV[outIdx * 2 + 1] = asinf(fmaxf(-1.0f, fminf(1.0f, dir.y))) * (1.0f / PI) + 0.5f;
                }
            }
        }
    }
    else
    {
        RL_FREE(mesh.vertices);
        RL_FREE(mesh.normals);
        RL_FREE(mesh.texcoords);
        mesh = (Mesh){0};
    }

    RL_FREE(edgeHash);
    RL_FREE(verts);
    RL_FREE(tris);
    RL_FREE(newTris);
    return mesh;
}

static Mesh Nature_GenMeshIcoSphere(float radius, int subdivisions, bool needsUV)
{
    return Rock_BuildShell(radius, subdivisions, needsUV, NULL);
}

static Mesh Nature_BuildProceduralRockMeshVariantLod(int rockType, int variantSeed, int subdivisionsOverride, bool needsUV)
{
    int subdivisions = 3; // 1280 triangles, 3840 vertices
    if (subdivisionsOverride > 0)
        subdivisions = subdivisionsOverride;
    else if (rockType == MAP_ROCK_RIVER_STONE || rockType == MAP_ROCK_SCREE)
        subdivisions = 2; // 320 triangles, 960 vertices

    const RockShape shape = Rock_MakeShape(rockType, variantSeed);
    Mesh mesh = Rock_BuildShell(1.0f, subdivisions, needsUV, &shape);
    if (!mesh.vertices)
        return mesh;
    float *restrict mVerts = mesh.vertices;
    const int vCount = mesh.vertexCount;

    if (needsUV && mesh.texcoords)
    {
        for (int i = 0; i < vCount; i += 3)
        {
            float *uv = &mesh.texcoords[i * 2];
            const float uMin = fminf(uv[0], fminf(uv[2], uv[4]));
            const float uMax = fmaxf(uv[0], fmaxf(uv[2], uv[4]));
            const bool wrapSeam = (uMax - uMin > 0.5f);
            for (int corner = 0; corner < 3; corner++, uv += 2)
            {
                if (wrapSeam && uv[0] < 0.5f)
                    uv[0] += 1.0f;
                uv[0] *= 3.0f;
                uv[1] *= 2.0f;
            }
        }
    }

    // Recompute normals from deformed triangle geometry
    float *restrict mNorms = mesh.normals;
    memset(mNorms, 0, (size_t)vCount * 3u * sizeof(float));
    const bool flatFaceted = (rockType == MAP_ROCK_OBSIDIAN);

    float cosCreaseThreshold = 0.819f; // ~35 deg
    if (rockType == MAP_ROCK_BASALT || rockType == MAP_ROCK_SANDSTONE || rockType == MAP_ROCK_SLATE)
        cosCreaseThreshold = 0.906f; // ~25 deg
    else if (rockType == MAP_ROCK_GRANITE || rockType == MAP_ROCK_BOULDER)
        cosCreaseThreshold = 0.87f;
    else if (rockType == MAP_ROCK_RIVER_STONE)
        cosCreaseThreshold = 0.500f; // ~60 deg
    else if (rockType == MAP_ROCK_CRAG || rockType == MAP_ROCK_LIMESTONE)
        cosCreaseThreshold = 0.707f; // ~45 deg

    Vector3 *faceNormals = (Vector3 *)RL_MALLOC((size_t)mesh.triangleCount * sizeof(Vector3));
    if (faceNormals)
    {
        for (int t = 0; t < mesh.triangleCount; t++)
        {
            const int i0 = mesh.indices ? (int)mesh.indices[t * 3 + 0] : (t * 3 + 0);
            const int i1 = mesh.indices ? (int)mesh.indices[t * 3 + 1] : (t * 3 + 1);
            const int i2 = mesh.indices ? (int)mesh.indices[t * 3 + 2] : (t * 3 + 2);

            const float ax = mVerts[i0 * 3 + 0], ay = mVerts[i0 * 3 + 1], az = mVerts[i0 * 3 + 2];
            const float e1x = mVerts[i1 * 3 + 0] - ax, e1y = mVerts[i1 * 3 + 1] - ay, e1z = mVerts[i1 * 3 + 2] - az;
            const float e2x = mVerts[i2 * 3 + 0] - ax, e2y = mVerts[i2 * 3 + 1] - ay, e2z = mVerts[i2 * 3 + 2] - az;
            const float nx = e1y * e2z - e1z * e2y;
            const float ny = e1z * e2x - e1x * e2z;
            const float nz = e1x * e2y - e1y * e2x;
            const float nLenSq = nx * nx + ny * ny + nz * nz;
            if (nLenSq > 1e-10f)
            {
                const float invLen = 1.0f / sqrtf(nLenSq);
                faceNormals[t] = (Vector3){nx * invLen, ny * invLen, nz * invLen};
            }
            else
            {
                faceNormals[t] = (Vector3){0.0f, 1.0f, 0.0f};
            }
        }
    }

    for (int t = 0; t < mesh.triangleCount; t++)
    {
        const int i0 = mesh.indices ? (int)mesh.indices[t * 3 + 0] : (t * 3 + 0);
        const int i1 = mesh.indices ? (int)mesh.indices[t * 3 + 1] : (t * 3 + 1);
        const int i2 = mesh.indices ? (int)mesh.indices[t * 3 + 2] : (t * 3 + 2);
        const Vector3 fn = faceNormals ? faceNormals[t] : (Vector3){0.0f, 1.0f, 0.0f};

        if (flatFaceted)
        {
            mNorms[i0 * 3 + 0] = fn.x;
            mNorms[i0 * 3 + 1] = fn.y;
            mNorms[i0 * 3 + 2] = fn.z;
            mNorms[i1 * 3 + 0] = fn.x;
            mNorms[i1 * 3 + 1] = fn.y;
            mNorms[i1 * 3 + 2] = fn.z;
            mNorms[i2 * 3 + 0] = fn.x;
            mNorms[i2 * 3 + 1] = fn.y;
            mNorms[i2 * 3 + 2] = fn.z;
        }
        else
        {
            mNorms[i0 * 3 + 0] += fn.x;
            mNorms[i0 * 3 + 1] += fn.y;
            mNorms[i0 * 3 + 2] += fn.z;
            mNorms[i1 * 3 + 0] += fn.x;
            mNorms[i1 * 3 + 1] += fn.y;
            mNorms[i1 * 3 + 2] += fn.z;
            mNorms[i2 * 3 + 0] += fn.x;
            mNorms[i2 * 3 + 1] += fn.y;
            mNorms[i2 * 3 + 2] += fn.z;
        }
    }

    if (!flatFaceted && faceNormals)
    {
        // Crease-aware spatial normal welding preserving sharp geological cleavage planes
        float *welded = (float *)RL_MALLOC((size_t)vCount * 3u * sizeof(float));
        int *nextVert = (int *)RL_MALLOC((size_t)vCount * sizeof(int));
        int *vertBucket = (int *)RL_MALLOC((size_t)vCount * sizeof(int));
        if (welded && nextVert && vertBucket)
        {
            int bucketHeads[2048];
            memset(bucketHeads, 0xff, sizeof(bucketHeads));
            for (int i = 0; i < vCount; i++)
            {
                const int qx = Rock_FastFloorI32(mVerts[i * 3 + 0] * 128.0f + 0.5f);
                const int qy = Rock_FastFloorI32(mVerts[i * 3 + 1] * 128.0f + 0.5f);
                const int qz = Rock_FastFloorI32(mVerts[i * 3 + 2] * 128.0f + 0.5f);
                const unsigned int h = ((unsigned int)qx * 73856093u) ^
                                       ((unsigned int)qy * 19349663u) ^
                                       ((unsigned int)qz * 83492791u);
                const int b = (int)(h & 2047u);
                vertBucket[i] = b;
                nextVert[i] = bucketHeads[b];
                bucketHeads[b] = i;
            }
            for (int i = 0; i < vCount; i++)
            {
                const float vx = mVerts[i * 3 + 0];
                const float vy = mVerts[i * 3 + 1];
                const float vz = mVerts[i * 3 + 2];
                const int b = vertBucket[i];
                const int ti = i / 3;
                const Vector3 ni = (ti < mesh.triangleCount) ? faceNormals[ti] : (Vector3){0.0f, 1.0f, 0.0f};

                float sx = 0.0f, sy = 0.0f, sz = 0.0f;
                for (int j = bucketHeads[b]; j != -1; j = nextVert[j])
                {
                    const float dx = mVerts[j * 3 + 0] - vx;
                    const float dy = mVerts[j * 3 + 1] - vy;
                    const float dz = mVerts[j * 3 + 2] - vz;
                    if (dx * dx + dy * dy + dz * dz < 0.0004f)
                    {
                        const int tj = j / 3;
                        const Vector3 nj = (tj < mesh.triangleCount) ? faceNormals[tj] : (Vector3){0.0f, 1.0f, 0.0f};
                        if (ni.x * nj.x + ni.y * nj.y + ni.z * nj.z >= cosCreaseThreshold)
                        {
                            sx += nj.x;
                            sy += nj.y;
                            sz += nj.z;
                        }
                    }
                }
                const float lenSq = sx * sx + sy * sy + sz * sz;
                if (lenSq > 1e-8f)
                {
                    const float invLen = 1.0f / sqrtf(lenSq);
                    welded[i * 3 + 0] = sx * invLen;
                    welded[i * 3 + 1] = sy * invLen;
                    welded[i * 3 + 2] = sz * invLen;
                }
                else
                {
                    welded[i * 3 + 0] = ni.x;
                    welded[i * 3 + 1] = ni.y;
                    welded[i * 3 + 2] = ni.z;
                }
            }
            memcpy(mNorms, welded, (size_t)vCount * 3u * sizeof(float));
        }
        if (vertBucket)
            RL_FREE(vertBucket);
        if (nextVert)
            RL_FREE(nextVert);
        if (welded)
            RL_FREE(welded);
    }
    else if (!flatFaceted)
    {
        for (int i = 0; i < vCount; i++)
        {
            const float nx = mNorms[i * 3 + 0];
            const float ny = mNorms[i * 3 + 1];
            const float nz = mNorms[i * 3 + 2];
            const float lenSq = nx * nx + ny * ny + nz * nz;
            if (lenSq > 1e-8f)
            {
                const float invLen = 1.0f / sqrtf(lenSq);
                mNorms[i * 3 + 0] = nx * invLen;
                mNorms[i * 3 + 1] = ny * invLen;
                mNorms[i * 3 + 2] = nz * invLen;
            }
            else
            {
                mNorms[i * 3 + 0] = 0.0f;
                mNorms[i * 3 + 1] = 1.0f;
                mNorms[i * 3 + 2] = 0.0f;
            }
        }
    }
    if (faceNormals)
        RL_FREE(faceNormals);

    MapProp_IndexStaticMesh(&mesh);
    UploadMesh(&mesh, false);
    return mesh;
}

static MapRockSet Rock_CreateTypedSetVariantLod(int rockType, int variantSeed, int subdivisionsOverride,
                                                const char *diffusePath, const char *normalPath, const char *roughnessPath)
{
    MapRockSet rocks = {0};
    bool lit = false;
    if (normalPath && roughnessPath)
    {
        const Shader shader = PropLit_GetShader();
        lit = (shader.id != 0 && shader.id != rlGetShaderIdDefault());
    }
    Mesh mesh = Nature_BuildProceduralRockMeshVariantLod(rockType, variantSeed, subdivisionsOverride, !lit);
    if (!mesh.vertices)
        return rocks;

    MapProp_MeshBounds(&mesh, &rocks.boundsCenter, &rocks.boundsRadius);
    float maxRadiusSq = 0.0f;
    float minY = mesh.vertices[1];
    float maxY = minY;
    const float *restrict mv = mesh.vertices;
    for (int v = 0; v < mesh.vertexCount; v++)
    {
        const float vx = mv[v * 3 + 0];
        const float vy = mv[v * 3 + 1];
        const float vz = mv[v * 3 + 2];
        const float rSq = vx * vx + vz * vz;
        if (rSq > maxRadiusSq)
            maxRadiusSq = rSq;
        if (vy < minY)
            minY = vy;
        if (vy > maxY)
            maxY = vy;
    }
    rocks.localRadiusXZ = sqrtf(maxRadiusSq);
    rocks.localMinY = minY;
    rocks.localMaxY = maxY;
    const float centerLen = Vector3Length(rocks.boundsCenter);
    rocks.boundsRadius += centerLen;
    rocks.boundsCenter = (Vector3){0.0f, 0.0f, 0.0f};

    rocks.model = LoadModelFromMesh(mesh);
    if (rocks.model.materialCount > 0)
    {
        if (lit)
        {
            const Texture2D diffuse = MapLoadMippedTexture(diffusePath, TEXTURE_WRAP_REPEAT);
            const Texture2D normal = MapLoadMippedTexture(normalPath, TEXTURE_WRAP_REPEAT);
            const Texture2D roughness = MapLoadMippedTexture(roughnessPath, TEXTURE_WRAP_REPEAT);
            MemFree(rocks.model.materials[0].maps);
            rocks.model.materials[0] = PropLit_MakeMaterial(diffuse, normal, roughness);
        }
        else
        {
            const Texture2D diffuse = MapLoadMippedTexture(diffusePath, TEXTURE_WRAP_REPEAT);
            rocks.model.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = diffuse;
        }
    }

    rocks.ready = true;
    return rocks;
}

static MapRockSet Rock_CreateTypedSetVariant(int rockType, int variantSeed, const char *diffusePath,
                                             const char *normalPath, const char *roughnessPath)
{
    return Rock_CreateTypedSetVariantLod(rockType, variantSeed, 0, diffusePath, normalPath, roughnessPath);
}

static MapRockSet Rock_CreateTypedSet(int rockType, const char *diffusePath,
                                      const char *normalPath, const char *roughnessPath)
{
    return Rock_CreateTypedSetVariant(rockType, 0, diffusePath, normalPath, roughnessPath);
}

MapRockSet MapProp_CreateRocks(const char *diffusePath, const char *normalPath, const char *roughnessPath)
{
    return Rock_CreateTypedSet(0, diffusePath, normalPath, roughnessPath);
}

MapRockSet MapProp_CreateMountainCrags(const char *diffusePath, const char *normalPath, const char *roughnessPath)
{
    return Rock_CreateTypedSet(1, diffusePath, normalPath, roughnessPath);
}

MapRockSet MapProp_CreateRiverStones(const char *diffusePath, const char *normalPath, const char *roughnessPath)
{
    return Rock_CreateTypedSet(2, diffusePath, normalPath, roughnessPath);
}

static inline void Rock_PlacementBounds(const MapRockSet *set, Vector3 pos,
                                        Vector3 scale, float pad,
                                        Vector3 *outCenter, float *outRadius)
{
    const float maxScale = fmaxf(fabsf(scale.x), fmaxf(fabsf(scale.y), fabsf(scale.z)));
    const float centerOffset = (set->boundsCenter.x == 0.0f &&
                                set->boundsCenter.y == 0.0f &&
                                set->boundsCenter.z == 0.0f)
                                   ? 0.0f
                                   : Vector3Length(set->boundsCenter);
    *outCenter = pos;
    *outRadius = maxScale * (set->boundsRadius + centerOffset) + pad;
}

void MapProp_DrawRocks(const MapRockSet *rocks, const MapRockPlacement *placements, int count, bool drawShadow)
{
    if (!rocks || !rocks->ready || !placements || count <= 0)
        return;

    MapPropViewFrustum frustum;
    const bool cull = MapProp_BuildViewFrustum(&frustum);
    const Vector3 rotAxis = {0.0f, 1.0f, 0.0f};
    for (int i = 0; i < count; i++)
    {
        const MapRockPlacement *p = &placements[i];
        const Vector3 pos = p->position;
        const Vector3 scale = {p->radiusScale, p->heightScale, p->radiusScale};

        if (cull)
        {
            Vector3 bc;
            float br;
            Rock_PlacementBounds(rocks, pos, scale,
                                 drawShadow ? (2.0f * p->radiusScale) : 0.0f, &bc, &br);
            if (MapProp_FrustumCullsSphere(&frustum, bc, br))
                continue;
        }

        if (drawShadow)
        {
            float waterSurfaceY = 0.0f, waterDepth = 0.0f;
            if (!MapManager_GetWaterInfoAt(p->position.x, p->position.z, &waterSurfaceY, &waterDepth))
            {
                Environment_DrawSmartShadow(p->position, ENV_SHAPE_SPHERE,
                                            p->radiusScale * 2.0f, p->heightScale * 2.0f);
            }
        }

        DrawModelEx(rocks->model, pos, rotAxis, p->rotationDeg, scale, WHITE);
    }
}

void MapProp_DrawRockShadowCasters(MapRockSet *rocks,
                                   const MapRockPlacement *placements, int count,
                                   Shader depthShader)
{
    if (!rocks || !rocks->ready || !placements || count <= 0 ||
        rocks->model.materialCount < 1)
        return;
    const Shader previous = rocks->model.materials[0].shader;
    rocks->model.materials[0].shader = depthShader;
    const Vector3 rotAxis = {0.0f, 1.0f, 0.0f};
    for (int i = 0; i < count; i++)
    {
        const MapRockPlacement *p = &placements[i];
        const Vector3 scale = {p->radiusScale, p->heightScale, p->radiusScale};
        DrawModelEx(rocks->model, p->position, rotAxis, p->rotationDeg, scale, WHITE);
    }
    rlDrawRenderBatchActive();
    rocks->model.materials[0].shader = previous;
}

void MapProp_UnloadRocks(MapRockSet *rocks)
{
    if (!rocks || !rocks->ready)
        return;
    for (int i = 0; i < rocks->model.materialCount; i++)
        rocks->model.materials[i].maps[MATERIAL_MAP_METALNESS].texture = (Texture2D){0};
    UnloadModel(rocks->model);
    rocks->model = (Model){0};
    rocks->ready = false;
}

// --- Mountain ring (border rocks for the floating-island motif) ---------

int MapProp_GenerateMountainRing(MapRockPlacement *outPlacements, int maxCount,
                                 float mapWidth, float mapDepth,
                                 float minRadiusScale, float maxRadiusScale,
                                 float minHeightScale, float maxHeightScale,
                                 unsigned int seed)
{
    if (!outPlacements || maxCount <= 0)
        return 0;

    unsigned int rng = seed ? seed : 1u;
    const float perimeter = 2.0f * (mapWidth + mapDepth);
    const float centerX = mapWidth * 0.5f;
    const float centerZ = mapDepth * 0.5f;
    const float invMaxCount = 1.0f / (float)maxCount;
    const float rSpan = maxRadiusScale - minRadiusScale;
    const float hSpan = maxHeightScale - minHeightScale;

    for (int i = 0; i < maxCount; i++)
    {
        const float t = ((float)i * invMaxCount) * perimeter;
        float x, z;
        if (t < mapWidth)
        {
            x = t;
            z = 0.0f;
        }
        else if (t < mapWidth + mapDepth)
        {
            x = mapWidth;
            z = t - mapWidth;
        }
        else if (t < 2.0f * mapWidth + mapDepth)
        {
            x = mapWidth - (t - mapWidth - mapDepth);
            z = mapDepth;
        }
        else
        {
            x = 0.0f;
            z = mapDepth - (t - 2.0f * mapWidth - mapDepth);
        }

        const float outward = -1.0f + 3.0f * Nature_Random01(&rng);
        const float tangent = -1.5f + 3.0f * Nature_Random01(&rng);
        float dx = x - centerX, dz = z - centerZ;
        const float lenSq = dx * dx + dz * dz;
        if (lenSq > 1e-6f)
        {
            const float invLen = 1.0f / sqrtf(lenSq);
            dx *= invLen;
            dz *= invLen;
        }
        x += dx * outward + (-dz) * tangent;
        z += dz * outward + dx * tangent;

        outPlacements[i].position = (Vector3){x, 0.0f, z};
        outPlacements[i].radiusScale = minRadiusScale + rSpan * Nature_Random01(&rng);
        outPlacements[i].heightScale = minHeightScale + hSpan * Nature_Random01(&rng);
        outPlacements[i].rotationDeg = Nature_Random01(&rng) * 360.0f;
    }

    return maxCount;
}

// --- Unified Rock & Crag System -----------------------------------------

static void Rock_EnsureArchetypeLoaded(MapRockSystem *sys, MapRockArchetype archetype)
{
    if (!sys || (int)archetype < 0 || archetype >= MAP_ROCK_ARCHETYPE_COUNT)
        return;
    const int a = (int)archetype;
    if (sys->models[a].ready)
        return;

    static const char *kArchDiffuse[MAP_ROCK_ARCHETYPE_COUNT] = {
        "assets/textures/rocks/granite_diffuse.png",
        "assets/textures/rocks/limestone_diffuse.png",
        "assets/textures/rocks/river_stone_diffuse.png",
        "assets/textures/rocks/granite_diffuse.png",
        "assets/textures/rocks/basalt_diffuse.png",
        "assets/textures/rocks/sandstone_diffuse.png",
        "assets/textures/rocks/limestone_diffuse.png",
        "assets/textures/rocks/obsidian_diffuse.png",
        "assets/textures/rocks/slate_diffuse.png",
        "assets/textures/rocks/scree_diffuse.png",
    };
    static const char *kArchNormal[MAP_ROCK_ARCHETYPE_COUNT] = {
        "assets/textures/rocks/granite_normal.png",
        "assets/textures/rocks/limestone_normal.png",
        "assets/textures/rocks/river_stone_normal.png",
        "assets/textures/rocks/granite_normal.png",
        "assets/textures/rocks/basalt_normal.png",
        "assets/textures/rocks/sandstone_normal.png",
        "assets/textures/rocks/limestone_normal.png",
        "assets/textures/rocks/obsidian_normal.png",
        "assets/textures/rocks/slate_normal.png",
        "assets/textures/rocks/scree_normal.png",
    };
    static const char *kArchRoughness[MAP_ROCK_ARCHETYPE_COUNT] = {
        "assets/textures/rocks/granite_roughness.png",
        "assets/textures/rocks/limestone_roughness.png",
        "assets/textures/rocks/river_stone_roughness.png",
        "assets/textures/rocks/granite_roughness.png",
        "assets/textures/rocks/basalt_roughness.png",
        "assets/textures/rocks/sandstone_roughness.png",
        "assets/textures/rocks/limestone_roughness.png",
        "assets/textures/rocks/obsidian_roughness.png",
        "assets/textures/rocks/slate_roughness.png",
        "assets/textures/rocks/scree_roughness.png",
    };

    const char *fbD = sys->fallbackDiffuse[0] ? sys->fallbackDiffuse : kArchDiffuse[a];
    const char *fbN = (sys->hasNormalRoughness && sys->fallbackNormal[0]) ? sys->fallbackNormal : NULL;
    const char *fbR = (sys->hasNormalRoughness && sys->fallbackRoughness[0]) ? sys->fallbackRoughness : NULL;

    const bool volcanicRocks = PropLit_IsVolcanicMode() && (a != MAP_ROCK_OBSIDIAN);
    const char *dPath = (!volcanicRocks && FileExists(kArchDiffuse[a])) ? kArchDiffuse[a] : fbD;
    const char *nPath = (!volcanicRocks && sys->hasNormalRoughness && FileExists(kArchNormal[a])) ? kArchNormal[a] : fbN;
    const char *rPath = (!volcanicRocks && sys->hasNormalRoughness && FileExists(kArchRoughness[a])) ? kArchRoughness[a] : fbR;

    sys->models[a] = Rock_CreateTypedSetVariant(a, 0, dPath, nPath, rPath);
    for (int v = 0; v < MAP_ROCK_VARIANTS_PER_ARCHETYPE - 1; v++)
        sys->variants[a][v] = Rock_CreateTypedSetVariant(a, v + 1, dPath, nPath, rPath);

    if (a != MAP_ROCK_SCREE && a != MAP_ROCK_RIVER_STONE)
    {
        for (int v = 0; v < MAP_ROCK_VARIANTS_PER_ARCHETYPE; v++)
            sys->farModels[a][v] = Rock_CreateTypedSetVariantLod(a, v, 2, dPath, nPath, rPath);
    }
}

typedef struct MapRockPose {
    Vector3 axis;
    float degrees;
    float radiusXZ, minY, maxY;
} MapRockPose;

static void Rock_DrawItem(const MapRockSystem *sys, int id, const MapRockSet *set, Color tint)
{
    const MapRockItem *p = &sys->items[id];
    const MapRockPose *pose = sys->poses ? &sys->poses[id] : NULL;
    const Vector3 scale = {p->radiusScale, p->heightScale, p->radiusScale};
    DrawModelEx(set->model, p->position, pose ? pose->axis : (Vector3){0,1,0},
                pose ? pose->degrees : p->rotationDeg, scale, tint);
}

MapRockSystem MapProp_CreateRockSystem(const char *diffusePath, const char *normalPath, const char *roughnessPath, int capacity)
{
    MapRockSystem sys = {0};
    if (diffusePath)
        snprintf(sys.fallbackDiffuse, sizeof(sys.fallbackDiffuse), "%s", diffusePath);
    if (normalPath)
        snprintf(sys.fallbackNormal, sizeof(sys.fallbackNormal), "%s", normalPath);
    if (roughnessPath)
        snprintf(sys.fallbackRoughness, sizeof(sys.fallbackRoughness), "%s", roughnessPath);
    sys.hasNormalRoughness = (normalPath != NULL && roughnessPath != NULL);

    if (capacity > 0)
    {
        sys.items = (MapRockItem *)RL_MALLOC((size_t)capacity * sizeof(MapRockItem));
        sys.capacity = sys.items ? capacity : 0;
        if (sys.items) sys.poses = RL_MALLOC((size_t)capacity * sizeof(*sys.poses));
    }
    sys.count = 0;
    sys.ready = true;
    return sys;
}

bool MapProp_AddRockItem(MapRockSystem *sys, Vector3 pos, float rScale, float hScale, float rotDeg, MapRockArchetype archetype)
{
    if (!sys || !sys->ready || !sys->items || sys->count >= sys->capacity)
        return false;
    if ((int)archetype < 0 || archetype >= MAP_ROCK_ARCHETYPE_COUNT)
        archetype = MAP_ROCK_BOULDER;
    Rock_EnsureArchetypeLoaded(sys, archetype);
    if (sys->poses)
        sys->poses[sys->count] = (MapRockPose){.axis = {0,1,0}, .degrees = rotDeg};
    sys->items[sys->count++] = (MapRockItem){
        .position = pos,
        .radiusScale = rScale,
        .heightScale = hScale,
        .rotationDeg = rotDeg,
        .archetype = archetype};
    return true;
}

int MapProp_AddRockCluster(MapRockSystem *sys, Vector3 center, MapRockArchetype archetype,
                           int count, float clusterRadius, float baseScale, unsigned int seed)
{
    if (!sys || count <= 0)
        return 0;
    unsigned int rng = seed ? seed : 0x7a3b19u;
    int added = 0;

    const float anchorRot = Nature_Random01(&rng) * 360.0f;
    const float anchorH = (archetype == MAP_ROCK_CRAG || archetype == MAP_ROCK_LIMESTONE)
                              ? (baseScale * (1.6f + 0.6f * Nature_Random01(&rng)))
                              : (baseScale * (0.65f + 0.25f * Nature_Random01(&rng)));
    if (MapProp_AddRockItem(sys, center, baseScale, anchorH, anchorRot, archetype))
        added++;

    for (int i = 1; i < count; i++)
    {
        const float angle = Nature_Random01(&rng) * 2.0f * PI;
        const float dist = clusterRadius * (0.35f + 0.65f * Nature_Random01(&rng));
        float sinA, cosA;
        Nature_FastSinCos(angle, &sinA, &cosA);
        const Vector3 compPos = {center.x + cosA * dist, center.y, center.z + sinA * dist};
        const float companionScale = baseScale * (0.35f + 0.45f * Nature_Random01(&rng));
        const float compRot = anchorRot + (Nature_Random01(&rng) - 0.5f) * 60.0f;
        const float compH = (archetype == MAP_ROCK_CRAG || archetype == MAP_ROCK_LIMESTONE)
                                ? (companionScale * (1.4f + 0.5f * Nature_Random01(&rng)))
                                : (companionScale * (0.55f + 0.30f * Nature_Random01(&rng)));
        if (MapProp_AddRockItem(sys, compPos, companionScale, compH, compRot, archetype))
            added++;
    }
    return added;
}

static inline int Rock_HashVariant(int idx, float x, float z)
{
    const uint32_t qx = (uint32_t)Rock_FastFloorI32(x * 13.0f);
    const uint32_t qz = (uint32_t)Rock_FastFloorI32(z * 17.0f);
    const unsigned int h = (unsigned int)idx * 2654435761u ^ (qx * 73856093u) ^ (qz * 19349663u);
    return (int)(h & 3u);
}

static inline const MapRockSet *Rock_ResolveArchetypeSet(const MapRockSystem *sys, MapRockArchetype archetype, int variant)
{
    if ((int)archetype >= 0 && archetype < MAP_ROCK_ARCHETYPE_COUNT)
    {
        if (variant > 0 && variant < MAP_ROCK_VARIANTS_PER_ARCHETYPE && sys->variants[archetype][variant - 1].ready)
            return &sys->variants[archetype][variant - 1];
        if (sys->models[archetype].ready)
            return &sys->models[archetype];
    }
    if (archetype == MAP_ROCK_CRAG)
        return &sys->crags;
    if (archetype == MAP_ROCK_RIVER_STONE)
        return &sys->riverStones;
    return &sys->boulders;
}

// Visible rock batching & front-to-back Early-Z sorting scratch
typedef struct
{
    int itemIndex;
    unsigned short bucketKey; // (archetype << 3) | (variant << 1) | useFar
    unsigned char castSmartShadow;
    Color tint;
    float camDistSq;
} RockDrawEntry;

static RockDrawEntry *s_rockVisScratch = NULL;
static int s_rockVisScratchCap = 0;

static void Rock_SortVisibleBatch(RockDrawEntry *entries, int count)
{
    if (count <= 1)
        return;
    if (count <= 32)
    {
        for (int i = 1; i < count; i++)
        {
            const RockDrawEntry key = entries[i];
            int j = i - 1;
            while (j >= 0 &&
                   (entries[j].bucketKey > key.bucketKey ||
                    (entries[j].bucketKey == key.bucketKey && entries[j].camDistSq > key.camDistSq)))
            {
                entries[j + 1] = entries[j];
                j--;
            }
            entries[j + 1] = key;
        }
        return;
    }

    static const int gaps[6] = {132, 57, 23, 10, 4, 1};
    for (int g = 0; g < 6; g++)
    {
        const int gap = gaps[g];
        for (int i = gap; i < count; i++)
        {
            const RockDrawEntry key = entries[i];
            int j = i;
            while (j >= gap &&
                   (entries[j - gap].bucketKey > key.bucketKey ||
                    (entries[j - gap].bucketKey == key.bucketKey && entries[j - gap].camDistSq > key.camDistSq)))
            {
                entries[j] = entries[j - gap];
                j -= gap;
            }
            entries[j] = key;
        }
    }
}

void MapProp_DrawRockSystem(const MapRockSystem *sys, bool drawShadows)
{
    if (!sys || !sys->ready || !sys->items || sys->count <= 0)
        return;

    RockDrawEntry localEntries[256];
    RockDrawEntry *visEntries = localEntries;
    if (sys->count > 256)
    {
        if (sys->count > s_rockVisScratchCap)
        {
            RockDrawEntry *grown = (RockDrawEntry *)RL_REALLOC(s_rockVisScratch, (size_t)sys->count * sizeof(RockDrawEntry));
            if (!grown)
                return;
            s_rockVisScratch = grown;
            s_rockVisScratchCap = sys->count;
        }
        visEntries = s_rockVisScratch;
    }

    MapPropViewFrustum frustum;
    const bool cull = MapProp_BuildViewFrustum(&frustum);
    const Matrix view = rlGetMatrixTransform();
    const Matrix proj = rlGetMatrixProjection();
    int renderHeight = SceneTargets_GetHeight();
    if (renderHeight <= 0)
        renderHeight = GetRenderHeight();
    const float focalPixels = 0.5f * (float)renderHeight * fabsf(proj.m5);
    const bool perspective = fabsf(proj.m11) > 0.5f;
    const float camX = camera.position.x;
    const float camY = camera.position.y;
    const float camZ = camera.position.z;

    int visCount = 0;
    bool anySmartShadow = false;
    const MapRockItem *restrict items = sys->items;
    const int totalItems = sys->count;

    // Pass 1: Frustum, distance, and subpixel footprint culling + LOD & tint evaluation
    for (int i = 0; i < totalItems; i++)
    {
        const MapRockItem *p = &items[i];
        const int a = (int)p->archetype;
        if (a < 0 || a >= MAP_ROCK_ARCHETYPE_COUNT)
            continue;

        const int variant = Rock_HashVariant(i, p->position.x, p->position.z);
        const MapRockSet *set = Rock_ResolveArchetypeSet(sys, p->archetype, variant);
        if (!set->ready)
            continue;

        const Vector3 pos = p->position;
        const float absSX = fabsf(p->radiusScale);
        const float absSY = fabsf(p->heightScale);

        const float dxC = pos.x - camX;
        const float dyC = pos.y - camY;
        const float dzC = pos.z - camZ;
        const float camDistSq = dxC * dxC + dyC * dyC + dzC * dzC;

        if (p->archetype == MAP_ROCK_SCREE && camDistSq > 3025.0f)
            continue;

        float halfHeight = 0.5f * (set->localMaxY - set->localMinY) * absSY;
        float radiusXZ = set->localRadiusXZ * absSX;
        float offsetY = 0.5f * (set->localMaxY + set->localMinY) * p->heightScale;
        if (sys->poses && sys->poses[i].radiusXZ > 0.0f) {
            // Use the fitted bounds, including the downhill tilt.
            const MapRockPose *pose = &sys->poses[i];
            offsetY = (pose->minY + pose->maxY)*0.5f;
            halfHeight = (pose->maxY - pose->minY)*0.5f;
            radiusXZ = pose->radiusXZ;
        }
        const float radius = sqrtf(radiusXZ * radiusXZ + halfHeight * halfHeight);
        Vector3 center = {pos.x, pos.y + offsetY, pos.z};

        const bool canCastFakeShadow = drawShadows &&
                                       p->archetype != MAP_ROCK_CRAG &&
                                       p->archetype != MAP_ROCK_LIMESTONE &&
                                       camDistSq < 3600.0f;
        const float shadowPad = canCastFakeShadow ? (2.0f * absSX) : 0.0f;
        if (cull && MapProp_FrustumCullsSphere(&frustum, center, radius + shadowPad))
            continue;

        float footprint = focalPixels * radius;
        if (perspective)
        {
            const float depth = -(view.m2 * center.x + view.m6 * center.y + view.m10 * center.z + view.m14);
            footprint /= fmaxf(depth - radius, 0.01f);
        }
        if (focalPixels > 0.0f && !canCastFakeShadow && camDistSq > 100.0f && footprint < 1.8f)
            continue;

        const bool useFar = (focalPixels > 0.0f && camDistSq > 256.0f &&
                             footprint < 19.0f && sys->farModels[a][variant].ready);

        // Deterministic per-placement mineral tint variation (keeps r >= b and a == 255 for non-river-stones)
        const uint32_t qxTint = (uint32_t)Rock_FastFloorI32(pos.x * 7.0f);
        const unsigned int hTint = (unsigned int)i * 747796405u ^ (qxTint * 19349663u);
        const int jitter = (int)((hTint >> 16u) & 31u) - 16;

        Color rockTint = {188, 178, 166, 255};
        if (p->archetype == MAP_ROCK_SANDSTONE)
            rockTint = (Color){204, 182, 146, 255};
        else if (p->archetype == MAP_ROCK_RIVER_STONE)
            rockTint = (Color){192, 185, 175, 250};
        else if (p->archetype == MAP_ROCK_SCREE)
            rockTint = (Color){174, 162, 148, 255};
        else if (p->archetype == MAP_ROCK_LIMESTONE || p->archetype == MAP_ROCK_CRAG)
            rockTint = (Color){198, 188, 174, 255};

        if (p->archetype != MAP_ROCK_RIVER_STONE)
        {
            const int rC = (int)rockTint.r + jitter;
            const int gC = (int)rockTint.g + (jitter * 3) / 4;
            const int bC = (int)rockTint.b + jitter / 2;
            rockTint.r = (unsigned char)(rC < 120 ? 120 : (rC > 235 ? 235 : rC));
            rockTint.g = (unsigned char)(gC < 110 ? 110 : (gC > 225 ? 225 : gC));
            rockTint.b = (unsigned char)(bC < 100 ? 100 : (bC > 210 ? 210 : bC));
            if (rockTint.b > rockTint.r)
                rockTint.b = rockTint.r;
        }

        if (canCastFakeShadow)
            anySmartShadow = true;

        visEntries[visCount++] = (RockDrawEntry){
            .itemIndex = i,
            .bucketKey = (unsigned short)((a << 3) | (variant << 1) | (useFar ? 1 : 0)),
            .castSmartShadow = canCastFakeShadow ? 1u : 0u,
            .tint = rockTint,
            .camDistSq = camDistSq};
    }

    if (visCount <= 0)
        return;

    // Pass 2: Draw all contact blob shadows in one contiguous pass so rock material batches stay unbroken
    if (anySmartShadow)
    {
        for (int k = 0; k < visCount; k++)
        {
            if (!visEntries[k].castSmartShadow)
                continue;
            const MapRockItem *p = &items[visEntries[k].itemIndex];
            float waterSurfaceY = 0.0f, waterDepth = 0.0f;
            if (!MapManager_GetWaterInfoAt(p->position.x, p->position.z, &waterSurfaceY, &waterDepth))
            {
                Environment_DrawSmartShadow(p->position, ENV_SHAPE_SPHERE,
                                            p->radiusScale * 2.0f, p->heightScale * 2.0f);
            }
        }
    }

    // Pass 3: Sort by (archetype, variant, lod) then front-to-back for material batching + Early-Z
    Rock_SortVisibleBatch(visEntries, visCount);
    PropLit_UpdateLighting();

    bool materialPrepared[MAP_ROCK_ARCHETYPE_COUNT][MAP_ROCK_VARIANTS_PER_ARCHETYPE][2] = {{{false}}};
    for (int k = 0; k < visCount; k++)
    {
        const RockDrawEntry *e = &visEntries[k];
        const MapRockItem *p = &items[e->itemIndex];
        const int a = (int)(e->bucketKey >> 3);
        const int variant = (int)((e->bucketKey >> 1) & 3);
        const int useFar = (int)(e->bucketKey & 1);
        const MapRockSet *set = useFar
                                    ? &sys->farModels[a][variant]
                                    : Rock_ResolveArchetypeSet(sys, p->archetype, variant);
        if (!set->ready || set->model.meshCount < 1)
            continue;

        bool *prepared = &materialPrepared[a][variant][useFar];
        if (!*prepared && set->model.materialCount > 0)
        {
            MapShadow_AttachMaterial(&set->model.materials[0]);
            *prepared = true;
        }
        Rock_DrawItem(sys, e->itemIndex, set, e->tint);
    }
}

void MapProp_DrawRockSystemShadowCasters(MapRockSystem *sys, Shader depthShader)
{
    if (!sys || !sys->ready || !sys->items || sys->count <= 0)
        return;

    Vector3 focus = {0};
    float halfExtent = 0.0f;
    EnvShadow_GetActiveCaptureBounds(&focus, &halfExtent);
    const float cullBase = (halfExtent > 1.0f) ? halfExtent : 28.0f;
    const bool useFarShadowLod = (cullBase > 35.0f);

    Shader prevShaders[MAP_ROCK_ARCHETYPE_COUNT] = {0};
    Shader prevVariantShaders[MAP_ROCK_ARCHETYPE_COUNT][MAP_ROCK_VARIANTS_PER_ARCHETYPE - 1] = {{0}};
    Shader prevFarShaders[MAP_ROCK_ARCHETYPE_COUNT][MAP_ROCK_VARIANTS_PER_ARCHETYPE] = {{0}};
    for (int a = 0; a < MAP_ROCK_ARCHETYPE_COUNT; a++)
    {
        if (sys->models[a].ready && sys->models[a].model.materialCount > 0)
        {
            prevShaders[a] = sys->models[a].model.materials[0].shader;
            sys->models[a].model.materials[0].shader = depthShader;
        }
        for (int v = 0; v < MAP_ROCK_VARIANTS_PER_ARCHETYPE - 1; v++)
        {
            if (sys->variants[a][v].ready && sys->variants[a][v].model.materialCount > 0)
            {
                prevVariantShaders[a][v] = sys->variants[a][v].model.materials[0].shader;
                sys->variants[a][v].model.materials[0].shader = depthShader;
            }
        }
        if (useFarShadowLod)
        {
            for (int v = 0; v < MAP_ROCK_VARIANTS_PER_ARCHETYPE; v++)
            {
                if (sys->farModels[a][v].ready && sys->farModels[a][v].model.materialCount > 0)
                {
                    prevFarShaders[a][v] = sys->farModels[a][v].model.materials[0].shader;
                    sys->farModels[a][v].model.materials[0].shader = depthShader;
                }
            }
        }
    }

    const MapRockItem *restrict items = sys->items;
    const int totalItems = sys->count;
    for (int i = 0; i < totalItems; i++)
    {
        const MapRockItem *p = &items[i];
        // Tiny scree pebbles embedded in soil/stream beds are sub-texel and cast no readable
        // directional shadow; skipping them eliminates hundreds of per-pebble DrawModelEx calls.
        if (p->archetype == MAP_ROCK_SCREE && p->radiusScale < 0.35f)
            continue;
        const float dx = p->position.x - focus.x;
        const float dz = p->position.z - focus.z;
        const float pad = fmaxf(fabsf(p->radiusScale) * 2.0f, sys->poses ? sys->poses[i].radiusXZ : 0.0f);
        const float limit = cullBase + pad;
        if (fabsf(dx) > limit || fabsf(dz) > limit || (dx * dx + dz * dz > limit * limit))
            continue;

        const int a = (int)p->archetype;
        if (a < 0 || a >= MAP_ROCK_ARCHETYPE_COUNT)
            continue;
        const int variant = Rock_HashVariant(i, p->position.x, p->position.z);
        const MapRockSet *set = (useFarShadowLod && sys->farModels[a][variant].ready)
                                    ? &sys->farModels[a][variant]
                                    : Rock_ResolveArchetypeSet(sys, p->archetype, variant);
        if (!set->ready || set->model.materialCount < 1)
            continue;

        Rock_DrawItem(sys, i, set, WHITE);
    }

    rlDrawRenderBatchActive();

    for (int a = 0; a < MAP_ROCK_ARCHETYPE_COUNT; a++)
    {
        if (sys->models[a].ready && sys->models[a].model.materialCount > 0)
            sys->models[a].model.materials[0].shader = prevShaders[a];
        for (int v = 0; v < MAP_ROCK_VARIANTS_PER_ARCHETYPE - 1; v++)
        {
            if (sys->variants[a][v].ready && sys->variants[a][v].model.materialCount > 0)
                sys->variants[a][v].model.materials[0].shader = prevVariantShaders[a][v];
        }
        if (useFarShadowLod)
        {
            for (int v = 0; v < MAP_ROCK_VARIANTS_PER_ARCHETYPE; v++)
            {
                if (sys->farModels[a][v].ready && sys->farModels[a][v].model.materialCount > 0)
                    sys->farModels[a][v].model.materials[0].shader = prevFarShaders[a][v];
            }
        }
    }
}

static void RockSupp_Reset(void);

// Geometry and terrain queries run at map creation. Keep the authored XZ
// anchor, so shoreline, vegetation exclusion and trail clearances still agree.
typedef struct {
    const MapGroundSurface *ground;
    Vector3 center;
} RockGround;

static float Rock_GroundHeight(float x, float z, void *ctx)
{
    const RockGround *g = ctx;
    Vector3 p;
    return MapProp_SampleGroundSurface(g->ground, g->center, x, z, &p, NULL) ? p.y : NAN;
}

static const MapRockSet *Rock_ItemSet(const MapRockSystem *sys, int id)
{
    const MapRockItem *p = &sys->items[id];
    return Rock_ResolveArchetypeSet(sys, p->archetype, Rock_HashVariant(id, p->position.x, p->position.z));
}

// Estimate the tangent from opposite samples. A missing edge or an abrupt
// drop beyond the playable rim must not tip a rock into the void.
static void Rock_FitTilt(MapRockPose *pose, const MapRockItem *p, float y,
                         float (*height)(float, float, void *), void *ctx)
{
    static const Vector2 axes[] = {{1,0},{0,1},{0.707107f,0.707107f},{-0.707107f,0.707107f}};
    float r = fmaxf(0.06f, p->radiusScale * 0.69f);
    float gx = 0, gz = 0;
    for (int j = 0; j < 4; j++) {
        float dx = r * axes[j].x, dz = r * axes[j].y;
        float a = height(p->position.x + dx, p->position.z + dz, ctx);
        float b = height(p->position.x - dx, p->position.z - dz, ctx);
        if (!isfinite(a) || !isfinite(b) || fabsf(a-y) > 1.8f*r || fabsf(b-y) > 1.8f*r) continue;
        float slope = (a-b) / (2*r);
        gx += axes[j].x * slope * 0.5f;
        gz += axes[j].y * slope * 0.5f;
    }
    float slope = sqrtf(gx*gx + gz*gz);
    if (slope < 0.025f) return;
    // Low stones settle almost flush. Tall columns keep their vertical strike.
    float flat = 1.0f - Rock_Smoothstep(0.32f, 1.20f, p->heightScale / p->radiusScale);
    float follow = Rock_Mix(0.18f, 0.94f, flat);
    if (p->archetype == MAP_ROCK_SLATE || p->archetype == MAP_ROCK_RIVER_STONE ||
        p->archetype == MAP_ROCK_SCREE) follow = fmaxf(follow, 0.87f);
    float tilt = fminf(atanf(slope), 0.82f) * follow;
    Quaternion qTilt = QuaternionFromAxisAngle((Vector3){-gz/slope,0,gx/slope}, tilt);
    Quaternion qYaw = QuaternionFromAxisAngle((Vector3){0,1,0}, p->rotationDeg * DEG2RAD);
    QuaternionToAxisAngle(QuaternionMultiply(qTilt, qYaw), &pose->axis, &pose->degrees);
    pose->degrees *= RAD2DEG;
}

static Vector3 Rock_Offset(const MapRockItem *p, Matrix rotation, const float *v)
{
    return Vector3Transform((Vector3){v[0]*p->radiusScale, v[1]*p->heightScale,
                                      v[2]*p->radiusScale}, rotation);
}

static void Rock_Seat(MapRockSystem *sys, int id, float (*height)(float, float, void *), void *ctx)
{
    MapRockItem *p = &sys->items[id];
    const MapRockSet *set = Rock_ItemSet(sys, id);
    if (!height || !set->ready || !set->model.meshCount) return;
    float y = height(p->position.x, p->position.z, ctx);
    if (!isfinite(y)) return;

    MapRockPose upright = {.axis = {0,1,0}, .degrees = p->rotationDeg};
    MapRockPose *pose = sys->poses ? &sys->poses[id] : &upright;
    if (sys->poses) Rock_FitTilt(pose, p, y, height, ctx);
    Matrix rotation = MatrixRotate(pose->axis, pose->degrees * DEG2RAD);
    const Mesh *mesh = &set->model.meshes[0];
    if (!mesh->vertices || mesh->vertexCount <= 0) return;

    // Choose a lower shoulder in each octant of the actual scaled variant.
    // The band around mid-depth spans wide slabs as well as narrow pillars.
    Vector3 support[8] = {0};
    float scores[8] = {0};
    float minY = FLT_MAX, maxY = -FLT_MAX, radiusSq = 0.0f;
    for (int v = 0; v < mesh->vertexCount; v++) {
        const float *src = &mesh->vertices[3*v];
        Vector3 o = Rock_Offset(p, rotation, src);
        minY = fminf(minY, o.y);
        maxY = fmaxf(maxY, o.y);
        radiusSq = fmaxf(radiusSq, o.x*o.x + o.z*o.z);
        if (src[1] >= 0.0f) continue;
        float depth = src[1] / set->localMinY;
        float r2 = src[0]*src[0] + src[2]*src[2];
        float score = r2 / (1.0f + 22.0f*(depth-0.62f)*(depth-0.62f));
        int j = (src[0] < 0.0f ? 4 : 0) + (src[2] < 0.0f ? 2 : 0) +
                (fabsf(src[0]) < fabsf(src[2]) ? 1 : 0);
        if (score > scores[j]) { scores[j] = score; support[j] = o; }
    }
    pose->radiusXZ = sqrtf(radiusSq);
    pose->minY = minY;
    pose->maxY = maxY;

    // Heights at which the shoulders touch soil. Use the lower quartile to
    // bury most of them without chasing an isolated gully or cliff sample.
    float contacts[8];
    int count = 0;
    for (int j = 0; j < 8; j++) {
        if (scores[j] <= 0.0f) continue;
        Vector3 o = support[j];
        float h = height(p->position.x + o.x, p->position.z + o.z, ctx);
        if (!isfinite(h) || fabsf(h-y) > 2.0f*p->radiusScale) continue;
        float contact = h - o.y;
        int k = count++;
        while (k > 0 && contacts[k-1] > contact) { contacts[k] = contacts[k-1]; k--; }
        contacts[k] = contact;
    }
    float half = 0.5f * (set->localMaxY - set->localMinY) * p->heightScale;
    float burial = (p->archetype == MAP_ROCK_RIVER_STONE || p->archetype == MAP_ROCK_SCREE) ? 0.30f : 0.16f;
    float centerY = y - burial * half;
    if (count >= 4) {
        float fitted = contacts[(count-1)/4] - (0.54f + burial) * half;
        centerY = Rock_Mix(centerY, fitted, 0.68f);
    }
    p->position.y = fmaxf(y - 0.55f*half, fminf(y + 0.04f*half, centerY));
}

bool MapProp_AddGroundedRock(MapRockSystem *sys, Vector3 pos, float radius, float height,
                             float rotationDeg, MapRockArchetype type,
                             float (*sampleGroundY)(float, float, void *), void *ctx)
{
    if (!sampleGroundY || !(radius > 0.0f) || !(height > 0.0f) ||
        !isfinite(radius) || !isfinite(height) || !isfinite(rotationDeg) ||
        !isfinite(pos.x) || !isfinite(pos.y) || !isfinite(pos.z) ||
        !MapProp_AddRockItem(sys, pos, radius, height, rotationDeg, type)) return false;
    Rock_Seat(sys, sys->count-1, sampleGroundY, ctx);
    return true;
}

int MapProp_AddGroundedRockCluster(MapRockSystem *sys, MapRockItem anchor, int count,
                                   float clusterRadius, unsigned int seed,
                                   float (*sampleGroundY)(float, float, void *),
                                   bool (*allowSite)(float, float, float, void *), void *ctx)
{
    if (!sys || !sys->ready || sys->count >= sys->capacity || count <= 0 ||
        !sampleGroundY || !isfinite(clusterRadius) || clusterRadius <= 0.0f) return 0;
    int first = sys->count;
    Vector3 center = anchor.position;
    float r = anchor.radiusScale;
    if (!isfinite(center.x) || !isfinite(center.z) || !isfinite(r) || r <= 0 ||
        (allowSite && !allowSite(center.x, center.z, r, ctx))) return 0;
    center.y = sampleGroundY(center.x, center.z, ctx);
    if (!MapProp_AddGroundedRock(sys, center, r, anchor.heightScale, anchor.rotationDeg,
                                 anchor.archetype, sampleGroundY, ctx)) return 0;

    // Grow short irregular spurs. Prefer a slight downhill step and contact
    // with a neighbour, rejecting crowded spots and abrupt changes in level.
    if (count > sys->capacity - first) count = sys->capacity - first;
    for (int j = 1; j < count; ++j) {
        unsigned int key = seed + (unsigned int)j * 31u;
        float scale = (0.80f + 0.32f*Nature_Hash01(key)) / (1.25f + 0.55f*j);
        float radius = r * scale;
        float best = FLT_MAX;
        Vector3 site = {0};
        for (int k = 0; k < 8; ++k) {
            unsigned int s = key + (unsigned int)k*3u;
            int parent = first + (int)(Nature_HashU32(s+1) % (unsigned int)(sys->count-first));
            const MapRockItem *p = &sys->items[parent];
            float angle = 6.2831853f * Nature_Hash01(s+2);
            float d = (radius + p->radiusScale) * (0.83f + 0.31f*Nature_Hash01(s+3));
            float x = p->position.x + d*cosf(angle), z = p->position.z + d*sinf(angle);
            float dx = x-center.x, dz = z-center.z;
            float dist = sqrtf(dx*dx + dz*dz);
            if (dist > clusterRadius) continue;
            float nearest = FLT_MAX;
            for (int i = first; i < sys->count; ++i) {
                const MapRockItem *q = &sys->items[i];
                dx = x-q->position.x;
                dz = z-q->position.z;
                nearest = fminf(nearest, sqrtf(dx*dx + dz*dz)/(radius+q->radiusScale));
            }
            if (nearest < 0.74f) continue;
            float y = sampleGroundY(x, z, ctx);
            if (!isfinite(y) || fabsf(y-center.y) > dist) continue;
            float grade = (y-center.y) / dist;
            float cost = fabsf(nearest-0.95f) + 0.38f*fabsf(grade+0.24f);
            if (cost >= best || (allowSite && !allowSite(x,z,radius,ctx))) continue;
            site = (Vector3){x,y,z};
            best = cost;
        }
        if (best == FLT_MAX) continue;
        float yaw = anchor.rotationDeg + 82.0f*Nature_Hash01(key+25)-41.0f;
        float height = anchor.heightScale * scale * (0.52f + 0.45f*Nature_Hash01(key+26));
        if (!MapProp_AddGroundedRock(sys, site, radius, height, yaw,
                                     anchor.archetype, sampleGroundY, ctx)) break;
    }
    return sys->count-first;
}

void MapProp_PopulateRockItems(MapRockSystem *sys, const MapGroundSurface *ground,
                               Vector3 groundCenter, const MapRockItem *items, int itemCount)
{
    MapProp_PopulateScaledRockItems(sys, ground, groundCenter, items, itemCount, (MapRockScaleConfig){0});
}

void MapProp_AddCragPlacements(MapRockSystem *sys, const MapGroundSurface *ground,
                               Vector3 groundCenter, const Vector2 *points, int count,
                               float baseScale)
{
    if (!sys || !points || count <= 0)
        return;
    const float scaleBase = (baseScale > 0.0f) ? baseScale : 1.45f;
    for (int i = 0; i < count; i++)
    {
        Vector3 pos = {points[i].x, 0.0f, points[i].y};
        Vector3 normal;
        if (ground && ground->ready &&
            MapProp_SampleGroundSurface(ground, groundCenter, points[i].x, points[i].y, &pos, &normal))
        {
            const float rot = (float)((i * 67) % 360);
            const float scale = scaleBase + 0.35f * (float)(i % 3);
            RockGround surface = {ground, groundCenter};
            MapProp_AddGroundedRock(sys, pos, scale, scale * 0.85f, rot, MAP_ROCK_GRANITE,
                                    Rock_GroundHeight, &surface);
        }
    }
}

// Remember failed builds as well so the allocation is attempted once per
// immutable placement array.
static InfluenceIndex s_rockSuppIndex;

static void RockSupp_Reset(void)
{
    Influence_Clear(&s_rockSuppIndex);
}

static inline bool RockSupp_Valid(const MapRockItem *r)
{
    return isfinite(r->position.x) && isfinite(r->position.z) &&
           isfinite(r->radiusScale) && r->radiusScale > 1e-4f;
}

static bool RockSupp_Bounds(const void *source, int id, InfluenceBounds *bounds)
{
    const MapRockItem *r = (const MapRockItem *)source + id;
    if (!RockSupp_Valid(r)) return false;
    const double reach = (double)(r->radiusScale * 0.72f);
    const double pad = reach + 8.0 * FLT_EPSILON * fmax(1.0, reach);
    *bounds = (InfluenceBounds){
        r->position.x - pad, r->position.z - pad,
        r->position.x + pad, r->position.z + pad
    };
    return true;
}

static void RockSupp_Ensure(const MapRockItem *items, int count)
{
    if (s_rockSuppIndex.source == items && s_rockSuppIndex.count == count) return;
    int side = 8;
    while (side < 128 && side * side < count) side *= 2;
    if (count < 16) RockSupp_Reset();
    else Influence_Build(&s_rockSuppIndex, items, count, side, NULL,
                         RockSupp_Bounds, 4u * 1024u * 1024u);
    s_rockSuppIndex.source = items;
    s_rockSuppIndex.count = count;
}

static inline float RockSupp_EvaluateOne(float x, float z, const MapRockItem *item)
{
    if (!RockSupp_Valid(item)) return 1.0f;
    const float r = item->radiusScale;
    const float maxR = r * 0.72f;
    const float dx = x - item->position.x;
    if (fabsf(dx) > maxR) return 1.0f;
    const float dz = z - item->position.z;
    if (fabsf(dz) > maxR) return 1.0f;
    // Keep the exact old float32 falloff for ordinary geometry; use normalized
    // double precision only for radii whose squared values would overflow.
    if (maxR > 1e18f)
    {
        double d = hypot((double)x - item->position.x, (double)z - item->position.z);
        if (d <= (double)(r * 0.42f)) return 0.0f;
        if (d >= maxR) return 1.0f;
        float t = (float)((d - (double)(r * 0.42f)) / (double)(r * 0.30f));
        return t*t*(3.0f - 2.0f*t);
    }
    const float distSq = dx*dx + dz*dz;
    if (distSq > maxR*maxR) return 1.0f;
    const float coreR = r * 0.42f;
    if (distSq <= coreR*coreR) return 0.0f;
    const float t = (sqrtf(distSq) - coreR) / (r * 0.30f);
    return t*t*(3.0f - 2.0f*t);
}

float MapProp_EvaluateRockSuppression(float x, float z, const MapRockItem *items, int itemCount)
{
    if (!items || itemCount <= 0 || !isfinite(x) || !isfinite(z)) return 1.0f;
    RockSupp_Ensure(items, itemCount);
    int candidateCount;
    const int *ids = Influence_Query(&s_rockSuppIndex, items, itemCount, x, z,
                                     false, &candidateCount);
    float suppression = 1.0f;
    for (int i = 0; i < candidateCount; ++i)
    {
        float fade = RockSupp_EvaluateOne(x, z, items + (ids ? ids[i] : i));
        if (fade <= 0.0f) return 0.0f;
        if (fade < suppression) suppression = fade;
    }
    return suppression;
}

static inline Vector2 Rock_ClosestPointOnTriangleXZ(Vector2 p, Vector2 a, Vector2 b, Vector2 c)
{
    const Vector2 ab = {b.x - a.x, b.y - a.y};
    const Vector2 ac = {c.x - a.x, c.y - a.y};
    const Vector2 ap = {p.x - a.x, p.y - a.y};
    const float d1 = ab.x * ap.x + ab.y * ap.y;
    const float d2 = ac.x * ap.x + ac.y * ap.y;
    if (d1 <= 0.0f && d2 <= 0.0f)
        return a;

    const Vector2 bp = {p.x - b.x, p.y - b.y};
    const float d3 = ab.x * bp.x + ab.y * bp.y;
    const float d4 = ac.x * bp.x + ac.y * bp.y;
    if (d3 >= 0.0f && d4 <= d3)
        return b;

    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f)
    {
        const float v = d1 / (d1 - d3);
        return (Vector2){a.x + v * ab.x, a.y + v * ab.y};
    }

    const Vector2 cp = {p.x - c.x, p.y - c.y};
    const float d5 = ab.x * cp.x + ab.y * cp.y;
    const float d6 = ac.x * cp.x + ac.y * cp.y;
    if (d6 >= 0.0f && d5 <= d6)
        return c;

    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f)
    {
        const float w = d2 / (d2 - d6);
        return (Vector2){a.x + w * ac.x, a.y + w * ac.y};
    }

    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
    {
        const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return (Vector2){b.x + w * (c.x - b.x), b.y + w * (c.y - b.y)};
    }

    const float denom = 1.0f / (va + vb + vc);
    const float v = vb * denom;
    const float w = vc * denom;
    return (Vector2){a.x + ab.x * v + ac.x * w, a.y + ab.y * v + ac.y * w};
}

// Lightweight cached spatial hash for O(1) rock collision queries (rebuilt only when sys/count changes)
#define ROCK_HASH_BUCKETS 512
#define ROCK_HASH_CELL 12.0f
static const MapRockSystem *s_rockHashSys = NULL;
static const MapRockItem *s_rockHashItems = NULL;
static int s_rockHashCount = -1;
static float s_rockMaxBroadR = 12.0f;
static int s_rockHead[ROCK_HASH_BUCKETS];
static int *s_rockNext = NULL;
static int s_rockNextCap = 0;

static inline unsigned int RockHashCell(int cx, int cz)
{
    return (((unsigned int)cx * 73856093u) ^ ((unsigned int)cz * 19349663u)) & (ROCK_HASH_BUCKETS - 1u);
}

static void EnsureRockCollisionHash(const MapRockSystem *sys)
{
    if (s_rockHashSys == sys && s_rockHashItems == sys->items && s_rockHashCount == sys->count)
        return;
    if (sys->count > s_rockNextCap)
    {
        RL_FREE(s_rockNext);
        s_rockNextCap = sys->count + 64;
        s_rockNext = (int *)RL_MALLOC((size_t)s_rockNextCap * sizeof(int));
    }
    memset(s_rockHead, 0xff, sizeof(s_rockHead));
    if (!s_rockNext)
        return;
    float maxBroad = 4.0f;
    const float invCell = 1.0f / ROCK_HASH_CELL;
    for (int i = 0; i < sys->count; i++)
    {
        const float mr = fmaxf(fabsf(sys->items[i].radiusScale), fabsf(sys->items[i].heightScale)) * 1.45f;
        if (sys->poses) maxBroad = fmaxf(maxBroad, sys->poses[i].radiusXZ);
        if (mr > maxBroad)
            maxBroad = mr;
        const int cx = (int)Rock_FastFloorI32(sys->items[i].position.x * invCell);
        const int cz = (int)Rock_FastFloorI32(sys->items[i].position.z * invCell);
        const unsigned int b = RockHashCell(cx, cz);
        s_rockNext[i] = s_rockHead[b];
        s_rockHead[b] = i;
    }
    s_rockMaxBroadR = maxBroad;
    s_rockHashSys = sys;
    s_rockHashItems = sys->items;
    s_rockHashCount = sys->count;
}

void MapProp_UnloadRockSystem(MapRockSystem *sys)
{
    if (!sys || !sys->ready)
        return;
    for (int a = 0; a < MAP_ROCK_ARCHETYPE_COUNT; a++)
    {
        if (sys->models[a].ready)
            MapProp_UnloadRocks(&sys->models[a]);
        for (int v = 0; v < MAP_ROCK_VARIANTS_PER_ARCHETYPE - 1; v++)
        {
            if (sys->variants[a][v].ready)
                MapProp_UnloadRocks(&sys->variants[a][v]);
        }
        for (int v = 0; v < MAP_ROCK_VARIANTS_PER_ARCHETYPE; v++)
            MapProp_UnloadRocks(&sys->farModels[a][v]);
    }
    if (s_rockHashSys == sys || s_rockHashItems == sys->items)
    {
        s_rockHashSys = NULL;
        s_rockHashItems = NULL;
        s_rockHashCount = -1;
    }
    // The suppression source can be a separate map-owned placement array.
    RockSupp_Reset();
    if (sys->items)
    {
        RL_FREE(sys->items);
        sys->items = NULL;
    }
    RL_FREE(sys->poses);
    *sys = (MapRockSystem){0};
}

void MapProp_ResolveRockSystemCollision(const MapRockSystem *sys, Vector3 *pos,
                                        float agentRadius, float stepHeight,
                                        float *inOutGroundY)
{
    if (!sys || !sys->ready || !sys->items || sys->count <= 0 || !pos)
        return;

    EnsureRockCollisionHash(sys);
    if (!s_rockNext)
        return;

    const float invCell = 1.0f / ROCK_HASH_CELL;
    const int px = (int)Rock_FastFloorI32(pos->x * invCell);
    const int pz = (int)Rock_FastFloorI32(pos->z * invCell);
    int cellSpan = (int)ceilf((s_rockMaxBroadR + agentRadius + 0.5f) * invCell);
    if (cellSpan < 1)
        cellSpan = 1;
    if (cellSpan > 3)
        cellSpan = 3;

    const float agentRadiusSq = agentRadius * agentRadius;
    float supportY = inOutGroundY ? *inOutGroundY : pos->y;

    for (int dzc = -cellSpan; dzc <= cellSpan; dzc++)
    {
        for (int dxc = -cellSpan; dxc <= cellSpan; dxc++)
        {
            const unsigned int b = RockHashCell(px + dxc, pz + dzc);
            for (int i = s_rockHead[b]; i >= 0; i = s_rockNext[i])
            {
                const MapRockItem *p = &sys->items[i];
                if (p->archetype == MAP_ROCK_SCREE && p->radiusScale < 0.35f)
                    continue;
                if (p->radiusScale <= 1e-4f || p->heightScale <= 1e-4f)
                    continue;

                const int variant = Rock_HashVariant(i, p->position.x, p->position.z);
                const MapRockSet *set = Rock_ResolveArchetypeSet(sys, p->archetype, variant);
                if (!set || !set->ready || set->model.meshCount < 1)
                    continue;

                const MapRockPose *pose = sys->poses ? &sys->poses[i] : NULL;
                const float extent = pose && pose->radiusXZ > 0 ? pose->radiusXZ :
                                     set->boundsRadius * fmaxf(p->radiusScale, p->heightScale);
                const float broadR = extent + agentRadius + 0.5f;
                float dx = pos->x - p->position.x;
                if (fabsf(dx) > broadR)
                    continue;
                float dz = pos->z - p->position.z;
                if (fabsf(dz) > broadR)
                    continue;
                if (dx * dx + dz * dz > broadR * broadR)
                    continue;
                float top = pose && pose->radiusXZ > 0 ? pose->maxY : set->localMaxY * p->heightScale;
                if (pos->y > p->position.y + top + 1.0f)
                    continue;

                const Mesh *m = &set->model.meshes[0];
                if (!m->vertices || m->triangleCount <= 0)
                    continue;

                // A tilted mesh no longer has a vertical local Y axis. Transform
                // just the nearby candidates once for both triangle passes.
                float sinT = 0, cosT = 1;
                float radiusScale = p->radiusScale, heightScale = p->heightScale;
                const float *verts = m->vertices;
                if (pose && (pose->axis.x != 0 || pose->axis.z != 0)) {
                    // Largest generated shell has 1280 triangles before indexing.
                    static float rotated[1280 * 3 * 3];
                    if (m->vertexCount > 1280 * 3) continue;
                    Matrix rotation = MatrixRotate(pose->axis, pose->degrees * DEG2RAD);
                    for (int v = 0; v < m->vertexCount; v++) {
                        Vector3 o = Rock_Offset(p, rotation, &verts[3*v]);
                        rotated[3*v] = o.x;
                        rotated[3*v+1] = o.y;
                        rotated[3*v+2] = o.z;
                    }
                    verts = rotated;
                    radiusScale = heightScale = 1.0f;
                } else {
                    Nature_FastSinCos(p->rotationDeg * DEG2RAD, &sinT, &cosT);
                }
                const float invR = 1.0f / radiusScale;
                const float localAgentR = agentRadius * invR;
                float lx = (dx * cosT - dz * sinT) * invR;
                float lz = (dx * sinT + dz * cosT) * invR;

                const unsigned short *restrict indices = m->indices;
                const int triCount = m->triangleCount;

                // Pass 1: Exact barycentric walkable surface height on top-facing triangles
                for (int t = 0; t < triCount; t++)
                {
                    const unsigned int i0 = indices ? indices[t * 3 + 0] : (unsigned int)(t * 3 + 0);
                    const unsigned int i1 = indices ? indices[t * 3 + 1] : (unsigned int)(t * 3 + 1);
                    const unsigned int i2 = indices ? indices[t * 3 + 2] : (unsigned int)(t * 3 + 2);

                    const float v0x = verts[i0 * 3 + 0], v0z = verts[i0 * 3 + 2];
                    const float v1x = verts[i1 * 3 + 0], v1z = verts[i1 * 3 + 2];
                    const float v2x = verts[i2 * 3 + 0], v2z = verts[i2 * 3 + 2];

                    // Fast 2D XZ AABB reject (~90% of triangles rejected before cross products)
                    const float minTx = fminf(v0x, fminf(v1x, v2x)) - 0.05f;
                    const float maxTx = fmaxf(v0x, fmaxf(v1x, v2x)) + 0.05f;
                    if (lx < minTx || lx > maxTx)
                        continue;
                    const float minTz = fminf(v0z, fminf(v1z, v2z)) - 0.05f;
                    const float maxTz = fmaxf(v0z, fmaxf(v1z, v2z)) + 0.05f;
                    if (lz < minTz || lz > maxTz)
                        continue;

                    const float v0y = verts[i0 * 3 + 1];
                    const float v1y = verts[i1 * 3 + 1];
                    const float v2y = verts[i2 * 3 + 1];

                    const float e1x = v1x - v0x, e1y = v1y - v0y, e1z = v1z - v0z;
                    const float e2x = v2x - v0x, e2y = v2y - v0y, e2z = v2z - v0z;
                    const float ny = e1z * e2x - e1x * e2z;
                    if (ny <= 1e-6f)
                        continue;

                    const float nx = e1y * e2z - e1z * e2y;
                    const float nz = e1x * e2y - e1y * e2x;
                    // ny / sqrt(nx^2 + ny^2 + nz^2) < 0.25  <=>  ny^2 < 0.0625 * (nx^2 + ny^2 + nz^2)
                    if (ny * ny < 0.0625f * (nx * nx + ny * ny + nz * nz))
                        continue;

                    const float denom = e1x * e2z - e2x * e1z;
                    if (fabsf(denom) < 1e-7f)
                        continue;
                    const float d2x = lx - v0x, d2z = lz - v0z;
                    const float invDen = 1.0f / denom;
                    const float u = (d2x * e2z - e2x * d2z) * invDen;
                    const float v = (e1x * d2z - d2x * e1z) * invDen;
                    const float w = 1.0f - u - v;
                    if (u >= -0.04f && v >= -0.04f && w >= -0.04f)
                    {
                        const float localY = w * v0y + u * v1y + v * v2y;
                        const float surfY = p->position.y + localY * heightScale;
                        if (pos->y >= surfY - stepHeight && surfY > supportY)
                            supportY = surfY;
                    }
                }

                // Pass 2: Exact mesh-triangle horizontal push-out for body overlap above stepHeight
                const float effectiveGround = (supportY > pos->y) ? supportY : pos->y;
                const float bodyMinY = effectiveGround + stepHeight;
                const float bodyMaxY = effectiveGround + 1.65f;
                for (int t = 0; t < triCount; t++)
                {
                    const unsigned int i0 = indices ? indices[t * 3 + 0] : (unsigned int)(t * 3 + 0);
                    const unsigned int i1 = indices ? indices[t * 3 + 1] : (unsigned int)(t * 3 + 1);
                    const unsigned int i2 = indices ? indices[t * 3 + 2] : (unsigned int)(t * 3 + 2);

                    const float v0y = verts[i0 * 3 + 1];
                    const float v1y = verts[i1 * 3 + 1];
                    const float v2y = verts[i2 * 3 + 1];
                    const float triMinY = p->position.y + fminf(v0y, fminf(v1y, v2y)) * heightScale;
                    const float triMaxY = p->position.y + fmaxf(v0y, fmaxf(v1y, v2y)) * heightScale;
                    if (triMaxY <= bodyMinY || triMinY >= bodyMaxY)
                        continue;

                    const float v0x = verts[i0 * 3 + 0], v0z = verts[i0 * 3 + 2];
                    const float v1x = verts[i1 * 3 + 0], v1z = verts[i1 * 3 + 2];
                    const float v2x = verts[i2 * 3 + 0], v2z = verts[i2 * 3 + 2];

                    // Fast 2D XZ AABB reject before closest-point-on-triangle projection
                    if (lx + localAgentR < fminf(v0x, fminf(v1x, v2x)) ||
                        lx - localAgentR > fmaxf(v0x, fmaxf(v1x, v2x)) ||
                        lz + localAgentR < fminf(v0z, fminf(v1z, v2z)) ||
                        lz - localAgentR > fmaxf(v0z, fmaxf(v1z, v2z)))
                        continue;

                    const Vector2 cp = Rock_ClosestPointOnTriangleXZ((Vector2){lx, lz},
                                                                     (Vector2){v0x, v0z},
                                                                     (Vector2){v1x, v1z},
                                                                     (Vector2){v2x, v2z});
                    const float lPushX = (lx - cp.x) * radiusScale;
                    const float lPushZ = (lz - cp.y) * radiusScale;
                    const float distSq = lPushX * lPushX + lPushZ * lPushZ;
                    if (distSq >= agentRadiusSq)
                        continue;

                    float wPushX, wPushZ;
                    if (distSq > 1e-6f)
                    {
                        const float dist = sqrtf(distSq);
                        const float mag = agentRadius - dist;
                        const float invDist = 1.0f / dist;
                        const float nLx = lPushX * invDist;
                        const float nLz = lPushZ * invDist;
                        wPushX = (nLx * cosT + nLz * sinT) * mag;
                        wPushZ = (-nLx * sinT + nLz * cosT) * mag;
                    }
                    else
                    {
                        const float e1x = v1x - v0x, e1y = v1y - v0y, e1z = v1z - v0z;
                        const float e2x = v2x - v0x, e2y = v2y - v0y, e2z = v2z - v0z;
                        const float tnx = e1y * e2z - e1z * e2y;
                        const float tnz = e1x * e2y - e1y * e2x;
                        const float tLenSq = tnx * tnx + tnz * tnz;
                        if (tLenSq < 1e-10f)
                            continue;
                        const float invTLen = 1.0f / sqrtf(tLenSq);
                        const float nLx = tnx * invTLen;
                        const float nLz = tnz * invTLen;
                        wPushX = (nLx * cosT + nLz * sinT) * agentRadius;
                        wPushZ = (-nLx * sinT + nLz * cosT) * agentRadius;
                    }

                    pos->x += wPushX;
                    pos->z += wPushZ;
                    dx = pos->x - p->position.x;
                    dz = pos->z - p->position.z;
                    lx = (dx * cosT - dz * sinT) * invR;
                    lz = (dx * sinT + dz * cosT) * invR;
                }
            }
        }
    }

    if (inOutGroundY)
        *inOutGroundY = supportY;
}

// Generalized rock-shelter spatial index (replaces per-map private grids).
static InfluenceIndex s_rockShelterIndex;
static float s_rockShelterRadius = 3.4f;

static bool RockShelter_Bounds(const void *source, int id, InfluenceBounds *bounds)
{
    const MapRockItem *rk = (const MapRockItem *)source + id;
    if (rk->archetype == MAP_ROCK_SCREE || !RockSupp_Valid(rk)) return false;
    const double r = (double)(rk->radiusScale + s_rockShelterRadius) +
                     0.0001 * (1.0 + fabs((double)rk->position.x) + fabs((double)rk->position.z) + (double)rk->radiusScale);
    *bounds = (InfluenceBounds){
        rk->position.x - r, rk->position.z - r,
        rk->position.x + r, rk->position.z + r
    };
    return true;
}

bool MapProp_BeginRockShelterIndex(const MapRockItem *items, int count,
                                   float shelterRadius, Vector4 domain)
{
    s_rockShelterRadius = (shelterRadius > 0.1f) ? shelterRadius : 3.4f;
    if (!items || count <= 0) {
        Influence_Clear(&s_rockShelterIndex);
        return false;
    }
    int side = 16;
    while (side < 128 && side * side < count) side *= 2;
    const InfluenceBounds *boundsPtr = NULL;
    InfluenceBounds dom = {0};
    if (domain.z > 0.0f && domain.w > 0.0f) {
        dom = (InfluenceBounds){domain.x, domain.y, (double)domain.x + domain.z, (double)domain.y + domain.w};
        boundsPtr = &dom;
    }
    return Influence_Build(&s_rockShelterIndex, items, count, side, boundsPtr,
                           RockShelter_Bounds, 4u * 1024u * 1024u);
}

void MapProp_EndRockShelterIndex(void)
{
    Influence_Clear(&s_rockShelterIndex);
}

bool MapProp_EvaluateRockShelter(float x, float z, const MapRockItem *items, int count,
                                 float shelterRadius, float clearPadding, float *outShelter)
{
    float shelter = 0.0f;
    if (outShelter) *outShelter = 0.0f;
    if (!items || count <= 0 || !isfinite(x) || !isfinite(z)) return true;

    const float sRad = (shelterRadius > 0.1f) ? shelterRadius : 3.4f;
    const float falloff = fmaxf(sRad - 0.6f, 0.5f);
    const float pad = (clearPadding >= 0.0f) ? clearPadding : 0.05f;
    int candidateCount = 0;
    const int *ids = Influence_Query(&s_rockShelterIndex, items, count, x, z, true, &candidateCount);
    for (int ci = 0; ci < candidateCount; ++ci) {
        const MapRockItem *rk = &items[ids ? ids[ci] : ci];
        if (rk->archetype == MAP_ROCK_SCREE || !RockSupp_Valid(rk)) continue;
        const float dx = x - rk->position.x;
        const float dz = z - rk->position.z;
        const float maxR = rk->radiusScale + sRad;
        const float d2 = dx * dx + dz * dz;
        if (d2 < maxR * maxR) {
            const float dist = sqrtf(d2) - rk->radiusScale * 0.90f;
            if (dist < pad) return false;
            const float w = fmaxf(0.0f, 1.0f - dist / falloff);
            if (w > shelter) shelter = w;
        }
    }
    if (outShelter) *outShelter = shelter;
    return true;
}

// Intersect a vertical line with a placed mesh. Only grouped formations need
// this exact support query, once at load time. Heights are relative to origin.
static bool Rock_Section(const MapRockSystem *sys, int id, float x, float z, float *lo, float *hi)
{
    const MapRockSet *set = Rock_ItemSet(sys, id);
    if (!set->ready || set->model.meshCount < 1) return false;
    const Mesh *m = &set->model.meshes[0];
    if (!m->vertices) return false;
    const MapRockItem *p = &sys->items[id];
    const MapRockPose *pose = sys->poses ? &sys->poses[id] : NULL;
    Matrix rotation = pose ? MatrixRotate(pose->axis, pose->degrees * DEG2RAD)
                           : MatrixRotateY(p->rotationDeg * DEG2RAD);
    *lo = FLT_MAX;
    *hi = -FLT_MAX;
    x -= p->position.x;
    z -= p->position.z;
    for (int i = 0; i < m->triangleCount * 3; i += 3) {
        Vector3 v[3];
        for (int j = 0; j < 3; j++) {
            int k = m->indices ? m->indices[i+j] : i+j;
            v[j] = Rock_Offset(p, rotation, &m->vertices[3*k]);
        }
        Vector3 a = Vector3Subtract(v[1], v[0]), b = Vector3Subtract(v[2], v[0]);
        float det = a.x*b.z - a.z*b.x;
        if (fabsf(det) < 1e-8f) continue;
        float u = ((x-v[0].x)*b.z - (z-v[0].z)*b.x) / det;
        float w = ((z-v[0].z)*a.x - (x-v[0].x)*a.z) / det;
        if (u < -1e-5f || w < -1e-5f || u+w > 1.00001f) continue;
        float h = v[0].y + a.y*u + b.y*w;
        *lo = fminf(*lo, h);
        *hi = fmaxf(*hi, h);
    }
    return *hi > *lo;
}

// The two stones immediately before the paired lintels are their piers.
// Preserve the opening even when horizontal and vertical map scales differ.
static void Rock_FitArch(MapRockSystem *sys, int first, RockGround *surface, float rise)
{
    MapRockItem *pier = &sys->items[first], *beam = pier + 2;
    Vector3 a = pier[0].position, b = pier[1].position;
    float dx = b.x-a.x, dz = b.z-a.z, span = hypotf(dx,dz);
    float ground[2] = {Rock_GroundHeight(a.x,a.z,surface), Rock_GroundHeight(b.x,b.z,surface)};
    if (!isfinite(ground[0]) || !isfinite(ground[1]) || span < 0.1f) return;
    float floorY = fmaxf(ground[0], ground[1]);
    for (int k = 1; k < 4; ++k)
        floorY = fmaxf(floorY, Rock_GroundHeight(a.x+dx*k*0.25f, a.z+dz*k*0.25f, surface));
    float underside = floorY + fmaxf(2.05f, 0.68f * rise);
    for (int j = 0; j < 2; ++j) {
        int id = first + j, top = id + 2;
        const MapRockSet *cap = Rock_ItemSet(sys, top);
        if (!cap->ready) continue;
        float angle = atan2f(-dz, dx)*RAD2DEG + 180.0f*j;
        beam[j].rotationDeg = angle;
        if (sys->poses) sys->poses[top].degrees = angle;
        beam[j].radiusScale = fmaxf(beam[j].radiusScale, span * 0.35f);
        // A lintel should read as a slab even for a columnar basalt mesh.
        float capDepth = cap->localMaxY - cap->localMinY;
        beam[j].heightScale = fminf(beam[j].heightScale, 0.60f*beam[j].radiusScale / capDepth);
        beam[j].position.y = underside - cap->localMinY * beam[j].heightScale;
        // Both surfaces are evaluated at the same point inside the support.
        float x = Rock_Mix(pier[j].position.x, beam[j].position.x, 0.20f);
        float z = Rock_Mix(pier[j].position.z, beam[j].position.z, 0.20f);
        float bottom, peak, soffit, roof;
        if (!Rock_Section(sys, id, x, z, &bottom, &peak) || peak <= 0.0f ||
            !Rock_Section(sys, top, x, z, &soffit, &roof)) continue;
        float overlap = fminf(0.20f * (roof-soffit), 0.35f * beam[j].heightScale);
        pier[j].position.y = ground[j] - 0.12f * pier[j].heightScale;
        pier[j].heightScale *= (beam[j].position.y + soffit + overlap - pier[j].position.y) / peak;
    }
}

static bool Rock_IsTorChild(const MapRockItem *base, const MapRockItem *item)
{
    if (base->archetype != MAP_ROCK_GRANITE || item->radiusScale >= base->radiusScale ||
        item->archetype == MAP_ROCK_SCREE) return false;
    float lift = item->position.y - base->position.y;
    return lift > base->heightScale * 0.25f && lift < base->heightScale * 0.60f &&
           hypotf(item->position.x-base->position.x, item->position.z-base->position.z)
               <= base->radiusScale * 0.52f;
}

void MapProp_PopulateScaledRockItems(MapRockSystem *sys, const MapGroundSurface *ground,
                                     Vector3 groundCenter, const MapRockItem *sourceItems, int count,
                                     MapRockScaleConfig cfg)
{
    if (!sys || !sourceItems || count <= 0) return;
    RockSupp_Reset();
    const float sx = cfg.scaleXZ > 0.0f ? cfg.scaleXZ : 1.0f;
    const float sy = cfg.scaleY > 0.0f ? cfg.scaleY : 1.0f;
    const float sr = 1.0f + (cfg.radiusScaleFactor > 0.0f ? cfg.radiusScaleFactor : 0.35f) * (sx-1.0f);
    const float sh = 1.0f + (cfg.heightScaleFactor > 0.0f ? cfg.heightScaleFactor : 0.25f) * (sy-1.0f);
    const int first = sys->count;
    const bool arch = cfg.seatingMode == MAP_ROCK_SEATING_ARCH_LINTELS &&
                      cfg.archStartIndex >= 2 && cfg.archEndIndex == cfg.archStartIndex+1 &&
                      cfg.archEndIndex < count && cfg.archEndIndex < sys->capacity-first;
    RockGround surface = {ground, groundCenter};
    int anchor = -1;
    for (int i = 0; i < count; ++i) {
        const MapRockItem *item = &sourceItems[i];
        Vector3 pos = {item->position.x*sx, item->position.y*sy, item->position.z*sx};
        bool grouped = arch && i >= cfg.archStartIndex-2 && i <= cfg.archEndIndex;
        bool child = cfg.seatingMode == MAP_ROCK_SEATING_STACKED_TORS && anchor >= 0 &&
                     Rock_IsTorChild(&sourceItems[anchor], item);
        if (child) {
            // Scale within a formation by rock size, not by world distance.
            const Vector3 origin = sourceItems[anchor].position;
            pos.x = origin.x*sx + (item->position.x-origin.x)*sr;
            pos.z = origin.z*sx + (item->position.z-origin.z)*sr;
        }
        if (!MapProp_AddRockItem(sys, pos, item->radiusScale*sr, item->heightScale*sh,
                                 item->rotationDeg, item->archetype)) break;
        int id = first+i;
        if (grouped) {
            if (i == cfg.archEndIndex) {
                int start = cfg.archStartIndex-2;
                float rise = sourceItems[start+2].position.y - sourceItems[start].position.y;
                Rock_FitArch(sys, first+start, &surface, rise*sy);
            }
            continue;
        }
        if (child) {
            float bottom, peak, foot, crown;
            if (Rock_Section(sys, first+anchor, pos.x, pos.z, &bottom, &peak) &&
                Rock_Section(sys, id, pos.x, pos.z, &foot, &crown)) {
                // Side shoulders grow out of the same mass. A central crown
                // rests higher, still interlocking with the underlying stone.
                float lift = (item->position.y-sourceItems[anchor].position.y) /
                             sourceItems[anchor].heightScale;
                float cover = Rock_Mix(0.52f, 0.20f, Rock_Smoothstep(0.34f,0.48f,lift));
                float overlap = fminf(cover*(crown-foot), 0.68f*(peak-bottom));
                sys->items[id].position.y = sys->items[first+anchor].position.y + peak-foot-overlap;
                continue;
            }
        }
        anchor = i;
        Rock_Seat(sys, id, Rock_GroundHeight, &surface);
    }
}
