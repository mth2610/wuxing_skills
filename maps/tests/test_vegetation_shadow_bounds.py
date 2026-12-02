#!/usr/bin/env python3
"""Run production light-frustum and shrub atlas code without a renderer."""

import argparse
from pathlib import Path
import subprocess
import tempfile

from test_meadow_parametric import function, typedef


TOOLKIT = Path(__file__).resolve().parents[1] / "toolkit"
STUBS = r"""
#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float x, y, z; } Vector3;
typedef struct {
    float m0, m4, m8, m12, m1, m5, m9, m13, m2, m6, m10, m14, m3, m7, m11, m15;
} Matrix;
typedef struct { Vector3 min, max; } BoundingBox;
typedef struct { Vector3 position; } Camera3D;
typedef struct { int vertexCount; float *vertices; } Mesh;
typedef struct { unsigned int id; } Texture2D;
typedef struct { void *data; int height; } Image;
typedef struct { float x, y; } Vector2;
typedef struct { int id; } Shader;

typedef struct { float time; Vector2 windDirection; float windStrength; } MapFloraSystem;
typedef struct { bool ready; } MapTreeSystem;
typedef struct { int unused; } MapOreSystem;
typedef enum { MAP_ROCK_GRANITE, MAP_ROCK_SCREE, MAP_ROCK_ARCHETYPE_COUNT } MapRockArchetype;
typedef struct {
    MapRockArchetype archetype;
    Vector3 position;
    float radiusScale, heightScale, rotationDeg;
} MapRockItem;
typedef struct { bool ready; int count; MapRockItem *items; } MapRockSystem;
typedef struct { Shader shader; } Material;
typedef struct { int materialCount; Material *materials; } Model;
typedef struct { bool ready; Model model; } MapRockSet;
typedef struct {
    MapFloraSystem *flora;
    MapRockSystem *rocks;
    MapOreSystem *ores;
    MapTreeSystem *trees;
    unsigned int skipMask;
} MapDemShadowCasterCtx;
enum { MAP_SKIP_SHADOWCASTERS = 1, MAP_SKIP_FLORA = 2, MAP_SKIP_VEGETATION_DEPTH = 4, MAP_SKIP_ROCKS = 8 };
enum { WHITE };

static int floraCalls, treeCalls;
static float shadowTime, shadowStrength;
static Vector2 shadowDirection;
static void MapProp_DrawFloraShadowCasters(MapFloraSystem *flora)
{ assert(flora); floraCalls++; }
static void MapProp_DrawTreeSystemShadowCasters(const MapTreeSystem *trees, Shader depth,
                                                float time, Vector2 direction, float strength)
{
    assert(trees->ready && depth.id == 17);
    treeCalls++;
    shadowTime = time;
    shadowDirection = direction;
    shadowStrength = strength;
}
static double MapProp_GetRenderTime(void) { return 37.0; }
static void MapProp_DrawOreShadowCasters(MapOreSystem *ores, Shader shader)
{ (void)ores; (void)shader; }
static bool EnvShadow_HasStaticCache(void) { return false; }
static Vector3 EnvShadow_GetFocus(void) { return (Vector3){0}; }
static float EnvShadow_GetHalfExtent(void) { return 18.0f; }
static int Rock_HashVariant(int i, float x, float z) { (void)i; (void)x; (void)z; return 0; }
static const MapRockSet *Rock_ResolveArchetypeSet(MapRockSystem *rocks, MapRockArchetype archetype, int variant)
{ (void)rocks; (void)archetype; (void)variant; return NULL; }
static void DrawModelEx(Model m, Vector3 p, Vector3 axis, float a, Vector3 scale, int color)
{ (void)m; (void)p; (void)axis; (void)a; (void)scale; (void)color; }
static void rlDrawRenderBatchActive(void) {}

static Vector3 Vector3Add(Vector3 a, Vector3 b)
{ return (Vector3){a.x + b.x, a.y + b.y, a.z + b.z}; }
static Vector3 Vector3Subtract(Vector3 a, Vector3 b)
{ return (Vector3){a.x - b.x, a.y - b.y, a.z - b.z}; }
static Vector3 Vector3Scale(Vector3 a, float b)
{ return (Vector3){a.x * b, a.y * b, a.z * b}; }
static Vector3 Vector3Min(Vector3 a, Vector3 b)
{ return (Vector3){fminf(a.x, b.x), fminf(a.y, b.y), fminf(a.z, b.z)}; }
static Vector3 Vector3Max(Vector3 a, Vector3 b)
{ return (Vector3){fmaxf(a.x, b.x), fmaxf(a.y, b.y), fmaxf(a.z, b.z)}; }
static float Vector3DistanceSqr(Vector3 a, Vector3 b)
{
    Vector3 d = Vector3Subtract(a, b);
    return d.x * d.x + d.y * d.y + d.z * d.z;
}

#define MAP_SHRUB_ARCHETYPE_COUNT 1
static int allocationLimit = -1, liveAllocations;
static bool textureFailure;
static float uploaded[512 * 2 * 4];
static void *MemAlloc(unsigned int size)
{
    if (allocationLimit == 0)
        return NULL;
    if (allocationLimit > 0)
        allocationLimit--;
    void *result = malloc(size);
    assert(result);
    liveAllocations++;
    return result;
}
static void MemFree(void *p)
{
    assert(p && liveAllocations > 0);
    liveAllocations--;
    free(p);
}
static Texture2D LoadTextureFromImage(Image image)
{
    if (textureFailure)
        return (Texture2D){0};
    assert(image.height == 2);
    memcpy(uploaded, image.data, sizeof(uploaded));
    return (Texture2D){1};
}
"""

