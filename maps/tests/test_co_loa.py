"""Unit test for the reusable map_earthwork toolkit and Cổ Loa world layout.

Compiles maps/toolkit/map_earthwork.c with lightweight stubs (no GPU) and verifies:
- Outward winding & non-degenerate emitted triangles across all 3 Cổ Loa rings
- Archaeological cross-section: steep outer battered scarp vs gentle inner ramp
- Gate openings stay flat/clear and moat bridges span the carved moats cleanly
- Valid JSON manifests/zones, unique IDs, and all new VillageKit/ZoneData prop wiring
- Generated periodic rammed_earth.png & bronze_patina.png textures exist
"""
from pathlib import Path
import json
import math
import re
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
EARTHWORK_C = ROOT / "maps/toolkit/map_earthwork.c"
CO_LOA_C = ROOT / "maps/worlds/co_loa/co_loa.c"
WORLD_DIR = ROOT / "assets/worlds/co_loa"
TEX_DIR = ROOT / "assets/textures/village"


def check_png(path):
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", f"{path} is not a valid PNG"
    w, h = struct.unpack(">II", data[16:24])
    assert (w, h) == (512, 512), f"{path} expected 512x512, got {w}x{h}"


def check_textures():
    check_png(TEX_DIR / "rammed_earth.png")
    check_png(TEX_DIR / "bronze_patina.png")
    atlas = (TEX_DIR / "dong_son.png").read_bytes()
    assert struct.unpack(">II", atlas[16:24]) == (1024, 1536)


def check_toolkit_wiring():
    vk_h = (ROOT / "maps/toolkit/map_village_kit.h").read_text(encoding="utf-8")
    vk_c = (ROOT / "maps/toolkit/map_village_kit.c").read_text(encoding="utf-8")
    zd_h = (ROOT / "maps/toolkit/map_zone_data.h").read_text(encoding="utf-8")
    zd_c = (ROOT / "maps/toolkit/map_zone_data.c").read_text(encoding="utf-8")
    for tex in ("VK_TEX_RAMMED_EARTH", "VK_TEX_BRONZE_PATINA"):
        assert tex in vk_h, f"missing {tex} in map_village_kit.h"
    for path in ("rammed_earth.png", "bronze_patina.png"):
        assert path in vk_c, f"missing {path} in map_village_kit.c"

    vk_c += (ROOT / "maps/toolkit/map_dong_son.inl").read_text(encoding="utf-8")
    pairs = [
        ("VillageKit_DrawDongSonPloughshares", "dong_son_ploughshares", "MAP_PROP_DONG_SON_PLOUGHSHARES"),
        ("VillageKit_DrawDongSonHouse", "dong_son_house", "MAP_PROP_DONG_SON_HOUSE"),
        ("VillageKit_DrawDongSonDrum", "dong_son_drum", "MAP_PROP_DONG_SON_DRUM"),
        ("VillageKit_DrawSemiCircularWellCourt", "semicircular_well_court", "MAP_PROP_SEMICIRCULAR_WELL_COURT"),
        ("VillageKit_DrawBronzeFoundry", "bronze_foundry", "MAP_PROP_BRONZE_FOUNDRY"),
        ("VillageKit_DrawNoodleStall", "noodle_stall", "MAP_PROP_NOODLE_STALL"),
        ("VillageKit_DrawMechanismRig", "mechanism_rig", "MAP_PROP_MECHANISM_RIG"),
        ("VillageKit_DrawTimberPalisade", "timber_palisade", "MAP_PROP_TIMBER_PALISADE"),
        ("VillageKit_DrawBronzeArtifactTable", "bronze_artifact_table", "MAP_PROP_BRONZE_ARTIFACT_TABLE"),
        ("VillageKit_DrawWoodenBarge", "wooden_barge", "MAP_PROP_WOODEN_BARGE"),
        ("VillageKit_DrawBronzeBrazier", "bronze_brazier", "MAP_PROP_BRONZE_BRAZIER"),
        ("VillageKit_DrawSlagAndMoldHeap", "slag_mold_heap", "MAP_PROP_SLAG_MOLD_HEAP"),
        ("VillageKit_DrawOreCart", "ore_cart", "MAP_PROP_ORE_CART"),
        ("VillageKit_DrawHarborHoist", "harbor_hoist", "MAP_PROP_HARBOR_HOIST"),
    ]
    for fn, json_kind, enum_name in pairs:
        assert fn in vk_h and fn in vk_c, f"missing {fn}"
        assert enum_name in zd_h, f"missing {enum_name} in map_zone_data.h"
        assert f'"{json_kind}"' in zd_c and enum_name in zd_c, f"missing {json_kind}/{enum_name} in map_zone_data.c"


