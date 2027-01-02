// Meadow System (Grass tufts, cubic Bézier blade generation, LODs, and meadow rendering).
// Split from map_props_nature.inl for clean modular domain separation.
#include <limits.h>

static inline float Nature_FastInvSqrt(float x)
{
    if (!(x > 1e-12f) || !isfinite(x))
        return 0.0f;
    return 1.0f / sqrtf(x);
}

static inline Vector3 Nature_FastNormalize(Vector3 v)
{
    const float lenSq = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(lenSq > 1e-12f) || !isfinite(lenSq))
        return (Vector3){0.0f, 1.0f, 0.0f};
    const float invLen = 1.0f / sqrtf(lenSq);
    return (Vector3){v.x * invLen, v.y * invLen, v.z * invLen};
}

static inline void Nature_AddTexturedQuadUV(Mesh *mesh, int *cursor,
                                            Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3,
                                            Vector3 normal, float phase, float h0, float h1,
                                            Color c0, Color c1,
                                            float u0, float v0, float u1, float v1)
{
    const int base = *cursor;
    Nature_AddQuad(mesh, cursor, p0, p1, p2, p3, normal, phase, h0, h1, c0, c1);
    Nature_SetUv2(mesh, base + 0, u0, v1);
    Nature_SetUv2(mesh, base + 1, u1, v1);
    Nature_SetUv2(mesh, base + 2, u1, v0);
    Nature_SetUv2(mesh, base + 3, u0, v1);
    Nature_SetUv2(mesh, base + 4, u1, v0);
    Nature_SetUv2(mesh, base + 5, u0, v0);
}

static inline void Nature_AddPointedBladeTip(Mesh *mesh, int *cursor, Vector3 p0, Vector3 p1,
                                             Vector3 tip, Vector3 normal, float phase,
                                             float h0, Color c0, Color c1)
{
    const int base = *cursor;
    Nature_SetVertex(mesh, base + 0, p0, normal, phase, h0, c0);
    Nature_SetVertex(mesh, base + 1, p1, normal, phase, h0, c0);
    Nature_SetVertex(mesh, base + 2, tip, normal, phase, 1.0f, c1);
    Nature_SetUv2(mesh, base + 0, 0.0f, h0);
    Nature_SetUv2(mesh, base + 1, 1.0f, h0);
    Nature_SetUv2(mesh, base + 2, 0.5f, 1.0f);
    *cursor = base + 3;
}

static inline void Nature_AddCurvedBladeQuad(Mesh *mesh, int *cursor,
                                             Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3,
                                             Vector3 n0, Vector3 n1, Vector3 n2, Vector3 n3,
                                             float phase, float h0, float h1, Color c0, Color c1)
{
    const int base = *cursor;
    Nature_SetVertex(mesh, base + 0, p0, n0, phase, h0, c0);
    Nature_SetVertex(mesh, base + 1, p1, n1, phase, h0, c0);
    Nature_SetVertex(mesh, base + 2, p2, n2, phase, h1, c1);
    Nature_SetVertex(mesh, base + 3, p0, n0, phase, h0, c0);
    Nature_SetVertex(mesh, base + 4, p2, n2, phase, h1, c1);
    Nature_SetVertex(mesh, base + 5, p3, n3, phase, h1, c1);
    // Transverse coordinate u in [-1.0, +1.0] across blade width (for midrib & SSS translucency)
    Nature_SetUv2(mesh, base + 0, -1.0f, h0);
    Nature_SetUv2(mesh, base + 1, 1.0f, h0);
    Nature_SetUv2(mesh, base + 2, 1.0f, h1);
    Nature_SetUv2(mesh, base + 3, -1.0f, h0);
    Nature_SetUv2(mesh, base + 4, 1.0f, h1);
    Nature_SetUv2(mesh, base + 5, -1.0f, h1);
    *cursor = base + 6;
}

static inline void Nature_AddCurvedBladeTip(Mesh *mesh, int *cursor, Vector3 p0, Vector3 p1,
                                            Vector3 tip, Vector3 n0, Vector3 n1, Vector3 nTip,
                                            float phase, float h0, Color c0, Color c1)
{
    const int base = *cursor;
    Nature_SetVertex(mesh, base + 0, p0, n0, phase, h0, c0);
    Nature_SetVertex(mesh, base + 1, p1, n1, phase, h0, c0);
    Nature_SetVertex(mesh, base + 2, tip, nTip, phase, 1.0f, c1);
    Nature_SetUv2(mesh, base + 0, -1.0f, h0);
    Nature_SetUv2(mesh, base + 1, 1.0f, h0);
    Nature_SetUv2(mesh, base + 2, 0.0f, 1.0f); // Tip apex is center spine (u = 0.0)
    *cursor = base + 3;
}

