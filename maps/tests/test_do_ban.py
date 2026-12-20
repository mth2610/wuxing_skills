"""Unit test for the reusable map_champa_kit toolkit, real Do Ban DEM, and zone data."""
from pathlib import Path
import json
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
CHAMPA_C = ROOT / "maps/toolkit/map_champa_kit.c"
WORLD_DIR = ROOT / "assets/worlds/do_ban"
DEM_DIR = ROOT / "assets/maps/do_ban"
TEX_DIR = ROOT / "assets/textures/village"


def check_png(path):
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", f"{path} is not a PNG"
    w, h = struct.unpack(">II", data[16:24])
    assert (w, h) == (512, 512), f"{path} expected 512x512, got {w}x{h}"


def check_textures():
    for name in ("champa_brick.png", "champa_sandstone.png", "laterite_stone.png"):
        check_png(TEX_DIR / name)


def check_dem():
    bin_path = DEM_DIR / "elevation.bin"
    meta = json.loads((DEM_DIR / "elevation.json").read_text(encoding="utf-8"))
    raw = bin_path.read_bytes()
    magic, cols, rows, minx, minz, sx, sz = struct.unpack("<8sIIffff", raw[:32])
    assert magic == b"LKDEM1\0\0"
    assert (cols, rows) == (501, 501)
    assert len(raw) == 32 + 4 * cols * rows
    assert minx <= -300 and minz <= -300 and sx == 30 and sz == 30
    assert meta["bake"]["horizontal_crs"] == "EPSG:32649"
    assert "thap_canh_tien" in meta["placement"]
    assert "thap_phu_loc_hill" in meta["placement"]
    assert (DEM_DIR / "NOTICE").is_file()


def check_wiring_and_manifests():
    vk_h = (ROOT / "maps/toolkit/map_village_kit.h").read_text(encoding="utf-8")
    vk_c = (ROOT / "maps/toolkit/map_village_kit.c").read_text(encoding="utf-8")
    zd_h = (ROOT / "maps/toolkit/map_zone_data.h").read_text(encoding="utf-8")
    zd_c = (ROOT / "maps/toolkit/map_zone_data.c").read_text(encoding="utf-8")
    for tex in ("VK_TEX_CHAMPA_BRICK", "VK_TEX_CHAMPA_SANDSTONE", "VK_TEX_LATERITE"):
        assert tex in vk_h
    for fn in ("champa_brick.png", "champa_sandstone.png", "laterite_stone.png"):
        assert fn in vk_c
    for json_kind, enum_name in (
        ("champa_kalan", "MAP_PROP_CHAMPA_KALAN"),
        ("champa_kosa_grha", "MAP_PROP_CHAMPA_KOSA_GRHA"),
        ("champa_gopura", "MAP_PROP_CHAMPA_GOPURA"),
        ("champa_elephant", "MAP_PROP_CHAMPA_ELEPHANT"),
        ("go_sanh_kiln", "MAP_PROP_GO_SANH_KILN"),
        ("champa_brazier", "MAP_PROP_CHAMPA_BRAZIER"),
        ("weaving_loom", "MAP_PROP_WEAVING_LOOM"),
    ):
        assert enum_name in zd_h and enum_name in zd_c and f'"{json_kind}"' in zd_c

    manifest = json.loads((WORLD_DIR / "world_manifest.json").read_text(encoding="utf-8"))
    assert manifest["schema_version"] == 1
    assert manifest["elevation_asset"] == "assets/maps/do_ban/elevation.bin"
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
        "DO_BAN_CANH_TIEN", "DO_BAN_KOSA_GRHA", "DO_BAN_EAST_GOPURA",
        "DO_BAN_TU_CAM_THANH", "DO_BAN_SOUTH_GATE", "DO_BAN_HO_BAN_NGUYET",
        "DO_BAN_WEAVING_COURT", "DO_BAN_GO_SANH", "DO_BAN_SHADOWLESS_TOWER",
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
#define RAD2DEG (180.0f / PI)
typedef struct { float x, y; } Vector2;
typedef struct { float x, y, z; } Vector3;
typedef struct { unsigned char r, g, b, a; } Color;
typedef struct { int id; } Texture2D;
typedef struct {
    Color propTint; float nightFactor, timeSec; bool shadowPass;
    Vector3 sunDirection; float directLight;
} VillageKitContext;
typedef enum { VK_TEX_PLANK = 1, VK_TEX_MAT, VK_TEX_CHAMPA_BRICK, VK_TEX_CHAMPA_SANDSTONE, VK_TEX_LATERITE } VillageKitTexId;

static inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
static inline Vector3 Vector3Subtract(Vector3 a, Vector3 b) { return (Vector3){a.x-b.x, a.y-b.y, a.z-b.z}; }
static inline Vector3 Vector3Scale(Vector3 v, float s) { return (Vector3){v.x*s, v.y*s, v.z*s}; }
static inline Vector3 Vector3CrossProduct(Vector3 a, Vector3 b) {
    return (Vector3){a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
}
static inline float Vector3Length(Vector3 v) { return sqrtf(v.x*v.x + v.y*v.y + v.z*v.z); }
static inline Vector3 Vector3Normalize(Vector3 v) { float l = Vector3Length(v); return l > 1e-6f ? Vector3Scale(v, 1.0f/l) : (Vector3){0,1,0}; }
static inline Color ColorTint(Color c, Color t) { (void)t; return c; }
static inline Color ColorLerp(Color a, Color b, float t) { (void)b; (void)t; return a; }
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
    Vector3 n2 = Vector3CrossProduct(Vector3Subtract(c, a), Vector3Subtract(d, a));
    assert(isfinite(n1.x + n1.y + n1.z) && Vector3Length(n1) > 1e-5f);
    assert(isfinite(n2.x + n2.y + n2.z) && Vector3Length(n2) > 1e-5f);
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
    ChampaKalanSpec real = {.baseWidth = 9.6f, .totalHeight = 20.0f, .tiers = 4,
                            .sandstoneCorners = true, .hasVestibule = true, .litBraziers = true, .glowCore = false};
    ChampaKalanSpec virt = {.baseWidth = 7.8f, .totalHeight = 16.5f, .tiers = 3,
                            .sandstoneCorners = false, .hasVestibule = true, .litBraziers = true, .glowCore = true};
    ChampaKit_DrawKalan((Vector3){0, 4.6f, 0}, 90.0f, &real);
    ChampaKit_DrawKalan((Vector3){-158, 5.2f, -112}, 120.0f, &virt);
    ChampaKit_DrawKosaGrha((Vector3){-14, 4.6f, -16}, 0.0f, 9.8f, 5.4f, 4.2f, 1u);
    ChampaKit_DrawGopura((Vector3){28, 4.6f, 0}, 90.0f, 4.8f, 6.2f, 2u);
    ChampaKit_DrawEnclosureWall((Vector3){-28, 4.6f, -28}, (Vector3){28, 4.6f, -28}, 2.6f, NULL, NULL);
    ChampaKit_DrawElephantGuardian((Vector3){-6.8f, 3.2f, 100.0f}, 0.0f, 1.38f, true);
    ChampaKit_DrawGoSanhKiln((Vector3){-153, 3.2f, 127}, 0.0f, true, 3u);
    ChampaKit_DrawBrazierAltar((Vector3){18, 4.6f, 6}, 0.0f, 1.05f, true);
    ChampaKit_DrawWeavingLoom((Vector3){51, 3.2f, 27.5f}, 12.0f, 4u);
    assert(g_quads > 1000 && g_cyls > 100 && g_spheres > 15);
    printf("ok: quads=%d cyls=%d spheres=%d\n", g_quads, g_cyls, g_spheres);
    return 0;
}
"""


def check_c_geometry():
    src = CHAMPA_C.read_text(encoding="utf-8")
    src = src.replace('#include "maps/toolkit/map_champa_kit.h"', "")
    src = src.replace('#include "raymath.h"', "")
    hdr = (ROOT / "maps/toolkit/map_champa_kit.h").read_text(encoding="utf-8")
    hdr = hdr.replace('#include "maps/toolkit/map_village_kit.h"', "")
    hdr = hdr.replace('#include "raylib.h"', "")
    with tempfile.TemporaryDirectory() as td:
        cfile = Path(td) / "champa_test.c"
        exe = Path(td) / "champa_test"
        cfile.write_text(STUB + hdr + src + BODY, encoding="utf-8")
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-lm", str(cfile), "-o", str(exe)], check=True)
        out = subprocess.run([str(exe)], check=True, text=True, capture_output=True)
        print(out.stdout.strip())


if __name__ == "__main__":
    check_textures()
    check_dem()
    check_wiring_and_manifests()
    check_c_geometry()
    print("PASS: test_do_ban.py")
