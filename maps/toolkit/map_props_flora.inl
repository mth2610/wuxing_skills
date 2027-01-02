// Generalized Flora System (Meadows, Reeds, Wildflower Colonies)
// Included into map_props.c — not a standalone compilation unit.
#include <limits.h>
#include <stdint.h>

Color MapProp_GetFlowerSpeciesColor(int variant, bool accent)
{
    // Painterly Ghost of Tsushima & Where Winds Meet botanical palette:
    // Balanced chroma so petals glow naturally under HDR sun without clipping into flat white cones
    static const Color primary[13] = {
        {248, 242, 224, 255}, // 0: Bạch Cúc / Thiên Sơn Tuyết Liên (Warm Ivory / Snow Lotus)
        {250, 204, 48, 255},  // 1: Hoàng Anh / Kim Cúc Cổ Phong (Golden Amber Buttercup)
        {232, 62, 48, 255},   // 2: Chu Sa Hồng / Bỉ Ngạn Hoa (Vermilion Crimson Spider Lily)
        {96, 158, 242, 255},  // 3: Lam Điệp / U Lan Linh Thảo (Cerulean Sapphire Orchid)
        {244, 146, 176, 255}, // 4: Đào Hoa / Vân Mộng Đào Thảo (Wild Peach-Rose Blossom)
        {214, 96, 164, 255},  // 5: Tử Mẫu / Tử Linh Đang (Orchid Magenta Bellflower)
        {164, 134, 234, 255}, // 6: Huân Y Thảo / Tử Vân Anh (Misty Lavender Violet)
        {248, 232, 158, 255}, // 7: Ngọc Lan / Linh Thảo (Soft Primrose Cream)
        {228, 230, 223, 255}, // 8: Bạch Miên Cỏ Lau (Silver-White Pampas Plume)
        {246, 134, 48, 255},  // 9: Kim Sa Liên / Hoa Xương Rồng Sa Mạc (Desert Coral-Gold)
        {248, 212, 42, 255},  // 10: Hoàng Thứ Hoa / Hoa Gai Vàng Khô Hạn (Arid Acacia Puff)
        {218, 44, 24, 255},   // 11: Hỏa Liên Thảo / Hoa Lửa Dung Nham (Volcanic Ember Lily)
        {236, 242, 248, 255}, // 12: Kim Ngân Linh Thảo / Hoa Tinh Thể Bạc (Metallic Crystal)
    };
    static const Color secondary[13] = {
        {238, 228, 202, 255},
        {242, 176, 28, 255},
        {204, 38, 36, 255},
        {72, 128, 224, 255},
        {232, 114, 148, 255},
        {184, 64, 136, 255},
        {138, 104, 216, 255},
        {242, 212, 124, 255},
        {230, 201, 140, 255}, // 8 Accent: Golden Amber Plume
        {252, 194, 62, 255},  // 9 Accent: Warm Desert Gold
        {228, 168, 26, 255},  // 10 Accent: Deep Ochre Amber
        {250, 142, 34, 255},  // 11 Accent: Molten Ember Orange
        {232, 210, 148, 255}, // 12 Accent: Auriferous Gold
    };
    if (variant < 0 || variant > 12)
        variant = 0;
    return accent ? secondary[variant] : primary[variant];
}

// ============================================================================
// CACHED CLUSTER EPICENTERS (Loại bỏ hàng triệu lệnh sinf/cosf khi sinh 98.000 bụi cỏ)
// ============================================================================
#define FLORA_MAX_CACHED_CLUSTERS 64
static Vector2 s_cachedClusterEpicenters[FLORA_MAX_CACHED_CLUSTERS][3];
static bool s_clusterEpicentersInitialized = false;

static void MapFlora_EnsureEpicenterCache(void)
{
    if (s_clusterEpicentersInitialized)
        return;
    s_clusterEpicentersInitialized = true;
    for (int c = 0; c < FLORA_MAX_CACHED_CLUSTERS; c++)
    {
        float clusterSeedAngle = (float)c * 1.047f + 0.35f;
        for (int e = 0; e < 3; e++)
        {
            float epAngle = clusterSeedAngle + (float)e * 2.094f + 0.35f * sinf((float)(c * 7 + e * 3));
            float epDist = 0.28f + 0.16f * cosf((float)(c * 3 + e * 5));
            s_cachedClusterEpicenters[c][e] = (Vector2){cosf(epAngle) * epDist, sinf(epAngle) * epDist};
        }
    }
}

// Helper: Computes the exact 3 organic colony epicenters in normalized cluster space
// so flower placement, grass understorey depression, and grass density suppression align 100%.
static inline void MapFlora_GetClusterEpicentersNorm(int clusterIndex, Vector2 outEpicenters[3])
{
    MapFlora_EnsureEpicenterCache();
    if (clusterIndex >= 0 && clusterIndex < FLORA_MAX_CACHED_CLUSTERS)
    {
        outEpicenters[0] = s_cachedClusterEpicenters[clusterIndex][0];
        outEpicenters[1] = s_cachedClusterEpicenters[clusterIndex][1];
        outEpicenters[2] = s_cachedClusterEpicenters[clusterIndex][2];
        return;
    }
    float clusterSeedAngle = (float)clusterIndex * 1.047f + 0.35f;
    for (int e = 0; e < 3; e++)
    {
        float epAngle = clusterSeedAngle + (float)e * 2.094f + 0.35f * sinf((float)((int64_t)clusterIndex * 7 + e * 3));
        float epDist = 0.28f + 0.16f * cosf((float)((int64_t)clusterIndex * 3 + e * 5));
        outEpicenters[e] = (Vector2){cosf(epAngle) * epDist, sinf(epAngle) * epDist};
    }
}

int MapFlora_ExcludeFlowerPlacements(MapFlowerPlacement *placements, MapFloraFlowerCluster *clusters,
                                     int clusterCount, bool (*isExcluded)(float, float, void *), void *ctx)
{
    if (!placements || !clusters || clusterCount <= 0)
        return 0;
    int total = 0;
    for (int c = 0; c < clusterCount; ++c)
    {
        const int n = clusters[c].flowerCount;
        if (n > INT_MAX - total) return 0;
        if (n > 0) total += n;
    }
    int read = 0;
    int write = 0;
    for (int c = 0; c < clusterCount; c++)
    {
        const int n = clusters[c].flowerCount;
        if (n <= 0) { clusters[c].flowerCount = 0; continue; }
        int end = read + n;
        int start = write;
        for (; read < end; read++)
        {
            MapFlowerPlacement flower = placements[read];
            if (!isExcluded || !isExcluded(flower.position.x, flower.position.z, ctx))
                placements[write++] = flower;
        }
        clusters[c].flowerCount = write - start;
    }
    return write;
}

static void Flora_ShapeFlower(MapFlowerPlacement *flower, int variant, float coreLift, unsigned int *rng)
{
    bool tallAccent = (variant == 2 || variant == 4 || variant == 6 || variant == 8 || variant == 11);
    // Wildflower stalks emerge proudly above the waving meadow blades (0.62m..1.05m; Cỏ Lau 2.2m..2.9m; Sa Liên 0.28m)
    float driftHeightBase = (variant == 8) ? 2.20f : ((variant == 9) ? 0.30f : (tallAccent ? 0.68f : 0.54f));
    flower->height = (driftHeightBase + (Nature_Random01(rng) * 0.16f - 0.05f)) * coreLift;

    float baseBloomRadius = (variant == 8) ? 0.220f : ((variant == 9) ? 0.096f : (tallAccent ? 0.092f : 0.078f));
    flower->bloomRadius = baseBloomRadius * (0.86f + Nature_Random01(rng) * 0.36f) * (0.92f + 0.12f * coreLift);
    flower->petalColor = MapProp_GetFlowerSpeciesColor(variant, Nature_Random01(rng) > 0.74f);
    flower->petalCount = (unsigned char)(5 + (variant % 3));
    flower->bloomVariant = (unsigned char)variant;
    flower->petalLengthScale = 0.96f + Nature_Random01(rng) * 0.22f;
}