static inline unsigned char Nature_ClampByte(int v)
{
    return (unsigned char)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

static Model Nature_BuildMeadowShadowChunk(const MapMeadowPlacement *placements, int count,
                                           float minX, float maxX, float minZ, float maxZ)
{
    if (!placements || count <= 0)
        return (Model){0};
    int selected = 0;
    for (int i = 0; i < count; i++)
    {
        const Vector3 p = placements[i].position;
        if (p.x >= minX && p.x < maxX && p.z >= minZ && p.z < maxZ)
            selected++;
    }
    if (selected <= 0 || selected > INT_MAX / 6 ||
        (uint64_t)selected * 6u > UINT_MAX / (3u * sizeof(float)))
        return (Model){0};

    Mesh mesh = Nature_AllocMesh(selected * 6);
    if (!mesh.vertices)
        return (Model){0};

    int cursor = 0;
    const Vector2 uv[6] = {
        {0.0f, 0.0f},
        {0.0f, 1.0f},
        {1.0f, 1.0f},
        {0.0f, 0.0f},
        {1.0f, 1.0f},
        {1.0f, 0.0f},
    };
    const Color rootShade = {240, 240, 240, 255};
    const Color tipShade = {178, 178, 178, 255};
    for (int i = 0; i < count; i++)
    {
        const MapMeadowPlacement *clump = &placements[i];
        if (clump->position.x < minX || clump->position.x >= maxX ||
            clump->position.z < minZ || clump->position.z >= maxZ)
            continue;
        Vector3 root = clump->position;
        root.y += 0.0012f;
        const float width = fmaxf(clump->radius * 0.72f, 0.038f);
        const Vector3 encoded = {clump->height * 1.05f, width, clump->phase};
        for (int vertex = 0; vertex < 6; vertex++)
        {
            const Color shade = (vertex < 2 || vertex == 3) ? rootShade : tipShade;
            Nature_SetVertex(&mesh, cursor, root, encoded, clump->phase, 0.0f, shade);
            mesh.texcoords[cursor * 2 + 0] = uv[vertex].x;
            mesh.texcoords[cursor * 2 + 1] = uv[vertex].y;
            cursor++;
        }
    }
    return Nature_ModelFromMesh(mesh, FlowerShadow_GetShader());
}

#include "maps/toolkit/meadow_palette.h"

void MapProp_BakeMeadowCoverage(Color *pixels, int width, int height, Vector4 bounds,
                                const MapMeadowPlacement *grass, int count)
{
    if (!pixels || !grass || width <= 0 || height <= 0 || count <= 0 ||
        !(bounds.z > 0.0f) || !(bounds.w > 0.0f))
        return;

    const float dx = bounds.z / width, dz = bounds.w / height;
    for (int i = 0; i < count; ++i)
    {
        const float u = (grass[i].position.x - bounds.x) / dx - 0.5f;
        const float v = (grass[i].position.z - bounds.y) / dz - 0.5f;
        // Keep sub-texel tufts represented even on large, low-resolution islands.
        const float reach = fmaxf(1.45f * grass[i].radius, 0.95f * fmaxf(dx, dz));
        const float rx = reach / dx, rz = reach / dz;
        if (!(grass[i].radius > 0.0f) || !isfinite(u) || !isfinite(v) || !isfinite(reach) ||
            u + rx < 0 || v + rz < 0 || u - rx >= width || v - rz >= height)
            continue;
        const int x0 = (int)fmaxf(0, ceilf(u - rx)), x1 = (int)fminf(width - 1, floorf(u + rx));
        const int z0 = (int)fmaxf(0, ceilf(v - rz)), z1 = (int)fminf(height - 1, floorf(v + rz));
        const float invR2 = 1.0f / (reach * reach);
        for (int r = z0; r <= z1; ++r)
        {
            for (int c = x0; c <= x1; ++c)
            {
                const float x = (c - u) * dx, z = (r - v) * dz;
                const float falloff = fmaxf(0.0f, 1.0f - (x * x + z * z) * invR2);
                Color *pixel = &pixels[(size_t)r * width + c];
                pixel->b += (unsigned char)((255 - pixel->b) * falloff * falloff * 0.76f);
            }
        }
    }
}

int MapProp_GenerateMeadowPlacements(MapMeadowPlacement *outPlacements, int maxCount,
                                     const MapGroundSurface *ground, Vector3 groundCenter,
                                     MapMeadowDistribution distribution,
                                     MapFoliageDensityFn densityFn, void *userData)
{
    if (!outPlacements || maxCount <= 0 || !(distribution.spacing > 1e-4f) || !isfinite(distribution.spacing))
        return 0;
    if (!isfinite(distribution.minBounds.x) || !isfinite(distribution.minBounds.y) ||
        !isfinite(distribution.maxBounds.x) || !isfinite(distribution.maxBounds.y) ||
        !isfinite(distribution.minRadius) || !isfinite(distribution.maxRadius) ||
        !isfinite(distribution.minHeight) || !isfinite(distribution.maxHeight) ||
        !isfinite(distribution.yOffset) || !isfinite(groundCenter.y) ||
        distribution.maxBounds.x < distribution.minBounds.x ||
        distribution.maxBounds.y < distribution.minBounds.y)
        return 0;
    if (!isfinite(distribution.jitter) || distribution.jitter < 0.0f)
        distribution.jitter = 0.0f;
    if (distribution.jitter > 0.95f)
        distribution.jitter = 0.95f;

    // Area-equivalent square strata + R2 low-discrepancy + smooth curl domain warp
    // breaks regular 60-degree hex corridors visible at 35-degree isometric camera tilt
    const float cellStep = distribution.spacing * 0.9306049f;
    const float rowSpacing = cellStep;
    const float columnsF = ceilf((distribution.maxBounds.x - distribution.minBounds.x) / cellStep);
    const float rowsF = ceilf((distribution.maxBounds.y - distribution.minBounds.y) / rowSpacing);
    if (!(columnsF > 0.0f) || !(rowsF > 0.0f) ||
        (double)columnsF > INT_MAX || (double)rowsF > INT_MAX ||
        (double)columnsF * rowsF > UINT_MAX)
        return 0; // The 32-bit reservoir counter must not wrap.
    const int columns = (int)columnsF;
    const int rows = (int)rowsF;

    unsigned int rng = distribution.seed ? distribution.seed : 1u;
    int count = 0;
    unsigned int accepted = 0;
    unsigned int selectionRng = rng ^ 0xa511e9b3u;
    const float jitterXScale = cellStep * distribution.jitter;
    const float jitterZScale = rowSpacing * distribution.jitter;
    const float warpScale = cellStep * 0.62f * distribution.jitter;
    const float radiusSpan = distribution.maxRadius - distribution.minRadius;
    const float heightSpan = distribution.maxHeight - distribution.minHeight;
    const bool sampleGround = (ground != NULL && ground->ready);
    const float kR2G1 = 0.754877666f;
    const float kR2G2 = 0.569840291f;
    const float kR2G3 = 0.324717957f;

    // Hoist focal culling invariants out of the inner cell loop
    const int fc = (distribution.focalCount > 0) ? ((distribution.focalCount < 4) ? distribution.focalCount : 4) : 0;
    const float coreR = (distribution.focalCoreRadius > 1.0f) ? distribution.focalCoreRadius : 65.0f;
    const float coreRSq = coreR * coreR;
    const float outerR = (distribution.focalOuterRadius > coreR) ? distribution.focalOuterRadius : (coreR + 140.0f);
    const float outerFloor = (distribution.focalOuterFloor > 0.0f) ? fminf(distribution.focalOuterFloor, 1.0f) : 0.22f;
    const float outerDrop = 1.0f - outerFloor;

    for (int row = 0; row < rows; row++)
    {
#ifdef __ANDROID__
        if ((row & 15) == 0)
            PollInputEvents();
#endif
        const float baseZ = distribution.minBounds.y + ((float)row + 0.5f) * rowSpacing;
        const float baseZ43 = baseZ * 0.43f;
        float sinZ31, cosZ31Tmp;
        Nature_FastSinCos(baseZ * 0.31f, &sinZ31, &cosZ31Tmp);
        const float warpZPhaseOff = sinZ31 * 1.4f;
        const float rowR2x = (float)row * kR2G2;
        const float rowR2z = (float)row * kR2G3;

        for (int column = 0; column < columns; column++)
        {
            const float baseX = distribution.minBounds.x + ((float)column + 0.5f) * cellStep;
            const float rawR2x = (float)column * kR2G1 + rowR2x;
            const float rawR2z = (float)column * kR2G2 + rowR2z;
            const float r2x = (rawR2x - floorf(rawR2x)) - 0.5f;
            const float r2z = (rawR2z - floorf(rawR2z)) - 0.5f;
            const float randX = Nature_Random01(&rng) - 0.5f;
            const float randZ = Nature_Random01(&rng) - 0.5f;

            float sTmp, cosX27, sWarpX, sWarpZ, cosWarpZ;
            Nature_FastSinCos(baseX * 0.27f, &sTmp, &cosX27);
            Nature_FastSinCos(baseZ43 + cosX27 * 1.4f, &sWarpX, &sTmp);
            Nature_FastSinCos(baseX * 0.39f - warpZPhaseOff, &sWarpZ, &cosWarpZ);

            float x = baseX + (r2x * 0.55f + randX * 0.45f) * jitterXScale + sWarpX * warpScale;
            float z = baseZ + (r2z * 0.55f + randZ * 0.45f) * jitterZScale + cosWarpZ * warpScale;
            if (x < distribution.minBounds.x)
                x = distribution.minBounds.x;
            else if (x > distribution.maxBounds.x)
                x = distribution.maxBounds.x;
            if (z < distribution.minBounds.y)
                z = distribution.minBounds.y;
            else if (z > distribution.maxBounds.y)
                z = distribution.maxBounds.y;

            if (fc > 0)
            {
                float minDistSq = 1e20f;
                for (int f = 0; f < fc; f++)
                {
                    const float fdx = x - distribution.focalPoints[f].x;
                    const float fdz = z - distribution.focalPoints[f].y;
                    const float d2 = fdx * fdx + fdz * fdz;
                    if (d2 < minDistSq)
                        minDistSq = d2;
                }
                if (minDistSq > coreRSq)
                {
                    const float dist = sqrtf(minDistSq);
                    const float t = MapMath_SmoothStep01(coreR, outerR, dist);
                    const float keepProb = 1.0f - t * outerDrop;
                    if (Nature_Random01(&rng) > keepProb)
                        continue;
                }
            }

            const float density = densityFn ? densityFn(x, z, userData) : 1.0f;
            if (!isfinite(density) || density <= 0.0f)
            {
                (void)Nature_NextRandom(&rng);
                continue;
            }
            if (density < 1.0f && Nature_Random01(&rng) > density)
                continue;
            else if (density >= 1.0f)
                (void)Nature_NextRandom(&rng);

            // Custom surfaces may reject water or steep slopes. Do this before
            // selection so invalid roots cannot evict valid ones from the reservoir.
            MapMeadowPlacement candidate = {0};
            candidate.position = (Vector3){x, 0.0f, z};
            candidate.radius = distribution.minRadius + radiusSpan * Nature_Random01(&rng);
            candidate.height = distribution.minHeight + heightSpan * Nature_Random01(&rng);
            candidate.rotationDeg = Nature_Random01(&rng) * 360.0f;
            candidate.phase = Nature_Random01(&rng);
            if (distribution.sampleGround)
            {
                Vector3 point;
                if (!distribution.sampleGround(x, z, &point) || !isfinite(point.y))
                    continue;
                candidate.position.y = point.y;
            }
            accepted++;
            if (count < maxCount)
            {
                outPlacements[count++] = candidate;
            }
            else
            {
                const unsigned int slot = (unsigned int)(((uint64_t)Nature_NextRandom(&selectionRng) *
                                                          (uint64_t)accepted) >>
                                                         32);
                if (slot < (unsigned int)maxCount)
                    outPlacements[slot] = candidate;
            }
        }
    }
    int write = 0;
    for (int i = 0; i < count; ++i)
    {
        MapMeadowPlacement p = outPlacements[i];
        if (!isfinite(p.position.x) || !isfinite(p.position.z) ||
            !isfinite(p.radius) || !isfinite(p.height))
            continue;
        if (!distribution.sampleGround)
            p.position.y = sampleGround ? MapProp_SampleGroundHeight(ground, groundCenter,
                                                                      p.position.x, p.position.z) : groundCenter.y;
        p.position.y += distribution.yOffset;
        if (!isfinite(p.position.y))
            continue;
        outPlacements[write++] = p;
    }
    return write;
}

static inline Vector3 Nature_EvalCubicBezier(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t)
{
    const float omt = 1.0f - t;
    const float omt2 = omt * omt;
    const float omt3 = omt2 * omt;
    const float t2 = t * t;
    const float t3 = t2 * t;
    const float b1 = 3.0f * omt2 * t;
    const float b2 = 3.0f * omt * t2;
    return (Vector3){
        omt3 * p0.x + b1 * p1.x + b2 * p2.x + t3 * p3.x,
        omt3 * p0.y + b1 * p1.y + b2 * p2.y + t3 * p3.y,
        omt3 * p0.z + b1 * p1.z + b2 * p2.z + t3 * p3.z};
}

static inline Vector3 Nature_EvalCubicBezierTangent(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t)
{
    const float omt = 1.0f - t;
    const float c0 = 3.0f * omt * omt;
    const float c1 = 6.0f * omt * t;
    const float c2 = 3.0f * t * t;
    return (Vector3){
        c0 * (p1.x - p0.x) + c1 * (p2.x - p1.x) + c2 * (p3.x - p2.x),
        c0 * (p1.y - p0.y) + c1 * (p2.y - p1.y) + c2 * (p3.y - p2.y),
        c0 * (p1.z - p0.z) + c1 * (p2.z - p1.z) + c2 * (p3.z - p2.z)};
}

typedef struct
{
    Vector3 p0, p1, p2, p3, clump;
    Color rootColor, tipColor;
    float width, phase, leanAngle;
    float dirX, dirZ;
    bool isReed;
    bool isSeedhead;
    unsigned char grassTier;
} NatureBladeDescriptor;

// Tiền tính toán tham số dùng chung cho toàn bộ các lá trong cùng 1 bụi cỏ (giảm ~70% hàm lượng giác khi tạo mesh)
typedef struct
{
    bool isReed;
    bool isPampas;
    int biomeForm;
    MapGrassTier grassTier;
    MapGrassTierSpec tierSpec;
    float clumpAngle;
    float flowX;
    float flowZ;
    float clumpHashVal;
    float growthStage;    // Correlated per meso-patch: 0 = young tender shoots, 0.5 = mature, 1 = aged/dry-tipped
    float clumpWidthMul;  // Correlated per clump width diversity
    float clumpCurveMul;  // Correlated per clump curvature & arch droop diversity
    float clumpLeanMul;   // Correlated per clump rest-lean amplitude
    int archetype;
    float habit;
    float stretchBase;
    float botanical;
    float colorField;
    int baseRootR, baseRootG, baseRootB;
    int baseTipR, baseTipG, baseTipB;
    Vector3 canopy;
} NatureClumpContext;

static MapGrassTier Nature_ResolveGrassTier(const MapMeadowPlacement *clump, MapMeadowStyle style,
                                            bool isReed, bool isPampas, int biomeForm)
{
    if (isReed || isPampas || biomeForm != 0)
        return MAP_GRASS_TIER_AUTO;
    if (clump->tier >= MAP_GRASS_TIER_SHORT && clump->tier <= MAP_GRASS_TIER_TALL)
        return (MapGrassTier)clump->tier;
    if (style.useGrassTiers)
    {
        if (clump->height <= 0.24f)
            return MAP_GRASS_TIER_SHORT;
        if (clump->height >= 0.56f)
            return MAP_GRASS_TIER_TALL;
        return MAP_GRASS_TIER_MEDIUM;
    }
    return MAP_GRASS_TIER_AUTO;
}

static MapGrassTierSpec Nature_ResolveTierSpec(MapMeadowStyle style, MapGrassTier tier)
{
    const MapGrassTierSpec def = MapProp_DefaultGrassTierSpec(tier);
    const MapGrassTierSpec ov = (tier >= MAP_GRASS_TIER_SHORT && tier <= MAP_GRASS_TIER_TALL)
                                    ? style.grassTiers[tier - 1]
                                    : (MapGrassTierSpec){0};
    float hardMinH, hardMaxH, hardMinW, hardMaxW, minSpanH;
    if (tier == MAP_GRASS_TIER_SHORT)
    {
        hardMinH = MAP_GRASS_SHORT_HEIGHT_HARD_MIN;
        hardMaxH = MAP_GRASS_SHORT_HEIGHT_HARD_MAX;
        hardMinW = MAP_GRASS_SHORT_WIDTH_HARD_MIN;
        hardMaxW = MAP_GRASS_SHORT_WIDTH_HARD_MAX;
        minSpanH = 0.06f;
    }
    else if (tier == MAP_GRASS_TIER_TALL)
    {
        hardMinH = MAP_GRASS_TALL_HEIGHT_HARD_MIN;
        hardMaxH = MAP_GRASS_TALL_HEIGHT_HARD_MAX;
        hardMinW = MAP_GRASS_TALL_WIDTH_HARD_MIN;
        hardMaxW = MAP_GRASS_TALL_WIDTH_HARD_MAX;
        minSpanH = 0.12f;
    }
    else
    {
        hardMinH = MAP_GRASS_MEDIUM_HEIGHT_HARD_MIN;
        hardMaxH = MAP_GRASS_MEDIUM_HEIGHT_HARD_MAX;
        hardMinW = MAP_GRASS_MEDIUM_WIDTH_HARD_MIN;
        hardMaxW = MAP_GRASS_MEDIUM_WIDTH_HARD_MAX;
        minSpanH = 0.08f;
    }

    float minH = (ov.minBladeHeight > 0.0f && isfinite(ov.minBladeHeight))
                     ? fminf(fmaxf(ov.minBladeHeight, hardMinH), hardMaxH)
                     : def.minBladeHeight;
    float maxH = (ov.maxBladeHeight > 0.0f && isfinite(ov.maxBladeHeight))
                     ? fminf(fmaxf(ov.maxBladeHeight, hardMinH), hardMaxH)
                     : def.maxBladeHeight;
    if (maxH < minH + minSpanH)
    {
        maxH = fminf(hardMaxH, minH + minSpanH);
        minH = fmaxf(hardMinH, maxH - minSpanH);
    }

    float minW = (ov.minBladeWidth > 0.0f && isfinite(ov.minBladeWidth))
                     ? fminf(fmaxf(ov.minBladeWidth, hardMinW), hardMaxW)
                     : def.minBladeWidth;
    float maxW = (ov.maxBladeWidth > 0.0f && isfinite(ov.maxBladeWidth))
                     ? fminf(fmaxf(ov.maxBladeWidth, hardMinW), hardMaxW)
                     : def.maxBladeWidth;
    if (maxW < minW + 0.002f)
    {
        maxW = fminf(hardMaxW, minW + 0.003f);
        minW = fmaxf(hardMinW, maxW - 0.003f);
    }

    const float clumpVar = (ov.clumpHeightVariation > 0.0f && isfinite(ov.clumpHeightVariation))
                               ? fminf(fmaxf(ov.clumpHeightVariation, 0.15f), 1.50f)
                               : def.clumpHeightVariation;
    const float collarScale = (ov.collarScale > 0.0f && isfinite(ov.collarScale))
                                  ? fminf(fmaxf(ov.collarScale, 0.45f), 1.85f)
                                  : def.collarScale;
    const float leanScale = (ov.leanScale > 0.0f && isfinite(ov.leanScale))
                                ? fminf(fmaxf(ov.leanScale, 0.50f), 2.00f)
                                : def.leanScale;
    const float droopScale = (ov.droopScale > 0.0f && isfinite(ov.droopScale))
                                 ? fminf(fmaxf(ov.droopScale, 0.25f), 2.50f)
                                 : def.droopScale;
    const float flowBiasScale = (ov.flowBiasScale > 0.0f && isfinite(ov.flowBiasScale))
                                    ? fminf(fmaxf(ov.flowBiasScale, 0.20f), 1.80f)
                                    : def.flowBiasScale;
    float seedChance;
    if (ov.seedheadChance < 0.0f)
        seedChance = 0.0f;
    else if (ov.seedheadChance > 0.0f && isfinite(ov.seedheadChance))
        seedChance = fminf(ov.seedheadChance, 1.0f);
    else
        seedChance = (def.seedheadChance > 0.0f) ? def.seedheadChance : 0.0f;

    return (MapGrassTierSpec){
        .minBladeHeight = minH,
        .maxBladeHeight = maxH,
        .minBladeWidth = minW,
        .maxBladeWidth = maxW,
        .clumpHeightVariation = clumpVar,
        .collarScale = collarScale,
        .leanScale = leanScale,
        .droopScale = droopScale,
        .flowBiasScale = flowBiasScale,
        .seedheadChance = seedChance,
        .rootTint = ov.rootTint,
        .tipTint = ov.tipTint,
    };
}

static void Nature_PrepareClumpContext(const MapMeadowPlacement *clump, MapMeadowStyle style, NatureClumpContext *ctx)
{
    ctx->isReed = (style.growthForm == MAP_MEADOW_GROWTH_REED) ||
                  (style.growthForm == MAP_MEADOW_GROWTH_AUTO && !style.useGrassTiers &&
                   clump->tier == MAP_GRASS_TIER_AUTO && clump->height > 0.95f);
    ctx->isPampas = (style.growthForm == MAP_MEADOW_GROWTH_PAMPAS);
    ctx->biomeForm = (style.growthForm == MAP_MEADOW_GROWTH_XERIC_TUSSOCK)    ? 1
                     : (style.growthForm == MAP_MEADOW_GROWTH_ALPINE_MAT)     ? 2
                     : (style.growthForm == MAP_MEADOW_GROWTH_METALLIC_SEDGE) ? 3
                                                                              : 0;
    ctx->grassTier = Nature_ResolveGrassTier(clump, style, ctx->isReed, ctx->isPampas, ctx->biomeForm);
    if (ctx->grassTier != MAP_GRASS_TIER_AUTO)
        ctx->tierSpec = Nature_ResolveTierSpec(style, ctx->grassTier);
    else
        ctx->tierSpec = (MapGrassTierSpec){0};
    ctx->clumpAngle = clump->rotationDeg * DEG2RAD;
    Nature_FastSinCos(ctx->clumpAngle, &ctx->flowZ, &ctx->flowX);

    // Cast via signed int32_t so negative world coordinates do not saturate to 0 on ARM64 (fcvtzu UB)
    const float fx = floorf(clump->position.x * 37.1f);
    const float fz = floorf(clump->position.z * 53.7f);
    const uint32_t hx = (isfinite(fx) && (double)fx >= INT32_MIN && (double)fx <= INT32_MAX)
        ? (uint32_t)(int32_t)fx : 0u;
    const uint32_t hz = (isfinite(fz) && (double)fz >= INT32_MIN && (double)fz <= INT32_MAX)
        ? (uint32_t)(int32_t)fz : 0u;
    ctx->clumpHashVal = Nature_Hash01((unsigned int)((hx * 73856093u) ^ (hz * 19349663u) ^ 0xA539C291u));
    if (ctx->clumpHashVal < 0.24f)
        ctx->archetype = 0; // Grass A: Low Ground Turf (~24%)
    else if (ctx->clumpHashVal < 0.74f)
        ctx->archetype = 1; // Grass B: Cohesive Mid Meadow (~50%)
    else if (ctx->clumpHashVal < 0.92f)
        ctx->archetype = 2; // Grass C: Tall Sweeping Hero Tussock (~18%)
    else
        ctx->archetype = 3; // Grass D: Seedhead / Flowering Accent (~8%)

    ctx->botanical = fminf(fmaxf(style.botanicalVariation, 0.0f), 1.0f);
    if (ctx->botanical > 0.0f)
    {
        float s1, c1, s2, c2;
        Nature_FastSinCos(clump->position.x * 0.19f + clump->position.z * 0.11f, &s1, &c1);
        Nature_FastSinCos(clump->position.z * 0.16f - clump->position.x * 0.06f, &s2, &c2);
        ctx->habit = 0.5f + 0.5f * (s1 * 0.60f + s2 * 0.40f);
        ctx->stretchBase = 1.02f + 0.14f * ctx->habit;
    }
    else
    {
        ctx->habit = 0.0f;
        ctx->stretchBase = 1.0f;
    }

    float cf1, cf2, tmpC;
    Nature_FastSinCos(clump->position.x * 0.12f + clump->position.z * 0.08f, &cf1, &tmpC);
    Nature_FastSinCos(clump->position.z * 0.14f - clump->position.x * 0.06f + 1.2f, &cf2, &tmpC);
    ctx->colorField = cf1 * 0.55f + cf2 * 0.45f;

    const Color effRoot = (ctx->grassTier != MAP_GRASS_TIER_AUTO && ctx->tierSpec.rootTint.a > 0)
                              ? ctx->tierSpec.rootTint : style.rootColor;
    const Color effTip = (ctx->grassTier != MAP_GRASS_TIER_AUTO && ctx->tierSpec.tipTint.a > 0)
                             ? ctx->tierSpec.tipTint : style.tipColor;
    // Meso-clump (~1.8 m cell) correlated botanical traits: growth stage, width, curvature,
    // rest direction, and tip hue vary together per clump/patch while keeping wind coherent.
    const float mfx = floorf(clump->position.x * 0.55f);
    const float mfz = floorf(clump->position.z * 0.55f);
    const uint32_t mhx = (isfinite(mfx) && (double)mfx >= INT32_MIN && (double)mfx <= INT32_MAX)
        ? (uint32_t)(int32_t)mfx : 0u;
    const uint32_t mhz = (isfinite(mfz) && (double)mfz >= INT32_MIN && (double)mfz <= INT32_MAX)
        ? (uint32_t)(int32_t)mfz : 0u;
    const unsigned int mesoSeed = (unsigned int)((mhx * 73856093u) ^ (mhz * 19349663u) ^ 0x517CC1B7u);
    const float mesoTone  = Nature_Hash01(mesoSeed);
    const float mesoStage = Nature_Hash01(mesoSeed ^ 0x9E3779B9u);
    const float mesoForm  = Nature_Hash01(mesoSeed ^ 0x243F6A88u);
    const float mesoDir   = Nature_Hash01(mesoSeed ^ 0xB7E15162u);

    // Blend meso-patch rest direction with per-clump yaw so neighboring clumps share organic drift
    // instead of looking identical or chaotically scrambled.
    const float mesoAngle = mesoDir * (2.0f * PI);
    float mFlowZ, mFlowX;
    Nature_FastSinCos(mesoAngle, &mFlowZ, &mFlowX);
    {
        const float mixX = ctx->flowX * 0.62f + mFlowX * 0.38f;
        const float mixZ = ctx->flowZ * 0.62f + mFlowZ * 0.38f;
        const float l2 = mixX * mixX + mixZ * mixZ;
        if (l2 > 1e-4f) {
            const float inv = Nature_FastInvSqrt(l2);
            ctx->flowX = mixX * inv;
            ctx->flowZ = mixZ * inv;
        }
    }

    ctx->growthStage   = fminf(fmaxf(mesoStage * 0.70f + ctx->clumpHashVal * 0.30f, 0.0f), 1.0f);
    ctx->clumpWidthMul = 0.84f + 0.34f * (mesoForm * 0.65f + ctx->clumpHashVal * 0.35f);
    ctx->clumpCurveMul = 0.66f + 0.72f * (mesoStage * 0.55f + (1.0f - mesoForm) * 0.45f);
    ctx->clumpLeanMul  = 0.76f + 0.48f * (mesoForm * 0.50f + ctx->clumpHashVal * 0.50f);

    const float baseTone = 0.94f + ctx->colorField * 0.065f + (mesoTone - 0.5f) * 0.11f + (ctx->clumpHashVal - 0.5f) * 0.04f;
    // Growth-stage palette correlation: young (#829E45 brighter olive) -> mature (#526E32 deeper sage)
    // -> sun-cured mature (warmer dry olive-tan tips).
    const float youngW = fmaxf(0.0f, 1.0f - ctx->growthStage * 2.2f);
    const float curedW = fmaxf(0.0f, (ctx->growthStage - 0.60f) * 2.5f);
    const float tipRMul = 0.95f + 0.10f * youngW + 0.13f * curedW;
    const float tipGMul = 0.97f + 0.08f * youngW - 0.03f * curedW;
    const float tipBMul = 0.96f - 0.05f * youngW - 0.06f * curedW;
    ctx->baseRootR = (int)(effRoot.r * baseTone * 1.02f + 2.0f);
    ctx->baseRootG = (int)(effRoot.g * baseTone * 1.02f + 3.0f);
    ctx->baseRootB = (int)(effRoot.b * baseTone * 1.02f + 2.0f);
    ctx->baseTipR = (int)(effTip.r * baseTone * tipRMul);
    ctx->baseTipG = (int)(effTip.g * baseTone * tipGMul);
    ctx->baseTipB = (int)(effTip.b * baseTone * tipBMul);

    if (!ctx->isReed && !ctx->isPampas && !ctx->biomeForm && ctx->botanical > 0.0f)
        ctx->canopy = MeadowCanopyColor(MeadowHabitat(clump->position.x, clump->position.z));
    else
        ctx->canopy = (Vector3){0.0f, 0.0f, 0.0f};
}

static void Nature_ResolveBladeBounds(MapMeadowStyle style, bool isReed, bool isPampas, int biomeForm,
                                      float *outMinH, float *outMaxH,
                                      float *outMinW, float *outMaxW)
{
    float defMinH, defMaxH, defMinW, defMaxW;
    float hardMinH, hardMaxH, hardMinW, hardMaxW;
    if (isReed)
    {
        defMinH = MAP_REED_BLADE_MIN_HEIGHT_DEFAULT;
        defMaxH = MAP_REED_BLADE_MAX_HEIGHT_DEFAULT;
        defMinW = MAP_REED_BLADE_MIN_WIDTH_DEFAULT;
        defMaxW = MAP_REED_BLADE_MAX_WIDTH_DEFAULT;
        hardMinH = 0.22f;
        hardMaxH = 1.85f;
        hardMinW = 0.008f;
        hardMaxW = 0.030f;
    }
    else if (isPampas)
    {
        defMinH = MAP_PAMPAS_BLADE_MIN_HEIGHT_DEFAULT;
        defMaxH = MAP_PAMPAS_BLADE_MAX_HEIGHT_DEFAULT;
        defMinW = MAP_PAMPAS_BLADE_MIN_WIDTH_DEFAULT;
        defMaxW = MAP_PAMPAS_BLADE_MAX_WIDTH_DEFAULT;
        hardMinH = 0.24f;
        hardMaxH = 1.80f;
        hardMinW = 0.008f;
        hardMaxW = 0.028f;
    }
    else
    {
        if (biomeForm == 1)
        {
            defMinH = 0.22f;
            defMaxH = 0.62f;
            defMinW = 0.0120f;
            defMaxW = 0.0185f;
        }
        else if (biomeForm == 2)
        {
            defMinH = 0.20f;
            defMaxH = 0.50f;
            defMinW = 0.0120f;
            defMaxW = 0.0180f;
        }
        else if (biomeForm == 3)
        {
            defMinH = 0.22f;
            defMaxH = 0.66f;
            defMinW = 0.0125f;
            defMaxW = 0.0190f;
        }
        else
        {
            defMinH = MAP_GRASS_BLADE_MIN_HEIGHT_DEFAULT;
            defMaxH = MAP_GRASS_BLADE_MAX_HEIGHT_DEFAULT;
            defMinW = MAP_GRASS_BLADE_MIN_WIDTH_DEFAULT;
            defMaxW = MAP_GRASS_BLADE_MAX_WIDTH_DEFAULT;
        }
        hardMinH = MAP_GRASS_BLADE_HEIGHT_HARD_MIN;
        hardMaxH = MAP_GRASS_BLADE_HEIGHT_HARD_MAX;
        hardMinW = MAP_GRASS_BLADE_WIDTH_HARD_MIN;
        hardMaxW = MAP_GRASS_BLADE_WIDTH_HARD_MAX;
    }

    float minH = (style.minBladeHeight > 0.0f && isfinite(style.minBladeHeight))
                     ? fminf(fmaxf(style.minBladeHeight, hardMinH), hardMaxH)
                     : defMinH;
    float maxH = (style.maxBladeHeight > 0.0f && isfinite(style.maxBladeHeight))
                     ? fminf(fmaxf(style.maxBladeHeight, hardMinH), hardMaxH)
                     : defMaxH;
    if (maxH < minH + 0.08f)
    {
        maxH = fminf(hardMaxH, minH + 0.12f);
        minH = fmaxf(hardMinH, maxH - 0.12f);
    }

    float minW = (style.minBladeWidth > 0.0f && isfinite(style.minBladeWidth))
                     ? fminf(fmaxf(style.minBladeWidth, hardMinW), hardMaxW)
                     : defMinW;
    float maxW = (style.maxBladeWidth > 0.0f && isfinite(style.maxBladeWidth))
                     ? fminf(fmaxf(style.maxBladeWidth, hardMinW), hardMaxW)
                     : defMaxW;
    if (maxW < minW + 0.002f)
    {
        maxW = fminf(hardMaxW, minW + 0.003f);
        minW = fmaxf(hardMinW, maxW - 0.003f);
    }

    *outMinH = minH;
    *outMaxH = maxH;
    *outMinW = minW;
    *outMaxW = maxW;
}

static NatureBladeDescriptor Nature_DescribeMeadowBladeCtx(const MapMeadowPlacement *clump,
                                                           const NatureClumpContext *ctx,
                                                           int i, int blade, MapMeadowStyle style,
                                                           int bladesPerClump, int bladeSegments,
                                                           float widthMultiplier, bool computeAtan2)
{
    const float golden = 2.39996323f;
    const bool isReed = ctx->isReed;
    const bool isPampas = ctx->isPampas;
    const float clumpAngle = ctx->clumpAngle;
    const float flowX = ctx->flowX;
    const float flowZ = ctx->flowZ;

    const bool isTiered = (ctx->grassTier != MAP_GRASS_TIER_AUTO);
    float minH, maxH, minW, maxW, clumpVar;
    if (isTiered)
    {
        minH = ctx->tierSpec.minBladeHeight;
        maxH = ctx->tierSpec.maxBladeHeight;
        minW = ctx->tierSpec.minBladeWidth;
        maxW = ctx->tierSpec.maxBladeWidth;
        clumpVar = ctx->tierSpec.clumpHeightVariation;
    }
    else
    {
        Nature_ResolveBladeBounds(style, isReed, isPampas, ctx->biomeForm, &minH, &maxH, &minW, &maxW);
        clumpVar = (style.clumpHeightVariation > 0.0f && isfinite(style.clumpHeightVariation))
                       ? fminf(fmaxf(style.clumpHeightVariation, 0.15f), 1.50f)
                       : 1.0f;
    }

    const int bladeId = (bladesPerClump > 1 && bladesPerClump < style.bladesPerClump)
                            ? (blade * (style.bladesPerClump - 1) / (bladesPerClump - 1))
                            : blade;
    const unsigned int placementSeed = style.placementSeeds ? style.placementSeeds[i] : (unsigned int)i;
    unsigned int bladeSeed = placementSeed * 747796405u + (unsigned int)bladeId * 2891336453u + 277803737u;
    const float bHash = Nature_Random01(&bladeSeed);
    const float bHash2 = Nature_Random01(&bladeSeed);
    const float bHash3 = Nature_Random01(&bladeSeed);

    float height = 0.0f;
    float width = 0.0f;
    float lean = 0.0f;
    float droopY = 0.0f;
    float dirX = flowX;
    float dirZ = flowZ;
    float bladeLeanAngle = 0.0f;
    Vector3 pBase = {0};
    Vector3 pP1 = {0}, pP2 = {0}, pP3 = {0};
    Color bladeRoot = {0};
    Color bladeTip = {0};
    bool isSeedhead = false;

    if (isReed)
    {
        const float baseAngle = (float)blade * (2.0f * PI / (float)bladesPerClump);
        const float bladeAzimuth = (style.useReedPalette ? clumpAngle : 0.0f) + baseAngle + (bHash - 0.5f) * 0.95f;
        float radX, radZ;
        Nature_FastSinCos(bladeAzimuth, &radZ, &radX);

        // Cultivated rice (useReedPalette) fans radially in 360° instead of combing 65% in one direction.
        const float windWeight = style.useReedPalette ? 0.14f : 0.65f;
        const float radWeight = 1.0f - windWeight;
        const float combX = radX * radWeight + flowX * windWeight;
        const float combZ = radZ * radWeight + flowZ * windWeight;
        const float combLenSq = combX * combX + combZ * combZ;
        if (combLenSq >= 1e-4f)
        {
            const float invLen = Nature_FastInvSqrt(combLenSq);
            dirX = combX * invLen;
            dirZ = combZ * invLen;
        }
        if (computeAtan2)
            bladeLeanAngle = atan2f(dirZ, dirX);

        const float collarRadius = clump->radius * 0.22f * (0.75f + 0.50f * bHash3);
        const float bx = clump->position.x + radX * collarRadius;
        const float bz = clump->position.z + radZ * collarRadius;

        const float tierFrac = (float)blade / (float)bladesPerClump;
        const float pseudoWave = Nature_Hash01(placementSeed * 13u + (unsigned int)blade * 7u);
        // Natural staggered reed/rice clump heights with strict [minH, maxH] and [minW, maxW] bounds
        const float reedLow = 1.0f - 0.36f * clumpVar;
        const float reedHigh = 1.0f + 0.36f * clumpVar;
        const float lengthScale = reedLow + (reedHigh - reedLow) * (0.35f * (1.0f - tierFrac) + 0.65f * pseudoWave);
        height = fminf(fmaxf(clump->height * lengthScale, minH), maxH);
        const float reedHFrac = fminf(fmaxf((height - minH) / fmaxf(maxH - minH, 0.01f), 0.0f), 1.0f);
        float baseWidth = clump->radius * style.bladeWidthScale * (0.78f + 0.30f * bHash2);
        const float targetW = minW + (maxW - minW) * (0.20f + 0.80f * sqrtf(reedHFrac));
        baseWidth = fminf(fmaxf(0.5f * (baseWidth + targetW), minW), maxW);
        baseWidth = fminf(fmaxf(fminf(baseWidth, height * (1.0f / 16.0f)), minW), maxW);
        width = baseWidth * widthMultiplier;
        lean = height * (0.36f + 0.22f * tierFrac);
        droopY = height * (0.08f + 0.16f * bHash2);

        pBase = (Vector3){bx, clump->position.y - 0.010f, bz};
        pP1 = (Vector3){
            bx + dirX * (lean * 0.22f),
            pBase.y + height * 0.38f,
            bz + dirZ * (lean * 0.22f)};
        pP2 = (Vector3){
            bx + dirX * (lean * 0.58f),
            pBase.y + height * 0.74f,
            bz + dirZ * (lean * 0.58f)};
        pP3 = (Vector3){
            bx + dirX * (lean * 0.98f),
            pBase.y + fmaxf(height * 0.54f, height * 0.88f - droopY),
            bz + dirZ * (lean * 0.98f)};

        if (blade < 2)
        {
            bladeRoot = (Color){48, 56, 26, 255};
            bladeTip = (Color){164, 172, 84, 255};
        }
        else
        {
            bladeRoot = (Color){36, 58, 25, 255};
            bladeTip = (Color){128, 178, 70, 255};
        }
        // Cultivated reeds retain the two blade tones. Vary the strength
        // over the same low-frequency habitat field in every LOD.
        if (style.useReedPalette)
        {
            const float weight = 0.80f + 0.14f * ctx->colorField;
            bladeRoot = Nature_LerpColor(bladeRoot, style.rootColor, weight);
            bladeTip = Nature_LerpColor(bladeTip, style.tipColor, weight);
        }
    }
    else if (isPampas)
    {
        const float baseAzimuth = clumpAngle + (float)bladeId * golden + (bHash - 0.5f) * 0.65f;
        float radX, radZ;
        Nature_FastSinCos(baseAzimuth, &radZ, &radX);

        const float windWeight = (bladeId < 2) ? 0.38f : 0.25f;
        const float combX = radX * (1.0f - windWeight) + flowX * windWeight;
        const float combZ = radZ * (1.0f - windWeight) + flowZ * windWeight;
        const float combLenSq = combX * combX + combZ * combZ;
        if (combLenSq > 1e-4f)
        {
            const float invLen = Nature_FastInvSqrt(combLenSq);
            dirX = combX * invLen;
            dirZ = combZ * invLen;
        }
        if (computeAtan2)
            bladeLeanAngle = atan2f(dirZ, dirX);

        const float collarRadius = clump->radius * ((bladeId < 2) ? 0.12f : (0.24f + 0.12f * bHash3));
        const float bx = clump->position.x + radX * collarRadius;
        const float bz = clump->position.z + radZ * collarRadius;

        if (bladeId == 0)
        {
            isSeedhead = true;
            height = fminf(fmaxf(clump->height * (1.28f + 0.28f * bHash2), minH), maxH);
            float baseWidth = clump->radius * style.bladeWidthScale * (0.95f + 0.18f * bHash3);
            baseWidth = fminf(fmaxf(baseWidth, minW), maxW);
            width = baseWidth * widthMultiplier;
            lean = height * (0.34f + 0.12f * bHash);
            droopY = height * (0.11f + 0.05f * bHash3);

            pBase = (Vector3){bx, clump->position.y - 0.010f, bz};
            pP1 = (Vector3){bx + dirX * (lean * 0.24f), pBase.y + height * 0.38f, bz + dirZ * (lean * 0.24f)};
            pP2 = (Vector3){bx + dirX * (lean * 0.58f), pBase.y + height * 0.73f, bz + dirZ * (lean * 0.58f)};
            pP3 = (Vector3){bx + dirX * (lean * 0.96f), pBase.y + fmaxf(height * 0.58f, height * 0.92f - droopY), bz + dirZ * (lean * 0.96f)};

            bladeRoot = (Color){44, 54, 26, 255};
            bladeTip = (Color){158, 168, 96, 255};
        }
        else
        {
            isSeedhead = false;
            const float lowMul = 0.52f + 0.42f * bHash2;
            height = fminf(fmaxf(clump->height * lowMul, minH), maxH);
            float baseWidth = clump->radius * style.bladeWidthScale * (0.78f + 0.22f * bHash3);
            baseWidth = fminf(fmaxf(baseWidth, minW), maxW);
            width = baseWidth * widthMultiplier;
            lean = height * (0.62f + 0.18f * bHash);
            droopY = height * (0.22f + 0.08f * bHash3);

            pBase = (Vector3){bx, clump->position.y - 0.012f, bz};
            pP1 = (Vector3){bx + dirX * (lean * 0.24f), pBase.y + height * 0.34f, bz + dirZ * (lean * 0.24f)};
            pP2 = (Vector3){bx + dirX * (lean * 0.58f), pBase.y + height * 0.66f, bz + dirZ * (lean * 0.58f)};
            pP3 = (Vector3){bx + dirX * (lean * 0.96f), pBase.y + fmaxf(height * 0.50f, height * 0.86f - droopY), bz + dirZ * (lean * 0.96f)};

            bladeRoot = (Color){32, 46, 20, 255};
            bladeTip = (Color){122, 160, 66, 255};
        }
    }
    else if (bladesPerClump <= 2 && bladeSegments <= 2)
    {
        const float splay = (bladesPerClump == 1) ? 0.0f : ((blade == 0) ? -0.26f : 0.26f);
        bladeLeanAngle = clumpAngle + splay + (bHash - 0.5f) * 0.22f;
        Nature_FastSinCos(bladeLeanAngle, &dirZ, &dirX);
        const int denomBlades = (style.bladesPerClump > 1) ? style.bladesPerClump : 1;
        const float diskFrac = ((float)bladeId + 0.5f) / (float)denomBlades;
        const float collarRadius = clump->radius * (0.20f + 0.72f * sqrtf(diskFrac)) * (0.86f + 0.26f * bHash3);
        const float rootAzimuth = clumpAngle + (float)bladeId * golden + (bHash3 - 0.5f) * 0.50f;
        float radX, radZ;
        Nature_FastSinCos(rootAzimuth, &radZ, &radX);
        const float bx = clump->position.x + radX * collarRadius;
        const float bz = clump->position.z + radZ * collarRadius;

        const float tierMul = (blade == 0) ? (1.12f + 0.24f * bHash2) : (0.62f + 0.24f * bHash2);
        height = fminf(fmaxf(clump->height * tierMul, minH), maxH);
        const float hFrac = fminf(fmaxf((height - minH) / fmaxf(maxH - minH, 0.01f), 0.0f), 1.0f);
        float baseWidth = minW + (maxW - minW) * (0.18f + 0.82f * sqrtf(hFrac));
        baseWidth = fminf(fmaxf(fminf(baseWidth, height * (1.0f / 14.0f)), minW), maxW);
        width = baseWidth * widthMultiplier;
        lean = height * (0.48f + 0.18f * bHash3);
        droopY = height * 0.14f;

        pBase = (Vector3){bx, clump->position.y - 0.012f, bz};
        pP1 = (Vector3){bx + dirX * (lean * 0.18f), pBase.y + height * 0.38f, bz + dirZ * (lean * 0.18f)};
        pP2 = (Vector3){bx + dirX * (lean * 0.54f), pBase.y + height * 0.76f, bz + dirZ * (lean * 0.54f)};
        pP3 = (Vector3){bx + dirX * (lean * 1.00f), pBase.y + fmaxf(height * 0.56f, height * 0.94f - droopY), bz + dirZ * (lean * 1.00f)};

        bladeRoot = style.rootColor;
        bladeTip = style.tipColor;
    }
    else
    {
        const int archetype = ctx->archetype;
        const int denomBlades = (style.bladesPerClump > 1) ? style.bladesPerClump : 1;
        const float bladeAngleStep = 2.0f * PI / (float)denomBlades;
        const float rootAzimuth = clumpAngle + (float)bladeId * bladeAngleStep + (bHash - 0.5f) * 0.35f;
        float radX, radZ;
        Nature_FastSinCos(rootAzimuth, &radZ, &radX);
        const float diskFrac = ((float)bladeId + 0.5f) / (float)denomBlades;
        float collarScale = (ctx->biomeForm == 1) ? 0.52f : 1.0f;
        if (isTiered)
            collarScale *= ctx->tierSpec.collarScale;
        const float collarRadius = clump->radius * (0.20f + 0.58f * sqrtf(diskFrac)) * (0.86f + 0.28f * bHash3) * collarScale;
        const float bx = clump->position.x + radX * collarRadius;
        const float bz = clump->position.z + radZ * collarRadius;

        // Organic botanical rosette spread (76-88% 360-deg radial fountain + 12-24% gentle flow cohesion)
        // so clumps blossom naturally from high camera angles instead of combing into parallel hatches.
        float flowBias = (archetype == 0) ? (0.16f + 0.06f * (1.0f - diskFrac))
                                          : (0.20f + 0.06f * (1.0f - diskFrac));
        if (isTiered)
            flowBias = fminf(0.52f, fmaxf(0.06f, (0.22f + 0.06f * (1.0f - diskFrac)) * ctx->tierSpec.flowBiasScale));
        if (ctx->biomeForm == 1)
            flowBias *= 0.42f; // Xeric tussocks splay radially like spiny cushions
        else if (ctx->biomeForm == 2)
            flowBias = 0.72f; // Alpine mats lean cohesively with katabatic monsoon wind
        const float radialWeight = 1.0f - flowBias;
        const float splayX = radX * radialWeight + flowX * flowBias;
        const float splayZ = radZ * radialWeight + flowZ * flowBias;
        const float splayLenSq = splayX * splayX + splayZ * splayZ;
        if (splayLenSq > 1e-4f)
        {
            const float invSplayLen = Nature_FastInvSqrt(splayLenSq);
            dirX = splayX * invSplayLen;
            dirZ = splayZ * invSplayLen;
        }
        if (computeAtan2)
            bladeLeanAngle = atan2f(dirZ, dirX);

        // Stratified per-clump height hierarchy: every clump mixes proud tall hero spires,
        // billowing mid-canopy arches, and graceful basal shoots (2.2x..3.2x range per clump)
        // without piling multiple blades onto the minimum height floor.
        // Keep blade 0 as primary hero spire and the final blade as mid-high sweep so canonical
        // LOD 1/2 subsampling retains natural canopy height without shrinking at distance.
        float tierNorm;
        if (bladeId == 0)
        {
            tierNorm = 0.90f + 0.10f * bHash2;
        }
        else if (bladeId == denomBlades - 1)
        {
            tierNorm = 0.58f + 0.24f * bHash2;
        }
        else
        {
            const int interiorCount = (denomBlades > 2) ? (denomBlades - 2) : 1;
            const int permOffset = (int)(ctx->clumpHashVal * (float)interiorCount);
            const int slot = ((bladeId - 1) + permOffset) % interiorCount;
            const float slotFrac = (interiorCount > 1) ? ((float)slot / (float)(interiorCount - 1)) : 0.48f;
            const float graduated = slotFrac * (0.64f + 0.36f * slotFrac);
            tierNorm = fminf(1.0f, fmaxf(0.0f, graduated + (bHash2 - 0.5f) * 0.14f));
        }

        // Clump stature modulation (tier-local or legacy archetype + biome)
        float clumpStature = 1.0f;
        if (isTiered)
        {
            clumpStature = 0.92f + 0.16f * ctx->clumpHashVal;
        }
        else
        {
            if (archetype == 0)
                clumpStature = 0.86f;
            else if (archetype == 2)
                clumpStature = 1.15f;
            else if (archetype == 3)
                clumpStature = 1.12f;
        }

        if (ctx->biomeForm == 1)
            clumpStature *= 0.95f;
        else if (ctx->biomeForm == 2)
            clumpStature *= 0.86f;
        else if (ctx->biomeForm == 3)
            clumpStature *= 1.02f;

        // Keep clump mean comfortably seated above minH so every tier graduates naturally
        const float clumpCenterMin = minH * 1.32f;
        const float clumpCenterMax = maxH * 0.86f;
        const float clumpBase = (clumpCenterMax > clumpCenterMin)
                                    ? fminf(fmaxf(clump->height * clumpStature, clumpCenterMin), clumpCenterMax)
                                    : 0.5f * (minH + maxH);

        const float lowMul = 1.0f - 0.48f * clumpVar;  // ~0.52x for graceful basal shoots
        const float highMul = 1.0f + 0.56f * clumpVar; // ~1.56x for tall sweeping hero spires
        float stature = clumpBase * (0.94f + 0.12f * bHash3);

        // Graceful cantilevered posture stratified by tier + correlated per-clump curvature & lean:
        // outer rosette blades arch broadly outward (35-55 deg) for lush overhead coverage while
        // inner hero spires rise tall and slender for crisp horizon silhouettes.
        float leanFactor = (0.64f - 0.18f * tierNorm + 0.18f * bHash) * ctx->clumpLeanMul;
        float droopFactor = (0.14f + 0.16f * tierNorm + 0.09f * bHash3) * ctx->clumpCurveMul;
        if (isTiered)
        {
            leanFactor *= ctx->tierSpec.leanScale;
            droopFactor *= ctx->tierSpec.droopScale;
            if (ctx->grassTier == MAP_GRASS_TIER_TALL)
            {
                // The taller stalks stand above the outward-sweeping basal leaves.
                leanFactor *= 1.0f - 0.20f * tierNorm;
                droopFactor *= 1.0f - 0.32f * tierNorm;
            }
        }
        if (ctx->biomeForm == 1)
        {
            leanFactor *= 0.86f;
            droopFactor *= 0.55f;
        }
        else if (ctx->biomeForm == 2)
        {
            leanFactor *= 1.12f;
            droopFactor *= 0.78f;
        }
        else if (ctx->biomeForm == 3)
        {
            leanFactor *= 0.80f;
            droopFactor *= 0.48f;
        }

        if (ctx->botanical > 0.0f)
        {
            float stretch = ctx->stretchBase;
            if (bHash2 < 0.08f)
                stretch *= 0.92f;
            else if (bHash2 < 0.16f)
                stretch *= 1.08f;
            stretch = 1.0f + (stretch - 1.0f) * ctx->botanical;
            stature *= stretch;
            leanFactor *= 1.0f + ctx->botanical * (0.05f + 0.08f * ctx->habit);
            droopFactor += ctx->botanical * 0.04f * ctx->habit;
        }

        if (isTiered)
        {
            // Fit the clump's range first so several blade ranks cannot hit the
            // same ceiling and produce a flat canopy in well-grown stands.
            const float basalHeight = fminf(fmaxf(stature * lowMul, minH), maxH);
            const float crownHeight = fminf(fmaxf(stature * highMul, minH), maxH);
            height = basalHeight + (crownHeight - basalHeight) * tierNorm;
        }
        else
        {
            height = stature * (lowMul + (highMul - lowMul) * tierNorm);
            height = fminf(fmaxf(height, minH), maxH);
        }

        // Tier-appropriate botanical width coupled to blade height and clamped strictly to [minW, maxW]
        const float hFrac = fminf(fmaxf((height - minH) / fmaxf(maxH - minH, 0.01f), 0.0f), 1.0f);
        const float styleScale = fminf(fmaxf(style.bladeWidthScale / 0.13f, 0.86f), 1.14f);
        const float biomeWidthMul = (ctx->biomeForm == 1)   ? 0.92f
                                    : (ctx->biomeForm == 2) ? 0.94f
                                    : (ctx->biomeForm == 3) ? 0.95f
                                                            : 1.0f;
        float baseWidth = (minW + (maxW - minW) * (0.14f + 0.86f * sqrtf(hFrac))) *
                          styleScale * biomeWidthMul * ctx->clumpWidthMul * (0.88f + 0.24f * bHash3);
        // Preserve botanical aspect proportions per tier before floor clamp:
        // short creeping turf has broader leaves (~7.5:1), medium (~15:1), tall ribbons (~22:1).
        float invMinAspect = 1.0f / 16.0f;
        if (ctx->grassTier == MAP_GRASS_TIER_SHORT)
            invMinAspect = 1.0f / 7.5f;
        else if (ctx->grassTier == MAP_GRASS_TIER_MEDIUM)
            invMinAspect = 1.0f / 15.0f;
        else if (ctx->grassTier == MAP_GRASS_TIER_TALL)
            invMinAspect = 1.0f / 22.0f;
        baseWidth = fminf(baseWidth, height * invMinAspect);
        baseWidth = fminf(fmaxf(baseWidth, minW), maxW);
        width = baseWidth * widthMultiplier;

        lean = height * leanFactor;
        droopY = height * droopFactor;

        const float curlSign = ((bladeId & 1) == 0) ? 1.0f : -1.0f;
        const float curlAmt = (bHash - 0.5f) * 0.22f + curlSign * 0.09f;
        const float latX = -dirZ;
        const float latZ = dirX;

        // Distinct Bezier blade silhouettes per grass tier (pP1.y keeps 0.40*height nominal anchor)
        float p1Lean = 0.16f, p2Lean = 0.56f, p3Lean = 1.04f;
        float p2Height = 0.78f, p2Droop = 0.18f, p3MinHeight = 0.64f, p3MaxHeight = 1.00f;
        if (ctx->grassTier == MAP_GRASS_TIER_SHORT)
        {
            // Wide low spreading rosette hugging the soil
            p1Lean = 0.24f;
            p2Lean = 0.64f;
            p3Lean = 1.08f;
            p2Height = 0.74f;
            p2Droop = 0.24f;
            p3MinHeight = 0.50f;
            p3MaxHeight = 0.90f;
        }
        else if (ctx->grassTier == MAP_GRASS_TIER_TALL)
        {
            // Upright basal tussock launch sweeping into proud weeping fountain arches
            p1Lean = 0.11f;
            p2Lean = 0.50f;
            p3Lean = 1.12f;
            p2Height = 0.84f;
            p2Droop = 0.14f;
            p3MinHeight = 0.56f;
            p3MaxHeight = 0.99f;
        }

        pBase = (Vector3){bx, clump->position.y - 0.014f, bz};
        pP1 = (Vector3){
            bx + dirX * (lean * p1Lean) + latX * (lean * 0.045f * curlAmt),
            pBase.y + height * 0.40f,
            bz + dirZ * (lean * p1Lean) + latZ * (lean * 0.045f * curlAmt)};
        pP2 = (Vector3){
            bx + dirX * (lean * p2Lean) + latX * (lean * 0.14f * curlAmt),
            pBase.y + height * p2Height - droopY * p2Droop,
            bz + dirZ * (lean * p2Lean) + latZ * (lean * 0.14f * curlAmt)};
        pP3 = (Vector3){
            bx + dirX * (lean * p3Lean) + latX * (lean * 0.21f * curlAmt),
            pBase.y + fmaxf(height * p3MinHeight, height * p3MaxHeight - droopY),
            bz + dirZ * (lean * p3Lean) + latZ * (lean * 0.21f * curlAmt)};

        isSeedhead = isTiered
                         ? (bladeId == 0 && ctx->tierSpec.seedheadChance > 0.0f &&
                            ctx->clumpHashVal >= (1.0f - ctx->tierSpec.seedheadChance))
                         : (archetype == 3 && bladeId == 0);
        const Color styleRefRoot = (isTiered && ctx->tierSpec.rootTint.a > 0) ? ctx->tierSpec.rootTint : style.rootColor;
        const Color styleRefTip = (isTiered && ctx->tierSpec.tipTint.a > 0) ? ctx->tierSpec.tipTint : style.tipColor;
        const float bladeJitter = (bHash - 0.5f) * 0.026f;
        int rR = ctx->baseRootR + (int)(styleRefRoot.r * bladeJitter);
        int rG = ctx->baseRootG + (int)(styleRefRoot.g * bladeJitter);
        int rB = ctx->baseRootB + (int)(styleRefRoot.b * bladeJitter);
        int tR = ctx->baseTipR + (int)(styleRefTip.r * bladeJitter);
        int tG = ctx->baseTipG + (int)(styleRefTip.g * bladeJitter);
        int tB = ctx->baseTipB + (int)(styleRefTip.b * bladeJitter);

        if (ctx->biomeForm == 2)
        {
            // Vary the value of frost-coated leaves without yellow seed tips.
            const float value = 0.92f + 0.12f * bHash2;
            bladeRoot = Nature_ScaleColor(style.rootColor, value);
            bladeTip = Nature_ScaleColor(style.tipColor, value);
        }
        else
        {
            if (isTiered)
            {
                if (ctx->tierSpec.tipTint.a == 0)
                {
                    if (ctx->grassTier == MAP_GRASS_TIER_SHORT)
                    {
                        tR = (int)(tR * 0.92f);
                        tG = (int)(tG * 0.97f);
                        tB = (int)(tB * 1.05f);
                    }
                    else if (ctx->grassTier == MAP_GRASS_TIER_TALL)
                    {
                        tR = (int)(tR * 1.08f + 3.0f);
                        tG = (int)(tG * 1.03f);
                        tB = (int)(tB * 0.90f);
                    }
                }
                if (isSeedhead)
                {
                    tR = (int)(tR * 1.16f + 8.0f);
                    tG = (int)(tG * 1.11f + 6.0f);
                    tB = (int)(tB * 0.84f);
                }
            }
            else if (archetype == 0)
            {
                tR = (int)(tR * 0.93f);
                tG = (int)(tG * 0.97f);
                tB = (int)(tB * 1.05f);
            }
            else if (archetype == 2)
            {
                tR = (int)(tR * 1.06f + 2.0f);
                tG = (int)(tG * 1.02f);
                tB = (int)(tB * 0.92f);
            }
            else if (archetype == 3)
            {
                tR = (int)(tR * 1.18f + 8.0f);
                tG = (int)(tG * 1.12f + 6.0f);
                tB = (int)(tB * 0.82f);
            }

            if (bHash2 < 0.12f && bladeId < 2)
            {
                tR = (int)(tR * 1.04f);
                tG = (int)(tG * 1.03f);
                tB = (int)(tB * 0.96f);
            }

            if (bHash2 < 0.12f && bladeId >= 3)
            {
                // Subtle warm-olive dried blade variation without bright yellow-white pixel speckles
                rR = (int)(rR * 1.06f + 3.0f);
                rG = (int)(rG * 1.04f + 2.0f);
                rB = (int)(rB * 0.94f);
                tR = (int)(tR * 1.10f + 5.0f);
                tG = (int)(tG * 1.06f + 3.0f);
                tB = (int)(tB * 0.88f);
            }
            else if (bladeId >= 4)
            {
                rR = (int)(rR * 0.97f);
                rG = (int)(rG * 0.98f);
                rB = (int)(rB * 0.97f);
                tR = (int)(tR * 0.96f);
                tG = (int)(tG * 0.97f);
                tB = (int)(tB * 0.96f);
            }
            bladeRoot = (Color){Nature_ClampByte(rR), Nature_ClampByte(rG), Nature_ClampByte(rB), 255};
            bladeTip = (Color){Nature_ClampByte(tR), Nature_ClampByte(tG), Nature_ClampByte(tB), 255};
        }
    }

    // The shared green canopy is specific to live turf. Alpine, xeric and
    // mineral foliage already carries the substrate palette in its style.
    if (!isReed && !isPampas && !ctx->biomeForm && ctx->botanical > 0.0f)
    {
        const float variation = 0.94f + 0.12f * bHash2;
        const Color canopyTip = {
            (unsigned char)fminf(ctx->canopy.x * variation * 255.0f, 255.0f),
            (unsigned char)fminf(ctx->canopy.y * variation * 255.0f, 255.0f),
            (unsigned char)fminf(ctx->canopy.z * variation * 255.0f, 255.0f),
            255};
        const Color canopyRoot = {
            (unsigned char)fminf(ctx->canopy.x * 0.22f * 255.0f, 255.0f),
            (unsigned char)fminf(ctx->canopy.y * 0.32f * 255.0f, 255.0f),
            (unsigned char)fminf(ctx->canopy.z * 0.18f * 255.0f, 255.0f),
            255};
        const float rootCanopyMix = isTiered ? 0.46f : 0.65f;
        const float tipCanopyMix = isTiered ? (isSeedhead ? 0.18f : 0.36f) : 0.52f;
        bladeRoot = Nature_LerpColor(bladeRoot, canopyRoot, ctx->botanical * rootCanopyMix);
        bladeTip = Nature_LerpColor(bladeTip, canopyTip, ctx->botanical * tipCanopyMix);
    }

    return (NatureBladeDescriptor){pBase, pP1, pP2, pP3, clump->position,
                                   bladeRoot, bladeTip, width, clump->phase, bladeLeanAngle, dirX, dirZ,
                                   isReed, isSeedhead, (unsigned char)ctx->grassTier};
}

// Single authoring implementation for expanded meshes and compact templates.
static NatureBladeDescriptor Nature_DescribeMeadowBlade(const MapMeadowPlacement *clump,
                                                        int i, int blade, MapMeadowStyle style,
                                                        int bladesPerClump, int bladeSegments,
                                                        float widthMultiplier)
{
    NatureClumpContext ctx;
    Nature_PrepareClumpContext(clump, style, &ctx);
    return Nature_DescribeMeadowBladeCtx(clump, &ctx, i, blade, style, bladesPerClump, bladeSegments, widthMultiplier, true);
}

typedef struct
{
    float t;
    Vector3 center;
    Vector3 pL, pR;
    Vector3 nL, nR, nTip;
    Color color;
} NatureBladeKnot;

typedef struct
{
    float tk;
    float occ;
    float sCurve;
    float reedProfile;
    float grassProfile;
    float foldScale;
    float terrainBlend;
    float edgeSpread;
    float normalLerp;
    float b[4], tangent[3];
} NatureKnotPrecomp;

static Model Nature_BuildMeadowChunkFromIndices(const MapMeadowPlacement *placements,
                                                const int *indices, int indexCount,
                                                MapMeadowStyle style, int sampleStride,
                                                int bladesPerClump, int bladeSegments,
                                                float widthMultiplier, Shader targetShader,
                                                int *outPlacementCount)
{
    if (sampleStride < 1)
        sampleStride = 1;
    if (bladeSegments < 1)
        bladeSegments = 1;
    if (bladeSegments > 6)
        bladeSegments = 6;
    if (bladesPerClump < 1)
        bladesPerClump = 1;

    if (outPlacementCount)
        *outPlacementCount = 0;
    if (!placements || !indices || indexCount <= 0)
        return (Model){0};
    const int selected = 1 + (indexCount - 1) / sampleStride;
    const int verticesPerBlade = (bladeSegments - 1) * 6 + 3;
    const int extraPerClump = style.hasPlumes ? 18 : 0;
    const uint64_t vertexCount64 = (uint64_t)selected *
        ((uint64_t)bladesPerClump * verticesPerBlade + extraPerClump);
    if (vertexCount64 > INT_MAX || vertexCount64 > UINT_MAX / (3u * sizeof(float)))
        return (Model){0};
    const int vertexCount = (int)vertexCount64;
    if (outPlacementCount)
        *outPlacementCount = selected;
    Mesh mesh = Nature_AllocMesh(vertexCount);
    if (!mesh.vertices)
    {
        if (outPlacementCount)
            *outPlacementCount = 0;
        return (Model){0};
    }

    int cursor = 0;
    const Vector3 terrainNormal = {0.0f, 1.0f, 0.0f};
    const float tipStart = (bladeSegments == 2) ? 0.54f : (bladeSegments > 2 ? 0.76f : 0.0f);
    const float invSegMinus1 = (bladeSegments > 1) ? (1.0f / (float)(bladeSegments - 1)) : 0.0f;

    NatureKnotPrecomp knotTable[7];
    for (int k = 0; k <= bladeSegments; k++)
    {
        const float tk = (k == bladeSegments) ? 1.0f : (tipStart * (float)k * invSegMinus1);
        const float uk = 1.0f - tk;
        const float tk2 = tk * tk;
        const float fastPow18 = tk2 * (0.82f + 0.18f * tk);
        const float sheath = 0.96f + 0.05f * (1.0f - fminf(tk * 6.0f, 1.0f));
        const float taper = fmaxf(0.05f, 1.0f - 0.24f * tk - 0.48f * tk2 - 0.23f * tk2 * tk);
        const float groundAnchor = fmaxf(0.0f, 1.0f - tk * 2.5f);
        float cVal, sPiTk;
        Nature_FastSinCos(PI * tk, &sPiTk, &cVal);

        knotTable[k].tk = tk;
        const float uk2 = uk * uk;
        knotTable[k].b[0] = uk2 * uk;
        knotTable[k].b[1] = 3.0f * uk2 * tk;
        knotTable[k].b[2] = 3.0f * uk * tk2;
        knotTable[k].b[3] = tk2 * tk;
        knotTable[k].tangent[0] = 3.0f * uk * uk;
        knotTable[k].tangent[1] = 6.0f * uk * tk;
        knotTable[k].tangent[2] = 3.0f * tk * tk;
        knotTable[k].occ = 0.58f + 0.42f * (tk2 * (3.0f - 2.0f * tk));
        knotTable[k].sCurve = tk2 * (3.0f - 2.0f * tk);
        knotTable[k].reedProfile = 0.5f * (0.78f + 0.36f * sPiTk) * (1.0f - fastPow18);
        knotTable[k].grassProfile = 0.5f * sheath * taper;
        knotTable[k].foldScale = 0.055f * (4.0f * tk * uk);
        knotTable[k].terrainBlend = 0.52f + 0.34f * groundAnchor;
        knotTable[k].edgeSpread = 0.18f * (1.0f - 0.35f * groundAnchor);
        knotTable[k].normalLerp = 0.58f + 0.24f * groundAnchor;
    }

    for (int selectedIndex = 0; selectedIndex < selected; ++selectedIndex)
    {
        const int i = indices[selectedIndex * sampleStride];
        const MapMeadowPlacement *clump = &placements[i];
        const Vector3 clumpSphereCenter = {clump->position.x, clump->position.y - 0.04f, clump->position.z};

        NatureClumpContext clumpCtx;
        Nature_PrepareClumpContext(clump, style, &clumpCtx);

        for (int blade = 0; blade < bladesPerClump; blade++)
        {
            const NatureBladeDescriptor desc = Nature_DescribeMeadowBladeCtx(clump, &clumpCtx, i, blade,
                                                                             style, bladesPerClump, bladeSegments,
                                                                             widthMultiplier, false);
            const bool isReed = desc.isReed;
            const float width = desc.width;
            const Vector3 pBase = desc.p0, pP1 = desc.p1, pP2 = desc.p2, pP3 = desc.p3;
            const Color bladeRoot = desc.rootColor, bladeTip = desc.tipColor;
            const Vector3 baseSide = {-desc.dirZ, 0.0f, desc.dirX};

            const Vector3 d01 = Vector3Subtract(pP1, pBase);
            const Vector3 d12 = Vector3Subtract(pP2, pP1);
            const Vector3 d23 = Vector3Subtract(pP3, pP2);
            NatureBladeKnot knots[7];
            for (int k = 0; k <= bladeSegments; k++)
            {
                const NatureKnotPrecomp *kp = &knotTable[k];
                const float tk = kp->tk;
                knots[k].t = tk;
                const float *b = kp->b;
                const float *c = kp->tangent;
                const Vector3 center = {
                    b[0]*pBase.x + b[1]*pP1.x + b[2]*pP2.x + b[3]*pP3.x,
                    b[0]*pBase.y + b[1]*pP1.y + b[2]*pP2.y + b[3]*pP3.y,
                    b[0]*pBase.z + b[1]*pP1.z + b[2]*pP2.z + b[3]*pP3.z};
                knots[k].center = center;
                const Vector3 T = Nature_FastNormalize((Vector3){
                    c[0]*d01.x + c[1]*d12.x + c[2]*d23.x,
                    c[0]*d01.y + c[1]*d12.y + c[2]*d23.y,
                    c[0]*d01.z + c[1]*d12.z + c[2]*d23.z});
                const Vector3 crossS = {-T.z, 0.0f, T.x};
                const float lenSSq = crossS.x * crossS.x + crossS.z * crossS.z;
                const Vector3 S = (lenSSq > 1e-6f) ? Vector3Scale(crossS, Nature_FastInvSqrt(lenSSq)) : baseSide;

                Vector3 Ngeo = {
                    S.y * T.z - S.z * T.y,
                    S.z * T.x - S.x * T.z,
                    S.x * T.y - S.y * T.x};
                if (Ngeo.y < 0.0f)
                {
                    Ngeo.x = -Ngeo.x;
                    Ngeo.y = -Ngeo.y;
                    Ngeo.z = -Ngeo.z;
                }
                if (Ngeo.y < 0.30f)
                {
                    Ngeo.y = 0.30f;
                    Ngeo = Nature_FastNormalize(Ngeo);
                }

                knots[k].color = Nature_ScaleColor(Nature_LerpColor(bladeRoot, bladeTip, kp->sCurve), kp->occ);

                if (k == bladeSegments)
                {
                    const Vector3 dSphereTip = Nature_FastNormalize(Vector3Subtract(center, clumpSphereCenter));
                    const Vector3 nTargetTip = Nature_FastNormalize(Vector3Lerp(dSphereTip, terrainNormal, 0.56f));
                    knots[k].nTip = Nature_FastNormalize(Vector3Lerp(Ngeo, nTargetTip, 0.60f));
                }
                else
                {
                    const float halfW = width * (isReed ? kp->reedProfile : kp->grassProfile);
                    const Vector3 fold = Vector3Scale(Ngeo, width * kp->foldScale);
                    const Vector3 offsetS = Vector3Scale(S, halfW);

                    const Vector3 pL = Vector3Add(Vector3Subtract(center, offsetS), fold);
                    const Vector3 pR = Vector3Add(Vector3Add(center, offsetS), fold);
                    knots[k].pL = pL;
                    knots[k].pR = pR;

                    const Vector3 dSphereL = Nature_FastNormalize(Vector3Subtract(pL, clumpSphereCenter));
                    const Vector3 dSphereR = Nature_FastNormalize(Vector3Subtract(pR, clumpSphereCenter));

                    const Vector3 nTargetL = Nature_FastNormalize(Vector3Lerp(dSphereL, terrainNormal, kp->terrainBlend));
                    const Vector3 nTargetR = Nature_FastNormalize(Vector3Lerp(dSphereR, terrainNormal, kp->terrainBlend));

                    const Vector3 spreadVec = Vector3Scale(S, kp->edgeSpread);
                    const Vector3 nMeshL = Nature_FastNormalize(Vector3Subtract(Ngeo, spreadVec));
                    const Vector3 nMeshR = Nature_FastNormalize(Vector3Add(Ngeo, spreadVec));

                    knots[k].nL = Nature_FastNormalize(Vector3Lerp(nMeshL, nTargetL, kp->normalLerp));
                    knots[k].nR = Nature_FastNormalize(Vector3Lerp(nMeshR, nTargetR, kp->normalLerp));
                }
            }

            for (int segment = 0; segment < bladeSegments; segment++)
            {
                const NatureBladeKnot *k0 = &knots[segment];
                const NatureBladeKnot *k1 = &knots[segment + 1];

                if (segment == bladeSegments - 1)
                {
                    Nature_AddCurvedBladeTip(&mesh, &cursor, k0->pL, k0->pR, k1->center,
                                             k0->nL, k0->nR, k1->nTip,
                                             clump->phase, k0->t, k0->color, k1->color);
                }
                else
                {
                    Nature_AddCurvedBladeQuad(&mesh, &cursor, k0->pL, k0->pR, k1->pR, k1->pL,
                                              k0->nL, k0->nR, k1->nR, k1->nL,
                                              clump->phase, k0->t, k1->t, k0->color, k1->color);
                }
            }
        }

        if (style.hasPlumes)
        {
            const float caneHeight = clump->height * 1.35f;
            float caneSway, caneCosTmp;
            Nature_FastSinCos((float)i * 1.7f, &caneSway, &caneCosTmp);
            const float caneAngle = clumpCtx.clumpAngle + 0.22f * caneSway;
            const float caneLean = caneHeight * 0.32f;
            float sinCane, cosCane;
            Nature_FastSinCos(caneAngle, &sinCane, &cosCane);
            const Vector3 caneP0 = {clump->position.x, clump->position.y, clump->position.z};
            const Vector3 caneP1 = {
                clump->position.x + cosCane * caneLean * 0.45f,
                clump->position.y + caneHeight * 0.55f,
                clump->position.z + sinCane * caneLean * 0.45f};
            const Vector3 caneP2 = {
                clump->position.x + cosCane * caneLean,
                clump->position.y + caneHeight,
                clump->position.z + sinCane * caneLean};

            const float t0 = 0.65f, omt0 = 0.35f;
            const Vector3 qBase = {
                omt0 * omt0 * caneP0.x + 2.0f * omt0 * t0 * caneP1.x + t0 * t0 * caneP2.x,
                omt0 * omt0 * caneP0.y + 2.0f * omt0 * t0 * caneP1.y + t0 * t0 * caneP2.y,
                omt0 * omt0 * caneP0.z + 2.0f * omt0 * t0 * caneP1.z + t0 * t0 * caneP2.z};
            const Vector3 qTip = caneP2;

            const Vector3 side = {-cosCane, 0.0f, -sinCane};
            const Vector3 norm = Nature_FastNormalize((Vector3){-sinCane, 0.25f, cosCane});
            const float plumeH = Vector3Length(Vector3Subtract(qTip, qBase));
            const float halfW = fmaxf(0.12f, plumeH * 0.28f);

            const Vector3 q0 = {qBase.x - side.x * halfW, qBase.y, qBase.z - side.z * halfW};
            const Vector3 q1 = {qBase.x + side.x * halfW, qBase.y, qBase.z + side.z * halfW};
            const Vector3 q2 = {qTip.x + side.x * halfW * 0.70f, qTip.y, qTip.z + side.z * halfW * 0.70f};
            const Vector3 q3 = {qTip.x - side.x * halfW * 0.70f, qTip.y, qTip.z - side.z * halfW * 0.70f};

            const Color c0 = {240, 234, 212, 255};
            const Color c1 = {250, 248, 236, 255};

            if (style.texturePath != NULL)
            {
                Nature_AddTexturedQuadUV(&mesh, &cursor, q0, q1, q2, q3, norm,
                                         clump->phase, 0.52f, 1.0f,
                                         c0, c1, 0.0f, 0.0f, 1.0f, 1.0f);
            }
            else
            {
                Nature_AddCurvedBladeQuad(&mesh, &cursor, q0, q1, q2, q3, norm, norm, norm, norm,
                                          clump->phase, 0.52f, 1.0f, c0, c1);
            }

            const float tL0 = 0.32f, tL1 = 0.52f;
            const float omtL0 = 1.0f - tL0, omtL1 = 1.0f - tL1;
            const Vector3 leafRoot0 = {
                omtL0 * omtL0 * caneP0.x + 2.0f * omtL0 * tL0 * caneP1.x + tL0 * tL0 * caneP2.x,
                omtL0 * omtL0 * caneP0.y + 2.0f * omtL0 * tL0 * caneP1.y + tL0 * tL0 * caneP2.y,
                omtL0 * omtL0 * caneP0.z + 2.0f * omtL0 * tL0 * caneP1.z + tL0 * tL0 * caneP2.z};
            const Vector3 leafRoot1 = {
                omtL1 * omtL1 * caneP0.x + 2.0f * omtL1 * tL1 * caneP1.x + tL1 * tL1 * caneP2.x,
                omtL1 * omtL1 * caneP0.y + 2.0f * omtL1 * tL1 * caneP1.y + tL1 * tL1 * caneP2.y,
                omtL1 * omtL1 * caneP0.z + 2.0f * omtL1 * tL1 * caneP1.z + tL1 * tL1 * caneP2.z};
            float sinL0, cosL0, sinL1, cosL1;
            Nature_FastSinCos(caneAngle + 1.42f, &sinL0, &cosL0);
            Nature_FastSinCos(caneAngle - 1.42f, &sinL1, &cosL1);
            const Vector3 lSide0 = {-sinL0 * 0.024f, 0.0f, cosL0 * 0.024f};
            const Vector3 lSide1 = {-sinL1 * 0.022f, 0.0f, cosL1 * 0.022f};
            const Vector3 lTip0 = {leafRoot0.x + cosL0 * 0.45f, leafRoot0.y - 0.12f, leafRoot0.z + sinL0 * 0.45f};
            const Vector3 lTip1 = {leafRoot1.x + cosL1 * 0.40f, leafRoot1.y - 0.10f, leafRoot1.z + sinL1 * 0.40f};
            const Color leafCol = {88, 122, 50, 255};
            const Color leafTipCol = Nature_ScaleColor(leafCol, 1.15f);
            const Vector3 upN = {0.0f, 1.0f, 0.0f};
            Nature_AddCurvedBladeQuad(&mesh, &cursor,
                                      Vector3Subtract(leafRoot0, lSide0), Vector3Add(leafRoot0, lSide0),
                                      Vector3Add(lTip0, Vector3Scale(lSide0, 0.15f)), Vector3Subtract(lTip0, Vector3Scale(lSide0, 0.15f)),
                                      upN, upN, upN, upN, clump->phase, 0.3f, 0.5f, leafCol, leafTipCol);
            Nature_AddCurvedBladeQuad(&mesh, &cursor,
                                      Vector3Subtract(leafRoot1, lSide1), Vector3Add(leafRoot1, lSide1),
                                      Vector3Add(lTip1, Vector3Scale(lSide1, 0.15f)), Vector3Subtract(lTip1, Vector3Scale(lSide1, 0.15f)),
                                      upN, upN, upN, upN, clump->phase, 0.4f, 0.6f, leafCol, leafTipCol);
        }
    }
    if (!style.hasPlumes && bladeSegments > 1)
        (void)Nature_IndexBladeMesh(&mesh);
    return Nature_ModelFromMesh(mesh, targetShader);
}

static Model Nature_BuildMeadowChunk(const MapMeadowPlacement *placements, int count,
                                     MapMeadowStyle style, float minX, float maxX,
                                     float minZ, float maxZ, int sampleStride,
                                     int bladesPerClump, int bladeSegments,
                                     float widthMultiplier, int *outPlacementCount)
{
    if (!placements || count <= 0)
    {
        if (outPlacementCount)
            *outPlacementCount = 0;
        return (Model){0};
    }
    int matchCount = 0;
    for (int i = 0; i < count; i++)
    {
        const Vector3 p = placements[i].position;
        if (p.x >= minX && p.x < maxX && p.z >= minZ && p.z < maxZ)
            matchCount++;
    }
    if (matchCount <= 0)
    {
        if (outPlacementCount)
            *outPlacementCount = 0;
        return (Model){0};
    }
    if ((uint64_t)matchCount * sizeof(int) > UINT_MAX)
    {
        if (outPlacementCount) *outPlacementCount = 0;
        return (Model){0};
    }
    int *indices = (int *)MemAlloc((unsigned int)matchCount * sizeof(int));
    if (!indices)
    {
        if (outPlacementCount)
            *outPlacementCount = 0;
        return (Model){0};
    }
    int cursor = 0;
    for (int i = 0; i < count; i++)
    {
        const Vector3 p = placements[i].position;
        if (p.x >= minX && p.x < maxX && p.z >= minZ && p.z < maxZ)
            indices[cursor++] = i;
    }
    Model m = Nature_BuildMeadowChunkFromIndices(
        placements, indices, matchCount, style, sampleStride,
        bladesPerClump, bladeSegments, widthMultiplier,
        Nature_GetShader(style.texturePath != NULL), outPlacementCount);
    MemFree(indices);
    return m;
}

#include "maps/toolkit/map_props_meadow_parametric.inl"

MapMeadowSurface MapProp_CreateMeadow(const MapMeadowPlacement *placements, int count,
                                      MapMeadowStyle style)
{
    MapMeadowSurface meadow = {0};
    if (!placements || count <= 0)
        return meadow;
    // Reject corrupt placements before either GPU packing or expanded mesh generation.
    for (int i = 0; i < count; ++i)
    {
        const MapMeadowPlacement *p = &placements[i];
        if (!isfinite(p->position.x) || !isfinite(p->position.y) || !isfinite(p->position.z) ||
            !isfinite(p->radius) || !isfinite(p->height) || !isfinite(p->rotationDeg) || !isfinite(p->phase))
            return meadow;
    }
    if (style.bladesPerClump < 1)
        style.bladesPerClump = 1;
    if (style.bladesPerClump > 10)
        style.bladesPerClump = 10;
    if (style.bladeSegments < 1)
        style.bladeSegments = 1;
    if (style.bladeSegments > 6)
        style.bladeSegments = 6;
    if (!(style.bladeWidthScale > 0.0f) || !isfinite(style.bladeWidthScale))
        style.bladeWidthScale = 0.24f;
    if (!(style.chunkSize > 0.0f) || !isfinite(style.chunkSize))
        style.chunkSize = 12.0f;
    if (!(style.alphaCutoff > 0.0f) || !isfinite(style.alphaCutoff))
        style.alphaCutoff = 0.42f;
    if (style.alphaCutoff > 0.9f)
        style.alphaCutoff = 0.9f;

    if (style.growthForm == MAP_MEADOW_GROWTH_GRASS ||
        style.growthForm >= MAP_MEADOW_GROWTH_XERIC_TUSSOCK ||
        style.grassState != MAP_GRASS_STATE_LUSH ||
        style.dryness > 0.0f || style.scorch > 0.0f)
    {
        MapProp_SetGrassState(style.grassState,
                              (style.grassState == MAP_GRASS_STATE_SCORCHED) ? 0.85f : 0.0f);
        if (style.dryness > 0.0f || style.scorch > 0.0f)
        {
            MapGrassCondition cond = MapProp_GetGrassCondition();
            if (style.dryness > 0.0f)
                cond.dryness = style.dryness;
            if (style.scorch > 0.0f)
            {
                cond.scorch = style.scorch;
                if (cond.emberIntensity <= 0.0f)
                    cond.emberIntensity = 0.85f;
            }
            MapProp_SetGrassCondition(cond);
        }
    }

    if (NatureParametric_Create(&meadow, placements, count, style))
        return meadow;

    if (style.shadowDistance > 0.0f)
        (void)NatureShadow_GetShader();

    Texture2D foliageTexture = {0};
    bool textured = (style.texturePath != NULL);
    if (textured)
    {
        foliageTexture = ResourceManager_LoadTexture(style.texturePath);
        if (foliageTexture.id != 0)
        {
            if (foliageTexture.mipmaps <= 1)
                GenTextureMipmaps(&foliageTexture);
            // Adaptive AF (8x High / 4x Med / Trilinear Low) keeps mobile TBDR bandwidth lean
            SetTextureFilter(foliageTexture, Ground_GetTerrainFilterMode());
            SetTextureWrap(foliageTexture, TEXTURE_WRAP_CLAMP);
        }
        else
        {
            textured = false;
        }
    }

    float minX = placements[0].position.x;
    float maxX = minX;
    float minZ = placements[0].position.z;
    float maxZ = minZ;
    for (int i = 1; i < count; i++)
    {
        const float px = placements[i].position.x;
        const float pz = placements[i].position.z;
        if (px < minX)
            minX = px;
        if (px > maxX)
            maxX = px;
        if (pz < minZ)
            minZ = pz;
        if (pz > maxZ)
            maxZ = pz;
    }
    maxX += 0.001f;
    maxZ += 0.001f;
    const float columnsF = fmaxf(1.0f, ceilf((maxX - minX) / style.chunkSize));
    const float rowsF = fmaxf(1.0f, ceilf((maxZ - minZ) / style.chunkSize));
    if ((double)columnsF * rowsF > INT_MAX - 1 ||
        ((double)columnsF * rowsF + 1.0) * sizeof(int) > UINT_MAX ||
        (uint64_t)count * sizeof(int) > UINT_MAX)
        return meadow;
    const int columns = (int)columnsF;
    const int rows = (int)rowsF;
    const int capacity = columns * rows;

    const float invChunkSize = 1.0f / style.chunkSize;
    int *bucketCounts = (int *)MemAlloc((unsigned int)capacity * sizeof(int));
    int *bucketOffsets = (int *)MemAlloc((unsigned int)(capacity + 1) * sizeof(int));
    int *sortedIndices = (int *)MemAlloc((unsigned int)count * sizeof(int));
    int *placementCell = (int *)MemAlloc((unsigned int)count * sizeof(int));
    // Allocate chunk objects only after the occupied cell count is known.
    if (!bucketCounts || !bucketOffsets || !sortedIndices || !placementCell)
    {
        if (bucketCounts)
            MemFree(bucketCounts);
        if (bucketOffsets)
            MemFree(bucketOffsets);
        if (sortedIndices)
            MemFree(sortedIndices);
        if (placementCell)
            MemFree(placementCell);
        if (meadow.chunks)
            MemFree(meadow.chunks);
        meadow.chunks = NULL;
        return (MapMeadowSurface){0};
    }

    memset(bucketCounts, 0, (size_t)capacity * sizeof(*bucketCounts));
    for (int i = 0; i < count; i++)
    {
        const float cx = (placements[i].position.x - minX) * invChunkSize;
        const float cz = (placements[i].position.z - minZ) * invChunkSize;
        const int col = !(cx > 0.0f) ? 0 : ((double)cx >= columns ? columns - 1 : (int)cx);
        const int row = !(cz > 0.0f) ? 0 : ((double)cz >= rows ? rows - 1 : (int)cz);
        const int cell = row * columns + col;
        placementCell[i] = cell;
        bucketCounts[cell]++;
    }

    int runningOffset = 0;
    int occupied = 0;
    for (int c = 0; c < capacity; c++)
    {
        occupied += bucketCounts[c] > 0;
        bucketOffsets[c] = runningOffset;
        runningOffset += bucketCounts[c];
        bucketCounts[c] = 0;
    }
    bucketOffsets[capacity] = runningOffset;

    for (int i = 0; i < count; i++)
    {
        const int cell = placementCell[i];
        const int dst = bucketOffsets[cell] + bucketCounts[cell]++;
        sortedIndices[dst] = i;
    }
    MemFree(placementCell);
    if (occupied > 0 && (uint64_t)occupied * sizeof(MapMeadowChunk) <= UINT_MAX)
        meadow.chunks = (MapMeadowChunk *)MemAlloc((unsigned int)((size_t)occupied * sizeof(MapMeadowChunk)));
    if (!meadow.chunks)
    {
        MemFree(bucketCounts);
        MemFree(bucketOffsets);
        MemFree(sortedIndices);
        return (MapMeadowSurface){0};
    }

    meadow.lodDistance = style.lodDistance;
    meadow.midLodDistance = (style.midLodDistance > 0.0f)
                                ? style.midLodDistance
                                : (style.lodDistance > 0.0f ? style.lodDistance * 0.48f : 0.0f);
    meadow.drawDistance = style.drawDistance;
    meadow.shadowDistance = style.shadowDistance;
    meadow.noFocalLod = style.noFocalLod;
    const bool buildRealShadowLod = (style.shadowDistance > 0.0f);
    const Shader mainShader = Nature_GetShader(textured);
    const Shader realShadowShader = buildRealShadowLod ? NatureShadow_GetShader() : (Shader){0};

    for (int row = 0; row < rows; row++)
    {
        for (int column = 0; column < columns; column++)
        {
            const int cell = row * columns + column;
            const int cellCount = bucketCounts[cell];
            if (cellCount <= 0)
                continue;
            const int *cellIndices = &sortedIndices[bucketOffsets[cell]];

            const float x0 = minX + (float)column * style.chunkSize;
            const float x1 = x0 + style.chunkSize;
            const float z0 = minZ + (float)row * style.chunkSize;
            const float z1 = z0 + style.chunkSize;

            float minY = placements[cellIndices[0]].position.y;
            float maxY = minY + placements[cellIndices[0]].height;
            for (int k = 1; k < cellCount; k++)
            {
                const MapMeadowPlacement *pl = &placements[cellIndices[k]];
                if (pl->position.y < minY)
                    minY = pl->position.y;
                if (pl->position.y + pl->height > maxY)
                    maxY = pl->position.y + pl->height;
            }
            const float centerY = 0.5f * (minY + maxY);
            const float halfHeightY = 0.5f * (maxY - minY);

            int nearCount = 0;
            Model nearModel = Nature_BuildMeadowChunkFromIndices(
                placements, cellIndices, cellCount, style, 1,
                style.bladesPerClump, style.bladeSegments, 1.0f, mainShader, &nearCount);
            if (nearCount <= 0 || nearModel.meshCount <= 0)
                continue;

            const int midBlades = (style.bladesPerClump >= 5) ? 3
                                                              : (style.bladesPerClump >= 3 ? 2 : style.bladesPerClump);
            const int midSegments = (style.bladeSegments >= 3) ? 2 : 1;
            int midCount = 0;
            Model midModel = Nature_BuildMeadowChunkFromIndices(
                placements, cellIndices, cellCount, style, 1,
                midBlades, midSegments, 1.32f, mainShader, &midCount);

            const int farBlades = style.bladesPerClump < 2 ? style.bladesPerClump : 2;
            int farCount = 0;
            Model farModel = Nature_BuildMeadowChunkFromIndices(
                placements, cellIndices, cellCount, style, 1,
                farBlades, 1, 1.85f, mainShader, &farCount);

            Model shadowModel = {0};
            Model realShadowModel = {0};
            int realShadowCount = 0;
            if (buildRealShadowLod)
            {
                realShadowModel = Nature_BuildMeadowChunkFromIndices(
                    placements, cellIndices, cellCount, style, 1,
                    style.bladesPerClump < 3 ? style.bladesPerClump : 3,
                    style.bladeSegments < 2 ? style.bladeSegments : 2,
                    1.18f, realShadowShader, &realShadowCount);
            }

            if (textured)
            {
                if (nearModel.materialCount > 0)
                    nearModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = foliageTexture;
                if (midCount > 0 && midModel.materialCount > 0)
                    midModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = foliageTexture;
                if (farCount > 0 && farModel.materialCount > 0)
                    farModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = foliageTexture;
                if (realShadowCount > 0 && realShadowModel.materialCount > 0)
                    realShadowModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = foliageTexture;
            }

            const float horizRadius = style.chunkSize * 0.72f + 1.5f;
            const float fullRadius = sqrtf(horizRadius * horizRadius + halfHeightY * halfHeightY);
            MapMeadowChunk *chunk = &meadow.chunks[meadow.chunkCount++];
            *chunk = (MapMeadowChunk){
                .nearModel = nearModel,
                .midModel = midModel,
                .farModel = farModel,
                .shadowModel = shadowModel,
                .realShadowModel = realShadowModel,
                .center = {(x0 + x1) * 0.5f, centerY, (z0 + z1) * 0.5f},
                .radius = fullRadius,
                .lodLevel = 0,
                .farLod = false,
                .midReady = (midCount > 0 && midModel.meshCount > 0),
                .shadowReady = (shadowModel.meshCount > 0),
                .realShadowReady = (realShadowCount > 0 && realShadowModel.meshCount > 0),
                .ready = true,
            };
            if (chunk->realShadowReady && !Nature_UseLegacyCasterPath())
                chunk->shadowBoundsReady = Nature_BuildCasterMeshBounds(&realShadowModel, &chunk->shadowBounds);
        }
    }

    MemFree(bucketCounts);
    MemFree(bucketOffsets);
    MemFree(sortedIndices);

    if (meadow.chunkCount <= 0)
    {
        MemFree(meadow.chunks);
        meadow.chunks = NULL;
        return meadow;
    }
    meadow.ready = true;
    meadow.textured = textured;
    meadow.alphaCutoff = style.alphaCutoff;

    long long rawVertices = 0, storedVertices = 0, indexBytes = 0;
    for (int i = 0; i < meadow.chunkCount; i++)
    {
        const Model models[4] = {
            meadow.chunks[i].nearModel, meadow.chunks[i].midModel,
            meadow.chunks[i].farModel, meadow.chunks[i].realShadowModel};
        for (int lod = 0; lod < 4; lod++)
        {
            for (int j = 0; j < models[lod].meshCount; j++)
            {
                const Mesh *mesh = &models[lod].meshes[j];
                rawVertices += (long long)mesh->triangleCount * 3;
                storedVertices += mesh->vertexCount;
                if (mesh->indices)
                    indexBytes += (long long)mesh->triangleCount * 3 * (long long)sizeof(unsigned short);
            }
        }
    }
    TraceLog(LOG_INFO, "MEADOW_MESH: chunks=%d raw_vertices=%lld stored_vertices=%lld vertex_bytes=%lld index_bytes=%lld",
             meadow.chunkCount, rawVertices, storedVertices,
             storedVertices * (long long)(10 * sizeof(float) + 4), indexBytes);
    return meadow;
}

// ============================================================================
// CACHED CAMERA FRUSTUM (Tách Refresh 1 lần/frame và kiểm tra nội tuyến 0-syscall)
// ============================================================================
typedef struct
{
    Vector3 pos;
    Vector3 target;
    Vector3 up;
    float fovy;
    int projection;
    int screenW;
    int screenH;
    Vector3 forward;
    Vector3 right;
    Vector3 viewUp;
    float tanHalfFovV;
    float tanHalfFovH;
    float secHalfFovV; // Exact sphere-plane secant padding prevents 19.5% false edge culling
    float secHalfFovH;
    float orthoHalfV;
    float orthoHalfH;
    bool isOrtho;
    bool degenerate;
    bool valid;
} NatureFrustumCache;

static NatureFrustumCache s_natureFrustumCache = {0};

static inline void Nature_RefreshFrustumCache(void)
{
    const int sw = GetScreenWidth();
    const int sh = GetScreenHeight();
    if (s_natureFrustumCache.valid &&
        s_natureFrustumCache.pos.x == camera.position.x &&
        s_natureFrustumCache.pos.y == camera.position.y &&
        s_natureFrustumCache.pos.z == camera.position.z &&
        s_natureFrustumCache.target.x == camera.target.x &&
        s_natureFrustumCache.target.y == camera.target.y &&
        s_natureFrustumCache.target.z == camera.target.z &&
        s_natureFrustumCache.up.x == camera.up.x &&
        s_natureFrustumCache.up.y == camera.up.y &&
        s_natureFrustumCache.up.z == camera.up.z &&
        s_natureFrustumCache.fovy == camera.fovy &&
        s_natureFrustumCache.projection == camera.projection &&
        s_natureFrustumCache.screenW == sw &&
        s_natureFrustumCache.screenH == sh)
    {
        return;
    }

    s_natureFrustumCache.pos = camera.position;
    s_natureFrustumCache.target = camera.target;
    s_natureFrustumCache.up = camera.up;
    s_natureFrustumCache.fovy = camera.fovy;
    s_natureFrustumCache.projection = camera.projection;
    s_natureFrustumCache.screenW = sw;
    s_natureFrustumCache.screenH = sh;
    s_natureFrustumCache.valid = true;

    if (sw <= 0 || sh <= 0 || !isfinite(camera.fovy) || camera.fovy <= 0.0f ||
        (camera.projection != CAMERA_ORTHOGRAPHIC && camera.fovy >= 180.0f))
    {
        s_natureFrustumCache.degenerate = true;
        return;
    }
    Vector3 forward = Vector3Subtract(camera.target, camera.position);
    const float forwardLength = Vector3Length(forward);
    if (!(forwardLength > 0.001f) || !isfinite(forwardLength))
    {
        s_natureFrustumCache.degenerate = true;
        return;
    }
    forward = Vector3Scale(forward, 1.0f / forwardLength);

    Vector3 right = Vector3CrossProduct(forward, camera.up);
    const float rightLength = Vector3Length(right);
    if (!(rightLength > 0.001f) || !isfinite(rightLength))
    {
        s_natureFrustumCache.degenerate = true;
        return;
    }
    right = Vector3Scale(right, 1.0f / rightLength);
    const Vector3 viewUp = Vector3Normalize(Vector3CrossProduct(right, forward));

    const float aspect = (float)(sw > 1 ? sw : 1) / (float)(sh > 1 ? sh : 1);
    const float safeFovy = camera.projection == CAMERA_ORTHOGRAPHIC ? 60.0f : camera.fovy;
    const float tanV = tanf(safeFovy * DEG2RAD * 0.5f);
    const float tanH = tanV * aspect;
    s_natureFrustumCache.forward = forward;
    s_natureFrustumCache.right = right;
    s_natureFrustumCache.viewUp = viewUp;
    s_natureFrustumCache.tanHalfFovV = tanV;
    s_natureFrustumCache.tanHalfFovH = tanH;
    s_natureFrustumCache.secHalfFovV = sqrtf(1.0f + tanV * tanV);
    s_natureFrustumCache.secHalfFovH = sqrtf(1.0f + tanH * tanH);
    s_natureFrustumCache.orthoHalfV = fmaxf(0.5f, camera.fovy * 0.5f);
    s_natureFrustumCache.orthoHalfH = s_natureFrustumCache.orthoHalfV * aspect;
    s_natureFrustumCache.isOrtho = (camera.projection == CAMERA_ORTHOGRAPHIC);
    s_natureFrustumCache.degenerate = false;
}

static inline bool Nature_IsChunkVisibleFast(Vector3 center, float radius)
{
    if (s_natureFrustumCache.degenerate || !s_natureFrustumCache.valid ||
        !isfinite(radius) || radius < 0.0f || !isfinite(center.x) ||
        !isfinite(center.y) || !isfinite(center.z))
        return true;

    const float tx = center.x - s_natureFrustumCache.pos.x;
    const float ty = center.y - s_natureFrustumCache.pos.y;
    const float tz = center.z - s_natureFrustumCache.pos.z;

    const float depth = tx * s_natureFrustumCache.forward.x +
                        ty * s_natureFrustumCache.forward.y +
                        tz * s_natureFrustumCache.forward.z;
    if (depth < -radius)
        return false;

    const float sideDistance = fabsf(tx * s_natureFrustumCache.right.x +
                                     ty * s_natureFrustumCache.right.y +
                                     tz * s_natureFrustumCache.right.z);
    if (s_natureFrustumCache.isOrtho)
    {
        if (sideDistance > s_natureFrustumCache.orthoHalfH + radius)
            return false;
        const float verticalDistance = fabsf(tx * s_natureFrustumCache.viewUp.x +
                                             ty * s_natureFrustumCache.viewUp.y +
                                             tz * s_natureFrustumCache.viewUp.z);
        return verticalDistance <= s_natureFrustumCache.orthoHalfV + radius;
    }

    if (sideDistance > depth * s_natureFrustumCache.tanHalfFovH + radius * s_natureFrustumCache.secHalfFovH)
        return false;

    const float verticalDistance = fabsf(tx * s_natureFrustumCache.viewUp.x +
                                         ty * s_natureFrustumCache.viewUp.y +
                                         tz * s_natureFrustumCache.viewUp.z);
    return verticalDistance <= depth * s_natureFrustumCache.tanHalfFovV + radius * s_natureFrustumCache.secHalfFovV;
}

static bool Nature_IsChunkVisible(Vector3 center, float radius)
{
    Nature_RefreshFrustumCache();
    return Nature_IsChunkVisibleFast(center, radius);
}

static bool Nature_IntersectsDynamicShadowCoverage(Vector3 center, float radius)
{
    const Vector3 focus = EnvShadow_GetFocus();
    const Vector3 sun = Nature_FastNormalize(Environment_GetSunDirection());
    const float extent = fmaxf(EnvShadow_GetHalfExtent(), 8.0f);
    const float groundRadius = extent / fmaxf(fabsf(sun.y), 0.32f);
    const float dx = center.x - focus.x;
    const float dz = center.z - focus.z;
    const float limit = groundRadius + radius * 1.12f + 2.0f;
    return dx * dx + dz * dz <= limit * limit;
}

void MapProp_PrepareMeadow(MapMeadowSurface *meadow, Vector3 worldOffset)
{
    if (!meadow || !meadow->ready || !meadow->parametric)
        return;
    NatureParametricMeadow *data = meadow->parametric;
    if (!data->compact && !data->nearFirst)
        return;
    Nature_RefreshFrustumCache();
    if (s_natureFrustumCache.degenerate)
    {
        // Invalid projection or camera basis: do not dispatch a bad culling matrix.
        data->prepared = false;
        return;
    }
    const NatureMeadowView view = NatureParametric_View(meadow);
    if (NatureParametric_IsPrepared(meadow, worldOffset, view.bands))
        return;

    // Frame-cached velocity margin so valleyMeadow, reedMeadow and pampasMeadow share identical
    // predictive frustum padding during fast Khinh Cong / dashes.
    static Vector3 s_prevCamPos = {0};
    static unsigned int s_prevCamFrameId = 0;
    static float s_cachedCamMove = 0.0f;
    static bool s_hasPrevCam = false;
    if (s_prevCamFrameId != s_natureRenderFrameId)
    {
        s_cachedCamMove = s_hasPrevCam ? Vector3Distance(camera.position, s_prevCamPos) : 0.0f;
        s_prevCamPos = camera.position;
        s_prevCamFrameId = s_natureRenderFrameId;
        s_hasPrevCam = true;
    }
    const float cullMargin = 2.0f + fminf(s_cachedCamMove * 1.5f, 4.0f);

    const bool hasDrawDist = (view.drawDistance > 0.0f);
    const float drawLimit = view.drawDistance / (data->compact ? 0.86f : 1.0f);
    int visibleChunks = 0;
    const float camX = camera.position.x;
    const float camZ = camera.position.z;
    for (int i = 0; i < meadow->chunkCount; i++)
    {
        MapMeadowChunk *chunk = &meadow->chunks[i];
        const Vector3 center = {
            chunk->center.x + worldOffset.x,
            chunk->center.y + worldOffset.y,
            chunk->center.z + worldOffset.z};
        if (hasDrawDist)
        {
            const float dx = camX - center.x;
            const float dz = camZ - center.z;
            const float maxDrawDist = drawLimit + chunk->radius + cullMargin;
            if (dx * dx + dz * dz > maxDrawDist * maxDrawDist)
            {
                chunk->visibleThisFrame = false;
                continue;
            }
        }
        chunk->visibleThisFrame = Nature_IsChunkVisibleFast(center, chunk->radius + cullMargin);
        visibleChunks += chunk->visibleThisFrame ? 1 : 0;
    }
    NatureParametric_PrepareVisible(meadow, worldOffset, view, visibleChunks);
}

static inline float Nature_SquarePositive(float v)
{
    return (v > 0.0f) ? (v * v) : 0.0f;
}

// Sắp xếp Front-to-Back O(N log N) không cấp phát heap cho các danh sách chunk lớn trên mobile
static void Nature_SortChunksFrontToBack(int *order, float *depth, int count)
{
    if (count <= 1)
        return;
    if (count <= 24)
    {
        for (int i = 1; i < count; i++)
        {
            const int keyIdx = order[i];
            const float keyDepth = depth[i];
            int j = i - 1;
            while (j >= 0 && depth[j] > keyDepth)
            {
                order[j + 1] = order[j];
                depth[j + 1] = depth[j];
                j--;
            }
            order[j + 1] = keyIdx;
            depth[j + 1] = keyDepth;
        }
        return;
    }

    static const int gaps[6] = {132, 57, 23, 10, 4, 1};
    for (int g = 0; g < 6; g++)
    {
        const int gap = gaps[g];
        for (int i = gap; i < count; i++)
        {
            const int keyIdx = order[i];
            const float keyDepth = depth[i];
            int j = i;
            while (j >= gap && depth[j - gap] > keyDepth)
            {
                order[j] = order[j - gap];
                depth[j] = depth[j - gap];
                j -= gap;
            }
            order[j] = keyIdx;
            depth[j] = keyDepth;
        }
    }
}

void MapProp_DrawMeadow(MapMeadowSurface *meadow, Vector3 worldOffset, float time,
                        Vector2 windDirection, float windStrength)
{
    if (!meadow || !meadow->ready || meadow->chunkCount <= 0)
        return;
    const GfxQuality quality = GfxQuality_Get();
    const NatureMeadowView view = NatureParametric_View(meadow);
    float lodDistance = view.lodDistance;
    float drawDistance = view.drawDistance;
    const Vector4 tuftBands = view.bands;

    // Thu hẹp nhẹ tầm vẽ & đẩy sớm LOD trên cấu hình thấp/mobile để bảo vệ ngân sách fillrate TBDR
    if (!meadow->parametric && quality == GFX_LOW)
    {
        if (drawDistance > 0.0f)
            drawDistance *= 0.80f;
        if (lodDistance > 0.0f)
            lodDistance *= 0.72f;
    }

    Nature_RefreshFrustumCache();

    bool hasAnyContactShadow = false;

    const NatureShadowMode shadowMode = Nature_GetShadowMode();
    const bool realShadowActive = (quality >= GFX_LOW) && EnvShadow_IsEnabled() &&
                                  (shadowMode != NATURE_SHADOW_PROJECTED_ONLY);
    const bool checkContactShadows = !realShadowActive && (quality >= GFX_MED) &&
                                     (shadowMode != NATURE_SHADOW_REAL_ONLY) &&
                                     (meadow->shadowDistance > 0.0f);

    NatureParametricMeadow *ordered = meadow->parametric;
    const bool alreadyPrepared = ordered && (ordered->compact || ordered->nearFirst) &&
                                 NatureParametric_IsPrepared(meadow, worldOffset, tuftBands);

    // Phân nhóm trực tiếp theo 3 cấp LOD (Near -> Mid -> Far) để gom trạng thái VAO/IndexBuffer
    // và vẫn đảm bảo thứ tự Front-to-Back (Early-Z) trên GPU mobile.
    static int *s_lodBufOrder = NULL;
    static float *s_lodBufDepth = NULL;
    static int s_lodBufCapacity = 0;

    int localOrder[3][128];
    float localDepth[3][128];
    int *lodOrder[3] = {localOrder[0], localOrder[1], localOrder[2]};
    float *lodDepth[3] = {localDepth[0], localDepth[1], localDepth[2]};
    int lodCounts[3] = {0, 0, 0};

    // A fallback draw replaces visibleThisFrame. Never pair those flags with
    // an older prepared list when switching back to the previous camera.
    if (ordered && !alreadyPrepared) ordered->prepared = false;

    if (!alreadyPrepared && meadow->chunkCount > 128)
    {
        if (meadow->chunkCount > s_lodBufCapacity)
        {
            if ((size_t)meadow->chunkCount > SIZE_MAX / (3u * sizeof(float)) ||
                (size_t)meadow->chunkCount > SIZE_MAX / (3u * sizeof(int)))
                return;
            int *grownOrder = (int *)RL_REALLOC(s_lodBufOrder, (size_t)meadow->chunkCount * 3u * sizeof(int));
            if (grownOrder)
                s_lodBufOrder = grownOrder;
            float *grownDepth = (float *)RL_REALLOC(s_lodBufDepth, (size_t)meadow->chunkCount * 3u * sizeof(float));
            if (grownDepth)
                s_lodBufDepth = grownDepth;
            if (!grownOrder || !grownDepth)
                return;
            s_lodBufCapacity = meadow->chunkCount;
        }
        for (int b = 0; b < 3; b++)
        {
            lodOrder[b] = s_lodBufOrder + (size_t)b * s_lodBufCapacity;
            lodDepth[b] = s_lodBufDepth + (size_t)b * s_lodBufCapacity;
        }
    }

    // NatureParametric_View already applied focal offset, quality and zoom.
    const float baseFarDist = lodDistance;
    const float baseMidDist = (meadow->midLodDistance > 0.0f)
                                  ? fminf(view.bands.x, baseFarDist)
                                  : 0.0f;
    const float hysteresis = (quality >= GFX_HIGH) ? 1.1f : 1.8f;

    if (alreadyPrepared)
    {
        s_natureRenderStats.meadowChunksTested += meadow->chunkCount;
        s_natureRenderStats.meadowChunksVisible += ordered->drawCount;
        if (checkContactShadows)
        {
            for (int i = 0; i < meadow->chunkCount; i++)
            {
                if (meadow->chunks[i].visibleThisFrame && meadow->chunks[i].shadowReady)
                {
                    hasAnyContactShadow = true;
                    break;
                }
            }
        }
    }
    else
    {
        const float camX = camera.position.x;
        const float camY = camera.position.y;
        const float camZ = camera.position.z;
        const Vector3 forward = ordered && ordered->nearFirst ? NatureParametric_CameraForward() : (Vector3){0};
        for (int i = 0; i < meadow->chunkCount; i++)
        {
            MapMeadowChunk *chunk = &meadow->chunks[i];
            chunk->visibleThisFrame = false;
            s_natureRenderStats.meadowChunksTested++;
            const Vector3 center = {
                chunk->center.x + worldOffset.x,
                chunk->center.y + worldOffset.y,
                chunk->center.z + worldOffset.z};

            const float dx = camX - center.x;
            const float dz = camZ - center.z;
            const float distanceSqXZ = dx * dx + dz * dz;
            const float maxDrawDist = drawDistance / ((ordered && ordered->compact) ? 0.86f : 1.0f) + chunk->radius;
            if (drawDistance > 0.0f && distanceSqXZ > maxDrawDist * maxDrawDist)
            {
                s_natureRenderStats.meadowDistanceCulled++;
                continue;
            }
            if (!Nature_IsChunkVisibleFast(center, chunk->radius))
            {
                s_natureRenderStats.meadowFrustumCulled++;
                continue;
            }

            s_natureRenderStats.meadowChunksVisible++;
            chunk->visibleThisFrame = true;
            if (checkContactShadows && chunk->shadowReady)
                hasAnyContactShadow = true;

            const float dy = camY - center.y;
            const float distSq3D = distanceSqXZ + dy * dy;

            if (!meadow->parametric)
            {
                if (lodDistance > 0.0f)
                {
                    const float hSeed = chunk->center.x * 0.1031f + chunk->center.z * 0.3183f;
                    const float spatialHash = hSeed - floorf(hSeed) - 0.5f;
                    const float farThreshold = baseFarDist + spatialHash * 4.0f;
                    const float midThreshold = (baseMidDist > 0.0f && chunk->midReady)
                                                   ? (baseMidDist + spatialHash * 2.5f)
                                                   : 0.0f;

                    if (midThreshold > 0.0f)
                    {
                        if (chunk->lodLevel == 2)
                        {
                            if (distSq3D < Nature_SquarePositive(farThreshold - hysteresis))
                                chunk->lodLevel = (distSq3D < Nature_SquarePositive(midThreshold - hysteresis)) ? 0 : 1;
                        }
                        else if (chunk->lodLevel == 1)
                        {
                            if (distSq3D > Nature_SquarePositive(farThreshold + hysteresis))
                                chunk->lodLevel = 2;
                            else if (distSq3D < Nature_SquarePositive(midThreshold - hysteresis))
                                chunk->lodLevel = 0;
                        }
                        else
                        {
                            if (distSq3D > Nature_SquarePositive(farThreshold + hysteresis))
                                chunk->lodLevel = 2;
                            else if (distSq3D > Nature_SquarePositive(midThreshold + hysteresis))
                                chunk->lodLevel = 1;
                        }
                    }
                    else
                    {
                        if (chunk->lodLevel == 2)
                        {
                            if (distSq3D < Nature_SquarePositive(farThreshold - hysteresis))
                                chunk->lodLevel = 0;
                        }
                        else if (distSq3D > Nature_SquarePositive(farThreshold + hysteresis))
                        {
                            chunk->lodLevel = 2;
                        }
                    }
                    // Trên GFX_LOW, nâng LOD 0 lên LOD 1 để cắt giảm ~55% số đỉnh bụi cỏ gần
                    if (quality == GFX_LOW && chunk->lodLevel == 0 && chunk->midReady)
                        chunk->lodLevel = 1;
                    chunk->farLod = (chunk->lodLevel == 2);
                }
                else
                {
                    chunk->lodLevel = (quality == GFX_LOW && chunk->midReady) ? 1 : 0;
                    chunk->farLod = false;
                }
            }

            if (!meadow->parametric && chunk->lodLevel == 2 && chunk->farModel.meshCount <= 0)
            {
                chunk->lodLevel = chunk->midReady ? 1 : 0;
                chunk->farLod = false;
            }
            const int bucket = ordered ? 0
                                       : ((chunk->lodLevel == 2) ? 2 : ((chunk->lodLevel == 1 && chunk->midReady) ? 1 : 0));
            const int slot = lodCounts[bucket]++;
            lodOrder[bucket][slot] = i;
            lodDepth[bucket][slot] = ordered ? -(dx * forward.x + dy * forward.y + dz * forward.z) : distSq3D;
        }

        if (!ordered || ordered->nearFirst)
        {
            for (int b = 0; b < 3; b++)
                Nature_SortChunksFrontToBack(lodOrder[b], lodDepth[b], lodCounts[b]);
        }
    }

    // Stale or missing preparation uses shader-side LOD rejection. Uploads and
    // compute dispatches remain in MapProp_PrepareMeadow outside scene drawing.
    const bool compactNow = alreadyPrepared && ordered->compact;
    const bool bandBatched = compactNow && ordered->canonical;

    // Early-out before any shader bind, uniform upload, or GL/Vulkan state switch if nothing is visible.
    const bool hasMainDraws = bandBatched
                                  ? (ordered->bandCount[0] || ordered->bandCount[NATURE_CURVE_BAND] ||
                                     ordered->bandCount[1] || ordered->bandCount[2])
                                  : (meadow->parametric
                                         ? ((alreadyPrepared ? ordered->drawCount : lodCounts[0]) > 0)
                                         : ((lodCounts[0] + lodCounts[1] + lodCounts[2]) > 0));
    if (!hasMainDraws && !hasAnyContactShadow)
        return;

    const Matrix worldTransform = MatrixTranslate(worldOffset.x, worldOffset.y, worldOffset.z);

    if (checkContactShadows && hasAnyContactShadow)
    {
        const float shadowScale = (quality >= GFX_HIGH) ? 1.0f : 0.76f;
        const float shadowDistance = meadow->shadowDistance * shadowScale;
        Shader shadowShader = FlowerShadow_GetShader();
        if (shadowShader.id != 0)
        {
            BeginShaderMode(shadowShader);
            Nature_UpdateProjectedShadowShader(shadowShader, realShadowActive);
            EndShaderMode();
            rlDisableDepthMask();
            BeginBlendMode(BLEND_MULTIPLIED);
            if (!alreadyPrepared)
            {
                for (int b = 0; b < 3; b++)
                {
                    for (int k = 0; k < lodCounts[b]; k++)
                    {
                        const int i = lodOrder[b][k];
                        const MapMeadowChunk *chunk = &meadow->chunks[i];
                        if (!chunk->shadowReady)
                            continue;
                        const float dx = camera.position.x - (chunk->center.x + worldOffset.x);
                        const float dz = camera.position.z - (chunk->center.z + worldOffset.z);
                        const float maxShadowDist = shadowDistance + chunk->radius;
                        if (dx * dx + dz * dz > maxShadowDist * maxShadowDist)
                        {
                            s_natureRenderStats.meadowShadowDistanceCulled++;
                            continue;
                        }
                        for (int m = 0; m < chunk->shadowModel.meshCount; m++)
                            DrawMesh(chunk->shadowModel.meshes[m], chunk->shadowModel.materials[chunk->shadowModel.meshMaterial[m]], worldTransform);
                        s_natureRenderStats.meadowShadowDraws++;
                    }
                }
            }
            else
            {
                for (int i = 0; i < meadow->chunkCount; i++)
                {
                    const MapMeadowChunk *chunk = &meadow->chunks[i];
                    if (!chunk->visibleThisFrame || !chunk->shadowReady)
                        continue;
                    const float dx = camera.position.x - (chunk->center.x + worldOffset.x);
                    const float dz = camera.position.z - (chunk->center.z + worldOffset.z);
                    const float maxShadowDist = shadowDistance + chunk->radius;
                    if (dx * dx + dz * dz > maxShadowDist * maxShadowDist)
                    {
                        s_natureRenderStats.meadowShadowDistanceCulled++;
                        continue;
                    }
                    for (int m = 0; m < chunk->shadowModel.meshCount; m++)
                        DrawMesh(chunk->shadowModel.meshes[m], chunk->shadowModel.materials[chunk->shadowModel.meshMaterial[m]], worldTransform);
                    s_natureRenderStats.meadowShadowDraws++;
                }
            }
            EndBlendMode();
            rlEnableDepthMask();
        }
    }

    if (!hasMainDraws)
        return;

    const bool noState = s_natureGrassCondition.dryness <= 0.0001f &&
                         s_natureGrassCondition.scorch <= 0.0001f &&
                         s_natureBurnZoneCount == 0;
    const bool noDebug = (int)GfxDebug_GetView() == 0 && GfxDebug_GetShaderFlags() == 0;
    const bool noVfxLights = !VFXLight_HasActiveOrDebug();
    Shader shader = meadow->parametric ? NatureParametric_VisibleShader(noState, noDebug, noVfxLights)
                                       : Nature_GetShader(meadow->textured);
    if (!shader.id || !shader.locs || shader.id == rlGetShaderIdDefault())
        return;

    if (meadow->parametric)
        Nature_BeginInstanceReceiver(shader);
    else
        Nature_BeginWindReceiverShader(shader);
    Nature_UpdateShader(shader, time, windDirection, windStrength,
                        meadow->textured, meadow->alphaCutoff,
                        NATURE_WIND_RESPONSE_GRASS);
    if (meadow->parametric)
    {
        NatureParametric_BindReceivers(shader, false);
        SetShaderValue(shader, s_natureTuftLodBandsLoc, &tuftBands, SHADER_UNIFORM_VEC4);
        SetShaderValue(shader, s_natureTuftLodCameraLoc, &camera.position, SHADER_UNIFORM_VEC3);
        const Vector2 fadeRange = {view.drawDistance * 0.66f, view.drawDistance};
        SetShaderValue(shader, s_natureTuftFadeRangeLoc, &fadeRange, SHADER_UNIFORM_VEC2);
        const NatureParametricMeadow *pm = (const NatureParametricMeadow *)meadow->parametric;
        bool hasNearVel = true;
        if (bandBatched && pm->canonical) {
            hasNearVel = (pm->bandCount[0] > 0 ||
                          pm->bandCount[NATURE_CURVE_BAND] > 0);
        } else if (compactNow) {
            hasNearVel = false;
            for (int c = 0; c < meadow->chunkCount; ++c) {
                if (!meadow->chunks[c].visibleThisFrame) continue;
                if (pm->ranges[c].visibleCount[0] > 0 ||
                    pm->ranges[c].visibleCount[1] > 0) {
                    hasNearVel = true;
                    break;
                }
            }
        }
        if (hasNearVel && s_velMeadowCount < NATURE_VEL_MAX_MEADOWS)
        {
            s_velMeadowQueue[s_velMeadowCount++] = (NatureVelMeadowEntry){
                .meadow = meadow,
                .worldOffset = worldOffset,
                .time = time,
                .prevTime = Nature_ResolveVelPrevTime(meadow, time),
                .windDirection = windDirection,
                .windStrength = windStrength,
                .tuftBands = tuftBands,
                .fadeRange = fadeRange,
                .camPos = camera.position,
                .bandBatched = bandBatched,
                .compactNow = compactNow,
            };
        }
    }
    if (!meadow->textured)
    {
        float tipSoftening = 1.0f;
        const NatureShaderLocs *locs = Nature_GetCachedLocs(shader);
        if (locs->grassTipSoftening >= 0)
            SetShaderValue(shader, locs->grassTipSoftening, &tipSoftening, SHADER_UNIFORM_FLOAT);
    }
    rlDisableBackfaceCulling();

    if (bandBatched)
    {
        // A patch can contain only reduced curves. Keep their draw independent
        // of the full-curve band while preserving front-to-back ordering.
        const int order[] = {0, NATURE_CURVE_BAND, 1, 2};
        for (int i = 0; i < 4; i++)
        {
            const int band = order[i];
            if (ordered->bandCount[band] <= 0)
                continue;
            NatureParametric_DrawBand(meadow, band, shader, worldOffset);
            if (band == 2)
                s_natureRenderStats.meadowFarDraws++;
            else if (band == 1)
                s_natureRenderStats.meadowMidDraws++;
            else
                s_natureRenderStats.meadowNearDraws++;
        }
    }
    else if (meadow->parametric)
    {
        const int drawCount = alreadyPrepared ? ordered->drawCount : lodCounts[0];
        const int *drawOrder = alreadyPrepared ? ordered->drawOrder : lodOrder[0];
        NatureParametricMeadow *data = meadow->parametric;
        const Vector3 localEye = Vector3Subtract(camera.position, worldOffset);

        for (int draw = 0; draw < drawCount; draw++)
        {
            const int i = drawOrder[draw];
            const MapMeadowChunk *chunk = &meadow->chunks[i];
            if (!chunk->visibleThisFrame)
                continue;
            float minDistance = 0.0f;
            float maxDistance = 0.0f;
            if (!compactNow)
            {
                Vector3 delta = Vector3Subtract(chunk->center, localEye);
                delta.y *= 0.35f;
                const float d = Vector3Length(delta);
                minDistance = fmaxf(0.0f, d - chunk->radius) * 0.859f;
                maxDistance = (d + chunk->radius) * 1.141f;
            }
            for (int lod = 0; lod < 3; lod++)
            {
                // CPU compact classification uses macro-warped, Y-weighted distance.
                // Its exact counts supersede the legacy unweighted sphere test.
                if (compactNow) {
                    if (data->ranges[i].visibleCount[lod] == 0) continue;
                } else if (!NatureParametric_LodIntersectsSphere(lod, minDistance, maxDistance, tuftBands)) {
                    continue;
                }
                NatureParametric_DrawChunk(meadow, i, lod, shader, worldOffset, compactNow);
                if (lod == 2)
                    s_natureRenderStats.meadowFarDraws++;
                else if (lod == 1)
                    s_natureRenderStats.meadowMidDraws++;
                else
                    s_natureRenderStats.meadowNearDraws++;
            }
        }
    }
    else
    {
        // Vẽ theo nhóm LOD (Near -> Mid -> Far), mỗi nhóm đã sắp xếp Front-to-Back
        for (int k = 0; k < lodCounts[0]; k++)
        {
            const Model *m = &meadow->chunks[lodOrder[0][k]].nearModel;
            Nature_DrawReceiverModel(m, shader, worldTransform);
            s_natureRenderStats.meadowNearDraws++;
        }
        for (int k = 0; k < lodCounts[1]; k++)
        {
            const Model *m = &meadow->chunks[lodOrder[1][k]].midModel;
            Nature_DrawReceiverModel(m, shader, worldTransform);
            s_natureRenderStats.meadowMidDraws++;
        }
        for (int k = 0; k < lodCounts[2]; k++)
        {
            const Model *m = &meadow->chunks[lodOrder[2][k]].farModel;
            Nature_DrawReceiverModel(m, shader, worldTransform);
            s_natureRenderStats.meadowFarDraws++;
        }
    }

    if (meadow->parametric)
        NatureParametric_EndReceivers();
    Nature_EndWindReceiverShader();
    rlEnableBackfaceCulling();
}

void MapProp_DrawMeadowShadowCasters(MapMeadowSurface *meadow, Vector3 worldOffset,
                                     float time, Vector2 windDirection, float windStrength)
{
    const GfxQuality quality = GfxQuality_Get();
#ifdef __ANDROID__
    const GfxQuality minShadowTier = GFX_HIGH;
#else
    const GfxQuality minShadowTier = GFX_MED;
#endif
    if (!meadow || !meadow->ready || meadow->chunkCount <= 0 || quality < minShadowTier ||
        meadow->shadowDistance <= 0.0f ||
        Nature_GetShadowMode() == NATURE_SHADOW_PROJECTED_ONLY ||
        !Nature_ShadowCasterTypeEnabled(false))
        return;

    const Vector3 sunDir = Nature_FastNormalize(Environment_GetSunDirection());
    if (fabsf(sunDir.y) > 0.98f)
        return;

    const bool legacy = Nature_UseLegacyCasterPath();
    if (legacy)
        Nature_RefreshFrustumCache();
    const MapPropViewFrustum lightFrustum = legacy ? (MapPropViewFrustum){0}
        : Nature_CasterFrustum(EnvShadow_GetActiveLightVP());
    const float bend = kNatureInteractionMaxBend * Nature_GetWindResponse(NATURE_WIND_RESPONSE_GRASS).w;
    const float seismic = legacy ? 0.0f : Nature_CasterSeismicAmplitude();
    // Expanded vertices use a compression denominator bounded by 0.15 * 3.6.
    const float drop = meadow->parametric ? 0.18f * bend : bend * bend / (0.15f * 3.6f);

    Vector3 shadowFocus = {0};
    float halfExtent = 0.0f;
    EnvShadow_GetActiveCaptureBounds(&shadowFocus, &halfExtent);
    const float groundRadius = fmaxf(halfExtent, 8.0f) / fmaxf(fabsf(sunDir.y), 0.32f);
    const float sweepPad = (quality >= GFX_HIGH) ? 3.2f : 2.2f;
    float fadeStart = 0.0f, fadeEnd = 0.0f;
    MapShadow_ComputeMeadowFade(quality >= GFX_HIGH, halfExtent, meadow->shadowDistance,
                                &fadeStart, &fadeEnd);
    if (fadeEnd <= 0.0f)
        return;
    const bool filterActive = Nature_ShadowCasterFilterActive();
    const Vector3 shadowSweepOffset = {sunDir.x * 1.8f, 0.0f, sunDir.z * 1.8f};

    // Cull first so empty shadow passes skip shader bind, uniform uploads, and state changes.
    static int *s_shadowChunkBuf = NULL;
    static int s_shadowChunkCap = 0;
    int localShadowIdx[128];
    int *shadowIdx = localShadowIdx;
    if (meadow->chunkCount > 128)
    {
        if (meadow->chunkCount > s_shadowChunkCap)
        {
            if ((size_t)meadow->chunkCount > SIZE_MAX / sizeof(int))
                return;
            int *grown = (int *)RL_REALLOC(s_shadowChunkBuf, (size_t)meadow->chunkCount * sizeof(int));
            if (!grown)
                return;
            s_shadowChunkBuf = grown;
            s_shadowChunkCap = meadow->chunkCount;
        }
        shadowIdx = s_shadowChunkBuf;
    }

    int shadowCount = 0;
    for (int i = 0; i < meadow->chunkCount; i++)
    {
        const MapMeadowChunk *chunk = &meadow->chunks[i];
        if (!chunk->realShadowReady)
            continue;
        const Vector3 center = {
            chunk->center.x + worldOffset.x,
            chunk->center.y + worldOffset.y,
            chunk->center.z + worldOffset.z};
        const float dx = center.x - shadowFocus.x;
        const float dz = center.z - shadowFocus.z;
        const float distSq = dx * dx + dz * dz;
        // Exact AABB-to-circle distance against fadeEnd: guarantees zero chunk boundary
        // clipping inside fadeEnd while rejecting diagonal outer chunks on the CPU.
        float boxDx = 0.0f, boxDz = 0.0f;
        if (chunk->shadowBoundsReady)
        {
            const float minX = chunk->shadowBounds.min.x + worldOffset.x;
            const float maxX = chunk->shadowBounds.max.x + worldOffset.x;
            const float minZ = chunk->shadowBounds.min.z + worldOffset.z;
            const float maxZ = chunk->shadowBounds.max.z + worldOffset.z;
            if (shadowFocus.x < minX) boxDx = minX - shadowFocus.x;
            else if (shadowFocus.x > maxX) boxDx = shadowFocus.x - maxX;
            if (shadowFocus.z < minZ) boxDz = minZ - shadowFocus.z;
            else if (shadowFocus.z > maxZ) boxDz = shadowFocus.z - maxZ;
        }
        else
        {
            boxDx = fmaxf(fabsf(dx) - chunk->radius, 0.0f);
            boxDz = fmaxf(fabsf(dz) - chunk->radius, 0.0f);
        }
        if (boxDx * boxDx + boxDz * boxDz > fadeEnd * fadeEnd)
            continue;
        if (legacy)
        {
            const Vector3 sweptCenter = Vector3Add(center, shadowSweepOffset);
            if (!Nature_IsChunkVisibleFast(sweptCenter, chunk->radius + sweepPad))
                continue;
        }
        else if (chunk->shadowBoundsReady && Nature_CasterCullsBox(&lightFrustum, chunk->shadowBounds,
                                                                  worldOffset, bend, drop + 0.12f * seismic,
                                                                  1.92f * seismic))
            continue;
        if (!filterActive)
        {
            const float covLimit = groundRadius + chunk->radius * 1.12f + 2.0f;
            if (distSq > covLimit * covLimit)
                continue;
        }
        shadowIdx[shadowCount++] = i;
    }

    if (shadowCount <= 0)
        return;

    const bool noState = s_natureGrassCondition.dryness <= 0.0001f &&
                         s_natureGrassCondition.scorch <= 0.0001f &&
                         s_natureBurnZoneCount == 0;
    Shader shader = meadow->parametric ? NatureParametric_ShadowShader(noState) : NatureShadow_GetShader();
    if (!shader.id || !shader.locs || shader.id == rlGetShaderIdDefault())
        return;

    if (meadow->parametric)
        Nature_BeginInstanceReceiver(shader);
    else
        Nature_BeginWindReceiverShader(shader);
    Nature_UpdateShadowShader(shader, time, windDirection, windStrength,
                              meadow->textured, meadow->alphaCutoff,
                              NATURE_WIND_RESPONSE_GRASS);
    if (meadow->parametric)
    {
        static unsigned int s_shadowFadeShaderId = 0;
        static int s_shadowFadeLoc = -1;
        static uintptr_t fadeLocsKey = 0;
        if (s_shadowFadeShaderId != shader.id || fadeLocsKey != (uintptr_t)shader.locs)
        {
            fadeLocsKey = (uintptr_t)shader.locs;
            s_shadowFadeShaderId = shader.id;
            s_shadowFadeLoc = GetShaderLocation(shader, "u_shadowFade");
        }
        if (s_shadowFadeLoc >= 0)
        {
            const float fadeVec[4] = {shadowFocus.x, shadowFocus.z, fadeStart, fadeEnd};
            SetShaderValue(shader, s_shadowFadeLoc, fadeVec, SHADER_UNIFORM_VEC4);
        }
        NatureParametric_BindReceivers(shader, true);
    }
    rlDisableBackfaceCulling();

    const Matrix worldTransform = MatrixTranslate(worldOffset.x, worldOffset.y, worldOffset.z);
    for (int k = 0; k < shadowCount; k++)
    {
        const int i = shadowIdx[k];
        if (meadow->parametric)
        {
            NatureParametric_DrawChunk(meadow, i, 3, shader, worldOffset, false);
            s_natureRenderStats.meadowShadowDraws++;
            continue;
        }
        const Model *sm = &meadow->chunks[i].realShadowModel;
        for (int sub = 0; sub < sm->meshCount; sub++)
            DrawMesh(sm->meshes[sub], sm->materials[sm->meshMaterial[sub]], worldTransform);
        s_natureRenderStats.meadowShadowDraws++;
    }

    if (meadow->parametric)
        NatureParametric_EndReceivers();
    Nature_EndWindReceiverShader();
    rlEnableBackfaceCulling();
}

void MapProp_UnloadMeadow(MapMeadowSurface *meadow)
{
    if (!meadow || !meadow->ready)
        return;
    if (meadow->parametric)
    {
        Nature_ForgetVelTime(meadow);
        int kept = 0;
        for (int i = 0; i < s_velMeadowCount; ++i)
            if (s_velMeadowQueue[i].meadow != meadow)
                s_velMeadowQueue[kept++] = s_velMeadowQueue[i];
        s_velMeadowCount = kept;
        NatureParametric_Destroy(meadow);
        if (meadow->chunks)
            MemFree(meadow->chunks);
        memset(meadow, 0, sizeof(*meadow));
        return;
    }
    for (int i = 0; i < meadow->chunkCount; i++)
    {
        UnloadModel(meadow->chunks[i].nearModel);
        if (meadow->chunks[i].midReady)
            UnloadModel(meadow->chunks[i].midModel);
        if (meadow->chunks[i].farModel.meshCount > 0)
            UnloadModel(meadow->chunks[i].farModel);
        if (meadow->chunks[i].shadowReady)
            UnloadModel(meadow->chunks[i].shadowModel);
        if (meadow->chunks[i].realShadowReady)
            UnloadModel(meadow->chunks[i].realShadowModel);
    }
    if (meadow->chunks)
        MemFree(meadow->chunks);
    meadow->chunks = NULL;
    meadow->chunkCount = 0;
    meadow->shadowDistance = 0.0f;
    meadow->ready = false;
}
