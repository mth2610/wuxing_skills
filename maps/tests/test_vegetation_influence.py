"""Check the production ecology queries against their linear fallbacks."""
from pathlib import Path
import os
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
TOOLKIT = ROOT / "maps/toolkit"


def excerpt(file, first, last):
    source = (TOOLKIT / file).read_text()
    start = source.index(first)
    return source[start:source.index(last, start)]


STUB = r"""
#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {float x, y;} Vector2;
typedef struct {float x, y, z;} Vector3;
typedef struct {float x, y, z, w;} Vector4;
typedef struct {Vector3 center; Vector2 radius;} MapFloraFlowerCluster;
typedef struct {Vector3 position; float radiusScale;} MapRockItem;
typedef struct {Vector3 position; float scaleXZ, dryness;} MapTreePlacement;
typedef struct {Vector3 position; float scaleXZ;} MapShrubPlacement;
static int failAllocation;
static void *testCalloc(size_t n, size_t bytes) {
    return failAllocation == 1 ? NULL : calloc(n, bytes);
}
static void *testMalloc(size_t bytes) {
    return failAllocation == 2 ? NULL : malloc(bytes);
}
#define RL_CALLOC testCalloc
#define RL_MALLOC testMalloc
#define RL_FREE free

static float MapMath_SmoothStep01(float lo, float hi, float x) {
    float t = fminf(1, fmaxf(0, (x - lo) / (hi - lo)));
    return t * t * (3 - 2 * t);
}
"""

MAIN = r"""
enum { PLACEMENTS = 81, QUERIES = 37200 };
static MapFloraFlowerCluster flowers[PLACEMENTS];
static MapRockItem rocks[PLACEMENTS];
static MapTreePlacement trees[PLACEMENTS];
static MapShrubPlacement shrubs[PLACEMENTS];
static float expected[QUERIES][7];

static void Sample(int i, float out[7]) {
    const float x = (i % 300) * 0.75f - 112.5f;
    const float z = (i / 300) * 1.3f - 80.0f;
    out[0] = MapFlora_EvaluateFlowerUnderstorey(x, z, flowers, PLACEMENTS);
    out[1] = MapFlora_EvaluateFlowerSuppression(x, z, flowers, PLACEMENTS);
    out[2] = MapProp_EvaluateRockSuppression(x, z, rocks, PLACEMENTS);
    MapFlora_EvaluateTreeUnderstorey(x, z, trees, PLACEMENTS, out + 3, out + 4, out + 5);
    out[6] = MapFlora_EvaluateShrubUnderstorey(x, z, shrubs, PLACEMENTS);
}

int main(void) {
    for (int i = 0; i < PLACEMENTS; ++i) {
        const float x = (i * 29 % 169) - 83.25f;
        const float z = (i * 37 % 117) - 56.65f;
        flowers[i] = (MapFloraFlowerCluster){{x,0,z}, {4 + i % 21, 15 - i % 16}};
        rocks[i] = (MapRockItem){{x,0,z}, 0.5f + (i % 23)};
        trees[i] = (MapTreePlacement){{x,0,z}, 0.3f + 0.2f * (i % 13), 0.15f * (i % 7)};
        shrubs[i] = (MapShrubPlacement){{x,0,z}, 0.3f + 0.25f * (i % 11)};
    }
    const Vector4 domain = {-65,-42,130,84};
    // The flower domain is clipped. Both sides of its boundary must retain exact values.
    failAllocation = 1;
    assert(!MapFlora_BeginFlowerInfluenceIndex(flowers, PLACEMENTS, domain));
    assert(!MapFlora_BeginTreeInfluenceIndex(trees, PLACEMENTS));
    assert(!MapFlora_BeginShrubInfluenceIndex(shrubs, PLACEMENTS));
    for (int i = 0; i < QUERIES; ++i) Sample(i, expected[i]);
    assert(!s_rockSuppIndex.offsets);
    RockSupp_Reset();
    failAllocation = 2;
    assert(!MapFlora_BeginFlowerInfluenceIndex(flowers, PLACEMENTS, domain));
    failAllocation = 0;
    assert(MapFlora_BeginFlowerInfluenceIndex(flowers, PLACEMENTS, domain));
    assert(MapFlora_BeginTreeInfluenceIndex(trees, PLACEMENTS));
    assert(MapFlora_BeginShrubInfluenceIndex(shrubs, PLACEMENTS));
    for (int i = 0; i < QUERIES; ++i) {
        float actual[7];
        Sample(i, actual);
        assert(memcmp(actual, expected[i], sizeof actual) == 0);
    }
    assert(s_rockSuppIndex.offsets);
    assert(MapProp_EvaluateRockSuppression(FLT_MAX, -FLT_MAX, rocks, PLACEMENTS) == 1);
    assert(MapFlora_EvaluateShrubUnderstorey(NAN, 0, shrubs, PLACEMENTS) == 0);
    assert(!MapFlora_BeginFlowerInfluenceIndex(flowers, PLACEMENTS, (Vector4){0,0,-1,10}));
    assert(!MapFlora_BeginShrubInfluenceIndex(NULL, 0));
    MapFlora_EndFlowerInfluenceIndex();
    MapFlora_EndTreeInfluenceIndex();
    MapFlora_EndShrubInfluenceIndex();
    RockSupp_Reset();
    assert(!s_floraInfluence.offsets && !s_treeInfluence.offsets && !s_shrubInfluence.offsets);
    printf("Ecology CSR: %d point queries × 7 bit-identical indexed and linear results\n", QUERIES);
}
"""

source = "".join((
    STUB,
    (TOOLKIT / "map_props_influence.inl").read_text(),
    excerpt("map_props_rocks.inl", "static InfluenceIndex s_rockSuppIndex;",
            "static inline Vector2 Rock_ClosestPointOnTriangleXZ"),
    excerpt("map_props_flora.inl", "#define FLORA_MAX_CACHED_CLUSTERS",
            "int MapFlora_ExcludeFlowerPlacements"),
    excerpt("map_props_flora.inl", "static InfluenceIndex s_floraInfluence;",
            "void MapFlora_GenerateOpenWorldFlowerClusters"),
    excerpt("map_props_trees.inl", "static InfluenceIndex s_treeInfluence;",
            "void MapProp_UnloadTreeSystem"),
    excerpt("map_props_shrubs.inl", "static InfluenceIndex s_shrubInfluence;",
            "MapShrubSystem MapProp_CreateShrubSystem"),
    MAIN,
))

with tempfile.TemporaryDirectory() as temporary:
    out = Path(temporary)
    (out / "test.c").write_text(source)
    flags = ["-fsanitize=address,undefined,float-cast-overflow"] if os.getenv("SANITIZE") else []
    subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", *flags,
                    str(out / "test.c"), "-lm", "-o", str(out / "test")], check=True)
    subprocess.run([str(out / "test")], check=True)