CHECKS = r"""
static bool InLightClip(Matrix m, Vector3 v)
{
    float x = m.m0 * v.x + m.m4 * v.y + m.m8 * v.z + m.m12;
    float y = m.m1 * v.x + m.m5 * v.y + m.m9 * v.z + m.m13;
    float z = m.m2 * v.x + m.m6 * v.y + m.m10 * v.z + m.m14;
    float w = m.m3 * v.x + m.m7 * v.y + m.m11 * v.z + m.m15;
    return fabsf(x) <= w && fabsf(y) <= w && fabsf(z) <= w;
}

static void CheckTree(void)
{
    const Matrix identity = {.m0 = 1, .m5 = 1, .m10 = 1, .m15 = 1};
    const MapPropViewFrustum frustum = Nature_CasterFrustum(identity);
    float vertices[] = {-0.15f, -0.1f, 0, 0.3f, 1.0f, 0.4f};
    const Mesh mesh = {2, vertices};
    const NatureCasterMeshBounds bounds[2] = {
        Nature_GetCasterMeshBounds(&mesh), Nature_GetCasterMeshBounds(&mesh),
    };
    assert(fabsf(bounds[0].radiusXZ - 0.5f) < 1e-6f);
    assert(bounds[0].minY == -0.1f && bounds[0].maxY == 1.0f);

    float data[8] = {0, 0, 0, 0, 1, 1, 0, 0};
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 0) == 1);
    // The camera may be hundreds of metres away from the light-space caster.
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){300, 0, 0}, 4, 0.9f, 0) == 2);
    data[0] = 2.0f;
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 0) == 0);
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 1) == 1);
    data[0] = -0.1f;
    data[1] = -2.4f;
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 0) == 0);
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 1) == 2);

    const Matrix light = {
        .m0 = 0.051f, .m4 = 0.021f, .m8 = -0.040f, .m12 = 0.20f,
        .m1 = -0.015f, .m5 = 0.061f, .m9 = 0.038f, .m13 = -0.40f,
        .m2 = 0.020f, .m6 = -0.011f, .m10 = -0.019f, .m14 = 0.35f, .m15 = 1,
    };
    const MapPropViewFrustum rotated = Nature_CasterFrustum(light);
    // Independent vertex/clip oracle for extreme scale variation with wind and tilt.
    int inside = 0;
    for (int z = -50; z <= 50; z++)
    {
        for (int x = -50; x <= 50; x++)
        {
            data[0] = (float)x;
            data[1] = (float)(x % 13);
            data[2] = (float)z;
            data[4] = 0.2f + (float)(abs(z) % 10);
            data[5] = 0.4f + (float)(abs(x) % 10);
            const float height = data[5];
            const Vector3 deformedTip = {data[0] + 0.5f * data[4] + 0.45f * 0.65f * height + 0.52f,
                                         data[1] + height + 1.92f,
                                         data[2] + 0.45f * 0.65f * height};
            if (InLightClip(light, deformedTip))
            {
                inside++;
                assert(Tree_ClassifyCaster(data, bounds, &rotated, (Vector3){0}, 100, 1.3f, 1) > 0);
            }
        }
    }
    assert(inside > 100);
}

static void CheckShrubs(void)
{
    enum { count = 257 };
    ShrubInstanceRecord records[count] = {0};
    for (int i = 0; i < count; i++)
    {
        Vector3 root = {(float)((i * 13) % 23), (float)(i % 4), (float)((i * 31) % 17)};
        if (i > 254)
            root = (Vector3){0};
        records[i].position = root;
        float t0[4] = {root.x, root.y, root.z, 0};
        float t1[4] = {1, 1, 0, (float)i};
        memcpy(records[i].packedTexel0, t0, sizeof(t0));
        memcpy(records[i].packedTexel1, t1, sizeof(t1));
    }
    float vertices[] = {-0.5f, -0.1f, 0, 0.5f, 1.0f, 0};
    const Mesh mesh = {2, vertices};
    const Image image = {.height = 2};
    ShrubInternalState state = {0};
    for (int failAfter = 0; failAfter < 3; failAfter++)
    {
        allocationLimit = failAfter;
        ShrubShadow_Build(&state, 0, records, count, &mesh, image);
        assert(!state.shadowTextures[0].id && !state.shadowBlocks[0] && liveAllocations == 0);
    }
    allocationLimit = -1;
    textureFailure = true;
    ShrubShadow_Build(&state, 0, records, count, &mesh, image);
    ShrubShadow_Build(&state, 0, records, 0, &mesh, image);
    assert(!state.shadowTextures[0].id && !state.shadowBlocks[0] && liveAllocations == 0);
    textureFailure = false;
    ShrubShadow_Build(&state, 0, records, count, &mesh, image);
    assert(state.shadowTextures[0].id && state.shadowBlocks[0] && liveAllocations == 1);
    assert(uploaded[7] == 0 && uploaded[15] == 255 && uploaded[23] == 256);

    bool seen[count] = {0};
    const Vector3 offset = {-12, -2, -5};
    const Matrix light = {.m0 = 1, .m5 = 1, .m10 = 1, .m15 = 1};
    const MapPropViewFrustum frustum = Nature_CasterFrustum(light);
    int rejected = 0;
    for (int i = 0; i < count; i++)
    {
        const float *texel = uploaded + (size_t)i * 8u;
        const int original = (int)texel[7];
        assert(original >= 0 && original < count && !seen[original]);
        seen[original] = true;
        assert(memcmp(texel, records[original].packedTexel0, 4u * sizeof(float)) == 0);
        assert(memcmp(texel + 4, records[original].packedTexel1, 4u * sizeof(float)) == 0);
        const ShrubShadowBlock *block = &state.shadowBlocks[0][i / SHRUB_SHADOW_BLOCK_SIZE];
        const bool culled = ShrubShadow_BlockCulled(&frustum, block, offset, 0.39f, 1.0f);
        rejected += culled;
        Vector3 tip = Vector3Add(records[original].position, offset);
        tip.x += 0.5f + 0.39f;
        tip.y += 1.0f + 1.92f;
        if (InLightClip(light, tip))
            assert(!culled);
    }
    assert(rejected > 0 && rejected < count);
    MemFree(state.shadowBlocks[0]);
    assert(liveAllocations == 0);
}

static void CheckDemWindSnapshot(void)
{
    const Shader depth = {17};
    MapFloraSystem flora = {.time = 8.5f, .windDirection = {-0.6f, 0.8f}, .windStrength = 0.088f};
    MapTreeSystem trees = {.ready = true};
    MapDemShadowCasterCtx ctx = {.flora = &flora, .trees = &trees};
    MapDem_DefaultShadowCasterCallback(depth, &ctx);
    assert(floraCalls == 1 && treeCalls == 1);
    assert(shadowTime == flora.time && shadowStrength == flora.windStrength);
    assert(shadowDirection.x == flora.windDirection.x && shadowDirection.y == flora.windDirection.y);

    ctx.skipMask = MAP_SKIP_VEGETATION_DEPTH;
    MapDem_DefaultShadowCasterCallback(depth, &ctx);
    assert(floraCalls == 1 && treeCalls == 1);

    ctx.skipMask = 0;
    ctx.flora = NULL;
    MapDem_DefaultShadowCasterCallback(depth, &ctx);
    assert(floraCalls == 1 && treeCalls == 2);
    assert(shadowTime == 37.0f && shadowStrength == 1.0f);
    assert(shadowDirection.x == 1.0f && shadowDirection.y == 0.0f);
}

int main(void)
{
    CheckTree();
    CheckShrubs();
    CheckDemWindSnapshot();
    puts("PASS: light-space casters, deformation bounds, Morton atlas parity, allocation fallback and DEM wind parity");
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()

    trees = (TOOLKIT / "map_props_trees.inl").read_text()
    shrubs = (TOOLKIT / "map_props_shrubs.inl").read_text()
    cull = (TOOLKIT / "map_props_cull.inl").read_text()
    dem = (TOOLKIT / "map_props_dem.inl").read_text()
    declarations = [
        typedef(cull, "MapPropViewFrustum"),
        typedef(trees, "NatureCasterMeshBounds"),
        typedef(shrubs, "ShrubInstanceRecord"),
        typedef(shrubs, "ShrubCullBlock"),
        typedef(shrubs, "ShrubInternalState"),
    ]
    functions = [
        function(cull, "MapProp_FrustumCullsAABB"),
        function(trees, "Nature_GetCasterMeshBounds"),
        function(trees, "Nature_CasterFrustum"),
        function(trees, "Tree_ClassifyCaster"),
        shrubs[shrubs.index("#define SHRUB_SHADOW_BLOCK_SIZE"):shrubs.index("static void Shrub_PackInstance")],
        function(shrubs, "ShrubShadow_BlockCulled"),
        function(dem, "MapDem_DefaultShadowCasterCallback"),
    ]
    with tempfile.TemporaryDirectory(prefix="wuxing-vegetation-shadow-") as directory:
        source = Path(directory) / "test.c"
        binary = Path(directory) / "test"
        source.write_text("\n".join([STUBS, *declarations, *functions, CHECKS]))
        command = ["cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror"]
        if args.sanitize:
            command.extend(["-fsanitize=address,undefined", "-fno-sanitize-recover=all"])
        subprocess.run([*command, str(source), "-lm", "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
