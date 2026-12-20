"""Unit test for the reusable map_megalith_kit toolkit, real Ho Citadel DEM, and zone data."""
from pathlib import Path
import json
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
MK_C = ROOT / "maps/toolkit/map_megalith_kit.c"
MK_H = ROOT / "maps/toolkit/map_megalith_kit.h"
WORLD_DIR = ROOT / "assets/worlds/ho_citadel"
DEM_DIR = ROOT / "assets/maps/ho_citadel"


def check_dem():
    bin_path = DEM_DIR / "elevation.bin"
    meta = json.loads((DEM_DIR / "elevation.json").read_text(encoding="utf-8"))
    raw = bin_path.read_bytes()
    magic, cols, rows, minx, minz, sx, sz = struct.unpack("<8sIIffff", raw[:32])
    assert magic == b"LKDEM1\0\0"
    assert (cols, rows) == (501, 501)
    assert len(raw) == 32 + 4 * cols * rows
    assert minx <= -300 and minz <= -300 and sx == 30 and sz == 30
    assert meta["bake"]["horizontal_crs"] == "EPSG:32648"
    assert "thanh_nha_ho" in meta["placement"]
    assert "dan_te_nam_giao" in meta["placement"]
    assert (DEM_DIR / "NOTICE").is_file()


def check_wiring_and_manifests():
    zd_h = (ROOT / "maps/toolkit/map_zone_data.h").read_text(encoding="utf-8")
    zd_c = (ROOT / "maps/toolkit/map_zone_data.c").read_text(encoding="utf-8")
    for json_kind, enum_name in (
        ("megalith_gate", "MAP_PROP_MEGALITH_GATE"),
        ("dragon_stair", "MAP_PROP_DRAGON_STAIR"),
        ("quarry_block", "MAP_PROP_QUARRY_BLOCK"),
        ("stone_gantry", "MAP_PROP_STONE_GANTRY"),
        ("tiered_altar", "MAP_PROP_TIERED_ALTAR"),
        ("memorial_shrine", "MAP_PROP_MEMORIAL_SHRINE"),
        ("stepped_well", "MAP_PROP_STEPPED_WELL"),
    ):
        assert enum_name in zd_h and enum_name in zd_c and f'"{json_kind}"' in zd_c

    manifest = json.loads((WORLD_DIR / "world_manifest.json").read_text(encoding="utf-8"))
    assert manifest["schema_version"] == 1
    assert manifest["elevation_asset"] == "assets/maps/ho_citadel/elevation.bin"
    anchors = set()
    for entry in manifest["zones"]:
        z = json.loads((WORLD_DIR / entry["file"]).read_text(encoding="utf-8"))
        assert z["id"] == entry["id"] and z["minX"] < z["maxX"] and z["minZ"] < z["maxZ"]
        ids = set()
        for a in z.get("anchors", []):
            assert a["id"] not in anchors
            anchors.add(a["id"])
        for p in z.get("props", []):
            assert p["id"] not in ids
            ids.add(p["id"])
        for c in z.get("colliders", []):
            assert c["id"] not in ids
            ids.add(c["id"])
    for req in (
        "HO_CITADEL_CENTER", "HO_CITADEL_SOUTH_GATE", "HO_CITADEL_NORTH_GATE",
        "HO_CITADEL_EAST_GATE", "HO_CITADEL_WEST_GATE", "HO_CITADEL_DRAGON_STAIR",
        "HO_CITADEL_AN_TON_QUARRY", "HO_CITADEL_STORY_VAULT",
        "HO_CITADEL_BINH_KHUONG", "HO_CITADEL_NAM_GIAO", "HO_CITADEL_GIENG_VUA",
    ):
        assert req in anchors, f"missing anchor {req}"


