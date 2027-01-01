// Unified Parameter-Driven World Foundation Runtime
// Included into map_props.c — not a standalone compilation unit.

#include "maps/toolkit/map_world.h"

static MapWorldRuntime *s_activeMotionWorld = NULL;

static int MapWorld_ActiveMotionObstacleQuery(Vector3 center, float radiusM,
                                              MotionObstacle *out, int capacity)
{
    if (!s_activeMotionWorld || !s_activeMotionWorld->ready)
        return 0;
    return MapProp_CollectRockMotionObstacles(&s_activeMotionWorld->rocks, center, radiusM, out, capacity);
}

static float MapWorld_CoastalBed(float x, float z, void *ctx)
{
    const MapWorldRuntime *w = (const MapWorldRuntime *)ctx;
    if (!w) return -20.0f;
    if (x < 0.0f || z < 0.0f || x > w->mapWidth || z > w->mapDepth)
        return -w->cliffDepth - 4.0f;
    return MapProp_SampleGroundHeight(&w->ground, w->mapCenter, x, z);
}

static float MapWorld_CoastalSurface(float x, float z, void *ctx)
{
    (void)x;
    (void)z;
    const MapWorldRuntime *w = (const MapWorldRuntime *)ctx;
    return (w && w->config) ? (w->config->seaY * w->scaleY) : -1.25f;
}

static float MapWorld_InteriorWaterBed(float x, float z, void *ctx)
{
    const MapWorldRuntime *w = (const MapWorldRuntime *)ctx;
    return w ? MapProp_SampleGroundHeight(&w->ground, w->mapCenter, x, z) : 0.0f;
}

static float MapWorld_InteriorWaterSurface(float x, float z, void *ctx)
{
    const MapWorldRuntime *w = (const MapWorldRuntime *)ctx;
    if (!w) return -1e9f;
    const float surfaceY = MapDem_SampleWaterHeight(&w->dem, x, z);
    return (surfaceY <= -w->dem.cliffDepth + 0.05f) ? -1e9f : surfaceY;
}

static void MapWorld_DrawShadowCasters(Shader depthShader, void *userData)
{
    MapWorldRuntime *w = (MapWorldRuntime *)userData;
    if (!w || !w->ready) return;
    MapDemShadowCasterCtx ctx = {
        .flora = &w->flora,
        .rocks = &w->rocks,
        .ores = w->ores.ready ? &w->ores : NULL,
        .trees = w->trees.ready ? &w->trees : NULL,
        .skipMask = w->skipMask,
        .hiddenLayers = MapManager_GetDevHiddenLayers(),
    };
    MapDem_DefaultShadowCasterCallback(depthShader, &ctx);
}

static void MapWorld_RegisterDevLayers(const MapWorldRuntime *w)
{
    unsigned int layers = MapProp_GetFloraDevLayers(&w->flora) | MAP_DEV_LAYER_SHADOWS | MAP_DEV_LAYER_FOG;
    if (w->ground.ready || w->cliff.ready) layers |= MAP_DEV_LAYER_TERRAIN;
    if (w->rocks.ready || w->ores.ready) layers |= MAP_DEV_LAYER_ROCKS;
    if (w->debris.ready) layers |= MAP_DEV_LAYER_DEBRIS;
    if (w->trees.ready) layers |= MAP_DEV_LAYER_TREES;
    if (w->terrainWater.ready || w->coastalSea.ready || w->terrainLava.ready || w->terrainIce.ready)
        layers |= MAP_DEV_LAYER_WATER;
    if (w->sky.ready) layers |= MAP_DEV_LAYER_SKY;
    if (w->cloudSea.ready) layers |= MAP_DEV_LAYER_CLOUDS;
    MapManager_SetDevLandscapeLayers(layers);
}

static void MapWorld_CaptureStaticShadows(MapWorldRuntime *w)
{
    if (!w || !w->config) return;
    const float rMoba = (w->config->staticShadowRadiusMoba > 1.0f) ? w->config->staticShadowRadiusMoba : 110.0f;
    const float rOw = (w->config->staticShadowRadiusOw > 1.0f) ? w->config->staticShadowRadiusOw : 140.0f;
    const float staticRadius = (w->scaleXZ > 1.5f) ? rOw : rMoba;
    const Vector3 center = (w->scaleXZ > 1.5f) ? w->staticShadowCenter : w->mapCenter;
    MapDem_CaptureStaticShadowsEx(&w->rocks, w->ores.ready ? &w->ores : NULL,
                                  center, staticRadius, w->skipMask);
}

static void MapWorld_UpdateWaterObstacles(MapWorldRuntime *w, Vector3 focusPos)
{
    if (!w || !w->terrainWater.ready || !w->rocks.ready || !w->rocks.items)
        return;
    Vector4 registered[MAX_WATER_OBSTACLES];
    int regCount = 0;
    for (int i = 0; i < w->rocks.count && regCount < MAX_WATER_OBSTACLES; ++i) {
        const MapRockItem *rock = &w->rocks.items[i];
        if (rock->radiusScale < 0.35f) continue;
        const float dx = rock->position.x - focusPos.x;
        const float dz = rock->position.z - focusPos.z;
        if (dx * dx + dz * dz > (48.0f * 48.0f)) continue;

        bool tooClose = false;
        for (int r = 0; r < regCount; ++r) {
            const float sepX = rock->position.x - registered[r].x;
            const float sepZ = rock->position.z - registered[r].y;
            if (sepX * sepX + sepZ * sepZ < (1.2f * 1.2f)) {
                tooClose = true;
                break;
            }
        }
        if (tooClose) continue;

        float surfaceY = 0.0f, waterDepth = 0.0f;
        if (MapDem_GetWaterInfo(&w->dem, &w->ground, rock->position.x, rock->position.z, &surfaceY, &waterDepth) &&
            waterDepth > 0.02f) {
            registered[regCount++] = (Vector4){
                rock->position.x, rock->position.z,
                rock->radiusScale * 0.95f, 0.70f
            };
        }
    }
    MapProp_SetWaterObstacles(&w->terrainWater, registered, regCount);
}

static void MapWorld_SpawnMistVolumes(MapWorldRuntime *w)
{
    FogVolume_ClearAll();
    if (!w || !w->config || (w->skipMask & MAP_SKIP_FOGVOLUMES)) return;
    const MapWorldConfig *cfg = w->config;
    for (int i = 0; i < cfg->mistVolumeCount; ++i) {
        LocalFogVolume v = cfg->mistVolumes[i];
        if (cfg->mistScalePositions) {
            v.position.x *= w->scaleXZ;
            v.position.z *= w->scaleXZ;
            if (cfg->mistAutoSeatGround) {
                v.position.y = MapDem_GetGroundHeight(&w->dem, &w->ground, v.position.x, v.position.z)
                               + cfg->mistGroundOffsetY * w->scaleY;
            }
            const float extFactor = (cfg->mistExtentScaleFactor > 0.0f) ? cfg->mistExtentScaleFactor : 0.65f;
            const float extScale = 1.0f + extFactor * (w->scaleXZ - 1.0f);
            v.extents.x *= extScale;
            v.extents.y *= w->scaleY;
            v.extents.z *= extScale;
        }
        FogVolume_Create(&v);
    }
}

// --- Island Rock-Shelter + Oasis Adapter ---
typedef struct {
    const MapWorldRuntime *world;
    const MapWorldRockShelterConfig *cfg;
} MapWorldShelterCtx;

static float MapWorld_IslandShelterFn(float x, float z, void *ctx)
{
    const MapWorldShelterCtx *sc = (const MapWorldShelterCtx *)ctx;
    if (!sc || !sc->world || !sc->cfg || !sc->cfg->enabled) return 0.0f;
    float shelter = 0.0f;
    if (!MapProp_EvaluateRockShelter(x, z, sc->world->rocks.items, sc->world->rocks.count,
                                     sc->cfg->shelterRadius, sc->cfg->clearPadding, &shelter))
        return -1.0f;
    float oasisBoost = 0.0f;
    if (sc->cfg->oasisOuterRadius > sc->cfg->oasisInnerRadius) {
        const float ox = sc->cfg->oasisCenter.x * sc->world->scaleXZ;
        const float oz = sc->cfg->oasisCenter.y * sc->world->scaleXZ;
        const float dist = hypotf(x - ox, z - oz);
        oasisBoost = 1.0f - MapMath_SmoothStep01(sc->cfg->oasisInnerRadius * sc->world->scaleXZ,
                                                 sc->cfg->oasisOuterRadius * sc->world->scaleXZ, dist);
    }
    const float str = (sc->cfg->strength > 0.0f) ? sc->cfg->strength : 0.65f;
    return str * (shelter + oasisBoost);
}

// --- Valley Flora Adapter (Plateau Rim + Signed Shore + Authored Flowers + Layered Canopy Ecology) ---
typedef struct {
    MapWorldRuntime *world;
    const MapWorldValleyFloraConfig *vf;
    const MapFloraFlowerCluster *flowerClusters;
    int flowerClusterCount;
    const MapTreePlacement *trees;
    int treeCount;
    const MapShrubPlacement *shrubs;
    int shrubCount;
} MapWorldValleyCtx;

static float MapWorld_ValleySampleHeight(float x, float z, void *ctx)
{
    const MapWorldValleyCtx *vc = (const MapWorldValleyCtx *)ctx;
    return MapProp_SampleGroundHeight(&vc->world->ground, vc->world->mapCenter, x, z);
}

