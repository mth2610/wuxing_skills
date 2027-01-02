#include "maps/toolkit/map_foliage_grid.h"
#include "maps/map_manager.h"

#include "raymath.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static float FoliageNowMs(void)
{
    return (float)clock() * 1000.0f / (float)CLOCKS_PER_SEC;
}

static uint32_t FoliageHashU32(uint32_t v)
{
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    v ^= v >> 16;
    return v;
}

static float FoliageHash01(uint32_t v)
{
    return (float)(FoliageHashU32(v) & 0x00ffffffu) * (1.0f / 16777216.0f);
}

static void UnloadCell(MapFoliageCell *cell)
{
    if (!cell) return;
    if (cell->hasMeadow) MapProp_UnloadMeadow(&cell->meadow);
    memset(cell, 0, sizeof(*cell));
}

static int AcquireSlot(MapFoliageGrid *grid, int centerCX, int centerCZ)
{
    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
        if (!grid->cells[i].occupied) return i;
    }
    // At radius four the whole pool is needed. A corner inside the active
    // square can be farther away than a retained cell outside it.
    int best = 0;
    int bestDistSq = -1;
    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
        const int dx = grid->cells[i].cx - centerCX;
        const int dz = grid->cells[i].cz - centerCZ;
        if (abs(dx) <= grid->cfg.halfExtentCells && abs(dz) <= grid->cfg.halfExtentCells)
            continue;
        const int d2 = dx * dx + dz * dz;
        if (d2 > bestDistSq) {
            bestDistSq = d2;
            best = i;
        }
    }
    UnloadCell(&grid->cells[best]);
    return best;
}

static void BeginBuild(MapFoliageGrid *grid, MapFoliageCell *cell, int cx, int cz)
{
    UnloadCell(cell);
    cell->cx = cx;
    cell->cz = cz;
    cell->occupied = true;
    cell->building = true;
    cell->buildCount = 0;
    cell->buildMinY = 1e30f;
    cell->buildMaxY = -1e30f;
    cell->buildIx0 = cell->buildIx1 = 0;
    cell->buildIz0 = cell->buildIz1 = 0;
    cell->buildIx = cell->buildIz = 0;

    const MapFoliageGridConfig *cfg = &grid->cfg;
    if (!cfg->sampleSurface || !grid->scratch || grid->scratchCap <= 0) return;

    const float cellSize = cfg->cellSize;
    const float spacing = fmaxf(cfg->spacing, 0.35f);
    const float minX = (float)cx * cellSize;
    const float minZ = (float)cz * cellSize;
    const float maxX = minX + cellSize;
    const float maxZ = minZ + cellSize;

    cell->buildIx0 = (int)floorf(minX / spacing);
    cell->buildIz0 = (int)floorf(minZ / spacing);
    cell->buildIx1 = (int)ceilf(maxX / spacing);
    cell->buildIz1 = (int)ceilf(maxZ / spacing);
    cell->buildIx = cell->buildIx0;
    cell->buildIz = cell->buildIz0;
}