void MapFlora_GenerateFlowerPlacements(
    MapFlowerPlacement *outPlacements,
    int totalFlowerCount,
    const MapFloraFlowerCluster *clusters,
    int clusterCount,
    float (*sampleHeight)(float x, float z, void *ctx),
    bool (*isExcluded)(float x, float z, void *ctx),
    void *ctx,
    unsigned int seed)
{
    if (!outPlacements || totalFlowerCount <= 0 || !clusters || clusterCount <= 0)
        return;

    MapFlora_EnsureEpicenterCache();
    unsigned int rng = seed ? seed : 0x7A9B3C1Du;
    int placementCursor = 0;
    int speciesOverride = MapProp_GetFlowerSpeciesOverride();

    for (int c = 0; c < clusterCount && placementCursor < totalFlowerCount; c++)
    {
        const MapFloraFlowerCluster *cl = &clusters[c];
        int count = cl->flowerCount;
        if (count <= 0)
            continue;
        if (count > totalFlowerCount - placementCursor)
            count = totalFlowerCount - placementCursor;

        int clusterStartIndex = placementCursor;
        float rx = (cl->radius.x > 0.1f) ? cl->radius.x : 10.0f;
        float rz = (cl->radius.y > 0.1f) ? cl->radius.y : rx;

        // 3 organic colony epicenters per cluster along landscape flow
        Vector2 epicenters[3];
        MapFlora_GetClusterEpicentersNorm(c, epicenters);

        float flowAngle = 0.785f + 0.30f * sinf(cl->center.x * 0.12f + (float)c);
        float sinFlow, cosFlow;
        Nature_FastSinCos(flowAngle, &sinFlow, &cosFlow);

        for (int i = 0; i < count; i++)
        {
            int localIndex = i;
            int colony = localIndex % 3;
            if (Nature_Random01(&rng) < 0.18f)
                colony = (colony + 1) % 3;
            // Cohesive painterly drifts (90% clustered in ribbons, 10% soft satellite blooms)
            bool isColony = Nature_Random01(&rng) < 0.90f;

            float x = cl->center.x;
            float z = cl->center.z;
            float radialNorm = 0.5f;
            bool foundValid = false;
            float validX = x, validZ = z, validRadial = radialNorm;
            for (int attempt = 0; attempt < 32; attempt++)
            {
                float angle = Nature_Random01(&rng) * (2.0f * PI);
                float uRand = Nature_Random01(&rng);
                float rVal = uRand * sqrtf(uRand);
                radialNorm = rVal;
                float sinA, cosA;
                Nature_FastSinCos(angle, &sinA, &cosA);

                if (isColony && attempt < 18)
                {
                    int tryColony = (colony + (attempt >> 2)) % 3;
                    // Organic sub-clump nuclei break up uniform Poisson/grid look
                    float subNucleus = (((unsigned int)i * 7u + (unsigned int)c * 13u) & 3u) * 0.25f;
                    float clumpTightness = (Nature_Random01(&rng) < 0.62f) ? (rVal * rVal * 0.65f) : (rVal * 1.08f);
                    float along = cosA * clumpTightness * 0.38f + (subNucleus - 0.375f) * 0.14f;
                    float across = sinA * clumpTightness * 0.20f + sinf(subNucleus * 6.283f) * 0.08f;
                    float dxNorm = epicenters[tryColony].x + (cosFlow * along - sinFlow * across);
                    float dzNorm = epicenters[tryColony].y + (sinFlow * along + cosFlow * across);
                    x = cl->center.x + dxNorm * rx;
                    z = cl->center.z + dzNorm * rz;
                }
                else
                {
                    float fallbackScale = (attempt < 24) ? (0.16f + 0.46f * rVal * rVal) : (0.04f + 0.18f * rVal);
                    x = cl->center.x + cosA * rx * fallbackScale;
                    z = cl->center.z + sinA * rz * fallbackScale;
                }

                if (isExcluded && isExcluded(x, z, ctx))
                    continue;

                foundValid = true;
                validX = x; validZ = z; validRadial = radialNorm;
                bool tooClose = false;
                // Variable neighbor distance (3.8cm in dense tuft cores .. 9.2cm in outer drifts)
                float minSep = (radialNorm < 0.38f) ? 0.038f : (0.056f + radialNorm * 0.036f);
                float minSepSq = minSep * minSep;
                int searchStart = (placementCursor - clusterStartIndex > 512)
                                      ? (placementCursor - 512)
                                      : clusterStartIndex;
                for (int prev = placementCursor - 1; prev >= searchStart; prev--)
                {
                    float pdx = x - outPlacements[prev].position.x;
                    if (pdx >= minSep || pdx <= -minSep)
                        continue;
                    float pdz = z - outPlacements[prev].position.z;
                    if (pdz >= minSep || pdz <= -minSep)
                        continue;
                    if (pdx * pdx + pdz * pdz < minSepSq)
                    {
                        tooClose = true;
                        break;
                    }
                }
                if (!tooClose || attempt >= 23)
                    break;
            }
            if (foundValid)
            {
                x = validX; z = validZ; radialNorm = validRadial;
            }
            else
            {
                float a = Nature_Random01(&rng) * (2.0f * PI);
                float r = Nature_Random01(&rng) * 1.2f;
                float sinA, cosA;
                Nature_FastSinCos(a, &sinA, &cosA);
                x = cl->center.x + cosA * r;
                z = cl->center.z + sinA * r;
            }

            float gy = sampleHeight ? sampleHeight(x, z, ctx) : 0.0f;
            int outIdx = placementCursor++;
            outPlacements[outIdx].position = (Vector3){x, gy + 0.015f, z};
            outPlacements[outIdx].rotationDeg = Nature_Random01(&rng) * 360.0f;
            outPlacements[outIdx].phase = Nature_Random01(&rng);

            int variant;
            if (isColony)
            {
                variant = cl->species[colony];
                if (Nature_Random01(&rng) < 0.15f)
                    variant = cl->species[3];
            }
            else
            {
                variant = cl->species[(int)(Nature_Random01(&rng) * 4.0f) & 3];
            }
            if (speciesOverride >= 0)
                variant = (speciesOverride <= 12) ? speciesOverride : (speciesOverride & 7);

            float coreLift = isColony ? (1.0f - 0.14f * radialNorm) : 0.86f;
            Flora_ShapeFlower(&outPlacements[outIdx], variant, coreLift, &rng);
        }
    }
}

// Scoped, immutable flower influence grid. Original cluster indices are retained
// because they also seed the three procedural epicenters. No approximation of
// the influence function; allocation failure or an out-of-grid query uses the
// original linear scan. Build/end on the map initialization thread only.
static InfluenceIndex s_floraInfluence;

void MapFlora_EndFlowerInfluenceIndex(void)
{
    Influence_Clear(&s_floraInfluence);
}

static bool Flora_FlowerInfluenceBounds(const void *source, int id, InfluenceBounds *bounds)
{
    const MapFloraFlowerCluster *cl = (const MapFloraFlowerCluster *)source + id;
    float rx = cl->radius.x > 0.1f ? cl->radius.x : 10.0f;
    float rz = cl->radius.y > 0.1f ? cl->radius.y : rx;
    // Understorey uses 0.88; suppression uses 0.70. Pad the original float subtraction.
    double bx = nextafterf(rx * 0.88f, INFINITY);
    double bz = nextafterf(rz * 0.88f, INFINITY);
    *bounds = (InfluenceBounds){
        cl->center.x - bx, cl->center.z - bz,
        cl->center.x + bx, cl->center.z + bz
    };
    return true;
}

bool MapFlora_BeginFlowerInfluenceIndex(const MapFloraFlowerCluster *clusters,
                                        int count, Vector4 rect)
{
    if (count < 5 || count > 65536)
    {
        MapFlora_EndFlowerInfluenceIndex();
        return false;
    }
    const InfluenceBounds domain = {
        rect.x, rect.y, (double)rect.x + rect.z, (double)rect.y + rect.w
    };
    return Influence_Build(&s_floraInfluence, clusters, count, 32, &domain,
                           Flora_FlowerInfluenceBounds, 1048576u);
}

float MapFlora_EvaluateFlowerUnderstorey(
    float x, float z,
    const MapFloraFlowerCluster *clusters,
    int clusterCount)
{
    if (!clusters || clusterCount <= 0)
        return 1.0f;

    MapFlora_EnsureEpicenterCache();
    float globalMinEpiDistSq = 0.42f * 0.42f;
    bool hitAny = false;

    int candidateCount;
    const int *candidates = Influence_Query(&s_floraInfluence, clusters, clusterCount, x, z,
                                            true, &candidateCount);
    for (int ci = 0; ci < candidateCount; ++ci)
    {
        int c = candidates ? candidates[ci] : ci;
        const MapFloraFlowerCluster *cl = &clusters[c];
        float rx = (cl->radius.x > 0.1f) ? cl->radius.x : 10.0f;
        float rawDx = x - cl->center.x;
        if (rawDx > rx * 0.88f || rawDx < -rx * 0.88f)
            continue;
        float rz = (cl->radius.y > 0.1f) ? cl->radius.y : rx;
        float rawDz = z - cl->center.z;
        if (rawDz > rz * 0.88f || rawDz < -rz * 0.88f)
            continue;

        float dx = rawDx / rx;
        float dz = rawDz / rz;
        if (dx * dx + dz * dz > 0.78f)
            continue;

        Vector2 epicenters[3];
        MapFlora_GetClusterEpicentersNorm(c, epicenters);

        for (int e = 0; e < 3; e++)
        {
            float edx = dx - epicenters[e].x;
            float edz = dz - epicenters[e].y;
            float d2 = edx * edx + edz * edz;
            if (d2 < globalMinEpiDistSq)
            {
                globalMinEpiDistSq = d2;
                hitAny = true;
            }
        }
    }

    if (!hitAny)
        return 1.0f;

    float epiDist = sqrtf(globalMinEpiDistSq);
    float weight = 1.0f - MapMath_SmoothStep01(0.05f, 0.42f, epiDist);
    // Giữ chiều cao lớp cỏ nền ở mức 66% dưới chân khóm hoa để che kín nền đất nhưng nhường phần ngọn cho đài hoa
    return 1.0f - 0.34f * weight;
}

float MapFlora_EvaluateFlowerSuppression(
    float x, float z,
    const MapFloraFlowerCluster *clusters,
    int clusterCount)
{
    if (!clusters || clusterCount <= 0)
        return 1.0f;

    MapFlora_EnsureEpicenterCache();
    // Chỉ tỉa nhẹ 12% mật độ cỏ ở đúng lõi khóm hoa (0.24) để không bao giờ tạo mảng đất trống "hói cỏ" dưới cụm hoa
    float globalMinEpiDistSq = 0.24f * 0.24f;
    bool hitAny = false;

    int candidateCount;
    const int *candidates = Influence_Query(&s_floraInfluence, clusters, clusterCount, x, z,
                                            true, &candidateCount);
    for (int ci = 0; ci < candidateCount; ++ci)
    {
        int c = candidates ? candidates[ci] : ci;
        const MapFloraFlowerCluster *cl = &clusters[c];
        float rx = (cl->radius.x > 0.1f) ? cl->radius.x : 10.0f;
        float rawDx = x - cl->center.x;
        if (rawDx > rx * 0.70f || rawDx < -rx * 0.70f)
            continue;
        float rz = (cl->radius.y > 0.1f) ? cl->radius.y : rx;
        float rawDz = z - cl->center.z;
        if (rawDz > rz * 0.70f || rawDz < -rz * 0.70f)
            continue;

        float dx = rawDx / rx;
        float dz = rawDz / rz;
        if (dx * dx + dz * dz > 0.49f)
            continue;

        Vector2 epicenters[3];
        MapFlora_GetClusterEpicentersNorm(c, epicenters);

        for (int e = 0; e < 3; e++)
        {
            float edx = dx - epicenters[e].x;
            float edz = dz - epicenters[e].y;
            float d2 = edx * edx + edz * edz;
            if (d2 < globalMinEpiDistSq)
            {
                globalMinEpiDistSq = d2;
                hitAny = true;
            }
        }
    }

    if (!hitAny)
        return 1.0f;

    float epiDist = sqrtf(globalMinEpiDistSq);
    float weight = 1.0f - MapMath_SmoothStep01(0.02f, 0.24f, epiDist);
    return 1.0f - 0.12f * weight;
}

