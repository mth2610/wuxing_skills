"""Verify MapWorldStream hysteresis streaming, spatial dispatch, and seamless patch border snapping."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
STREAM_C = (ROOT / "maps/toolkit/map_world_stream.c").read_text()
REGION_INL = (ROOT / "maps/toolkit/map_props_region.inl").read_text()


def extract_fn(source: str, signature: str) -> str:
    start = source.index(signature)
    return source[start:source.index("\n}", start) + 2] + "\n"


HARNESS = r"""
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { float x, y; } Vector2;
typedef struct { float x, y, z; } Vector3;
typedef struct { Vector3 min, max; } BoundingBox;
typedef struct { unsigned char r, g, b, a; } Color;
typedef struct { unsigned int id; } Shader;
typedef struct { unsigned int id; } Texture2D;
typedef struct { int meshCount; } Model;
typedef struct { float m0; } Matrix;
typedef struct { Vector3 position, target; } Camera3D;
typedef struct { int dummy; } MapLightingController;
typedef struct { int dummy; } MapSurfaceLightingState;

typedef struct {
    float *heights;
    int cols, rows;
    float minX, minZ, stepX, stepZ;
} MapRegionTerrain;

typedef struct {
    float minX, minZ, maxX, maxZ;
    float step;
    int cols, rows;
    Model model;
    Model proxyModel;
    BoundingBox bounds;
    bool ready;
    bool proxyReady;
} MapRegionPatch;

static float Clamp(float v, float lo, float hi) { return fmaxf(lo, fminf(v, hi)); }
static float Lerp(float a, float b, float t) { return a + (b - a) * t; }
static Vector3 Vector3Normalize(Vector3 v) {
    float l = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
    return l > 1e-6f ? (Vector3){v.x / l, v.y / l, v.z / l} : (Vector3){0, 1, 0};
}

#define LOG_INFO 0
static void TraceLog(int lvl, const char *fmt, ...) { (void)lvl; (void)fmt; }

// Stubs for env_shadow & region draw/unload
static bool s_shadowNeedsCapture = true;
static int s_shadowCaptures = 0;
static int s_shadowInvalidations = 0;
static Vector3 s_lastShadowCenter = {0};
static void EnvShadow_InvalidateStaticCache(void) { s_shadowInvalidations++; s_shadowNeedsCapture = true; }
static bool EnvShadow_NeedsStaticCapture(void) { return s_shadowNeedsCapture; }
static void EnvShadow_BeginStaticCapture(Vector3 c, float r) { (void)r; s_lastShadowCenter = c; }
static bool EnvShadow_IsCapturing(void) { return true; }
static Shader EnvShadow_GetDepthShader(void) { return (Shader){1}; }
static void EnvShadow_EndStaticCapture(void) { s_shadowCaptures++; s_shadowNeedsCapture = false; }

static int s_highResUnloads = 0;
static int s_fullUnloads = 0;
static void MapProp_UnloadRegionPatchHighRes(MapRegionPatch *p) { if (p) { p->ready = false; s_highResUnloads++; } }
static void MapProp_UnloadRegionPatch(MapRegionPatch *p) { if (p) { p->ready = false; p->proxyReady = false; s_fullUnloads++; } }
static void MapProp_DrawRegionPatch(const MapRegionPatch *p, Vector3 e, float d, Color t, Shader s, Texture2D o) {
    (void)p; (void)e; (void)d; (void)t; (void)s; (void)o;
}
"""

STREAM_HEADER = (ROOT / "maps/toolkit/map_world_stream.h").read_text()
# Strip external includes from header & source for standalone C test
STREAM_HEADER_CLEAN = "\n".join(
    line for line in STREAM_HEADER.splitlines()
    if not line.startswith("#include \"")
)
STREAM_C_CLEAN = "\n".join(
    line for line in STREAM_C.splitlines()
    if not line.startswith("#include \"")
)

REGION_FUNCS = (
    extract_fn(REGION_INL, "bool MapProp_InitRegionPatch(") +
    extract_fn(REGION_INL, "bool MapProp_PointInsideRegionPatch(") +
    extract_fn(REGION_INL, "bool MapProp_SampleRegionPatchSurface(") +
    extract_fn(REGION_INL, "float MapProp_SnapRegionPatchBorderHeight(")
)

TEST_MAIN = r"""
typedef struct {
    int loads, unloads, updates, collisions;
    float heightOffset;
} MockZone;

