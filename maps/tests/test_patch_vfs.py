"""Verify MapPatchVFS layered hotfix & post-release zone expansion against real lam_kinh assets."""
from pathlib import Path
import json
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
VFS_C = (ROOT / "maps/toolkit/map_patch_vfs.c").read_text()
VFS_H = (ROOT / "maps/toolkit/map_patch_vfs.h").read_text()
ZDATA_H = (ROOT / "maps/toolkit/map_zone_data.h").read_text()
ZDATA_C = (ROOT / "maps/toolkit/map_zone_data.c").read_text()

# Extract everything from map_zone_data.c up to MapZoneData_DrawProps (pure data/parser/stamps, no GPU/Raylib)
PARSER_AND_STAMPS_C = ZDATA_C[:ZDATA_C.index("void MapZoneData_DrawProps(")]

STUBS = r"""
#define MAP_PATCH_VFS_STANDALONE 1
#define PI 3.14159265358979323846f
#define DEG2RAD (PI / 180.0f)
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float x, y; } Vector2;
typedef struct { float x, y, z; } Vector3;
typedef struct { Vector3 min, max; } BoundingBox;
typedef struct { int dummy; } Model;
typedef struct { int dummy; } MapRegionTerrain;
typedef struct { int dummy; } MapRegionPatch;
typedef struct { int dummy; } MapSurfaceShader;
typedef struct { int dummy; } MapLightingController;
typedef struct { int dummy; } MapSurfaceLightingState;
typedef struct { int dummy; } MapWorldStream;
typedef struct { int dummy; } MapSolidCollider;
typedef struct { int dummy; } MapSolidColliderSet;
typedef struct { int dummy; } MapWaterSurface;
typedef struct { int dummy; } VillageScene;
typedef struct { int dummy; } VillageSceneGroup;
typedef void (*MapRegionMeshBuilderFn)(void);
typedef void (*VillageSceneVariantFn)(void);
typedef void (*VillageSceneBeforeBakeFn)(void);

static float Clamp(float v, float lo, float hi) { return fmaxf(lo, fminf(v, hi)); }
static float Lerp(float a, float b, float t) { return a + (b - a) * t; }
"""


def strip_local_includes(src: str) -> str:
    return "\n".join(line for line in src.splitlines() if not line.startswith('#include "'))


