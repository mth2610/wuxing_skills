"""Check the shader's dry, wet, rock and path partition over the full unit cube."""
from pathlib import Path
import subprocess
import tempfile

SHADERS = Path(__file__).resolve().parents[1] / "toolkit/shaders"
layers = (SHADERS / "terrain_layers.glsl").read_text()
start = layers.index("vec4 TerrainLayerWeights(")
function = layers[start:layers.index("\n}", start) + 2]
for name in ("ground_splat.fs", "ground_splat_mobile.fs"):
    source = (SHADERS / name).read_text()
    assert "TerrainLayerWeights(" in source and "TerrainProject(" in source
    assert "wWetSoil = clamp(1.0 - wGrass" not in source

# Keep the production arithmetic. Adapt only GLSL built-ins and constructor.
probe = r"""
#include <assert.h>
#include <math.h>
#include <stdio.h>
typedef struct { float grass, dry, wet, path; } vec4;
#define vec4(a,b,c,d) ((vec4){a,b,c,d})
#define max fmaxf
""" + function + r"""
int main(void) {
    int count = 0;
    for (int a = 0; a <= 10; ++a)
    for (int b = 0; b <= 10; ++b)
    for (int c = 0; c <= 10; ++c)
    for (int d = 0; d <= 10; ++d)
    for (int e = 0; e <= 10; ++e)
    for (int f = 0; f <= 10; ++f) {
        float path = c / 10.0f;
        vec4 w = TerrainLayerWeights(a/10.0f, b/10.0f, path, d/10.0f, e/10.0f, f/10.0f);
        assert(w.grass >= -1e-6f && w.dry >= -1e-6f && w.wet >= -1e-6f && w.path == path);
        assert(fabsf(w.grass + w.dry + w.wet + w.path - 1.0f) < 1e-6f);
        if (f == 10 || e == 10) assert(w.grass == 0);
        if (a == 10 && !b) {
            assert(w.wet == 0);
            if (f == 10) assert(fabsf(w.dry - (1.0f - path)) < 1e-6f);
        }
        if (b == 10 && !e) assert(fabsf(w.wet - (1.0f - path)) < 1e-6f);
        ++count;
    }
    printf("PASS: %d normalized terrain blends and dry/shore limits\n", count);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "layers"
    subprocess.run(["cc", "-std=c99", "-O2", "-x", "c", "-", "-lm", "-o", str(exe)],
                   input=probe, text=True, check=True)
    subprocess.run([str(exe)], check=True)
