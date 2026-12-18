"""Verify MapFoliageGrid O(1) sliding cell pool, time-sliced builds, hysteresis eviction, and determinism."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
GRID_H = (ROOT / "maps/toolkit/map_foliage_grid.h").read_text()
GRID_C = (ROOT / "maps/toolkit/map_foliage_grid.c").read_text()


def strip_local_includes(src: str) -> str:
    return "\n".join(line for line in src.splitlines() if not line.startswith('#include "'))


STUBS = r"""
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float x, y; } Vector2;
typedef struct { float x, y, z; } Vector3;
typedef struct { Vector3 min, max; } BoundingBox;
typedef struct { Vector3 position; float radius, height, rotationDeg, phase; } MapMeadowPlacement;
typedef struct { float drawDistance; } MapMeadowStyle;
typedef struct { bool ready; int count; } MapMeadowSurface;

static float Clamp(float v, float lo, float hi) { return fmaxf(lo, fminf(v, hi)); }
static float Lerp(float a, float b, float t) { return a + (b - a) * t; }

static int s_creates = 0, s_unloads = 0, s_prepares = 0, s_draws = 0;

static MapMeadowSurface MapProp_CreateMeadow(const MapMeadowPlacement *p, int count, MapMeadowStyle style) {
    (void)p; (void)style;
    s_creates++;
    return (MapMeadowSurface){.ready = count > 0, .count = count};
}
static void MapProp_UnloadMeadow(MapMeadowSurface *m) { if (m && m->ready) { s_unloads++; m->ready = false; } }
static void MapProp_PrepareMeadow(MapMeadowSurface *m, Vector3 o) { (void)m; (void)o; s_prepares++; }
static void MapProp_DrawMeadow(const MapMeadowSurface *m, Vector3 o, float t, Vector2 w, float s) {
    (void)m; (void)o; (void)t; (void)w; (void)s; s_draws++;
}
static void MapProp_DrawMeadowShadowCasters(const MapMeadowSurface *m, Vector3 o, float t, Vector2 w, float s) {
    (void)m; (void)o; (void)t; (void)w; (void)s;
}
static bool MapProp_IsBoxVisible(BoundingBox b) { (void)b; return true; }
"""

TEST_MAIN = r"""
static bool FlatSurface(float x, float z, Vector3 *p, Vector3 *n, void *ctx) {
    (void)ctx;
    *p = (Vector3){x, 12.0f, z};
    *n = (Vector3){0.0f, 1.0f, 0.0f};
    return true;
}

static bool CourtyardExcluded(float x, float z, void *ctx) {
    (void)ctx;
    // Exclude an entire 32x32 cell at [0..32] x [0..32]
    return x >= 0.0f && x < 32.0f && z >= 0.0f && z < 32.0f;
}

int main(void) {
    MapFoliageGrid grid = {0};
    MapFoliageGrid_Init(&grid, &(MapFoliageGridConfig){
        .cellSize = 32.0f,
        .halfExtentCells = 2, // 5x5 = 25 active cells
        .spacing = 4.0f,
        .maxTuftsPerCell = 128,
        .minSlopeY = 0.7f,
        .minHeight = 0.25f, .maxHeight = 0.55f,
        .minRadius = 0.2f, .maxRadius = 0.35f,
        .worldSeed = 12345u,
        .style = {.drawDistance = 90.0f},
        .sampleSurface = FlatSurface,
        .isExcluded = CourtyardExcluded,
    });

    // 1. Time-sliced build: 1 cell per frame
    MapFoliageGrid_Update(&grid, (Vector3){16.0f, 12.0f, 16.0f}, 1);
    assert(MapFoliageGrid_GetActiveCellCount(&grid) == 1);
    // Center cell (0,0) is completely excluded -> 0 tufts, still marked occupied so it won't rebuild!
    assert(MapFoliageGrid_GetResidentTuftCount(&grid) == 0);

    // 2. Warm-up remaining cells in 5x5 ring
    MapFoliageGrid_Update(&grid, (Vector3){16.0f, 12.0f, 16.0f}, 0);
    assert(MapFoliageGrid_GetActiveCellCount(&grid) == 25);
    const int tuftsAtOrigin = MapFoliageGrid_GetResidentTuftCount(&grid);
    assert(tuftsAtOrigin > 0);
    const int createsAfterWarmup = s_creates;

    // 3. Teleport 3 km away to Thành Lam Kinh -> old 25 cells evict, new 25 cells build
    MapFoliageGrid_Update(&grid, (Vector3){2970.0f, 13.0f, 170.0f}, 0);
    assert(MapFoliageGrid_GetActiveCellCount(&grid) == 25);
    assert(s_unloads == createsAfterWarmup); // every old meadow unloaded!

    // 4. Return to origin -> deterministic identical tuft count!
    MapFoliageGrid_Update(&grid, (Vector3){16.0f, 12.0f, 16.0f}, 0);
    assert(MapFoliageGrid_GetActiveCellCount(&grid) == 25);
    assert(MapFoliageGrid_GetResidentTuftCount(&grid) == tuftsAtOrigin);

    MapFoliageGrid_Draw(&grid, (Vector3){16.0f, 12.0f, 16.0f}, 1.0f, (Vector2){1.0f, 0.0f}, 0.1f);
    assert(s_draws > 0);

    // Fill the 9x9 pool and cross a negative cell boundary. Exactly one
    // column must change, with no repeated corner builds on a steady camera.
    grid.cfg.halfExtentCells = 4;
    MapFoliageGrid_Update(&grid, (Vector3){16,12,16}, 0);
    assert(MapFoliageGrid_GetActiveCellCount(&grid) == 81);
    const int full = s_creates;
    for (int i = 0; i < 9; ++i)
        MapFoliageGrid_Update(&grid, (Vector3){-1,12,16}, 1);
    assert(s_creates == full + 9);
    for (int i = 0; i < 81; ++i) {
        assert(abs(grid.cells[i].cx + 1) <= 4 && abs(grid.cells[i].cz) <= 4);
    }
    MapFoliageGrid_Update(&grid, (Vector3){-1,12,16}, 0);
    assert(s_creates == full + 9);

    MapFoliageGrid_Unload(&grid);
    assert(MapFoliageGrid_GetActiveCellCount(&grid) == 0);
    assert(s_creates == s_unloads); // zero leaks!
    printf("test_foliage_grid: ALL CHECKS PASSED\n");
    return 0;
}
"""


def main():
    src = "\n".join([STUBS, strip_local_includes(GRID_H), strip_local_includes(GRID_C), TEST_MAIN])
    with tempfile.TemporaryDirectory(prefix="wuxing-foliage-grid-") as tmp:
        c_file = Path(tmp) / "test_foliage_grid.c"
        exe = Path(tmp) / "test_foliage_grid"
        c_file.write_text(src, encoding="utf-8")
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", str(c_file), "-lm", "-o", str(exe)], check=True)
        res = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
        print(res.stdout.strip())


if __name__ == "__main__":
    main()
