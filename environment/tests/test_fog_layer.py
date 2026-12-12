"""Run with python3 environment/tests/test_fog_layer.py (C99 compiler, no GPU).

Compile the scalar GLSL helper and its two accumulation expressions as C.
Use a constant background density so changing the quadrature or the number
of shadow samples cannot change the expected integrated optical depth.
"""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest


SHADERS = Path(__file__).resolve().parents[1] / "volumetric" / "shaders"


def shader_fragment(name, pattern):
    text = (SHADERS / name).read_text(encoding="utf-8")
    match = re.search(pattern, text, re.MULTILINE | re.DOTALL)
    if not match:
        raise AssertionError(f"Cannot locate the fog calculation in {name}: {pattern}")
    return match.group()


def harness():
    source = r"""
#include <assert.h>
#include <math.h>
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
typedef struct { float x, y, z; } vec3;
#define abs fabsf
#define max fmaxf
#define clamp(v, lo, hi) fminf(fmaxf((v), (lo)), (hi))
#define atan atanf

@helper@
#undef atan

static void check(float base, float y0, float y1, float frameFade) {
    const float L = 100.0f;
    const float u_fogDensity = base, heightCoeff = 0.75f, fade = 1.0f;
    const vec3 u_sigmoidParams = {2.4f, 3.4f, 0.5f * base};
    const vec3 startPos = {0, y0, 0}, endPos = {0, y1, 0};
    const vec3 rayOrigin = startPos, rayDir = {0, y1 - y0, 0};

    // Independent double-precision integral, including the horizontal limit.
    double a = (y0 - 2.4) / 3.4, b = (y1 - 2.4) / 3.4;
    double average = a == b ? 1.0 / (1.0 + a*a) : (atan(b) - atan(a)) / (b - a);
    double expected = L * base * (heightCoeff + 0.5 * average);

    float opticalDepth = L * base * heightCoeff;
    @height@
    assert(fabs(opticalDepth - expected) < 2e-5);

    @background@
    const int counts[] = {1, 6, 12, 18, 20, 32};
    for (int k = 0; k < COUNT(counts); ++k) {
        int n = counts[k];
        float tau = 0.0f;
        for (int i = 0; i < n; ++i) {
            // Quadratic receiver-biased intervals used by the raymarch.
            float u0 = (float)i / n, u1 = (float)(i + 1) / n;
            float t0 = u0 * (2 - u0), t1 = u1 * (2 - u1);
            float layer;
            @layer@
            @combined@
            tau += L * (t1 - t0) * rawGlobalDen;
        }
        assert(fabs(tau - expected * frameFade) < 2e-5);
    }
}

int main(void) {
    const float densities[] = {0.0052f, 0.008f, 0.026f};
    const float heights[] = {-5.0f, 0.0f, 2.4f, 2.4001f, 5.8f, 48.0f};
    for (int d = 0; d < COUNT(densities); ++d)
        for (int i = 0; i < COUNT(heights); ++i)
            for (int j = 0; j < COUNT(heights); ++j)
                for (int f = 0; f <= 2; ++f)
                    check(densities[d], heights[i], heights[j], 0.5f * f);
    return 0;
}
"""
    march = "volumetric_fog.fs"
    for marker, shader, pattern in [
        ("helper", "fog_media_common.glsl", r"float\s+FogMeanLayerDensity\s*\(.*?^}"),
        ("height", "height_fog.fs", r"opticalDepth\s*\+=[^;]*FogMeanLayerDensity[^;]*;"),
        ("background", march, r"float\s+globalDensity\s*=[^;]*;"),
        ("layer", march, r"\blayer\s*=[^;]*FogMeanLayerDensity[^;]*;"),
        ("combined", march, r"float\s+rawGlobalDen\s*=[^;]*;"),
    ]:
        source = source.replace(f"@{marker}@", shader_fragment(shader, pattern))
    return source


class FogLayerTest(unittest.TestCase):
    def test_density_and_partition(self):
        with tempfile.TemporaryDirectory() as directory:
            exe = Path(directory) / "fog_layer"
            subprocess.run([os.environ.get("CC", "cc"), "-std=c99", "-x", "c", "-",
                            "-lm", "-o", str(exe)], input=harness(), text=True, check=True)
            subprocess.run([str(exe)], cwd=directory, check=True)


if __name__ == "__main__":
    unittest.main()
