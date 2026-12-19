#!/usr/bin/env python3
"""Built village stone must share the rock system's materials and weathering.

Guards the unification of courtyard paving, stone lanterns and wells with the
natural rock system: same texture paths per archetype, same 2.63 m repeat,
same 0.62 world-space weathering scale in map_surface.fs as in prop_lit.fs,
and the composite settlement props (well court / lantern row).
"""
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
VILLAGE_C = (ROOT / "maps/toolkit/map_village_kit.c").read_text()
VILLAGE_H = (ROOT / "maps/toolkit/map_village_kit.h").read_text()
ROCKS = (ROOT / "maps/toolkit/map_props_rocks.inl").read_text()
SURFACE_FS = (ROOT / "maps/toolkit/shaders/map_surface.fs").read_text()
PROP_LIT_FS = (ROOT / "maps/toolkit/shaders/prop_lit.fs").read_text()
ZONE_C = (ROOT / "maps/toolkit/map_zone_data.c").read_text()


def function_body(source, name):
    start = source.index(name)
    opening = source.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


# 1. Every profile diffuse/normal/roughness path is a rock-system path.
profile_paths = re.findall(r'"(assets/textures/rocks/[a-z_]+_(?:diffuse|normal|roughness)\.png)"', VILLAGE_C)
assert len(profile_paths) >= 15, profile_paths
for path in profile_paths:
    assert path in ROCKS, f"profile texture not in rock system tables: {path}"
    assert (ROOT / path).is_file(), f"missing texture file: {path}"

# 2. Profile archetypes map onto the rock enum used by MapProp_CreateRockSystem.
for arch in ("MAP_ROCK_LIMESTONE", "MAP_ROCK_GRANITE", "MAP_ROCK_SLATE",
             "MAP_ROCK_SANDSTONE", "MAP_ROCK_RIVER_STONE"):
    assert arch in VILLAGE_C, arch

# 3. Same grain repeat as prop_lit (uvScale 0.38 -> 2.63 m) in both scale tables.
scale_tables = re.findall(r"2\.63f, 1\.4f|2\.63f, 0\.75f", VILLAGE_C)
assert len(scale_tables) == 2, "VK_TEX_STONE must be 2.63 m in kVkTexScale and kVkArchTexMeters"

# 4. Shader weathering: same field, same scale as prop_lit, no new sampler.
assert '#include "maps/toolkit/shaders/rock_weathering.glsl"' in SURFACE_FS
assert "uniform float u_stoneWeather;" in SURFACE_FS
assert "RockSampleWeather(surfaceWorld * weatherScale" in SURFACE_FS

def weather_scale(fs):
    return re.search(r"weatherScale = ([0-9.]+)", fs).group(1)

assert weather_scale(SURFACE_FS) == weather_scale(PROP_LIT_FS) == "0.62"
assert SURFACE_FS.count("uniform sampler2D u_cloudNoise;") == 1  # no added samplers (LANDMINES trap)

# 5. Strength plumbing: baked buckets carry it, opaque pass applies it per bucket.
assert "stoneWeather" in VILLAGE_H
assert ".stoneWeather = VkBucketStoneStrength(b->texture)" in VILLAGE_C
assert "MapSurface_SetStoneWeather(staticShader, stoneWeather)" in VILLAGE_C
assert "void MapSurface_SetStoneWeather" in (ROOT / "maps/toolkit/map_props_surface.inl").read_text()

# 6. Lantern body is now textured dressed stone, not flat vertex-colour cylinders.
lantern = function_body(VILLAGE_C, "void VillageKit_DrawStoneLantern(Vector3 origin)")
assert "VK_TEX_STONE" in lantern and "VkLathe" in lantern
assert "mossyStone" not in lantern and "VillageBake_EmitCylinder(origin" not in lantern

# 7. Well + paving use the profile palette, not private hardcoded tints.
well = function_body(VILLAGE_C, "void VillageKit_DrawStoneWell(Vector3 origin, float yawDeg)")
assert "VkStoneTint(VK_TINT_BASE)" in well and "VkStoneTint(VK_TINT_DARK)" in well
paving = function_body(VILLAGE_C, "void VillageKit_DrawAncientPaving(Vector3 center, float yawDeg, float width, float depth,")
assert "VkStoneTint(VK_TINT_MOSS)" in paving and "VkStoneTint(VK_TINT_BLEACHED)" in paving

# 8. Settlement composites compose the three stone props in one call.
court = function_body(VILLAGE_C, "void VillageKit_DrawWellCourt(Vector3 origin, float yawDeg,")
for call in ("VillageKit_DrawAncientPaving(", "VillageKit_DrawStoneWell(", "VillageKit_DrawStoneLantern("):
    assert call in court, call
assert "void VillageKit_DrawStoneLanternRow" in VILLAGE_H
assert '"well_court"' in ZONE_C and '"lantern_row"' in ZONE_C

# 9. Changing the profile must rebake village scenes.
assert "stoneProfile" in VILLAGE_H and ".stoneProfile = (int)s_stoneProfile" in VILLAGE_C

print("village stone: profile textures, repeat, weathering field/scale, lantern/well/paving palette, composites passed")
