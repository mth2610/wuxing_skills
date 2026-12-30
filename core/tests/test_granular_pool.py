"""Exercise production cluster submission, wave slots and cancellation without a GPU."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
STUBS = r'''
#define CORE_GRANULAR_HEADLESS_TEST 1
#include "core/granular/granular_dem_cpu.inl"
#include <assert.h>

enum { GFX_LOW = 1, GFX_HIGH = 3 };
static int gpuCount, gpuRemoved;
static int GfxQuality_Get(void) { return GFX_LOW; }
bool GranularGpu_Init(void) { return false; }
bool GranularGpu_IsAvailable(void) { return true; }
void GranularGpu_Unload(void) {}
void GranularSim_ClearMapBed(void) {}
void GranularGpu_Clear(void) { gpuCount = 0; }
int GranularGpu_GetGrainCount(void) { return gpuCount; }
void GranularGpu_RemoveOwner(int owner) { gpuRemoved = owner; }
void GranularGpu_UploadGrains(const GranularGrainState *g, int n, Vector3 p, Vector3 up,
                             float cell, const GranularMaterialProfile *m) {
    assert(g && p.y == 0 && up.y == 1 && cell > 0 && m);
    gpuCount = n;
}
int GranularGpu_AppendGrains(const GranularGrainState *g, int n, Vector3 p, Vector3 up, float cell) {
    assert(g && p.y == 0 && up.y == 1 && cell > 0);
    gpuCount += n;
    return n;
}
float Vector3LengthSqr(Vector3 v) { return v.x * v.x + v.y * v.y + v.z * v.z; }
Vector3 Vector3Normalize(Vector3 v) { assert(Vector3LengthSqr(v) == 1); return v; }
'''
CHECKS = r'''
int main(void) {
    Vector3 p = {0}, up = {0,1,0};
    GranularGrainState grains[2] = {{.radius = 0.03f, .lifetime = 1, .owner = 7},
                                    {.radius = 0.02f, .lifetime = 1, .owner = 8}};
    unsigned gen = GranularSim_GetGeneration();
    assert(!GranularSim_AppendCluster(grains, 2, p, up));
    assert(GranularSim_AppendCluster(grains, 1, p, up) == 1);
    assert(GranularSim_AppendCluster(grains+1, 1, p, up) == 1);
    assert(GranularSim_AppendCluster(grains, 1, p, up) == 1);
    assert(GranularSim_ScatterBed(p, 1, 1, NULL, 0, 0, 1, 42) == 1);
    assert(GranularSim_GetAvailableCount() == GRANULAR_CPU_MAX_GRAINS - 4);
    assert(GranularSim_GetGeneration() == gen);
    GranularWaveDesc w = {.kind = GRANULAR_WAVE_RADIAL_IMPULSE, .duration = 1};
    for (int i = 0; i < GRANULAR_MAX_ACTIVE_WAVES; i++) {
        w.owner = i ? i == 1 ? 7 : 8 : 0;
        assert(GranularSim_SpawnWave(&w) == i);
    }
    s_waves[0].elapsed = 0.8f;
    assert(GranularSim_SpawnWave(&w) == -1 && s_waves[0].elapsed == 0.8f);
    GranularSim_RemoveOwner(0);
    assert(s_cpuGrainCount == 4 && s_waves[0].kind);
    GranularSim_RemoveOwner(7);
    assert(s_cpuGrainCount == 2 && s_cpuGrains[0].owner == 8 && !s_cpuGrains[1].owner);
    assert(!s_waves[1].kind && s_waves[2].kind && s_waves[0].kind);
    assert(GranularSim_SpawnWave(&w) == 1);
    grains[0].radius = 0;
    assert(!GranularSim_SpawnCluster(grains, 1, p, up));
    assert(GranularSim_GetGeneration() == gen && s_cpuGrainCount == 2);
    assert(GranularSim_SpawnCluster(grains+1, 1, p, up) == 1);
    assert(GranularSim_GetGeneration() == gen+1 && s_waveCount == 1 && s_waves[0].kind);
    GranularSim_RemoveOwner(8);
    assert(!s_cpuGrainCount && GranularSim_GetGeneration() == gen+1);
    GranularSim_Reset();
    assert(!s_waveCount && GranularSim_GetGeneration() == gen+2);
    s_usingGpu = true;
    assert(GranularSim_ScatterBed(p, 1, 1023, NULL, 0, 0, 1, 42) == 1023);
    assert(GranularSim_GetAvailableCount() == 1);
    assert(GranularSim_AppendCluster(grains+1, 1, p, up) == 1);
    assert(!GranularSim_GetAvailableCount() && GranularSim_GetGeneration() == gen+2);
    GranularSim_RemoveOwner(8);
    assert(gpuRemoved == 8);
}
'''


def test_granular_pool():
    src = (ROOT / "core/granular/granular_sim.c").read_text()
    state = src[src.index("static GranularGrainState s_cpuGrains"):src.index("#define GRANULAR_BED_GRID_DIM")]
    pool = src[src.index("static float GranularSim_Hash01"):src.index("void GranularSim_ClearWaves(")]
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp) / "pool"
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-Wno-unused-variable",
                        "-I.", "-Icore/tests/stubs", "-x", "c", "-", "-lm", "-o", binary],
                       cwd=ROOT, check=True, text=True, input=STUBS + state + pool + CHECKS)
        subprocess.run([binary], check=True)


if __name__ == "__main__":
    test_granular_pool()
    print("Granular owner isolation, capacity, wave slots and generation passed")