def check_manifests():
    manifest = json.loads((WORLD_DIR / "world_manifest.json").read_text(encoding="utf-8"))
    assert manifest["schema_version"] == 1
    seen_anchors = set()
    known_kinds = {
        "dong_son_drum", "dong_son_house", "dong_son_ploughshares",
        "stone_lantern", "house", "pavilion", "market_stall", "stone_well", "water_jar",
        "paving", "footbridge", "village_gate", "haystack", "bamboo_fence", "bamboo_gate",
        "well_court", "lantern_row", "fishing_net_rack", "training_rack", "ward_archway",
        "cargo_hall", "timber_stack", "semicircular_well_court", "bronze_foundry",
        "noodle_stall", "mechanism_rig", "timber_palisade", "bronze_artifact_table", "wooden_barge",
        "bronze_brazier", "slag_mold_heap", "ore_cart", "harbor_hoist",
    }
    for entry in manifest["zones"]:
        zpath = WORLD_DIR / entry["file"]
        z = json.loads(zpath.read_text(encoding="utf-8"))
        assert z["id"] == entry["id"]
        assert z["minX"] < z["maxX"] and z["minZ"] < z["maxZ"]
        ids = set()
        for a in z.get("anchors", []):
            assert a["id"] not in seen_anchors, f"duplicate anchor {a['id']}"
            seen_anchors.add(a["id"])
        for p in z.get("props", []):
            assert p["id"] not in ids, f"duplicate prop {p['id']} in {z['id']}"
            ids.add(p["id"])
            assert p["kind"] in known_kinds, f"unknown kind {p['kind']}"
            if p["kind"] == "water_jar":
                assert 0.1 < p["w"] < 1.6
            if p["kind"] in ("dong_son_drum", "dong_son_house"):
                assert any((c["x"], c["z"]) == (p["x"], p["z"]) and c["top"] > 3.5
                           for c in z["colliders"]), p["id"]
                if p["kind"] == "dong_son_house":
                    assert 5 <= p["w"] <= 16 and 3.6 <= p["d"] <= 8
                    assert any(c["id"] == p["id"] + "_steps_solid" for c in z["colliders"])
        for c in z.get("colliders", []):
            assert c["id"] not in ids, f"duplicate collider {c['id']} in {z['id']}"
            ids.add(c["id"])
    for required in (
        "CO_LOA_DEN_THUONG", "CO_LOA_GIENG_NGOC", "CO_LOA_DINH_NGU_TRIEU",
        "CO_LOA_AM_MY_CHAU", "CO_LOA_FOUNDRY", "CO_LOA_MECHANISM_WORKSHOP",
        "CO_LOA_MACH_TRANG", "CO_LOA_NOODLE_STALL", "CO_LOA_CARGO_WHARF",
        "CO_LOA_CAU_VUC", "CO_LOA_DAM_CA", "CO_LOA_MA_TRE", "CO_LOA_INNER_CASTING",
    ):
        assert required in seen_anchors, f"missing story anchor {required}"


def check_craft_route():
    src = CO_LOA_C.read_text(encoding="utf-8")
    roads = src.split("kRoads[] = {", 1)[1].split("};", 1)[0]
    segments = [list(map(float, re.findall(r"(-?[0-9.]+)f", line)))
                for line in roads.splitlines() if "{{" in line]
    zones = [json.loads(path.read_text()) for path in (WORLD_DIR / "zones").glob("*.zone.json")]
    props = {p["id"]: p for z in zones for p in z["props"]}
    anchors = {a["id"]: a for z in zones for a in z["anchors"]}
    colliders = [c for z in zones for c in z["colliders"]]
    # Southwest of the inner south gate, between the inner moat and middle rampart.
    drum = props["ma_tre_drum"]
    assert drum["kind"] == "dong_son_drum" and drum["x"] < 0 and 56 < drum["z"] < 97
    assert props["ma_tre_tools"]["kind"] == "dong_son_ploughshares"
    furnace = props["inner_casting"]
    assert furnace["kind"] == "bronze_foundry" and -44 < furnace["x"] < 0 and 0 < furnace["z"] < 26
    for name in ("CO_LOA_MA_TRE", "CO_LOA_INNER_CASTING"):
        point = anchors[name]
        assert all(abs(c["x"]-point["x"]) > c["rx"]+.4 or
                   abs(c["z"]-point["z"]) > c["rz"]+.4 for c in colliders), name

    # Walk the lane centre and both shoulders. The timber fence lacks a physical collider.
    fence = props["foundry_palisade_n"]
    assert fence["z"] == fence["z2"]
    assert len(segments) >= 16
    assert any(ax == 0 and bx == -68 for ax, _, bx, _, _ in segments)
    for ax, az, bx, bz, width in segments:
        if min(ax, bx) >= 0:
            continue
        length = math.hypot(bx-ax, bz-az)
        steps = math.ceil(length/.25)
        for i in range(steps+1):
            for offset in (0, width-.45, .45-width):
                x = ax + (bx-ax)*i/steps - offset*(bz-az)/length
                z = az + (bz-az)*i/steps + offset*(bx-ax)/length
                for c in colliders:
                    assert abs(x-c["x"]) > c["rx"]+.35 or abs(z-c["z"]) > c["rz"]+.35, c
                assert abs(z-fence["z"]) > .5 or not (fence["x"]-.5 < x < fence["x2"]+.5)
                wood = props["foundry_timber"]
                assert math.hypot(wood["x"]-x, wood["z"]-z) > 3.0
                for cart in ("foundry_ore_cart", "mech_ore_cart"):
                    p = props[cart]
                    assert math.hypot(p["x"]-x, p["z"]-z) > 1.55, cart


