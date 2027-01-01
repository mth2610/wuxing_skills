#ifndef MAP_FOLIAGE_GRID_H
#define MAP_FOLIAGE_GRID_H

#include "maps/toolkit/map_props.h"
#include "raylib.h"

#include <stdbool.h>
#include <stdint.h>

#define MAP_FOLIAGE_GRID_MAX_CELLS 81

typedef bool  (*MapFoliageGridSurfaceFn)(float x, float z, Vector3 *outPos, Vector3 *outNormal, void *ctx);
typedef bool  (*MapFoliageGridExcludedFn)(float x, float z, void *ctx);
typedef float (*MapFoliageGridDensityFn)(float x, float z, float y, Vector3 normal, void *ctx);
typedef MapGrassTier (*MapFoliageGridTierFn)(float x, float z, float y, Vector3 normal, float density, void *ctx);

typedef struct {
    float                cellSize;          // World meters per cell (e.g. 32.0f)
    int                  halfExtentCells;   // Active ring radius in cells (3 -> 7x7 = 49 cells)
    float                spacing;           // World meters between candidate tufts (e.g. 1.05f)
    int                  maxTuftsPerCell;   // Hard cap per cell (e.g. 1100)
    float                buildBudgetMs;     // >0: max CPU ms of cell building per Update call (sampled in row slices; 0 = legacy count-only slicing)
    float                minSlopeY;         // Minimum ground normal.y (e.g. 0.72f)
    float                minHeight;         // Minimum blade height (e.g. 0.24f)
    float                maxHeight;         // Maximum blade height (e.g. 0.56f)
    float                minRadius;         // Minimum clump radius (e.g. 0.19f)
    float                maxRadius;         // Maximum clump radius (e.g. 0.35f)
    uint32_t             worldSeed;         // Deterministic global seed
    MapMeadowStyle       style;             // Shared botanical style across entire world
    MapFoliageGridSurfaceFn  sampleSurface;
    MapFoliageGridExcludedFn isExcluded;
    MapFoliageGridDensityFn  sampleDensity;     // Optional 0..1 continuous world habitat multiplier
    MapFoliageGridTierFn     sampleTier;        // Optional 3-tier grass classifier (Short/Medium/Tall)
    void                *ctx;
} MapFoliageGridConfig;

typedef struct {
    int              cx, cz;
    bool             occupied;
    bool             hasMeadow;
    MapMeadowSurface meadow;
    BoundingBox      bounds;
    int              tuftCount;
    // In-progress time-sliced build (single builder at a time; scratch-owned).
    bool             building;
    int              buildCount;
    int              buildIx0, buildIz0, buildIx1, buildIz1;
    int              buildIx, buildIz;
    float            buildMinY, buildMaxY;
} MapFoliageCell;

typedef struct MapFoliageGrid {
    MapFoliageGridConfig cfg;
    MapFoliageCell       cells[MAP_FOLIAGE_GRID_MAX_CELLS];
    MapMeadowPlacement  *scratch;
    int                  scratchCap;
    bool                 initialized;
    MapMeadowStyle       authoredGrassStyle;
    float                grassEditDensity;
} MapFoliageGrid;

void MapFoliageGrid_Init(MapFoliageGrid *grid, const MapFoliageGridConfig *cfg);
void MapFoliageGrid_Unload(MapFoliageGrid *grid);
void MapFoliageGrid_GetGrassEdits(const MapFoliageGrid *grid, struct MapGrassEditSettings *out);
bool MapFoliageGrid_ApplyGrassEdits(MapFoliageGrid *grid, const struct MapGrassEditSettings *settings);

// Updates the sliding ring around `focus`, building at most `maxBuildsPerFrame`
// new cells (<= 0 means unlimited, useful for initial warm-up).
void MapFoliageGrid_Update(MapFoliageGrid *grid, Vector3 focus, int maxBuildsPerFrame);

void MapFoliageGrid_Draw(MapFoliageGrid *grid, Vector3 eye, float timeSec,
                         Vector2 windDir, float windStrength);
void MapFoliageGrid_DrawShadowCasters(MapFoliageGrid *grid, Vector3 shadowFocus,
                                      float shadowExtent, float timeSec,
                                      Vector2 windDir, float windStrength);

int  MapFoliageGrid_GetActiveCellCount(const MapFoliageGrid *grid);
int  MapFoliageGrid_GetResidentTuftCount(const MapFoliageGrid *grid);

#endif // MAP_FOLIAGE_GRID_H