void MapFlora_GenerateOpenWorldFlowerClusters(
    MapFloraFlowerCluster *outClusters,
    int clusterCount,
    int flowersPerCluster,
    Vector2 primaryCenter,
    Vector2 secondaryCenter,
    float nearRadiusMin,
    float nearRadiusMax,
    float farRadiusMax,
    const int *speciesList,
    int speciesCount,
    Color discalCenterColor,
    float (*sampleHeight)(float x, float z, void *ctx),
    bool (*isExcluded)(float x, float z, void *ctx),
    void *ctx,
    unsigned int seed)
{
    if (!outClusters || clusterCount <= 0 || !speciesList || speciesCount <= 0)
        return;

    unsigned int rng = seed ? seed : 0xF10E25u;
    int nearCount = (int)((int64_t)clusterCount * 2 / 5);
    if (nearCount < 4 && clusterCount >= 4)
        nearCount = 4;

    for (int i = 0; i < clusterCount; i++)
    {
        Vector2 anchor = (i < nearCount || (i % 3 == 0)) ? primaryCenter : secondaryCenter;
        float minR = (i < nearCount) ? nearRadiusMin : (nearRadiusMax * 1.10f);
        float maxR = (i < nearCount) ? nearRadiusMax : farRadiusMax;
        if (maxR <= minR)
            maxR = minR + 12.0f;

        float fx = anchor.x;
        float fz = anchor.y;
        for (int attempt = 0; attempt < 18; attempt++)
        {
            float ang = ((float)i * 2.399963f) + Nature_Random01(&rng) * 0.85f + (float)attempt * 0.45f;
            float u = Nature_Random01(&rng);
            float distR = minR + (maxR - minR) * sqrtf(u);
            float tryX = anchor.x + cosf(ang) * distR;
            float tryZ = anchor.y + sinf(ang) * distR;
            if (!isExcluded || !isExcluded(tryX, tryZ, ctx))
            {
                fx = tryX;
                fz = tryZ;
                break;
            }
        }

        float fy = sampleHeight ? sampleHeight(fx, fz, ctx) : 0.0f;
        int sp = speciesList[i % speciesCount];
        int sp2 = speciesList[((int64_t)i + 1) % speciesCount];
        float rx = 2.5f + Nature_Random01(&rng) * 0.9f;
        float rz = 2.3f + Nature_Random01(&rng) * 0.9f;
        outClusters[i] = (MapFloraFlowerCluster){
            .center = {fx, fy, fz},
            .radius = {rx, rz},
            .flowerCount = flowersPerCluster,
            .primarySpecies = sp,
            .species = {(unsigned char)sp, (unsigned char)sp, (unsigned char)sp2, (unsigned char)sp},
            .primaryColor = MapProp_GetFlowerSpeciesColor(sp, false),
            .accentColor = MapProp_GetFlowerSpeciesColor(sp, true),
            .discalCenterColor = discalCenterColor,
        };
    }
}

// Per-generation direct-mapped cache: repeated queries in one Voronoi cell
// reuse its nine feature positions and hashes. No persistent map state.
#define FLORA_VORONOI_CACHE_SIZE 64u
typedef struct {
    float x, z, jx, jz;
} FloraVoronoiFeature;
typedef struct {
    int x, z;
    bool valid;
    FloraVoronoiFeature feature[9];
} FloraVoronoiCell;

static inline const FloraVoronoiCell *Flora_GetVoronoiCell(FloraVoronoiCell *cache,
                                                            int x, int z, unsigned int seed)
{
    const unsigned int key = (unsigned int)x * 73856093u ^ (unsigned int)z * 19349663u;
    FloraVoronoiCell *cell = &cache[Nature_HashU32(key) & (FLORA_VORONOI_CACHE_SIZE - 1u)];
    if (cell->valid && cell->x == x && cell->z == z)
        return cell;
    cell->x = x;
    cell->z = z;
    cell->valid = true;
    int i = 0;
    for (int dz = -1; dz <= 1; ++dz)
    {
        const int nz = z + dz;
        const unsigned int rowHash = (unsigned int)nz * 19349663u ^ seed;
        for (int dx = -1; dx <= 1; ++dx)
        {
            const int nx = x + dx;
            unsigned int ch = (unsigned int)nx * 73856093u ^ rowHash;
            ch ^= ch >> 16;
            ch *= 0x7feb352du;
            ch ^= ch >> 15;
            const float jx = (float)(ch & 0xffffu) * (1.0f / 65535.0f);
            const float jz = (float)((ch >> 16) & 0xffffu) * (1.0f / 65535.0f);
            cell->feature[i++] = (FloraVoronoiFeature){
                (float)nx + 0.15f + 0.70f * jx,
                (float)nz + 0.15f + 0.70f * jz, jx, jz};
        }
    }
    return cell;
}

// Coherent multi-metre patch field: acceptance follows patches, so tufts
// gather into natural colonies with bare ground between them instead of a
// per-cell salt-and-pepper sprinkle at the same average density.
float MapFlora_MeadowPatch(float x, float z)
{
    const float a = sinf(x * 0.83f + 1.7f * sinf(z * 0.61f + x * 0.21f));
    const float b = cosf(z * 0.97f + 1.5f * cosf(x * 0.53f - z * 0.18f));
    const float c = sinf((x + z) * 0.37f + 1.3f * sinf(x * 0.29f));
    return fminf(1.0f, fmaxf(0.5f + 0.34f * a + 0.30f * b * c + 0.12f * a * b, 0.0f));
}

float MapFlora_MeadowCover(float x, float z, float fertility)
{
    const float fill = fminf(1.0f, fmaxf(0.0f, fertility));
    const float patch = MapFlora_MeadowPatch(x, z);
    const float t = fminf(1.0f, fmaxf(0.0f, (patch - 0.22f) / 0.56f));
    const float core = t * t * (3.0f - 2.0f * t);
    const float betweenStands = fill * (0.23f + 0.62f * fill);
    const float insideStand = fminf(1.0f, 2.04f * fill);
    return betweenStands + (insideStand - betweenStands) * core;
}

// Multi-scale non-grid-aligned warp in [-1, 1] for breaking straight region borders
// (yards, roads, rice paddies, riverbanks, foliage exclusion boxes).
float MapFlora_EdgeNoise(float x, float z)
{
    const float a = sinf(x * 0.19f + z * 0.13f + 0.7f * cosf(z * 0.31f - x * 0.17f));
    const float b = cosf(z * 0.41f - x * 0.37f + 0.9f * sinf(x * 0.27f + z * 0.23f));
    const float c = sinf((x - z) * 0.79f + 1.3f * sinf((x + z) * 0.47f));
    return fmaxf(-1.0f, fminf(1.0f, 0.50f * a + 0.32f * b + 0.18f * c));
}

// Smoothly feathers a signed distance (positive = inside grass/eligible zone,
// negative = inside road/yard/excluded zone) over featherMeters with organic warpAmp.
float MapFlora_SoftEdgeFactor(float distMeters, float featherMeters, float warpAmp, float x, float z)
{
    const float f = featherMeters > 0.01f ? featherMeters : 0.01f;
    const float d = distMeters + warpAmp * MapFlora_EdgeNoise(x, z);
    const float t = fmaxf(0.0f, fminf(1.0f, d / f));
    return t * t * (3.0f - 2.0f * t);
}

static MapGrassTier Flora_DefaultGrassTier(float x, float z, float vigour, float edge, float phase)
{
    // Broad stands set the canopy height. The smaller cover patches break up
    // their margins, with a narrow per-tuft blend between adjacent heights.
    const float stand = MapFlora_MeadowPatch(x * 0.29f + 5.2f, z * 0.27f - 3.7f);
    const float patch = MapFlora_MeadowPatch(x, z);
    const float stature = 0.55f * stand + 0.25f * patch + 0.20f * vigour
                          - 0.41f * (1.0f - edge) + 0.055f * (phase - 0.5f);
    if (stature < 0.35f) return MAP_GRASS_TIER_SHORT;
    if (stature > 0.65f) return MAP_GRASS_TIER_TALL;
    return MAP_GRASS_TIER_MEDIUM;
}