static bool MapWorld_ValleyIsFlowerExcluded(float x, float z, void *ctx)
{
    const MapWorldValleyCtx *vc = (const MapWorldValleyCtx *)ctx;
    const MapWorldRuntime *w = vc->world;
    const MapWorldValleyFloraConfig *vf = vc->vf;
    Vector3 pos, normal;
    if (!MapProp_SampleGroundSurface(&w->ground, w->mapCenter, x, z, &pos, &normal))
        return true;
    const float minY = (vf->flowerMinY != 0.0f ? vf->flowerMinY : -0.65f) * w->scaleY;
    const float minN = (vf->flowerMinNormalY > 0.0f) ? vf->flowerMinNormalY : 0.62f;
    if (pos.y < minY || normal.y < minN) return true;
    const Color splat = MapDem_SampleSplat(&w->dem, x, z);
    const float geomSlope = 1.0f - normal.y;
    const float rockScree = ((float)splat.g * (1.0f / 255.0f)) * MapMath_SmoothStep01(0.38f, 0.52f, geomSlope);
    if (rockScree > 0.65f || splat.b > 110) return true;
    const float minShore = (vf->flowerMinShore > 0.0f) ? vf->flowerMinShore : 0.20f;
    if (w->shoreField && MapFlora_EvaluateSignedShore(w->shoreField, w->shoreFieldW, w->shoreFieldH,
                                                      w->mapWidth, w->mapDepth, x, z) < minShore)
        return true;
    const float minRockSupp = (vf->flowerMinRockSupp > 0.0f) ? vf->flowerMinRockSupp : 0.65f;
    if (MapProp_EvaluateRockSuppression(x, z, w->rocks.items, w->rocks.count) < minRockSupp)
        return true;
    return false;
}

static float MapWorld_ValleyGrassDensity(float x, float z, void *ctx)
{
    const MapWorldValleyCtx *vc = (const MapWorldValleyCtx *)ctx;
    const MapWorldRuntime *w = vc->world;
    const MapWorldValleyFloraConfig *vf = vc->vf;
    const float cliffMinY = vf->cliffMinY * w->scaleY;
    const float cliffFadeY = vf->cliffFadeY * w->scaleY;
    Vector3 pos, normal;
    if (!MapProp_SampleGroundSurface(&w->ground, w->mapCenter, x, z, &pos, &normal))
        return 0.0f;
    if (pos.y < cliffMinY || normal.y < vf->minNormalY)
        return 0.0f;

    if (vf->lakeRadiusX > 0.1f && vf->lakeRadiusZ > 0.1f) {
        const float dxLake = (x - vf->lakeCenter.x * w->scaleXZ) / (vf->lakeRadiusX * w->scaleXZ);
        const float dzLake = (z - vf->lakeCenter.y * w->scaleXZ) / (vf->lakeRadiusZ * w->scaleXZ);
        if (dxLake * dxLake + dzLake * dzLake <= (1.22f * 1.22f) &&
            pos.y <= vf->lakeWaterY * w->scaleY + 0.04f)
            return 0.0f;
    }

    const Color splat = MapDem_SampleSplat(&w->dem, x, z);
    const float geomSlope = 1.0f - normal.y;
    const float rimSlopeFactor = 1.0f - MapMath_SmoothStep01(-1.10f, 0.15f, pos.y);
    const float slopeScreeGate = fmaxf(MapMath_SmoothStep01(0.44f, 0.58f, geomSlope),
                                       rimSlopeFactor * MapMath_SmoothStep01(0.24f, 0.38f, geomSlope));
    const float rockScree = ((float)splat.g * (1.0f / 255.0f)) * slopeScreeGate;
    if (rockScree > 0.72f) return 0.0f;

    float shoreFade = 1.0f;
    if (w->shoreField) {
        const float shore = MapFlora_EvaluateSignedShore(w->shoreField, w->shoreFieldW, w->shoreFieldH,
                                                         w->mapWidth, w->mapDepth, x, z);
        shoreFade = MapFlora_EvaluateBankFade(x, z, shore);
        if (shoreFade <= 0.0f) return 0.0f;
    }

    const float rockSuppression = MapProp_EvaluateRockSuppression(x, z, w->rocks.items, w->rocks.count);
    if (rockSuppression <= 0.001f) return 0.0f;

    const float flowerSuppression = MapFlora_EvaluateFlowerSuppression(
        x, z, vc->flowerClusters, vc->flowerClusterCount);
    if (flowerSuppression <= 0.001f) return 0.0f;

    const float heightFade = MapMath_SmoothStep01(cliffMinY, cliffFadeY, pos.y);
    const float slopeFade = MapMath_SmoothStep01(vf->minNormalY, vf->fullNormalY, normal.y);
    const float rockFade = 1.0f - MapMath_SmoothStep01(0.45f, 0.70f, rockScree);

    const float warpedX = x + sinf(z * 0.12f) * 2.8f;
    const float warpedZ = z + cosf(x * 0.11f) * 2.4f;
    const float macroField = sinf(warpedX * 0.072f + warpedZ * 0.046f) * 0.55f +
                             sinf(warpedZ * 0.105f - warpedX * 0.038f + 1.2f) * 0.30f +
                             sinf(warpedX * 0.18f + warpedZ * 0.14f) * 0.15f;
    const float dxBasin = x - vf->basinRefPoint.x;
    const float dzBasin = z - vf->basinRefPoint.y;
    const float outerHillBlend = MapMath_SmoothStep01(34.0f, 58.0f, sqrtf(dxBasin * dxBasin + dzBasin * dzBasin));
    const float patch = MapMath_SmoothStep01(-0.35f, 0.45f, macroField);
    const float macro = (0.72f + 0.28f * patch) * (1.0f - outerHillBlend * 0.18f);

    const float cover = vf->style.useGrassTiers ? MapFlora_MeadowCover(x, z, macro) : macro;
    float density = cover * heightFade * slopeFade * shoreFade * rockFade * flowerSuppression * rockSuppression;
    if (w->scaleXZ > 1.5f) {
        const float fdx = x - w->floraWindowCenter.x;
        const float fdz = z - w->floraWindowCenter.z;
        const float radialGrade = 1.0f - MapMath_SmoothStep01(68.0f, 155.0f, sqrtf(fdx * fdx + fdz * fdz)) * 0.64f;
        density *= radialGrade;
    }
    return (density > 0.0f) ? ((density < 1.0f) ? density : 1.0f) : 0.0f;
}

static float MapWorld_ValleyEdgeTaper(float cx, float cz, void *ctx)
{
    const MapWorldValleyCtx *vc = (const MapWorldValleyCtx *)ctx;
    const MapWorldRuntime *w = vc->world;
    const MapWorldValleyFloraConfig *vf = vc->vf;
    const float cliffMinY = vf->cliffMinY * w->scaleY;
    const float rimTaper = MapProp_EvaluateGroundRimTaper(&w->rimCache, &w->ground, w->mapCenter,
                                                          cx, cz, cliffMinY, vf->minNormalY);
    if (rimTaper <= 0.0f) return 0.0f;

    Vector3 pos, normal;
    if (!MapProp_SampleGroundSurface(&w->ground, w->mapCenter, cx, cz, &pos, &normal))
        return 0.0f;

    float shoreTaper = 1.0f;
    if (w->shoreField) {
        const float signedShore = MapFlora_EvaluateSignedShore(w->shoreField, w->shoreFieldW, w->shoreFieldH,
                                                               w->mapWidth, w->mapDepth, cx, cz);
        shoreTaper = (signedShore >= 1.15f) ? 1.0f
            : (0.12f + 0.88f * MapMath_SmoothStep01(0.05f, 1.15f, signedShore));
    }
    const float cliffTaper = (pos.y >= -0.20f) ? 1.0f
        : (0.35f + 0.65f * MapMath_SmoothStep01(cliffMinY, -0.20f, pos.y));
    const float slopeTaper = (normal.y >= 0.72f) ? 1.0f
        : (0.68f + 0.32f * MapMath_SmoothStep01(vf->minNormalY, 0.72f, normal.y));
    const float rockSupp = MapProp_EvaluateRockSuppression(cx, cz, w->rocks.items, w->rocks.count);
    return shoreTaper * cliffTaper * slopeTaper * (0.20f + 0.80f * rockSupp) * rimTaper;
}

static float MapWorld_ValleyShrubWaterClearance(float x, float z, void *ctx)
{
    const MapWorldValleyCtx *vc = (const MapWorldValleyCtx *)ctx;
    const MapWorldRuntime *w = vc->world;
    if (w->shoreField) {
        const float minShore = (vc->vf->shrubMinShore > 0.0f) ? vc->vf->shrubMinShore : 0.85f;
        const float shore = MapFlora_EvaluateSignedShore(w->shoreField, w->shoreFieldW, w->shoreFieldH,
                                                         w->mapWidth, w->mapDepth, x, z);
        return (shore < minShore) ? 0.0f : 1.0f;
    }
    return MapDem_GetWaterInfo(&w->dem, &w->ground, x, z, NULL, NULL) ? 0.0f : 1.0f;
}

static float MapWorld_ValleyCanopyShrubDensity(float x, float z, void *ctx)
{
    const MapWorldValleyCtx *vc = (const MapWorldValleyCtx *)ctx;
    float cover = 1.0f, edge = 1.0f;
    MapFlora_EvaluateTreeUnderstorey(x, z, vc->trees, vc->treeCount, &cover, NULL, &edge);
    return cover * (edge - 1.0f);
}

static float MapWorld_ValleyUnderstoreyHeight(float x, float z, void *ctx)
{
    const MapWorldValleyCtx *vc = (const MapWorldValleyCtx *)ctx;
    float canopyHeight = 1.0f;
    MapFlora_EvaluateTreeUnderstorey(x, z, vc->trees, vc->treeCount, NULL, &canopyHeight, NULL);
    const float shrub = MapFlora_EvaluateShrubUnderstorey(x, z, vc->shrubs, vc->shrubCount);
    return canopyHeight * (1.0f - 0.34f * shrub * shrub);
}

