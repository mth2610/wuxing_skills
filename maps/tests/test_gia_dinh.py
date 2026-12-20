"""Unit test for the reusable map_port_kit toolkit, real Gia Dinh DEM, and zone data."""
from pathlib import Path
import json
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PORT_C = ROOT / "maps/toolkit/map_port_kit.c"
PORT_H = ROOT / "maps/toolkit/map_port_kit.h"
WORLD_DIR = ROOT / "assets/worlds/gia_dinh"
DEM_DIR = ROOT / "assets/maps/gia_dinh"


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
    assert "thanh_gia_dinh" in meta["placement"]
    assert "ba_son_shipyard" in meta["placement"]
    assert "cho_ben_thanh" in meta["placement"]
    assert (DEM_DIR / "NOTICE").is_file()


def check_wiring_and_manifests():
    zd_h = (ROOT / "maps/toolkit/map_zone_data.h").read_text(encoding="utf-8")
    zd_c = (ROOT / "maps/toolkit/map_zone_data.c").read_text(encoding="utf-8")
    for json_kind, enum_name in (
        ("vauban_gate", "MAP_PROP_VAUBAN_GATE"),
        ("river_junk", "MAP_PROP_RIVER_JUNK"),
        ("shipyard_slipway", "MAP_PROP_SHIPYARD_SLIPWAY"),
        ("shophouse_row", "MAP_PROP_SHOPHOUSE_ROW"),
        ("hat_boi_stage", "MAP_PROP_HAT_BOI_STAGE"),
        ("nipa_palm", "MAP_PROP_NIPA_PALM"),
        ("water_shrine", "MAP_PROP_WATER_SHRINE"),
    ):
        assert enum_name in zd_h and enum_name in zd_c and f'"{json_kind}"' in zd_c

    manifest = json.loads((WORLD_DIR / "world_manifest.json").read_text(encoding="utf-8"))
    assert manifest["schema_version"] == 1
    assert manifest["elevation_asset"] == "assets/maps/gia_dinh/elevation.bin"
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
        "GIA_DINH_BAT_QUAI", "GIA_DINH_SOUTH_GATE", "GIA_DINH_EAST_GATE",
        "GIA_DINH_NORTH_GATE", "GIA_DINH_WEST_GATE", "GIA_DINH_BEN_NGHE_MARKET",
        "GIA_DINH_BEN_NGHE_PIER", "GIA_DINH_BA_SON_SHIPYARD",
        "GIA_DINH_HAT_BOI_STAGE", "GIA_DINH_WATER_SHRINE",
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
    VK_TEX_STONE = 1, VK_TEX_WALL, VK_TEX_PLANK, VK_TEX_MAT,
    VK_TEX_TILE_NOSE, VK_TEX_LACQUER, VK_TEX_LATERITE
} VillageKitTexId;

static inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
static inline Vector3 Vector3Add(Vector3 a, Vector3 b) { return (Vector3){a.x+b.x, a.y+b.y, a.z+b.z}; }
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
    PortKit_DrawVaubanGate((Vector3){0, 2.8f, 76}, 0.0f, 6.6f, 5.4f, 7101u);
    PortKit_DrawRiverJunk((Vector3){26, 1.15f, 170}, 92.0f, 13.5f, 3.5f, 1.15f, true, 7217u);
    PortKit_DrawShipyardSlipway((Vector3){168, 2.8f, -66}, 90.0f, 1.15f, 7303u);
    PortKit_DrawShophouseRow((Vector3){32, 2.8f, 128}, 0.0f, 4, 7203u);
    PortKit_DrawHatBoiStage((Vector3){142, 2.8f, 48}, 90.0f, 11.2f, 7.2f, 7403u);
    PortKit_DrawNipaPalmClump((Vector3){171, 1.35f, 42}, 10.0f, 1.25f, 7409u);
    PortKit_DrawWaterShrine((Vector3){148, 2.8f, 80}, 90.0f, 7405u);
    assert(g_quads > 400 && g_cyls > 80 && g_spheres > 6);
    printf("ok: quads=%d cyls=%d spheres=%d\n", g_quads, g_cyls, g_spheres);
    return 0;
}
"""


def check_c_geometry():
    src = PORT_C.read_text(encoding="utf-8")
    src = src.replace('#include "maps/toolkit/map_port_kit.h"', "")
    src = src.replace('#include "raymath.h"', "")
    hdr = PORT_H.read_text(encoding="utf-8")
    hdr = hdr.replace('#include "maps/toolkit/map_village_kit.h"', "")
    hdr = hdr.replace('#include "raylib.h"', "")
    with tempfile.TemporaryDirectory() as td:
        cfile = Path(td) / "port_test.c"
        exe = Path(td) / "port_test"
        cfile.write_text(STUB + hdr + src + BODY, encoding="utf-8")
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-lm", str(cfile), "-o", str(exe)], check=True)
        out = subprocess.run([str(exe)], check=True, text=True, capture_output=True)
        print(out.stdout.strip())


if __name__ == "__main__":
    check_dem()
    check_wiring_and_manifests()
    check_c_geometry()
    print("PASS: test_gia_dinh.py")