int MapFlora_GenerateMeadowPlacements(
    MapMeadowPlacement *outPlacements,
    int maxCount,
    const MapGroundSurface *ground,
    Vector3 groundCenter,
    MapFloraMeadowConfig config)
{
    if (!outPlacements || maxCount <= 0 || (!ground && !config.sampleGround))
        return 0;

    float spacing = (config.spacing > 0.0f) ? config.spacing : 0.247f;
    unsigned int seed = config.seed ? config.seed : 0x51a7c3u;

    MapMeadowDistribution dist = {
        .minBounds = config.minBounds,
        .maxBounds = config.maxBounds,
        .spacing = spacing,
        .jitter = 0.92f,
        .minRadius = 0.27f,
        .maxRadius = 0.36f,
        .minHeight = 0.35f,
        .maxHeight = 0.56f,
        .yOffset = 0.0f, // Blade roots start 14 mm below the surface.
        .sampleGround = config.sampleGround,
        .seed = seed,
        .focalCount = config.focalCount,
        .focalCoreRadius = config.focalCoreRadius,
        .focalOuterRadius = config.focalOuterRadius,
        .focalOuterFloor = config.focalOuterFloor,
    };
    for (int f = 0; f < 4; f++)
        dist.focalPoints[f] = config.focalPoints[f];

    int count = MapProp_GenerateMeadowPlacements(
        outPlacements, maxCount, ground, groundCenter,
        dist,
        config.densityFn, config.densityUserData);

    FloraVoronoiCell voronoiCache[FLORA_VORONOI_CACHE_SIZE] = {0};
    int writeCount = 0;
    for (int i = 0; i < count; i++)
    {
        MapMeadowPlacement clumpVal = outPlacements[i];
        MapMeadowPlacement *clump = &clumpVal;
        float cx = clump->position.x;
        float cz = clump->position.z;

        // Reject fully excluded edge cells before noise/ecology/flower evaluation.
        float taper = 1.0f;
        if (config.edgeTaperFn)
        {
            taper = config.edgeTaperFn(cx, cz, config.edgeTaperUserData);
            if (!isfinite(taper) || taper <= 0.01f)
                continue;
            taper = fminf(1.0f, fmaxf(0.28f, taper));
        }
        const float voronoiScale = 0.48f;
        const float gx = cx * voronoiScale, gz = cz * voronoiScale;
        const float floorX = floorf(gx), floorZ = floorf(gz);
        if (!isfinite(floorX) || !isfinite(floorZ) ||
            (double)floorX <= INT_MIN || (double)floorX >= INT_MAX ||
            (double)floorZ <= INT_MIN || (double)floorZ >= INT_MAX)
            continue;
        const int cellX = (int)floorX, cellZ = (int)floorZ;
        const FloraVoronoiCell *cell = Flora_GetVoronoiCell(voronoiCache, cellX, cellZ, seed);
        float bestDistSq = 99.0f, secondDistSq = 99.0f;
        float patchHash = 0.5f, patchHash2 = 0.5f;
        for (int v = 0; v < 9; ++v)
        {
            const FloraVoronoiFeature *p = &cell->feature[v];
            const float px = p->x - gx, pz = p->z - gz;
            const float d2 = px * px + pz * pz;
            if (d2 < bestDistSq)
            {
                secondDistSq = bestDistSq;
                bestDistSq = d2;
                patchHash = p->jx;
                patchHash2 = p->jz;
            }
            else if (d2 < secondDistSq)
                secondDistSq = d2;
        }
        float edgeDist = sqrtf(fmaxf(0.0f, secondDistSq)) - sqrtf(fmaxf(0.0f, bestDistSq));
        float clumpCore = fminf(1.0f, edgeDist * 1.65f);

        float wave1 = sinf(cx * 0.07f + cz * 0.05f) * 0.60f + sinf(cx * -0.05f + cz * 0.11f + 1.2f) * 0.40f;
        float eddy = sinf(cx * 0.20f - cz * 0.16f + 0.8f) * 0.55f + sinf(cx * 0.12f + cz * 0.22f + 2.3f) * 0.45f;
        float patchAngleOffset = (patchHash - 0.5f) * 28.0f * (0.45f + 0.55f * clumpCore);
        float macroSwirl = sinf(cx * 0.026f + cz * 0.018f) * 32.0f + cosf(cz * 0.038f - cx * 0.022f) * 20.0f;
        float flowAngle = -16.0f + macroSwirl + wave1 * 22.0f + eddy * 14.0f + patchAngleOffset;

        float hash = Nature_Hash01((unsigned int)i * 747796405u ^ ((unsigned int)cellX * 19349663u) ^ ((unsigned int)cellZ * 83492791u));
        clump->rotationDeg = flowAngle + (hash - 0.5f) * 16.0f;

        float localHeight = clump->height;
        float localRadius = clump->radius;

        float habitatAnalytic = MeadowHabitat(cx, cz);
        float biome = habitatAnalytic;
        float growth = habitatAnalytic;
        float coverage = 1.0f;
        if (config.ecology && config.ecology->ready)
        {
            MapEcologySample sample = MapEcology_Sample(config.ecology, cx, cz);
            if (sample.coverage > 0.01f || sample.growth > 0.01f || sample.habitat > 0.01f)
            {
                biome = sample.habitat;
                growth = sample.growth;
                coverage = sample.coverage;
            }
        }

        float macroTierWave = sinf(cx * 0.042f + cz * 0.032f) * 0.55f +
                              cosf(cz * 0.060f - cx * 0.035f + 1.2f) * 0.30f +
                              sinf(cx * 0.11f + cz * 0.08f) * 0.15f;
        float tierFactor = 0.5f + 0.5f * macroTierWave;
        float tieredBase = 0.46f + 0.28f * (tierFactor * tierFactor * (3.0f - 2.0f * tierFactor));
        float highTypePatch = (patchHash2 > 0.58f) ? (0.12f * clumpCore) : (-0.05f * clumpCore);
        float heightNorm = (localHeight - 0.35f) * (1.0f / 0.21f);

        // 3-stratum clump stature hierarchy (0.34m mid turf -> 0.56m lush meadow -> 0.78m tall stands)
        // Individual blade height variation inside each clump spans [minBladeHeight, maxBladeHeight].
        float effGrowth = fmaxf(growth, 0.28f);
        float effCoverage = fmaxf(coverage, 0.32f);
        float stratum = 0.50f * effGrowth + 0.50f * effCoverage;
        clump->height = (tieredBase + heightNorm * 0.16f + highTypePatch) * (0.68f + 0.34f * stratum);
        clump->height = fmaxf(0.28f, fminf(clump->height, 0.80f));

        const float understorey = (config.flowerClusters && config.flowerClusterCount > 0)
                                     ? MapFlora_EvaluateFlowerUnderstorey(
                                           cx, cz, config.flowerClusters, config.flowerClusterCount)
                                     : 1.0f;
        clump->height *= understorey;

        // Tinh chỉnh bán kính cụm cỏ theo GoT Voronoi Clumping: gọn gàng, tránh đâm xuyên 360 độ
        clump->radius = 0.22f + biome * 0.08f;
        clump->radius *= 0.92f + 0.16f * (localRadius - 0.27f) * (1.0f / 0.09f);

        if (config.edgeTaperFn)
        {
            clump->height *= taper;
            clump->radius *= (0.72f + 0.28f * taper);
        }
        float moistureVal = 0.5f;
        if (config.moistureFn)
        {
            moistureVal = fminf(1.0f, fmaxf(0.0f, config.moistureFn(cx, cz, config.densityUserData)));
            float moistGrowth = 0.45f * moistureVal + 0.55f * MapFlora_MeadowPatch(cx, cz);
            clump->height *= 0.54f + 0.46f * moistGrowth;
        }
        // Probe the same habitat used for placement. Vary the reach per tuft
        // so hard exclusions have a broken fringe even along straight paths.
        bool atHabitatEdge = false;
        if (config.densityFn)
        {
            const float reach = 0.24f + 0.92f * clump->phase;
            const Vector2 offsets[] = {{reach, 0}, {-reach, 0}, {0, reach}, {0, -reach}};
            for (int j = 0; j < 4; ++j)
            {
                const float x = cx + offsets[j].x, z = cz + offsets[j].y;
                if (x < config.minBounds.x || x > config.maxBounds.x ||
                    z < config.minBounds.y || z > config.maxBounds.y ||
                    !(config.densityFn(x, z, config.densityUserData) > 0.0f))
                {
                    atHabitatEdge = true;
                    break;
                }
            }
        }

        const bool tieredMeadow = config.useGrassTiers || config.grassTierFn;
        if (tieredMeadow)
        {
            const float edge = taper * understorey * (atHabitatEdge ? 0.66f : 1.0f);
            MapGrassTier tier = config.grassTierFn
                                    ? config.grassTierFn(cx, cz, moistureVal, taper, config.grassTierUserData)
                                    : Flora_DefaultGrassTier(cx, cz, stratum, edge, clump->phase);
            if (atHabitatEdge && tier == MAP_GRASS_TIER_TALL)
                tier = MAP_GRASS_TIER_MEDIUM;

            if (tier >= MAP_GRASS_TIER_SHORT && tier <= MAP_GRASS_TIER_TALL)
            {
                const MapGrassTierSpec bounds = MapProp_DefaultGrassTierSpec(tier);
                const float localVar = 0.44f * patchHash2 + 0.24f * clumpCore + 0.16f * stratum
                                       + 0.16f * heightNorm;
                const float target = bounds.minBladeHeight +
                                     (bounds.maxBladeHeight - bounds.minBladeHeight) * (0.25f + 0.44f * localVar);
                const float moistMul = config.moistureFn ? (0.91f + 0.16f * moistureVal) : 1.0f;
                clump->height = target * (0.55f + 0.45f * taper) * moistMul;
                if (tier != MAP_GRASS_TIER_SHORT)
                    clump->height *= understorey;
                // Short grass spreads at the base. Tall grass gets a smaller
                // footprint and fills out through its longer arched blades.
                static const float radius[3] = {0.26f, 0.23f, 0.20f};
                clump->radius = radius[tier - 1] * (0.84f + 0.24f * biome + 0.16f * clumpCore)
                                * (0.76f + 0.24f * taper);
                clump->tier = (unsigned char)tier;
            }
        }
        if (config.heightScaleFn)
        {
            float scale = config.heightScaleFn(cx, cz, config.heightScaleUserData);
            if (isfinite(scale) && scale > 0.0f) clump->height *= scale;
        }
        if (atHabitatEdge)
        {
            clump->height *= 0.66f + 0.24f * clump->phase + 0.10f * hash;
            clump->radius *= 0.82f + 0.16f * clump->phase;
        }
        if (tieredMeadow)
            clump->height = fmaxf(MAP_GRASS_SHORT_HEIGHT_HARD_MIN, fminf(clump->height, MAP_GRASS_TALL_HEIGHT_HARD_MAX));
        else
            clump->height = fmaxf(0.26f, fminf(clump->height, 0.82f));
        outPlacements[writeCount++] = *clump;
    }

    return writeCount;
}

static bool Flora_WaterNearby(const MapDemIsland *dem, const MapGroundSurface *ground,
                              float x, float z, float reach)
{
    return MapDem_GetWaterInfo(dem, ground, x + reach, z, NULL, NULL) ||
           MapDem_GetWaterInfo(dem, ground, x - reach, z, NULL, NULL) ||
           MapDem_GetWaterInfo(dem, ground, x, z + reach, NULL, NULL) ||
           MapDem_GetWaterInfo(dem, ground, x, z - reach, NULL, NULL);
}

