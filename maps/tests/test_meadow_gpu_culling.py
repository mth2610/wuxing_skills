#!/usr/bin/env python3
"""Verify CPU patch masks and compare the flat and hierarchical paths on Vulkan."""

import argparse
import os
import pathlib
import re
import subprocess
import tempfile


ROOT = pathlib.Path(__file__).resolve().parents[2]
SHADER = ROOT / "maps/toolkit/shaders/meadow_cull.comp"
SOURCE = ROOT / "maps/toolkit/map_props_meadow_parametric.inl"

MASK_TEST = r'''
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
typedef struct { float x, y, z; } Vector3;
typedef struct { float x, y, z, w; } Vector4;
'''

MASK_CASES = r'''
int main(void)
{
    const Vector3 eye = {0};
    const Vector4 bands = {20, 40, 2, 4};
    const Vector4 planes[6] = {{1, 0, 0, 0}, {0, 0, 1, 0}};
    const Vector4 blocks[] = {{1, -1, 1, 1}, {2, 1, 2, 0}, {-1, 0, -1, 3}, {3, 2, 3, 0}};
    Vector4 lo, hi;
    NatureParametric_MergeGpuBlocks(blocks, 2, &lo, &hi);
    assert(lo.x == -1 && lo.y == -1 && lo.z == -1 && lo.w == 3);
    assert(hi.x == 3 && hi.y == 2 && hi.z == 3);
    assert(NatureParametric_GpuBandMask(lo, hi, eye, planes, bands, 80, 9) == 1u);
    lo.w = -1;
    assert(NatureParametric_GpuBandMask(lo, hi, eye, planes, bands, 80, 9) == 15u);

    unsigned int rejected = 0, reducedOnly = 0;
    // Scan every threshold from both sides, including split-only patches,
    // tangent spheres, altitude weighting and the warp extrema.
    for (int i = -1200; i <= 12000; i++)
    {
        const float x = (float)i * 0.01f;
        lo = (Vector4){x, -1, 0, 1};
        hi = (Vector4){x + 0.5f, 1, 1, 0};
        unsigned int mask = NatureParametric_GpuBandMask(lo, hi, eye, planes, bands, 80, 9);
        rejected += mask == 0;
        reducedOnly += mask == 8;
        for (int corner = 0; corner < 8; corner++)
        {
            float dx = (corner & 1) ? hi.x : lo.x;
            float dy = (corner & 2) ? hi.y : lo.y;
            float dz = (corner & 4) ? hi.z : lo.z;
            if (dx < -1) continue;
            float raw = sqrtf(dx*dx + dy*dy + dz*dz);
            float weighted = sqrtf(dx*dx + dy*dy*0.1225f + dz*dz);
            for (int step = -1; step <= 1; step++)
            {
                float d = weighted * (1.0f + 0.14f * step);
                if (d > 80) continue;
                if (d >= 36) assert(mask & 4u);
                if (d >= 18 && d <= 44) assert(mask & 2u);
                if (d <= 22 && raw <= 12.6f) assert(mask & 1u);
                if (d <= 22 && raw >= 9) assert(mask & 8u);
            }
        }
    }
    assert(rejected > 3000 && reducedOnly > 100);
    const Vector4 high = {0, 30, 0, 1};
    assert(NatureParametric_GpuBandMask(high, high, eye, planes, bands, 80, 9) == 8u);
    assert(NatureParametric_GpuBandMask(high, high, eye, planes, bands, 80, 0) == 1u);
    printf("PASS: 13201 patch masks, %u empty, %u reduced-curve only\n", rejected, reducedOnly);
    return 0;
}
'''

PREAMBLE = r'''
#include <assert.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "maps/toolkit/map_props.h"

void TraceLog(int level, const char *format, ...)
{
    if (level < LOG_WARNING) return;
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

#define TRACELOG(level, ...) TraceLog(level, __VA_ARGS__)
#define RLVK_IMPLEMENTATION
#include "rlvk.h"

static Vector3 Vector3Min(Vector3 a, Vector3 b)
{
    return (Vector3){fminf(a.x, b.x), fminf(a.y, b.y), fminf(a.z, b.z)};
}

static Vector3 Vector3Max(Vector3 a, Vector3 b)
{
    return (Vector3){fmaxf(a.x, b.x), fmaxf(a.y, b.y), fmaxf(a.z, b.z)};
}
'''

