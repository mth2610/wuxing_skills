"""Verify unified toolkit foundation: zero map-exclusive shaders or duplicated engine pipelines."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]


def main():
    errors = []

    # 1. No map-named shaders inside maps/toolkit/shaders/
    shader_dir = ROOT / "maps/toolkit/shaders"
    forbidden_prefixes = ("bai_dau", "song_quao", "ly_son", "mau_son", "ninh_thuan", "phu_quoc")
    for p in sorted(shader_dir.iterdir()):
        if any(p.name.startswith(pref) for pref in forbidden_prefixes):
            errors.append(f"Map-exclusive shader forbidden in toolkit: {p.relative_to(ROOT)}")

    # 2. Generalized map_surface.fs has parameterized uniforms and zero hardcoded Bãi Dâu world coords
    surface_fs = (shader_dir / "map_surface.fs").read_text(encoding="utf-8")
    for required in (
        "u_surfaceBounds", "u_streamWave", "u_streamRange",
        "u_paddyRect", "u_paddyGrid", "u_clayGradient",
    ):
        if required not in surface_fs:
            errors.append(f"map_surface.fs missing parameterized uniform: {required}")
    for forbidden in ("MAP_SURFACE_WATER", "u_waterReachSplitY", "MapSurfaceRiver"):
        if forbidden in surface_fs:
            errors.append(f"map_surface.fs still contains duplicate water path: {forbidden}")
    for hardcoded in ("vec2(290.0, 235.0)", "-47.0 + 2.0", "75.0, 76.7", "22.2", "fragLocalPosition.y < -4.0"):
        if hardcoded in surface_fs:
            errors.append(f"map_surface.fs still contains hardcoded map coordinate: {hardcoded}")

    # 2b. Unified water shader uses explicit parameters, never a size-based isOcean heuristic
    for wshader in ("water_surface.vs", "water_surface.fs"):
        wtxt = (shader_dir / wshader).read_text(encoding="utf-8")
        if "u_oceanMode" not in wtxt:
            errors.append(f"{wshader} missing unified u_oceanMode uniform")
        for bad in ("isOcean", "u_lakeRadii.x > 80"):
            if bad in wtxt:
                errors.append(f"{wshader} still uses size-based ocean heuristic: {bad}")

    # 2c. Unified road/corridor shader helper & parameter uniforms shared across terrain + ribbons
    terrain_glsl = (shader_dir / "terrain_surface.glsl").read_text(encoding="utf-8")
    if "vec3 TerrainShadeCorridor(" not in terrain_glsl:
        errors.append("terrain_surface.glsl missing unified TerrainShadeCorridor helper")
    for required in ("u_roadStyle", "u_roadDetail", "u_roadEdge",
                     "u_roadGravelDark", "u_roadGravelLight", "u_roadVergeTint"):
        if required not in surface_fs:
            errors.append(f"map_surface.fs missing unified road uniform: {required}")
    if surface_fs.count("TerrainShadeCorridor(") < 3:
        errors.append("map_surface.fs must route terrain road, dry stream, and approach ribbons through TerrainShadeCorridor")

    # 3. Bãi Dâu uses toolkit systems (no private landmark baker, shader loader, region loader, or lighting blender)
    if (ROOT / "maps/worlds/bai_dau/bai_dau_landmarks.inl").exists():
        errors.append("maps/worlds/bai_dau/bai_dau_landmarks.inl must be removed (moved to toolkit)")
    bai_dau = (ROOT / "maps/worlds/bai_dau/bai_dau.c").read_text(encoding="utf-8")
    for required in (
        "MapSurface_LoadShader",
        "MapSurface_Begin",
        "MapSurface_SetTerrainParams",
        "MapSurface_SetRoadParams",
        "MapProp_WrapDepthWaterModel",
        "MapProp_DefaultRiverWaterConfig",
        "MapProp_DrawWaterOverlay",
        "MapProp_LoadRegionElevation",
        "MapProp_BuildRegionTiles",
        "MapProp_DrawRegionTiles",
        "MapLighting_Init",
        "MapLighting_SetPhase",
        "MapLighting_Update",
        "MapProp_BakeLandmarkTree",
        "MapProp_CreateRoadRibbon",
        "MapProp_CreateRiverRibbon",
        "MapProp_BakeTerrainMaskTexture",
        "MapProp_ResolveSolidCollisions",
        "MapProp_BeginNatureInteraction",
    ):
        if required not in bai_dau:
            errors.append(f"bai_dau.c missing toolkit call: {required}")
    for forbidden in ("bai_dau_village", "bai_dau_landmarks.inl", "LoadRegionHeights", "BlendStoryLook", "MAP_SURFACE_WATER"):
        if forbidden in bai_dau:
            errors.append(f"bai_dau.c still references removed map-private code: {forbidden}")

    # 3b. Heritage worlds & Nui Mat Rong use unified transparent MapWaterSurface; heritage roads use TerrainShadeCorridor
    for rel in (
        "maps/worlds/co_loa/co_loa.c",
        "maps/worlds/do_ban/do_ban.c",
        "maps/worlds/gia_dinh/gia_dinh.c",
        "maps/worlds/ho_citadel/ho_citadel.c",
        "maps/worlds/nui_mat_rong/nui_mat_rong.c",
    ):
        txt = (ROOT / rel).read_text(encoding="utf-8")
        if "MapProp_WrapDepthWaterModel" not in txt or "MapProp_DrawWaterOverlay" not in txt:
            errors.append(f"{rel} must use MapProp_WrapDepthWaterModel + MapProp_DrawWaterOverlay")
        if "MAP_SURFACE_WATER" in txt:
            errors.append(f"{rel} still references removed MAP_SURFACE_WATER")
        if "MapProp_CreateRoadRibbon" in txt and ("MapSurface_SetRoadParams" not in txt or "MapProp_AppendPathDebris" not in txt):
            errors.append(f"{rel} must use MapSurface_SetRoadParams + MapProp_AppendPathDebris for roads")

    # 4. All 5 DEM worlds are pure MapWorldConfig descriptors delegating to MapWorld_*
    forbidden_boilerplate = (
        "MapProp_CreateGroundHeightfield16",
        "MapProp_CreateWaterPatch",
        "MapProp_CreateRockSystem",
        "MapProp_CreateTreeSystem",
        "MapProp_CreateSkyDome",
        "MapProp_CreateCliffSkirt",
        "MapDem_CaptureStaticShadows",
    )
    for world in ("ly_son", "mau_son", "ninh_thuan", "phu_quoc", "song_quao"):
        rel = f"maps/worlds/{world}/{world}.c"
        txt = (ROOT / rel).read_text(encoding="utf-8")
        for req in ("MapWorld_Init", "MapWorld_Update", "MapWorld_Draw",
                    "MapWorld_DrawTransparent", "MapWorld_Unload", "MapWorld_ResolveCollision"):
            if req not in txt:
                errors.append(f"{rel} missing {req}")
        for bad in forbidden_boilerplate:
            if bad in txt:
                errors.append(f"{rel} duplicates toolkit pipeline call: {bad}")

    if errors:
        for e in errors:
            print(f"FAIL: {e}", file=sys.stderr)
        sys.exit(1)

    print("MapWorld unification & zero map-exclusive technique check: PASSED")


if __name__ == "__main__":
    main()
