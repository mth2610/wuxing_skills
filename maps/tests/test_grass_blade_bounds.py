"""Verify grass blade min/max height & width bounds, slender silhouette, and large per-clump variation."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def extract_function(source: str, name: str) -> str:
    match = re.search(r"^(?:static|void)[^\n]*\b" + name + r"\(", source, re.M)
    if not match:
        raise ValueError(f"Production function missing: {name}")
    opening = source.index("{", match.start())
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[match.start():end]


def extract_typedef(source: str, name: str) -> str:
    match = re.search(r"typedef (?:struct|enum)\s*\{[^}]*\}\s*" + name + r";", source)
    if not match:
        raise ValueError(f"Production typedef missing: {name}")
    return match.group()


def build_program() -> str:
    hdr = (ROOT / "maps/toolkit/map_props.h").read_text(encoding="utf-8")
    nature = (
        (ROOT / "maps/toolkit/map_props.c").read_text(encoding="utf-8")
        + "\n"
        + (ROOT / "maps/toolkit/map_props_nature.inl").read_text(encoding="utf-8")
        + "\n"
        + (ROOT / "maps/toolkit/map_props_meadow.inl").read_text(encoding="utf-8")
    )
    const_start = hdr.index("#define MAP_GRASS_BLADE_MIN_HEIGHT_DEFAULT")
    const_end = hdr.index("typedef struct", const_start)
    parts = [
        r"""
#include "raylib.h"
#include "maps/toolkit/meadow_palette.h"
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
""",
        extract_typedef(hdr, "MapMeadowPlacement"),
        extract_typedef(hdr, "MapMeadowGrowthForm"),
        extract_typedef(hdr, "MapGrassState"),
        hdr[const_start:const_end],
        extract_typedef(hdr, "MapMeadowStyle"),
        extract_function(nature, "Nature_NextRandom"),
        extract_function(nature, "Nature_Random01"),
        extract_function(nature, "Nature_HashU32"),
        extract_function(nature, "Nature_Hash01"),
        extract_function(nature, "Nature_FastSinCos"),
        extract_function(nature, "Nature_FastInvSqrt"),
        extract_function(nature, "Nature_ClampByte"),
        extract_function(nature, "Nature_ScaleColor"),
        extract_function(nature, "Nature_LerpColor"),
        extract_typedef(nature, "NatureBladeDescriptor"),
        extract_typedef(nature, "NatureClumpContext"),
        extract_function(nature, "Nature_PrepareClumpContext"),
        extract_function(nature, "Nature_ResolveBladeBounds"),
        extract_function(nature, "Nature_DescribeMeadowBladeCtx"),
        extract_function(nature, "Nature_DescribeMeadowBlade"),
        r"""
static float BladeNominalHeight(const NatureBladeDescriptor *d, MapMeadowGrowthForm form, int blade)
{
    float p1Scale = 0.40f;
    if (form == MAP_MEADOW_GROWTH_REED)
        p1Scale = 0.38f;
    else if (form == MAP_MEADOW_GROWTH_PAMPAS)
        p1Scale = (blade == 0) ? 0.38f : 0.34f;
    return (d->p1.y - d->p0.y) / p1Scale;
}

static void CheckGrowthForm(MapMeadowGrowthForm form, float customMinH, float customMaxH,
                            float customMinW, float customMaxW, float clumpVar,
                            bool checkSlenderness, float minAvgRatio)
{
    MapMeadowStyle style = {
        .rootColor = {38, 62, 24, 255},
        .tipColor = {132, 168, 72, 255},
        .bladesPerClump = 7,
        .bladeSegments = 3,
        .bladeWidthScale = 0.13f,
        .botanicalVariation = 0.75f,
        .growthForm = form,
        .minBladeHeight = customMinH,
        .maxBladeHeight = customMaxH,
        .minBladeWidth = customMinW,
        .maxBladeWidth = customMaxW,
        .clumpHeightVariation = clumpVar,
    };
    const bool isReed = (form == MAP_MEADOW_GROWTH_REED);
    const bool isPampas = (form == MAP_MEADOW_GROWTH_PAMPAS);
    const int biomeForm = (form == MAP_MEADOW_GROWTH_XERIC_TUSSOCK) ? 1
                          : (form == MAP_MEADOW_GROWTH_ALPINE_MAT)  ? 2
                          : (form == MAP_MEADOW_GROWTH_METALLIC_SEDGE) ? 3 : 0;

    float minH, maxH, minW, maxW;
    Nature_ResolveBladeBounds(style, isReed, isPampas, biomeForm, &minH, &maxH, &minW, &maxW);

    if (!isReed && !isPampas) {
        assert(minH >= MAP_GRASS_BLADE_HEIGHT_HARD_MIN - 1e-5f);
        assert(maxH <= MAP_GRASS_BLADE_HEIGHT_HARD_MAX + 1e-5f);
        assert(minW >= MAP_GRASS_BLADE_WIDTH_HARD_MIN - 1e-6f);
        assert(maxW <= MAP_GRASS_BLADE_WIDTH_HARD_MAX + 1e-6f);
    }
    assert(maxH >= minH + 0.07f);
    assert(maxW >= minW + 0.0019f);

    const float testClumpHeights[] = {0.01f, 0.06f, 0.28f, 0.44f, 0.62f, 2.40f};
    double ratioSum = 0.0;
    int ratioSamples = 0;

    for (int hi = 0; hi < 6; ++hi) {
        for (int clump = 0; clump < 120; ++clump) {
            MapMeadowPlacement p = {
                .position = {(float)clump * 0.73f, 0.0f, (float)hi * 3.1f + (float)(clump % 17) * 0.41f},
                .radius = 0.24f,
                .height = testClumpHeights[hi],
                .rotationDeg = (float)(clump * 37 % 360),
                .phase = (float)(clump % 100) * 0.01f,
            };
            float loH = 1e9f, hiH = 0.0f;
            for (int b = 0; b < 7; ++b) {
                NatureBladeDescriptor d = Nature_DescribeMeadowBlade(&p, clump, b, style, 7, 3, 1.0f);
                const float h = BladeNominalHeight(&d, form, b);
                assert(isfinite(h) && isfinite(d.width));
                assert(h >= minH - 1e-4f && h <= maxH + 1e-4f);
                assert(d.width >= minW - 1e-5f && d.width <= maxW + 1e-5f);
                if (checkSlenderness) {
                    assert(h / d.width >= 15.0f);
                }
                if (h < loH) loH = h;
                if (h > hiH) hiH = h;
                NatureBladeDescriptor dMid = Nature_DescribeMeadowBlade(&p, clump, b, style, 7, 3, 1.25f);
                assert(fabsf(dMid.width / d.width - 1.25f) < 1e-4f);
            }
            if (hi >= 2 && hi <= 4) {
                ratioSum += (double)(hiH / loH);
                ratioSamples++;
            }
        }
    }
    const double avgRatio = ratioSum / (double)ratioSamples;
    assert(avgRatio >= (double)minAvgRatio);
    printf("  growthForm=%d boundsH=[%.3f..%.3f] boundsW=[%.4f..%.4f] avgClumpRatio=%.2fx\n",
           (int)form, minH, maxH, minW, maxW, avgRatio);
}