static void MapWorld_BuildValleyFlora(MapWorldRuntime *w, const MapTreePlacement *scaledTrees, int treeCount)
{
    const MapWorldValleyFloraConfig *vf = &w->config->valleyFlora;
    const bool large = w->scaleXZ > 1.5f;
    bool layeredEcology = false;
    if (vf->allowLayeredEcologyEnv) {
        const char *varName = vf->layeredEcologyEnvVar ? vf->layeredEcologyEnvVar : "WUXING_MAP_ECOLOGY";
        const char *env = getenv(varName);
        layeredEcology = env && strcmp(env, "layered") == 0;
    }

    MapFloraFlowerCluster *scaledClusters = NULL;
    int clusterCount = vf->flowerClusterCount;
    int flowerCapacity = 0;
    if (clusterCount > 0 && vf->flowerClusters) {
        scaledClusters = (MapFloraFlowerCluster *)MemAlloc((unsigned int)clusterCount * sizeof(*scaledClusters));
        if (scaledClusters) {
            for (int i = 0; i < clusterCount; ++i) {
                scaledClusters[i] = vf->flowerClusters[i];
                scaledClusters[i].center.x *= w->scaleXZ;
                scaledClusters[i].center.z *= w->scaleXZ;
                scaledClusters[i].radius.x *= (1.0f + 0.12f * (w->scaleXZ - 1.0f));
                scaledClusters[i].radius.y *= (1.0f + 0.12f * (w->scaleXZ - 1.0f));
                if (scaledClusters[i].flowerCount > 0)
                    flowerCapacity += scaledClusters[i].flowerCount;
            }
        } else {
            clusterCount = 0;
        }
    }

    const int shrubMax = large ? vf->shrubMaxCountOw : vf->shrubMaxCountMoba;
    MapShrubPlacement *shrubs = (shrubMax > 0) ? (MapShrubPlacement *)MemAlloc((unsigned int)shrubMax * sizeof(*shrubs)) : NULL;
    int shrubCount = 0;

    MapWorldValleyCtx vc = {
        .world = w, .vf = vf,
        .flowerClusters = scaledClusters, .flowerClusterCount = clusterCount,
        .trees = scaledTrees, .treeCount = treeCount,
        .shrubs = shrubs, .shrubCount = 0,
    };

    const float shrubMargin = (vf->shrubMargin > 0.0f ? vf->shrubMargin : 14.0f) * w->scaleXZ;
    MapShrubDistributionConfig shrubDist = {
        .minBounds = {shrubMargin, shrubMargin},
        .maxBounds = {w->mapWidth - shrubMargin, w->mapDepth - shrubMargin},
        .maxCount = shrubMax,
        .minSpacing = (vf->shrubMinSpacing > 0.2f) ? vf->shrubMinSpacing : 2.60f,
        .seed = vf->shrubSeed ? vf->shrubSeed : 0x5A8811u,
        .rocks = w->rocks.items,
        .rockCount = w->rocks.count,
        .sampleWaterClearance = MapWorld_ValleyShrubWaterClearance,
        .ctx = &vc,
        .useStratifiedGrid = large,
        .focalPoints = {
            {vf->focalPrimary.x * w->scaleXZ, vf->focalPrimary.y * w->scaleXZ},
            {vf->focalSecondary.x * w->scaleXZ, vf->focalSecondary.y * w->scaleXZ},
        },
        .focalCount = 2,
        .focalCoreRadius = large ? 68.0f : 32.0f,
    };

    if (layeredEcology && scaledTrees && treeCount > 0) {
        MapFlora_BeginTreeInfluenceIndex(scaledTrees, treeCount);
        if (shrubs && shrubMax > 0) {
            shrubCount = MapFlora_GenerateShrubPlacements(shrubs, &w->ground, w->mapCenter, shrubDist);
            const int avail = shrubMax - shrubCount;
            const int canopyCap = (2 * treeCount < avail) ? (2 * treeCount) : avail;
            if (canopyCap > 0) {
                MapShrubPlacement *canopyShrubs = (MapShrubPlacement *)MemAlloc((unsigned int)canopyCap * sizeof(*canopyShrubs));
                if (canopyShrubs) {
                    MapShrubDistributionConfig cDist = shrubDist;
                    cDist.maxCount = canopyCap;
                    cDist.seed = 0xa8c477u;
                    cDist.customDensityFn = MapWorld_ValleyCanopyShrubDensity;
                    const int cCount = MapFlora_GenerateShrubPlacements(canopyShrubs, &w->ground, w->mapCenter, cDist);
                    const float spacingSq = cDist.minSpacing * cDist.minSpacing;
                    for (int i = 0; i < cCount && shrubCount < shrubMax; ++i) {
                        bool sep = true;
                        for (int j = 0; j < shrubCount; ++j) {
                            const float dx = canopyShrubs[i].position.x - shrubs[j].position.x;
                            const float dz = canopyShrubs[i].position.z - shrubs[j].position.z;
                            if (dx * dx + dz * dz < spacingSq) { sep = false; break; }
                        }
                        if (sep) shrubs[shrubCount++] = canopyShrubs[i];
                    }
                    MemFree(canopyShrubs);
                }
            }
            vc.shrubCount = shrubCount;
            MapFlora_BeginShrubInfluenceIndex(shrubs, shrubCount);
        }
    }

    const int grassCap = (vf->grassCapacity > 0) ? vf->grassCapacity : 90000;
    const int reedCap = large ? vf->reedCountOw : vf->reedCountMoba;
    const int pampasCap = large ? vf->pampasCountOw : vf->pampasCountMoba;
    MapMeadowPlacement *grass = (MapMeadowPlacement *)MemAlloc((unsigned int)grassCap * sizeof(*grass));
    MapFlowerPlacement *flowers = (flowerCapacity > 0) ? (MapFlowerPlacement *)MemAlloc((unsigned int)flowerCapacity * sizeof(*flowers)) : NULL;
    MapMeadowPlacement *reeds = (reedCap > 0) ? (MapMeadowPlacement *)MemAlloc((unsigned int)reedCap * sizeof(*reeds)) : NULL;
    MapMeadowPlacement *pampas = (pampasCap > 0) ? (MapMeadowPlacement *)MemAlloc((unsigned int)pampasCap * sizeof(*pampas)) : NULL;
    unsigned int *grassSeeds = NULL;
    int grassCount = 0, reedCount = 0, pampasCount = 0;

    if (scaledClusters && clusterCount > 0) {
        MapFlora_BeginFlowerInfluenceIndex(scaledClusters, clusterCount,
                                           (Vector4){0.0f, 0.0f, w->mapWidth, w->mapDepth});
    }
    if (layeredEcology && flowers && scaledClusters && flowerCapacity > 0) {
        MapFlora_GenerateFlowerPlacements(flowers, flowerCapacity, scaledClusters, clusterCount,
                                          MapWorld_ValleySampleHeight, MapWorld_ValleyIsFlowerExcluded, &vc,
                                          vf->flowerSeed ? vf->flowerSeed : 0x9371a5u);
        MapFlora_ExcludeFlowerPlacements(flowers, scaledClusters, clusterCount, MapWorld_ValleyIsFlowerExcluded, &vc);
    }

    MapProp_BuildGroundRimCache(&w->rimCache, &w->ground, w->mapCenter, w->mapWidth, w->mapDepth,
                                vf->cliffMinY * w->scaleY);
    if (grass) {
        const float mx = (vf->meadowMarginX > 0.0f) ? vf->meadowMarginX : 10.0f;
        const float mz = (vf->meadowMarginZ > 0.0f) ? vf->meadowMarginZ : 8.0f;
        const float spacing = large ? (vf->meadowSpacingOw > 0.0f ? vf->meadowSpacingOw : 0.44f)
                                    : (vf->meadowSpacingMoba > 0.0f ? vf->meadowSpacingMoba : 0.30f);
        grassCount = MapFlora_GenerateMeadowPlacements(grass, grassCap, &w->ground, w->mapCenter,
            (MapFloraMeadowConfig){
                .minBounds = {mx, mz},
                .maxBounds = {w->mapWidth - mx, w->mapDepth - mz},
                .spacing = spacing,
                .seed = vf->meadowSeed ? vf->meadowSeed : 0x51a7c3u,
                .densityFn = MapWorld_ValleyGrassDensity,
                .densityUserData = &vc,
                .ecology = &w->habitat,
                .useGrassTiers = vf->style.useGrassTiers,
                .flowerClusters = scaledClusters,
                .flowerClusterCount = clusterCount,
                .edgeTaperFn = MapWorld_ValleyEdgeTaper,
                .edgeTaperUserData = &vc,
                .heightScaleFn = layeredEcology ? MapWorld_ValleyUnderstoreyHeight : NULL,
                .heightScaleUserData = &vc,
                .focalPoints = {
                    {vf->focalPrimary.x * w->scaleXZ, vf->focalPrimary.y * w->scaleXZ},
                    {vf->focalSecondary.x * w->scaleXZ, vf->focalSecondary.y * w->scaleXZ},
                },
                .focalCount = large ? 2 : 0,
                .focalCoreRadius = 62.0f,
                .focalOuterRadius = 180.0f,
                .focalOuterFloor = 0.09f,
            });
        if (layeredEcology && scaledTrees && treeCount > 0) {
            MapFlora_ApplyTreeCanopyDensity(grass, &grassCount, &grassSeeds,
                                            scaledTrees, treeCount,
                                            vf->meadowSeed ? vf->meadowSeed : 0x51a7c3u);
        }
    }
    w->rimCache.ready = false;

    const float spanX = large ? 180.0f : (w->mapWidth * 0.38f);
    const float spanZ = large ? 180.0f : (w->mapDepth * 0.46f);
    if (reeds && reedCap > 0) {
        reedCount = MapFlora_GenerateReedPlacements(reeds, reedCap, &w->ground, w->mapCenter,
            (MapFloraReedConfig){
                .span = {spanX, spanZ},
                .dem = &w->dem,
                .minWaterClearance = vf->reedMinWaterClearance,
                .maxWaterClearance = vf->reedMaxWaterClearance,
                .minWetSplatAlpha = vf->reedMinWetAlpha,
                .maxWetClearance = vf->reedMaxWetClearance,
                .minClusterDistance = vf->reedMinClusterDist * w->scaleXZ,
                .seed = vf->flowerSeed ? vf->flowerSeed : 0x9371a5u,
            });
    }
    if (pampas && pampasCap > 0) {
        pampasCount = MapFlora_GeneratePampasPlacements(pampas, pampasCap, &w->ground, w->mapCenter,
            (MapFloraPampasConfig){
                .span = {spanX, spanZ},
                .clearingRadius = vf->pampasClearingRadius * w->scaleXZ,
                .dem = &w->dem,
                .flowerClusters = scaledClusters,
                .flowerClusterCount = clusterCount,
                .seed = vf->flowerSeed ? vf->flowerSeed : 0x9371a5u,
            });
    }
    if (!layeredEcology && flowers && scaledClusters && flowerCapacity > 0) {
        MapFlora_GenerateFlowerPlacements(flowers, flowerCapacity, scaledClusters, clusterCount,
                                          MapWorld_ValleySampleHeight, MapWorld_ValleyIsFlowerExcluded, &vc,
                                          vf->flowerSeed ? vf->flowerSeed : 0x9371a5u);
        MapFlora_ExcludeFlowerPlacements(flowers, scaledClusters, clusterCount, MapWorld_ValleyIsFlowerExcluded, &vc);
    }
    if (scaledClusters && clusterCount > 0)
        MapFlora_EndFlowerInfluenceIndex();

    if (layeredEcology) {
        MapFlora_EndShrubInfluenceIndex();
        MapFlora_EndTreeInfluenceIndex();
    } else if (shrubs && shrubMax > 0) {
        shrubCount = MapFlora_GenerateShrubPlacements(shrubs, &w->ground, w->mapCenter, shrubDist);
    }

    MapFloraStyle style = vf->style;
    style.groundEcology = &w->habitat;
    style.editableGrass = true;
    style.shadowDistance = large ? 20.0f : (style.shadowDistance > 0.0f ? style.shadowDistance : 24.0f);
    style.pampasPlacements = pampas;
    style.pampasCount = pampasCount;
    style.shrubPlacements = shrubs;
    style.shrubCount = shrubCount;
    style.grassPlacementSeeds = grassSeeds;
    style.wildflowers.exclude = MapWorld_ValleyIsFlowerExcluded;
    style.wildflowers.ctx = &vc;

    w->flora = MapProp_CreateFloraSystem(grass, grassCount, reeds, reedCount,
                                         flowers, scaledClusters, clusterCount, style);
    MemFree(grassSeeds);
    MemFree(grass);
    MemFree(flowers);
    MemFree(reeds);
    MemFree(pampas);
    MemFree(shrubs);
    MemFree(scaledClusters);
}