TEST_MAIN = r"""
int main(int argc, char **argv) {
    assert(argc == 3);
    const char *baseDir = argv[1];
    const char *patchRoot = argv[2];

    // 1. Mount base + patch_001 (hotfix) + patch_002 (new zone expansion)
    MapPatchVFS vfs;
    MapPatchVFS_Init(&vfs, baseDir, patchRoot, NULL);
    assert(MapPatchVFS_GetLayerCount(&vfs) == 3);

    // 2. Load merged manifest -> should have 12 base zones + 1 expansion zone ("ben_do_moi")
    MapWorldManifest manifest;
    assert(MapWorldManifest_LoadFromVFS(&manifest, &vfs));
    assert(manifest.schemaVersion == 1);
    assert(manifest.zoneCount == 13);
    assert(strcmp(manifest.zones[0].id, "bai_dau") == 0);
    assert(strcmp(manifest.zones[1].id, "hang_mat_rong") == 0);
    assert(strcmp(manifest.zones[2].id, "thanh_lam_kinh") == 0);
    assert(strcmp(manifest.zones[12].id, "ben_do_moi") == 0);
    assert(manifest.zones[12].builder[0] == '\0'); // pure data-driven zone!

    const char *stops[] = {"quan_tra", "dinh_nghi", "cho_duong"};
    const char *anchors[] = {"LAM_KINH_QUAN_TRA", "LAM_KINH_DINH_NGHI", "LAM_KINH_CHO_DUONG"};
    const float roadZ[] = {180, 120, 180};
    for (int i = 0; i < 3; ++i) {
        const MapManifestZoneEntry *entry = &manifest.zones[3 + i];
        assert(strcmp(entry->id, stops[i]) == 0 && !entry->builder[0]);
        MapZoneData zone;
        assert(MapZoneData_LoadFromVFS(&zone, &vfs, entry->id, entry->file));
        assert(zone.hasPatch && zone.patchStep == 2.5f && zone.loadRadius < zone.unloadRadius);
        assert(zone.propCount >= 6 && zone.colliderCount >= 4 && zone.stampCount == 1);
        Vector2 point;
        assert(MapZoneData_FindAnchor(&zone, anchors[i], &point));
        assert(fabsf(MapZoneData_ApplyHeightStamps(&zone, point.x, point.y, -10.0f)
                     - zone.stamps[0].targetY) < 0.001f);
        for (int j = 0; j < zone.colliderCount; ++j) {
            const MapZoneColliderData *c = &zone.colliders[j];
            assert(fabsf(c->z - roadZ[i]) > 4.0f + c->rz);
            assert(fabsf(point.x - c->x) > c->rx + 0.4f || fabsf(point.y - c->z) > c->rz + 0.4f);
        }
        MapZoneData_Free(&zone);
    }

    const char *country[] = {"dau_lang","xom_tre","rung_truc","ben_song","xom_go","cua_rung"};
    for (int i=0; i<6; ++i) {
        const MapManifestZoneEntry *entry = &manifest.zones[6+i];
        MapZoneData zone;
        assert(strcmp(entry->id,country[i])==0 && !entry->builder[0]);
        assert(MapZoneData_LoadFromVFS(&zone,&vfs,entry->id,entry->file));
        assert(zone.hasPatch && zone.patchStep==2.5f && zone.loadRadius < zone.unloadRadius);
        assert(zone.anchorCount==1 && zone.stampCount>0 && zone.propCount>=6 && zone.colliderCount>=4);
        assert((1+(zone.maxX-zone.minX)/zone.patchStep)*(1+(zone.maxZ-zone.minZ)/zone.patchStep)<=65535);
        // Arrival points can be paved. Only solid obstacles block the player.
        for (int j=0; j<zone.colliderCount; ++j) {
            const MapZoneColliderData *c=&zone.colliders[j];
            assert(fabsf(zone.anchors[0].x-c->x)>c->rx+.4f ||
                   fabsf(zone.anchors[0].z-c->z)>c->rz+.4f);
        }
        MapZoneData_Free(&zone);
    }

    // 3. Verify hotfix in patch_001 applied to thanh_lam_kinh:
    //    - LAM_KINH_PALACE anchor shifted from (2970, 144) -> (2972.5, 114.0)
    //    - LAM_KINH_TIMBER_YARD removed
    //    - new prop "hotfix_lantern_01" added
    //    - new circle height stamp "hotfix_mound" raises (2960, 150) to 15.5
    MapZoneData lk;
    assert(MapZoneData_LoadFromVFS(&lk, &vfs, "thanh_lam_kinh", "zones/thanh_lam_kinh.zone.json"));
    Vector2 pos = {0};
    assert(MapZoneData_FindAnchor(&lk, "LAM_KINH_PALACE", &pos));
    assert(fabsf(pos.x - 2972.5f) < 1e-4f && fabsf(pos.y - 114.0f) < 1e-4f);
    assert(!MapZoneData_FindAnchor(&lk, "LAM_KINH_TIMBER_YARD", &pos));
    assert(lk.propCount == 1 && strcmp(lk.props[0].id, "hotfix_lantern_01") == 0);
    assert(lk.props[0].kind == MAP_PROP_STONE_LANTERN);
    float shaped = MapZoneData_ApplyHeightStamps(&lk, 2960.0f, 150.0f, 12.0f);
    assert(fabsf(shaped - 15.5f) < 1e-3f);
    MapZoneData_Free(&lk);

    // 4. Verify expansion zone "ben_do_moi" from patch_002
    MapZoneData bdm;
    assert(MapZoneData_LoadFromVFS(&bdm, &vfs, "ben_do_moi", manifest.zones[12].file));
    assert(bdm.hasPatch == true);
    assert(fabsf(bdm.minX - 1500.0f) < 1e-4f && fabsf(bdm.maxX - 1680.0f) < 1e-4f);
    assert(MapZoneData_FindAnchor(&bdm, "BEN_DO_MOI_PIER", &pos));
    assert(fabsf(pos.x - 1590.0f) < 1e-4f && fabsf(pos.y - 150.0f) < 1e-4f);
    assert(bdm.propCount == 4);
    Vector3 surface, normal;
    assert(MapZoneData_SampleBridge(&bdm, 1605, 165, NULL, NULL, &surface, &normal));
    assert(fabsf(surface.y - 5.62f) < 0.001f && normal.y > 0.95f);
    assert(!MapZoneData_SampleBridge(&bdm, 1605, 168, NULL, NULL, NULL, NULL));
    assert(MapZoneData_SampleBridge(&bdm, 1540, 150, NULL, NULL, &surface, &normal));
    assert(fabsf(surface.y - 7.0f) < 0.001f);
    assert(!MapZoneData_SampleBridge(&bdm, 1542, 150, NULL, NULL, NULL, NULL));
    assert(bdm.colliderCount == 1);
    assert(bdm.waterCount == 1);
    MapZoneData_Free(&bdm);

    MapZonePropData gallery = {.kind=MAP_PROP_CORRIDOR_HALL, .yaw=90, .w=47, .d=10};
    MapZoneData court = {.props=&gallery, .propCount=1};
    assert(MapZoneData_IsFoliageExcluded(&court, 4.9f, 23));
    assert(!MapZoneData_IsFoliageExcluded(&court, 8, 0));
    gallery.kind = MAP_PROP_THAI_MIEU;
    assert(MapZoneData_IsFoliageExcluded(&court, 10, 0));
    assert(!MapZoneData_IsFoliageExcluded(&court, -10, 0));

    gallery.kind = MAP_PROP_DONG_SON_HOUSE;
    gallery.w = 11;
    gallery.d = 5;
    assert(MapZoneData_IsFoliageExcluded(&court, 4.5f, 0)); // +90 degree stair
    assert(!MapZoneData_IsFoliageExcluded(&court, -4.5f, 0));
    gallery.kind = MAP_PROP_DONG_SON_DRUM;
    assert(MapZoneData_IsFoliageExcluded(&court, 0, 0));
    assert(!MapZoneData_IsFoliageExcluded(&court, 3, 0));
    gallery.kind = MAP_PROP_DONG_SON_PLOUGHSHARES;
    assert(MapZoneData_IsFoliageExcluded(&court, .4f, .8f));

    printf("test_patch_vfs: ALL CHECKS PASSED\n");
    return 0;
}
"""


