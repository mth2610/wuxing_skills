#include "maps/toolkit/map_foliage_grid.h"

#include "raymath.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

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

static void BuildCell(MapFoliageGrid *grid, MapFoliageCell *cell, int cx, int cz)
{
    UnloadCell(cell);
    cell->cx = cx;
    cell->cz = cz;
    cell->occupied = true;

    const MapFoliageGridConfig *cfg = &grid->cfg;
    if (!cfg->sampleSurface || !grid->scratch || grid->scratchCap <= 0) return;

    const float cellSize = cfg->cellSize;
    const float spacing = fmaxf(cfg->spacing, 0.35f);
    const float minX = (float)cx * cellSize;
    const float minZ = (float)cz * cellSize;
    const float maxX = minX + cellSize;
    const float maxZ = minZ + cellSize;

    const int ix0 = (int)floorf(minX / spacing);
    const int iz0 = (int)floorf(minZ / spacing);
    const int ix1 = (int)ceilf(maxX / spacing);
    const int iz1 = (int)ceilf(maxZ / spacing);

    int count = 0;
    float minY = 1e30f;
    float maxY = -1e30f;
    const int cap = (cfg->maxTuftsPerCell > 0 && cfg->maxTuftsPerCell < grid->scratchCap)
        ? cfg->maxTuftsPerCell : grid->scratchCap;

    for (int iz = iz0; iz < iz1 && count < cap; ++iz) {
        for (int ix = ix0; ix < ix1 && count < cap; ++ix) {
            // Deterministic global seed from world grid indices (zero seam across cell boundaries)
            const uint32_t seed = cfg->worldSeed ^
                                  ((uint32_t)ix * 73856093u) ^
                                  ((uint32_t)iz * 19349663u);
            const float x = ((float)ix + 0.10f + 0.80f * FoliageHash01(seed + 1u)) * spacing;
            const float z = ((float)iz + 0.10f + 0.80f * FoliageHash01(seed + 2u)) * spacing;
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

            const float heightScale = 0.72f + 0.28f * density;
            const float h = Lerp(cfg->minHeight, cfg->maxHeight, FoliageHash01(seed + 4u)) * heightScale;
            const float r = Lerp(cfg->minRadius, cfg->maxRadius, FoliageHash01(seed + 5u));
            grid->scratch[count++] = (MapMeadowPlacement){
                .position = pos,
                .radius = r,
                .height = h,
                .rotationDeg = 360.0f * FoliageHash01(seed + 6u),
                .phase = FoliageHash01(seed + 7u),
            };
            if (pos.y < minY) minY = pos.y;
            if (pos.y + h > maxY) maxY = pos.y + h;
        }
    }

    cell->tuftCount = count;
    if (count > 0) {
        cell->meadow = MapProp_CreateMeadow(grid->scratch, count, cfg->style);
        cell->hasMeadow = cell->meadow.ready;
        cell->bounds = (BoundingBox){
            .min = {minX - 0.5f, minY - 0.5f, minZ - 0.5f},
            .max = {maxX + 0.5f, maxY + 0.5f, maxZ + 0.5f},
        };
    }
}

void MapFoliageGrid_Init(MapFoliageGrid *grid, const MapFoliageGridConfig *cfg)
{
    if (!grid || !cfg) return;
    MapFoliageGrid_Unload(grid);
    grid->cfg = *cfg;
    if (grid->cfg.cellSize < 8.0f) grid->cfg.cellSize = 32.0f;
    if (grid->cfg.halfExtentCells < 1) grid->cfg.halfExtentCells = 3;
    if (grid->cfg.halfExtentCells > 4) grid->cfg.halfExtentCells = 4;
    if (grid->cfg.spacing < 0.35f) grid->cfg.spacing = 1.05f;
    if (grid->cfg.maxTuftsPerCell <= 0) grid->cfg.maxTuftsPerCell = 1200;
    if (grid->cfg.minSlopeY <= 0.0f) grid->cfg.minSlopeY = 0.72f;
    if (grid->cfg.minHeight <= 0.0f) grid->cfg.minHeight = 0.24f;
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

typedef struct {
    int cx, cz, d2;
} PendingCell;

static int ComparePendingCell(const void *a, const void *b)
{
    return ((const PendingCell *)a)->d2 - ((const PendingCell *)b)->d2;
}

void MapFoliageGrid_Update(MapFoliageGrid *grid, Vector3 focus, int maxBuildsPerFrame)
{
    if (!grid || !grid->initialized) return;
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

    // 3. Time-sliced build (1 cell/frame during gameplay, unlimited when maxBuildsPerFrame <= 0).
    const int buildLimit = (maxBuildsPerFrame <= 0 || maxBuildsPerFrame > missingCount)
        ? missingCount : maxBuildsPerFrame;
    for (int i = 0; i < buildLimit; ++i) {
        const int slot = AcquireSlot(grid, centerCX, centerCZ);
        BuildCell(grid, &grid->cells[slot], missing[i].cx, missing[i].cz);
    }

    // 4. Prepare visible resident cells for GPU instancing.
    const float prepDist = (grid->cfg.style.drawDistance > 0.0f ? grid->cfg.style.drawDistance : 110.0f) + cellSize;
    const float prepDistSq = prepDist * prepDist;
    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
        MapFoliageCell *c = &grid->cells[i];
        if (!c->occupied || !c->hasMeadow) continue;
        const float midX = ((float)c->cx + 0.5f) * cellSize;
        const float midZ = ((float)c->cz + 0.5f) * cellSize;
        const float dx = focus.x - midX;
        const float dz = focus.z - midZ;
        if (dx * dx + dz * dz <= prepDistSq) {
            MapProp_PrepareMeadow(&c->meadow, (Vector3){0});
        }
    }
}

void MapFoliageGrid_Draw(MapFoliageGrid *grid, Vector3 eye, float timeSec,
                         Vector2 windDir, float windStrength)
{
    if (!grid || !grid->initialized) return;
    const float cellSize = grid->cfg.cellSize;
    const float maxDist = (grid->cfg.style.drawDistance > 0.0f ? grid->cfg.style.drawDistance : 110.0f) + cellSize;
    const float maxDistSq = maxDist * maxDist;

    for (int i = 0; i < MAP_FOLIAGE_GRID_MAX_CELLS; ++i) {
        MapFoliageCell *c = &grid->cells[i];
        if (!c->occupied || !c->hasMeadow) continue;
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