static void MapWorld_ApplyBiomeAndLightingState(MapWorldRuntime *w)
{
    const MapWorldConfig *cfg = w->config;
    MapManager_SetActiveMetadata(&(MapSpatialMetadata){
        .spawnPoint = {cfg->spawnPoint.x * w->scaleXZ, 0.0f, cfg->spawnPoint.y * w->scaleXZ},
        .arenaCenter = {cfg->arenaCenter.x * w->scaleXZ, 0.0f, cfg->arenaCenter.y * w->scaleXZ},
        .arenaRadius = cfg->arenaRadius * w->scaleXZ,
        .hasPlayableRect = true,
        .minX = cfg->playMinX * w->scaleXZ,
        .maxX = cfg->playMaxX * w->scaleXZ,
        .minZ = cfg->playMinZ * w->scaleXZ,
        .maxZ = cfg->playMaxZ * w->scaleXZ,
    });

    w->scaledZoneCount = (cfg->zoneCount < MAX_MAP_ZONES) ? cfg->zoneCount : MAX_MAP_ZONES;
    for (int i = 0; i < w->scaledZoneCount; ++i) {
        w->scaledZones[i] = cfg->zones[i];
        w->scaledZones[i].center.x *= w->scaleXZ;
        w->scaledZones[i].center.z *= w->scaleXZ;
        w->scaledZones[i].radius *= w->scaleXZ;
    }

    if (!w->ready) w->prevWindMacro = Wind_GetMacro();
    Wind_SetMacro(&cfg->wind);

    w->skipMask = MapProp_GetSkipMask();
    if (w->skipMask & MAP_SKIP_GRADE) {
        ColorGradeLut_UseNeutral();
    } else if (!cfg->gradeLutPath || !ColorGradeLut_Load(cfg->gradeLutPath)) {
        ColorGradeLut_UseNeutral();
    }

    if (cfg->todPresets && cfg->todTimes && cfg->todCount > 0) {
        Environment_SetTimeOfDayPresets(cfg->todPresets, cfg->todTimes, cfg->todCount);
        Environment_SetTimeOfDay(cfg->defaultTod);
        Environment_SetTimeOfDaySpeed(0.0f);
        MapManager_UseEnvironmentDevTime();
    }
    Environment_SetAmbientColor(cfg->ambientColor);
    if (cfg->hasGroundBounceTint)
        Environment_SetGroundBounceTint(cfg->groundBounceTint);
    else
        Environment_ResetGroundBounceTint();
    Environment_SetSunColor(cfg->sunColor);
    Environment_SetSunIntensity(cfg->sunIntensity > 0.0f ? cfg->sunIntensity : 1.0f);
    Environment_SetSunDirection(Vector3Normalize(cfg->sunDirection));
    Environment_SetShadowColor(cfg->shadowColor);
    if (Environment_IsNightMode())
        Environment_ApplyMoonlightNight();

    if (w->skipMask & MAP_SKIP_GRADE)
        PostFX_ClearMapProfile();
    else if (cfg->postProfile.enabled)
        PostFX_SetMapProfile(cfg->postProfile);
    else
        PostFX_ClearMapProfile();

    if (cfg->applyAtmosphereOnDay && !Environment_IsNightMode()) {
        AtmosphereProfile atmos = cfg->atmosphere;
        if (cfg->scaleAtmosphereAltitudesByY) {
            atmos.density.baseAltitude *= w->scaleY;
            atmos.density.layerAltitude *= w->scaleY;
            atmos.density.layerThickness *= w->scaleY;
        }
        Environment_SetAtmosphereProfile(&atmos);
    }

    VolumetricFog_SetGodRayIntensity((w->skipMask & MAP_SKIP_GODRAYS) ? 0.0f : cfg->godRayIntensity);
    VolumetricFog_SetDistantCoverage(cfg->distantFogCoverage > 0.0f ? cfg->distantFogCoverage : 1.0f);

    if (cfg->useAtmoParticles) {
        if (!w->ready) w->prevAtmoMode = Atmosphere_GetMode();
        Atmosphere_SetMode(cfg->atmoParticleMode);
        const Vector3 atmoCenter = cfg->atmoCenterAtFloraFocus ? w->floraWindowCenter : w->mapCenter;
        Atmosphere_Configure(atmoCenter, cfg->atmoBoxExtents, cfg->atmoParticleCount, cfg->atmoParticleColor);
    }

    if (cfg->cloudShadow.enabled && !(w->skipMask & MAP_SKIP_CLOUDSHADOW))
        Environment_SetCloudShadowConfig(&cfg->cloudShadow);
    else
        Environment_SetCloudShadowConfig(NULL);

    MapProp_SetGroundBiomeProfile(cfg->hasBiomeProfile ? &cfg->biomeProfile : NULL);
    MapProp_SetRockAridMode(cfg->aridMode);
    MapProp_SetRockVolcanicMode(cfg->volcanicMode);
    MapProp_SetRockAlpineMode(cfg->alpineMode);
    MapProp_SetRockMetallicMode(cfg->metallicMode);
    MapProp_SetCliffAridMode(cfg->aridMode);
    MapProp_SetCliffVolcanicMode(cfg->volcanicMode);
    MapProp_SetCliffAlpineMode(cfg->alpineMode);
    MapProp_SetCliffMetallicMode(cfg->metallicMode);
    if (cfg->hasCoastalSea)
        MapProp_SetCliffSeaLevel(cfg->seaY * w->scaleY);
    else
        MapProp_SetCliffSeaLevel(-999.0f);

    MapProp_SetGrassState(cfg->grassState, cfg->grassEmberIntensity);
    if (cfg->overrideGrassDryness) {
        MapGrassCondition cond = MapProp_GetGrassCondition();
        cond.dryness = cfg->grassDryness;
        cond.scorch = cfg->grassScorch;
        cond.emberIntensity = cfg->grassEmberIntensity;
        MapProp_SetGrassCondition(cond);
    }
    MapProp_SetSnow(cfg->initialSnowIntensity);
}

