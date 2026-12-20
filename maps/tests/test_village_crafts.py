#!/usr/bin/env python3
"""Guard the craft-ward, artisan, riverfront, and city toolkit additions for Lam Kinh H7-H14."""
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
VH = (ROOT / "maps/toolkit/map_village_kit.h").read_text()
VC = (ROOT / "maps/toolkit/map_village_kit.c").read_text()
IH = (ROOT / "maps/toolkit/map_imperial_kit.h").read_text()
IC = (ROOT / "maps/toolkit/map_imperial_kit.c").read_text()
ZH = (ROOT / "maps/toolkit/map_zone_data.h").read_text()
ZC = (ROOT / "maps/toolkit/map_zone_data.c").read_text()
VAL = (ROOT / "scripts/validate_world_manifest.py").read_text()
CIT = (ROOT / "maps/worlds/bai_dau/lam_kinh_citadel.inl").read_text()

# 1. Indigo roof style wired cleanly in VillageKit.
assert "VK_ROOF_INDIGO_TILE" in VH
assert "style == VK_ROOF_INDIGO_TILE" in VC and "spec->roofStyle == VK_ROOF_INDIGO_TILE" in VC

# 2. Craft-ward & riverfront props declared, defined, parsed, drawn, and validated.
village_fns = (
    ("VillageKit_DrawIndigoDyeRack", "indigo_dye_rack", "MAP_PROP_INDIGO_DYE_RACK"),
    ("VillageKit_DrawDyeVatCluster", "dye_vat_cluster", "MAP_PROP_DYE_VAT_CLUSTER"),
    ("VillageKit_DrawSmithyForge", "smithy_forge", "MAP_PROP_SMITHY_FORGE"),
    ("VillageKit_DrawInstrumentRack", "instrument_rack", "MAP_PROP_INSTRUMENT_RACK"),
    ("VillageKit_DrawTimberStack", "timber_stack", "MAP_PROP_TIMBER_STACK"),
    ("VillageKit_DrawFishingNetRack", "fishing_net_rack", "MAP_PROP_FISHING_NET_RACK"),
    ("VillageKit_DrawTrainingRack", "training_rack", "MAP_PROP_TRAINING_RACK"),
)
imperial_fns = (
    ("ImperialKit_DrawWardArchway", "ward_archway", "MAP_PROP_WARD_ARCHWAY"),
    ("ImperialKit_DrawCargoHall", "cargo_hall", "MAP_PROP_CARGO_HALL"),
)
for fn, key, enum_name in village_fns:
    assert f"void {fn}(" in VH and f"void {fn}(" in VC, fn
    assert enum_name in ZH and f'"{key}"' in ZC and f"case {enum_name}:" in ZC, key
    assert f'"{key}"' in VAL, key
    assert fn in CIT, f"{fn} not placed in lam_kinh_citadel.inl"
for fn, key, enum_name in imperial_fns:
    assert f"void {fn}(" in IH and f"void {fn}(" in IC, fn
    assert enum_name in ZH and f'"{key}"' in ZC and f"case {enum_name}:" in ZC, key
    assert f'"{key}"' in VAL, key
    assert fn in CIT, f"{fn} not placed in lam_kinh_citadel.inl"

# 3. Also keep validator aligned with previously added composite prop kinds.
for existing_key in ("well_court", "lantern_row", "bamboo_gate"):
    assert f'"{existing_key}"' in VAL, existing_key

print("village crafts: indigo roof, 7 craft/river props, 2 ward/cargo city structures, zone registry & Lam Kinh placement passed")
