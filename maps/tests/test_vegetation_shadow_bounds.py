#!/usr/bin/env python3
"""Run production light-frustum and shrub atlas code without a renderer."""

import argparse
import re
from pathlib import Path
import subprocess
import tempfile

from test_meadow_parametric import function, typedef
from test_meadow_world_space import Matrix, Vector, close, vec3, vec4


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
typedef struct { unsigned char r, g, b, a; } Color;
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
typedef struct { int materialCount; Material *materials; int meshCount; Mesh *meshes; } Model;
typedef struct {
    Vector3 position;
    float height, bloomRadius, petalLengthScale;
} MapFlowerPlacement;
typedef struct { bool ready; Model model; } MapRockSet;
typedef struct {
    MapFloraSystem *flora;
    MapRockSystem *rocks;
    MapOreSystem *ores;
    MapTreeSystem *trees;
    unsigned int skipMask;
    unsigned int hiddenLayers;
} MapDemShadowCasterCtx;
enum { MAP_SKIP_SHADOWCASTERS = 1, MAP_SKIP_FLORA = 2, MAP_SKIP_VEGETATION_DEPTH = 4, MAP_SKIP_ROCKS = 8 };
enum { MAP_DEV_LAYER_SHADOWS = 1, MAP_DEV_LAYER_TREES = 2, MAP_DEV_LAYER_ROCKS = 4 };
enum { WHITE };

static int floraCalls, treeCalls, oreCalls;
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
{ assert(ores && shader.id == 17); oreCalls++; }
static bool EnvShadow_HasStaticCache(void) { return false; }
static Vector3 EnvShadow_GetFocus(void) { return (Vector3){0}; }
static float EnvShadow_GetHalfExtent(void) { return 18.0f; }
static int Rock_HashVariant(int i, float x, float z) { (void)i; (void)x; (void)z; return 0; }
static const MapRockSet *Rock_ResolveArchetypeSet(MapRockSystem *rocks, MapRockArchetype archetype, int variant)
{ (void)rocks; (void)archetype; (void)variant; return NULL; }
static void Rock_DrawItem(const MapRockSystem *sys, int id, const MapRockSet *set, int color)
{ (void)sys; (void)id; (void)set; (void)color; }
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
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 0, 0) == 1);
    // The camera may be hundreds of metres away from the light-space caster.
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){300, 0, 0}, 4, 0.9f, 0, 0) == 2);
    data[0] = 2.0f;
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 0, 0) == 0);
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 1, 0) == 1);
    data[0] = 1.95f;
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 0, 0) == 0);
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 0, 0.17f) == 1);
    data[0] = -0.1f;
    data[1] = -2.4f;
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 0, 0) == 0);
    assert(Tree_ClassifyCaster(data, bounds, &frustum, (Vector3){0}, 4, 0.9f, 1, 0) == 2);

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
                assert(Tree_ClassifyCaster(data, bounds, &rotated, (Vector3){0}, 100, 1.3f, 1, 0) > 0);
            }
        }
    }
    assert(inside > 100);

    // A broad rejection must agree with every individual caster, including a
    // partial block, different LOD envelopes and the outermost moving leaf.
    const NatureCasterMeshBounds lods[2] = {{1.3f, -0.8f, 2.4f}, {0.8f, -1.3f, 5.5f}};
    float records[32 * 8] = {0};
    int rejected = 0;
    for (int x = -120; x <= 120; ++x) {
        const int count = 1 + abs(x) % 32;
        for (int i = 0; i < count; ++i) {
            float *p = records + 8*i;
            p[0] = x + 0.25f*i;
            p[1] = (float)(x % 11 - i % 7);
            p[2] = i - 12.0f;
            p[4] = 0.25f + i % 4;
            p[5] = 0.75f + i % 3;
        }
        const BoundingBox box = Tree_CasterBlockBounds(records, count, lods);
        if (!Tree_CasterBlockCulled(&rotated, box, 1.3f, 1.0f, 0.17f)) continue;
        ++rejected;
        for (int i = 0; i < count; ++i)
            for (int lod = 0; lod < 2; ++lod)
                assert(Tree_ClassifyCaster(records + 8*i, lods, &rotated, (Vector3){0},
                    lod ? 0 : 1e6f, 1.3f, 1.0f, 0.17f) == 0);
    }
    assert(rejected > 50 && rejected < 220);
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

    MapOreSystem ores = {0};
    ctx.ores = &ores;
    ctx.flora = &flora;
    ctx.hiddenLayers = MAP_DEV_LAYER_TREES;
    MapDem_DefaultShadowCasterCallback(depth, &ctx);
    assert(floraCalls == 2 && treeCalls == 2 && oreCalls == 1);
    ctx.hiddenLayers = MAP_DEV_LAYER_ROCKS;
    MapDem_DefaultShadowCasterCallback(depth, &ctx);
    assert(floraCalls == 3 && treeCalls == 3 && oreCalls == 1);
    ctx.hiddenLayers = MAP_DEV_LAYER_SHADOWS;
    MapDem_DefaultShadowCasterCallback(depth, &ctx);
    assert(floraCalls == 3 && treeCalls == 3 && oreCalls == 1);
}