void MapWorld_Init(MapWorldRuntime *w, const MapWorldConfig *cfg)
{
    if (!w || !cfg) return;
    w->config = cfg;
    if (!w->ready) {
        w->scaleXZ = MapManager_GetWorldScaleXZ();
        w->scaleY = MapManager_GetWorldScaleY();
    }
    w->mapWidth = cfg->baseWidth * w->scaleXZ;
    w->mapDepth = cfg->baseDepth * w->scaleXZ;
    w->heightRange = cfg->baseHeightRange * w->scaleY;
    w->cliffDepth = cfg->baseCliffDepth * w->scaleY;
    w->mapCenter = (Vector3){w->mapWidth * 0.5f, 0.0f, w->mapDepth * 0.5f};

    if (!w->ready) {
        w->staticShadowCenter = w->mapCenter;
        const Vector2 focus = (cfg->floraWindowFocus.x > 0.0f || cfg->floraWindowFocus.y > 0.0f)
            ? cfg->floraWindowFocus : cfg->arenaCenter;
        w->floraWindowCenter = (cfg->floraWindowAtCenterInMoba && w->scaleXZ <= 1.5f)
            ? w->mapCenter
            : (Vector3){focus.x * w->scaleXZ, 0.0f, focus.y * w->scaleXZ};
    }

    MapWorld_ApplyBiomeAndLightingState(w);

    const float focusR = (cfg->shadowFocusRadius > 1.0f) ? cfg->shadowFocusRadius : 22.0f;
    if (w->ready) {
        EnvShadow_SetFocus(w->lastShadowFocus, focusR);
        EnvShadow_SetMapCasterCallback(MapWorld_DrawShadowCasters, w);
        EnvShadow_InvalidateStaticCache();
        if (w->scaleXZ > 1.5f) {
            const float sdx = camera.target.x - w->staticShadowCenter.x;
            const float sdz = camera.target.z - w->staticShadowCenter.z;
            if (sdx * sdx + sdz * sdz > 70.0f * 70.0f) {
                w->staticShadowCenter = camera.target;
                EnvShadow_InvalidateStaticCache();
            }
        }
        MapWorld_CaptureStaticShadows(w);
        if (cfg->mistVolumeCount > 0)
            MapWorld_SpawnMistVolumes(w);
        MapManager_SetZones(w->scaledZones, w->scaledZoneCount);
        MapWorld_RegisterDevLayers(w);
        MapManager_SetGrassEditSource(&w->flora, NULL);
        s_activeMotionWorld = w;
        MapManager_SetMotionObstacleQuery(MapWorld_ActiveMotionObstacleQuery);
        return;
    }

#if !defined(__ANDROID__)
    w->shadowWasEnabled = EnvShadow_IsEnabled();
    EnvShadow_SetEnabled(true);
#endif
    w->lastShadowFocus = cfg->useMapCenterInitialShadowFocus ? w->mapCenter : camera.target;
    EnvShadow_SetFocus(w->lastShadowFocus, focusR);

    // 1. DEM & Heightfield Ground
    MapDem_InitIsland(&w->dem, w->mapWidth, w->mapDepth, w->heightRange, w->cliffDepth,
                      cfg->splatPath, cfg->waterHeightPath);
    const char *hfPath = (w->scaleXZ > 1.5f && cfg->heightfieldOwPath && FileExists(cfg->heightfieldOwPath))
        ? cfg->heightfieldOwPath : cfg->heightfieldPath;
    w->ground = MapProp_CreateGroundHeightfield16(
        hfPath, w->mapWidth, w->mapDepth,
        w->cliffDepth + w->heightRange, w->cliffDepth,
        (cfg->groundTileSize > 0.0f) ? cfg->groundTileSize : 36.0f,
        cfg->splatPath, cfg->groundDiffuseA, cfg->groundDiffuseB);

    if (cfg->habitatPath && cfg->habitatDistPath) {
        int maxShore = 0;
        if (cfg->loadSignedShore) {
            maxShore = 512 * 768;
            w->shoreField = (unsigned char *)MemAlloc((unsigned int)maxShore * sizeof(unsigned char));
        }
        MapEcology_LoadBakedAssets(&w->habitat, cfg->habitatPath, cfg->habitatDistPath,
                                   (Vector4){0.0f, 0.0f, w->mapWidth, w->mapDepth},
                                   w->shoreField, maxShore, &w->shoreFieldW, &w->shoreFieldH);
        MapProp_SetGroundEcology(&w->ground, &w->habitat);
    }
    if (cfg->groundTint.a > 0)
        MapProp_SetGroundTint(&w->ground, cfg->groundTint);
    if (cfg->groundMaterialA || cfg->groundMaterialB)
        MapProp_SetGroundSurfaceMaps(&w->ground, cfg->groundMaterialA, cfg->groundMaterialB);
    if (cfg->groundReliefPath)
        MapProp_SetGroundReliefMap(&w->ground, cfg->groundReliefPath);
    if (cfg->groundDebrisMapPath)
        MapProp_SetGroundDebrisMap(&w->ground, cfg->groundDebrisMapPath);
    if (cfg->groundRockDiffuse || cfg->groundRockNormal)
        MapProp_SetGroundRockMaps(&w->ground, cfg->groundRockDiffuse, cfg->groundRockNormal);

    // 2. Sky, Cloud Sea, Cliff Skirt
    w->sky = MapProp_CreateSkyDome();
    if (cfg->hasCloudSea) {
        const float cw = cfg->cloudSeaWidthAddsToMap ? (w->mapWidth + cfg->cloudSeaWidth) : (cfg->cloudSeaWidth * w->scaleXZ);
        const float cd = cfg->cloudSeaWidthAddsToMap ? (w->mapDepth + cfg->cloudSeaDepth) : (cfg->cloudSeaDepth * w->scaleXZ);
        const float tile = cfg->cloudSeaWidthAddsToMap ? cfg->cloudSeaTileSize : (cfg->cloudSeaTileSize * w->scaleXZ);
        w->cloudSea = MapProp_CreateCloudSea(cw, cd, tile);
        MapBoundaryMistStyle rim = cfg->cloudSeaRimStyle;
        if (cfg->cloudSeaRimScalesWithWorld) {
            rim.innerWidth *= w->scaleXZ;
            rim.outerWidth *= w->scaleXZ;
            rim.heightOffset *= w->scaleY;
            rim.outerDrop *= w->scaleY;
        }
        MapProp_SetCloudSeaGroundBoundary(&w->cloudSea, &w->ground, cfg->cloudSeaBoundaryY * w->scaleY, &rim);
    }
    if (cfg->enableCliffSkirt && !(w->skipMask & MAP_SKIP_CLIFF)) {
        const float topY = (cfg->cliffTopOffsetY != 0.0f ? cfg->cliffTopOffsetY : -0.45f) * w->scaleY;
        const float botY = (cfg->cliffBottomY != 0.0f ? cfg->cliffBottomY : -26.0f) * w->scaleY;
        w->cliff = MapProp_CreateCliffSkirt(&w->ground, w->mapCenter, topY, botY);
    }

    // 3. Coastal Ocean & Interior Water / Lava / Ice
    if (cfg->hasCoastalSea) {
        const float seaY = cfg->seaY * w->scaleY;
        const float seaSpan = (w->scaleXZ > 1.5f) ? (620.0f * w->scaleXZ) : 840.0f;
        const int seaSegs = (w->scaleXZ > 1.5f) ? 84 : 72;
        MapWaterConfig sc = cfg->coastalSeaConfig;
        if (sc.oceanMode == 0.0f && sc.surfStrength == 0.0f && sc.horizonFade == 0.0f) {
            sc.oceanMode = 1.0f;
            sc.surfStrength = 1.0f;
            sc.shoreFieldIsSdf = 1.0f;
            sc.horizonFade = 1.0f;
            sc.minAlpha = 0.28f;
            sc.opacityScale = 0.95f;
            sc.reflectScale = 0.58f;
            sc.bankReflect = 0.0f;
            sc.disableWaveField = true;
            sc.disableSceneDepth = true;
        }
        sc.segments = seaSegs;
        sc.rings = seaSegs;
        w->coastalSea = MapProp_CreateWaterPatch((Vector3){w->mapCenter.x, seaY, w->mapCenter.z},
                                                 seaSpan, seaSpan, sc);
        MapProp_BuildOceanShoreField(&w->coastalSea, &w->ground, &w->cliff, w->mapCenter,
                                     w->mapWidth, w->mapDepth, seaY, seaSpan);
        MapProp_SetWaterTerrainSource(&w->coastalSea, MapWorld_CoastalBed, MapWorld_CoastalSurface, w);
    }
    if (cfg->terrainWaterMeshPath && cfg->terrainWaterMeshPath[0]) {
        MapWaterConfig wc = cfg->terrainWaterConfig;
        wc.center = (Vector3){wc.center.x * w->scaleXZ, wc.center.y * w->scaleY, wc.center.z * w->scaleXZ};
        wc.radiusX *= w->scaleXZ;
        wc.radiusZ *= w->scaleXZ;
        w->terrainWater = MapProp_CreateTerrainWater(cfg->terrainWaterMeshPath, wc);
        if (w->terrainWater.ready && (w->scaleXZ != 1.0f || w->scaleY != 1.0f)) {
            w->terrainWater.waterModel.transform = MatrixScale(w->scaleXZ, w->scaleY, w->scaleXZ);
            w->terrainWater.boundsCenter = (Vector3){
                w->terrainWater.boundsCenter.x * w->scaleXZ,
                w->terrainWater.boundsCenter.y * w->scaleY,
                w->terrainWater.boundsCenter.z * w->scaleXZ,
            };
            w->terrainWater.boundsRadius *= w->scaleXZ;
        }
        MapProp_SetWaterTerrainSource(&w->terrainWater, MapWorld_InteriorWaterBed, MapWorld_InteriorWaterSurface, w);
    }
    if (cfg->terrainLavaMeshPath && cfg->terrainLavaMeshPath[0]) {
        MapLavaConfig lc = cfg->terrainLavaConfig;
        lc.center = (Vector3){lc.center.x * w->scaleXZ, lc.center.y * w->scaleY, lc.center.z * w->scaleXZ};
        lc.radiusX *= w->scaleXZ;
        lc.radiusZ *= w->scaleXZ;
        lc.mapWidth = w->mapWidth;
        lc.mapDepth = w->mapDepth;
        w->terrainLava = MapProp_CreateTerrainLava(cfg->terrainLavaMeshPath, lc);
        if (w->terrainLava.ready && (w->scaleXZ != 1.0f || w->scaleY != 1.0f)) {
            w->terrainLava.model.transform = MatrixScale(w->scaleXZ, w->scaleY, w->scaleXZ);
            w->terrainLava.boundsCenter = (Vector3){
                w->terrainLava.boundsCenter.x * w->scaleXZ,
                w->terrainLava.boundsCenter.y * w->scaleY,
                w->terrainLava.boundsCenter.z * w->scaleXZ,
            };
            w->terrainLava.boundsRadius *= w->scaleXZ;
        }
    }
    if (cfg->terrainIceMeshPath && cfg->terrainIceMeshPath[0]) {
        MapIceConfig ic = cfg->terrainIceConfig;
        ic.center = (Vector3){ic.center.x * w->scaleXZ, ic.center.y * w->scaleY, ic.center.z * w->scaleXZ};
        ic.radiusX *= w->scaleXZ;
        ic.radiusZ *= w->scaleXZ;
        ic.mapWidth = w->mapWidth;
        ic.mapDepth = w->mapDepth;
        w->terrainIce = MapProp_CreateTerrainIce(cfg->terrainIceMeshPath, ic);
        if (w->terrainIce.ready && (w->scaleXZ != 1.0f || w->scaleY != 1.0f)) {
            w->terrainIce.model.transform = MatrixScale(w->scaleXZ, w->scaleY, w->scaleXZ);
            w->terrainIce.boundsCenter = (Vector3){
                w->terrainIce.boundsCenter.x * w->scaleXZ,
                w->terrainIce.boundsCenter.y * w->scaleY,
                w->terrainIce.boundsCenter.z * w->scaleXZ,
            };
            w->terrainIce.boundsRadius *= w->scaleXZ;
        }
    }

    // 4. Rocks & Ores
    if (cfg->rockItems && cfg->rockCount > 0) {
        w->rocks = MapProp_CreateRockSystem(cfg->rockDiffuse, cfg->rockNormal, cfg->rockRoughness,
                                            cfg->rockCount + 32);
        MapRockScaleConfig rCfg = cfg->rockScale;
        rCfg.scaleXZ = w->scaleXZ;
        rCfg.scaleY = w->scaleY;
        MapProp_PopulateScaledRockItems(&w->rocks, &w->ground, w->mapCenter,
                                        cfg->rockItems, cfg->rockCount, rCfg);
    }
    if (cfg->oreItems && cfg->oreCount > 0) {
        MapOrePlacement *scaledOres = (MapOrePlacement *)MemAlloc((unsigned int)cfg->oreCount * sizeof(*scaledOres));
        if (scaledOres) {
            const float rf = (cfg->oreRadiusScaleFactor > 0.0f) ? cfg->oreRadiusScaleFactor : 0.30f;
            const float hf = (cfg->oreHeightScaleFactor > 0.0f) ? cfg->oreHeightScaleFactor : 0.22f;
            for (int i = 0; i < cfg->oreCount; ++i) {
                scaledOres[i] = cfg->oreItems[i];
                scaledOres[i].position.x *= w->scaleXZ;
                scaledOres[i].position.z *= w->scaleXZ;
                scaledOres[i].radiusScale *= (1.0f + rf * (w->scaleXZ - 1.0f));
                scaledOres[i].heightScale *= (1.0f + hf * (w->scaleY - 1.0f));
            }
            w->ores = MapProp_CreateOreSystem(scaledOres, cfg->oreCount, &w->ground, w->mapCenter);
            MemFree(scaledOres);
        }
    }
    if (cfg->terrainWaterHasObstacles)
        MapWorld_UpdateWaterObstacles(w, w->mapCenter);

    // 5. Debris (Authored + Optional Shore-Band Grid / Random Scatter + Interactive Bed)
    {
        const float drawMax = (cfg->debrisDrawDistanceMax > 0.0f) ? cfg->debrisDrawDistanceMax : 75.0f;
        const float drawDist = (cfg->debrisDrawDistanceBase > 0.0f)
            ? fminf(cfg->debrisDrawDistanceBase * w->scaleXZ, drawMax) : drawMax;
        if (cfg->debrisHasRandomScatter) {
            const int cap = (w->scaleXZ > 1.5f) ? cfg->debrisRandomCapOw : cfg->debrisRandomCapMoba;
            MapDebrisPlacement *items = (cap > 0) ? (MapDebrisPlacement *)MemAlloc((unsigned int)cap * sizeof(*items)) : NULL;
            if (items) {
                MapDebrisScatterConfig sc = cfg->debrisRandomScatter;
                sc.targetCount = cap;
                sc.maxAttempts = cap * 2;
                sc.minGroundY = (cfg->hasCoastalSea ? (cfg->seaY * w->scaleY) : 0.0f) + cfg->debrisRandomScatter.minGroundY;
                const int count = MapProp_AppendScatteredDebris(
                    items, 0, cap, &w->ground, w->mapCenter, &w->dem,
                    w->shoreField, w->shoreFieldW, w->shoreFieldH, w->mapWidth, w->mapDepth, sc);
                w->debris = MapProp_CreateDebrisSystemEx(items, count, (MapDebrisConfig){
                    .ground = &w->ground, .worldCenter = w->mapCenter, .dem = &w->dem,
                    .scaleXZ = 1.0f, .style = cfg->debrisStyle,
                    .scatterChips = cfg->debrisScatterChips, .drawDistance = drawDist,
                });
                if (cfg->debrisInteractive) MapProp_EnableDebrisInteraction(&w->debris);
                MemFree(items);
            }
        } else if (cfg->debrisItems && cfg->debrisCount > 0) {
            if (cfg->debrisTintFreshLeaves || cfg->debrisUseShoreBandGrid) {
                const int extra = cfg->debrisUseShoreBandGrid ? cfg->debrisShoreGridExtraCap : 0;
                const int cap = cfg->debrisCount + extra;
                MapDebrisPlacement *items = (MapDebrisPlacement *)MemAlloc((unsigned int)cap * sizeof(*items));
                if (items) {
                    int count = cfg->debrisCount;
                    memcpy(items, cfg->debrisItems, (size_t)count * sizeof(*items));
                    if (cfg->debrisTintFreshLeaves) {
                        for (int i = 0; i < count; i += 3) {
                            if (items[i].type == MAP_DEBRIS_LEAF)
                                items[i].color = cfg->debrisFreshLeafColor;
                        }
                    }
                    if (cfg->debrisUseShoreBandGrid && w->shoreField) {
                        const float step = (cfg->debrisGridStep > 0.1f) ? cfg->debrisGridStep : 0.82f;
                        for (float z = cfg->debrisGridMinZ; z < cfg->debrisGridMaxZ && count < cap; z += step) {
                            for (float x = cfg->debrisGridMinX; x < cfg->debrisGridMaxX && count < cap; x += step) {
                                const float px = x + sinf(z * 3.7f + x * 1.9f) * 0.38f;
                                const float pz = z + cosf(x * 2.3f - z * 2.1f) * 0.38f;
                                const float shore = MapFlora_EvaluateSignedShore(
                                    w->shoreField, w->shoreFieldW, w->shoreFieldH,
                                    w->mapWidth, w->mapDepth, px * w->scaleXZ, pz * w->scaleXZ);
                                if (shore < cfg->debrisMinShore || shore > cfg->debrisMaxShore) continue;
                                Vector3 pos;
                                if (!MapProp_SampleGroundSurface(&w->ground, w->mapCenter,
                                                                 px * w->scaleXZ, pz * w->scaleXZ, &pos, NULL) ||
                                    pos.y < cfg->debrisMinGroundY * w->scaleY)
                                    continue;
                                items[count++] = (MapDebrisPlacement){
                                    .position = {px, 0.0f, pz},
                                    .rotationDeg = fmodf(px * 137.0f + pz * 83.0f, 360.0f),
                                    .scale = 1.05f + 0.54f * sinf(px * 7.1f + pz * 5.3f),
                                    .type = MAP_DEBRIS_PEBBLE,
                                };
                            }
                        }
                    }
                    w->debris = MapProp_CreateDebrisSystemEx(items, count, (MapDebrisConfig){
                        .ground = &w->ground, .worldCenter = w->mapCenter, .dem = &w->dem,
                        .scaleXZ = w->scaleXZ, .style = cfg->debrisStyle,
                        .scatterChips = cfg->debrisScatterChips, .drawDistance = drawDist,
                    });
                    if (cfg->debrisInteractive) MapProp_EnableDebrisInteraction(&w->debris);
                    MemFree(items);
                }
            } else {
                w->debris = MapProp_CreateDebrisSystemEx(cfg->debrisItems, cfg->debrisCount, (MapDebrisConfig){
                    .ground = &w->ground, .worldCenter = w->mapCenter, .dem = &w->dem,
                    .scaleXZ = w->scaleXZ, .style = cfg->debrisStyle,
                    .scatterChips = cfg->debrisScatterChips, .drawDistance = drawDist,
                });
                if (cfg->debrisInteractive) MapProp_EnableDebrisInteraction(&w->debris);
            }
        }
    }

    // 6. Prepare Tree Placements (Authored or Procedural)
    MapTreePlacement *treeScratch = NULL;
    int treeScratchCount = 0;
    if (cfg->authoredTrees && cfg->authoredTreeCount > 0) {
        treeScratch = (MapTreePlacement *)MemAlloc((unsigned int)cfg->authoredTreeCount * sizeof(*treeScratch));
        if (treeScratch) {
            for (int i = 0; i < cfg->authoredTreeCount; ++i) {
                treeScratch[i] = cfg->authoredTrees[i];
                treeScratch[i].position.x *= w->scaleXZ;
                treeScratch[i].position.z *= w->scaleXZ;
            }
            treeScratchCount = cfg->authoredTreeCount;
        }
    } else if (cfg->hasProceduralTrees && cfg->proceduralTreeMaxCount > 0) {
        treeScratch = (MapTreePlacement *)MemAlloc((unsigned int)cfg->proceduralTreeMaxCount * sizeof(*treeScratch));
        if (treeScratch) {
            MapTreeScatterConfig tc = cfg->proceduralTrees;
            tc.scaleXZ = w->scaleXZ;
            tc.margin = (tc.margin > 0.0f ? tc.margin : 16.0f) * w->scaleXZ;
            tc.arenaCenter = (Vector2){cfg->arenaCenter.x * w->scaleXZ, cfg->arenaCenter.y * w->scaleXZ};
            tc.arenaClearRadius *= w->scaleXZ;
            tc.minGroundY = (cfg->hasCoastalSea ? (cfg->seaY * w->scaleY) : 0.0f) + tc.minGroundY * (cfg->hasCoastalSea ? 1.0f : w->scaleY);
            tc.rocks = w->rocks.items;
            tc.rockCount = w->rocks.count;
            tc.clusterMinRadius *= w->scaleXZ;
            tc.clusterMaxRadius *= w->scaleXZ;

            Vector2 *scaledClusters = NULL;
            if (cfg->proceduralTreeClustersBase && cfg->proceduralTreeClusterCount > 0) {
                scaledClusters = (Vector2 *)MemAlloc((unsigned int)cfg->proceduralTreeClusterCount * sizeof(*scaledClusters));
                if (scaledClusters) {
                    for (int i = 0; i < cfg->proceduralTreeClusterCount; ++i) {
                        scaledClusters[i] = (Vector2){
                            cfg->proceduralTreeClustersBase[i].x * w->scaleXZ,
                            cfg->proceduralTreeClustersBase[i].y * w->scaleXZ,
                        };
                    }
                    tc.clusterCenters = scaledClusters;
                    tc.clusterCount = cfg->proceduralTreeClusterCount;
                }
            }
            treeScratchCount = MapFlora_GenerateTreePlacements(
                treeScratch, cfg->proceduralTreeMaxCount, &w->ground, w->mapCenter, &w->dem, tc);
            MemFree(scaledClusters);
        }
    }

    // 7. Flora (Unified Island OR Valley Mode)
    if (cfg->floraMode == MAP_WORLD_FLORA_ISLAND) {
        MapIslandFloraConfig ic = cfg->islandFlora;
        ic.dem = &w->dem;
        ic.ground = &w->ground;
        ic.scaleXZ = w->scaleXZ;
        ic.focus = (Vector2){w->floraWindowCenter.x, w->floraWindowCenter.z};
        ic.waterCenter = (Vector2){ic.waterCenter.x * w->scaleXZ, ic.waterCenter.y * w->scaleXZ};
        ic.shrubs.maxCount = (w->scaleXZ > 1.5f) ? cfg->islandShrubCountOw : cfg->islandShrubCountMoba;
        ic.shrubs.rocks = w->rocks.items;
        ic.shrubs.rockCount = w->rocks.count;
        ic.reeds.span = (Vector2){ic.reeds.span.x * w->scaleXZ, ic.reeds.span.y * w->scaleXZ};
        ic.style.groundEcology = &w->habitat;
        ic.style.editableGrass = true;
        ic.style.shadowDistance = (w->scaleXZ > 1.5f) ? 18.0f : (ic.style.shadowDistance > 0.0f ? ic.style.shadowDistance : 22.0f);

        MapWorldShelterCtx shelterCtx = {w, &cfg->rockShelter};
        if (cfg->rockShelter.enabled) {
            MapProp_BeginRockShelterIndex(w->rocks.items, w->rocks.count,
                                          cfg->rockShelter.shelterRadius,
                                          (Vector4){0.0f, 0.0f, w->mapWidth, w->mapDepth});
            ic.shelterFn = MapWorld_IslandShelterFn;
            ic.shelterCtx = &shelterCtx;
        }
        w->flora = MapFlora_CreateIsland(ic);
        if (cfg->rockShelter.enabled)
            MapProp_EndRockShelterIndex();
    } else if (cfg->floraMode == MAP_WORLD_FLORA_VALLEY) {
        MapWorld_BuildValleyFlora(w, treeScratch, treeScratchCount);
    }

    // 8. Build GPU Tree System
    if (treeScratch && treeScratchCount > 0) {
        const float tBase = (cfg->treeDrawDistanceBase > 0.0f) ? cfg->treeDrawDistanceBase : 150.0f;
        const float tMax = (cfg->treeDrawDistanceMax > 0.0f) ? cfg->treeDrawDistanceMax : 210.0f;
        w->trees = MapProp_CreateTreeSystem(treeScratch, treeScratchCount, &w->ground, w->mapCenter,
                                            fminf(tBase * w->scaleXZ, tMax));
        if (cfg->treeSnowCoverage >= 0.0f)
            MapProp_SetTreeSnowCoverage(&w->trees, cfg->treeSnowCoverage);
    }
    MemFree(treeScratch);

    // 9. Mist Volumes, Volcano Vents & Atmospheric Fluff
    if (cfg->mistVolumeCount > 0) {
        MapWorld_SpawnMistVolumes(w);
    } else if (cfg->volcanoVents && cfg->volcanoVentCount > 0) {
        FogVolume_ClearAll();
        if (!(w->skipMask & MAP_SKIP_FOGVOLUMES)) {
            MapVolcanoVent scaledVents[16];
            const int vCount = (cfg->volcanoVentCount > 16) ? 16 : cfg->volcanoVentCount;
            for (int i = 0; i < vCount; ++i) {
                scaledVents[i] = cfg->volcanoVents[i];
                scaledVents[i].position.x *= w->scaleXZ;
                scaledVents[i].position.z *= w->scaleXZ;
                scaledVents[i].position.y = MapDem_GetGroundHeight(&w->dem, &w->ground,
                                                                   scaledVents[i].position.x,
                                                                   scaledVents[i].position.z);
                scaledVents[i].radius *= (1.0f + 0.45f * (w->scaleXZ - 1.0f));
            }
            w->vents = MapProp_CreateVolcanoVentSystem(scaledVents, vCount);
        }
    }
    if (cfg->fluffCount > 0)
        w->fluff = MapProp_CreateFluffSystem(cfg->fluffCount, cfg->fluffSeed ? cfg->fluffSeed : 0x6a1f29u);

    // 10. Activate World Hooks & Capture Static Shadows
    w->ready = true;
    EnvShadow_SetMapCasterCallback(MapWorld_DrawShadowCasters, w);
    EnvShadow_InvalidateStaticCache();
    if (w->scaleXZ > 1.5f) {
        w->staticShadowCenter = w->floraWindowCenter;
        EnvShadow_InvalidateStaticCache();
    }
    MapWorld_CaptureStaticShadows(w);
    MapManager_SetZones(w->scaledZones, w->scaledZoneCount);
    MapWorld_RegisterDevLayers(w);
    MapManager_SetGrassEditSource(&w->flora, NULL);
    s_activeMotionWorld = w;
    MapManager_SetMotionObstacleQuery(MapWorld_ActiveMotionObstacleQuery);
}