int MapFlora_GenerateReedPlacements(
    MapMeadowPlacement *outPlacements, int maxCount,
    const MapGroundSurface *ground, Vector3 groundCenter,
    MapFloraReedConfig config)
{
    if (!outPlacements || maxCount <= 0 || !ground || !ground->ready)
        return 0;

    float spanX = config.span.x > 0.0f ? config.span.x : (ground->boundary.rect.z > 0.0f ? ground->boundary.rect.z * 0.38f : 70.0f);
    float spanZ = config.span.y > 0.0f ? config.span.y : (ground->boundary.rect.w > 0.0f ? ground->boundary.rect.w * 0.32f : 96.0f);
    float minClearance = config.minWaterClearance > 0.0f ? config.minWaterClearance : 0.01f;
    float maxClearance = config.maxWaterClearance > 0.0f ? config.maxWaterClearance : 0.42f;
    unsigned char minWetAlpha = config.minWetSplatAlpha > 0 ? config.minWetSplatAlpha : 95;
    float maxWetClearance = config.maxWetClearance > 0.0f ? config.maxWetClearance : 0.85f;
    float minSlopeNormalY = config.minSlopeNormalY > 0.0f ? config.minSlopeNormalY : 0.70f;
    float minGroundY = config.minGroundY != 0.0f ? config.minGroundY : -2.40f;
    float clusterDist = config.minClusterDistance != 0.0f ? config.minClusterDistance : -0.15f;
    float minRad = config.minRadius > 0.0f ? config.minRadius : 0.26f;
    float maxRad = config.maxRadius > 0.0f ? config.maxRadius : 0.34f;
    float minH = config.minHeight > 0.0f ? config.minHeight : 0.46f;
    float maxH = config.maxHeight > 0.0f ? config.maxHeight : 0.64f;

    const bool bank = config.dem && config.bankProbe > 0.0f;
    const float centerX = bank ? config.bankCenter.x : groundCenter.x;
    const float centerZ = bank ? config.bankCenter.y : groundCenter.z;
    float effSpanX = spanX * 0.92f;
    float effSpanZ = spanZ * 0.92f;
    float invEffSpanX = 1.0f / fmaxf(effSpanX, 0.001f);
    float invEffSpanZ = 1.0f / fmaxf(effSpanZ, 0.001f);
    float cliffFloor = config.dem ? -config.dem->cliffDepth + 0.5f : -7.5f;

    unsigned int rng = config.seed ? config.seed : 0x9371a5u;
    int count = 0;
    const uint64_t maxAttempts = (uint64_t)maxCount * 32u;

    for (uint64_t attempts = 0; attempts < maxAttempts && count < maxCount; attempts++)
    {
        float rx = centerX + (Nature_Random01(&rng) * 2.0f - 1.0f) * effSpanX;
        float rz = centerZ + (Nature_Random01(&rng) * 2.0f - 1.0f) * effSpanZ;
        float rnx = (rx - centerX) * invEffSpanX;
        float rnz = (rz - centerZ) * invEffSpanZ;
        if (rnx * rnx + rnz * rnz > 1.0f)
            continue;

        Vector3 pos, normal;
        if (!MapProp_SampleGroundSurface(ground, groundCenter, rx, rz, &pos, &normal))
            continue;
        if (normal.y < minSlopeNormalY || pos.y < minGroundY)
            continue;

        float waterY = -100.0f;
        if (config.dem)
            waterY = MapDem_SampleWaterHeight(config.dem, rx, rz);
        else if (config.sampleWaterHeight)
            waterY = config.sampleWaterHeight(rx, rz, config.ctx);

        float clearance = pos.y - waterY;
        Color splat = {0, 0, 0, 0};
        if (config.dem)
            splat = MapDem_SampleSplat(config.dem, rx, rz);
        else if (config.sampleSplat)
            splat = config.sampleSplat(rx, rz, config.ctx);

        bool nearShore = (waterY > cliffFloor) && (clearance >= minClearance && clearance <= maxClearance);
        bool wetMargin = (splat.a > minWetAlpha) && (clearance >= 0.02f && clearance <= maxWetClearance);

        if (bank)
        {
            nearShore = clearance >= 0.0f && Flora_WaterNearby(config.dem, ground, rx, rz, config.bankProbe);
            wetMargin = false;
        }
        if (nearShore || wetMargin)
        {
            float reedCluster = sinf(rx * 0.35f + rz * 0.28f) * cosf(rz * 0.42f - rx * 0.19f);
            if (reedCluster < clusterDist)
                continue;

            float rad = minRad + (maxRad - minRad) * Nature_Random01(&rng);
            float h = minH + (maxH - minH) * Nature_Random01(&rng);
            outPlacements[count++] = (MapMeadowPlacement){
                .position = pos,
                .radius = rad,
                .height = h,
                .rotationDeg = Nature_Random01(&rng) * 360.0f,
                .phase = Nature_Random01(&rng)};
        }
    }
    return count;
}

int MapFlora_GeneratePampasPlacements(
    MapMeadowPlacement *outPlacements, int maxCount,
    const MapGroundSurface *ground, Vector3 groundCenter,
    MapFloraPampasConfig config)
{
    if (!outPlacements || maxCount <= 0 || !ground || !ground->ready)
        return 0;

    float spanX = config.span.x > 0.0f ? config.span.x : (ground->boundary.rect.z > 0.0f ? ground->boundary.rect.z * 0.38f : 70.0f);
    float spanZ = config.span.y > 0.0f ? config.span.y : (ground->boundary.rect.w > 0.0f ? ground->boundary.rect.w * 0.32f : 96.0f);
    float clearingRadius = config.clearingRadius > 0.0f ? config.clearingRadius : 11.5f;
    float clearingSq = clearingRadius * clearingRadius;
    float minSlopeNormalY = config.minSlopeNormalY > 0.0f ? config.minSlopeNormalY : 0.68f;
    float minGroundY = config.minGroundY != 0.0f ? config.minGroundY : -0.85f;
    float minClearance = config.minWaterClearance > 0.0f ? config.minWaterClearance : 0.85f;
    unsigned char maxRockG = config.maxRockSplatGreen > 0 ? config.maxRockSplatGreen : 165;
    float driftThreshold = config.driftThreshold > 0.0f ? config.driftThreshold : 0.30f;
    float minRad = config.minRadius > 0.0f ? config.minRadius : 0.32f;
    float maxRad = config.maxRadius > 0.0f ? config.maxRadius : 0.42f;
    if (maxRad < minRad)
        maxRad = minRad;
    float baseH = config.baseHeight > 0.0f ? config.baseHeight : 0.50f;

    float effSpanX = spanX * 0.86f;
    float effSpanZ = spanZ * 0.86f;
    float invEffSpanX = 1.0f / fmaxf(effSpanX, 0.001f);
    float invEffSpanZ = 1.0f / fmaxf(effSpanZ, 0.001f);

    unsigned int rng = config.seed ? config.seed : 0x9371a5u;
    int count = 0;
    const uint64_t maxAttempts = (uint64_t)maxCount * 14u;

    for (uint64_t attempts = 0; attempts < maxAttempts && count < maxCount; attempts++)
    {
        float rx = groundCenter.x + (Nature_Random01(&rng) * 2.0f - 1.0f) * effSpanX;
        float rz = groundCenter.z + (Nature_Random01(&rng) * 2.0f - 1.0f) * effSpanZ;
        float cdx = rx - groundCenter.x;
        float cdz = rz - groundCenter.z;
        if (cdx * cdx + cdz * cdz < clearingSq)
            continue;

        float pnx = cdx * invEffSpanX;
        float pnz = cdz * invEffSpanZ;
        if (pnx * pnx + pnz * pnz > 1.0f)
            continue;

        float driftMask = sinf(rx * 0.17f + sinf(rz * 0.09f) * 1.8f) *
                          cosf(rz * 0.15f - rx * 0.08f);
        if (driftMask < driftThreshold)
            continue;

        Vector3 pos, normal;
        if (!MapProp_SampleGroundSurface(ground, groundCenter, rx, rz, &pos, &normal))
            continue;
        if (normal.y < minSlopeNormalY || pos.y < minGroundY)
            continue;

        float waterY = -100.0f;
        if (config.dem)
            waterY = MapDem_SampleWaterHeight(config.dem, rx, rz);
        else if (config.sampleWaterHeight)
            waterY = config.sampleWaterHeight(rx, rz, config.ctx);

        if (pos.y - waterY < minClearance)
            continue;

        Color splat = {0, 0, 0, 0};
        if (config.dem)
            splat = MapDem_SampleSplat(config.dem, rx, rz);
        else if (config.sampleSplat)
            splat = config.sampleSplat(rx, rz, config.ctx);

        if (splat.g > maxRockG)
            continue;

        if (config.flowerClusters && config.flowerClusterCount > 0)
        {
            float flowerSupp = MapFlora_EvaluateFlowerSuppression(
                rx, rz, config.flowerClusters, config.flowerClusterCount);
            // Suppression is a density factor in [0.88, 1], not a hard mask.
            // The old <0.75 test was unreachable. Use a stable independent hash.
            if (flowerSupp < 1.0f &&
                Nature_Hash01((unsigned int)attempts ^ config.seed ^ 0x8e9d5a31u) >= flowerSupp)
                continue;
        }

        float colonyWeight = MapMath_SmoothStep01(driftThreshold, 0.75f, driftMask);
        float rad = minRad + (maxRad - minRad) * Nature_Random01(&rng);
        float h = (baseH + 0.14f * colonyWeight) * (0.90f + 0.18f * Nature_Random01(&rng));
        outPlacements[count++] = (MapMeadowPlacement){
            .position = pos,
            .radius = rad,
            .height = h,
            .rotationDeg = Nature_Random01(&rng) * 360.0f,
            .phase = Nature_Random01(&rng)};
    }
    return count;
}

#include "maps/toolkit/map_props_wildflowers.inl"
#include "maps/toolkit/map_props_grass_edit.inl"

static MapMeadowStyle Flora_MeadowStyle(MapFloraStyle style)
{
    float lodDist = (style.lodDistance > 0.0f) ? style.lodDistance : 38.0f;
    float midDist = (style.midLodDistance > 0.0f) ? style.midLodDistance : (lodDist * 0.68f);
    float owWidthScale = (MapManager_GetWorldScaleXZ() > 1.5f) ? 1.08f : 1.0f;
    return (MapMeadowStyle){
        .rootColor = (style.grassRootColor.a > 0) ? style.grassRootColor : (Color){28, 48, 20, 255},
        .tipColor = (style.grassTipColor.a > 0) ? style.grassTipColor : (Color){126, 178, 66, 255},
        .bladesPerClump = (style.bladesPerClump > 0) ? style.bladesPerClump : 7,
        .bladeSegments = (style.bladeSegments > 0) ? style.bladeSegments : 4,
        .bladeWidthScale = ((style.bladeWidthScale > 0.0f) ? style.bladeWidthScale : 0.12f) * owWidthScale,
        .chunkSize = 8.5f,
        .lodDistance = lodDist,
        .midLodDistance = midDist,
        .drawDistance = (style.drawDistance > 0.0f) ? style.drawDistance : 120.0f,
        .shadowDistance = (style.shadowDistance < 0.0f) ? 0.0f : ((style.shadowDistance > 0.0f) ? style.shadowDistance : 10.0f),
        .texturePath = NULL,
        .botanicalVariation = style.botanicalVariation,
        .growthForm = (style.grassGrowthForm != MAP_MEADOW_GROWTH_AUTO)
                          ? style.grassGrowthForm
                          : MAP_MEADOW_GROWTH_GRASS,
        .grassState = style.grassState,
        .dryness = style.dryness,
        .scorch = style.scorch,
        .placementSeeds = style.grassPlacementSeeds,
        .minBladeHeight = style.minBladeHeight,
        .maxBladeHeight = style.maxBladeHeight,
        .minBladeWidth = style.minBladeWidth,
        .maxBladeWidth = style.maxBladeWidth,
        .clumpHeightVariation = style.clumpHeightVariation,
        .fullCurveDistance = style.fullCurveDistance,
        .packedAtlas = style.packedAtlas,
        .noFocalLod = style.noFocalLod,
        .useGrassTiers = style.useGrassTiers,
        .grassTiers = {
            style.grassTiers[0],
            style.grassTiers[1],
            style.grassTiers[2],
        },
    };
}

