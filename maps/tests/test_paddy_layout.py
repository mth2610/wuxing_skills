#!/usr/bin/env python3
"""The flooded-paddy layout must single-source every layer's numbers.

Guards MapPaddyLayout: ridge fills, terrain uniforms (furrow freq derived
from planting pitch, N-S dike grid), field rects, basin mask, dike config
(seeded jitter/breaches), the rice generator's road-fit + clearance guard,
and Bai Dau wiring through the layout instead of restated magic numbers.
"""
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
PADDY = (ROOT / "maps/toolkit/map_props_paddy.inl").read_text()
SURFACE = (ROOT / "maps/toolkit/map_props_surface.inl").read_text()
SURFACE_FS = (ROOT / "maps/toolkit/shaders/map_surface.fs").read_text()
PROPS_H = (ROOT / "maps/toolkit/map_props.h").read_text()
BAI_DAU = (ROOT / "maps/worlds/bai_dau/bai_dau.c").read_text()
FLORA = (ROOT / "maps/worlds/bai_dau/bai_dau_flora.inl").read_text()


def function_body(source, name):
    start = source.index(name)
    opening = source.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


# 1. Layout API exists in toolkit header + implementation file is in the build.
for fn in ("MapPaddyLayout_FillEwRidges", "MapPaddyLayout_FillNsRidges", "MapPaddyLayout_TerrainParams",
           "MapPaddyLayout_FieldRect", "MapPaddyLayout_BasinMask", "MapPaddyLayout_DikeConfig",
           "MapPaddyLayout_GenerateRice"):
    assert fn in PROPS_H and fn in PADDY, fn
assert "map_props_paddy.inl" in (ROOT / "maps/toolkit/map_props.c").read_text()

# 2. Terrain uniforms derive from the layout (furrow period == planting pitch).
tp = function_body(PADDY, "void MapPaddyLayout_TerrainParams(")
assert "6.2831853f / layout->colSpacing" in tp
assert "layout->fieldDepth" in tp and "layout->fieldWidth" in tp

# 3. Shader consumes the N-S grid; params plumbing exists end to end.
assert "uniform vec4 u_paddyGridNS;" in SURFACE_FS and "dikeNS" in SURFACE_FS
assert "paddyGridNS" in PROPS_H and ".paddyGridNS = GetShaderLocation" in SURFACE
assert "receiver.paddyGridNS" in SURFACE

# 4. Dike config carries seed/jitter/breach; both ridge loops apply them.
for field in ("unsigned int seed;", "float crownJitter;", "float breachEvery;"):
    assert field in PROPS_H, field
assert SURFACE.count("MapSurface_PaddyBreach(dikeSeed") == 2
assert SURFACE.count("crownScale * breach") == 2

# 5. Rice generator: road-fit columns, post-jitter clearance guard, NAN skip.
rice = function_body(PADDY, "int MapPaddyLayout_GenerateRice(")
assert "MapPaddy_FitBoundary" in rice
assert "clearance(x, z, clearanceCtx) < 0.545f" in rice
assert "gy != gy" in rice

# 6. Bai Dau runs on the layout (no restated pitch / bespoke planting loop).
assert "kRiceLayout" in BAI_DAU and "MapPaddyLayout_BasinMask(&kRiceLayout" in BAI_DAU
assert "MapPaddyLayout_TerrainParams(&kRiceLayout" in BAI_DAU
assert "MapPaddyLayout_DikeConfig(&kRiceLayout" in BAI_DAU
assert "MapPaddyLayout_FieldRect(&kRiceLayout" in BAI_DAU
assert "MapPaddyLayout_GenerateRice(&kRiceLayout" in FLORA
assert "RiceFieldStart" not in BAI_DAU and "RiceFieldStart" not in FLORA
assert BAI_DAU.count(".fieldDepth = 22.2f") == 1, "pitch must be stated once, in the layout"
assert "22.2f * field" not in FLORA and "* field" not in FLORA.split("Fringing grass")[1].split("Append after")[0]
assert "6.9046f" not in BAI_DAU, "old furrow freq literal must be gone"

print("paddy layout: single-source ridges/uniforms/rects/mask, dike breach+jitter, rice generator, Bai Dau wiring passed")