void MapWorld_Update(MapWorldRuntime *w, float dt)
{
    if (!w || !w->ready || !w->config || !isfinite(dt) || dt < 0.0f)
        return;
    const MapWorldConfig *cfg = w->config;
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    MapProp_ResetNatureRenderStats();

    // Keep flora time and the wind cache in the same interaction update.
    MapProp_BeginNatureInteraction(camera.target, dt);
    MapProp_UpdateFloraSystem(&w->flora, camera.target, dt);
    MapProp_AddNatureWindVorticles(w->flora.time);
    if (w->hasPlayerInteractor && w->playerRadius > 0.01f) {
        MapProp_AddNatureInteractor(w->playerPos, 1.15f, 1.25f);
    }
    MapProp_EndNatureInteraction();

    if (w->trees.ready && !(hidden & MAP_DEV_LAYER_TREES))
        MapProp_PrepareTreeSystem(&w->trees, camera);
    if (cfg->terrainWaterHasObstacles)
        MapWorld_UpdateWaterObstacles(w, camera.target);

    if (cfg->enableRainToggle && IsKeyPressed(KEY_RIGHT_BRACKET)) {
        static const float kRainSteps[] = {0.0f, 0.5f, 1.0f, 2.0f};
        int cur = 0;
        for (int i = 0; i < 4; ++i) {
            if (fabsf(MapProp_GetRainTarget() - kRainSteps[i]) < 0.01f) cur = i;
        }
        MapProp_SetRain(kRainSteps[(cur + 1) % 4]);
    }
    if (cfg->enableRainToggle || MapProp_GetRain() > 0.001f || MapProp_GetRainTarget() > 0.001f)
        MapProp_UpdateRain(dt);
    if (cfg->initialSnowIntensity > 0.0f || MapProp_GetSnow() > 0.001f)
        MapProp_UpdateSnow(dt);

    if (w->coastalSea.ready) {
        MapProp_UpdateWaterSurface(&w->coastalSea, dt);
        if (!(w->skipMask & MAP_SKIP_WATER) && !(hidden & MAP_DEV_LAYER_WATER))
            MapProp_PrepareWaterSurface(&w->coastalSea);
    }
    if (w->terrainWater.ready) {
        MapProp_UpdateWaterSurface(&w->terrainWater, dt);
        if (!(w->skipMask & MAP_SKIP_WATER) && !(hidden & MAP_DEV_LAYER_WATER))
            MapProp_PrepareWaterSurface(&w->terrainWater);
    }
    if (w->vents.ready)
        MapProp_UpdateVolcanoVentSystem(&w->vents, camera.position, dt);
    if (w->fluff.ready && !(w->skipMask & MAP_SKIP_FLUFF)) {
        MapProp_UpdateFluffSystem(&w->fluff, camera.target, &w->ground, w->mapCenter,
                                  cfg->fluffMinGroundY * w->scaleY, dt);
    }

    const float focusR = (cfg->shadowFocusRadius > 1.0f) ? cfg->shadowFocusRadius : 22.0f;
    const float snap = (cfg->shadowSnapStep > 0.01f) ? cfg->shadowSnapStep : 0.25f;
    const float hystXZ = (cfg->shadowHystXZ > 0.01f) ? cfg->shadowHystXZ : 0.50f;
    const float hystY = (cfg->shadowHystY > 0.01f) ? cfg->shadowHystY : 0.50f;
    const float rMoba = (cfg->staticShadowRadiusMoba > 1.0f) ? cfg->staticShadowRadiusMoba : 110.0f;
    const float rOw = (cfg->staticShadowRadiusOw > 1.0f) ? cfg->staticShadowRadiusOw : 140.0f;
    unsigned int shadowSkip = w->skipMask;
    if (hidden & MAP_DEV_LAYER_SHADOWS) shadowSkip |= MAP_SKIP_SHADOWCASTERS;
    if (hidden & MAP_DEV_LAYER_ROCKS) shadowSkip |= MAP_SKIP_ROCKS;
    MapDem_UpdateShadowFocusAndStaticCacheEx(
        camera.target, &w->lastShadowFocus, &w->staticShadowCenter,
        focusR, snap, hystXZ, hystY,
        w->scaleXZ, w->mapCenter, (w->scaleXZ > 1.5f) ? rOw : rMoba,
        &w->rocks, w->ores.ready && !(hidden & MAP_DEV_LAYER_ROCKS) ? &w->ores : NULL, shadowSkip);
}