// Samples candidate rows until the cell is complete or the time budget is
// exhausted (budgetMs <= 0 = finish in one step, the legacy behavior).
// Returns true when the cell build is finished and the meadow is created.
static bool StepBuild(MapFoliageGrid *grid, MapFoliageCell *cell, float budgetMs)
{
    const MapFoliageGridConfig *cfg = &grid->cfg;
    const float cellSize = cfg->cellSize;
    const float spacing = fmaxf(cfg->spacing, 0.35f);
    const float minX = (float)cell->cx * cellSize;
    const float minZ = (float)cell->cz * cellSize;
    const float maxX = minX + cellSize;
    const float maxZ = minZ + cellSize;
    const int cap = (cfg->maxTuftsPerCell > 0 && cfg->maxTuftsPerCell < grid->scratchCap)
        ? cfg->maxTuftsPerCell : grid->scratchCap;

    const float startMs = budgetMs > 0.0f ? FoliageNowMs() : 0.0f;
    int ix = cell->buildIx;
    int iz = cell->buildIz;

    while (iz < cell->buildIz1 && cell->buildCount < cap) {
        while (ix < cell->buildIx1 && cell->buildCount < cap) {
            // Deterministic global seed from world grid indices (zero seam across cell boundaries)
            const uint32_t seed = cfg->worldSeed ^
                                  ((uint32_t)ix * 73856093u) ^
                                  ((uint32_t)iz * 19349663u);
            // Low-discrepancy R2 quasi-random jitter + organic cluster correlation breaks up
            // regular grid alignments and diagonal cross-hatch bands from elevated cameras.
            const float r2x = fmodf(fabsf((float)ix * 0.754877666f + (float)iz * 0.569840291f), 1.0f);
            const float r2z = fmodf(fabsf((float)ix * 0.569840291f + (float)iz * 0.324717957f), 1.0f);
            const float jx = 0.04f + 0.92f * (0.55f * FoliageHash01(seed + 1u) + 0.45f * r2x);
            const float jz = 0.04f + 0.92f * (0.55f * FoliageHash01(seed + 2u) + 0.45f * r2z);
            float x = ((float)ix + jx) * spacing;
            float z = ((float)iz + jz) * spacing;
            // Spatially coherent ~2.2m macro tuft cluster (correlated height, width & soft clumping)
            const int clX = (int)floorf(x * 0.45f);
            const int clZ = (int)floorf(z * 0.45f);
            const uint32_t clSeed = cfg->worldSeed ^
                                    ((uint32_t)clX * 2654435761u) ^
                                    ((uint32_t)clZ * 2246822519u);
            const float clCenterX = ((float)clX + 0.20f + 0.60f * FoliageHash01(clSeed + 11u)) * (1.0f / 0.45f);
            const float clCenterZ = ((float)clZ + 0.20f + 0.60f * FoliageHash01(clSeed + 13u)) * (1.0f / 0.45f);
            x = Clamp(Lerp(x, clCenterX, 0.16f), ((float)ix + 0.03f) * spacing, ((float)ix + 0.97f) * spacing);
            z = Clamp(Lerp(z, clCenterZ, 0.16f), ((float)iz + 0.03f) * spacing, ((float)iz + 0.97f) * spacing);
            ix++;
            if (x < minX || x >= maxX || z < minZ || z >= maxZ) continue;
            if (cfg->isExcluded && cfg->isExcluded(x, z, cfg->ctx)) continue;

            Vector3 pos = {0}, norm = {0, 1, 0};
            if (!cfg->sampleSurface(x, z, &pos, &norm, cfg->ctx)) continue;
            if (norm.y < cfg->minSlopeY) continue;

            float density = 1.0f;
            if (cfg->sampleDensity) {
                density = Clamp(cfg->sampleDensity(x, z, pos.y, norm, cfg->ctx), 0.0f, 1.0f);
                if (density <= 0.01f || FoliageHash01(seed + 3u) > density) continue;
            }
            if (grid->grassEditDensity < 1.0f && FoliageHash01(seed ^ 0x8789db4bu) >= grid->grassEditDensity)
                continue;

            const float clHeightMod = 0.80f + 0.42f * FoliageHash01(clSeed + 17u); // ~+-21% cluster height var
            const float clRadiusMod = 0.84f + 0.32f * FoliageHash01(clSeed + 19u); // ~+-16% cluster radius var
            const float heightScale = (0.80f + 0.20f * density) * clHeightMod;
            float h = Lerp(cfg->minHeight, cfg->maxHeight, FoliageHash01(seed + 4u)) * heightScale;
            float r = Lerp(cfg->minRadius, cfg->maxRadius, FoliageHash01(seed + 5u)) * clRadiusMod;
            MapGrassTier tier = MAP_GRASS_TIER_AUTO;
            if (cfg->sampleTier) {
                tier = cfg->sampleTier(x, z, pos.y, norm, density, cfg->ctx);
                if (tier >= MAP_GRASS_TIER_SHORT && tier <= MAP_GRASS_TIER_TALL) {
                    const MapGrassTierSpec defSpec = MapProp_DefaultGrassTierSpec(tier);
                    const MapGrassTierSpec ov = cfg->style.grassTiers[tier - 1];
                    const float tMinH = (ov.minBladeHeight > 0.0f) ? ov.minBladeHeight : defSpec.minBladeHeight;
                    const float tMaxH = (ov.maxBladeHeight > 0.0f) ? ov.maxBladeHeight : defSpec.maxBladeHeight;
                    h = Lerp(tMinH * 1.25f, tMaxH * 0.88f, FoliageHash01(seed + 4u))
                        * (0.90f + 0.10f * density) * (0.86f + 0.28f * FoliageHash01(clSeed + 17u));
                    if (tier == MAP_GRASS_TIER_SHORT)
                        r = Lerp(0.24f, 0.36f, FoliageHash01(seed + 5u)) * clRadiusMod;
                    else if (tier == MAP_GRASS_TIER_TALL)
                        r = Lerp(0.20f, 0.30f, FoliageHash01(seed + 5u)) * clRadiusMod;
                }
            }
            const float clusterPhase = FoliageHash01(clSeed + 23u);
            grid->scratch[cell->buildCount++] = (MapMeadowPlacement){
                .position = pos,
                .radius = r,
                .height = h,
                .rotationDeg = 360.0f * FoliageHash01(seed + 6u),
                .phase = 0.65f * clusterPhase + 0.35f * FoliageHash01(seed + 7u),
                .tier = (unsigned char)tier,
            };
            if (pos.y < cell->buildMinY) cell->buildMinY = pos.y;
            if (pos.y + h > cell->buildMaxY) cell->buildMaxY = pos.y + h;
        }
        ix = cell->buildIx0;
        iz++;
        if (budgetMs > 0.0f && iz < cell->buildIz1 && cell->buildCount < cap &&
            FoliageNowMs() - startMs >= budgetMs)
            break;
    }
    cell->buildIx = ix;
    cell->buildIz = iz;

    if (iz < cell->buildIz1 && cell->buildCount < cap)
        return false; // Budget exhausted; resume on a later Update.

    cell->building = false;
    cell->tuftCount = cell->buildCount;
    if (cell->buildCount > 0) {
        cell->meadow = MapProp_CreateMeadow(grid->scratch, cell->buildCount, cfg->style);
        cell->hasMeadow = cell->meadow.ready;
        cell->bounds = (BoundingBox){
            .min = {minX - 0.5f, cell->buildMinY - 0.5f, minZ - 0.5f},
            .max = {maxX + 0.5f, cell->buildMaxY + 0.5f, maxZ + 0.5f},
        };
    }
    return true;
}

