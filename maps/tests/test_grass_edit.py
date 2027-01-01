"""Exercise Open World grass preview transactions without allocating GPU resources."""
from pathlib import Path
import subprocess
import tempfile

from test_grass_blade_bounds import ROOT, RAYLIB_STUB, extract_function, extract_typedef


toolkit = ROOT / "maps/toolkit"
header = (toolkit / "map_props.h").read_text()
meadow = (toolkit / "map_props_meadow.inl").read_text()
props = (toolkit / "map_props.c").read_text()
manager = (ROOT / "maps/map_manager.h").read_text()
declarations = [
    header[header.index("#define MAP_GRASS_BLADE_MIN_HEIGHT_DEFAULT"):header.index("typedef struct", header.index("#define MAP_GRASS_BLADE_MIN_HEIGHT_DEFAULT"))],
    manager[manager.index("#define MAP_GRASS_EDIT_TIER_COUNT"):manager.index("unsigned int MapManager_GetGrassEditTierMask")],
    *(extract_typedef(header, name) for name in ("MapGrassTier", "MapMeadowGrowthForm", "MapGrassState",
                                                  "MapGrassTierSpec", "MapMeadowPlacement", "MapMeadowStyle")),
    extract_function(header, "MapProp_DefaultGrassTierSpec"),
    extract_function(meadow, "Nature_ResolveTierSpec"),
    extract_function(meadow, "Nature_ResolveBladeBounds"),
    extract_function(props, "Nature_HashU32"),
    extract_function(props, "Nature_Hash01"),
]

stubs = r'''
#define RL_MALLOC malloc
#define RL_CALLOC calloc
#define RL_FREE free
typedef struct { bool ready; int id; } MapMeadowSurface;
typedef struct { float dryness; } MapGrassCondition;
typedef struct {
    MapMeadowSurface valleyMeadow;
    int valleyGrassCount;
    struct MapFloraGrassEdit *grassEdit;
} MapFloraSystem;

static bool failCreate;
static int nextId = 1;
static int poppedId;
static MapGrassCondition grassCondition = {0.4f};
static MapGrassCondition MapProp_GetGrassCondition(void) { return grassCondition; }
static void MapProp_SetGrassCondition(MapGrassCondition c) { grassCondition = c; }
static MapMeadowSurface MapProp_CreateMeadow(const MapMeadowPlacement *roots, int count, MapMeadowStyle style)
{
    grassCondition.dryness = 0.0f;
    for (int i = 0; i < count; ++i)
        assert((style.placementSeeds ? style.placementSeeds[i] : (unsigned int)i) == (unsigned int)roots[i].position.x);
    return failCreate ? (MapMeadowSurface){0} : (MapMeadowSurface){true, nextId++};
}
static void MapProp_UnloadMeadow(MapMeadowSurface *surface) { poppedId = surface->id; }
'''

checks = r'''
int main(void)
{
    MapMeadowStyle style = {.growthForm = MAP_MEADOW_GROWTH_GRASS, .useGrassTiers = true};
    MapMeadowPlacement roots[4096] = {0};
    for (int i = 0; i < 4096; ++i) roots[i].position.x = (float)i;
    MapFloraSystem flora = {.valleyMeadow = {true, 77}, .valleyGrassCount = 4096};
    flora.grassEdit = Flora_CreateGrassEdit(roots, 4096, style);
    assert(flora.grassEdit && MapProp_GetMeadowEditTierMask(&style) == 7u);

    MapGrassEditSettings defaults, request, current;
    MapProp_GetMeadowEditDefaults(&style, &defaults);
    request = defaults;
    request.density = 0.48f;
    request.tiers[0].minHeight = 5.0f;
    request.tiers[0].maxWidth = 3.0f;

    failCreate = true;
    assert(!MapProp_ApplyFloraGrassEdit(&flora, &request));
    assert(flora.valleyGrassCount == 4096 && flora.valleyMeadow.id == 77 && poppedId == 0);
    assert(grassCondition.dryness == 0.4f);
    failCreate = false;

    assert(MapProp_ApplyFloraGrassEdit(&flora, &request));
    const int thinned = flora.valleyGrassCount;
    assert(thinned > 1850 && thinned < 2100 && poppedId == 77);
    MapProp_GetFloraGrassEditSettings(&flora, &current);
    assert(current.tiers[0].maxHeight <= MAP_GRASS_SHORT_HEIGHT_HARD_MAX);
    assert(current.tiers[0].maxWidth <= MAP_GRASS_SHORT_WIDTH_HARD_MAX);

    request.density = 0.0f;
    assert(MapProp_ApplyFloraGrassEdit(&flora, &request));
    assert(flora.valleyGrassCount == 0 && !flora.valleyMeadow.ready);
    request.density = 0.48f;
    assert(MapProp_ApplyFloraGrassEdit(&flora, &request) && flora.valleyGrassCount == thinned);
    assert(MapProp_ApplyFloraGrassEdit(&flora, &defaults) && flora.valleyGrassCount == 4096);
    Flora_DestroyGrassEdit(flora.grassEdit);

    style.growthForm = MAP_MEADOW_GROWTH_ALPINE_MAT;
    assert(MapProp_GetMeadowEditTierMask(&style) == 2u);
    MapProp_GetMeadowEditDefaults(&style, &defaults);
    assert(defaults.tiers[1].maxHeight == 0.50f);
    defaults.tiers[1].maxHeight = NAN;
    assert(!MapProp_ResolveMeadowEdit(&style, &defaults, &current));
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="grass-edit-") as directory:
    path = Path(directory)
    (path / "raylib.h").write_text(RAYLIB_STUB)
    c = path / "edit.c"
    c.write_text('\n'.join((
        '#include "raylib.h"\n#include <assert.h>\n#include <stdbool.h>\n#include <stdint.h>\n#include <math.h>\n#include <stdlib.h>\n#include <string.h>',
        *declarations, stubs, (toolkit / "map_props_grass_edit.inl").read_text(), checks,
    )))
    subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", str(c), "-lm", "-o", str(path / "edit")], check=True)
    subprocess.run([str(path / "edit")], check=True)
    print("Grass preview preserves authored roots and bounds across apply, failure and reset")