MapFloraSystem MapProp_CreateFloraSystem(
    const MapMeadowPlacement *grassPlacements, int grassCount,
    const MapMeadowPlacement *reedPlacements, int reedCount,
    const MapFlowerPlacement *flowerPlacements, const MapFloraFlowerCluster *clusters, int clusterCount,
    MapFloraStyle style)
{
    MapFloraSystem flora = {0};
    flora.windDirection = (Vector2){0.95f, -0.31f};
    flora.windStrength = 0.088f;

    // Valley / meadow grass uses fine chunks to cull margins without losing batching.
    if (grassPlacements && grassCount > 0)
    {
        const MapMeadowStyle meadowStyle = Flora_MeadowStyle(style);
        flora.valleyMeadow = MapProp_CreateMeadow(grassPlacements, grassCount, meadowStyle);
        if (flora.valleyMeadow.ready)
        {
            flora.valleyGrassCount = grassCount;
            if (style.editableGrass && MapManager_GetScaleMode() == MAP_SCALE_OPEN_WORLD)
                flora.grassEdit = Flora_CreateGrassEdit(grassPlacements, grassCount, meadowStyle);
        }
    }

    MapEcology *eco = style.groundEcology;
    if (eco && eco->pendingDistance.data)
    {
        if (eco->ready && flora.valleyGrassCount > 0)
        {
            MapProp_BakeMeadowCoverage(eco->pendingDistance.data, eco->pendingDistance.width,
                                       eco->pendingDistance.height, eco->rect,
                                       grassPlacements, flora.valleyGrassCount);
            UpdateTexture(eco->distanceTexture, eco->pendingDistance.data);
            eco->hasMeadowCoverage = true;
        }
        UnloadImage(eco->pendingDistance);
        eco->pendingDistance = (Image){0};
    }

    // 2. Shoreline & River Reeds
    if (reedPlacements && reedCount > 0)
    {
        flora.reedMeadow = MapProp_CreateMeadow(reedPlacements, reedCount,
                                                (MapMeadowStyle){
                                                    .rootColor = (style.reedRootColor.a > 0) ? style.reedRootColor : (Color){24, 38, 18, 255},
                                                    .tipColor = (style.reedTipColor.a > 0) ? style.reedTipColor : (Color){126, 168, 72, 255},
                                                    .bladesPerClump = 5,
                                                    .bladeSegments = 3,
                                                    .bladeWidthScale = 0.136f,
                                                    .chunkSize = 10.0f,
                                                    .lodDistance = 13.5f,
                                                    .midLodDistance = 7.0f,
                                                    .drawDistance = (style.drawDistance > 0.0f) ? fmaxf(style.drawDistance * 0.72f, 86.0f) : 86.0f,
                                                    .shadowDistance = (style.shadowDistance < 0.0f) ? 0.0f : ((style.shadowDistance > 0.0f) ? fminf(style.shadowDistance, 7.5f) : 7.5f),
                                                    .texturePath = NULL,
                                                    .hasPlumes = false,
                                                    .growthForm = MAP_MEADOW_GROWTH_REED,
                                                    .useReedPalette = style.reedRootColor.a && style.reedTipColor.a,
                                                    .grassState = style.grassState,
                                                    .dryness = style.dryness,
                                                    .scorch = style.scorch,
                                                });
        flora.reedCount = flora.reedMeadow.ready ? reedCount : 0;
    }

    // 3. Hillside Pampas Grass (Ghost of Tsushima Susuki Plumes)
    if (style.pampasPlacements && style.pampasCount > 0)
    {
        flora.pampasMeadow = MapProp_CreateMeadow(style.pampasPlacements, style.pampasCount,
                                                  (MapMeadowStyle){
                                                      .rootColor = (style.pampasRootColor.a > 0) ? style.pampasRootColor : (Color){36, 46, 22, 255},
                                                      .tipColor = (style.pampasTipColor.a > 0) ? style.pampasTipColor : (Color){194, 188, 134, 255},
                                                      .bladesPerClump = 5,
                                                      .bladeSegments = 3,
                                                      .bladeWidthScale = 0.112f,
                                                      .chunkSize = 10.0f,
                                                      .lodDistance = 13.5f,
                                                      .midLodDistance = 7.0f,
                                                      .drawDistance = (style.drawDistance > 0.0f) ? fmaxf(style.drawDistance * 0.72f, 86.0f) : 86.0f,
                                                      .shadowDistance = (style.shadowDistance < 0.0f) ? 0.0f : ((style.shadowDistance > 0.0f) ? fminf(style.shadowDistance, 7.5f) : 7.5f),
                                                      .texturePath = NULL,
                                                      .growthForm = MAP_MEADOW_GROWTH_PAMPAS,
                                                  });
        flora.pampasCount = flora.pampasMeadow.ready ? style.pampasCount : 0;
    }

    // 3b. 3D Cỏ Lau Plumes (Camera-Facing Fiber Ribbons, WebGL2 Low Preset)
    // Independent of pampasPlacements so maps with coLauOnReeds + reedPlacements also spawn plumes
    if (style.enableCoLauPlumes || style.coLauPlumeDensity > 0.0f)
    {
        float density = (style.coLauPlumeDensity > 0.0f) ? style.coLauPlumeDensity : 0.85f;
        // Default to riparian reeds (ven suối / ven sông) if available or if style.coLauOnReeds is set
        bool useReeds = (style.coLauOnReeds || (!style.pampasPlacements && reedPlacements)) && (reedPlacements && reedCount > 0);
        const MapMeadowPlacement *srcPlacements = useReeds ? reedPlacements : style.pampasPlacements;
        int srcCount = useReeds ? reedCount : style.pampasCount;

        density = fminf(1.0f, density);
        int plumeCount = srcCount > 0 ? (int)fmin((double)srcCount, (double)((float)srcCount * density)) : 0;
        if (plumeCount > 0 && srcPlacements && (size_t)plumeCount <= SIZE_MAX / sizeof(MapCoLauPlacement))
        {
            MapCoLauPlacement *placements = (MapCoLauPlacement *)RL_MALLOC((size_t)plumeCount * sizeof(MapCoLauPlacement));
            if (placements)
            {
                unsigned int cRng = 0x6a1f29u;
                Color baseTint = (style.coLauPlumeTint.a > 0) ? style.coLauPlumeTint : (Color){222, 218, 204, 255};
                static const Color kReedPalette[4] = {
                    {224, 202, 158, 255}, // Warm Golden-Straw Wheat
                    {206, 194, 170, 255}, // Dusty Taupe / Buff Reed
                    {232, 222, 198, 255}, // Soft Champagne Ivory
                    {222, 226, 218, 255}, // Sunlit Silver-Mist
                };
                int idx = 0;
                for (int p = 0; p < srcCount && idx < plumeCount; p++)
                {
                    const MapMeadowPlacement *mp = &srcPlacements[p];
                    float r = Nature_Random01(&cRng);
                    if (r > density && (srcCount - p) > (plumeCount - idx))
                        continue;

                    // Meso-cluster (~2.4m cell) correlated palette + subtle per-stem variation
                    // so stems within a tussock harmonize while neighboring stands vary naturally.
                    const float fx = floorf(mp->position.x * 0.42f);
                    const float fz = floorf(mp->position.z * 0.42f);
                    if (!(fx >= INT_MIN && (double)fx <= INT_MAX &&
                          fz >= INT_MIN && (double)fz <= INT_MAX && isfinite(mp->position.y))) continue;
                    const int cx = (int)fx, cz = (int)fz;
                    const float mesoVal = Nature_Hash01((unsigned int)((cx * 73856093u) ^ (cz * 19349663u) ^ 0x91E10DA5u));
                    const float microJitter = (Nature_Random01(&cRng) - 0.5f) * 0.22f;
                    const float palPos = fminf(0.999f, fmaxf(0.0f, mesoVal + microJitter));
                    Color palCol = kReedPalette[(int)(palPos * 4.0f)];
                    Color tint = ColorLerp(baseTint, palCol, 0.78f);

                    // Respect authored 3-level Macro/Meso/Micro stem stature (young shoots 0.85m .. proud cores 1.95m)
                    float h = (mp->height >= 0.75f)
                        ? fminf(2.05f, mp->height * (0.94f + 0.14f * Nature_Random01(&cRng)))
                        : (1.12f + 0.72f * Nature_Random01(&cRng));
                    float stature01 = fminf(1.0f, fmaxf(0.0f, (h - 0.82f) / 1.12f));
                    float sc = (0.72f + 0.52f * stature01) * (0.88f + 0.24f * (mp->radius / 0.28f));
                    sc = fminf(1.36f, fmaxf(0.68f, sc));

                    placements[idx++] = (MapCoLauPlacement){
                        .position = mp->position,
                        .height = h,
                        .scale = sc,
                        .rotationDeg = mp->rotationDeg,
                        .phase = mp->phase,
                        .tint = tint,
                    };
                }
                flora.coLauField = MapProp_CreateCoLauField(placements, idx);
                flora.coLauCount = flora.coLauField.ready ? idx : 0;
                RL_FREE(placements);
            }
        }
    }

    // 4. Clustered Wildflower Fields: 100% Procedural 3D Petals + Unified Shared Atlas
    int totalFlowers = 0;
    bool validFlowerCounts = clusters && clusterCount > 0;
    if (validFlowerCounts)
    {
        for (int i = 0; i < clusterCount; ++i)
        {
            const int n = clusters[i].flowerCount;
            if (n > INT_MAX - totalFlowers) { validFlowerCounts = false; break; }
            if (n > 0) totalFlowers += n;
        }
    }
    MapFlowerPlacement *combined = NULL;
    MapFloraFlowerCluster *fields = NULL;
    const int authored = totalFlowers;
    if (validFlowerCounts || clusterCount == 0)
    {
        const int added = Flora_AppendWildflowers(grassPlacements, flora.valleyGrassCount, style.wildflowers,
                                                   authored, clusterCount, flowerPlacements, clusters,
                                                   &combined, &fields);
        if (added > 0)
        {
            for (int i = 0; i < added; ++i) totalFlowers += fields[clusterCount + i].flowerCount;
            flowerPlacements = combined;
            clusters = fields;
            clusterCount += added;
            validFlowerCounts = true;
        }
    }
    if (flowerPlacements && validFlowerCounts && totalFlowers > 0 &&
        (size_t)clusterCount <= SIZE_MAX / sizeof(MapFlowerField))
    {
        flora.flowerFields = (MapFlowerField *)RL_MALLOC((size_t)clusterCount * sizeof(MapFlowerField));
        if (flora.flowerFields)
        {
            flora.flowerClusterCount = clusterCount;
            const char *envFlowerParametric = getenv("WUXING_FLOWER_PARAMETRIC");
            bool useSharedAtlas = (GfxQuality_Get() >= GFX_MED) &&
                                  !(envFlowerParametric && (strcmp(envFlowerParametric, "0") == 0 || strcmp(envFlowerParametric, "false") == 0)) &&
                                  FlowerParametric_Init();
            Texture2D sharedAtlas = {0};
            if (useSharedAtlas && totalFlowers > 0)
            {
                sharedAtlas = FlowerParametric_CreateSharedAtlas(flowerPlacements, totalFlowers);
                if (sharedAtlas.id == 0)
                    useSharedAtlas = false;
            }

            bool assignedOwner = false;
            int placementOffset = 0;
            for (int i = 0; i < clusterCount; i++)
            {
                const MapFloraFlowerCluster *cl = &clusters[i];
                int count = cl->flowerCount;
                if (count <= 0)
                {
                    flora.flowerFields[i] = (MapFlowerField){0};
                    continue;
                }

                if (useSharedAtlas)
                {
                    Vector3 boundsMin = {1e9f, 1e9f, 1e9f};
                    Vector3 boundsMax = {-1e9f, -1e9f, -1e9f};
                    for (int k = 0; k < count; k++)
                    {
                        const MapFlowerPlacement *fl = &flowerPlacements[placementOffset + k];
                        const float ext = Nature_FlowerExtent(fl);
                        boundsMin.x = fminf(boundsMin.x, fl->position.x - ext);
                        boundsMin.y = fminf(boundsMin.y, fl->position.y);
                        boundsMin.z = fminf(boundsMin.z, fl->position.z - ext);
                        boundsMax.x = fmaxf(boundsMax.x, fl->position.x + ext);
                        boundsMax.y = fmaxf(boundsMax.y, fl->position.y + fl->height + ext);
                        boundsMax.z = fmaxf(boundsMax.z, fl->position.z + ext);
                    }
                    MapFlowerField fld = {0};
                    fld.instanceTexture = sharedAtlas;
                    fld.instanceCount = count;
                    fld.instanceOffset = placementOffset;
                    fld.ownsInstanceTexture = !assignedOwner;
                    assignedOwner = true;
                    fld.parametric = true;
                    fld.farReady = true;
                    fld.boundsCenter = Vector3Scale(Vector3Add(boundsMin, boundsMax), 0.5f);
                    fld.boundsRadius = Vector3Distance(boundsMin, boundsMax) * 0.5f;
                    if (!Nature_UseLegacyCasterPath())
                        fld.shadowBoundsReady = FlowerParametric_BuildCasterBounds(
                            &flowerPlacements[placementOffset], count, &fld.shadowBounds);
                    fld.ready = true;
                    flora.flowerFields[i] = fld;
                }
                else
                {
                    Color stemColor = (Color){54, 86, 36, 255};
                    Color centerColor = (cl->discalCenterColor.a > 0) ? cl->discalCenterColor
                                                                      : (Color){248, 196, 38, 255};

                    flora.flowerFields[i] = MapProp_CreateFlowerField(
                        &flowerPlacements[placementOffset], count,
                        stemColor, centerColor,
                        NULL, 0.0f, 1, 1);
                }

                // High-fidelity LOD: near 3D stems+petals out to 18m from camera (stems <0.4px beyond),
                // transitioning seamlessly to area-compensated far blooms out to 76m.
                MapProp_SetFlowerFieldLod(&flora.flowerFields[i], 18.0f, 14.0f);
                MapProp_SetFlowerFieldDrawDistance(&flora.flowerFields[i], 76.0f);
                placementOffset += count;
            }
        }
    }

    RL_FREE(combined);
    RL_FREE(fields);
    TraceLog(LOG_INFO, "MAP_FLORA: grass=%d reeds=%d authored=%d wild=%d fields=%d",
             flora.valleyGrassCount, flora.reedCount, authored, totalFlowers - authored, flora.flowerClusterCount);

    // 5. Biome Small Shrubs & Xerophytic Scrub
    if (style.shrubPlacements && style.shrubCount > 0)
    {
        flora.shrubs = MapProp_CreateShrubSystem(
            style.shrubPlacements, style.shrubCount,
            NULL, (Vector3){0},
            (style.shrubDrawDistance > 10.0f) ? style.shrubDrawDistance : 95.0f);
        flora.shrubCount = flora.shrubs.ready ? style.shrubCount : 0;
    }

    flora.time = 0.0f;
    flora.ready = (flora.valleyMeadow.ready || flora.reedMeadow.ready ||
                   flora.pampasMeadow.ready || flora.coLauField.ready ||
                   flora.flowerClusterCount > 0 || flora.shrubs.ready);
    return flora;
}