void MapFoliageGrid_Init(MapFoliageGrid *grid, const MapFoliageGridConfig *cfg)
{
    if (!grid || !cfg) return;
    MapFoliageGrid_Unload(grid);
    grid->cfg = *cfg;
    grid->authoredGrassStyle = cfg->style;
    grid->grassEditDensity = 1.0f;
    if (grid->cfg.cellSize < 8.0f) grid->cfg.cellSize = 32.0f;
    if (grid->cfg.halfExtentCells < 1) grid->cfg.halfExtentCells = 3;
    if (grid->cfg.halfExtentCells > 4) grid->cfg.halfExtentCells = 4;
    if (grid->cfg.spacing < 0.35f) grid->cfg.spacing = 1.05f;
    if (grid->cfg.maxTuftsPerCell <= 0) grid->cfg.maxTuftsPerCell = 1200;
    if (grid->cfg.minSlopeY <= 0.0f) grid->cfg.minSlopeY = 0.72f;
    if (grid->cfg.minHeight <= 0.0f) grid->cfg.minHeight = 0.30f;
    if (grid->cfg.maxHeight < grid->cfg.minHeight) grid->cfg.maxHeight = grid->cfg.minHeight + 0.28f;
    if (grid->cfg.minRadius <= 0.0f) grid->cfg.minRadius = 0.19f;
    if (grid->cfg.maxRadius < grid->cfg.minRadius) grid->cfg.maxRadius = grid->cfg.minRadius + 0.14f;

    grid->scratchCap = grid->cfg.maxTuftsPerCell;
    grid->scratch = (MapMeadowPlacement *)malloc((size_t)grid->scratchCap * sizeof(MapMeadowPlacement));
    grid->initialized = (grid->scratch != NULL);
}

void MapFoliageGrid_Unload(MapFoliageGrid *grid)
{
    if (!grid) return;
    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
        if (grid->cells[i].occupied) UnloadCell(&grid->cells[i]);
    }
    free(grid->scratch);
    memset(grid, 0, sizeof(*grid));
}

void MapFoliageGrid_GetGrassEdits(const MapFoliageGrid *grid, MapGrassEditSettings *out)
{
    MapProp_GetMeadowEditDefaults(&grid->cfg.style, out);
    out->density = grid->grassEditDensity;
}

