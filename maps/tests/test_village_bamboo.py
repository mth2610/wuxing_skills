#!/usr/bin/env python3
"""Bamboo fence, haystack and gates must use the shared village materials.

Guards the upgrade of the three rural props: picket fences in VK_TEX_BAMBOO
with node-ringed culm posts (no more sparse flat posts on a ruled line),
haystacks lathed in the same VK_TEX_THATCH as roofs (no flat colour stacks),
the village gate's paired lanterns/lashings/lacquer plaque, and the light
bamboo gate composing culms, stone footings, thatch and fence wings.
"""
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
C = (ROOT / "maps/toolkit/map_village_kit.c").read_text()
H = (ROOT / "maps/toolkit/map_village_kit.h").read_text()
ZONE = (ROOT / "maps/toolkit/map_zone_data.c").read_text()


def function_body(source, name):
    start = source.index(name)
    opening = source.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


# 1. Culm helper: node-bulged lathe profile in the bamboo texture.
culm = function_body(C, "static void VkBambooCulm(Vector3 base, float height, float radius, Color tint, float phase)\n{")
assert "VK_TEX_BAMBOO" in culm and "1.08f" in culm, "culm lathe needs node bulge + bamboo texture"

# 2. Fence: dense jittered pickets + rear rails + lashings + gap support.
fence = function_body(C, "void VillageKit_DrawBambooFenceEx(Vector3 a, Vector3 b, const VillageBambooFenceSpec *spec)")
for needle in ("VkBoxTex(p, cosY, sinY", "VK_TEX_BAMBOO", "VkHash01(seed", "kVkRopeDark", "gapStart", "VkBambooCulm"):
    assert needle in fence, needle
assert "Clamp(ceilf(len / 1.28f), 2.0f, 18.0f)" not in fence, "old sparse-post layout must be gone"
assert "VillageBambooFenceSpec" in H and "VillageKit_DrawBambooFenceEx" in H

# 3. Haystack: thatch lathe shared with roofs, rope bands, fringe; no flat stacks.
hay = function_body(C, "void VillageKit_DrawHaystackEx(Vector3 origin, float yawDeg, float radius, float height, unsigned int seed)")
for needle in ("VK_TEX_THATCH", "VkLathe(origin, pts", "kVkRopeDark", "fringe"):
    assert needle in hay, needle
for flat in ("{188, 162, 98, 255}", "{206, 180, 110, 255}", "{216, 192, 122, 255}"):
    assert flat not in hay, f"old flat haystack colour remains: {flat}"

# 4. Village gate: paired lanterns, beam lashings, lacquer plaque in bamboo frame.
gate = function_body(C, "void VillageKit_DrawVillageGate(Vector3 origin, float yawDeg, float clearWidth, bool withFences)")
assert gate.count("VillageKit_DrawStoneLantern(") == 2, "gate needs a lantern pair"
assert "kVkRopeDark" in gate and "VK_TEX_LACQUER" in gate and "VK_TEX_BAMBOO, kVkBambooFresh" in gate

# 5. Bamboo gate: culm bundles, stone footings, thatch roof, fence wings.
bgate = function_body(C, "void VillageKit_DrawBambooGate(Vector3 origin, float yawDeg, float clearWidth)")
for needle in ("VkBambooCulm", "VK_TEX_STONE", "VK_TEX_THATCH", "VillageKit_DrawBambooFenceEx", "VkBambooNodeBand"):
    assert needle in bgate, needle
assert '"bamboo_gate"' in ZONE

print("village bamboo: culm nodes, picket fence + gap, thatch haystack, gate pair/lashings, bamboo gate passed")