unsigned int MapProp_GetFloraDevLayers(const MapFloraSystem *flora)
{
    if (!flora || !flora->ready) return 0;
    unsigned int layers = 0;
    if (flora->valleyMeadow.ready) layers |= MAP_DEV_LAYER_GRASS;
    if (flora->reedMeadow.ready || flora->pampasMeadow.ready || flora->coLauField.ready)
        layers |= MAP_DEV_LAYER_REEDS;
    if (flora->flowerClusterCount > 0 && flora->flowerFields) layers |= MAP_DEV_LAYER_FLOWERS;
    if (flora->shrubs.ready) layers |= MAP_DEV_LAYER_SHRUBS;
    return layers;
}

void MapProp_UpdateFloraSystem(MapFloraSystem *flora, Vector3 cameraTarget, float dt)
{
    if (!flora || !flora->ready || !isfinite(dt) || dt < 0.0f)
        return;
    if (!isfinite(flora->time)) flora->time = 0.0f;
    const float period = 62831.853f;
    flora->time += dt;
    if (flora->time >= period)
        flora->time = fmodf(flora->time, period);

    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    if (!(hidden & MAP_DEV_LAYER_GRASS) && flora->valleyGrassCount > 0 && flora->valleyMeadow.parametric)
    {
        MapProp_PrepareMeadow(&flora->valleyMeadow, (Vector3){0});
    }
    if (!(hidden & MAP_DEV_LAYER_REEDS) && flora->reedCount > 0 && flora->reedMeadow.parametric)
    {
        MapProp_PrepareMeadow(&flora->reedMeadow, (Vector3){0});
    }
    if (!(hidden & MAP_DEV_LAYER_REEDS) && flora->pampasCount > 0 && flora->pampasMeadow.parametric)
    {
        MapProp_PrepareMeadow(&flora->pampasMeadow, (Vector3){0});
    }
    if (!(hidden & MAP_DEV_LAYER_SHRUBS) && flora->shrubs.ready)
    {
        MapProp_PrepareShrubSystem(&flora->shrubs, (Vector3){0});
    }

    // Only run default interaction pass if the map hasn't already opened a custom interaction frame
    if (!s_natureInteractionOpen)
    {
        MapProp_BeginNatureInteraction(cameraTarget, dt);
        MapProp_AddNatureWindVorticles(flora->time);
        MapProp_EndNatureInteraction();
    }
}

void MapProp_DrawFloraSystemWithSkipMask(MapFloraSystem *flora, unsigned int skipMask)
{
    if (!flora || !flora->ready)
        return;

    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    if (!(skipMask & MAP_SKIP_MEADOW))
    {
        if (!(hidden & MAP_DEV_LAYER_GRASS) && flora->valleyGrassCount > 0)
            MapProp_DrawMeadow(&flora->valleyMeadow, (Vector3){0}, flora->time,
                               flora->windDirection, flora->windStrength);
        // Keep windStrength <= 0.12f so reeds use the fast 32x32 GPU wind cache
        if (!(hidden & MAP_DEV_LAYER_REEDS) && flora->reedCount > 0)
            MapProp_DrawMeadow(&flora->reedMeadow, (Vector3){0}, flora->time,
                               flora->windDirection, 0.095f);
        if (!(hidden & MAP_DEV_LAYER_REEDS) && flora->pampasCount > 0)
            MapProp_DrawMeadow(&flora->pampasMeadow, (Vector3){0}, flora->time,
                               flora->windDirection, 0.088f);
    }
    MapProfile_Mark("map_meadow");
    if (!(hidden & MAP_DEV_LAYER_REEDS) && flora->coLauCount > 0 && flora->coLauField.ready)
    {
        MapProp_DrawCoLauField(&flora->coLauField, (Vector3){0}, flora->time,
                               flora->windDirection, flora->windStrength);
    }
    MapProfile_Mark("map_reeds");
    if (!(hidden & MAP_DEV_LAYER_FLOWERS) && flora->flowerClusterCount > 0 && flora->flowerFields)
    {
        MapProp_DrawFlowerFieldBatch(flora->flowerFields, flora->flowerClusterCount,
                                     (Vector3){0}, flora->time, flora->windDirection, 0.075f);
    }
    MapProfile_Mark("map_flowers");
    if (!(hidden & MAP_DEV_LAYER_SHRUBS) && flora->shrubs.ready)
    {
        MapProp_DrawShrubSystem(&flora->shrubs, (Vector3){0}, flora->time,
                                flora->windDirection, flora->windStrength);
    }
    MapProfile_Mark("map_shrubs");
}

void MapProp_DrawFloraSystem(MapFloraSystem *flora)
{
    MapProp_DrawFloraSystemWithSkipMask(flora, 0);
}

void MapProp_DrawFloraShadowCasters(MapFloraSystem *flora)
{
    if (!flora || !flora->ready)
        return;

    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    Vector3 offset = {0};
    if (Nature_ShadowCasterTypeEnabled(false))
    {
        if (!(hidden & MAP_DEV_LAYER_GRASS) && flora->valleyGrassCount > 0)
        {
            MapProp_DrawMeadowShadowCasters(&flora->valleyMeadow, offset, flora->time,
                                            flora->windDirection, flora->windStrength);
        }
        if (!(hidden & MAP_DEV_LAYER_REEDS) && flora->reedCount > 0)
        {
            MapProp_DrawMeadowShadowCasters(&flora->reedMeadow, offset, flora->time,
                                            flora->windDirection, 0.095f);
        }
        if (!(hidden & MAP_DEV_LAYER_REEDS) && flora->pampasCount > 0)
        {
            MapProp_DrawMeadowShadowCasters(&flora->pampasMeadow, offset, flora->time,
                                            flora->windDirection, 0.088f);
        }
    }
    if (Nature_ShadowCasterTypeEnabled(true))
    {
        if (!(hidden & MAP_DEV_LAYER_REEDS) && flora->coLauCount > 0 && flora->coLauField.ready)
        {
            MapProp_DrawCoLauFieldShadowCaster(
                &flora->coLauField, offset, flora->time, flora->windDirection, flora->windStrength);
        }
        if (!(hidden & MAP_DEV_LAYER_SHRUBS) && flora->shrubs.ready)
        {
            MapProp_DrawShrubShadowCasters(
                &flora->shrubs, offset, flora->time, flora->windDirection, flora->windStrength);
        }
        // Sub-pixel flower petals are rejected by the 0.38m foliage shadow bias and
        // invisible against 2-3cm shadow texels; skip flower-field caster draws.
    }
}