def main():
    base_dir = ROOT / "assets/worlds/lam_kinh"
    with tempfile.TemporaryDirectory(prefix="wuxing-patch-vfs-") as tmp:
        tmp_path = Path(tmp)
        patch_root = tmp_path / "patches"

        # Simulate post-release hotfix patch_001
        p1_zones = patch_root / "patch_001/zones"
        p1_zones.mkdir(parents=True)
        (p1_zones / "thanh_lam_kinh.patch.json").write_text(json.dumps({
            "remove": ["LAM_KINH_TIMBER_YARD"],
            "anchors": [{"id": "LAM_KINH_PALACE", "x": 2972.5, "z": 114.0}],
            "height_stamps": [
                {"id": "hotfix_mound", "kind": "circle", "cx": 2960.0, "cz": 150.0,
                 "radius": 10.0, "feather": 3.0, "targetY": 15.5}
            ],
            "props": [
                {"id": "hotfix_lantern_01", "kind": "stone_lantern", "x": 2970.0, "z": 180.0}
            ],
        }), encoding="utf-8")

        # Simulate post-release DLC/expansion patch_002 adding a brand-new zone
        p2 = patch_root / "patch_002"
        (p2 / "zones").mkdir(parents=True)
        (p2 / "world_manifest.add.json").write_text(json.dumps({
            "zones": [
                {"id": "ben_do_moi", "file": "zones/ben_do_moi.zone.json", "builder": ""}
            ]
        }), encoding="utf-8")
        (p2 / "zones/ben_do_moi.zone.json").write_text(json.dumps({
            "id": "ben_do_moi",
            "minX": 1500.0, "minZ": 90.0, "maxX": 1680.0, "maxZ": 240.0,
            "loadRadius": 400.0, "unloadRadius": 500.0, "hasPatch": True, "patchStep": 2.5,
            "anchors": [{"id": "BEN_DO_MOI_PIER", "x": 1590.0, "z": 150.0}],
            "props": [
                {"id": "bdm_pavilion", "kind": "pavilion", "x": 1590.0, "z": 145.0, "w": 3.5, "d": 3.5},
                {"id": "bdm_lantern", "kind": "stone_lantern", "x": 1586.0, "z": 150.0},
                {"id": "bdm_foot", "kind": "footbridge", "x": 1592, "y": 4.5, "z": 165,
                 "x2": 1618, "z2": 165, "w": 2, "h": 1},
                {"id": "bdm_arch", "kind": "arched_bridge", "x": 1540, "y": 6.1, "z": 150,
                 "w": 12, "d": 3, "h": 1},
            ],
            "colliders": [{"id": "bdm_col_1", "x": 1590.0, "z": 145.0, "rx": 1.8, "rz": 1.8, "top": 18.0}],
            "water": [{"id": "bdm_cove", "kind": "pond", "x": 1605.0, "y": 4.0, "z": 165.0, "w": 24.0, "d": 18.0, "bedY": 1.5}],
        }), encoding="utf-8")

        c_src = "\n".join([
            STUBS,
            strip_local_includes(VFS_H),
            strip_local_includes(VFS_C),
            strip_local_includes(ZDATA_H),
            strip_local_includes(PARSER_AND_STAMPS_C),
            strip_local_includes((ROOT / "maps/toolkit/map_bridge.h").read_text()),
            ZDATA_C[ZDATA_C.index("bool MapZoneData_SampleBridge("):ZDATA_C.index("void MapZoneData_AddColliders(")],
            TEST_MAIN,
        ])
        c_file = tmp_path / "test_patch_vfs.c"
        exe = tmp_path / "test_patch_vfs"
        c_file.write_text(c_src, encoding="utf-8")
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", str(c_file), "-lm", "-o", str(exe)], check=True)
        subprocess.run([str(exe), str(base_dir), str(patch_root)], check=True)


if __name__ == "__main__":
    main()