bool MapFoliageGrid_ApplyGrassEdits(MapFoliageGrid *grid, const MapGrassEditSettings *settings)
{
    if (!grid || !grid->initialized) return false;
    MapMeadowStyle style = grid->authoredGrassStyle;
    MapGrassEditSettings next, current;
    if (!MapProp_ResolveMeadowEdit(&style, settings, &next)) return false;
    MapFoliageGrid_GetGrassEdits(grid, &current);
    if (memcmp(&current, &next, sizeof(next)) == 0) return true;
    grid->cfg.style = style;
    grid->grassEditDensity = next.density;
    // Preserve scratch capacity and streaming configuration. Existing cells
    // are rebuilt nearest first under the normal per-frame streaming budget.
    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i)
        if (grid->cells[i].occupied) UnloadCell(&grid->cells[i]);
    return true;
}

typedef struct {
    int cx, cz, d2;
} PendingCell;

static int ComparePendingCell(const void *a, const void *b)
{
    return ((const PendingCell *)a)->d2 - ((const PendingCell *)b)->d2;
}

void MapFoliageGrid_Update(MapFoliageGrid *grid, Vector3 focus, int maxBuildsPerFrame)
{
    if (!grid || !grid->initialized || grid->grassEditDensity <= 0.0f) return;
    const float cellSize = grid->cfg.cellSize;
    const int R = grid->cfg.halfExtentCells;
    const int centerCX = (int)floorf(focus.x / cellSize);
    const int centerCZ = (int)floorf(focus.z / cellSize);

    // 1. Hysteresis eviction: free cells strictly outside (R + 1) ring.
    const int evictR = R + 1;
    const int width = 2 * R + 1;
    bool resident[MAP_FOLIAGE_GRID_MAX_CELLS] = {false};
    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
        if (!grid->cells[i].occupied) continue;
        const int dx = grid->cells[i].cx - centerCX;
        const int dz = grid->cells[i].cz - centerCZ;
        if (abs(dx) > evictR || abs(dz) > evictR) {
            UnloadCell(&grid->cells[i]);
        } else if (abs(dx) <= R && abs(dz) <= R) {
            // Empty excluded cells are resident too. Index them during eviction
            // instead of searching the whole pool for each requested coordinate.
            resident[(dz + R) * width + dx + R] = true;
        }
    }

    // 2. Collect missing cells inside [-R .. +R] and sort nearest-first.
    PendingCell missing[MAP_FOLIAGE_GRID_MAX_CELLS];
    int missingCount = 0;
    for (int dz = -R; dz <= R; ++dz) {
        for (int dx = -R; dx <= R; ++dx) {
            const int cx = centerCX + dx;
            const int cz = centerCZ + dz;
            if (!resident[(dz + R) * width + dx + R]) {
                missing[missingCount++] = (PendingCell){cx, cz, dx * dx + dz * dz};
            }
        }
    }
    if (missingCount > 1) {
        qsort(missing, (size_t)missingCount, sizeof(missing[0]), ComparePendingCell);
    }

    // 3. Time-sliced build. maxBuildsPerFrame caps completed cells (<= 0 =
    // unlimited warm-up). When cfg.buildBudgetMs > 0, sampling is sliced by
    // rows so one call costs at most ~budgetMs (+ one row) of CPU; an
    // unfinished cell resumes on later calls and is cancelled if focus moves
    // it out of the active ring.
    const int buildLimit = (maxBuildsPerFrame <= 0 || maxBuildsPerFrame > missingCount)
        ? missingCount : maxBuildsPerFrame;
    const float budgetMs = maxBuildsPerFrame > 0 ? grid->cfg.buildBudgetMs : 0.0f;
    const float startMs = FoliageNowMs();
    int builds = 0;
    int nextMissing = 0;
    while (builds < buildLimit) {
        MapFoliageCell *building = NULL;
        for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
            if (grid->cells[i].occupied && grid->cells[i].building) { building = &grid->cells[i]; break; }
        }
        if (building) {
            const int bdx = building->cx - centerCX;
            const int bdz = building->cz - centerCZ;
            if (abs(bdx) > R || abs(bdz) > R) {
                UnloadCell(building);
                building = NULL;
            }
        }
        if (!building) {
            if (nextMissing >= missingCount) break;
            if (budgetMs > 0.0f && builds > 0 && FoliageNowMs() - startMs >= budgetMs) break;
            const int slot = AcquireSlot(grid, centerCX, centerCZ);
            building = &grid->cells[slot];
            BeginBuild(grid, building, missing[nextMissing].cx, missing[nextMissing].cz);
            nextMissing++;
        }
        float remain = 0.0f;
        if (budgetMs > 0.0f) {
            remain = budgetMs - (FoliageNowMs() - startMs);
            if (remain <= 0.0f && builds > 0) break;
            if (remain <= 0.0f) remain = budgetMs; // first cell always gets a slice
        }
        if (!StepBuild(grid, building, remain)) break; // Budget exhausted mid-cell.
        builds++;
        if (budgetMs > 0.0f && FoliageNowMs() - startMs >= budgetMs) break;
    }

    // 4. Prepare visible resident cells for GPU instancing.
    const float prepDist = (grid->cfg.style.drawDistance > 0.0f ? grid->cfg.style.drawDistance : 110.0f) * 1.17f + 2.0f;
    const float prepDistSq = prepDist * prepDist;
    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
        MapFoliageCell *c = &grid->cells[i];
        if (!c->occupied || !c->hasMeadow || c->tuftCount <= 0) continue;
        const float dx = focus.x - Clamp(focus.x, c->bounds.min.x, c->bounds.max.x);
        const float dz = focus.z - Clamp(focus.z, c->bounds.min.z, c->bounds.max.z);
        if (dx * dx + dz * dz <= prepDistSq) {
            MapProp_PrepareMeadow(&c->meadow, (Vector3){0});
        }
    }
}

