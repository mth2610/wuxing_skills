#!/usr/bin/env python3
"""Run the production pass counters with deterministic CPU-only flushes."""

from pathlib import Path
import os
import subprocess
import tempfile


STUBS = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint64_t u64;
typedef uint32_t u32;
typedef double f64;
static struct { bool frameActive; } RLVK;
static bool enabled, pending;
static int flushes;
static int rlvkDebugFlag(const char *name, int *cache) {
    assert(strcmp(name, "RLVK_PASS_MARK") == 0);
    return *cache = enabled;
}
static void rlDrawRenderBatchActive(void);
static void rlvkWaitInFlightFrames(void) {}
static void rlvkFlushFrame(void) { ++flushes; }
static f64 rlvkProfileNow(void) { static f64 t; return ++t; }
#define TRACELOG(level, ...) do { printf(__VA_ARGS__); puts(""); } while (0)
"""

CHECKS = r"""
static void rlDrawRenderBatchActive(void) {
    if (pending) rlvkPassDraw(6, 2, 1, false);
    pending = false;
}
int main(void) {
    RLVK.frameActive = true;
    rlvkPassMark("disabled");
    rlvkPassDraw(42, 14, 1, false);
    assert(!flushes && !s_markGeometry.draws);
    enabled = true;
    for (int window = 0; window < 2; ++window) {
        for (int frame = 0; frame < 120; ++frame) {
            rlvkPassDraw(123, 41, 1, false);
            rlvkPassMark("frame_start");
            if (!window) {
                rlvkPassDraw(60000, 20000, 100000, false);
                rlvkPassDraw(0, 0, 0, true);
                pending = true;
            }
            rlvkPassMark("mesh");
            if ((frame % 3) == 0) {
                rlvkPassDraw(4, 2, 1, false);
                rlvkPassDraw(8, 0, 1, false);
                rlvkPassMark("strip_lines");
            }
            rlvkPassMark("frame_end");
        }
    }
    return 0;
}
"""


def main():
    src = Path(__file__).resolve().parents[1] / "third_party/vulkan/rlvk/rlvk_renderpass.inl"
    text = src.read_text()
    start = text.index("#define RLVK_PASS_MARK_MAX")
    end = text.index("\n}", text.index("void rlvkPassMark(", start)) + 2
    with tempfile.TemporaryDirectory() as directory:
        exe = Path(directory) / "pass_geometry"
        subprocess.run([os.environ.get("CC", "cc"), "-std=c99", "-Wall", "-Werror",
                        "-x", "c", "-", "-o", exe], check=True,
                       input=STUBS + text[start:end] + CHECKS, text=True)
        output = subprocess.check_output([exe], text=True)
    rows = [line for line in output.splitlines() if line.startswith("VKGEOM ")]
    assert rows[0] == ("VKGEOM mesh hits=120 draws=360 indirect=120 "
                       "vertices=720000000720 triangles=240000000240")
    assert rows[3] == "VKGEOM mesh hits=120 draws=0 indirect=0 vertices=0 triangles=0"
    assert rows[1::3] == ["VKGEOM strip_lines hits=40 draws=80 indirect=0 vertices=480 triangles=80"] * 2
    assert rows[2::3] == ["VKGEOM frame_end hits=120 draws=0 indirect=0 vertices=0 triangles=0"] * 2
    print("PASS: disabled counters, deferred flush, 64-bit totals, sparse marks and window reset")


if __name__ == "__main__":
    main()
