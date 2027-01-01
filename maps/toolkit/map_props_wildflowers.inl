// Wildflowers share real roots with the meadow. Seed by position so culling,
// reservoir order and camera motion never move a colony.
typedef struct
{
    int tileX, tileZ, index;
    unsigned int seed;
    int species;
} FloraBloomRoot;

static int Flora_CompareBloomRoots(const void *lhs, const void *rhs)
{
    const FloraBloomRoot *a = lhs, *b = rhs;
    if (a->tileZ != b->tileZ) return a->tileZ < b->tileZ ? -1 : 1;
    if (a->tileX != b->tileX) return a->tileX < b->tileX ? -1 : 1;
    if (a->seed != b->seed) return a->seed < b->seed ? -1 : 1;
    return (a->index > b->index) - (a->index < b->index);
}

static int Flora_CollectBloomRoots(FloraBloomRoot *roots, const MapMeadowPlacement *grass,
                                   int count, MapWildflowerMix mix)
{
    int n = 0;
    const int override = MapProp_GetFlowerSpeciesOverride();
    for (int i = 0; i < count; ++i)
    {
        const MapMeadowPlacement *g = &grass[i];
        const float x = g->position.x, z = g->position.z;
        const float minGrassH = (g->tier == MAP_GRASS_TIER_SHORT) ? 0.08f : 0.13f;
        if (!(g->height > minGrassH) || !isfinite(g->height) || !isfinite(g->position.y) ||
            !(fabsf(x) < 1.0e7f) || !(fabsf(z) < 1.0e7f)) continue;
        const unsigned int seed = Nature_HashU32(mix.seed ^ ((uint32_t)(int)(x * 97.0f) * 0x8da6b343u)
                                                          ^ ((uint32_t)(int)(z * 97.0f) * 0xd8163841u));
        const float roll = Nature_Hash01(seed);
        if (roll > 0.32f) continue;
        if (g->tier == MAP_GRASS_TIER_TALL && roll > 0.11f) continue;

        // A warped field produces dense cores and loose satellites. The
        // broader species field keeps neighbouring blossoms related.
        const float patch = MapFlora_MeadowPatch(z * 1.16f + 13.5f, x * 1.08f - 8.1f);
        const float core = MapMath_SmoothStep01(0.65f, 0.99f, patch);
        if (roll > 0.003f + 0.31f * core * core) continue;
        if (mix.exclude && mix.exclude(x, z, mix.ctx)) continue;
        const float region = MapFlora_MeadowPatch(x * 0.36f - 3.0f, z * 0.39f + 4.3f);
        int slot = (int)(region * 3.999f);
        if (Nature_Hash01(seed ^ 0x14a1u) < 0.12f) slot = (slot + 1) & 3;
        const int species = override >= 0 ? override : mix.species[slot];
        if (species < 0 || species > MAP_FLOWER_SPECIES_KIM_NGAN) continue;
        roots[n++] = (FloraBloomRoot){(int)floorf(x / 14.0f), (int)floorf(z / 14.0f), i, seed, species};
    }
    return n;
}

// Append to authored beds without mutating caller-owned buffers. Group by
// terrain tile for frustum and shadow culling, independent of flower colour.
static int Flora_AppendWildflowers(const MapMeadowPlacement *grass, int count, MapWildflowerMix mix,
                                   int authored, int beds, const MapFlowerPlacement *flowers,
                                   const MapFloraFlowerCluster *clusters,
                                   MapFlowerPlacement **outFlowers, MapFloraFlowerCluster **outClusters)
{
    if (!mix.seed || !grass || count <= 0 || (size_t)count > SIZE_MAX / sizeof(FloraBloomRoot) ||
        beds < 0 || authored < 0 || (authored && !flowers) || (beds && !clusters))
        return 0;
    FloraBloomRoot *roots = RL_MALLOC((size_t)count * sizeof(*roots));
    if (!roots) return 0;
    const int n = Flora_CollectBloomRoots(roots, grass, count, mix);
    if (!n || n > INT_MAX - authored || n > INT_MAX - beds ||
        (size_t)(authored + n) > SIZE_MAX / sizeof(MapFlowerPlacement) ||
        (size_t)(beds + n) > SIZE_MAX / sizeof(MapFloraFlowerCluster))
    {
        RL_FREE(roots);
        return 0;
    }
    qsort(roots, n, sizeof(*roots), Flora_CompareBloomRoots);
    // Allocate one descriptor per tile group, not one per blossom.
    enum { MAX_FLOWERS_PER_GROUP = 128 };
    int groupCount = 0, inGroup = 0;
    for (int i = 0; i < n; ++i)
    {
        if (!i || roots[i - 1].tileX != roots[i].tileX || roots[i - 1].tileZ != roots[i].tileZ ||
            inGroup >= MAX_FLOWERS_PER_GROUP)
        {
            ++groupCount;
            inGroup = 0;
        }
        ++inGroup;
    }
    MapFlowerPlacement *all = RL_MALLOC((size_t)(authored + n) * sizeof(*all));
    MapFloraFlowerCluster *fields = RL_MALLOC((size_t)(beds + groupCount) * sizeof(*fields));
    if (!all || !fields)
    {
        RL_FREE(all);
        RL_FREE(fields);
        RL_FREE(roots);
        return 0;
    }
    if (authored) memcpy(all, flowers, (size_t)authored * sizeof(*all));
    if (beds) memcpy(fields, clusters, (size_t)beds * sizeof(*fields));
    int groups = 0;
    for (int i = 0; i < n; ++i)
    {
        const FloraBloomRoot r = roots[i];
        const MapMeadowPlacement *g = &grass[r.index];
        if (!i || roots[i - 1].tileX != r.tileX || roots[i - 1].tileZ != r.tileZ ||
            fields[beds + groups - 1].flowerCount >= MAX_FLOWERS_PER_GROUP)
            fields[beds + groups++] = (MapFloraFlowerCluster){.center = g->position, .primarySpecies = r.species};
        fields[beds + groups - 1].flowerCount++;
        unsigned int rng = r.seed;
        MapFlowerPlacement *f = &all[authored + i];
        *f = (MapFlowerPlacement){
            .position = g->position,
            .rotationDeg = 360.0f * Nature_Random01(&rng),
            .phase = Nature_Random01(&rng),
        };
        Flora_ShapeFlower(f, r.species, 1.0f, &rng);
        if (r.species != MAP_FLOWER_SPECIES_CO_LAU)
        {
            // Heads clear this patch's moving canopy without a level row of stems.
            const float minFlowerH = (g->tier == MAP_GRASS_TIER_SHORT) ? 0.24f : 0.36f;
            const float height = 0.91f * g->height + 0.12f + 0.19f * f->phase;
            f->height = fminf(1.32f, fmaxf(minFlowerH, height));
            f->bloomRadius *= 0.73f + 0.20f * f->phase;
        }
    }
    RL_FREE(roots);
    *outFlowers = all;
    *outClusters = fields;
    return groups;
}