void MapWorld_Draw(MapWorldRuntime *w)
{
    if (!w || !w->ready || !w->config) return;
    const MapWorldConfig *cfg = w->config;
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    const float t = (float)fmod(MapProp_GetRenderTime(), 3600.0);
    MapProfile_Mark("map_setup");

    if (!(w->skipMask & MAP_SKIP_ROCKS) && !(hidden & MAP_DEV_LAYER_ROCKS) && w->rocks.ready)
        MapProp_DrawRockSystem(&w->rocks, false);
    if (w->ores.ready && !(hidden & MAP_DEV_LAYER_ROCKS))
        MapProp_DrawOreSystem(&w->ores, t);
    MapProfile_Mark("map_rocks");
    if (!(w->skipMask & MAP_SKIP_GROUND) && !(hidden & MAP_DEV_LAYER_TERRAIN) && w->ground.ready) {
        MapProp_PrepareGroundShader(&w->ground);
        MapProp_DrawGround(&w->ground, w->mapCenter);
    }
    MapProfile_Mark("map_ground");
    if (w->debris.ready && !(hidden & MAP_DEV_LAYER_DEBRIS))
        MapProp_DrawDebrisSystem(&w->debris, camera.position);
    MapProfile_Mark("map_debris");
    if (!(w->skipMask & MAP_SKIP_CLIFF) && !(hidden & MAP_DEV_LAYER_TERRAIN) && w->cliff.ready)
        MapProp_DrawCliffSkirt(&w->cliff, camera);
    if (!(w->skipMask & MAP_SKIP_WATER) && !(hidden & MAP_DEV_LAYER_WATER)) {
        if (w->terrainLava.ready)
            MapProp_DrawLavaSurface(&w->terrainLava, t);
        if (w->terrainIce.ready)
            MapProp_DrawIceSurface(&w->terrainIce, t);
    }
    MapProfile_Mark("map_cliff");
    if (!(w->skipMask & MAP_SKIP_FLORA) && w->flora.ready)
        MapProp_DrawFloraSystemWithSkipMask(&w->flora, w->skipMask);
    if (w->trees.ready && !(w->skipMask & MAP_SKIP_TREES) && !(hidden & MAP_DEV_LAYER_TREES))
        MapProp_DrawTreeSystem(&w->trees, w->flora.time, w->flora.windDirection, w->flora.windStrength);
    MapProfile_Mark("map_trees");
    if (!(w->skipMask & MAP_SKIP_CLOUDSEA) && !(hidden & MAP_DEV_LAYER_CLOUDS) && w->cloudSea.ready)
        MapProp_DrawCloudSea(&w->cloudSea, w->mapCenter, cfg->cloudSeaY * w->scaleY);
    MapProfile_Mark("map_clouds");
    if (!(w->skipMask & MAP_SKIP_SKY) && !(hidden & MAP_DEV_LAYER_SKY) && w->sky.ready)
        MapProp_DrawSkyDome(&w->sky);
    MapProfile_Mark("map_sky");
}

