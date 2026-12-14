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
#include <time.h>

typedef struct {float x, y;} Vector2;
typedef struct {float x, y, z;} Vector3;
typedef struct {float x, y, z, w;} Vector4;
typedef struct {Vector3 center; Vector2 radius;} MapFloraFlowerCluster;
typedef struct {Vector3 position; float radiusScale;} MapRockItem;
enum { MAP_TREE_BANYAN = 1 };
typedef struct {Vector3 position; float scaleXZ, dryness; int archetype;} MapTreePlacement;
typedef struct {Vector3 position; float scaleXZ;} MapShrubPlacement;
typedef struct {Vector3 position; float height, radius, rotationDeg, phase;} MapMeadowPlacement;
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

#define SONG_QUAO_TREE_COUNT 1
static MapTreePlacement s_scaledTrees[SONG_QUAO_TREE_COUNT] = {{{0,0,0},1,0,0}};
static MapMeadowPlacement canopyTestPlacements[200];
static MapMeadowPlacement *s_grassPlacements = canopyTestPlacements;
static unsigned int *s_grassPlacementSeeds;
static int s_grassCount;
#define MemAlloc testMalloc
#define MemFree free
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

static void CheckCanopyThinning(void) {
    const int count = sizeof canopyTestPlacements / sizeof canopyTestPlacements[0];
    MapMeadowPlacement authored[200];
    for (int i = 0; i < count; ++i) {
        const float x = (i - 100) * 0.10f;
        authored[i] = (MapMeadowPlacement){{x,0,0}, 0.45f, 0.25f, 0.0f, i * 0.01f};
    }
    s_grassCount = count;
    memcpy(s_grassPlacements, authored, sizeof authored);
    failAllocation = 2;
    MapFlora_ApplyTreeCanopyDensity(s_grassPlacements, &s_grassCount, &s_grassPlacementSeeds,
                                    s_scaledTrees, SONG_QUAO_TREE_COUNT, 0x51a7c3u);
    assert(!s_grassPlacementSeeds && s_grassCount == count);
    assert(memcmp(s_grassPlacements, authored, sizeof authored) == 0);

    failAllocation = 0;
    MapFlora_ApplyTreeCanopyDensity(s_grassPlacements, &s_grassCount, &s_grassPlacementSeeds,
                                    s_scaledTrees, SONG_QUAO_TREE_COUNT, 0x51a7c3u);
    assert(s_grassPlacementSeeds && s_grassCount > 150 && s_grassCount < count);
    bool retained[200] = {0};
    for (int i = 0; i < s_grassCount; ++i) {
        unsigned int seed = s_grassPlacementSeeds[i];
        assert(seed < (unsigned int)count && !retained[seed]);
        assert(memcmp(&s_grassPlacements[i], &authored[seed], sizeof authored[0]) == 0);
        retained[seed] = true;
    }
    for (int i = 0; i < count; ++i) {
        if (fabsf(authored[i].position.x) > 4.75f) assert(retained[i]);
        if (fabsf(authored[i].position.x) < 0.30f) assert(!retained[i]);
    }
    free(s_grassPlacementSeeds);
    s_grassPlacementSeeds = NULL;
}

int main(void) {
    for (int i = 0; i < PLACEMENTS; ++i) {
        const float x = (i * 29 % 169) - 83.25f;
        const float z = (i * 37 % 117) - 56.65f;
        flowers[i] = (MapFloraFlowerCluster){{x,0,z}, {4 + i % 21, 15 - i % 16}};
        rocks[i] = (MapRockItem){{x,0,z}, 0.5f + (i % 23)};
        trees[i] = (MapTreePlacement){{x,0,z}, 0.3f + 0.2f * (i % 13), 0.15f * (i % 7), i % 2};
        shrubs[i] = (MapShrubPlacement){{x,0,z}, 0.3f + 0.25f * (i % 11)};
    }
    const Vector4 domain = {-65,-42,130,84};
    // The flower domain is clipped. Both sides of its boundary must retain exact values.
    failAllocation = 1;
    assert(!MapFlora_BeginFlowerInfluenceIndex(flowers, PLACEMENTS, domain));
    assert(!MapFlora_BeginTreeInfluenceIndex(trees, PLACEMENTS));
    assert(!MapFlora_BeginShrubInfluenceIndex(shrubs, PLACEMENTS));
    clock_t start = clock();
    for (int i = 0; i < QUERIES; ++i) Sample(i, expected[i]);
    const clock_t linear = clock() - start;
    assert(!s_rockSuppIndex.offsets);
    RockSupp_Reset();
    failAllocation = 2;
    assert(!MapFlora_BeginFlowerInfluenceIndex(flowers, PLACEMENTS, domain));
    failAllocation = 0;
    assert(MapFlora_BeginFlowerInfluenceIndex(flowers, PLACEMENTS, domain));
    assert(MapFlora_BeginTreeInfluenceIndex(trees, PLACEMENTS));
    assert(MapFlora_BeginShrubInfluenceIndex(shrubs, PLACEMENTS));
    start = clock();
    for (int i = 0; i < QUERIES; ++i) {
        float actual[7];
        Sample(i, actual);
        assert(memcmp(actual, expected[i], sizeof actual) == 0);
    }
    const clock_t indexed = clock() - start;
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
    CheckCanopyThinning();
    printf("Ecology CSR: %d point queries × 7 bit-identical indexed and linear results\n", QUERIES);
    printf("Synthetic batched queries, CPU milliseconds %.3f linear and %.3f indexed\n",
           1000.0 * (double)linear / CLOCKS_PER_SEC,
           1000.0 * (double)indexed / CLOCKS_PER_SEC);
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
    excerpt("map_props_flora.inl", "void MapFlora_ApplyTreeCanopyDensity",
            "static float MapFlora_RoadsideUnitHash"),
    MAIN,
))

with tempfile.TemporaryDirectory() as temporary:
    out = Path(temporary)
    (out / "test.c").write_text(source)
    flags = ["-fsanitize=address,undefined,float-cast-overflow"] if os.getenv("SANITIZE") else []
    subprocess.run(["cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", *flags,
                    str(out / "test.c"), "-lm", "-o", str(out / "test")], check=True)
    subprocess.run([str(out / "test")], check=True)
