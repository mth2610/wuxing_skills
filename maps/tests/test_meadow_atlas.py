"""Exercise the production blade compressor against an independent decoder."""
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
SOURCE = r"""
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
typedef struct {float x, y, z, w;} Vector4;
#include "maps/toolkit/map_props_meadow_atlas.inl"

static void DecodePair(float lane, float quantum, float *delta) {
    const unsigned int bits = (unsigned int)lane;
    assert((float)bits == lane && bits < 16777216u);
    delta[0] = ((int)(bits & 4095u) - 2047) * quantum;
    delta[1] = ((int)(bits >> 12) - 2047) * quantum;
}

int main(void) {
    // World anchors are near the largest supplied map, with both signs exercised.
    const Vector4 root = {740,-17,-1025,65535};
    float maxError = 0.0f;
    for (int blade = 0; blade < 8192; ++blade) {
        Vector4 src[5];
        Vector4 dst[4];
        float delta[12];
        for (int p = 0; p < 4; ++p) {
            const float x = sinf(blade * 0.325f + p * 2.6f) * NATURE_ATLAS_MAX_OFFSET;
            const float y = cosf(blade * 0.115f + p * 3.6f) * NATURE_ATLAS_MAX_OFFSET;
            const float z = sinf(blade * 0.141f - p * 1.1f) * NATURE_ATLAS_MAX_OFFSET;
            src[p] = (Vector4){root.x + x, root.y + y, root.z + z, 0.0f};
        }
        src[0].w = blade * 0.0002f;
        src[1].w = 0.006f + blade * 0.000001f;
        src[2].w = 16777215.0f - blade;
        src[3].w = 16777215.0f;
        src[4] = root;
        assert(NatureAtlas_PackBlade(src, dst));
        assert(memcmp(&src[4], &dst[3], sizeof root) == 0);
        assert(dst[0].w == src[0].w && dst[1].w == src[1].w);
        assert(dst[2].x == src[2].w && dst[2].y == src[3].w);
        float q = dst[2].z;
        DecodePair(dst[0].x, q, delta);
        DecodePair(dst[0].y, q, delta + 2);
        DecodePair(dst[0].z, q, delta + 4);
        DecodePair(dst[1].x, q, delta + 6);
        DecodePair(dst[1].y, q, delta + 8);
        DecodePair(dst[1].z, q, delta + 10);
        for (int p = 0; p < 4; ++p) {
            maxError = fmaxf(maxError, fabsf(root.x + delta[3 * p] - src[p].x));
            maxError = fmaxf(maxError, fabsf(root.y + delta[3 * p + 1] - src[p].y));
            maxError = fmaxf(maxError, fabsf(root.z + delta[3 * p + 2] - src[p].z));
        }
    }
    assert(maxError < 0.00104f);
    Vector4 tiny[5] = {{0}};
    Vector4 packed[4];
    assert(NatureAtlas_PackBlade(tiny, packed));
    tiny[2].y = 10;
    assert(!NatureAtlas_PackBlade(tiny, packed));
    tiny[2].y = NAN;
    assert(!NatureAtlas_PackBlade(tiny, packed));
    printf("Blade atlas: 8192 round trips, RGB24/width/phase/root/metadata exact, "
           "maximum component error %.3f mm\n", maxError * 1000);
}
"""

with tempfile.TemporaryDirectory() as temporary:
    source = Path(temporary) / "test.c"
    executable = source.with_suffix("")
    source.write_text(SOURCE)
    subprocess.run(["cc", "-I", str(ROOT), "-std=c99", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined,float-cast-overflow",
                    str(source), "-lm", "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
