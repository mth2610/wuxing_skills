#!/usr/bin/env python3
"""Exercise the production meadow flower builder on a signed, masked grid."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
TOOLKIT = ROOT / "maps/toolkit"

PRELUDE = r'''
#include "maps/toolkit/map_props.h"
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
int MapProp_GetFlowerSpeciesOverride(void) { return -1; }
'''

PROBE = r'''
#include "maps/toolkit/map_props_wildflowers.inl"
static bool exclude(float x, float z, void *ctx)
{
    return x < *(float *)ctx || fabsf(z) < 1.0f;
}

int main(void)
{
    enum { N = 16384 };
    static MapMeadowPlacement grass[N], reversed[N];
    for (int i = 0; i < N; ++i) {
        float x = ((i % 128) - 64) * 0.25f;
        float z = ((i / 128) - 64) * 0.25f;
        grass[i] = (MapMeadowPlacement){ .position = {x, i, z}, .height = i % 5 ? 0.38f : 0.05f };
        if (i % 13 == 0) grass[i].position.y = NAN;
        reversed[N - i - 1] = grass[i];
    }
    float edge = -4.0f;
    MapWildflowerMix mix = { .species = {1, 2, 3, 4}, .exclude = exclude, .ctx = &edge };
    MapFlowerPlacement original = { .height = 2.1f }, *flowers = NULL, *other = NULL;
    MapFloraFlowerCluster bed = { .flowerCount = 1 }, *fields = NULL, *reverseFields = NULL;
    assert(!Flora_AppendWildflowers(grass, N, mix, 1, 1, &original, &bed, &flowers, &fields));
    assert(!flowers && !fields);
    mix.seed = 57;
    int n = Flora_AppendWildflowers(grass, N, mix, 1, 1, &original, &bed, &flowers, &fields);
    assert(n > 1 && fields[0].flowerCount == 1 && flowers[0].height == 2.1f);
    assert(n == Flora_AppendWildflowers(reversed, N, mix, 0, 0, NULL, NULL, &other, &reverseFields));
    int count = 0;
    for (int i = 0; i < n; ++i) {
        int size = fields[i + 1].flowerCount;
        assert(size > 0 && size <= 128 && size == reverseFields[i].flowerCount);
        count += size;
    }
    assert(count > 50 && count < N/8);
    for (int i = 0; i < count; ++i) {
        const MapFlowerPlacement f = flowers[i+1];
        assert(isfinite(f.position.y) && f.position.y >= 0 && f.position.y < N);
        const MapMeadowPlacement g = grass[(int)f.position.y];
        assert(g.position.x == f.position.x && g.position.z == f.position.z && g.height > 0.13f);
        assert(!exclude(f.position.x, f.position.z, &edge));
        assert(f.bloomVariant >= 1 && f.bloomVariant <= 4 && f.bloomRadius > 0.0f);
        assert(f.height > g.height && f.height <= 1.32f);
        assert(f.position.y == other[i].position.y && f.bloomVariant == other[i].bloomVariant);
        assert(f.phase == other[i].phase && f.rotationDeg == other[i].rotationDeg);
    }
    free(flowers); free(fields); free(other); free(reverseFields);
}
'''


def extract(source, start):
    begin = source.index(start)
    return source[begin:source.index("\n}", begin) + 2]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--raylib-include", default="/tmp/rlvk_visual_cache/raylib/src")
    args = parser.parse_args()
    props = (TOOLKIT / "map_props.c").read_text()
    flora = (TOOLKIT / "map_props_flora.inl").read_text()
    pieces = [PRELUDE, props[props.index("static inline unsigned int Nature_NextRandom"):
                              props.index("static inline float Nature_Hash01")],
              extract(props, "static inline float Nature_Hash01"),
              extract(flora, "float MapFlora_MeadowPatch"),
              extract(flora, "Color MapProp_GetFlowerSpeciesColor"),
              extract(flora, "static void Flora_ShapeFlower"), PROBE]
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "probe.c"
        path.write_text("\n".join(pieces))
        exe = path.with_suffix("")
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT),
                        "-I", args.raylib_include, str(path), "-lm", "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print("Meadow flower roots, masks, authored beds and deterministic order passed")


if __name__ == "__main__":
    main()