int main(void)
{
    printf("Testing grass blade bounds, slenderness & per-clump height variation:\n");
    // Defaults for all 4 meadow grass forms (rich per-clump height variation, zero stubby floor pile-up)
    CheckGrowthForm(MAP_MEADOW_GROWTH_GRASS, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true, 2.0f);
    CheckGrowthForm(MAP_MEADOW_GROWTH_XERIC_TUSSOCK, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true, 1.9f);
    CheckGrowthForm(MAP_MEADOW_GROWTH_ALPINE_MAT, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true, 1.8f);
    CheckGrowthForm(MAP_MEADOW_GROWTH_METALLIC_SEDGE, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true, 1.9f);
    // Extreme hostile / legacy too-short, too-thin caller bounds must clamp inside hard guardrails
    CheckGrowthForm(MAP_MEADOW_GROWTH_GRASS, 0.001f, 9.5f, 0.0001f, 0.45f, 1.2f, true, 2.0f);
    CheckGrowthForm(MAP_MEADOW_GROWTH_GRASS, 0.12f, 0.60f, 0.0085f, 0.017f, 1.05f, true, 1.9f);
    // Custom per-map bounds (Song Quao tall lush meadow & Lam Kinh countryside meadow)
    CheckGrowthForm(MAP_MEADOW_GROWTH_GRASS, 0.24f, 0.76f, 0.013f, 0.0205f, 1.08f, true, 2.1f);
    CheckGrowthForm(MAP_MEADOW_GROWTH_GRASS, 0.22f, 0.60f, 0.0125f, 0.0195f, 1.02f, true, 2.0f);
    // Reeds & Pampas keep dedicated envelopes
    CheckGrowthForm(MAP_MEADOW_GROWTH_REED, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, 1.3f);
    CheckGrowthForm(MAP_MEADOW_GROWTH_PAMPAS, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, 1.4f);
    return 0;
}
""",
    ]
    return "\n".join(parts)


RAYLIB_STUB = """#ifndef RAYLIB_STUB_H
#define RAYLIB_STUB_H
#define PI 3.14159265358979323846f
#define DEG2RAD (PI / 180.0f)
typedef struct { float x, y; } Vector2;
typedef struct { float x, y, z; } Vector3;
typedef struct { unsigned char r, g, b, a; } Color;
#endif
"""


def test_world_configs_specify_blade_bounds():
    for rel in (
        "maps/worlds/song_quao/song_quao.c",
        "maps/worlds/ly_son/ly_son.c",
        "maps/worlds/mau_son/mau_son.c",
        "maps/worlds/ninh_thuan/ninh_thuan.c",
        "maps/worlds/phu_quoc/phu_quoc.c",
        "maps/worlds/bai_dau/bai_dau_flora.inl",
    ):
        txt = (ROOT / rel).read_text(encoding="utf-8")
        for key in ("minBladeHeight", "maxBladeHeight", "minBladeWidth", "maxBladeWidth", "clumpHeightVariation"):
            assert key in txt, f"{rel} missing {key}"


def main():
    program = build_program()
    with tempfile.TemporaryDirectory(prefix="grass-bounds-") as tmp:
        tmp_dir = Path(tmp)
        (tmp_dir / "raylib.h").write_text(RAYLIB_STUB, encoding="utf-8")
        src = tmp_dir / "test.c"
        exe = tmp_dir / "test"
        src.write_text(program, encoding="utf-8")
        subprocess.run(
            ["cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(tmp_dir), "-I", str(ROOT),
             str(src), "-lm", "-o", str(exe)],
            check=True,
        )
        subprocess.run([str(exe)], check=True)
    test_world_configs_specify_blade_bounds()
    print("Grass blade bounds & clump variation check: PASSED")


if __name__ == "__main__":
    main()