static void CheckMeadowAndFlowerBounds(void)
{
    const Matrix light = {
        .m0 = 0.71f, .m4 = 0.1f, .m8 = -0.70f,
        .m1 = -0.32f, .m5 = 0.89f, .m9 = -0.32f,
        .m2 = 0.62f, .m6 = 0.44f, .m10 = 0.62f, .m15 = 1,
    };
    const MapPropViewFrustum frustum = Nature_CasterFrustum(light);
    // Control points are deliberately off the root heuristic. Culling
    // includes the whole Bezier hull, width and atlas quantization error.
    const NatureBladeDescriptor blade = {
        .p0 = {0, 0, 0}, .p1 = {0.5f, 2.7f, 0.7f},
        .p2 = {5.0f, 3.8f, 2.0f}, .p3 = {6.2f, 0.2f, 5.5f},
        .width = 1.2f,
    };
    BoundingBox bladeBox = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    const float widthScale = 1.8f;
    const float quantum = 0.03f;
    const float halfWidthPad = NatureParametric_GrowBladeCasterBounds(&bladeBox, &blade, widthScale, quantum);
    const Vector3 pad = {halfWidthPad, halfWidthPad, halfWidthPad};
    bladeBox.min = Vector3Subtract(bladeBox.min, pad);
    bladeBox.max = Vector3Add(bladeBox.max, pad);
    int retained = 0;
    for (int i = 0; i <= 100; i++)
    {
        const float t = i / 100.0f;
        const float u = 1.0f - t;
        Vector3 p = Vector3Add(
            Vector3Add(Vector3Scale(blade.p0, u*u*u), Vector3Scale(blade.p1, 3*u*u*t)),
            Vector3Add(Vector3Scale(blade.p2, 3*u*t*t), Vector3Scale(blade.p3, t*t*t)));
        const float width = blade.width * widthScale;
        p.x += width * 0.54f * 1.22f * 1.40f + 0.5f * quantum + 0.65f;
        p.y += width * 0.145f + 0.5f * quantum + 1.92f;
        // Move the sampling point close to each light plane with a world offset.
        for (int k = 0; k < 8; k++)
        {
            const Vector3 offset = {-p.x + 0.25f * k, -p.y + 0.1f * k, -p.z - 0.2f * k};
            if (InLightClip(light, Vector3Add(p, offset)))
            {
                retained++;
                assert(!Nature_CasterCullsBox(&frustum, bladeBox, offset, 0.65f, 0.24f, 1.92f));
            }
        }
    }
    assert(retained > 300);
    assert(Nature_CasterCullsBox(&frustum, bladeBox, (Vector3){100, 100, 100}, 0.65f, 0.24f, 1.92f));

    const MapFlowerPlacement flowers[] = {
        {.position = {12.0f, 3.0f, 15.0f}, .height = 15.0f},
        {.position = {14.0f, 1.0f, 16.0f}, .height = 0.1f},
    };
    BoundingBox flowerBox;
    assert(FlowerParametric_BuildCasterBounds(flowers, 2, &flowerBox));
    assert(flowerBox.min.y == 1.0f && flowerBox.max.y == 21.0f);
    const float bend = 0.4675f; // Flower GPU clamp with interaction and impact.
    const float h = flowers[0].height;
    const Vector3 tallHead = Vector3Add(flowers[0].position, (Vector3){0.54f * h + bend, 1.20f * h, 0});
    const Vector3 offset = {-tallHead.x, -tallHead.y, -tallHead.z};
    assert(InLightClip(light, Vector3Add(tallHead, offset)));
    assert(!Nature_CasterCullsBox(&frustum, flowerBox, offset, bend, 0.0f, 0.0f));
    assert(Nature_CasterCullsBox(&frustum, flowerBox, (Vector3){0}, bend, 0.0f, 0.0f));
    assert(!FlowerParametric_BuildCasterBounds(NULL, 0, &flowerBox));

    float a[] = {-1, 0, 0, 2, 1, 0};
    float b[] = {0, -3, 4};
    Mesh meshes[] = {{2, a}, {1, b}};
    Model expanded = {.meshCount = 2, .meshes = meshes};
    BoundingBox meshBox;
    assert(Nature_BuildCasterMeshBounds(&expanded, &meshBox));
    assert(meshBox.min.x == -1 && meshBox.max.x == 2 && meshBox.min.y == -3 && meshBox.max.z == 4);
    assert(!Nature_CasterCullsBox(&frustum, meshBox, (Vector3){0, 3, -4}, 0.51f, 0.49f, 0));
    b[0] = NAN;
    assert(!Nature_BuildCasterMeshBounds(&expanded, &meshBox));

    // A root below the light can rise into it during an active ground wave.
    const Matrix ortho = {.m0 = 1, .m5 = 1, .m10 = 1, .m15 = 1};
    const MapPropViewFrustum lightBox = Nature_CasterFrustum(ortho);
    const BoundingBox buried = {{-0.1f, -2.0f, 0}, {0.1f, -1.5f, 0.1f}};
    assert(Nature_CasterCullsBox(&lightBox, buried, (Vector3){0}, 0.51f, 0.49f, 0.0f));
    assert(!Nature_CasterCullsBox(&lightBox, buried, (Vector3){0}, 0.51f, 0.61f, 1.92f));
}