void MapProp_UnloadFloraSystem(MapFloraSystem *flora)
{
    if (!flora)
        return;

    if (flora->flowerFields)
    {
        for (int i = 0; i < flora->flowerClusterCount; i++)
        {
            if (flora->flowerFields[i].ready)
            {
                MapProp_UnloadFlowerField(&flora->flowerFields[i]);
            }
        }
        RL_FREE(flora->flowerFields);
        flora->flowerFields = NULL;
    }
    flora->flowerClusterCount = 0;

    if (flora->coLauCount > 0 && flora->coLauField.ready)
    {
        MapProp_UnloadCoLauField(&flora->coLauField);
        flora->coLauCount = 0;
    }

    if (flora->pampasCount > 0)
    {
        MapProp_UnloadMeadow(&flora->pampasMeadow);
        flora->pampasCount = 0;
    }
    if (flora->reedCount > 0)
    {
        MapProp_UnloadMeadow(&flora->reedMeadow);
        flora->reedCount = 0;
    }
    if (flora->shrubs.ready)
    {
        MapProp_UnloadShrubSystem(&flora->shrubs);
        flora->shrubCount = 0;
    }
    if (flora->valleyGrassCount > 0)
    {
        MapProp_UnloadMeadow(&flora->valleyMeadow);
        flora->valleyGrassCount = 0;
    }
    Flora_DestroyGrassEdit(flora->grassEdit);
    memset(flora, 0, sizeof(*flora));
}

float MapFlora_EvaluateSignedShore(const unsigned char *shoreField, int w, int h,
                                   float mapWidth, float mapDepth, float x, float z)
{
    if (!shoreField || w <= 1 || h <= 1 || mapWidth <= 0.0f || mapDepth <= 0.0f ||
        !isfinite(x) || !isfinite(z))
        return 2.4f;
    float u = x * (1.0f / mapWidth);
    float v = z * (1.0f / mapDepth);
    u = (u > 0.0f) ? ((u < 1.0f) ? u : 1.0f) : 0.0f;
    v = (v > 0.0f) ? ((v < 1.0f) ? v : 1.0f) : 0.0f;
    const float fx = u * (float)(w - 1);
    const float fy = v * (float)(h - 1);
    const int x0 = (int)fx;
    const int y0 = (int)fy;
    const int x1 = (x0 + 1 < w) ? (x0 + 1) : x0;
    const int y1 = (y0 + 1 < h) ? (y0 + 1) : y0;
    const float tx = fx - (float)x0;
    const float ty = fy - (float)y0;
    const float s00 = (float)shoreField[(size_t)y0 * (size_t)w + (size_t)x0];
    const float s10 = (float)shoreField[(size_t)y0 * (size_t)w + (size_t)x1];
    const float s01 = (float)shoreField[(size_t)y1 * (size_t)w + (size_t)x0];
    const float s11 = (float)shoreField[(size_t)y1 * (size_t)w + (size_t)x1];
    const float s0 = s00 + (s10 - s00) * tx;
    const float s1 = s01 + (s11 - s01) * tx;
    const float encShore = (s0 + (s1 - s0) * ty) * (1.0f / 255.0f);
    return encShore * 5.5f - 3.1f;
}

float MapFlora_EvaluateBankFade(float x, float z, float signedShore)
{
    if (signedShore >= 1.02f) return 1.0f;
    if (signedShore <= -0.82f) return 0.0f;
    const float bankNoiseMacro = sinf(x * 0.28f + z * 0.22f) * 0.28f + cosf(z * 0.48f - x * 0.36f) * 0.18f;
    const float bankNoiseMed = sinf(x * 1.15f - z * 0.88f) * 0.12f + cosf(z * 1.55f + x * 1.25f) * 0.08f;
    const float bankNoiseMicro = sinf(x * 3.40f + z * 2.80f) * 0.05f + cosf(z * 4.60f - x * 3.80f) * 0.03f;
    const float rosetteGrain = sinf(x * 9.2f + z * 6.8f) * cosf(z * 8.4f - x * 10.1f);
    const float rosetteJut = sinf(x * 1.85f + 1.2f) * cosf(z * 1.75f - 0.8f);
    const float bankThreshold = -0.02f - rosetteJut * 0.03f + rosetteGrain * 0.015f;
    const float varShore = signedShore + bankNoiseMacro + bankNoiseMed + bankNoiseMicro;
    if (varShore < bankThreshold) return 0.0f;
    return MapMath_SmoothStep01(bankThreshold, bankThreshold + 0.24f, varShore);
}

void MapFlora_ApplyTreeCanopyDensity(MapMeadowPlacement *placements, int *ioCount,
                                     unsigned int **outSeeds,
                                     const MapTreePlacement *trees, int treeCount,
                                     unsigned int seedOffset)
{
    if (!placements || !ioCount || *ioCount <= 0 || !trees || treeCount <= 0)
        return;
    const int count = *ioCount;
    unsigned int *seeds = (unsigned int *)MemAlloc((unsigned int)count * sizeof(*seeds));
    if (!seeds) return;

    int retained = 0;
    for (int i = 0; i < count; ++i) {
        const MapMeadowPlacement p = placements[i];
        float cover = 1.0f;
        MapFlora_EvaluateTreeUnderstorey(p.position.x, p.position.z, trees, treeCount, &cover, NULL, NULL);
        unsigned int bits = (unsigned int)i + seedOffset;
        bits = (bits ^ (bits >> 16)) * 0x7feb352du;
        bits = (bits ^ (bits >> 15)) * 0x846ca68bu;
        bits ^= bits >> 16;
        const float rank = (float)(bits & 0x00ffffffu) * (1.0f / 16777216.0f);
        if (rank >= cover) continue;
        placements[retained] = p;
        seeds[retained++] = (unsigned int)i;
    }
    *ioCount = retained;
    if (outSeeds) {
        *outSeeds = seeds;
    } else {
        MemFree(seeds);
    }
}

static float MapFlora_RoadsideUnitHash(uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    return (float)(value & 0xffffffu) / 16777216.0f;
}

int MapProp_GenerateRoadsideGrass(const MapRoadsideGrassConfig *cfg,
                                  MapMeadowPlacement *outPlacements, int capacity)
{
    if (!cfg || !cfg->paths || cfg->pathCount <= 0 || !cfg->sampleSurface || !outPlacements || capacity <= 0)
        return 0;
    const float stepMeters = cfg->stepMeters > 0.1f ? cfg->stepMeters : 2.6f;
    const int lanes = cfg->lanes > 0 ? cfg->lanes : 8;
    const float edgeOffset = cfg->edgeOffset > 0.0f ? cfg->edgeOffset : 0.92f;
    const float laneStride = cfg->laneStride > 0.0f ? cfg->laneStride : 3.3f;
    const float laneJitter = cfg->laneJitter >= 0.0f ? cfg->laneJitter : 2.4f;
    const float minH = cfg->minHeight > 0.0f ? cfg->minHeight : 0.27f;
    const float maxH = cfg->maxHeight > minH ? cfg->maxHeight : minH + 0.26f;
    const float minR = cfg->minRadius > 0.0f ? cfg->minRadius : 0.20f;
    const float maxR = cfg->maxRadius > minR ? cfg->maxRadius : minR + 0.16f;
    const float minSlopeY = cfg->minSlopeY > 0.0f ? cfg->minSlopeY : 0.72f;
    const uint32_t baseSeed = cfg->seed ? cfg->seed : 5701u;

    int count = 0;
    for (int i = 0; i < cfg->pathCount && count < capacity; ++i) {
        const MapSurfacePathSegment *path = &cfg->paths[i];
        const Vector2 d = Vector2Subtract(path->b, path->a);
        const Vector2 normal = Vector2Normalize((Vector2){d.y, -d.x});
        const float stepCount = ceilf(Vector2Distance(path->a, path->b) / stepMeters);
        if (!(stepCount > 0.0f && (double)stepCount <= INT_MAX)) continue;
        const int steps = (int)stepCount;
        for (int j = 0; j < steps && count < capacity; ++j) {
            for (int lane = 0; lane < lanes && count < capacity; ++lane) {
                const uint32_t seed = baseSeed + (uint32_t)i * 25411u + (uint32_t)j * 101u + (uint32_t)lane * 13u;
                const float t = ((float)j + MapFlora_RoadsideUnitHash(seed + 501u)) / (float)steps;
                const Vector2 center = Vector2Lerp(path->a, path->b, t);
                const float stride = path->halfWidth + edgeOffset + laneStride * (float)(lane / 2)
                                   + laneJitter * MapFlora_RoadsideUnitHash(seed + 88u);
                const Vector2 at = Vector2Add(center, Vector2Scale(normal, ((lane & 1) ? -1.0f : 1.0f) * stride));
                if (cfg->isExcluded && cfg->isExcluded(at.x, at.y, path->halfWidth + 0.7f, cfg->ctx)) continue;

                const float patch = 0.57f + 0.25f * sinf(at.x * 0.15f + at.y * 0.26f)
                                             * cosf(at.x * 0.21f - at.y * 0.06f);
                if (MapFlora_RoadsideUnitHash(seed) > patch) continue;
                Vector3 ground = {0}, slope = {0, 1, 0};
                if (!cfg->sampleSurface(at.x, at.y, &ground, &slope, cfg->ctx)) continue;
                if (!(slope.y >= minSlopeY) || !isfinite(ground.x) ||
                    !isfinite(ground.y) || !isfinite(ground.z)) continue;
                if (cfg->isWater && cfg->isWater(at.x, at.y, cfg->ctx)) continue;

                const float height = Lerp(minH, maxH, MapFlora_RoadsideUnitHash(seed + 97u));
                const float radius = Lerp(minR, maxR, MapFlora_RoadsideUnitHash(seed + 311u));
                outPlacements[count++] = (MapMeadowPlacement){
                    ground,
                    radius,
                    height,
                    360.0f * MapFlora_RoadsideUnitHash(seed),
                    MapFlora_RoadsideUnitHash(seed + 137u),
                };
            }
        }
    }
    return count;
}