TEST = r'''
enum { GROUP = NATURE_GPU_CULL_GROUP_SIZE, GROUPS = 96, MAX_TUFTS = GROUP * GROUPS };

typedef struct
{
    unsigned int program, bounds, ids, commands;
    Vector4 patchMin, patchMax;
    const Vector4 *roots;
} Culling;

static void SetUniform(Culling cull, const char *name, const void *values, int type, int count)
{
    const int location = rlGetLocationUniform(cull.program, name);
    assert(location >= 0);
    rlSetUniform(location, values, type, count);
}

static float maxWarpError, maxHabitatError;
static void Dispatch(Culling cull, int count, int useBlocks, Vector3 camera, Vector3 offset,
                     Vector4 bands, float drawDistance, float margin, float yaw, float fullCurveDistance,
                     unsigned char *result)
{
    const unsigned int stride = MAX_TUFTS;
    const float drawSq = drawDistance * drawDistance;
    const float fadeSq = drawSq * 0.4624f;
    const float cs = cosf(yaw);
    const float sn = sinf(yaw);
    const float shiftX = cs * camera.x + sn * camera.z;
    const float shiftZ = cs * camera.z - sn * camera.x;
    const Vector4 planes[6] = {
        {cs, 0.0f, sn, margin - shiftX}, {-cs, 0.0f, -sn, margin + shiftX},
        {-sn, 0.0f, cs, margin - shiftZ}, {sn, 0.0f, -cs, margin + shiftZ},
        {0.0f, 1.0f, 0.0f, margin - camera.y}, {0.0f, -1.0f, 0.0f, margin + camera.y},
    };
    const unsigned int initial[20] = {42, 0, 0, 0, 0, 24, 0, 0, 0, 0, 9, 0, 0, 0, 0, 63, 0, 0, 0, 0};
    unsigned int commands[20];
    static unsigned int ids[MAX_TUFTS * 6 + 1];
    memset(ids, 0xff, sizeof(ids));
    rlUpdateShaderBuffer(cull.ids, ids, sizeof(ids), 0);
    rlUpdateShaderBuffer(cull.commands, initial, sizeof(initial), 0);
    rlEnableShader(cull.program);
    SetUniform(cull, "u_tuftCount", &count, RL_SHADER_UNIFORM_INT, 1);
    SetUniform(cull, "u_useBlockCulling", &useBlocks, RL_SHADER_UNIFORM_INT, 1);
    SetUniform(cull, "u_fullCurveDistance", &fullCurveDistance, RL_SHADER_UNIFORM_FLOAT, 1);
    SetUniform(cull, "u_bandStride", &stride, RL_SHADER_UNIFORM_UINT, 1);
    SetUniform(cull, "u_lodCam", &camera, RL_SHADER_UNIFORM_VEC3, 1);
    SetUniform(cull, "u_worldOffset", &offset, RL_SHADER_UNIFORM_VEC3, 1);
    SetUniform(cull, "u_lodBands", &bands, RL_SHADER_UNIFORM_VEC4, 1);
    SetUniform(cull, "u_drawDistSq", &drawSq, RL_SHADER_UNIFORM_FLOAT, 1);
    SetUniform(cull, "u_fadeStartSq", &fadeSq, RL_SHADER_UNIFORM_FLOAT, 1);
    SetUniform(cull, "u_frustumPlanes", planes, RL_SHADER_UNIFORM_VEC4, 6);
    rlBindShaderBuffer(cull.bounds, 0);
    rlBindShaderBuffer(cull.ids, 1);
    rlBindShaderBuffer(cull.commands, 2);
    const unsigned int groups = count > 0 ? (unsigned int)((count + GROUP - 1) / GROUP) : 1;
    rlComputeShaderDispatch(groups, 1, 1);
    rlDisableShader();
    rlReadShaderBuffer(cull.commands, commands, sizeof(commands), 0);
    rlReadShaderBuffer(cull.ids, ids, sizeof(ids), 0);

    const unsigned int mask = NatureParametric_GpuBandMask(cull.patchMin, cull.patchMax, camera,
                                                           planes, bands, drawDistance, fullCurveDistance);
    memset(result, 0xff, MAX_TUFTS);
    for (int lod = 0; lod < 4; lod++)
    {
        const unsigned int bandCount = commands[lod * 5 + 1];
        assert(bandCount <= (unsigned int)count);
        assert(!bandCount || (mask & (1u << lod)));
        commands[lod * 5 + 1] = 0;
        const unsigned int *band = ids + (2 + lod) * stride;
        for (unsigned int i = 0; i < bandCount; i++)
        {
            assert(band[i] < (unsigned int)count);
            assert(result[band[i]] == 255);
            result[band[i]] = (unsigned char)lod;
            const Vector4 t = cull.roots[band[i]];
            const float x = t.x + offset.x, z = t.z + offset.z;
            const float warp = sinf(x*.085f + z*.062f)*.55f + cosf(z*.125f - x*.071f + 1.4f)*.45f;
            const float habitat = .5f + .25f*sinf(.085f*x + .055f*z)
                + .175f*sinf(-.065f*x + .12f*z + 1.8f) + .075f*sinf(.18f*x - .14f*z + .6f);
            float fields[2];
            memcpy(fields, ids + 2*band[i], sizeof(fields));
            assert(isfinite(fields[0]) && isfinite(fields[1]));
            maxWarpError = fmaxf(maxWarpError, fabsf(fields[0] - (1.0f + warp*.14f)));
            maxHabitatError = fmaxf(maxHabitatError, fabsf(fields[1] - habitat));
        }
        for (unsigned int i = bandCount; i < stride; i++)
            assert(band[i] == UINT32_MAX);
    }
    for (int id = 0; id < MAX_TUFTS; ++id)
        if (id >= count || result[id] == 255)
            assert(ids[2*id] == UINT32_MAX && ids[2*id+1] == UINT32_MAX);
    assert(ids[MAX_TUFTS * 6] == UINT32_MAX);
    assert(memcmp(commands, initial, sizeof(initial)) == 0);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    FILE *file = fopen(argv[1], "rb");
    assert(file && fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    assert(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    char *shaderSource = calloc((size_t)length + 1, 1);
    assert(shaderSource && fread(shaderSource, 1, (size_t)length, file) == (size_t)length);
    fclose(file);

    rlglInit(64, 64);
    Culling cull = {0};
    const unsigned int stage = rlLoadShader(shaderSource, RL_COMPUTE_SHADER);
    assert(stage && stage != UINT32_MAX);
    cull.program = rlLoadShaderProgramCompute(stage);
    assert(cull.program && cull.program != UINT32_MAX);
    free(shaderSource);

    static Vector4 bounds[MAX_TUFTS + 2 * GROUPS];
    cull.roots = bounds;
    static MapMeadowPlacement placements[MAX_TUFTS];
    static int order[MAX_TUFTS];
    static unsigned char flat[MAX_TUFTS], hierarchical[MAX_TUFTS], split[MAX_TUFTS], splitFlat[MAX_TUFTS];
    cull.bounds = rlLoadShaderBuffer(sizeof(bounds), NULL, RL_DYNAMIC_COPY);
    cull.ids = rlLoadShaderBuffer((MAX_TUFTS * 6 + 1) * sizeof(unsigned int), NULL, RL_DYNAMIC_COPY);
    cull.commands = rlLoadShaderBuffer(20 * sizeof(unsigned int), NULL, RL_DYNAMIC_COPY);
    assert(cull.bounds && cull.ids && cull.commands);

    const int counts[] = {0, 1, GROUP - 1, GROUP, GROUP + 1, MAX_TUFTS - 17, MAX_TUFTS};
    unsigned int classifications[4] = {0};
    int cases = 0, reduced = 0;
    for (unsigned int dataset = 0; dataset < sizeof(counts) / sizeof(*counts); dataset++)
    {
        const int count = counts[dataset];
        const float translation = dataset == 5 ? 250000.0f : 0.0f;
        for (int i = 0; i < count; i++)
        {
            const int group = i / GROUP;
            const int lane = i % GROUP;
            const int src = count - 1 - i;
            order[i] = src;
            placements[src] = (MapMeadowPlacement){
                .position = {translation + (float)(group % 12 - 6) * 12.0f + (float)(lane % 8) * 0.17f,
                             7.0f + (float)(group % 11 - 5) * 3.0f + (float)(lane % 5) * 0.2f,
                             -translation + (float)(group / 12 - 4) * 9.0f + (float)(lane / 8) * 0.23f},
                .height = 0.4f + (float)(lane % 12) * 0.18f,
                .radius = 0.1f + (float)(lane % 9) * 0.08f,
            };
        }
        NatureParametric_BuildGpuBounds(bounds, placements, order, count);
        NatureParametric_MergeGpuBlocks(bounds + count, (count + GROUP - 1) / GROUP,
                                         &cull.patchMin, &cull.patchMax);
        if (count > GROUP) bounds[count + 2].w = -1.0f;
        rlUpdateShaderBuffer(cull.bounds, bounds, sizeof(bounds), 0);
        for (int fixture = 0; fixture < 9; fixture++)
        {
            const Vector3 eye = {translation + (float)(fixture - 4) * 6.2f,
                                 8.0f + (float)fixture * 3.7f,
                                 -translation + (float)(fixture % 3 - 1) * 11.0f};
            const Vector3 offset = {-translation + 90.0f, -9.0f, translation - 126.0f};
            const Vector4 bands = {fixture % 4 ? 19.0f : 0.0f, fixture == 8 ? 0.0f : 43.0f,
                                   fixture % 3 ? 4.0f : 0.0f, fixture == 5 ? 9.0f : 5.0f};
            const float range = fixture % 3 ? 52.0f : 0.0f;
            const float margin = 22.0f + (float)(fixture % 3) * 15.0f;
            const float yaw = (float)fixture * 0.31f;
            Dispatch(cull, count, 0, eye, offset, bands, range, margin, yaw, 0.0f, flat);
            Dispatch(cull, count, 1, eye, offset, bands, range, margin, yaw, 0.0f, hierarchical);
            Dispatch(cull, count, 0, eye, offset, bands, range, margin, yaw, 9.0f, splitFlat);
            Dispatch(cull, count, 1, eye, offset, bands, range, margin, yaw, 9.0f, split);
            for (int i = 0; i < count; i++)
            {
                if (flat[i] != hierarchical[i])
                {
                    fprintf(stderr, "count=%d fixture=%d tuft=%d flat=%u block=%u\n",
                            count, fixture, i, (unsigned int)flat[i], (unsigned int)hierarchical[i]);
                    return 1;
                }
                assert(flat[i] != 3 && split[i] == splitFlat[i]);
                assert(flat[i] == (split[i] == 3 ? 0 : split[i]));
                if (flat[i] == 0) {
                    const Vector4 root = bounds[i];
                    const float dx = root.x-eye.x, dy = root.y-eye.y, dz = root.z-eye.z;
                    const float d = sqrtf(dx*dx + dy*dy + dz*dz);
                    if (d < 9.0f) assert(split[i] == 0);
                    if (d > 12.601f) assert(split[i] == 3);
                    reduced += split[i] == 3;
                }
                classifications[flat[i] == 255 ? 3 : flat[i]]++;
            }
            cases++;
        }
    }
    for (int item = 0; item < 4; item++) assert(classifications[item] > 0);

    // A diagnostic invalidates the first block deliberately. The flat mode
    // must ignore its metadata, proving the differential exercised both modes.
    bounds[MAX_TUFTS] = (Vector4){10000, 0, 0, 1};
    bounds[MAX_TUFTS + 1] = (Vector4){10001, 1, 1, 0};
    rlUpdateShaderBuffer(cull.bounds, bounds, sizeof(bounds), 0);
    const Vector3 origin = {0};
    const Vector4 noLod = {0};
    Dispatch(cull, MAX_TUFTS, 0, origin, origin, noLod, 0.0f, 1000.0f, 0.0f, 0.0f, flat);
    Dispatch(cull, MAX_TUFTS, 1, origin, origin, noLod, 0.0f, 1000.0f, 0.0f, 0.0f, hierarchical);
    for (int i = 0; i < MAX_TUFTS; i++)
    {
        assert(flat[i] == 0);
        assert(hierarchical[i] == (i < GROUP ? 255 : 0));
    }
    fprintf(stderr, "Max errors warp=%g habitat=%g\n", maxWarpError, maxHabitatError);
    // Shader sine/cosine differ from libm. Bound the stored values to
    // 15 fractional bits, and keep the ID and command checks exact.
    assert(maxWarpError < 1e-5f && maxHabitatError < 1.0f/32768.0f);
    assert(reduced > 0);
    printf("PASS: %d near roots moved to the reduced curve mesh without changing visibility\n", reduced);
    printf("PASS: %d Vulkan flat/block pairs, selector verified, exact tuft sets [LOD0=%u LOD1=%u LOD2=%u culled=%u]\n",
           cases, classifications[0], classifications[1], classifications[2], classifications[3]);
    rlUnloadShaderBuffer(cull.bounds);
    rlUnloadShaderBuffer(cull.ids);
    rlUnloadShaderBuffer(cull.commands);
    rlglClose();
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cpu-only", action="store_true")
    parser.add_argument("--raylib-include", type=pathlib.Path)
    parser.add_argument("--vulkan-sdk", type=pathlib.Path)
    args = parser.parse_args()
    source = SOURCE.read_text()
    group_size = re.search(r"^#define NATURE_GPU_CULL_GROUP_SIZE (\d+)$", source, re.M)
    block = re.search(r"^static void NatureParametric_BuildGpuBounds\(.*?^}", source, re.M | re.S)
    assert group_size and block
    helpers = [re.search(r"^#define NATURE_CURVE_BAND \d+$", source, re.M)[0]]
    for name in ("LodIntersectsSphere", "MergeGpuBlocks", "GpuBandMask"):
        helpers.append(re.search(r"^static [\w ]+ NatureParametric_" + name + r"\(.*?^}", source, re.M | re.S)[0])
    assert re.search(r"local_size_x\s*=\s*" + group_size[1] + r"\b", SHADER.read_text())
    with tempfile.TemporaryDirectory(prefix="meadow-patch-mask-") as directory:
        test = pathlib.Path(directory) / "mask"
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-x", "c", "-", "-lm", "-o", str(test)],
                       input=MASK_TEST + "\n".join(helpers) + MASK_CASES, text=True, check=True)
        subprocess.run([str(test)], check=True)
    if args.cpu_only:
        return
    if not args.raylib_include or not args.vulkan_sdk:
        parser.error("--raylib-include and --vulkan-sdk are required for the Vulkan comparison")
    sdk = args.vulkan_sdk.resolve()
    backend = ROOT / "third_party/vulkan"
    env = dict(os.environ, VK_INSTANCE_LAYERS="VK_LAYER_KHRONOS_validation")
    moltenvk = sdk / "share/vulkan/icd.d/MoltenVK_icd.json"
    if moltenvk.exists():
        env["VK_ICD_FILENAMES"] = str(moltenvk)
    layers = sdk / "share/vulkan/explicit_layer.d"
    if layers.exists():
        env["VK_LAYER_PATH"] = str(layers)

    with tempfile.TemporaryDirectory(prefix="meadow-gpu-cull-") as directory:
        work = pathlib.Path(directory)
        test_src = work / "test.c"
        test_src.write_text(PREAMBLE + "\n" + group_size[0] + "\n" + block[0] + "\n" + "\n".join(helpers) + TEST)
        test = work / "test"
        subprocess.run([
            "cc", "-std=c11", "-I" + str(ROOT), "-I" + str(args.raylib_include),
            "-I" + str(backend), "-I" + str(backend / "include"),
            "-I" + str(sdk / "include"), "-L" + str(sdk / "lib"), "-lvulkan",
            "-Wl,-rpath," + str(sdk / "lib"), "-lm", str(test_src), "-o", str(test),
        ], check=True)
        subprocess.run([str(test), str(SHADER)], env=env, cwd=work, check=True)


if __name__ == "__main__":
    main()