void MapWorld_DrawTransparent(MapWorldRuntime *w)
{
    if (!w || !w->ready || !w->config) return;
    const float t = (float)fmod(MapProp_GetRenderTime(), 3600.0);
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    if (!(w->skipMask & MAP_SKIP_CLOUDSEA) && !(hidden & (MAP_DEV_LAYER_CLOUDS | MAP_DEV_LAYER_FOG)) &&
        w->cloudSea.ready)
        MapProp_DrawIslandMist(&w->cloudSea, w->mapCenter);
    MapProfile_Mark("map_pre_water");
    if (!(w->skipMask & MAP_SKIP_WATER) && !(hidden & MAP_DEV_LAYER_WATER)) {
        if (w->coastalSea.ready)
            MapProp_DrawWaterOverlay(&w->coastalSea, t);
        if (w->terrainWater.ready)
            MapProp_DrawWaterOverlay(&w->terrainWater, t);
    }
    MapProfile_Mark("map_water");
    if (w->fluff.ready && !(w->skipMask & MAP_SKIP_FLUFF))
        MapProp_DrawFluffSystem(&w->fluff, camera);
    if (w->config->initialSnowIntensity > 0.0f || MapProp_GetSnow() > 0.001f)
        MapProp_DrawSnow(camera.target, camera, t);
    if (w->config->enableRainToggle || MapProp_GetRain() > 0.001f)
        MapProp_DrawRain(camera.target, t);
}

void MapWorld_Unload(MapWorldRuntime *w)
{
    if (!w) return;
    const MapWorldConfig *cfg = w->config;
    if (s_activeMotionWorld == w) {
        s_activeMotionWorld = NULL;
        MapManager_SetMotionObstacleQuery(NULL);
    }
    Wind_SetMacro(&w->prevWindMacro);
    if (cfg && cfg->useAtmoParticles)
        Atmosphere_SetMode(w->prevAtmoMode);
    ColorGradeLut_UseNeutral();
    PostFX_ClearMapProfile();
    Environment_ResetGroundBounceTint();
    Environment_SetSunIntensity(1.0f);
    MapProp_SetGroundBiomeProfile(NULL);
    MapProp_SetRockAridMode(0.0f);
    MapProp_SetRockVolcanicMode(0.0f);
    MapProp_SetRockAlpineMode(0.0f);
    MapProp_SetRockMetallicMode(0.0f);
    MapProp_SetCliffAridMode(0.0f);
    MapProp_SetCliffVolcanicMode(0.0f);
    MapProp_SetCliffAlpineMode(0.0f);
    MapProp_SetCliffMetallicMode(0.0f);
    MapProp_SetCliffSeaLevel(-999.0f);
    MapProp_SetGrassState(MAP_GRASS_STATE_LUSH, 0.0f);
    MapProp_SetSnow(0.0f);
    MapProp_SetRain(0.0f);

    if (!w->ready) return;

    EnvShadow_SetMapCasterCallback(NULL, NULL);
    EnvShadow_InvalidateStaticCache();
    Environment_SetCloudShadowConfig(NULL);
    VolumetricFog_SetDistantCoverage(1.0f);
    FogVolume_ClearAll();
    MapProp_ClearNatureInteraction();
    MapProp_SetGroundEcology(&w->ground, NULL);

    if (w->fluff.ready) MapProp_UnloadFluffSystem(&w->fluff);
    if (w->vents.ready) MapProp_UnloadVolcanoVentSystem(&w->vents);
    if (w->trees.ready) MapProp_UnloadTreeSystem(&w->trees);
    if (w->flora.ready) MapProp_UnloadFloraSystem(&w->flora);
    if (w->debris.ready) MapProp_UnloadDebrisSystem(&w->debris);
    if (w->ores.ready) MapProp_UnloadOreSystem(&w->ores);
    if (w->rocks.ready) MapProp_UnloadRockSystem(&w->rocks);
    if (w->terrainIce.ready) MapProp_UnloadIceSurface(&w->terrainIce);
    if (w->terrainLava.ready) MapProp_UnloadLavaSurface(&w->terrainLava);
    if (w->terrainWater.ready) MapProp_UnloadWaterSurface(&w->terrainWater);
    if (w->coastalSea.ready) MapProp_UnloadWaterSurface(&w->coastalSea);
    if (w->cliff.ready) MapProp_UnloadCliffSkirt(&w->cliff);
    if (w->cloudSea.ready) MapProp_UnloadCloudSea(&w->cloudSea);
    if (w->sky.ready) MapProp_UnloadSkyDome(&w->sky);
    if (w->ground.ready) MapProp_UnloadGround(&w->ground);
    MapDem_UnloadIsland(&w->dem);
    MapEcology_Unload(&w->habitat);

    MemFree(w->shoreField);
    w->shoreField = NULL;
    w->shoreFieldW = 0;
    w->shoreFieldH = 0;

#if !defined(__ANDROID__)
    EnvShadow_SetEnabled(w->shadowWasEnabled);
#endif
    w->lastShadowFocus = (Vector3){-9999.0f, 0.0f, -9999.0f};
    w->staticShadowCenter = (Vector3){-9999.0f, 0.0f, -9999.0f};
    w->playerPos = (Vector3){0};
    w->playerVel = (Vector3){0};
    w->playerRadius = 0.0f;
    w->hasPlayerInteractor = false;
    w->ready = false;
}

float MapWorld_GetGroundHeight(const MapWorldRuntime *w, float x, float z)
{
    if (!w || !w->ready) return 0.0f;
    return MapDem_GetGroundHeight(&w->dem, &w->ground, x, z);
}

bool MapWorld_SampleGroundSurface(const MapWorldRuntime *w, float x, float z,
                                  Vector3 *outPosition, Vector3 *outNormal)
{
    if (!w || !w->ready) return false;
    return MapDem_SampleGroundSurface(&w->dem, &w->ground, x, z, outPosition, outNormal);
}

bool MapWorld_GetWaterInfo(const MapWorldRuntime *w, float x, float z,
                           float *outSurfaceY, float *outWaterDepth)
{
    if (!w || !w->ready) return false;
    if (MapDem_GetWaterInfo(&w->dem, &w->ground, x, z, outSurfaceY, outWaterDepth))
        return true;
    if (w->coastalSea.ready && w->config && w->config->hasCoastalSea) {
        const float seaY = w->config->seaY * w->scaleY;
        const float gy = MapProp_SampleGroundHeight(&w->ground, w->mapCenter, x, z);
        if (isfinite(gy) && seaY > gy + 0.02f) {
            if (outSurfaceY) *outSurfaceY = seaY;
            if (outWaterDepth) *outWaterDepth = seaY - gy;
            return true;
        }
    }
    return false;
}

void MapWorld_SetWaterInteractor(MapWorldRuntime *w, Vector3 position, Vector3 velocity, float radius)
{
    if (!w || !w->ready) return;
    w->playerPos = position;
    w->playerVel = velocity;
    w->playerRadius = radius;
    w->hasPlayerInteractor = (radius > 0.05f);
    if (w->terrainWater.ready)
        MapDem_SetWaterInteractor(&w->dem, &w->ground, &w->terrainWater, position, velocity, radius);
    if (w->coastalSea.ready && w->config && w->config->hasCoastalSea) {
        const float seaY = w->config->seaY * w->scaleY;
        const float gy = MapProp_SampleGroundHeight(&w->ground, w->mapCenter, position.x, position.z);
        const float depth = seaY - gy;
        float submerged = 0.0f;
        if (depth > 0.05f && position.y < seaY + 0.25f)
            submerged = fminf(1.0f, fmaxf(0.0f, (seaY - position.y + 0.25f) / fmaxf(depth, 0.35f)));
        MapProp_SetWaterInteractor(&w->coastalSea, position, velocity, radius, submerged);
    }
}

void MapWorld_AddWaterRipple(MapWorldRuntime *w, Vector3 position, float radius, float intensity)
{
    if (!w || !w->ready) return;
    if (w->terrainWater.ready)
        MapDem_AddWaterRipple(&w->terrainWater, position, radius, intensity);
    if (w->coastalSea.ready)
        MapDem_AddWaterRipple(&w->coastalSea, position, radius, intensity);
}

void MapWorld_SetRain(MapWorldRuntime *w, float intensity)
{
    (void)w;
    MapProp_SetRain(intensity);
}

void MapWorld_ResolveCollision(const MapWorldRuntime *w, Vector3 *pos,
                               float agentRadius, float stepHeight, float *inOutGroundY)
{
    if (!w || !w->ready || !pos) return;
    if (w->rocks.ready)
        MapProp_ResolveRockSystemCollision(&w->rocks, pos, agentRadius, stepHeight, inOutGroundY);
    if (w->trees.ready)
        *pos = MapProp_ResolveTreeSystemCollision(&w->trees, *pos, agentRadius);
}

int MapWorld_CollectMotionObstacles(const MapWorldRuntime *w, Vector3 center, float radiusM,
                                    MotionObstacle *out, int capacity)
{
    if (!w || !w->ready) return 0;
    return MapProp_CollectRockMotionObstacles(&w->rocks, center, radiusM, out, capacity);
}