def extract_rings():
    src = CO_LOA_C.read_text(encoding="utf-8")
    style_start = src.index("static const MapEarthworkStyle kCoLoaEarthworkStyle")
    style_end = src.index("// Archaeological Three-Ring Earthen Rampart Blueprint")
    start = src.index("static const Vector2 kInnerPts[]")
    end = src.index("static const MapEarthworkRing *const kAllRings[3]")
    return src[style_start:style_end] + "\n" + src[start:end]


STUB_HEADER = r"""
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
enum { VK_TEX_RAMMED_EARTH = 1, VK_TEX_STONE, VK_TEX_EARTH, VK_TEX_PLANK, VK_TEX_LATERITE };

static inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
static inline Vector3 Vector3Lerp(Vector3 a, Vector3 b, float t) { return (Vector3){Lerp(a.x,b.x,t), Lerp(a.y,b.y,t), Lerp(a.z,b.z,t)}; }
static inline Vector3 Vector3Subtract(Vector3 a, Vector3 b) { return (Vector3){a.x-b.x, a.y-b.y, a.z-b.z}; }
static inline Vector3 Vector3Scale(Vector3 v, float s) { return (Vector3){v.x*s, v.y*s, v.z*s}; }
static inline Vector3 Vector3CrossProduct(Vector3 a, Vector3 b) {
    return (Vector3){a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
}
static inline float Vector3DotProduct(Vector3 a, Vector3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
static inline float Vector3Length(Vector3 v) { return sqrtf(v.x*v.x + v.y*v.y + v.z*v.z); }
static inline Vector3 Vector3Normalize(Vector3 v) { float l = Vector3Length(v); return l > 1e-6f ? Vector3Scale(v, 1.0f/l) : (Vector3){0,1,0}; }
static inline Color ColorTint(Color c, Color t) { (void)t; return c; }
static inline Color VillageKit_FaceTint(Color c, Vector3 n) { (void)n; return c; }
static inline Texture2D VillageKit_GetTexture(int id) { return (Texture2D){id}; }
static inline bool VillageBake_IsShadow(void) { return false; }

#define VillageKit_DrawTimberDeck(br,rails,piles,bed) VillageKit_DrawBridgeDeck(br, ((Color){0}))
static int g_quads = 0, g_cylinders = 0, g_bridges = 0, g_lanterns = 0;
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
static void VillageBake_EmitCylinderEx(Vector3 a, Vector3 b, float r0, float r1, int sides, Color col) {
    (void)r0; (void)r1; (void)sides; (void)col;
    assert(isfinite(a.x + a.y + a.z + b.x + b.y + b.z));
    g_cylinders++;
}
static void VillageKit_DrawStoneLantern(Vector3 p) { assert(isfinite(p.x + p.y + p.z)); g_lanterns++; }
"""