void MapFoliageGrid_Draw(MapFoliageGrid *grid, Vector3 eye, float timeSec,
                         Vector2 windDir, float windStrength)
{
    if (!grid || !grid->initialized) return;
    // dx/dz measures exact distance to the cell's closest AABB corner; only pad for the +/-14%
    // macro distance warp in NatureHybridDist (no extra +cellSize overshoot that dispatches empty cells).
    const float maxDist = (grid->cfg.style.drawDistance > 0.0f ? grid->cfg.style.drawDistance : 110.0f) * 1.17f + 2.0f;
    const float maxDistSq = maxDist * maxDist;

    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
        MapFoliageCell *c = &grid->cells[i];
        if (!c->occupied || !c->hasMeadow || c->tuftCount <= 0) continue;
        const float dx = eye.x - Clamp(eye.x, c->bounds.min.x, c->bounds.max.x);
        const float dz = eye.z - Clamp(eye.z, c->bounds.min.z, c->bounds.max.z);
        if (dx * dx + dz * dz > maxDistSq) continue;
        if (!MapProp_IsBoxVisible(c->bounds)) continue;
        MapProp_DrawMeadow(&c->meadow, (Vector3){0}, timeSec, windDir, windStrength);
    }
}

void MapFoliageGrid_DrawShadowCasters(MapFoliageGrid *grid, Vector3 shadowFocus,
                                      float shadowExtent, float timeSec,
                                      Vector2 windDir, float windStrength)
{
    if (!grid || !grid->initialized) return;
    const float reach = shadowExtent + grid->cfg.cellSize * 0.5f;
    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
        MapFoliageCell *c = &grid->cells[i];
        if (!c->occupied || !c->hasMeadow) continue;
        if (c->bounds.max.x < shadowFocus.x - reach || c->bounds.min.x > shadowFocus.x + reach ||
            c->bounds.max.z < shadowFocus.z - reach || c->bounds.min.z > shadowFocus.z + reach)
            continue;
        MapProp_DrawMeadowShadowCasters(&c->meadow, (Vector3){0}, timeSec, windDir, windStrength);
    }
}

int MapFoliageGrid_GetActiveCellCount(const MapFoliageGrid *grid)
{
    if (!grid || !grid->initialized) return 0;
    int n = 0;
    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
        if (grid->cells[i].occupied) n++;
    }
    return n;
}

int MapFoliageGrid_GetResidentTuftCount(const MapFoliageGrid *grid)
{
    if (!grid || !grid->initialized) return 0;
    int total = 0;
    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
        if (grid->cells[i].occupied) total += grid->cells[i].tuftCount;
    }
    return total;
}
