"""Exercise production map bed seeding and promotion with a bounded append stub."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
STUBS = r'''
#define CORE_GRANULAR_HEADLESS_TEST 1
#include "core/granular/granular_sim.h"
#include <assert.h>
#include <stddef.h>

static bool s_granularInit = true, s_usingGpu;
static int gpuCount, gpuHides, accepted;
int GranularSim_GetAvailableCount(void) { return GRANULAR_CPU_MAX_GRAINS; }
bool GranularSim_Init(void) { return true; }
int GranularSim_GetActiveCount(void) { return 0; }
bool GranularGpu_IsAvailable(void) { return s_usingGpu; }
void GranularGpu_ClearBed(void) { gpuCount = 0; }
void GranularGpu_UploadBed(const GranularGrainState *grains, int n) {
    assert(grains && s_usingGpu);
    gpuCount = n;
}
void GranularGpu_HideBedIndices(const int *indices, int n) {
    assert(indices && n > 0 && n <= gpuCount);
    gpuHides += n;
}
int GranularSim_AppendCluster(const GranularGrainState *g, int n, Vector3 p, Vector3 up) {
    assert(g && n > 0 && p.y == 0 && up.y == 1);
    for (int i = 0; i < n; i++) assert(g[i].owner == 0);
    return n < accepted ? n : accepted;
}
'''
CHECKS = r'''
static void onWake(void *ctx, const int *indices, int n) {
    unsigned *mask = ctx;
    assert(n > 0 && n <= accepted);
    for (int i = 0; i < n; i++) {
        assert(indices[i] >= 0 && indices[i] < 3);
        unsigned bit = 1u << indices[i];
        assert(!(*mask & bit));
        *mask |= bit;
    }
}
int main(void) {
    Vector3 origin = {0};
    GranularGrainState g[3] = {
        {.position = {2, 0, 0}, .radius = 0.02f},
        {.position = {0, 0, 0}, .radius = 0.02f},
        {.position = {1, 0, 0}, .radius = 0.02f}
    };
    for (int gpu = 0; gpu <= 1; ++gpu) {
        unsigned mask = 0;
        s_usingGpu = gpu;
        assert(GranularSim_SeedMapBedFromGrains(g, 3) == 3 && gpuCount == 3 * gpu);
        assert(GranularSim_SeedExternalMapBed(g, 3, onWake, &mask) == 3 && gpuCount == 0);
        accepted = 0;
        assert(GranularSim_WakeMapBedNear(origin, 3, origin) == 0 && mask == 0);
        accepted = 1;
        assert(GranularSim_WakeMapBedNear(origin, 3, origin) == 1 && mask == 2);
        assert(GranularSim_WakeMapBedNear(origin, 0.5f, origin) == 0);
        accepted = 2;
        assert(GranularSim_WakeMapBedNear(origin, 3, origin) == 2 && mask == 7);
        assert(GranularSim_WakeMapBedNear(origin, 3, origin) == 0 && gpuHides == 0);
        assert(GranularSim_SeedMapBedFromGrains(g, 3) == 3 && gpuCount == 3 * gpu);
        assert(GranularSim_WakeMapBedNear(origin, 3, origin) == 2 && gpuHides == 2 * gpu);
        assert(GranularSim_SeedExternalMapBed(g, 3, onWake, &mask) == 3);
        // Adjacent sleepers share one cell. A partial append must leave
        // the tail linked and preserve the original callback indices.
        GranularGrainState same[3] = {g[0], g[0], g[0]};
        same[1].owner = 33;
        mask = 0;
        assert(GranularSim_SeedExternalMapBed(same, 3, onWake, &mask) == 3);
        assert(GranularSim_WakeMapBedNear(origin, 3, origin) == 2 && mask == 6);
        assert(GranularSim_WakeMapBedNear(origin, 3, origin) == 1 && mask == 7);
        for (int i = 0; i < GRANULAR_BED_GRID_DIM * GRANULAR_BED_GRID_DIM; i++)
            assert(s_bedCellHead[i] == -1);
        GranularSim_ClearMapBed();
        assert(!s_bedWake && !s_bedWakeCtx && !GranularSim_GetMapBedCount());
    }
}
'''


def test_granular_bed():
    src = (ROOT / 'core/granular/granular_sim.c').read_text()
    state = src[src.index('#define GRANULAR_BED_GRID_DIM'):src.index('bool GranularSim_Init(')]
    bed = src[src.index('void GranularSim_ClearMapBed('):src.index('int GranularSim_GetActiveCount(')]
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp) / 'bed'
        subprocess.run(['cc', '-std=c99', '-Wall', '-Wextra', '-Werror', '-I.', '-Icore/tests/stubs',
                        '-x', 'c', '-', '-lm', '-o', binary], cwd=ROOT, check=True,
                       text=True, input=STUBS + state + bed + CHECKS)
        subprocess.run([binary], check=True)


if __name__ == '__main__':
    test_granular_bed()
    print("Map bed render ownership and accepted wake indices passed")
