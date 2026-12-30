"""Run the GPU upload allocator with checked in-memory shader buffers."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
STUBS = r"""
#define CORE_GRANULAR_HEADLESS_TEST 1
#include "core/granular/granular_sim.h"
#include <assert.h>
#include <stddef.h>
#include <string.h>
typedef struct { float seed; } MotionGpuBody;
static bool s_available = true, s_gridReady = true;
static Vector3 s_receiverPoint, s_receiverNormal;
static GranularMaterialProfile s_activeMat;
static float s_cellSize;
enum { GFX_LOW = 1, GFX_HIGH = 3, s_stateA = 4, s_motionBodySsbo = 5 };
static int quality = GFX_HIGH;
static int GfxQuality_Get(void) { return quality; }
static void GranularGpu_ClearGrid(void) { assert(0); }
static float Vector3LengthSqr(Vector3 v) { return v.x*v.x+v.y*v.y+v.z*v.z; }
static Vector3 Vector3Normalize(Vector3 v) { return v; }
const GranularMaterialProfile *GranularSim_GetMaterialProfile(GranularMaterialId id) {
    static GranularMaterialProfile mats[GRANULAR_MAT_COUNT];
    mats[id].grainAspect = 0.5f + 0.01f * (int)id;
    return &mats[id];
}
static MotionGpuBody GranularGpu_PackBodyForGrain(const GranularGrainState *g,
                                                   const GranularMaterialProfile *mat) {
    (void)mat;
    return (MotionGpuBody){g->seed};
}
"""
BUFFERS = r"""
static GranularGpuGrain state[GRANULAR_GPU_MAX_GRAINS], s_uploadBuf[GRANULAR_GPU_MAX_GRAINS];
static MotionGpuBody bodies[GRANULAR_GPU_MAX_GRAINS], s_bodyUploadBuf[GRANULAR_GPU_MAX_GRAINS];
static void rlUpdateShaderBuffer(int id, const void *data, unsigned bytes, unsigned offset) {
    if (id == s_stateA) {
        assert(bytes + offset <= sizeof(state));
        memcpy((char *)state + offset, data, bytes);
    } else {
        assert(id == s_motionBodySsbo && bytes + offset <= sizeof(bodies));
        memcpy((char *)bodies + offset, data, bytes);
    }
}
"""
CHECKS = r"""
static GranularGrainState grains[GRANULAR_GPU_MAX_GRAINS];
static Vector3 zero;
static int emit(int n, int owner, int mat, float life) {
    for (int i=0; i<n; ++i) {
        grains[i] = (GranularGrainState){ .radius=.02f, .lifetime=life, .materialId=mat,
            .owner=owner, .seed=owner+i*.001f };
    }
    return GranularGpu_AppendGrains(grains, n, zero, zero, .06f);
}
int main(void) {
    assert(emit(100, 1, GRANULAR_MAT_DESERT_SAND, .25f)==100 && s_grainVertices==6);
    assert(emit(200, 2, GRANULAR_MAT_DRY_LEAF, .125f)==200 && s_grainVertices==24);
    assert(emit(300, 3, GRANULAR_MAT_ICE_SHARD, .5f)==300 && s_grainVertices==36);
    assert(emit(400, 0, GRANULAR_MAT_SNOW_POWDER, 1.0f)==400);
    assert(state[0].aspect==0.5f && state[600].aspect==0.6f);
    GranularGpu_RemoveOwner(0);
    assert(GranularGpu_GetGrainCount()==1000);
    GranularGpu_RemoveOwner(1);
    GranularGpu_RemoveOwner(3);
    GranularGpu_RemoveOwner(3);
    assert(GranularGpu_GetGrainCount()==600 && s_grainCount==1000 && s_grainVertices==24);
    assert(state[0].life==0 && state[300].life==0 && state[100].life==.125f && state[600].life==1);
    assert(emit(150, 4, GRANULAR_MAT_VOLCANIC_ASH, .5f)==150);
    assert(state[300].seed==grains[100].seed && state[350].life==0);
    for (int i=0; i<1000; ++i) {
        if (state[i].life>0) assert(state[i].seed==bodies[i].seed);
    }
    for (int i=0; i<4; ++i) GranularGpu_AgeSpans(1.0f/64.0f, 0);
    assert(GranularGpu_GetGrainCount()==550 && s_grainVertices==6);
    GranularGpu_RemoveOwner(4);
    assert(GranularGpu_GetGrainCount()==400 && s_spans[0].count==600);
    quality=GFX_LOW;
    assert(emit(1000, 5, GRANULAR_MAT_METAL_SHARD, .5f)==624);
    assert(GranularGpu_GetGrainCount()==1024 && s_grainCount==1024);
    quality=GFX_HIGH;
    assert(emit(4096, 6, GRANULAR_MAT_CRYSTAL_SHARD, .5f)==3072);
    assert(emit(1, 7, GRANULAR_MAT_CRYSTAL_SHARD, .5f)==0);
    GranularGpu_RemoveOwner(6);
    assert(s_grainCount==1024);
    assert(!emit(8, 8, GRANULAR_MAT_CRYSTAL_SHARD, NAN));
    assert(GranularGpu_GetGrainCount()==1024 && s_grainVertices==24);
    for (int i=0; i<28; ++i) GranularGpu_AgeSpans(1.0f/64.0f, 0);
    assert(GranularGpu_GetGrainCount()==0 && s_grainCount==0);
    return 0;
}
"""


def test_granular_gpu():
    src = (ROOT / "core/granular/granular_gpu.c").read_text()
    grain = src[src.index("typedef struct {"):src.index("} GranularGpuGrain;") + len("} GranularGpuGrain;")]
    spans = src[src.index("typedef struct {", src.index("// Each upload")):src.index("static int s_bedVertices")]
    count = src[src.index("int GranularGpu_GetGrainCount("):src.index("void GranularGpu_Clear(")]
    allocator = src[src.index("static int GranularGpu_VertexCount("):src.index("void GranularGpu_SetWaves(")]
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp) / "granular_gpu"
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-I.", "-Icore/tests/stubs",
                        "-x", "c", "-", "-lm", "-o", binary], cwd=ROOT, check=True, text=True,
                       input=STUBS + grain + spans + BUFFERS + count + allocator + CHECKS)
        subprocess.run([binary], check=True)


if __name__ == "__main__":
    test_granular_gpu()
    print("Granular GPU upload, cancellation, span reuse and draw ranges passed")