int main(void)
{
    CheckTree();
    CheckShrubs();
    CheckDemWindSnapshot();
    CheckMeadowAndFlowerBounds();
    puts("PASS: light-space casters, mesh and parametric bounds, atlas parity, allocation fallback and DEM wind parity");
}
"""


def check_expanded_shadow_seismic_position():
    shader = (TOOLKIT / "shaders/nature_shadow.vs").read_text()
    body = shader[shader.index("if (u_seismicProfile.w > 0.5)"):]
    assert shader.index("local.xz += windBend") < shader.index(body)
    assert "local.y += EvaluateSeismicHeight(world.xz);" in body
    assert '#include "maps/toolkit/shaders/seismic_displacement.glsl"' in shader
    shader_position = re.search(r"vec3 shaderPosition = ([^;]+);", body).group(1)
    world_position = re.search(r"vec3 world = ([^;]+);", body).group(1)
    light_view = Matrix([[0, 0, 1, 24], [0, 1, 0, -5], [-1, 0, 0, 60], [0, 0, 0, 1]])
    inverse_light = Matrix([[0, 0, -1, 60], [0, 1, 0, 5], [1, 0, 0, -24], [0, 0, 0, 1]])
    offset = Vector((-8, 2, 11))
    model = Matrix([[1, 0, 0, offset[0]], [0, 1, 0, offset[1]], [0, 0, 1, offset[2]], [0, 0, 0, 1]])
    scope = dict(vec3=vec3, vec4=vec4, matModel=light_view * model,
                 u_worldFromShaderSpace=inverse_light)
    for local in (Vector((33, 0.1, 24)), Vector((33.08, 0.53, 23.96))):
        scope["local"] = local
        scope["shaderPosition"] = eval(shader_position, {"__builtins__": {}}, scope)
        close(eval(world_position, {"__builtins__": {}}, scope), local + offset)
    print("PASS: expanded caster samples seismic height after wind in world coordinates")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()

    trees = (TOOLKIT / "map_props_trees.inl").read_text()
    shrubs = (TOOLKIT / "map_props_shrubs.inl").read_text()
    cull = (TOOLKIT / "map_props_cull.inl").read_text()
    dem = (TOOLKIT / "map_props_dem.inl").read_text()
    meadow = (TOOLKIT / "map_props_meadow.inl").read_text()
    parametric = (TOOLKIT / "map_props_meadow_parametric.inl").read_text()
    flowers = (TOOLKIT / "map_props_flowers.inl").read_text()
    declarations = [
        typedef(cull, "MapPropViewFrustum"),
        typedef(trees, "NatureCasterMeshBounds"),
        typedef(shrubs, "ShrubInstanceRecord"),
        typedef(shrubs, "ShrubCullBlock"),
        typedef(shrubs, "ShrubInternalState"),
        typedef(meadow, "NatureBladeDescriptor"),
    ]
    functions = [
        function(cull, "MapProp_FrustumCullsAABB"),
        function(trees, "Nature_GetCasterMeshBounds"),
        function(cull, "Nature_CasterFrustum"),
        function(cull, "Nature_CasterCullsBox"),
        function(cull, "Nature_BuildCasterMeshBounds"),
        function(parametric, "NatureParametric_GrowBladeCasterBounds"),
        function(flowers, "Nature_FlowerExtent"),
        function(flowers, "FlowerParametric_BuildCasterBounds"),
        function(trees, "Tree_ClassifyCaster"),
        function(trees, "Tree_CasterBlockBounds"),
        function(trees, "Tree_CasterBlockCulled"),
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
    check_expanded_shadow_seismic_position()


if __name__ == "__main__":
    main()