STUB = r"""
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define PI 3.14159265359f
#define DEG2RAD (PI / 180.0f)
typedef struct { float x, y; } Vector2;
typedef struct { float x, y, z; } Vector3;
typedef struct { unsigned char r, g, b, a; } Color;
typedef struct { int id; } Texture2D;
typedef struct {
    Color propTint; float nightFactor, timeSec; bool shadowPass;
    Vector3 sunDirection; float directLight;
} VillageKitContext;
typedef enum {
    VK_TEX_STONE = 1, VK_TEX_WALL, VK_TEX_PLANK,
    VK_TEX_TILE_NOSE, VK_TEX_RAMMED_EARTH
} VillageKitTexId;

static inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
static inline Vector3 Vector3Subtract(Vector3 a, Vector3 b) { return (Vector3){a.x-b.x, a.y-b.y, a.z-b.z}; }
static inline Vector3 Vector3Scale(Vector3 v, float s) { return (Vector3){v.x*s, v.y*s, v.z*s}; }
static inline Vector3 Vector3CrossProduct(Vector3 a, Vector3 b) {
    return (Vector3){a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
}
static inline float Vector3Length(Vector3 v) { return sqrtf(v.x*v.x + v.y*v.y + v.z*v.z); }
static inline Vector3 Vector3Normalize(Vector3 v) {
    float l = Vector3Length(v);
    return l > 1e-6f ? Vector3Scale(v, 1.0f/l) : (Vector3){0,1,0};
}
static inline Color ColorTint(Color c, Color t) { (void)t; return c; }
static inline Color VillageKit_FaceTint(Color c, Vector3 n) { (void)n; return c; }
static inline Texture2D VillageKit_GetTexture(int id) { return (Texture2D){id}; }
static inline float VillageKit_GetArchTexMeters(int id) { (void)id; return 2.0f; }

static int g_quads = 0, g_cyls = 0, g_spheres = 0;
static void VillageBake_EmitQuad(Texture2D t, bool b, Vector3 a, Vector2 ua, Color ca,
                                 Vector3 p, Vector2 up, Color cp,
                                 Vector3 c, Vector2 uc, Color cc,
                                 Vector3 d, Vector2 ud, Color cd) {
    (void)t; (void)b; (void)ua; (void)up; (void)uc; (void)ud; (void)ca; (void)cp; (void)cc; (void)cd;
    Vector3 n1 = Vector3CrossProduct(Vector3Subtract(p, a), Vector3Subtract(c, a));
    assert(isfinite(n1.x + n1.y + n1.z) && Vector3Length(n1) > 1e-5f);
    if (Vector3Length(Vector3Subtract(c, d)) > 1e-5f) {
        Vector3 n2 = Vector3CrossProduct(Vector3Subtract(c, a), Vector3Subtract(d, a));
        assert(isfinite(n2.x + n2.y + n2.z) && Vector3Length(n2) > 1e-5f);
    }
    g_quads++;
}
static void VillageBake_EmitCylinder(Vector3 pos, float r0, float r1, float h, int s, Color c) {
    (void)r0; (void)r1; (void)h; (void)s; (void)c;
    assert(isfinite(pos.x + pos.y + pos.z));
    g_cyls++;
}
static void VillageBake_EmitCylinderEx(Vector3 a, Vector3 b, float r0, float r1, int s, Color c) {
    (void)r0; (void)r1; (void)s; (void)c;
    assert(isfinite(a.x + a.y + a.z + b.x + b.y + b.z));
    g_cyls++;
}
static void VillageBake_EmitSphereEx(Vector3 p, float r, int rg, int sl, Color c) {
    (void)r; (void)rg; (void)sl; (void)c;
    assert(isfinite(p.x + p.y + p.z));
    g_spheres++;
}
"""

BODY = r"""
int main(void) {
    MegalithKit_DrawStoneWallSpan((Vector3){-110, 3, 110}, (Vector3){110, 3, 110}, 6.2f, 5.4f, 100.0f, 20.0f, 1u);
    MegalithKit_DrawPomeloArchGate((Vector3){0, 3, 110}, 0.0f, 3, 22.0f, 9.6f, 2u);
    MegalithKit_DrawPomeloArchGate((Vector3){110, 3, 0}, 90.0f, 1, 13.4f, 7.8f, 3u);
    MegalithKit_DrawHeadlessDragonStair((Vector3){0, 3, 10}, 0.0f, 6.8f, 1.85f, 6.8f, 4u);
    MegalithKit_DrawQuarryBlock((Vector3){-152, 3, 4}, 90.0f, 4.6f, 1.7f, 1.35f, true, 5u);
    MegalithKit_DrawStoneGantry((Vector3){-162, 3, -6}, 90.0f, 6.8f, 6u);
    MegalithKit_DrawTieredAltar((Vector3){0, 3, 182}, 0.0f, 24.0f, 4, 7u);
    MegalithKit_DrawMemorialSlabShrine((Vector3){160, 3, 16}, -90.0f, 8u);
    MegalithKit_DrawSteppedWell((Vector3){34, 3, 178}, 0.0f, 8.4f, 9u);
    assert(g_quads > 1000 && g_cyls > 30 && g_spheres >= 1);
    printf("ok: quads=%d cyls=%d spheres=%d\n", g_quads, g_cyls, g_spheres);
    return 0;
}
"""


def check_c_geometry():
    src = MK_C.read_text(encoding="utf-8")
    src = src.replace('#include "maps/toolkit/map_megalith_kit.h"', "")
    src = src.replace('#include "raymath.h"', "")
    hdr = MK_H.read_text(encoding="utf-8")
    hdr = hdr.replace('#include "maps/toolkit/map_village_kit.h"', "")
    hdr = hdr.replace('#include "raylib.h"', "")
    with tempfile.TemporaryDirectory() as td:
        cfile = Path(td) / "megalith_test.c"
        exe = Path(td) / "megalith_test"
        cfile.write_text(STUB + hdr + src + BODY, encoding="utf-8")
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-lm", str(cfile), "-o", str(exe)], check=True)
        out = subprocess.run([str(exe)], check=True, text=True, capture_output=True)
        print(out.stdout.strip())


if __name__ == "__main__":
    check_dem()
    check_wiring_and_manifests()
    check_c_geometry()
    print("PASS: test_ho_citadel.py")
