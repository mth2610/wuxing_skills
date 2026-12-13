// Island terrain adapters. All placement scratch is released after mesh creation.
static float Flora_IslandClearance(float x, float z, void *ctx)
{
    const MapIslandFloraConfig *c = ctx;
    return MapDem_GetWaterInfo(c->dem, c->ground, x, z, NULL, NULL) ? 0.0f : 1.0f;
}

static float Flora_IslandMoisture(float x, float z, void *ctx)
{
    const MapIslandFloraConfig *c = ctx;
    const float shelter = c->shelterFn ? c->shelterFn(x, z, c->shelterCtx) : 0.0f;
    const float nurse = MapFlora_EvaluateShrubUnderstorey(x, z, c->style.shrubPlacements, c->style.shrubCount);
    return fminf(1.0f, c->fertility + shelter + 0.46f * nurse);
}

static float Flora_IslandDensity(float x, float z, void *ctx)
{
    const MapIslandFloraConfig *c = ctx;
    // Sheltered pockets share the same metre-scale patch field as lowland turf.
    // Leave open sand and ash between colonies.
    const float patch = MapFlora_MeadowPatch(x, z);
    float shelter = c->shelterFn ? c->shelterFn(x, z, c->shelterCtx) : 0.0f;
    if (shelter < 0.0f) return 0.0f;
    if (patch < 0.25f && !c->shelterFn) return 0.0f;
    Vector3 pos, normal;
    if (!MapProp_SampleGroundSurface(c->ground, c->dem->mapCenter, x, z, &pos, &normal) ||
        normal.y < c->minNormalY || pos.y < c->minGroundY ||
        MapDem_GetWaterInfo(c->dem, c->ground, x, z, NULL, NULL))
        return 0.0f;
    if (c->shoreHabitatRadius > 0.0f && normal.y >= 0.94f &&
        !Flora_WaterNearby(c->dem, c->ground, x, z, c->shoreHabitatRadius))
        return 0.0f;
    const Color splat = MapDem_SampleSplat(c->dem, x, z);
    if (splat.b > 110) return 0.0f;
    const float rock = MapProp_EvaluateRockSuppression(x, z, c->shrubs.rocks, c->shrubs.rockCount);
    if (rock <= 0.0f) return 0.0f;
    const float nurse = MapFlora_EvaluateShrubUnderstorey(x, z, c->style.shrubPlacements, c->style.shrubCount);
    const float colony = MapMath_SmoothStep01(0.25f, 0.80f, patch);
    const float cover = MapFlora_MeadowCover(x, z, c->fertility);
    return rock * fminf(1.0f, cover * colony + shelter + nurse * 0.55f);
}

static bool Flora_IslandFlowerExcluded(float x, float z, void *ctx)
{
    const MapIslandFloraConfig *c = ctx;
    Vector3 pos, normal;
    return !MapProp_SampleGroundSurface(c->ground, c->dem->mapCenter, x, z, &pos, &normal) ||
           normal.y < c->flowerMinNormalY || pos.y < c->flowerMinY;
}

MapFloraSystem MapFlora_CreateIsland(MapIslandFloraConfig c)
{
    if (!c.dem || !c.dem->ready || !c.ground || !c.ground->ready ||
        c.shrubs.maxCount < 0 || (size_t)c.shrubs.maxCount > SIZE_MAX / sizeof(MapShrubPlacement))
        return (MapFloraSystem){0};

    const bool large = c.scaleXZ > 1.5f;
    const float margin = c.margin * c.scaleXZ;
    MapShrubDistributionConfig *shrubs = &c.shrubs;
    shrubs->minBounds = (Vector2){margin, margin};
    shrubs->maxBounds = (Vector2){c.dem->mapWidth - margin, c.dem->mapDepth - margin};
    shrubs->sampleWaterClearance = Flora_IslandClearance;
    shrubs->ctx = &c;
    shrubs->useStratifiedGrid = large;
    shrubs->focalPoints[0] = c.focus;
    shrubs->focalPoints[1] = c.waterCenter;
    shrubs->focalCount = large ? 2 : 0;
    shrubs->focalCoreRadius = 65.0f;

    // Seven blades per tuft fit the canonical 256 x 8192 parameter atlas.
    enum { MAX_TUFTS = 285000, MAX_REEDS = 360 };
    MapMeadowPlacement *grass = RL_MALLOC(MAX_TUFTS * sizeof(*grass));
    MapMeadowPlacement *reeds = c.reeds.bankProbe > 0.0f ? RL_MALLOC(MAX_REEDS * sizeof(*reeds)) : NULL;
    MapShrubPlacement *plants = RL_MALLOC((size_t)shrubs->maxCount * sizeof(*plants));
    c.style.shrubPlacements = plants;
    c.style.shrubCount = plants ? MapFlora_GenerateShrubPlacements(
        plants, c.ground, c.dem->mapCenter, *shrubs) : 0;
    MapFlora_BeginShrubInfluenceIndex(plants, c.style.shrubCount);
    const int count = MapFlora_GenerateMeadowPlacements(grass, MAX_TUFTS, c.ground, c.dem->mapCenter,
        (MapFloraMeadowConfig){
            .minBounds = shrubs->minBounds, .maxBounds = shrubs->maxBounds,
            .seed = c.seed, .densityFn = Flora_IslandDensity, .densityUserData = &c,
            .moistureFn = Flora_IslandMoisture, .ecology = c.style.groundEcology,
            .focalPoints = {c.focus, c.waterCenter}, .focalCount = shrubs->focalCount,
            .focalCoreRadius = 68.0f, .focalOuterRadius = 210.0f, .focalOuterFloor = 0.14f,
        });
    MapFlora_EndShrubInfluenceIndex();

    c.reeds.dem = c.dem;
    c.reeds.bankCenter = c.waterCenter;
    c.reeds.minSlopeNormalY = 0.72f;
    c.reeds.minRadius = 0.24f;
    c.reeds.maxRadius = 0.30f;
    c.reeds.maxHeight = c.reeds.minHeight + 0.34f;
    int reedCount = reeds ? MapFlora_GenerateReedPlacements(
        reeds, MAX_REEDS, c.ground, c.dem->mapCenter, c.reeds) : 0;
    c.style.wildflowers.exclude = Flora_IslandFlowerExcluded;
    c.style.wildflowers.ctx = &c;
    MapFloraSystem result = MapProp_CreateFloraSystem(grass, count, reeds, reedCount, NULL, NULL, 0, c.style);
    RL_FREE(grass);
    RL_FREE(reeds);
    RL_FREE(plants);
    return result;
}