static float MockShape(float x, float z, float demY, void *u) {
    (void)x; (void)z;
    return demY + ((MockZone *)u)->heightOffset;
}
static bool MockLoad(void *u) { ((MockZone *)u)->loads++; return true; }
static void MockUnload(void *u) { ((MockZone *)u)->unloads++; }
static void MockUpdate(float dt, Vector3 f, void *u) { (void)dt; (void)f; ((MockZone *)u)->updates++; }
static void MockCollide(Vector3 *p, float r, float s, float *g, void *u) {
    (void)p; (void)r; (void)s; (void)g; ((MockZone *)u)->collisions++;
}
static void MockCaster(Shader d, bool sp, void *u) { (void)d; (void)sp; (void)u; }

static float NonLinearHeight(float x, float z, void *ctx) {
    (void)ctx;
    return 10.0f + 0.01f * x + 0.005f * z + 3.0f * sinf(x * 0.13f) * cosf(z * 0.11f);
}

int main(void) {
    // 1. Test hysteresis streaming & per-frame load budget
    MapWorldStream stream;
    MapWorldStream_Init(&stream);

    MockZone zA = {.heightOffset = 5.0f};
    MockZone zB = {.heightOffset = 12.0f};
    MapRegionPatch patchB = {0};
    assert(MapProp_InitRegionPatch(&patchB, 2760.0f, 0.0f, 3150.0f, 360.0f, 2.5f));
    assert(patchB.cols == 157 && patchB.rows == 145);

    int idxA = MapWorldStream_RegisterZone(&stream, &(MapWorldZoneDesc){
        .id = "hang_mat_rong",
        .minX = -120.0f, .minZ = -300.0f, .maxX = 90.0f, .maxZ = -120.0f,
        .loadRadius = 300.0f, .unloadRadius = 400.0f,
        .vtable = { .shapeHeight = MockShape, .load = MockLoad, .unload = MockUnload,
                    .update = MockUpdate, .resolveCollision = MockCollide },
        .user = &zA,
    });
    int idxB = MapWorldStream_RegisterZone(&stream, &(MapWorldZoneDesc){
        .id = "thanh_lam_kinh",
        .minX = 2760.0f, .minZ = 0.0f, .maxX = 3150.0f, .maxZ = 360.0f,
        .loadRadius = 600.0f, .unloadRadius = 740.0f,
        .terrainPatch = &patchB,
        .vtable = { .shapeHeight = MockShape, .load = MockLoad, .unload = MockUnload,
                    .update = MockUpdate, .resolveCollision = MockCollide },
        .user = &zB,
    });
    assert(idxA == 0 && idxB == 1);
    assert(MapWorldStream_FindZone(&stream, "thanh_lam_kinh") == idxB);

    // At Bãi Dâu (0, 0): hang_mat_rong is 120m away (loads), thanh_lam_kinh is 2760m away (stays unloaded)
    MapWorldStream_UpdateStreaming(&stream, (Vector3){0.0f, 0.0f, 0.0f}, 1);
    assert(MapWorldStream_IsZoneActive(&stream, idxA));
    assert(!MapWorldStream_IsZoneActive(&stream, idxB));
    assert(zA.loads == 1 && zB.loads == 0);

    // Hysteresis check: move to z = 230 (350m from hang_mat_rong: > loadRadius 300, < unloadRadius 400 -> stays ACTIVE!)
    MapWorldStream_UpdateStreaming(&stream, (Vector3){0.0f, 0.0f, 230.0f}, 1);
    assert(MapWorldStream_IsZoneActive(&stream, idxA));
    assert(zA.unloads == 0);

    // Move to Thành Lam Kinh (2970, 170): hang_mat_rong unloads, thanh_lam_kinh loads
    MapWorldStream_UpdateStreaming(&stream, (Vector3){2970.0f, 13.0f, 170.0f}, 1);
    assert(!MapWorldStream_IsZoneActive(&stream, idxA));
    assert(MapWorldStream_IsZoneActive(&stream, idxB));
    assert(zA.unloads == 1 && zB.loads == 1);

    // Update & Collision only hit active zone B
    MapWorldStream_Update(&stream, 0.016f, (Vector3){2970.0f, 13.0f, 170.0f});
    assert(zA.updates == 0 && zB.updates == 1);
    Vector3 pos = {2970.0f, 13.0f, 170.0f};
    float gy = 0.0f;
    MapWorldStream_ResolveCollision(&stream, &pos, 0.5f, 0.5f, &gy);
    assert(zA.collisions == 0 && zB.collisions == 1);

    // ShapeHeight works regardless of loaded state
    assert(fabsf(MapWorldStream_ShapeHeight(&stream, -20.0f, -195.0f, 10.0f) - 15.0f) < 1e-4f);
    assert(fabsf(MapWorldStream_ShapeHeight(&stream, 2970.0f, 170.0f, 10.0f) - 22.0f) < 1e-4f);
    assert(MapWorldStream_IsInsideAnyPatch(&stream, 2970.0f, 170.0f));
    assert(!MapWorldStream_IsInsideAnyPatch(&stream, 0.0f, 0.0f));

    // 2. Test dynamic static shadow recentering
    MapWorldStream_UpdateStaticShadow(&stream, (Vector3){10.0f, 0.0f, -10.0f},
                                      (Vector3){5.0f, 0.0f, -15.0f}, 105.0f, 60.0f, MockCaster, NULL);
    assert(s_shadowCaptures == 1 && fabsf(s_lastShadowCenter.x - 5.0f) < 1e-4f);
    MapWorldStream_UpdateStaticShadow(&stream, (Vector3){2970.0f, 0.0f, 170.0f},
                                      (Vector3){5.0f, 0.0f, -15.0f}, 105.0f, 60.0f, MockCaster, NULL);
    assert(s_shadowInvalidations == 1 && s_shadowCaptures == 2);
    assert(fabsf(s_lastShadowCenter.x - 2972.0f) < 1e-4f); // snapped to 4m grid

    // 3. Test 0.000m T-junction border closure between 2.5m patch and 30m DEM
    float dummyH = 0.0f;
    MapRegionTerrain region = { .heights = &dummyH, .cols = 501, .rows = 401,
                                .minX = -7500.0f, .minZ = -6000.0f, .stepX = 30.0f, .stepZ = 30.0f };
    // Check midpoint on west edge x = 2760, z = 15 (between DEM z=0 and z=30)
    float snapped = MapProp_SnapRegionPatchBorderHeight(&region, &patchB, 2760.0f, 15.0f, NonLinearHeight, NULL);
    float expectedEdge = 0.5f * (NonLinearHeight(2760.0f, 0.0f, NULL) + NonLinearHeight(2760.0f, 30.0f, NULL));
    assert(fabsf(snapped - expectedEdge) < 1e-5f);

    // Check south edge z = 360, x = 2775 (midpoint between DEM x=2760 and x=2790)
    float snappedS = MapProp_SnapRegionPatchBorderHeight(&region, &patchB, 2775.0f, 360.0f, NonLinearHeight, NULL);
    float expectedS = 0.5f * (NonLinearHeight(2760.0f, 360.0f, NULL) + NonLinearHeight(2790.0f, 360.0f, NULL));
    assert(fabsf(snappedS - expectedS) < 1e-5f);

    MapWorldStream_Unload(&stream);
    assert(zB.unloads == 1 && s_fullUnloads == 1);
    printf("test_world_stream: ALL CHECKS PASSED\n");
    return 0;
}
"""


def main():
    source = HARNESS + "\n" + REGION_FUNCS + "\n" + STREAM_HEADER_CLEAN + "\n" + STREAM_C_CLEAN + "\n" + TEST_MAIN
    with tempfile.TemporaryDirectory(prefix="wuxing-world-stream-") as tmp:
        c_file = Path(tmp) / "test_world_stream.c"
        exe = Path(tmp) / "test_world_stream"
        c_file.write_text(source, encoding="utf-8")
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", str(c_file), "-lm", "-o", str(exe)], check=True)
        res = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
        print(res.stdout.strip())


if __name__ == "__main__":
    main()
