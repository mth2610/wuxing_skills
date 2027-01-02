"""Link the village, sky and vegetation with their production includes."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SHADERS = ROOT / "maps/toolkit/shaders"
VARIANTS = ("", "BATCH", "BATCH_LEAN", "VILLAGE", "VILLAGE_LEAN", "VILLAGE_NO_STONE_LUT", "TERRAIN", "TERRAIN_EARTH", "TERRAIN_PACKED_LEAN", "REGION", "REGION_LEAN", "APPROACH", "CART_ROAD", "TREE")


def expand(path):
    return re.sub(r'^\s*#include\s+"([^"]+)"', lambda m: expand(ROOT / m[1]),
                  path.read_text(), flags=re.MULTILINE)


def link_pair(vertex, fragment, variants=("",), defines=""):
    sources = {"vert": expand(SHADERS / (vertex + ".vs")),
               "frag": expand(SHADERS / (fragment + ".fs"))}
    with tempfile.TemporaryDirectory(prefix="bai-dau-link-") as scratch:
        for es in (False, True):
            for variant in variants:
                header = ("#version 300 es\nprecision highp float;\nprecision highp int;\n"
                          "precision highp sampler2D;\n" if es else "#version 330\n")
                if variant == "TERRAIN_EARTH":
                    header += "#define MAP_SURFACE_TERRAIN 1\n#define TERRAIN_EARTH_TEXTURE 1\n"
                elif variant == "TERRAIN_PACKED_LEAN":
                    header += ("#define MAP_SURFACE_TERRAIN 1\n#define TERRAIN_EARTH_TEXTURE 1\n"
                               "#define TERRAIN_PACKED_EARTH_GRAVEL 1\n#define TERRAIN_SURFACE_GRAIN_LUT 1\n"
                               "#define MAP_SHADOW_FILTER_QUALITY 3\n"
                               "#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n")
                elif variant == "REGION_LEAN":
                    header += ("#define MAP_SURFACE_REGION 1\n#define MAP_SHADOW_FILTER_QUALITY 3\n"
                               "#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n")
                elif variant == "VILLAGE_LEAN":
                    header += ("#define MAP_SURFACE_VILLAGE 1\n#define VILLAGE_SURFACE_GRAIN_LUT 1\n"
                               "#define MAP_SHADOW_FILTER_QUALITY 3\n"
                               "#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n")
                elif variant == "VILLAGE_NO_STONE_LUT":
                    header += ("#define MAP_SURFACE_VILLAGE 1\n#define VILLAGE_SURFACE_GRAIN_LUT 1\n"
                               "#define MAP_SURFACE_NO_STONE_WEATHER 1\n#define MAP_SHADOW_FILTER_QUALITY 3\n"
                               "#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n")
                elif variant == "BATCH_LEAN":
                    header += "#define MAP_SURFACE_BATCH 1\n#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n"
                elif variant == "CART_ROAD":
                    header += "#define MAP_SURFACE_APPROACH 1\n#define MAP_CART_ROAD 1\n"
                elif variant:
                    header += f"#define MAP_SURFACE_{variant} 1\n"
                pair = []
                for stage, source in sources.items():
                    path = Path(scratch) / f"{variant or fragment}.{stage}"
                    assert source.startswith("#version 330\n")
                    path.write_text(header + defines + source.split("\n", 1)[1])
                    pair.append(str(path))
                link = subprocess.run(["glslangValidator", "-l", *pair],
                                      capture_output=True, text=True)
                assert link.returncode == 0, header + link.stdout + link.stderr


def test_surface_links():
    link_pair("map_surface", "map_surface", VARIANTS)


def test_landscape_links():
    for vertex, fragment in (("sky_dome", "sky_dome"),
                             ("cloud_sea", "cloud_sea"),
                             ("prop_lit", "prop_lit"),
                             ("cliff_rock", "cliff_rock"),
                             ("tree_instanced", "tree_foliage"),
                             ("tree_shadow_instanced", "tree_shadow"),
                             ("shrub_instanced", "shrub_foliage"),
                             ("nature_lit", "nature_lit"),
                             ("nature_lit", "nature_opaque"),
                             ("debris_instanced", "debris"),
                             ("nature_lit_parametric_gl", "nature_opaque"),
                             ("nature_shadow_parametric", "nature_shadow"),
                             ("flower_parametric", "flower_parametric"),
                             ("flower_parametric_shadow", "nature_shadow"),
                             ("ground_splat", "ground_splat"),
                             ("ground_splat", "ground_splat_mobile"),
                             ("water_surface", "water_surface"),
                             ("water_bed", "water_bed")):
        link_pair(vertex, fragment)
    link_pair("nature_lit_parametric_gl", "nature_opaque",
              defines="#define NATURE_NO_GRASS_STATE 1\n#define NATURE_NO_DEBUG 1\n#define NATURE_NO_VFX_LIGHTS 1\n")
    link_pair("nature_shadow_parametric", "nature_shadow",
              defines="#define NATURE_SHADOW_SOLID 1\n#define NATURE_NO_GRASS_STATE 1\n")
    link_pair("debris_instanced", "debris",
              defines="#define DEBRIS_NO_VFX_LIGHTS 1\n")
    link_pair("flower_parametric", "flower_parametric",
              defines="#define NATURE_NO_VFX_LIGHTS 1\n")
    link_pair("flower_parametric_shadow", "nature_shadow",
              defines="#define NATURE_SHADOW_SOLID 1\n")
    link_pair("shrub_instanced", "shrub_foliage",
              defines="#define SHRUB_NO_VFX_LIGHTS 1\n")
    for tree_pass in ("TREE_PASS_BARK", "TREE_PASS_FOLIAGE", "TREE_PASS_CARD"):
        link_pair("tree_instanced", "tree_foliage",
                  defines=f"#define {tree_pass} 1\n#define TREE_NO_DYNAMIC_LIGHTS 1\n#define TREE_NO_DEBUG 1\n")


def test_full_biome_links():
    for bit in (1, 2, 4, 8):
        defines = (f"#define GROUND_BIOME_MASK {bit}\n"
                   f"#define GROUND_BIOME_FULL_MASK {bit}\n"
                   "#define MAP_SHADOW_FILTER_QUALITY 3\n")
        for fragment in ("ground_splat", "ground_splat_mobile"):
            link_pair("ground_splat", fragment, defines=defines)


if __name__ == "__main__":
    test_surface_links()
    test_landscape_links()
    test_full_biome_links()
    print("Unified map_surface and landscape shaders passed desktop and GLES links")