TEST_BODY = r"""
static void VillageKit_DrawBridgeDeck(const MapBridge *br, Color tint) {
    (void)tint;
    assert(br && br->width > 2.0f);
    assert(hypotf(br->end.x - br->start.x, br->end.z - br->start.z) > 6.0f);
    g_bridges++;
}

int main(void) {
    const MapEarthworkRing *rings[3] = {&kInnerRing, &kMiddleRing, &kOuterRing};
    const float plainY = 2.40f, waterY = 1.25f;
    int totalGates = 0;

    for (int r = 0; r < 3; ++r) {
        const MapEarthworkRing *ring = rings[r];
        assert(MapEarthwork_SignedArea(ring->points, ring->pointCount) > 0.0f);
        assert(MapEarthwork_ResolveOutwardSign(ring) > 0.0f);
        // Archaeological cross-section invariant: outer face strictly steeper than inner ramp.
        assert(ring->outerSlopeWidth < ring->innerSlopeWidth);

        // Verify rampart crest elevation & excavated exterior moat on a solid wall span.
        Vector2 p0 = ring->points[0], p1 = ring->points[1];
        Vector2 solid = {Lerp(p0.x, p1.x, 0.15f), Lerp(p0.y, p1.y, 0.15f)};
        MapEarthworkSample sm;
        assert(MapEarthwork_Query(ring, solid.x, solid.y, &sm));
        assert(sm.gateMask < 0.01f);
        float walkCrest = 0.0f;
        assert(MapEarthwork_SampleWalkHeight(ring, solid.x, solid.y, plainY, &walkCrest));
        assert(walkCrest > plainY + ring->height * 0.7f);
        float terrainCore = MapEarthwork_ShapeTerrain(ring, solid.x, solid.y, plainY);
        assert(fabsf(terrainCore - plainY) < 0.01f); // Terrain stays flat beneath solid shell (zero Z-fighting).

        float moatD = ring->crestWidth * 0.5f + ring->outerSlopeWidth + ring->moatOffset + ring->moatWidth * 0.5f;
        float mx = sm.closest.x + sm.outward.x * moatD;
        float mz = sm.closest.y + sm.outward.y * moatD;
        float sy = 0.0f, depth = 0.0f;
        assert(MapEarthwork_SampleMoat(ring, mx, mz, plainY, waterY, &sy, &depth));
        assert(depth > 1.0f);
        assert(MapEarthwork_IsFoliageExcluded(ring, mx, mz, 0.0f));

        // Verify every gate opening cuts cleanly and yields a valid moat bridge.
        for (int g = 0; g < ring->gateCount; ++g) {
            Vector2 gc, gt, gn;
            assert(MapEarthwork_GetGateFrame(ring, g, &gc, &gt, &gn));
            if (g == 0) {
                assert(gn.y > .99f && ring->gates[g].hasTimberPortal);
                assert(MapEarthwork_GateDeckY(ring, plainY) > plainY + 4.0f);
            }
            MapEarthworkSample gs;
            assert(MapEarthwork_Query(ring, gc.x, gc.y, &gs));
            assert(gs.gateMask > 0.99f);
            float gy = MapEarthwork_ShapeTerrain(ring, gc.x, gc.y, plainY);
            assert(fabsf(gy - plainY) < 0.05f);
            MapBridge br;
            assert(MapEarthwork_GetGateBridge(ring, g, plainY, &br));
            Vector3 bp;
            assert(MapBridge_Sample(&br, (br.start.x + br.end.x) * 0.5f, (br.start.z + br.end.z) * 0.5f, &bp, NULL));
            assert(bp.y > waterY + 0.5f);
            totalGates++;
        }

        MapEarthwork_DrawRampart(ring, plainY, NULL, NULL, (Color){255,255,255,255});
        MapEarthwork_DrawGates(ring, plainY, NULL, NULL, (Color){255,255,255,255});
    }

    assert(totalGates == 10);
    assert(g_bridges == 10);
    assert(g_quads > 400);
    assert(g_cylinders > 100);
    assert(g_lanterns == 20);
    printf("ok: rings=3 gates=%d bridges=%d quads=%d cylinders=%d lanterns=%d\n",
           totalGates, g_bridges, g_quads, g_cylinders, g_lanterns);
    return 0;
}
"""


def run_earthwork_c_test():
    ew_src = EARTHWORK_C.read_text(encoding="utf-8")
    ew_src = re.sub(r'#include\s+"(maps/toolkit/[^"]+|raymath\.h)"\n', "", ew_src)
    ew_h = (ROOT / "maps/toolkit/map_earthwork.h").read_text(encoding="utf-8")
    ew_h = re.sub(r'#include\s+"(maps/toolkit/map_bridge\.h|raylib\.h)"\n', "", ew_h)
    br_h = (ROOT / "maps/toolkit/map_bridge.h").read_text(encoding="utf-8")
    br_h = br_h.replace('#include "raylib.h"', "")
    rings_src = extract_rings()
    code = (STUB_HEADER + br_h + "\n" + ew_h + "\n" +
            "static void VillageKit_DrawBridgeDeck(const MapBridge *br, Color tint);\n" +
            ew_src + "\n" + rings_src + "\n" + TEST_BODY)
    with tempfile.TemporaryDirectory() as td:
        cfile = Path(td) / "ew_test.c"
        exe = Path(td) / "ew_test"
        cfile.write_text(code, encoding="utf-8")
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-O1", str(cfile), "-lm", "-o", str(exe)], check=True)
        out = subprocess.check_output([str(exe)], text=True)
        print(out.strip())


if __name__ == "__main__":
    check_textures()
    check_toolkit_wiring()
    check_manifests()
    check_craft_route()
    run_earthwork_c_test()
    print("PASS: test_co_loa.py")
