# Wuxing Skills - Map Creator API Documentation

This document provides a detailed guide, technical spec, and sample source skeletons for creating a new map (Map Plugin) in the **Wuxing Skills** engine.

If you are an AI Agent or a Developer, just read this document carefully, create the corresponding map folder, fill in the code, and run `make`. The automation system will auto-detect and register the new map into the game.

---

## 1. Directory Structure & Naming (Required)

`maps/` is split into 2 parts:

```
maps/
    toolkit/            # Reusable code (NOT a map itself) — see section 1b
    worlds/
        <map_name>/     # Each finished map is one subfolder here
            <map_name>.h
            <map_name>.c
```

The engine uses an auto-scan script, `generate_map_registry.py` — it recursively scans all of `maps/` (regardless of folder depth) to find `.h` files declaring `Init{Prefix}Map`/`Draw{Prefix}Map`, so **a new map must always live under `maps/worlds/`**, never directly under `maps/`. No need to touch CMakeLists.txt or the script when adding a new map.

1. Must live in its own subfolder under `maps/worlds/`.
2. The subfolder name and the `.c`/`.h` filenames must match exactly.
   - Format: `maps/worlds/<map_name>/<map_name>.c` and `maps/worlds/<map_name>/<map_name>.h`
   - Example: `maps/worlds/desert_lava/desert_lava.c` and `maps/worlds/desert_lava/desert_lava.h`

---

## 1b. Map Toolkit (`maps/toolkit/`) — Read Before Hand-Writing Ground/Rock Drawing Code

**This is the most important section for an AI to be able to produce a finished map purely by reading this doc.** Before hand-writing `rlgl`/`DrawModel` code for ground, paths, or scattered rocks — check whether `maps/toolkit/map_props.h` already has a function for it. Only fall back to manual code (sections 9-12) for what the toolkit doesn't yet cover (hilly terrain/heightmaps, 3D-model forests, lava lakes...).

The toolkit consists of several files, all **owned by the Map Agent** (not the Core Agent — `prop_lit`/`grass_material` used to live in `core/` but have fully moved here since only `maps/` uses them). `map_props.h`'s implementation is split into one `.inl` file per prop type (`map_props_ground.inl`, `map_props_strip.inl`, `map_props_rocks.inl`), `#include`d back into `map_props.c` — adding a new prop type means adding a new `.inl` + `#include`ing it into `map_props.c`, not writing directly into `map_props.c`.

`bool MapManager_HasGroundDisplacement(void)` in `maps/map_manager.h` reports whether any ground displacement callback is registered. A flat map can reuse its undeformed vertices while this returns false. A registered callback may still return zero at a given point. Wave parameters alone do not cover other displacement sources.

### `maps/toolkit/map_props.h` — the main function set, use this first

`bool MapProp_IndexStaticMesh(Mesh *mesh)` packs owned static triangle streams before upload. It compares all supplied vertex attributes byte for byte and preserves triangle order. On failure the original streams remain usable. See `map_props_mesh_index.inl`.

Set `WUXING_VILLAGE_BAKE_TRACE=1` to log source and uploaded vertex counts for each baked village material and shadow mesh. The baker caches world-space bounds for each mesh in `map_village_kit.c`.

`bool MapProp_IsBoxVisible(BoundingBox bounds)` tests a world-space AABB during the active camera pass and returns true if the frustum is unavailable. For shadow casters use `bool MapProp_IsBoxInLight(BoundingBox bounds, Matrix lightVP)` with the active light projection. See `map_props_cull.inl`.

A zero-initialized `MapSkyDome` follows the environment. Set `nightFloor` to raise its minimum nighttime blend or `moonOcclusion` to fade its lunar disc and halo (0 to 1). A `MapMeadowStyle` with `useReedPalette` enabled mixes authored root and tip colors into reed blades. The default retains wild reed colors.

Run `bash scripts/capture_bai_dau.sh /tmp/bai-dau-run` for fixed views and a visible replay without a player save. Append shot names to select a subset. The `benchmark` filter times three visible one-minute courtyard runs. The optional `walkthrough` filter runs `--bai-dau-verify` with a fresh episode directory, and `controls` captures the five other landscapes. The `fallback` shot sets `WUXING_BAI_DAU_NO_DEM=1` to simulate missing regional elevation. For the workshop cutaway set `WUXING_BAI_DAU_INTERIOR=1`.

Run `bash scripts/capture_bai_dau.sh /tmp/lam-kinh lam_kinh` for the cave, shrine, three roadside stops, both regional bridges, Ngọ Môn, Chính Điện and Thái Miếu. These views check zone loading and visible vegetation. The `walkthrough` filter needs a fresh directory for the story save.

For fixed LAM_KINH captures, `WUXING_BAI_DAU_PHASE=0..6` selects dawn through midnight before simulation in `main.c`. The optional `WUXING_BAI_DAU_DEBUG` surface receiver views are 1 albedo, 2 view normal, 3 diffuse, 4 hemisphere, 5 dynamic visibility, 6 static visibility, 7 cloud visibility, 8 terrain weights and 9 combined visibility in `map_surface.fs`.

`scripts/capture_bai_dau.sh` defaults to High. Set `WUXING_BAI_DAU_QUALITY=4` for Ultra. The fixed views check the shadow target sizes and GTAO depth grid unless overridden. The `controls` filter uses a separate camera for each landscape.

In `map_surface.fs`, view 2 includes the filtered surface relief. Terrain reads road wear, ruts and root coverage from RGB in `texture0`. Alpha holds tiled grain. Optional dry-stream carving, paddy grids, and clay gradients are parameterized via `MapSurfaceTerrainParams` (`u_surfaceBounds`, `u_streamWave`, `u_streamRange`, `u_paddyRect`, `u_paddyGrid`, `u_clayGradient`, `u_clayColorA`, `u_clayColorB`). Debug view 10 shows roots, filtered colonies and eligible ground. All map water (ocean, coastal sea, rivers, creeks, moats, lakes, ponds, flooded rice paddies) uses the single unified transparent `MapWaterSurface` pipeline (`maps/toolkit/map_props_water.inl`, `water_surface.vs/.fs`) driven solely by `MapWaterConfig` parameters (`oceanMode`, `surfStrength`, `shoreFieldIsSdf`, `horizonFade`, `minAlpha`, `opacityScale`, `reflectScale`, `uniformDepth`, `bankReflect`, `disableWaveField`, `disableSceneDepth`). The duplicate opaque `MAP_SURFACE_WATER` shader path was removed.

### Unified Landscape Foundation (`maps/toolkit/map_world.h`, `map_world.inl`)

All DEM landscape worlds (`song_quao`, `ly_son`, `mau_son`, `ninh_thuan`, `phu_quoc`) run on one shared engine foundation — `MapWorld` — instead of duplicating init/update/draw/shadow/collision/flora/weather boilerplate. A world file declares a `MapWorldConfig` parameter descriptor and delegates every lifecycle callback (`Init`, `Update`, `Draw`, `DrawTransparent`, `Unload`, `GetGroundHeight`, `SampleGroundSurface`, `GetWaterInfo`, `SetWaterInteractor`, `AddWaterRipple`, `SetRain`, `ResolveCollision`, `CollectMotionObstacles`) to `MapWorld_*`.

`MapWorld` unifies across every world:
- DEM heightfield + optional baked `MapEcology` + sky dome + cloud sea + cliff skirt
- Unified water/lava/ice (`MapWaterSurface` or `MapProp_CreateTerrainWaterSurface`) + rock wake obstacles
- Generalized rock placement (`MapProp_PopulateScaledRockItems` with standard, arch lintel, stacked tor, and slope-aware modes) + CSR rock shelter (`MapProp_BeginRockShelterIndex` / `MapProp_EvaluateRockShelter` / `MapProp_EndRockShelterIndex`) + optional ore veins (`MapOreSystem`) + static shadow capture (`MapDem_CaptureStaticShadowsEx` / `MapDem_UpdateShadowFocusAndStaticCacheEx`)
- Unified flora pipelines: `MAP_WORLD_FLORA_ISLAND` (`MapProp_CreateIslandFlora` with optional rock shelter) and `MAP_WORLD_FLORA_VALLEY` (`MapProp_CreateFloraSystem` with `MapGroundRimCache`, `MapFlora_EvaluateSignedShore`, `MapFlora_EvaluateBankFade`, `MapFlora_ApplyTreeCanopyDensity`, optional `WUXING_SONGQUAO_ECOLOGY=layered` canopy/shrub mode, flowers, reeds, pampas, shrubs)
- Unified tree generation (`MapFlora_GenerateTreePlacements`), scattered ground debris (`MapProp_AppendScatteredDebris`), path-corridor pebble/cobble/litter scatter (`MapProp_AppendPathDebris`), player grass parting (`MapProp_BeginNatureInteraction`/`AddNatureInteractor`/`EndNatureInteraction`), rain (`]` toggle) / snow / fluff, rock + tree collision, and motion obstacle collection (`MapManager_SetObstacleCollector`)

### Shared Architectural Surface, Regional Terrain, Lighting & Landmark Modules (`maps/toolkit/`)

Map-level techniques previously exclusive to one map are now generic toolkit subsystems in `map_props.h`:
- **Surface shader, ribbons, paddy dikes & bank rivers (`map_props_surface.inl`, `shaders/map_surface.vs/.fs`, `shaders/terrain_surface.glsl`)**: `MapSurface_LoadShader(MapSurfaceVariant)`, `MapSurface_Begin`, `MapSurface_SetTerrainParams`, `MapSurface_SetRoadParams` (with `MapSurfaceRoadParams` presets `MapProp_DefaultDirtRoadParams`, `MapProp_DefaultDryStreamRoadParams`, `MapProp_DefaultLateriteRoadParams`, `MapProp_DefaultRammedEarthRoadParams`, `MapProp_DefaultStoneRoadParams`, `MapProp_DefaultDikeRoadParams` driving the shared `TerrainShadeCorridor` gravel/sediment/damp/rut/relief shader across terrain roads, dry stream beds, road ribbons, and paddy dikes; `MAP_SURFACE_APPROACH` samples grain from `texture0` with zero extra samplers), `MapSurface_SetLamp`, `MapSurface_SetSurfaceGrain`, `MapSurface_DrawModel`, `MapSurface_DrawModelEx`, `MapProp_BakeTerrainMaskTexture`, `MapProp_LoadTerrainGrainTexture`, `MapProp_CreateRoadRibbon`, `MapProp_CreateRiverRibbon`, `MapProp_CreateBankRiver` (variable-width bank-following depth-encoded river mesh), `MapProp_CreateDepthWaterGrid` (sparse submerged-cell depth-encoded mesh), and `MapProp_CreatePaddyDikes` (batched E-W/N-S terrain-conforming earthen paddy bund grid with grassy shoulders, footpath crown, and road-clearance taper). Wrap any depth-encoded mesh with `MapProp_WrapDepthWaterModel` to render via the unified transparent `MapWaterSurface` pipeline.
- **Reusable Village Architecture, Cutaway Halls, Baked Scene Manager & Prop Toolkit (`maps/toolkit/map_village_kit.h/.c`)**: Map-agnostic, 100% code-generated textured rural architecture, ancient moss-grouted stone paving, & props (`VillageKit_Init`, `VillageKit_SetContext`, `VillageKit_GetTexture`, `VillageKit_GetArchTexMeters`, `VillageKit_FaceTint`, `VillageKit_DrawHouse`, `VillageKit_AddHouseSolids`, `VillageKit_DrawAncientPaving`, `VillageKit_DrawSteppingStones`, `VillageKit_DrawPavilion`, `VillageKit_DrawVillageGate`, `VillageKit_DrawMarketStall`, `VillageKit_DrawFootbridge`, `VillageKit_DrawRiverPier`, `VillageKit_DrawRiverPierSkiff`, `VillageKit_DrawBambooFence`, `VillageKit_DrawGourdTrellis`, `VillageKit_DrawGourdTrellisDynamic`, `VillageKit_DrawHaystack`, `VillageKit_DrawOxCart`, `VillageKit_DrawStoneWell`, `VillageKit_DrawWaterJar`, `VillageKit_DrawFestivalFlag`, `VillageKit_DrawFirewoodStack`, `VillageKit_DrawDryingRack`, `VillageKit_DrawStoneLantern`, `VillageKit_DrawOilLamp`, `VillageKit_DrawBasketsCluster`, `VillageKit_DrawLotusCluster`), plus low-level architectural primitives & walkable cutaway halls (`VillageKit_DrawTexBox`, `VillageKit_DrawFinishBox`, `VillageKit_DrawStoneRun`, `VillageKit_DrawPlinthRing`, `VillageKit_DrawCornerPosts`, `VillageKit_DrawWattleWall`, `VillageKit_DrawUtilityWalls`, `VillageKit_DrawTimberColumn`, `VillageKit_DrawHippedRoof`, `VillageKit_DrawRoofAwning`, `VillageHallSpec`, `VillageKit_PointInsideHall`, `VillageKit_AddWalkableHallSolids`, `VillageKit_DrawWalkableHall`), backend-agnostic static GPU mesh baker (`VillageBake_Begin`, `VillageBake_End`, `VillageBake_Unload`, `VillageBake_EmitTri`/`Quad`/`Cube`/`Cylinder`/`CylinderEx`/`SphereEx`, `VillageBakedGroup`), and multi-group baked scene manager (`VillageScene`, `VillageScene_Init`, `VillageScene_Unload`, `VillageScene_Sync`, `VillageScene_DrawOpaque`, `VillageScene_DrawOverlayAndDynamic`, `VillageScene_DrawShadowCasters` — handles lighting-keyed lazy rebaking, front-to-back Hi-Z sorting, per-group night lamps, split opaque/alpha-apron/dynamic passes, and light-VP-culled shadow casters).
- **Reusable Imperial Architecture Toolkit (`maps/toolkit/map_imperial_kit.h/.c`)**: Map-agnostic Vietnamese monumental architecture built on `VillageBake_*` (`ImperialKit_SetContext`, `ImperialKit_SetStyle(IMP_STYLE_HAU_LE|IMP_STYLE_BRONZE_AGE)`, `ImperialKit_GetStyle`, `ImperialKit_DrawLotusColumn`, `ImperialKit_DrawLatticeDoorBay`, `ImperialKit_DrawImperialRoof`, `ImperialKit_DrawDragonStairs`, `ImperialKit_DrawStoneGuardian`, `ImperialKit_DrawStoneEmbankment`, `ImperialKit_DrawCitadelWall`, `ImperialKit_DrawArchedBridge`, `ImperialKit_DrawNgoMonGate`, `ImperialKit_DrawCorridorHall`, `ImperialKit_DrawChinhDienLamKinh`, `ImperialKit_DrawThaiMieuHall`, `ImperialKit_DrawVinhLang`, `ImperialKit_DrawAncientWell`). `IMP_STYLE_BRONZE_AGE` swaps vermilion/gold/limestone for weathered dark ironwood, charcoal-slate tiles, mineral slate-granite, and aged bronze fittings for Metal-era citadels.
- **Reusable settlement details**. Use `VillageKit_DrawTileSlope` for a pitched or hipped roof. Supply consecutive eave corners and their matching ridge points in world space, with upward winding. Equal ridge points close a hip. Use the same lift, curvature and thickness on adjacent slopes. `VillageKit_DrawLacquerPost` creates a tapered shaft between a base and capital. Both functions use the existing VillageKit lighting and mesh bake context. Rebuild the four periodic material textures with `python3 maps/pipeline/generate_village_materials.py` (NumPy).
- **Level paving**. `VillageKit_DrawAncientPaving` accepts `VK_PAVING_FIRED_SQUARE` and `VK_PAVING_FIRED_DIAGONAL` (zone JSON `pavingStyle` 2 and 3). The 3.2 m repeat contains eight 40 cm squares per axis. The surface sits 52 mm above the input plane. Flatten the pad first. Use a separate collar or foundation on exposed edges. Style 0 retains irregular flagstones, and style 1 uses the fired texture with a weathered courtyard tint.
- **Built stone shares the rock system**. `VillageKit_SetStoneProfile(VK_STONE_LIMESTONE|GRANITE|SLATE|SANDSTONE|RIVER)` (default limestone) points `VK_TEX_STONE` at the same diffuse/normal/roughness set as the matching `MapRockArchetype`, readable via `VillageKit_GetStoneMaterial()` (archetype, paths, base/dark/moss/bleached tints). Dressed stone — flagstone paving, plinths, `VillageKit_DrawStoneWell`, `VillageKit_DrawStoneLantern`, stepping stones — repeats at 2.63 m like `prop_lit` rocks, and baked buckets carry a weathering strength (stone 1.0, fired brick 0.55) that `VillageScene_DrawOpaque` applies through `u_stoneWeather` in `map_surface.fs`: the identical world-space `RockSampleWeather` field/scale (0.62) as `prop_lit.fs`, so moss/mineral patches continue across a well, its paving and the nearest boulder. No sampler is added to `map_surface.fs`. Set the profile before `VillageKit_Init`/baking; changing it later reloads the stone texture and forces a scene rebake (profile is in the bake key). Immediate draws under a caller's own `MapSurface_Begin` opt in with `VillageKit_SetStoneWeatherShader(&receiver)` (`NULL` clears). Debug view 12 shows the stone weathering mask. Guard: `maps/tests/test_village_stone.py`.
- **Bamboo fencing, haystacks and gates**. `VillageKit_DrawBambooFenceEx(a, b, &spec)` builds a split-bamboo picket fence: dense jittered pickets (0.13 m pitch, per-picket height/tint from `seed`, embedded foot) in `VK_TEX_BAMBOO` over two rear rails with node bands, rope lashings at posts, and node-ringed culm posts (lathed `VkBambooCulm`, nodes every ~0.45 m) at the ends and every ~1.9 m. `VillageBambooFenceSpec{height, seed, gapStart, gapLength}` adds a wicket opening flanked by culm posts; `VillageKit_DrawBambooFence(a, b, height)` is the seed-from-endpoints wrapper used by houses, the village gate and zone `"bamboo_fence"` props. `VillageKit_DrawHaystackEx(origin, yawDeg, radius, height, seed)` lathes a bulged stack in `VK_TEX_THATCH` (the roof-thatch texture) with per-seed ring jitter, two rope bands, a straw fringe skirt, scattered foot straw and a top tuft around the centre pole; `VillageKit_DrawHaystack` derives the seed from its position. `VillageKit_DrawVillageGate` now has a stone-lantern pair, rope lashings at both beam/post joints and a lacquer plaque in a bamboo frame. `VillageKit_DrawBambooGate(origin, yawDeg, clearWidth)` is the light rural gate: 3-culm bundles on dressed-stone footings, lashed node-banded beams, thatch eyebrow roof, hanging lacquer sign and picket wings (zone kind `"bamboo_gate"`, `w` = clear width). Guard: `maps/tests/test_village_bamboo.py`.
- **Flooded paddy layout**. `MapPaddyLayout` (`maps/toolkit/map_props_paddy.inl`) is the single source for a rice-paddy block: perimeter ridge rect, parcel pitches, floor/water elevations and planting pitches. `MapPaddyLayout_FillEwRidges/FillNsRidges` feed `MapProp_CreatePaddyDikes` (via `MapPaddyLayout_DikeConfig`, slice steps 0.5/1.0 m); `MapPaddyLayout_BasinMask(x, z, feather)` flattens the terrain basin; `MapPaddyLayout_TerrainParams` derives `u_paddyRect`/`u_paddyGrid`/`u_paddyGridNS` (furrow freq = 2π/colSpacing so shader mud furrows align with planting columns, and the N-S dike mask keeps wet/dry edges continuous at corners); `MapPaddyLayout_FieldRect(ew, ns, inset)` gives per-parcel water rects (`ns < 0` spans all columns); `MapPaddyLayout_GenerateRice` plants per-parcel rows with dike margins, per-parcel maturity, seeded holes/jitter, NAN ground skips, and column intervals fitted against a clearance callback by bisection (rows bend around roads; post-jitter clearance < 0.545 m is rejected). Dike config gained append-only `seed`/`crownJitter`/`breachEvery`: per-slice crown lift variation and one seeded Gaussian breach per interval, plus worn-clay crown tint where the road taper crosses. Zero pitch in `u_paddyGridNS` disables the N-S mask, so older terrain params keep working. Guard: `maps/tests/test_paddy_layout.py`; Bãi Dâu's placement invariants run in `maps/tests/test_bai_dau_placement.py`.
- **Settlement stone composites**. `VillageKit_DrawWellCourt(origin, yawDeg, w, d, pavingStyle, seed)` places a paved court, the stone well at its centre and a lantern pair at the +Z entry corners in one call. `VillageKit_DrawStoneLanternRow(a, b, count, sideOffset, seed)` lines a path/road edge with jittered lanterns. Both work baked and immediate, and in shadow passes. Data-driven equivalents: zone prop kinds `"well_court"` (`w`/`d` court size, `pavingStyle`, `seed`) and `"lantern_row"` (`x,z`→`x2,z2`, `bays` = count, `w` = side offset in metres, `seed` jitter).
- **Earthen Fortification Toolkit (`maps/toolkit/map_earthwork.h/.c`)**. Map-agnostic polyline rammed-earth rampart, bastion, gate, and exterior moat system built on `VillageBake_*` and `MapBridge`. `MapEarthworkRing.style` accepts an optional `MapEarthworkStyle` override (`stoneCol`, `ramCol`, `sherdCol`, `crestCol`, `turfOuter`/`turfInner`, `bastionCap`, `timberDark`/`timberLight`, `cheekEarth`, and `bronzeTrim` for cast-bronze gate-post collars & watch-beam clamps; `NULL` keeps the delta moss default). `MapEarthwork_ShapeTerrain` excavates only the exterior moat so terrain stays flat beneath the continuous mitered 3D rampart shell (zero Z-fighting). `MapEarthwork_DrawRampart` emits basal stone-toe revetments, steep battered outer scarps (`VK_TEX_RAMMED_EARTH`), weathered terracotta-sherd courses, crest shoulders, compacted crest roads, gentle walkable inner ramps, and grounded bastion piers reaching past the moat floor. Gate cuts use the exact rampart profile even when a separate gatehouse replaces the timber portal. `MapEarthwork_DrawGates` emits retaining posts, two-sided watch decks, stone abutments, and trestle moat bridges. Pair with `MapProp_CreateDepthWaterGrid` (`map_props_surface.inl`) + `MapProp_WrapDepthWaterModel` + `MapProp_DefaultRiverWaterConfig` (`map_props_water.inl`) for sparse depth-encoded transparent calm inland water (zero ocean swells).
- **Heritage Pond, Bronze Craft, Culinary, Defense & Mechanism Props (`map_village_kit.h/.c`, `map_zone_data.h/.c`)**. Appended periodic materials `VK_TEX_RAMMED_EARTH` (`rammed_earth.png`) and `VK_TEX_BRONZE_PATINA` (`bronze_patina.png`) via `maps/pipeline/generate_village_materials.py`. Reusable props and JSON zone kinds: `VillageKit_DrawSemiCircularWellCourt` (`"semicircular_well_court"`), `VillageKit_DrawBronzeFoundry` (`"bronze_foundry"`), `VillageKit_DrawNoodleStall` (`"noodle_stall"`), `VillageKit_DrawMechanismRig` / `VillageKit_DrawMechanismRigDynamic` (`"mechanism_rig"`), `VillageKit_DrawTimberPalisade` (`"timber_palisade"`), `VillageKit_DrawBronzeArtifactTable` (`"bronze_artifact_table"`), `VillageKit_DrawWoodenBarge` (`"wooden_barge"`), `VillageKit_DrawBronzeBrazier` (`"bronze_brazier"`), `VillageKit_DrawSlagAndMoldHeap` (`"slag_mold_heap"`), `VillageKit_DrawOreCart` (`"ore_cart"`), and `VillageKit_DrawHarborHoist` (`"harbor_hoist"`).
- **Cổ Loa Citadel** (`maps/worlds/co_loa/co_loa.c`). `CO_LOA` is a story landscape with three compressed earthen rings, ten gates, exterior moats, Đầm Cả, Hoàng Giang and flooded fields. The rectangular Thành Nội, irregular Thành Trung and outer Thành Ngoại have different profiles. Horizontal compression varies by ring. [Nam C. Kim on rampart chronology](https://academic.oup.com/book/2288/chapter-abstract/142412520) describes multiple construction phases. The game combines an early occupation layer, later monuments including Đền Thượng and Đình Ngự Triều, and a fictional mechanism workshop. Gate spacing, canopies, road alignments and building elevations are inferred.

- **Đông Sơn props** (`maps/toolkit/map_dong_son.inl`, exposed in `map_village_kit.h`). Use `VillageKit_DrawDongSonHouse(origin, yawDeg, width, depth)` for a raised house facing local +Z. Deck dimensions clamp to 5–16 × 3.6–8 m. Reserve another 1.55 m for the front stairs. `VillageKit_DrawDongSonCanopy(deck, yawDeg, width)` fits a watch deck using `MapEarthwork_GetGateFrame` and `MapEarthwork_GateDeckY`. The three zone kinds in `map_zone_data.c` are `dong_son_house` (w, d), `dong_son_drum` (`VillageKit_DrawDongSonDrum`) and `dong_son_ploughshares` (`VillageKit_DrawDongSonPloughshares`). Assign solid footprints separately in zone JSON. Run `python3 maps/pipeline/generate_dong_son.py` with Pillow and NumPy to rebuild `assets/textures/village/dong_son.png`. The upper 1024 lines contain the face, the lower 512 one boat and a waist panel.
  - **Recorded objects**. The [VNU museum catalogue](https://ma.ussh.vnu.edu.vn/vi/nghien-cuu/trong-dong/trong-dong-co-loa-va-bo-suu-tap-luoi-cay-dong-34.html) gives Cổ Loa I a 73.8 cm face, 53 cm height, 14 rays, 15 bands, two matching scenes in band six, six boats and four paired handles. The hoard includes heart-shaped, oval and near-round ploughshares. The [site authority](https://thanhcoloa.vn/trong-dong-co-loa) places Mả Tre between Thành Nội and Thành Trung, southwest of the southern entrance. The [excavated furnaces and moulds](https://thanhcoloa.vn/en/discovering-the) belong to the inner enclosure at the Đền Thượng site.
  - **Interpretation**. `CO_LOA_MA_TRE` in `thanh_trung.zone.json` stages the drum and tools for viewing. The original find was buried. The second drum beside Giếng Ngọc repeats the design. The 24° cradle, individual figures, roof construction, decorative rails and patina are artistic choices. `CO_LOA_INNER_CASTING` in `thanh_noi.zone.json` evokes the excavations in a separate western court. `CO_LOA_FOUNDRY` and `CO_LOA_MECHANISM_WORKSHOP` retain their Chapter II roles. Inspect with `bash scripts/capture_co_loa.sh /tmp/co-loa ma_tre drum drum_side farm_tools inner_gate inner_cast`. Guards live in `maps/tests/test_co_loa.py` and `maps/tests/test_patch_vfs.py`.

- **Champa Architecture & Craft Toolkit (`maps/toolkit/map_champa_kit.h/.c`, `maps/pipeline/bake_dem_crop.py`)**. Map-agnostic Bình Định / Vijaya Champa architecture built on `VillageBake_*` with periodic materials `VK_TEX_CHAMPA_BRICK` (`champa_brick.png`), `VK_TEX_CHAMPA_SANDSTONE` (`champa_sandstone.png`), and `VK_TEX_LATERITE` (`laterite_stone.png`). The toolkit exposes `ChampaKit_SetContext`, `ChampaKit_DrawKalan` (`"champa_kalan"`), `ChampaKit_DrawKosaGrha` (`"champa_kosa_grha"`), `ChampaKit_DrawGopura` (`"champa_gopura"`), `ChampaKit_DrawEnclosureWall`, `ChampaKit_DrawElephantGuardian` (`"champa_elephant"`), `ChampaKit_DrawLateriteWall`, `ChampaKit_DrawHalfMoonBath`, `ChampaKit_BathHeight`, `ChampaKit_DrawGoSanhKiln` (`"go_sanh_kiln"`), `ChampaKit_DrawGoSanhWares` (`"go_sanh_wares"`), `ChampaKit_DrawBrazierAltar` (`"champa_brazier"`), and `ChampaKit_DrawWeavingLoom` (`"weaving_loom"`). `maps/pipeline/bake_dem_crop.py` generalizes Copernicus GLO-30 COG cropping to `LKDEM1` for any UTM zone with optional `--datum-ring-m` to avoid DSM tower/tree spikes at origin.
- **Thành Đồ Bàn Citadel (`maps/worlds/do_ban/do_ban.h/.c`, `assets/worlds/do_ban/`, `assets/maps/do_ban/`)**. Fire-element (Hệ Hỏa) map backed by real Copernicus GLO-30 DEM tile `N13 E109` (UTM 49N, ±7.5 km, median ring datum 240–420 m around Tháp Cánh Tiên `13.9287°N, 109.0754°E`, `EGM2008 = 15.81 m`). A compressed, multi-period reconstruction with a separate fictional Ngọn tháp không bóng for Chapter IV. The Phú Lốc hilltop uses the regional terrain. Run `python3 maps/tests/test_do_ban.py` for geometry, crossings and anchor clearance. Run `bash scripts/capture_do_ban.sh /tmp/do-ban` for fixed cameras.
  - **Cham sanctuary.** [Cánh Tiên](https://dulichquynhon.binhdinh.gov.vn/vi/thapcanhtien) informs the four diminishing tiers, leaf projections and carved sandstone vines. The [restoration account](https://vietnam.diplo.de/vn-vi/%C4%91%E1%BB%A9c-vi%E1%BB%87tnam/aktuelles/170410-canh-tien-turm-1288724) informs the 20 m height including the finial. The [lost vestibule](https://vietnamtourism.vn/index.php/tourism/items/2062/3), steps, relief outlines, enclosing shrine court and ancillary buildings are artistic reconstructions.
  - **Hoàng Đế.** The [excavation report](https://baotanglichsu.vn/VI/Articles/3127/11836/khai-quat-di-tich-thanh-hoang-dje.html) and [site description](https://vietnamtourism.vn/index.php/tourism/items/2064/2) distinguish the earlier Đồ Bàn remains from later building phases. Two moated rings surround a low four-gate court. The [five outer gates](https://baotanglichsuquocgia.vn/vi/Articles/3096/12506/thanh-hoang-dje-kinh-do-vuong-trieu-tay-son.html) include Vệ and Tân Khai in the south. The two stone elephants look east and west. The facing pair, bridge locations, low wall segments and shortened distances serve gameplay. The twin 17 m semicircular baths are 1.6 m deep with laterite lining and pale insets. Their construction date remains open. The stair count and water level are inferred. `ChampaBath.bank` locates the straight lip at grade with the basin extending toward −Z. The terrain cut extends under the lining. Use the finished stair height for feet and water depth.
  - **Crafts.** The Cây Quảng plan in [Các làng gốm cổ truyền Việt Nam, p. 197](https://vanhoathoidai.vn/uploads/images/blog/quyettuan/2025/07/07/sach-gom-vn-ebook-1751873047.pdf#page=199) informs the 14 m kiln, widening from 2.8 m at −Z to 10 m at +Z, with a side loading door and six rear outlets. The vaulted section, roofs and workshop location are inferred. [Gò Sành finds](https://baotanglichsu.vn/vi/Articles/3091/5362/gom-go-sanh-nua-the-ky-tim-kiem.html) inform brown jars and celadon bowls. The loom uses diamonds drawn from [living Cham weaving](https://baotanglamdong.com.vn/research/patterns-on-brocade-of-cham-people-in-lam-dong-province) as a visual analogy.
- **Southern River-Port & Vauban Citadel Toolkit (`maps/toolkit/map_port_kit.h/.c`)**. Map-agnostic toolkit built on `VillageBake_*` for riverine ports, Vauban laterite-and-granite gatehouses, trading junks, boatbuilding slipways, arcade shophouses, southern communal theater stages, nipa palms, and coastal shrines. API & JSON zone kinds: `PortKit_SetContext`, `PortKit_DrawVaubanGate` (`"vauban_gate"`), `PortKit_DrawRiverJunk` (`"river_junk"`), `PortKit_DrawShipyardSlipway` (`"shipyard_slipway"`), `PortKit_DrawShophouseRow` (`"shophouse_row"`), `PortKit_DrawHatBoiStage` (`"hat_boi_stage"`), `PortKit_DrawNipaPalmClump` (`"nipa_palm"`), and `PortKit_DrawWaterShrine` (`"water_shrine"`).
- **Thành Gia Định Citadel (`maps/worlds/gia_dinh/gia_dinh.h/.c`, `assets/worlds/gia_dinh/`, `assets/maps/gia_dinh/`)**. Water-element (Hệ Thủy) map backed by real Copernicus GLO-30 DEM tile `N10 E106` (UTM 48N, ±7.5 km, median ring datum 600–1800 m around `10.7852°N, 106.7028°E`, `EGM2008 = 8.83 m`). Models the octagonal 1790 `Thành Bát Quái` Vauban Biên Hòa laterite-and-granite citadel + moat, `Sông Sài Gòn`, `Rạch Thị Nghè`, `Rạch Bến Nghé` (plus footbridge), `Chợ Bến Nghé` arcade shophouses & moored junks, `Thủy Xưởng / Ba Son` slipways, and respectful `Đình làng hát bội` & river shrine (`miếu bến sông`, Ch.III *Giang Hải Phù Sinh*). Guard: `maps/tests/test_gia_dinh.py`.
- **Dry-Stone Megalithic Citadel & Quarry Toolkit (`maps/toolkit/map_megalith_kit.h/.c`)**. Map-agnostic toolkit built on `VillageBake_*` for unbonded coursed limestone ashlar walls (`MegalithKit_DrawStoneWallSpan`), single/triple pomelo-segment (*múi bưởi*) voussoir stone arch gates (`"megalith_gate"`), headless 7-curve limestone dragon balustrades (`"dragon_stair"`), quarry blocks with optional wooden log rollers (`"quarry_block"`), timber A-frame lifting gantries (`"stone_gantry"`), multi-tiered open-air ceremonial altars (`"tiered_altar"`), modest stone-slab memorial shrines (`"memorial_shrine"`), and deep square stepped purification wells (`"stepped_well"`). `maps/pipeline/bake_dem_crop.py` now supports `--url` HTTP Range streaming for zero-temp-disk COG window bakes.
- **Thành nhà Hồ Citadel (`maps/worlds/ho_citadel/ho_citadel.h/.c`, `assets/worlds/ho_citadel/`, `assets/maps/ho_citadel/`)**. Earth-element (Hệ Thổ) UNESCO heritage map backed by real Copernicus GLO-30 DEM tile `N20 E105` (UTM 48N, ±7.5 km, karst peaks up to `+220.8 m`, median ring datum 300–650 m around `20.078056°N, 105.604722°E`, `EGM2008 = 12.04 m`). Models the unbonded green-limestone *Tây Đô* citadel (`±110 m` square + outer moat + 4 causeways), triple-arch `Cửa Nam` and single-arch `Cửa Đông / Bắc / Tây`, `Đôi rồng đá mất đầu`, `Công trường An Tôn`, quiet `Đền nàng Bình Khương`, `Đàn tế Nam Giao` + `Giếng Vua` (carved well pit), `Sông Bưởi` valley hint, and clearly separated NW fictional limestone story vault (Ch.V *Sơn Hà Vô Danh*). Guard: `maps/tests/test_ho_citadel.py`.
- **Timber framing**. Pass `ImperialKit_DrawTimberFrame` an `ImperialFrameSpec` with 1–64 bay widths in metres, 2–12 transverse rows, depth, column height and radius. Widths are center-to-center distances. The origin is floor center, local +Z faces the entrance, and +90° yaw faces east. The optional door line sits 1.25 m behind the front posts. Supply a separate plinth, roof and colliders. Zone foliage exclusions follow yaw and include the front apron of houses and shrines.
- **Through caves**. Define a `MapKarst` from `maps/toolkit/map_karst.h` with a floor centre, a unit XZ axis from entry to exit and positive length, height and ridge radius in metres. Leave a flat floor under the tunnel and at the thresholds. Use `MapKarst_Point` for local placement and `MapKarst_WallPoint` for details below 2.24 m. An inset moves a detail into the passage. Use `MapKarst_Draw` in the village bake and shadow passes, with `proxy=true` for a distant silhouette. `MapKarst_Resolve` handles lateral walking clearance, leaving ground height to the caller. `MapKarst_Outcrop` emits weathered stone using a bottom centre, full dimensions and a shape phase. Regenerate the shared albedo with `python3 maps/pipeline/generate_karst.py` (NumPy).
- **Long Quang evidence**. [VnExpress](https://vnexpress.net/hang-mat-rong-ben-bo-song-ma-4545801.html) and [Tiền Phong](https://tienphong.vn/hang-mat-rong-trong-long-thanh-pho-thanh-hoa-post1734253.tpo) describe a roughly 30 m passage, at most about 5 m wide, over 10 m high, with a wooded approach and southwest and northeast openings. The [Hàm Rồng landscape description](https://nbca.gov.vn/khu-bao-ve-canh-quan-ham-rong-thanh-hoa/) informs the view across Sông Mã toward Núi Ngọc. The short byline 天南洞主 follows [catalogue entry 297](https://thuvienlamdong.org.vn/Files/Books/164270.pdf#page=185). Its lettering and location are artistic choices. The game omits the full poems.
- **Reconstruction limits**. `NUI_MAT_RONG` uses the reported dimensions. The 1.84 m constriction, wall profiles, 92 treads, river width, bank elevations, vegetation and skyline are inferred for the period setting. `LAM_KINH` keeps a separate 16 m passage on the story axis so that the hollows and Am Đá remain reachable at their existing coordinates. This zone shapes the terrain after the village and regional heights blend. Check geometry and route clearance with `python3 maps/tests/test_mat_rong.py`. Capture both maps with `bash scripts/capture_mat_rong.sh /tmp/mat-rong` or append camera names to select views.
- **Lam Kinh layout references**. The palace uses the [National Museum of History's excavated bay spacings](https://baotanglichsu.vn/vi/Articles/3096/5769/ket-qua-khai-quat-chinh-djien-lam-kinh.html) for two nine-bay cross halls joined by five bays. The [side hall excavations](https://baotanglichsuquocgia.vn/vi/Articles/3127/61924/ket-qua-khai-quat-di-tich-ta-vu-va-huu-vu-lam-kinh-thanh-hoa.html) inform the 47 × 10 m galleries and their ten bays plus two end bays. The three gate bays, 58.5 × 60.5 m court and raised 38 × 46 m palace platform follow [Quân khu 4's site description](https://baoqk4.mod.gov.vn/phong-su-anh/ve-lam-kinh-nghe-ke-chuyen-dat-sinh-vuong.html). The [Department of Cultural Heritage archaeological review, §§2.1–2.4](https://dsvh.gov.vn/Upload/files/Tap%20chi%20DSVH/So%2010/1005_Khu%20di%20tich%20Lam%20Kinh%20qua%20ket%20qua%20nghien%20cuu%20khao%20co%20hoc.pdf#page=3) documents multiple phases, shrine foundation ranges, four post rows, diagonal paving and uncertain wall heights.
- **Inferred reconstruction**. The game favors the later Lê Trung hưng footprint. Its 13.6 × 10.6 m representative shrines, fitted arc, roof elevations, finishes, ornaments, drains, ceremonial strip, planting and enclosure heights are artistic choices. The story scaffolding and existing world anchors remain. The three gate lanes are open, while palace stairs and raised halls remain exterior scenery. Run `python3 maps/tests/test_lam_kinh_route.py` and `bash scripts/capture_bai_dau.sh /tmp/lam-kinh royal_plan ngo_mon palace palace_steps thai_mieu gate_dusk` to inspect layout and access.
- **Regional surrounding terrain & multi-patch insets (`map_props_region.inl`)**: `MapRegionTerrain` + `MapProp_LoadRegionElevation`, `MapProp_SampleRegionHeight`, `MapProp_SampleRegionSurface`, `MapProp_BuildRegionTiles`, `MapProp_DrawRegionTiles`, `MapProp_BakeRegionMacroMap` (bakes RGBA8 Sobel normal XZ, DEM heightmap horizon self-shadowing, and distant canopy carpet), `MapProp_UpdateRegionHorizonShadow` (re-bakes channel B on sun angle change), `MapProp_UnloadRegionTerrain`; plus `MapRegionPatch` (`MapProp_InitRegionPatch`, `MapProp_BuildRegionPatchMesh`, `MapProp_DrawRegionPatch`, `MapProp_PointInsideRegionPatch`, `MapProp_SampleRegionPatchSurface`, `MapProp_SnapRegionPatchBorderHeight`, `MapProp_UnloadRegionPatchHighRes`, `MapProp_UnloadRegionPatch`) for 0-crack high-res terrain insets + 30 m distant proxies stitched onto DEM grid lines.
- **Open-world zone streaming & shadow recentering (`maps/toolkit/map_world_stream.h/.c`)**: `MapWorldStream`, `MapWorldZoneDesc`, `MapWorldZoneVTable`, `MapWorldStream_Init`, `MapWorldStream_RegisterZone`, `MapWorldStream_UpdateStreaming` (hysteresis load/unload + per-frame budget), `MapWorldStream_ShapeHeight`, `MapWorldStream_GetWaterInfo`, `MapWorldStream_IsInsideAnyPatch`, `MapWorldStream_SamplePatchSurface`, `MapWorldStream_Update`, `MapWorldStream_PrepareFrame`, `MapWorldStream_DrawTerrainPatches`, `MapWorldStream_DrawOpaque`, `MapWorldStream_DrawTransparent`, `MapWorldStream_DrawCasters`, `MapWorldStream_ResolveCollision`, `MapWorldStream_UpdateStaticShadow`, `MapWorldStream_Unload`. Guard: `maps/tests/test_world_stream.py`.
- **Layered Patch VFS & Data-Driven Zones (`maps/toolkit/map_patch_vfs.h/.c`, `maps/toolkit/map_zone_data.h/.c`)**: `MapPatchVFS` mounts `baseDir` + sorted post-release `patch_NNN/` subdirectories (with optional env override such as `WUXING_LAM_KINH_PATCH_DIR`); `MapWorldManifest_LoadFromVFS` merges `world_manifest.json` + `world_manifest.add.json` across layers; `MapZoneData_LoadFromVFS` merges `zones/<id>.zone.json` + `zones/<id>.patch.json` (upsert/remove by stable string ID for anchors, height stamps, `VillageKit`/`ImperialKit` props, colliders, and water); `MapDataZone_Register` spawns pure data-driven expansion zones directly into `MapWorldStream` with zero C recompile. Guard: `maps/tests/test_patch_vfs.py`.
- **Bridge decks and road breaks**. `MapBridge_Foot` takes two bank positions, width and rise. `MapBridge_Arched` takes the same arguments as `ImperialKit_DrawArchedBridge`. `VillageKit_DrawBridgeDeck` and `MapBridge_Sample` share eight linear spans. Use `MapZoneData_SampleBridge` before the terrain and water queries. Supply a bare terrain callback for grounded endpoints and river depth. The map returns the deck as dry ground. In `MapProp_CreateRoadRibbon`, adjacent legs share a join only when their endpoints are less than 1 mm apart. Leave a gap at each bridge. Guarded by `maps/tests/test_lam_kinh_route.py`.
- **Authoring a Lam Kinh stop**. Add an entry with an empty `builder` in `assets/worlds/lam_kinh/world_manifest.json` and a zone file like `zones/quan_tra.zone.json`. Use unique IDs within each zone. Fit patch edges to the 30 m elevation grid and keep patches disjoint. The three stops use 2.5 m terrain spacing and enter/exit distances of 340/440 m from the zone bounds. Grounded props sample terrain unless given an explicit Y. Collider `rx` and `rz` are half extents and `top` is an absolute elevation. For `footbridge`, set `x,z,x2,z2` to the two banks and `w,h` to width and rise. For `arched_bridge`, set `x,z` to the centre, `w,d,h` to length, width and rise, and `y` to water level plus 1.2 m. `LamKinh_FindAnchorById` resolves the merged data. `BaiDau_GetAnchor` uses the same lookup with compiled fallback coordinates. The new stop IDs are `LAM_KINH_QUAN_TRA`, `LAM_KINH_DINH_NGHI` and `LAM_KINH_CHO_DUONG`.
- **World-Space Sliding Foliage Grid (`maps/toolkit/map_foliage_grid.h/.c`)**: `MapFoliageGrid` (`MapFoliageGrid_Init`, `MapFoliageGrid_Update`, `MapFoliageGrid_Draw`, `MapFoliageGrid_DrawShadowCasters`, `MapFoliageGrid_Unload`) maintains a fixed O(1) LRU ring of world-aligned deterministic `32 m` meadow cells around the player with time-sliced building, hysteresis eviction, and zone exclusion callbacks (`MapWorldStream_IsFoliageExcluded` + `MapZoneData_IsFoliageExcluded`). `MapFoliageGridConfig.buildBudgetMs` (>0) bounds total sampling CPU per `Update` call by slicing candidate sampling per row — an unfinished cell resumes on later calls and is cancelled if focus moves it out of the ring; `maxBuildsPerFrame` still caps completed cells and <=0 remains the unlimited warm-up. Lam Kinh uses a 1.5 ms budget with a completions cap of 8. Guard: `maps/tests/test_foliage_grid.py` (legacy + budgeted scenarios).
- **Multi-phase lighting, story-time & local mist controller (`map_props_lighting.inl`)**: `MapLightingPhase`, `MapLightingController`, `MapLighting_Init`, `MapLighting_SetPhase`, `MapLighting_Update`, `MapLighting_Apply`, `MapLighting_GetSurfaceState`, `MapLighting_RestoreDefaults`; plus `MapMistSystem` (`MapMist_Init`, `MapMist_AddVolume`, `MapMist_ApplyLightingPhase`, `MapMist_DrawBillboardFallback`, `MapMist_Unload`) for wind-advected phase-responsive river/valley fog banks with billboard haze fallback.
- **Unified water presets, sliding 2D SWE wave heightfield & roadside grass (`map_props_water.inl`, `map_props_flora.inl`, `water_surface.vs/.fs`)**: `MapProp_DefaultOceanWaterConfig`, `MapProp_DefaultRiverWaterConfig`, `MapProp_DefaultPondWaterConfig`, `MapProp_DefaultPaddyWaterConfig` (`MapWaterConfig` presets for the single unified transparent `MapWaterSurface` renderer), `MapProp_WrapDepthWaterModel` (wraps depth-encoded river/moat meshes), `MapProp_UpdateGlobalWaterSWE` / `MapProp_ScheduleWaterImpulse` / `MapProp_ClearWaterImpulses` and high-level `MapManager_AddWaterImpulse` / `MapManager_AddWaterImpact` (5-pulse Worthington cavity/rim/rebound sequence) / `MapManager_AddWaterSlashWake` (progressive straight/curved trench + rebound) / `MapManager_AddWaterWake` (3-point physical wake) — backed by a global player-centered sliding 128×128 (`24 m × 24 m`, `18.75 cm` texels) 2D SWE wave heightfield with Neumann shoreline wave reflection, Mexican-hat volume-conserving wavelets, semi-Lagrangian advected breaking foam, 3D vertex elevation displacement (`water_surface.vs`), physical slope normals, trough/crest shading, steep-wave-lip Fresnel, and cellular clumped foam (`water_surface.fs`) across every water body on all 11 maps — and `MapProp_GenerateRoadsideGrass` (organic multi-lane tuft scattering along `MapSurfacePathSegment[]` with slope/water/exclusion filtering).
- **Landmark trees (`map_props_trees.inl`)** use `MapProp_BakeLandmarkTreeLods(Vector3 ground, MapLandmarkTreeConfig cfg)` with `MAP_LANDMARK_TREE_BANYAN` or `MAP_LANDMARK_TREE_GUAVA` (`MAP_LANDMARK_TREE_FRUIT` remains an alias). Set the seed, scale, optional palette and terrain callback before baking. Both indexed levels share the same leaf anchors. Use the union `bounds` for camera and light culling.
  - Set `cfg.barkStyle` to `MAP_BARK_FURROWED`, `MAP_BARK_PLATED`, `MAP_BARK_PEELING`, `MAP_BARK_BANDED`, `MAP_BARK_MOSSY` or `MAP_BARK_BAMBOO`. The default `MAP_BARK_AUTO` selects peeling bark for fruit trees and a seeded style for banyans. An opaque `cfg.barkColor` overrides the base tint at both detail levels. The fine pattern fades with projected size.
  - For instancing, set `MapTreePlacement.archetype` to `MAP_TREE_BANYAN`, `MAP_TREE_GUAVA` or `MAP_TREE_BAMBOO` and call `MapProp_CreateTreeSystem`. Banyan and guava reuse the standalone skeleton generator with local ground at Y=0, three LODs and atlas leaves. Choose the standalone baker for individual terrain contacts on slopes. `MapFlora_AppendBambooGrove(out, capacity, centerXZ, seed, sampleGround)` returns the number of accepted placements, up to three.
  - Trunks, branches, twigs, buttresses and aerial roots share one species material. Valley trees select a stable style from the phase byte. Negative U encodes the style in eight-unit bands and one to six whole turns around the spline. V advances one repeat per 1.6 m. Keep `Tree_SweepBranchSpline`, `tree_instanced.vs` and `tree_bark.glsl` synchronized.
  - `python3 scripts/generate_tree_bark_material.py` (NumPy) rebuilds `assets/textures/tree_bark_material.png`. Its six 256px tiles follow enum order with 16px wrapped borders. RG encodes tangent normal XY, B roughness and A tonal variation. The resource manager owns the trilinear texture. Forest rendering binds raw unit 7 and landmark rendering uses the diffuse override. Depth passes skip the material.
  - Call `MapProp_PrepareLandmarkTree(&tree, camera)` before drawing either pass. The projected leaf size selects detail with hysteresis. Static shadows always use the detailed mesh.
  - Load `MapSurface_LoadShader("#define MAP_SURFACE_TREE 1\n", false)` once. Between `MapSurface_Begin` and `EndShaderMode`, call `MapProp_DrawLandmarkTree(&tree, tint, receiver.shader, (Shader){0}, false)`. For shadow capture pass `WHITE, (Shader){0}, depth, staticPass` after the tree pointer. Drawing enables two-sided leaves and restores backface culling.
  - Release both levels with `MapProp_UnloadLandmarkTree(&tree)`. The single-model `MapProp_BakeLandmarkTree(ground, cfg)` returns the detailed mesh for callers managing two-sided rendering and `UnloadModel` themselves.
  - `bash scripts/capture_bai_dau.sh /tmp/bai-dau-trees trees` captures the courtyard and river banyans and the guava. Use `tree_materials` for the fork, mapped normals, roughness, bamboo and forest views. Use `bark_styles` to compare five woody finishes on the same trunk and `tree_benchmark` for three visible courtyard runs.
- **Generic solid colliders (`map_props_cull.inl`)**: `MapSolidColliderSet`, `MapProp_AddSolidCollider`, `MapProp_ResolveSolidCollisions` (circle + OBB).

```c
// --- Ground plane ---
typedef struct {
    Model model;
    Vector3 drawOffset;
    MapGroundLookup lookup;
    bool ready;
    const MapEcology *ecology;
    Vector2 tiling;
    Texture2D reliefTexture;
    Texture2D debrisTexture;
    MapIslandBoundary boundary;
} MapGroundSurface;

MapGroundSurface MapProp_CreateGround(float width, float depth, float tileSize,
                                       const char *splatMapPath,
                                       const char *grassTexPath,
                                       const char *pathTexPath);
MapGroundSurface MapProp_CreateGroundHeightmap(const char *heightmapPath, float width, float depth,
                                                float cliffDepth, float tileSize,
                                                const char *splatMapPath,
                                                const char *grassTexPath,
                                                const char *pathTexPath);
MapGroundSurface MapProp_CreateGroundHeightfield16(const char *heightmapPath, float width, float depth,
                                                  float totalHeight, float cliffDepth, float tileSize,
                                                  const char *splatMapPath, const char *grassTexPath,
                                                  const char *pathTexPath);
MapGroundSurface MapProp_CreateGroundHeightmapEx(const char *heightmapPath, float width, float depth,
                                                 float totalHeight, float cliffDepth, float tileSize,
                                                 const char *splatMapPath,
                                                 const char *grassTexPath,
                                                 const char *pathTexPath);
void MapProp_DrawGround(const MapGroundSurface *ground, Vector3 worldCenter);
void MapProp_DrawGroundShadowCaster(MapGroundSurface *ground, Vector3 worldCenter, Shader depthShader);
void MapProp_SetGroundTint(MapGroundSurface *ground, Color tint);
void MapProp_SetGroundEcology(MapGroundSurface *ground, const MapEcology *ecology);
void MapProp_SetGroundSurfaceMaps(MapGroundSurface *ground, const char *grassMaterialPath, const char *soilMaterialPath);
void MapProp_SetGroundReliefMap(MapGroundSurface *ground, const char *reliefPath);
void MapProp_SetGroundDebrisMap(MapGroundSurface *ground, const char *debrisMapPath);
void MapProp_SetGroundHabitat(MapGroundSurface *ground, const Vector4 *pathSegments, int segmentCount, Vector4 lakeParams);
void MapProp_UnloadGround(MapGroundSurface *ground);
float MapProp_SampleGroundHeight(const MapGroundSurface *ground, Vector3 worldCenter, float x, float z);
bool MapProp_SampleGroundSurface(const MapGroundSurface *ground, Vector3 worldCenter,
                                 float x, float z, Vector3 *outPosition, Vector3 *outNormal);

// --- Flat strip (stone path, walkway, bridge) ---
typedef struct { Model model; Vector2 tiling; bool useSurfaceMaps; bool ready; } MapStripSurface;

MapStripSurface MapProp_CreateStrip(float length, float width, float tileSize,
                                     const char *diffusePath,
                                     const char *normalPath,
                                     const char *roughnessPath);
void MapProp_DrawStrip(const MapStripSurface *strip, Vector3 worldCenter, float yOffset);
void MapProp_DrawStripEx(const MapStripSurface *strip, Vector3 worldCenter, float yOffset,
                         float rotationDeg, Vector3 scale);
void MapProp_UnloadStrip(MapStripSurface *strip);

// --- Unified Rock & Crag System (Boulders, Mountain Crags, Stepping Stones) ---
typedef enum {
    MAP_ROCK_BOULDER = 0,     // Weathered rounded boulder
    MAP_ROCK_CRAG,            // Jagged karst/granite mountain crag/spire with stepped cleavage
    MAP_ROCK_RIVER_STONE,     // Smooth, flattened water-polished riverbed/shoreline stone
    MAP_ROCK_GRANITE, MAP_ROCK_BASALT, MAP_ROCK_SANDSTONE, MAP_ROCK_LIMESTONE,
    MAP_ROCK_OBSIDIAN, MAP_ROCK_SLATE, MAP_ROCK_SCREE,
    MAP_ROCK_ARCHETYPE_COUNT
} MapRockArchetype;

typedef struct {
    Vector3 position;
    float radiusScale, heightScale, rotationDeg;
    MapRockArchetype archetype;
} MapRockItem;

// MapRockSystem owns placement storage and its archetype/variant meshes.

MapRockSystem MapProp_CreateRockSystem(const char *diffusePath, const char *normalPath,
                                       const char *roughnessPath, int capacity);
bool MapProp_AddRockItem(MapRockSystem *sys, Vector3 pos, float rScale, float hScale,
                         float rotDeg, MapRockArchetype archetype);
bool MapProp_AddGroundedRock(MapRockSystem *sys, Vector3 pos, float radius, float height,
                             float rotationDeg, MapRockArchetype type,
                             float (*sampleGroundY)(float, float, void *), void *ctx);
int MapProp_AddGroundedRockCluster(MapRockSystem *sys, MapRockItem anchor, int count,
                                   float clusterRadius, unsigned int seed,
                                   float (*sampleGroundY)(float, float, void *),
                                   bool (*allowSite)(float, float, float, void *), void *ctx);
int MapProp_AddRockCluster(MapRockSystem *sys, Vector3 center, MapRockArchetype archetype,
                           int count, float clusterRadius, float baseScale, unsigned int seed);
void MapProp_DrawRockSystem(const MapRockSystem *sys, bool drawShadows);
void MapProp_DrawRockSystemShadowCasters(MapRockSystem *sys, Shader depthShader);
void MapProp_UnloadRockSystem(MapRockSystem *sys);

// Draw inside the active 3D camera scope. The system prepares lighting on
// the first visible rock, frustum-culls scaled mesh bounds, and chooses
// the matching 320-triangle variant for small projected silhouettes.
// Shadow casting and collision use the full-detail variant.

// Legacy individual rock set (boulders only)
typedef struct {
    Model model;
    bool ready;
    Vector3 boundsCenter;   // model-space bounding sphere of the generated mesh,
    float boundsRadius;     // baked once at creation; used for frustum culling
    float localRadiusXZ, localMinY, localMaxY;
} MapRockSet;
typedef struct { Vector3 position; float radiusScale, heightScale, rotationDeg; } MapRockPlacement;
MapRockSet MapProp_CreateRocks(const char *diffusePath, const char *normalPath, const char *roughnessPath);
MapRockSet MapProp_CreateMountainCrags(const char *diffusePath, const char *normalPath, const char *roughnessPath);
MapRockSet MapProp_CreateRiverStones(const char *diffusePath, const char *normalPath, const char *roughnessPath);
void MapProp_DrawRocks(const MapRockSet *rocks, const MapRockPlacement *placements, int count, bool drawShadow);
void MapProp_DrawRockShadowCasters(MapRockSet *rocks, const MapRockPlacement *placements, int count, Shader depthShader);
void MapProp_UnloadRocks(MapRockSet *rocks);
int MapProp_GenerateMountainRing(MapRockPlacement *outPlacements, int maxCount,
                                 float mapWidth, float mapDepth,
                                 float minRadiusScale, float maxRadiusScale,
                                 float minHeightScale, float maxHeightScale,
                                 unsigned int seed);

// --- Sea of clouds (abyss beneath the floating island) ---
typedef struct {
    Vector4 rect;
    float cornerRadius, mistWidth, cloudLift, cloudBankWidth, groundInset;
} MapIslandBoundary;

typedef struct {
    Model model; bool ready; Vector2 tiling, size;
    MapIslandBoundary boundary; Model mistModel; bool mistReady; Texture2D mistTexture;
} MapCloudSea;

MapCloudSea MapProp_CreateCloudSea(float width, float depth, float tileSize);
void MapProp_DrawCloudSea(const MapCloudSea *cloud, Vector3 worldCenter, float yOffset);
void MapProp_DrawIslandMist(const MapCloudSea *cloud, Vector3 worldCenter);
typedef struct { const Vector3 *points; int count; } MapBoundaryContour;
typedef struct { float innerWidth, outerWidth, heightOffset, outerDrop, opacity; } MapBoundaryMistStyle;
bool MapProp_SetCloudSeaBoundaryContours(MapCloudSea *cloud,
    const MapBoundaryContour *contours, int count, const MapBoundaryMistStyle *style);
bool MapProp_SetCloudSeaGroundBoundary(MapCloudSea *cloud,
    const MapGroundSurface *ground, float contourHeight, const MapBoundaryMistStyle *style);
void MapProp_UnloadCloudSea(MapCloudSea *cloud);

// Opt-in far-depth sky (with optional Vulkan compute panorama cache via MapProp_PrepareSkyDome)
typedef struct { Model model; Shader shader; int sunLoc, skyLoc, hazeLoc, colorLoc; bool ready; int nightLoc, moonLoc; float nightFloor, moonOcclusion; int cumulusLoc; float cumulus; /* + cached uniform locs & 1024x512 RGBA16F baked panorama */ } MapSkyDome;
MapSkyDome MapProp_CreateSkyDome(void);
void MapProp_PrepareSkyDome(MapSkyDome *sky);
void MapProp_DrawSkyDome(const MapSkyDome *sky);
void MapProp_UnloadSkyDome(MapSkyDome *sky);
```

* `MapProp_CreateGround` (`map_props_ground.inl`): `tileSize` = world meters per repeat of `grassTexPath`/`pathTexPath`. Drawn with a dedicated shader, `maps/toolkit/shaders/ground_splat.fs`: reads the red channel of `splatMapPath` as a mask (white = grass, black = dirt), blends `grassTexPath`/`pathTexPath` per that mask, plus `grassDepth` so the grass/dirt edge blends more naturally. **Check the log when adding a new map** — this is a file that gets hand-edited often; a small GLSL syntax slip (e.g. a stray character before `#version`) makes the shader fail to compile and raylib silently falls back to the default shader (`WARNING: SHADER: ... Failed to compile fragment shader code` in the log) — the ground still renders (no crash) but looks completely wrong vs. intent, with no other indication besides the log.
* `MapProp_CreateGroundHeightmap` (`map_props_ground.inl`): same shader/textures as `MapProp_CreateGround`, only the mesh source differs — uses `GenMeshHeightmap` instead of `GenMeshPlane`, giving a ground that dips into a cliff at the edges instead of staying flat. `heightmapPath` is a grayscale image: **white = flat walkable plateau** (kept at local Y=0, matching the whole project's "ground is Y=0" convention), **black = cliff edge** (sinks down by `cliffDepth` meters). Generate the heightmap image with `python3 scripts/generate_island_heightmap.py <out.png> <size> <seed>` — the default 80x80 Verdant bake includes warped meadow swales up to about 0.82 m deep, a 1.15 m lake basin, and a thin cliff border. `maps/worlds/verdant_path/verdant_path.c` selects the -1.25 m contour below interior relief for perimeter mist; grass roots sample the generated mesh. Its normalization range must match the runtime `CLIFF_DEPTH` (8 m). Don't tune `plateau_edge`/`falloff_width` in the script too low — the goal is a flat map interior with only the border as a cliff. **`cliffDepth` must be smaller (less negative) than the `yOffset` passed to `MapProp_DrawCloudSea`** — otherwise the cliff face will poke through the cloud plane below it. **Implementation note:** `GenMeshHeightmap` returns a mesh spanning local `[0,width]x[0,depth]`, it does NOT auto-center like `GenMeshPlane` — centering is done via `MapGroundSurface.drawOffset` (added to `worldCenter` at `DrawModel` time inside `MapProp_DrawGround`), **not by directly editing `mesh.vertices` after creation** — that approach was tried and only rendered 1/4 of the mesh correctly (root cause unclear, not worth chasing further — offset-at-draw-time is the safe workaround).
* `MapProp_CreateStrip` (`map_props_strip.inl`): drawn with `maps/toolkit/shaders/path_blend.fs` — texture repeats by per-surface `tiling`, world-space noise breaks up the geometric edge using opaque cutout, and edge wear blends the road into vegetation. Passing both `normalPath` and `roughnessPath` enables tangent-space normal lighting and restrained roughness-driven specular response; passing `NULL` for both selects the cheaper diffuse-only path.
* `MapProp_CreateRocks` (`map_props_rocks.inl`): pass `NULL` for `normalPath`+`roughnessPath` to use a simple flat texture (no shader); pass all 3 texture paths to use the `prop_lit` material (normal map + roughness, real lighting response).
* `MapProp_DrawRocks`'s `drawShadow`: **set `false` for the border/cliff rock ring** — dozens of `Environment_DrawSmartShadow` calls stacked/overlapping is real alpha overdraw (measured, not theoretical, as the cause of an FPS drop), and shadows at the map's edge are meaningless anyway. Only set `true` for a small number of decorative scattered rocks where the shadow is clearly visible.
* `MapProp_GenerateMountainRing` remains a deterministic placement helper. It is not used for the floating-plain boundary; keep ordinary biome rocks inside the playable map.
* `MapProp_CreateCloudSea` (`map_props_cloud.inl`): cloud density is now sourced from a **texture**, `assets/textures/cloud_noise.png` (grayscale, tileable, generated with `python3 scripts/generate_cloud_noise.py`) — NOT computed via per-pixel FBM/`sin()` like the first version. Changed because this plane usually covers a very large screen area (fill-rate bound); 2-layer multi-octave FBM costs dozens of `sin()` calls per pixel and was measured (not theorized) to cause real FPS drops on weaker machines — 1-2 texture reads are much cheaper. Drawn with `maps/toolkit/shaders/cloud_sea.fs` — uses `discard` for low-density areas instead of alpha-blending, since `maps/CLAUDE.md` forbids alpha < 255 in the main scene (breaks particles). `width`/`depth` should be much larger than the map so it reads as an endless sea of clouds, not an obviously cut-off card. Only visible when standing near the cliff edge (`MapProp_CreateGroundHeightmap`) looking down through gaps between the border rocks — standing in the middle of the plateau, the ground itself blocks the view, matching real terrain.
* Calling convention: `Create*` is called exactly once in `Init{Prefix}Map`, `Draw*` is called every frame in `Draw{Prefix}Map`, `Unload*` is called in `Unload{Prefix}Map` if the map declares an Unload function. `MapProp_GenerateMountainRing` is the exception — it doesn't load any resource, it only fills an array with numbers, so it can be called anywhere inside `Init`, even with no corresponding `Unload`.
* `MapProp_DrawRockSystem()` uploads its own lighting. For a lit legacy `MapRockSet`, call `PropLit_UpdateLighting()` before `MapProp_DrawRocks()`.

### Generalized Flora, Debris, and Ground Systems (`map_props_flora.inl`, `map_props_debris.inl`, `map_props_ground.inl`)

1. **MapFloraSystem** (Meadow + Reeds + 3D Procedural Wildflowers + 3D Cỏ Lau Pampas Plumes):
   - Integrates valley grass meadows (smooth 4-segment Bézier curves, zero stick grass), shoreline reeds (`hasReedPlumes = false` to eliminate white cards), wildflower colonies, and GPU-instanced 3D Cỏ Lau (pampas grass plumes) into one unified system.
   - `MapFlora_CreateIsland(MapIslandFloraConfig)` builds shrubs, grass, bank reeds and flowers on DEM terrain. Supply the local habitat, growth form, palette, slopes and water limits. Ninh Thuận supplies an oasis shelter callback. The adapter releases placement scratch after creation. Use the normal flora prepare, draw and unload functions on its result.
   - `MapFloraStyle.wildflowers` adds deterministic colonies to accepted grass roots. Use a nonzero seed, four species slots (repeat a species for extra weight), and an optional exclusion callback. A zero seed keeps only authored beds. `map_props_wildflowers.inl` groups new flowers into 14 m tiles with up to 128 blooms per group. The original placement and cluster arrays remain caller-owned.
   - Bãi Dâu uses a custom ground sampler and Sông Quao keeps its authored tall meadow and flower beds. Both use the same placement and flower builder as the four DEM adapters. Run `bash scripts/capture_bai_dau.sh /tmp/meadow-review river stream meadows meadows_world` to capture the village and five other landscapes at fixed camera offsets in both scale modes for the DEMs.
   - `MapFlora_GenerateMeadowPlacements` accepts either a heightfield or a `sampleGround(x, z, &point)` callback. The callback returns true with a finite world Y for plantable terrain. Rejection happens before budget selection. The density function also receives nearby samples for shorter shoots around exclusions. Keep it deterministic and free of side effects.
   - Pass the loaded `MapEcology` in `MapFloraStyle.groundEcology` during creation. The toolkit stamps accepted tuft positions into blue of the repacked distance texture and releases the staging image. Road and shore remain in RG. Call `MapEcology_Unload` even after partial initialization. The resource manager owns the asset-backed habitat texture.
   - Custom terrain calls `MapProp_BakeMeadowCoverage(pixels, width, height, bounds, grass, count)` with blue initially zero and bounds in world X, Z, width, depth. `MeadowGround` in `meadow_palette.glsl` transfers live canopy chroma at the original soil luminance. Snow, sand, volcanic and mineral surfaces keep their albedo. Plant geometry casts the shadows. The visible and shadow passes share `meadow_bend.glsl` and `flower_geometry.glsl`.
   - `MapFlora_GenerateFlowerPlacements`: Generates colony-clustered 3D wildflower placements along landscape flow using 3 organic epicenters per cluster, Poisson-disc spacing, and 9 Xianxia botanical palettes:
     - 0: Ivory Daisy (Bạch Cúc)
     - 1: Golden Buttercup (Hoàng Anh)
     - 2: Vermilion Poppy (Chu Sa Hồng)
     - 3: Sapphire Cornflower (Lam Điệp)
     - 4: Peach Blossom Rose (Đào Hoa)
     - 5: Orchid Cosmos (Tử Mẫu)
     - 6: Lavender (Huân Y Thảo)
     - 7: Primrose Cream (Ngọc Lan)
     - 8: Silver-White Pampas Plume (Bạch Miên Cỏ Lau)
   - Procedural 3D Petals: Always passes `petalTexturePath = NULL` to `MapProp_CreateFlowerField`, generating 100% procedural 3D geometric petals and pollen domes with two-sided lighting transmission.
   - **3D Cỏ Lau Plumes (`map_props_colau.inl`)**: GPU-instanced Bạch Lau silky plumes (12-vertex, 8-triangle tangent-rolled ribbon per plume, down from 316v/192t; zero-discard tapered shadow caster at 8 tris vs 84 tris). Uses a procedural 4-variant mipmapped RGBA8 feather atlas (256x2048, four 256x512 cells: `R`=barbule luminance, `B`=radial translucency, `A`=tapered feathery spindle alpha, neutral ivory RGB in empty borders) mirrored per seed for 8 silhouettes. Deformation shares `meadow_wave.glsl` (`u_windWaveMap` slot 7) for circular-arc bending and delayed tip lag, strictly gated by live Core Wind. Configurable via `MapFloraStyle` (`enableCoLauPlumes`, `coLauOnReeds`, `coLauPlumeDensity`, `coLauPlumeTint`).
   - Functions: `MapProp_CreateCoLauField`, `MapProp_DrawCoLauField`, `MapProp_DrawCoLauFieldBatch`, `MapProp_DrawCoLauFieldShadowCaster`, `MapProp_DrawCoLauFieldShadowCasterBatch`, `MapProp_UnloadCoLauField`.
   - `MapFlora_EvaluateFlowerUnderstorey`: Smoothly scales grass height down around flower colonies so blooms stand out against an organic meadow underlayer.
   - `MapFlora_EvaluateFlowerSuppression`: Modulates grass density so blossoms have breathing room while connecting organically to the turf.
   - Rock, flower, tree, and shrub point queries share a conservative CSR grid in `map_props_influence.inl`. Cell entries retain source array order. Call `MapFlora_Begin*InfluenceIndex` and `MapFlora_End*InfluenceIndex` around flower, tree, or shrub placement queries on the map initialization thread. The index borrows positions and scales until End. An unavailable index uses the linear query. The rock cache refreshes when the immutable array is replaced or the rock system is reset.
   - `WUXING_SONGQUAO_ECOLOGY=layered` selects Sông Quao's canopy and shrub understorey preview. It resolves trees and shrubs before flowers and meadow, supplements authored shrubs near drip lines, then shapes grass density through the canopy and grass height through both plant layers. `MapFloraMeadowConfig.heightScaleFn` scales height after flower and cliff taper. `MapMeadowStyle.placementSeeds` lets a caller retain each tuft's authoring seed after it compacts placements. The default Sông Quao placement uses the authored layout and seeds. Both modes use the existing signed shore field and terrain eligibility checks.
   - `MapProp_CreateFloraSystem`, `MapProp_UpdateFloraSystem`, `MapProp_DrawFloraSystem`, `MapProp_DrawFloraShadowCasters`, `MapProp_UnloadFloraSystem`.
   - **Biome Small Shrubs & Xerophytic Scrub (`map_props_shrubs.inl`)**: GPU-instanced, 100% opaque (zero alpha-discard) 2-LOD procedural shrubs (`MAP_SHRUB_XERIC_THORN`, `MAP_SHRUB_DESERT_SAGE`, `MAP_SHRUB_ARID_AGAVE`, `MAP_SHRUB_GNARLED_DEADWOOD`, `MAP_SHRUB_LUSH_AZALEA`, `MAP_SHRUB_ALPINE_JUNIPER`) with CPU Frustum + Distance Compaction (`MapProp_PrepareShrubSystem`), Core Wind + `u_interactionMap` parting, waxy silver-sage Fresnel sheen, backlit SSS, root contact AO, and `dryness`/`scorch`/`frost` modulation. Ecological distribution via `MapFlora_GenerateShrubPlacements` (supports `useStratifiedGrid` with O(1) spatial hash and `focalPoints` weighting for Open World) and nurse-plant grass clustering via `MapFlora_EvaluateShrubUnderstorey`. Integrated into `MapFloraStyle` (`shrubPlacements`, `shrubCount`, `shrubDrawDistance`, `grassGrowthForm`).
   - **Procedural 3D Trees & Vitality System (`map_props_trees.inl`)**. The 17 archetypes share an indexed, GPU-instanced, three-LOD pipeline. `TreeSkeleton` builds spline trunks, buttresses and branches. `TreeCanopyLobe` provides crown volume, shell occlusion and senescence. Oak, birch, frost birch, acacia, willow, bamboo and peach place individual organs along curved shoots at every LOD. The shared atlas stores organ silhouettes and albedo alongside the conifer sprigs. Set `MapTreePlacement.dryness` and `scorch` per tree or use `MapProp_SetTreeCondition` and `MapProp_SetTreeState` for system-wide changes. State changes are evaluated on the GPU in both passes.
    - **Open World Focal-Graded Distribution (`MapMeadowDistribution`, `MapFloraMeadowConfig`, `MapFlora_GenerateOpenWorldFlowerClusters`)**: Supports `focalPoints[4]`, `focalCount`, `focalCoreRadius`, `focalOuterRadius`, and `focalOuterFloor` to smoothly grade meadow/shrub density around gameplay hubs without reservoir eviction thinning (`LANDMINES.md` §135), and optional `MapFlora_GenerateOpenWorldFlowerClusters` supports explicit rings for authored beds. The standard islands derive their flowers from accepted grass roots.
   - **Biome Grass Growth Forms (`MapMeadowGrowthForm`) & Desert/Volcanic/Metallic Wildflowers (`MapFlowerSpeciesVariant` 9–12)**: `MAP_MEADOW_GROWTH_XERIC_TUSSOCK` (spiny desert bunchgrass), `MAP_MEADOW_GROWTH_ALPINE_MAT` (prostrate frost-rimmed sedge), `MAP_MEADOW_GROWTH_METALLIC_SEDGE` (mineral lancet blades), plus `MAP_FLOWER_SPECIES_SA_LIEN` (9), `MAP_FLOWER_SPECIES_HOANG_THU` (10), `MAP_FLOWER_SPECIES_HOA_LIEN` (11), and `MAP_FLOWER_SPECIES_KIM_NGAN` (12) using a unified shared flower instance atlas (`u_instanceBaseOffset`).

2. **MapDebrisSystem** (ground masks and physical debris)
   - `MapProp_SetGroundDebrisMap` binds the macro mask on slot 9 (`map_props_ground.inl`). In `ground_splat.fs`, G is scree and B is rock contact. R/A hold litter/moss, laterite/hardpan, volcanic heat/crust, frost/ice or gold/silver according to biome.
   - `MapProp_CreateDebrisSystemEx(items, count, config)` accepts a DEM ground and centre or a `sampleSurface` callback. Set `scaleXZ` for unscaled baked coordinates. The toolkit keeps sizes in metres, seats each optional chip separately, skips misses and steep slopes, and rejects submerged points when `dem` is provided. White and unset colours select the seeded palette. The original `MapProp_CreateDebrisSystem` remains available (`map_props_debris.inl`).
   - `MapProp_DrawDebrisSystem` submits up to 256 original, type-local texture IDs per draw. CPU culling skips woken items, distant centres and spheres wholly outside the camera frustum. The sphere includes mesh stretch, contact offset and active seismic displacement. The contact pass uses the existing 22 m limit. The shader still applies the exact distance test and fade. Keep `DEBRIS_BATCH_SIZE` in sync with the 64 `ivec4` uniforms in `debris_instanced.vs`. Run `python3 maps/tests/test_debris.py` after changing placement, bounds or batching.
   - `debris_instanced.vs` reads two RGBA32F texels per item carrying XYZ/yaw and scale/RGB24/normal XZ. `debris.fs` shades leaf, stone, wood and moss independently of grass.
   - For a desktop interactive bed, call `MapProp_EnableDebrisInteraction(&system)` after storing the system at its final address. Keep it there until `MapProp_UnloadDebrisSystem`. Waking grains leave the resting draw. Android keeps static geometry. Draw with `MapProp_DrawDebrisSystem(&system, camera.position)`. Use `WUXING_MAP_SKIP=debris` at creation to isolate the 3D layer (`map_props_debris.inl`).

3. **Ground Material Distribution Pipeline (`maps/pipeline/dem_pipeline.py`)**:
   - Automated workflow transforming raw DEM geotiffs into:
     - 16-bit heightfields (`_heightfield.png`)
     - Ground material splatmaps (`_ground_material.png`: R=grass, G=soil, B=wet mud, A=rock)
     - Macro debris maps (`_debris_map.png`)
     - Macro RGB ground tint (`_ground_tint.png`)
     - 3D physical debris placement header (`_debris_data.h`)

4. **Generalized Multi-State Grass & Localized Fire Burn Zones (`map_props_nature.inl`, `shaders/grass_blade_state.glsl`)**:
   - Single-blade morphology & anti-flicker architecture:
     - View-assisted ribbon orientation (blends `side.xz` 42% toward `viewRightXZ` so edge-on blades never collapse into sub-pixel flickering lines).
     - Fuller cubic botanical spear profile (`0.80 + 0.38*t - 0.84*t^3`) with a short lancet tip cap (`tipStart = 0.88`) and screen-space minimum ribbon width floor.
     - 3-stop botanical gradient (`rootColor -> Viridian midColor -> Chartreuse tipColor`) with tip apex chroma convergence and mid-arch windowed Kajiya-Kay / wind sheen (`h in [0.14, 0.88]`), eliminating dotted-line tip sparkle.
   - Zero-rebuild physiological & fire state transitions:
     - Preset states (`MapGrassState`):
       - `MAP_GRASS_STATE_LUSH`: Healthy emerald-to-chartreuse chlorophyll grass (fast-path zero shader overhead).
       - `MAP_GRASS_STATE_WITHERED`: Yellowing senescent grass with progressive tip-to-root yellowing and turgor-loss droop.
       - `MAP_GRASS_STATE_DRY`: Desiccated golden-straw grass with dry fibrous sheen and bowed stalks.
       - `MAP_GRASS_STATE_SCORCHED`: Fire-charred carbon/ash stalks shriveled to 42% height with animated glowing orange-red embers along the char front.
     - Runtime API:
       - `MapProp_SetGrassState(MapGrassState state, float emberIntensity)`
       - `MapProp_SetGrassCondition(MapGrassCondition condition)` / `MapProp_GetGrassCondition()`
       - `MapProp_AddGrassBurnZone(Vector3 position, float radius, float scorchStrength)` / `MapProp_ClearGrassBurnZones()`: Stamps up to 8 real-time localized fire burn zones with organic ragged noise perimeters, shriveled carbon stalks inside the core, glowing embers at the fire front, and a heat-dried yellowing halo around the perimeter.

5. **AAA Botanical Morphology & Volumetric Bézier Hierarchy (`map_props_nature.inl`, `shaders/nature_parametric.glsl`, `shaders/nature_surface.glsl`)**:
   - 3-tier progressive cantilever arch hierarchy:
     - Tier 1 (Hero Upright): `1.10x` length, `0.42x` lean factor — proud erect center spire catching high solar highlights.
     - Tier 2 (Mid Billow): `0.88x` length, `0.64x` lean factor — lateral volume billow defining clump silhouette.
     - Tier 3 (Ground Skirt): `0.64x` length, `0.86x` lean factor — sweeping cantilever perimeter draping outward to occlude ground root transitions.
   - Preserved midrib spine crease: Spherical normal blend tuned to `0.46..0.58` (down from over-blended `0.72..0.80`), restoring blade physical relief, longitudinal specular crests, and bilateral contrast.
   - Golden-emerald SSS backlighting: Subsurface scattering transmission boosted (`transmission * 1.35`) with golden-emerald chromatic shift (`baseColor * vec3(1.35, 1.75, 0.42)`), preventing midday chalkiness and glowing warmly against low-angle sunlight.

6. **Continuous River Spline & Water Surface Architecture (`map_props_nature.inl`, `map_props_water.inl`)**:
   - `MapProp_CreateWaterSpline`: Generates a single continuous GPU ribbon mesh conforming to authored river waypoints with analytical miter joins, progressive sloped elevation, and continuous V-axis flow coordinates. Eliminates discrete multi-segment seam artifacts, gaps, and z-fighting while reducing up to 40 draw calls down to 1 batched draw call.
   - `MapProp_CreateTerrainWater`: Conformal water bodies conforming to arbitrary lake and river bed profiles with depth-dependent extinction, Fresnel reflection, broken edge foam, and dynamic wake ripple integration.

7. **Terrain materials**
   - `MapProp_PrepareGroundShader` selects a variant from the active biome factors and shadow quality in `map_props_ground.inl`. A factor of exactly `1.0` is a shader constant. Partial blends use uniforms.
   - `terrain_layers.glsl` partitions DEM surfaces into turf or snow, dry substrate, wet sediment and path. Rock occupies dry substrate. The wet fraction follows the shoreline and wet splat. Volcanic and mineral ground also expose the first texture as crust.
   - Desktop and mobile project a 3.6 m detail layer for mineral and alpine surfaces. The authored repeat remains a broad tint source. Three translated samples share weights across albedo, normals, roughness and height where present. Increasing UV follows positive world X and Z.
   - On desktop `MapProp_DrawGround` sets `u_groundDetail` from High or Ultra quality independently of the shadow filter. This controls detail normals, relief, debris and close grain. `terrain_surface.glsl` supplies the sediment, gravel and filtered texture detail shared with custom terrain. `terrain_relief.glsl` expects position and the lighting normal in the same coordinate space. Shadow bias uses the geometric surface.
   - Bãi Dâu supplies its stream, wheel tracks and paddy masks. When available, the village binds the existing yard earth image in the material normal slot as a second colour source. The fallback retains the packed terrain field. Run `bash scripts/capture_bai_dau.sh /tmp/terrain terrain meadows_world` for matched fixed cameras at High, including the road and stream close-ups and both scales of the five DEMs.

### Reusable meadow, flower, and water surfaces

`Nature_UpdateShader` in `map_props_nature.inl` uploads the current environment ground bounce tint to receivers declaring `u_groundBounceTint`. The valley broadleaf in `map_props_trees.inl` retains 480, 240 and 120 interior leaves per crown lobe at successive LODs, in addition to the terminal shoots.

Broadleaf detail cross-fades into the mid mesh at the equivalent of 26 m at
45° vertical FOV on High and Ultra, and 18 m at lower tiers. Lower LODs retain
spaced pairs along each shoot and size the surviving leaves to compensate for
their reduced count (`map_props_trees.inl`). The lit shader uses two-sided
transmission and fades the wider cuticle highlight with distance
(`tree_foliage.fs`). The caster shader applies branch sway and flutter to
individual foliage (`tree_shadow_instanced.vs`).

On High and Ultra, `MapProp_DrawTreeSystemShadowCasters` selects from an
immutable tree atlas using the active directional light volume. Each tree
submits at one caster LOD. The existing camera distance cutoff selects the
caster mesh. For large archetypes, the renderer first tests groups of 32
consecutive atlas entries against the light volume. Each group covers both
caster meshes, wind, flutter and seismic motion. Missing group storage
falls back to individual tests. Set `WUXING_VEGETATION_SHADOW_TRACE=1`
to log the number of individual tests skipped in `TREE_SHADOW`.
See `maps/toolkit/map_props_trees.inl`.

`MapDem_DefaultShadowCasterCallback` uses the map's `MapFloraSystem` time,
wind direction and strength for tree casters when its context supplies
`flora`. Pass the same flora state to the lit tree draw. A trees-only context
uses the default time and wind values. See `maps/toolkit/map_props_dem.inl`.

`MapProp_DrawShrubShadowCasters` uses the same light volume and submits
contiguous runs of 16-instance Morton-ordered blocks with the shrub LOD1 mesh.
The caster bounds include world offset, wind and seismic displacement. Both
draw functions retain a camera-list fallback when the caster atlas is
unavailable. Set
`WUXING_VEGETATION_SHADOW_TRACE=1` to log submitted instances and draws every
60 vegetation frames. See `maps/toolkit/map_props_shrubs.inl` for the shrub
path and `maps/toolkit/map_props_trees.inl` for the shared diagnostics.

Meadow, flower and cỏ lau caster callbacks test the active light VP.
`map_props_meadow_parametric.inl` bounds the Bézier control hull, shadow blade
width and atlas quantization. `map_props_flowers.inl` bounds the procedural
stem, leaves and head. The expanded mesh fallback takes bounds from the
vertices it submits and applies seismic height in world space after wind
(`shaders/nature_shadow.vs`). `map_props_colau.inl` uses the field's existing
wind and strand bounds. Quality tiers, caster distance and diagnostic filters retain
their existing behavior. Set `WUXING_VEGETATION_SHADOW_PATH=legacy` before
loading a map to restore the camera-based vegetation caster lists and sweeps
for comparison.

`map_props.h` also exposes three geometry-batched natural surfaces:

Parametric meadow draws support world translation only. `maps/toolkit/map_props_meadow_parametric.inl` uploads `u_worldOffset` for visible and shadow passes; their vertex shaders use `local + u_worldOffset` for wind, interaction, lighting and root LOD distance, with unchanged local normals. MVP still contains the camera transform. Missing offset uniforms select the expanded fallback; adding rotation or scale requires extending this position/normal contract. `maps/tests/test_meadow_world_space.py` executes the production uploads and verifies camera cancellation, nonzero offsets and unchanged clip transforms.

Ground retains authored substrate color/detail under a restrained olive-earth palette. `MapProp_SetGroundReliefMap(ground, path)` optionally binds a ResourceManager-owned companion at raw 2D unit 8, separate from material slots. Its RG channels carry normalized substrate/soil relief; BA carry litter/moss classification. `assets/textures/verdant_terrain_relief.png` is **derived**, not authored displacement: `maps/toolkit/tools/bake_ground_relief.py` reconstructs periodic, zero-mean heights from existing normal RGB with a least-squares Poisson solve and percentile normalization; its BA classifications come from substrate chroma. Original material normal RGB and roughness A remain unchanged. Resolved pixels sample the two heights at their corresponding material UV scales. At boundaries the heights also adjust layer coverage. Distant pixels retain ecology coverage as the relief fades out. `MapGroundSurface.tiling` is per-surface and uploaded during the active draw. `MapProp_DrawIslandMist` draws twelve overlapping, world-aligned quads (48 vertices, one texture batch) in the transparent pass, using the neutral 256px RGBA sprite baked by `maps/toolkit/generate_cloud_mist.py` (`/usr/bin/python3` with NumPy/Pillow). No particles, runtime noise, or vertex updates are involved. It flushes before and after disabling depth writes; depth testing remains active. Call after opaque scenery, before volumetric fog. Perspective supplies parallax without camera offsets.

`WUXING_NO_CLOUD_SEA=1` suppresses the Verdant Path background sheet for same-binary frame-cost comparisons; it is a measurement switch, not a quality preset.

Cloud noise uses a separate raw unit; it must not replace the turf's SPECULAR/METALNESS material slot. `maps/worlds/verdant_path/verdant_path.c` uses `VolumetricFog_SetDistantCoverage(2/3)` and atmospheric base density 0.008 to broaden the distant transition, and retains local mist XZ extents scaled by `sqrt(2/3)`; other maps restore default distant coverage on activation.

- Untextured, non-plumed meadows share indexed tuft templates and an immutable RGBA32F descriptor texture. Canonical meadows share their authored Bézier curves across LODs. Reeds and special low-blade layouts retain separate authored descriptors in the same texture. The visible and shadow shaders both use `nature_parametric.glsl` to address and decode it. `MapMeadowStyle.packedAtlas` (forwarded from `MapFloraStyle.packedAtlas`) requests the same four-texel layout per meadow; `WUXING_MEADOW_ATLAS=packed` requests it globally and `=0` forces full precision. Lam Kinh enables it on the village flora and the regional foliage grid (measured −8 ms opaque on the wide `hill` profile view; village atlas 160 MB → 128 MB). `MapMeadowStyle.noFocalLod` (forwarded from `MapFloraStyle.noFocalLod`) drops the orbit focal offset from parametric LOD bands only (draw range keeps it), selecting blade detail from true camera distance per the orbit-distance landmine; unset/`WUXING_MEADOW_FOCAL_LOD=1` keeps focal-coupled bands, `=0` disables them globally. Lam Kinh opts in on both grass systems (hill opaque 42.2 → 27.9 ms at matched camera; coverage held by LOD width compensation). The layout stores a full-precision tuft root, blade width, phase, RGB24 and metadata, plus pairs of quantized signed 12-bit control-point offsets. It falls back to five texels when a shader uniform, valid encoding or texture allocation is unavailable. `MEADOW_PARAMETRIC` logs the format, byte count and submission path.
- `MapFloraStyle.fullCurveDistance` forwards to `MapMeadowStyle.fullCurveDistance`. A positive distance in metres enables adaptive tessellation on canonical grass with more than three near segments and Vulkan indirect submission. Perspective views scale it from 720p and 45° vertical FOV. Each near tuft switches to two segments at a stable threshold between 1.0 and 1.4 times this distance. This preserves its authored blade set, shading, wind and shadow path. Zero, CPU submission and orthographic views keep the full near template.
- Bãi Dâu uses 9 m and appends extra roots in sparse habitat after placing dike grass. Run `bash scripts/capture_bai_dau.sh /tmp/bai-dau-field field field_benchmark` for a fixed image and alternating visible trials. `WUXING_BAI_DAU_MEADOW=baseline` selects the original placement and curves, `full` keeps the extra roots with full curves, and `dense` is the default. For separate lit-pass measurements, `WUXING_MAP_SKIP=meadow` skips grass, reeds, rice and approach grass. `flora` also skips shrubs, flowers and plumes. `trees` skips the instanced forest. These switches retain the shadow passes. `WUXING_LAMKINH_DENSITY` (0.25–2.0, default 1.0) scales Lam Kinh vegetation density: village spacings and the regional grid spacing/cap divide by `sqrt(density)`, with the grid cap clamped to a ~1.2 MB packed-atlas budget per cell; village tuft count stays capped by `GRASS_LIMIT` (values >1.15 log a reservoir-thinning warning). Lam Kinh's dynamic cascade is 20 m to match the meadow caster cap and authored 22 m grass `shadowDistance`; the 105 m static cache covers buildings/trees beyond it.
- `MapProp_PrepareMeadow` packs stable tuft IDs before draw. Canonical Vulkan meadows can classify IDs in compute and issue three indirect LOD draws plus an optional fourth draw for near grass. The workgroup uses an immutable root AABB and maximum reach to reject a whole block or reserve one range for a uniform LOD. `WUXING_MEADOW_GPU_BLOCKS=0` selects the flat per-tuft classifier using the same draw path. CPU compaction stores four exact IDs per RGBA32F texel. Canonical CPU bands each use one instanced draw; non-canonical bands draw their chunk ranges. Desktop GL 3.3 and GLES 3 use a shared vertex body with CPU submission. Set `WUXING_MEADOW_GPU_CULL=0` to exercise CPU compaction, `WUXING_MEADOW_SUBMISSION=legacy` to use per-chunk direct draws with shader LOD selection, or `WUXING_MEADOW_RENDERER=legacy` to use expanded meshes. An outdated preparation takes the direct path for the current view. `MapProp_DrawMeadow` issues no ID upload. `WUXING_MEADOW_SUBMISSION_TRACE=1` logs CPU-compacted candidates and estimated vertex submissions. The shadow pass uses separate light visibility.
- The Vulkan visibility buffer starts with two float32 values per root (8 bytes). Compute stores the world-space distance multiplier and habitat for visible roots. The ID lists follow this region. Vertex shaders recompute distance to the current eye even when the prepared list is reused. Shadow visibility remains independent.
- `MapProp_BeginVelocityFrame()` resets the meadow, cỏ lau and tree queues. After opaque draws, `MapProp_HasDynamicVelocityDraws()` reports whether any queue has work. TAA skips an empty velocity pass unless velocity inspection is active. The velocity fragments write motion to attachment 0 and flags to attachment 1.
- Lit, shadow and velocity cỏ lau shaders use `colau_wind.glsl` + `meadow_wave.glsl` for circular-arc tangent-rolled bending and delayed tip lag modulated strictly by live Core Wind velocity (zero motion when wind is zero).
- `meadow_wave.glsl` projects grass and cỏ lau gust waves along the base Core Wind direction. Local wind and flutter still drive each blade's bend. `MapWorld_Update` advances flora time inside the nature interaction update so the wind cache uses the time passed to the rendering passes.
- Grass and cỏ lau share one 256×128 RGBA8 asymmetric gust-wave LUT (`map_props_wind_wave.inl`, slot 7: `R`=stalk pressure, `G`=delayed tip wave, `B`=grazing crest shimmer, `A`=crosswind curl). Parametric grass uses 4-segment hero blades / 2-segment mid+far curves (`vertices=63/35` for 7-blade clumps), quadratic distance optical-coverage compensation, and cool-trough / warm-crest wind-wave shimmer.
- Flower petal veins keep the existing distance blend and also fade their oscillating color and micro-normal with `fwidth(veinPhase)`. The opacity and geometry stay in the existing pass.
- `MapMeadowStyle.botanicalVariation` in `maps/toolkit/map_props_nature.inl` defaults to zero for existing shapes; values in [0,1] mix spatially coherent arches with rare broad/needle accents. Height stretching inversely scales width to retain approximate blade area; control-point structure and stable botanical identities remain shared across LODs. Verdant opts into 1.0.
- `MapMeadowStyle.growthForm` in `maps/toolkit/map_props.h` defaults to `MAP_MEADOW_GROWTH_AUTO`, retaining the legacy reed choice above 0.95 m authored height. `GRASS` keeps tall placements as upright grass with canonical shared-atlas LODs; `REED` selects reed morphology independently of height. `maps/toolkit/map_props_nature.inl` applies the explicit grass habit to the same visible/shadow descriptor authoring.
- `MapProp_DefaultGrassTierSpec` in `map_props.h` sets the nominal blade height and base-width ranges. Short is 0.08–0.24 m high and 9.5–16.5 mm wide. Medium is 0.23–0.58 m high and 11.5–20 mm wide. Tall is 0.51–1.10 m high and 13.5–25 mm wide. Override a tier through `grassTiers[0..2]`. The curve generator in `map_props_meadow.inl` interpolates blade ranks inside each tuft's constrained span before lean and droop set the visible tip height.
- In `map_props_flora.inl`, `MapFloraMeadowConfig.useGrassTiers` selects height bands from broad stands, local patches and terrain edges. A supplied `grassTierFn` takes precedence and can choose tiers for a specific habitat. `MapFlora_MeadowCover` gives sparse sites fuller patches and more open soil between them. Higher fertility fills the spaces between patches. Apply terrain and exclusion masks to the returned placement probability.
- `MapManager_GetGrassEditTierMask` and `MapManager_GetGrassEditLimits` report the active Open World meadow's supported profiles. Bit 1 represents the native envelope on single-profile maps. `MapManager_GetGrassEditSettings` reads applied and authored values. Heights and base widths use metres. Density is the fraction of authored eligible roots from 0 to 1. `MapManager_ApplyGrassEditSettings` validates the ranges and swaps the edited meadow outside render passes. Static fields rebuild from retained placements in `map_props_grass_edit.inl`. The grid in `map_foliage_grid.c` regenerates edited cells nearest first under its normal streaming budget. Edits belong to the current map's runtime and are discarded when it unloads.
- `MapManager_GetDevTime` and `MapManager_SetDevTime` read and preview the active Open World clock, where normalized zero represents midnight. `MapWorld_Init` registers the map's Environment time-of-day presets on activation. `MapLighting_UseDevTime` in `map_props_lighting.inl` interpolates a map's authored lighting phases and retains story phase updates during the preview. `MapManager_ResetDevTime` restores authored or scripted lighting, and map switches clear both grass and time provider bindings before activating the next map.
- Maps register available debug layers through `MapManager_SetDevLandscapeLayers`. `MapManager_GetDevLandscapeLayers` reports them only at Open World scale. `MapManager_SetDevHiddenLayers` in `map_manager.c` filters unsupported bits, refreshes affected render histories, and retains the mask in memory until the active map or scale changes. A zero mask restores all layers.
- **Grass blade dimension bounds & per-clump height variation (`maps/toolkit/map_props.h`, `map_props_meadow.inl`, `map_props_flora.inl`, `shaders/nature_parametric.glsl`, `shaders/nature_surface.glsl`)**: `MapMeadowStyle` and `MapFloraStyle` expose `minBladeHeight`, `maxBladeHeight`, `minBladeWidth`, `maxBladeWidth`, and `clumpHeightVariation` (0 = toolkit defaults). `Nature_ResolveBladeBounds` enforces hard safety guardrails (`MAP_GRASS_BLADE_HEIGHT_HARD_MIN = 0.20f` .. `MAP_GRASS_BLADE_HEIGHT_HARD_MAX = 0.78f`, `MAP_GRASS_BLADE_WIDTH_HARD_MIN = 0.012f` .. `MAP_GRASS_BLADE_WIDTH_HARD_MAX = 0.021f`; defaults `0.22..0.68 m` height, `0.0125..0.0195 m` width for meadow grass, with dedicated envelopes for xeric/alpine/metallic/reed/pampas) so blades never collapse into subpixel wires, stubby bristles, or chunky broad straps. Every blade enforces a slender `>= 16:1` height-to-base-width cap before LOD width scaling and uses a lanceolate-acuminate ribbon profile (readable slender body tapering smoothly to a delicate tip) in both CPU `knotTable` and GPU `nature_parametric.glsl`, paired with close-up midrib/margin shading and balanced root AO in `nature_surface.glsl`. Within every clump, `Nature_DescribeMeadowBladeCtx` graduates blades smoothly across basal shoots, mid-canopy arches, and fountain-arched hero spires (`~2.2x–2.8x` tall-to-short ratio per clump) while keeping `bladeId == 0` as primary hero spire and `bladeId == denomBlades - 1` as mid-high arch so LOD subsampling preserves silhouette height. Verified by `maps/tests/test_grass_blade_bounds.py`.
- `maps/toolkit/map_props_meadow_parametric.inl` computes geometry bands from quality, FOV and horizontal camera orbit. The production selectors use Y-weighted root distance, spatial warp and a stable position hash. `u_tuftFadeRange` controls the geometry taper in the outer visibility band.
- Map light uploads multiply solar RGB by `Environment_GetSunIntensity()` while preserving ambient RGB and alpha. Ground, foliage, props, water, sky and cloud horizons share this scale through their toolkit draw functions. `maps/worlds/verdant_path/verdant_path.c` applies a fixed low sun with intensity 3 and cool ambient fill; flower colonies retain shorter understorey within its tall meadow.
- `maps/worlds/verdant_path/verdant_path.c` derives meadow height from `0.42 + 0.24 * growth` metres and scales sparse habitat by `0.65 + 0.35 * coverage`; placement jitter and path taper are applied afterward. Flower colonies retain a shorter grass underlayer. The ecology bake remains a normalized growth potential, rather than a second physical height source.
- `maps/toolkit/meadow_palette.h` shares the ecology habitat field with immutable blade colors. For `botanicalVariation > 0`, grass tips blend toward a green/olive/straw canopy palette; reeds retain authored colors. `shaders/meadow_palette.glsl` supplies the same linear RGB palette to distant ground, masked by ecology coverage so clearings remain clear. Keep the CPU and GLSL palette definitions synchronized.
- `shaders/nature_surface.glsl` and `shaders/ground_splat.fs` use the configured Environment hemispheric irradiance without a minimum ambient brightness. Grass solar transmission retains its albedo hue; Beer-Lambert canopy attenuation increases for low sun, while sky illumination remains independent of directional/cloud shadow visibility.
- `maps/toolkit/shaders/map_shadow.glsl` fades dynamic shadow coverage over the outer 18% of its UV extent and runs an adaptive 4-closest-texel early-out 3×3 $C^1$ quadratic B-spline PCF (`MapShadowCompareBSpline3x3`) on HIGH (`u_shadowFilterQuality = 2.0`) and 4-tap IGN Vogel PCSS on ULTRA (`u_shadowFilterQuality = 3.0`), with smooth 2×2 bilinear on MED/LOW and the static layer (`MAP_STATIC_SHADOW_FILTER_CAP = 1`, 1-tap beyond 18 m). Depth bias is computed in physical world metres from `lightVP` row 0 & row 2 (`MapShadowWorldTexelSize`, `MapShadowDepthPerMeter`, `MapShadowComputeBiasNDC`) and normal-offset bias scales strictly by `sin(theta)` so flat contact shadows never detach while grazing roofs stay acne-free. Meadow grass casts real shadows with sun-broadside blade alignment (derived from `mvp` row 2 in `nature_parametric.glsl`) and a texel-stable tapered half-width floor (`0.0135 m`). `MapShadow_ComputeMeadowFade` (`maps/toolkit/map_shadow.h`) defines a single radial fade window (`4.2..9.5 m` HIGH/ULTRA, `3.1..7.0 m` MED, clamped inside `halfExtent - 1 m`) shared between `MapProp_DrawMeadowShadowCasters` (exact AABB-to-circle chunk culling + 1-fetch early radial pre-cull and smooth per-blade shrink in `nature_shadow_parametric.vs`) and `MapShadow_UpdateShader` (`u_meadowShadowFade` in `map_shadow.glsl`), where `map_surface.fs` cross-fades luminance-matched analytical turf-canopy self-occlusion on rooted meadow ground to eliminate any chunk boundary or brightness ring at zoomed-out camera distances. `FoliageShadowVisibility` (`nature_surface.glsl`) uses canopy-stabilized normals, grass-on-grass self-speckle bias (`>= 0.38 m`), 1-tap dynamic/static compares, and `min(distToCam, distToShadowFocus)` distance fading (`22..32 m`) so zoomed-out top-down cameras keep tree/building shadows on grass without sampling distant horizon foliage. `EnvShadow_GetActiveLightVP()` ensures tree and meadow shadow casters project with `s_staticLightVP` during static captures.
- `MapEcology_Bake` creates one cached 1024² habitat texture (coverage/growth/moisture/habitat) and a second texture containing signed road/shore distances in meters. `MapEcology_Sample` provides matching bilinear CPU sampling; `MapProp_SetGroundEcology` borrows the data for ground shading. Detach ground before `MapEcology_Unload`; only one baked dataset is live at a time. Verdant uses it for placement eligibility, canopy height, ground palette, road blending and shoreline wetness. Ground normal RGB / roughness A keep their existing texture contract.
- `MapProp_CreateMeadow` builds curved multi-segment foliage blades from caller-owned placements. Every blade terminates in one pointed triangle instead of a blunt final quad, saving three vertices per blade while improving its silhouette. Eligible multi-segment, non-plumed meshes pack byte-identical vertices into 16-bit indices at initialization, preserving every triangle and all position/normal/UV/color seams; meshes exceeding the index range or saving less than 8% retain their original layout. `MEADOW_MESH` logs aggregate stored vertices and attribute/index bytes across all LODs. It partitions the field into configurable chunks, builds compensated near/mid/far geometry, and selects/culls chunks by distance plus a conservative camera-frustum sphere test. Draw and near-LOD ranges scale with `GfxQuality`, so mobile tiers submit fewer chunks without rebuilding the field. Mesh LOD uses full 3D camera distance with FOV scaling; the camera orbit offset applies only to visibility range. Reduced grass LODs retain stable blade seeds from the detailed clump. Expanded fallback LOD thresholds are spatially staggered over a 4 m band and retain per-chunk hysteresis; the parametric path uses the per-tuft selection described above. Set `shadowDistance` to enable the directional depth-pass proxy (three blades, two segments per tuft) at HIGH. Grass no longer creates projected contact wedges; lower tiers omit the optional depth geometry. Untextured geometry uses a dedicated opaque shader with no alpha discard, preserving Early-Z/HSR on tile-based mobile GPUs; only authored cutout foliage uses `nature_lit.fs`. An optional second UV channel supports cutout materials while the first remains dedicated to wind phase/root masking. `MapProp_DrawMeadow` applies coherent macro gusts, restrained per-plant flutter, two-sided thin-foliage transmission, procedural root contact occlusion, environment directional shadows, and VFX point lights.
- `MapProp_BeginNatureInteraction(focus, dt)`, `MapProp_AddNatureInteractor(position, radius, strength)`, and `MapProp_EndNatureInteraction()` update one moving 64×64 vector-displacement field. Begin scrolls the local 18 m field with the focus and applies exponential recovery; call Add any number of times for players, monsters, or vehicles; End performs one 16 KB texture upload. Call `MapProp_AddNatureWindVorticles(time)` once between Begin/End to make both meadows and flower fields receive the Core Wind system. Vegetation's broad world-space grass waves now mirror `Wind_GetMacroAt`'s hash-gradient noise, drift, base velocity, and gust amplitude instead of running independent sine waves. MED/HIGH evaluate both horizontal noise channels; LOW/UNLIT retain the same advected field and use one channel along the base direction to halve the gradient-noise work. Short, low-compliance grass samples a camera-centred 32x32 RGBA8 macro-wind cache over 64 m, refreshed on 30 Hz intervals with immediate invalidation when its inputs change and interpolated between consecutive Core wind samples. Its 4 KB upload occurs only when the cache interval, centre, reference height, or macro configuration changes. The shader retains the analytic field outside the cached region, beyond 2 m from its reference height, for high-frequency fields, or when allocation fails; reeds and flowers use the analytic path. Both visible and shadow shaders share the same cache. `WUXING_WIND_RECEIVER_TRACE=1` reports CPU update cost and an off-grid comparison against Core wind at blade height. This cache approximates spatial/temporal wind and does not accumulate rendered frames. Grass and flowers transform that shared velocity through different receiver profiles: grass reacts quickly with more transverse flutter, while flowers lag, bend less, and oscillate more slowly. Flutter amplitude is proportional to live wind deflection, so zero wind produces zero procedural motion. Local airflow maps to canopy displacement at 0.10 m per m/s, independently of the existing species-specific ambient macro compliance, with the existing 0.55 m displacement cap. Motion guide, target and typed external fields additionally drive a rooted canopy spring through `MotionFields_SampleBody` with `RECEIVER_ROOTED`, explicit projected area and XZ response axes in `maps/toolkit/map_props_nature.inl`. Acceleration channels become `massKg * accelerationMps2` before the spring; Newton channels retain their units. Receiver response uses representative 3 g tip mass, 0.30 N/m stiffness, damping ratio 0.30, bounded 120 Hz substeps, and the same 0.55 m tip-deflection cap. Independent target airflow also drives aerodynamic force against the current tip velocity: 1.225 kg/m³ air density, drag coefficient 1.2, representative projected blade area `0.25 × 0.012 m²`, and backward-Euler quadratic drag. Ordinary Wind is not sampled again by this adapter. An authored drag law suppresses the adapter's automatic airflow drag. Direct typed flow bends the representative tip alongside the existing ambient Wind deformation; this constrained canopy approximation does not replace the shader's ambient medium as a fluid boundary condition. Roots remain anchored; displacement and velocity persist in world-aligned receiver texels when the field scrolls. The spring overshoots to the opposite side after forcing stops, then settles. Only active field bounds and still-moving texels are evaluated; an idle receiver with no motion fields skips the spring pass. This is a representative canopy response rather than simulation of individual stalk geometry or tree trunks. `[MOTION] rooted_canopy` traces expose the queried cell count and maximum tip displacement when wind tracing is enabled. The strongest Linear Gust or Radial Blast is sent to both vegetation vertex shaders as a direct analytic impact. A Radial Blast derives its outward direction per plant and travels as a soft expanding annulus, so nearby plants react first and the pressure front then sweeps outward; it is not rendered as a filled Perlin patch. Vortex and Turbulence sample the active map terrain plus a representative 0.25 m grass canopy height per affected interaction texel; they never sample at the airborne source centre. Invalid terrain samples are skipped, and flat maps retain their existing zero-height fallback. They remain spatially sampled and superposed in the interaction texture using the exact Core evaluator, because collapsing either field to one direction would rotate or flip the whole patch as a rigid sheet. Guided Particle presents the radial impulse briefly, then its Turbulence ramps over 0.2 s into the stronger, longer-lived primary motion. Every custom-uniform upload and its vegetation draw stay inside the same explicit `BeginShaderMode`/`EndShaderMode` scope, which is required by rlvk. Expanded-mesh vertex shaders recover world space with `u_worldFromShaderSpace`, because this engine's `matModel` includes the view transform; translation-only parametric shaders use their explicit `u_worldOffset` instead. The receiver window follows the dominant impact, roots remain pinned by the height mask, and visible geometry plus dynamic shadow casters use the same deformation. Set `WUXING_WIND_RECEIVER_TRACE=1` to log Guided cast/arrival, selected receiver source, shader id, reflected uniform status, radius, bend strength, normalized impact age, and each reflected uniform location; active sources refresh those traces every 0.5 s. Call `MapProp_ClearNatureInteraction()` on map unload to release the texture and prevent old trails leaking into the next map.
- `MapProp_GenerateMeadowPlacements` provides deterministic jittered-grid distribution over arbitrary bounds. A map-supplied density callback returns `[0,1]`, allowing biome masks and hard exclusions for roads, water, cliffs, or gameplay clearings; generated roots sample the real ground mesh height.
- `MapProp_CreateFlowerField` builds volumetric crossed stems, leaves, bloom heads, and flower centers. With `petalTexturePath`, each head becomes one authored full-bloom alpha-cutout card plus an opaque 3D pollen center; `atlasColumns`/`atlasRows` and per-placement `bloomVariant` select different species silhouettes. Texture RGB is reduced to luminance, so runtime tint owns all flower hue. The built-in flora system passes no texture and uses procedural petal geometry on the non-parametric path. Every field also owns a compensated far mesh: a stable world-space hash retains 56% of blooms, enlarges them slightly to preserve the field's visual mass, and removes sub-pixel stems. This cuts the textured far mesh from 36 vertices per source flower to about 3.36 while also reducing alpha-tested bloom coverage. The field-level switch uses spatial staggering and persistent hysteresis to prevent camera-boundary thrashing. Each field stores a conservative bounding sphere and is rejected before shader setup when outside the view frustum or its quality-scaled draw range; use `MapProp_SetFlowerFieldDrawDistance` to tune that range and `MapProp_SetFlowerFieldLod` to tune the quality-scaled far-LOD and contact-shadow ranges. A visible field remains one vegetation draw call plus, only at useful MED/HIGH distances, one batched multiplicative contact-shadow draw. LOW/UNLIT neither allocate nor draw the optional shadow mesh. Large maps should create localized fields (typically one per authored flower patch) so invisible patches cost no draw call. Shadow direction updates from the current environment light without issuing a draw per flower.

Call `MapProp_ResetNatureRenderStats()` once before a map's nature draws, then read `MapProp_GetNatureRenderStats()` for submitted near/far meadow chunks, near/far flower fields, frustum/distance rejects, and contact-shadow draw counts. `MapProp_HadVisibleWaterThisFrame()` reports whether any `MapProp_DrawWaterOverlay` call passed frustum culling since the last reset (used by post-process SSR to skip water-only raymarching when no water is visible). `meadowShadowDistanceCulled` and `flowerShadowDistanceCulled` isolate visible batches whose contact shadows were intentionally skipped. These counters measure CPU submission decisions; use platform GPU timing separately for shader/fill cost.
- `MapProp_CreateWaterSurface` builds a tessellated lake plus an irregular seed-driven, multi-ring bank that slopes from the waterline to `bankGroundY`. Its shader (`water_surface.fs`) combines multi-directional displacement, reconstructed wave normals layered with a procedural 256×256 6-octave tileable wave normal/height/hash texture (`u_waveNormalTex`, slot 8), texture-driven microdetail, Fresnel response, SSR wave distortion, sun glint, depth color, restrained broken shoreline foam, and VFX point-light ripple shimmer. Both `water_surface.fs` (slots 6–7) and `water_bed.fs` (slots 2–3) receive real world-space directional dynamic + static shadow maps (`Water_UploadWorldShadowUniforms` uploads raw `EnvShadow_GetLightVP()` / `EnvShadow_GetStaticLightVP()` because `fragPosition` is in world space) and evaluate up to `MAX_WATER_SHADOW_SPOTS` (4) soft elliptical contact shadows (`MapProp_SetWaterShadowSpot` / `MapProp_ClearWaterShadowSpots`, forwarded across modules via `MapManager_SetWaterShadowSpot`; auto-expires after 0.18 s). Interactive ripples support `MAX_WATER_RIPPLES` (8) organic noise-warped multi-crest dispersive trains with impact boil foam, standing actor foot capillary rings, and bow/Kelvin V-wakes. `detailScale` and `detailStrength` tune reusable surface breakup; `MapProp_GetWaterEdgePoint` places reeds/rocks against the exact generated shoreline. Radial lakes calculate surface optical depth from the bed profile and fade transparency at the shore; other shapes can use scene depth. In `maps/toolkit/map_props_nature.inl`, the CPU wake field continues advancing at fixed 60 Hz; `MapProp_DrawWaterBed` uploads its 128×128 RGBA8 texture only when its 64 KiB quantized payload or texture identity changes. `waveUploadedPixels` and `waveUploadedTextureId` are toolkit-owned cache fields: initialization records the loaded texture bytes, and unload releases and resets the cache. Cache allocation failure retains unconditional uploads without changing the simulation. Every creator bakes `boundsCenter`/`boundsRadius` from `waterModel` at creation (`MapProp_ModelBounds`), and `MapProp_DrawWaterOverlay` returns before any shader state when that sphere is outside the camera frustum — the surface is a single draw, so the test either skips all of it or none of it, and a partly visible surface is always drawn. This only pays for local water bodies; a river that spans the map (song_quao: x 33.7–157.7, z 24.8–271.3, r ≈137 m) never culls. Per-pixel cost is already at the fill floor: 0.80 ms/draw over 24.5% of 1280×720, 3.9% depth-failed, ~5 trilinear taps — see `maps/docs/LANDMINES.md` before attempting a shader-side win.

The caller owns layout and art direction through placement/config structs; the toolkit owns geometry, shaders, rendering, and cleanup. This lets maps reuse the same rendering quality without sharing identical layouts. Every created surface must be paired with its corresponding `MapProp_Unload*` call.

At HIGH quality, a map may register an Environment dynamic-caster callback and
call `MapProp_DrawMeadowShadowCasters` / `MapProp_DrawFlowerFieldShadowCaster`
inside it. Flowers submit full near geometry and preserve their atlas alpha
silhouette in the depth pass. Meadows use a stable shadow-only geometry LOD:
three pointed blades per clump, with the same wind/interaction deformation.
Meadow caster culling follows the Environment shadow focus and includes each
chunk's radius so an orbit camera does not drop visible ground shadows.
HIGH combines those real silhouettes with a short, subdued root-contact layer;
it is 10% of the authored projection length, remains a single six-vertex quad
per plant, and uses analytic side/tip feathering instead of a hard black wedge.
Its reduced strength prevents it from replacing the directional silhouette. Distance
rejection stays at batch/chunk level; no backend-dependent model-matrix fade
can silently turn the multiplied pass white. MED/SHADOW OFF use a softer 62%
projection-length fallback, while LOW/UNLIT
omit vegetation shadows. Set `WUXING_NATURE_SHADOW_MODE=real` to disable the
contact layer for shadow-map validation, or `projected` to suppress vegetation
casters and compare the fallback in isolation. The default is `hybrid`.
For automated caster isolation, `WUXING_NATURE_SHADOW_CASTERS=flower` records
only flower geometry, `meadow` records only grass/reeds, and `none` suppresses
all vegetation casters for a fixed-camera receiver comparison. An active filter
also bypasses gameplay distance culling so an off-camera diagnostic region can
still be captured. Combine it with `WUXING_SHADOW_FOCUS_X/Z` and
`WUXING_SHADOW_DYNAMIC_VERIFY=1` to log occupied dynamic shadow-map texels.
The same diagnostic also projects a 256x256 ground grid through the receiver
comparison and reports normal/flipped texture coverage, catching a sampler
orientation regression that caster occupancy alone cannot detect.
The 2026-09-05 Vulkan validation at Verdant Path's first flower meadow
(`focus=(27,20)`, 2048²) recorded `16079` occupied texels in flower-real mode
and `419/65536` shadowed ground probes in the correct orientation, versus
`202/65536` if flipped; vegetation casters suppressed recorded `0` occupied
texels. This is the regression baseline:
the atlas-cutout flower geometry is demonstrably present in the R32F map.
Always unregister the callback before unloading map-owned models.

Opaque toolkit materials use `map_shadow.glsl` through `MapShadow_ConfigureShader`,
`MapShadow_AttachMaterial`, and `MapShadow_UpdateShader`. The Environment module
owns separate camera-following dynamic and world-fixed static capture layers;
map materials explicitly bind both and take the minimum visibility. Build the
static layer once with `MapProp_DrawRockShadowCasters` between Environment's
static Begin/End calls. Terrain self-shadow capture is optional: shallow
heightmaps under a low sun can quantize into full-screen parallel acne bands,
so Verdant Path deliberately leaves its ground out of the static caster layer.
The heightmap still receives rock and vegetation shadows and retains its
normal-based terrain lighting. Use `MapProp_DrawGroundShadowCaster` only when a
map has sufficiently steep relief and a verified receiver bias.
Maps that support runtime shadow toggles or moving directional light should
repeat that capture only when `EnvShadow_NeedsStaticCapture()` returns true;
this also handles a mobile user enabling the optional layer after map init.
Ground and path light their real mesh normals, while nature materials use a
cheaper two-sided thin-foliage response suitable for dense fields.
`MapShadow_UpdateShader` also folds `inverse(rlGetMatrixTransform())` into both
light projections. This is required by the project's custom 3D pass, where
DrawMesh exposes model-plus-view shader space rather than raw world space;
uploading an uncorrected world light-VP leaves a valid shadow map but samples it
at unrelated coordinates on Vulkan.
Shared map shadow receivers select PCF cost from `GfxQuality`: HIGH uses one center plus
eight surrounding manually-bilinear PCF taps (36 point samples) for sub-texel
grass/flower edges, MED uses
four direct taps, and LOW/UNLIT uses one comparison. Comparing first and then
interpolating coverage avoids both unsupported R32F linear filtering and the
block grid caused by interpolating stored depth. Both capture layers fade across the outer 3.5% of their
coverage so a moving focus cannot reveal a hard square boundary.
The center carries 28% of the smooth resolve so thin stems cannot fall between
the surrounding taps. HIGH blends `thinFeatureBoost * 0.25` of the darkest cardinal/center sample into that smooth dynamic
resolve and applies a mild post-PCF contrast curve, while leaving the static-cache
filter untouched. Its default 1.15-texel dynamic footprint can be overridden at shader compile time
with `MAP_DYNAMIC_SHADOW_RADIUS`. Ground uses 0.65 texels to retain grass shadow silhouettes,
and keeps 70% of ambient fill on soil, blending to 48% under the turf layer.
Turf resolves captured visibility with a 1.45 exponent so thin blade shadows stay
readable against the darker substrate. Grass blades keep 78% of
ambient fill inside captured shadows; neither adjustment darkens unshadowed pixels or adds samples.
Foliage retains its separate close-range filter described above. Textured vegetation
casters add derivative-based conservative alpha coverage in the depth pass;
this retains minified petal tips without changing the visible geometry or atlas
silhouette. The dynamic receiver uses a smaller vegetation-safe depth bias so
short flowers are not erased. For large maps, treat the dynamic target as a
near cascade with `EnvShadow_SetFocus`; Verdant Path uses a 20 m half-extent
(about 1.95 cm/texel at 2048²) centered on `camera.target`, while the static
cache supplies distant terrain and rock occlusion. Real vegetation casters are
culled conservatively in world space around this capture region—not against the
shorter contact-shadow range. The bound expands for low sun angles, avoiding
false-negative caster rejection across Vulkan/OpenGL matrix conventions while
still skipping distant field chunks.

Use `MapProp_SetGroundTint` to grade the tiled terrain into the same palette as its 3D vegetation. This prevents the common failure where the ground reads as a bright photographic carpet while foliage reads as dark disconnected props.

### `maps/toolkit/prop_lit.h` — lit rock material

```c
Shader   PropLit_GetShader(void);
Material PropLit_MakeMaterial(Texture2D diffuse, Texture2D normal, Texture2D roughness);
void     PropLit_UpdateLighting(void);
```
The lit rock material projects diffuse, normal and roughness maps in world space. It reads the current sun and ambient lighting from Environment. `MapProp_DrawRockSystem()` manages lighting uploads. Direct material users and legacy rock sets upload lighting before drawing. ResourceManager owns the shared shader and textures.

In `maps/toolkit/prop_lit.c`, call `PropLit_UpdateLighting()` inside the active 3D camera scope. It converts the sun direction without translation and camera position into the shader/view space emitted by `DrawMesh`; sun and ambient colors retain their Environment values. `maps/toolkit/shaders/prop_lit.fs` keeps view direction, shading normals, shadow sampling and VFX lighting in that space, while the existing inverse-view uniform recovers world position for cloud visibility and ground-contact AO. Material haze uses the physical camera-to-prop distance.

### `maps/toolkit/grass_material.h` — alternate ground material (currently shelved)

Texture-blend hybrid ground material (grassBase + grassDetail + dirt, blended via `fbm2` noise) — was once tried as the main ground but shelved due to an unresolved visual issue (see `core/docs/PROGRESS.md` Item 38). Still in the codebase for possible reuse later; **not the default choice** — `MapProp_CreateGround` currently uses its own `ground_splat.fs`, not `grass_material`.

### `MapDemIsland` & Reusable DEM Island Architecture

`MapProp_RasterizeCliffShore` slices a generated cliff skirt at a world-space sea level, skipping the buried top collar. It writes zero for land and the supplied maximum distance for water into a square XZ grid whose origin is the first texel center. Callers can run a distance transform on this seed grid. If the function returns false, regenerate the entire grid from a fallback source.

`MapProp_BuildOceanShoreField` initializes a water patch's owned coastal texture from this cliff slice or the ground surface if the cliff slice is unavailable. The shader reads shore direction from RG and normalized coast distance from B.

For maps built from DEM GeoTIFF data (`dem_pipeline.py`) across all 5 elements (Metal, Wood, Water, Fire, Earth), the generic terrain/hydrology queries and placement algorithms live in `maps/toolkit/`:

```c
typedef struct MapDemIsland {
    float mapWidth;
    float mapDepth;
    float heightRange;
    float cliffDepth;
    Vector3 mapCenter;
    Image splatImage;
    bool splatLoaded;
    Image waterHeightImage;
    bool waterHeightLoaded;
    bool ready;
} MapDemIsland;

bool MapDem_InitIsland(MapDemIsland *dem, float mapWidth, float mapDepth,
                       float heightRange, float cliffDepth,
                       const char *splatPath, const char *waterHeightPath);
void MapDem_UnloadIsland(MapDemIsland *dem);
Color MapDem_SampleSplat(const MapDemIsland *dem, float x, float z);
float MapDem_SampleWaterHeight(const MapDemIsland *dem, float x, float z);
bool MapDem_IsAbyss(const MapDemIsland *dem, const MapGroundSurface *ground, float x, float z);
float MapDem_GetGroundHeight(const MapDemIsland *dem, const MapGroundSurface *ground, float x, float z);
bool MapDem_SampleGroundSurface(const MapDemIsland *dem, const MapGroundSurface *ground,
                                float x, float z, Vector3 *outPosition, Vector3 *outNormal);
bool MapDem_GetWaterInfo(const MapDemIsland *dem, const MapGroundSurface *ground,
                         float x, float z, float *outSurfaceY, float *outWaterDepth);
void MapDem_SetWaterInteractor(const MapDemIsland *dem, const MapGroundSurface *ground,
                               MapWaterSurface *water, Vector3 position, Vector3 velocity, float radius);
void MapDem_AddWaterRipple(MapWaterSurface *water, Vector3 position, float radius, float intensity);
void MapProp_SetWaterShadowSpot(int slot, Vector3 worldPos, float radius, float opacity);
void MapProp_ClearWaterShadowSpots(void);
void MapManager_SetWaterShadowSpot(int slot, Vector3 worldPos, float radius, float opacity);
```

#### Shared Procedural Generators & Helpers:
- `MapFlora_GenerateReedPlacements`: Procedurally clusters reeds along wetland/river margins based on water elevation, clearance, and splatmap wetness.
- `MapFlora_GeneratePampasPlacements`: Procedurally groups wind-swept tall grass/silvergrass colonies along hillside swales while avoiding water, rocks, and wildflower beds.
- `MapProp_AddRockItem` retains the supplied pose. `MapProp_AddGroundedRock` fits tilt and burial to the selected mesh and terrain at map creation. Supply raw terrain Y in metres at world XZ, returning `NAN` off the terrain. A single rock retains its authored Y if the centre sample is missing. Shadows, culling and collision use the fitted pose.
- `MapProp_AddGroundedRockCluster` returns the number placed, including the fixed anchor. A missing or excluded anchor skips the group. The seed controls smaller neighbours within `clusterRadius` metres of the anchor. An optional `allowSite(x,z,radius,ctx)` filters each centre for map-specific clearance. Both callbacks share the context. Space and terrain constraints can reduce the count.
- `MapProp_PopulateRockItems`, `MapProp_PopulateScaledRockItems` and `MapProp_AddCragPlacements` use the same surface fit. Arch mode expects two piers immediately before the two lintel indices. Stacked tor mode matches adjacent raised stones to a granite base and scales their offsets with the base. Both modes measure mesh contact at load time.
- **MapFluffSystem**: Atmospheric pollen/dandelion spore particle system that drifts with wind and billards with camera tracking.
- **MapOreSystem** (`maps/toolkit/map_props_ore.inl`, `shaders/ore_crystal.vs/.fs`): 3D procedural Mineral Ore & Crystal Cluster system (`MAP_ORE_GOLD_VEIN`, `MAP_ORE_SILVER_LODE`, `MAP_ORE_COPPER_PYRITE`, `MAP_ORE_CELESTIAL_METEORITE`) with Cook-Torrance GGX metallic conductor reflectance, frustum culling, and shadow casting (`MapProp_CreateOreSystem`, `MapProp_DrawOreSystem`, `MapProp_DrawOreShadowCasters`, `MapProp_UnloadOreSystem`).
- **Metallic Biome Modes**: `MapGroundBiomeProfile.metallicFactor` / `oreVeinStrength`, `MapProp_SetRockMetallicMode`, and `MapProp_SetCliffMetallicMode` render hydrothermal gold/silver veins and placer crystal glint across terrain, boulders, and cliffs.
- `MapProp_SnapShadowFocus`: Snaps camera target onto a regular grid (e.g. 0.5m) for stable directional shadow cascades.
- `MapProp_GetSkipMask`: Reads `WUXING_MAP_SKIP` (and `WUXING_SONGQUAO_SKIP`) for subtractive GPU profiling.

### Profiling map draws on Vulkan

Use separate runs for delivered frames and pass attribution. The normal mode measures delivered frame times. Diagnostic mode drains the queue at each marker and reports the final complete 120-frame window. Even an empty group includes synchronization cost.

```bash
bash scripts/profile_song_quao.sh /tmp/song_fps center grazing panorama
bash scripts/profile_bai_dau.sh /tmp/bai_fps field replay
WUXING_PROFILE_MAP=1 WUXING_PROFILE_MAP_INDIRECT=1 bash scripts/profile_song_quao.sh /tmp/song_trace center
WUXING_PROFILE_MAP=1 bash scripts/profile_bai_dau.sh /tmp/bai_trace field
python3 scripts/summarize_map_passes.py /tmp/song_trace/center.log /tmp/bai_trace/field.log
```

The wrappers enable `RLVK_PASS_MARK=1` and default to 245 frames in map diagnostic mode. For a direct game launch, set both `RLVK_PASS_MARK=1` and `WUXING_PROFILE_MAP=1`. Unset both for normal FPS runs. The map labels split `MapWorld_Draw` and `DrawLamKinhMap` by group. Water belongs to the transparent stage. `map_pre_water` and `map_pre_velocity` include preceding work since the last mark. `map_vel_meadow` measures the grass motion-vector draws.

`VKGEOM` counts direct vertex references and triangles multiplied by instance count. Draw totals include indirect commands. `WUXING_PROFILE_MAP_INDIRECT=1` adds one synchronous readback on the first compute dispatch of each meadow buffer. The separate `MAP_INDIRECT` records describe that one view only. Buffer IDs can be reused across map loads.


---

## 2. Header File (`.h`) Declaration Rules

The auto-scan script reads the `.h` file's contents to find the prefix.
* All functions must use one consistent capitalization (CamelCase) for the Prefix.
* **Required**: declare at minimum the two functions `Init{Prefix}Map` and `Draw{Prefix}Map` in the `.h` file.

### Standard header skeleton:
```c
#ifndef DESERT_LAVA_MAP_H
#define DESERT_LAVA_MAP_H

// Required
void InitDesertLavaMap(void);
void DrawDesertLavaMap(void);

// Optional (if present, the script auto-registers them)
void UpdateDesertLavaMap(float dt);
void UnloadDesertLavaMap(void);

#endif // DESERT_LAVA_MAP_H
```
*Note: if the `.h` file contains `UpdateDesertLavaMap` and `UnloadDesertLavaMap`, the system will automatically call them in the engine's main loop.*

---

## 3. Space Planning & Arena Coordinates

Maps are drawn as a "floating island" to support the ring-out fall mechanic along the Z axis. When drawing a map, use the following coordinate constants to stay in sync with player/monster movement and collision logic:

Real-world-scaled: **1 unit = 1 meter** (engine-wide standard — see root `AGENTS.md` "Standard coordinates & scale"). All code samples and coordinate constants throughout this document strictly follow this meter scale.

* **Arena Center:** `(6.0f, 0.0f, 4.4f)` (constant `arenaCenter`).
* **Active Radius:** `18.0f` (constant `arenaRadius`). All walkable ground should stay within this radius.
* **Default Elevation (Y):** the main ground sits at `Y = 0.0f` (or a very small offset like `-0.0005f`).

---

## 4. Environment & Lighting System API (`environment_system.h`)

To create an eerie nighttime atmosphere or change moonlight/fog colors, use the following functions in your `Init` function:

### Lighting & fog setup:
* `void Environment_SetAmbientColor(Color col)`: ambient (shadowed-area) color (e.g. deep blue-black for night).
* `void Environment_SetSunColor(Color col)`: main moonlight/sunlight color hitting objects.
* `void Environment_SetSunDirection(Vector3 dir)`: moonlight direction (auto-normalized).
* `void Environment_SetShadowColor(Color col)`: shadow color and darkness.
* `void Environment_SetFogConfig(EnvFogConfig config)`: fog configuration.
  ```c
  typedef struct {
      Color color;    // Fog color (usually matches the Ambient color)
      float start;    // Distance where fog starts fading in (from the Camera)
      float end;      // Distance at which fog is fully opaque
      float density;  // Density (usually leave at 1.0f)
      bool enabled;   // Enable/disable fog
  } EnvFogConfig;
  ```

### Fake Shadow Setup (Smart Fake Shadow) — Extremely Important:
For mobile optimization, the engine **forbids real-time shadows**. Every static obstacle on the map (stone pillars, tree trunks, boulders) must have a fake shadow drawn flush to the ground by calling the following function **before** drawing that object's 3D model:
```c
void Environment_DrawSmartShadow(Vector3 pos, EnvShadowShapeType shape, float width, float height);
```
*   `pos`: the object's foot position (where it touches the ground).
*   `shape`: shape type (`ENV_SHAPE_SPHERE`, `ENV_SHAPE_CYLINDER`, `ENV_SHAPE_BOX`).
*   `width`: diameter/width.
*   `height`: height (used to compute how far the shadow stretches based on sun direction).

---

## 5. Graphics & Mesh Design Principles

1. **Aesthetics:** Fit the mysterious nighttime style. Warm muted tones, brownish-gray stone, combined with subtle glowing accents from elemental veins.
2. **Low-Poly & Flat Shading:**
   - Prefer Raylib's basic primitives (`DrawCylinder`, `DrawSphere`, `DrawCube`).
   - Cylinders should use a low segment count (e.g. `segments = 8` or `16`) to expose the sharp facets characteristic of low-poly.
3. **Alpha Discipline (Required):**
   - **Absolutely do NOT draw any object on the map with an Alpha value less than 255** (e.g. drawing a translucent water pool with alpha = 200).
   - *Reason:* The engine renders the entire 3D scene into a single shared Canvas. Writing Alpha < 255 onto this Canvas causes particle effects drawn on top afterward to get ugly dark-gray blocky artifacts around them.
   - *Solution:* Draw water surfaces fully opaque (Alpha = 255), using dark blue-green tones to simulate water depth.

---

## 6. Sample Source Skeleton — Using the Toolkit (Recommended, Start Here)

All maps are floating plains above a sea of clouds, with open sky in the distance. Use the shared ground/cloud boundary configuration below for grassland, desert, and stone biomes. Change the interior materials and props for each biome; do not enclose the horizon with mountains or giant rocks.

```c
#include "verdant_path.h"           // rename to match your map
#include "raylib.h"
#include "environment/environment_system.h"
#include "maps/toolkit/prop_lit.h"
#include "maps/toolkit/map_props.h"

#define MAP_WIDTH 100.0f
#define MAP_DEPTH 75.0f
static const Vector3 kMapCenter = {MAP_WIDTH * 0.5f, 0.0f, MAP_DEPTH * 0.5f};

#define PATH_LENGTH (MAP_WIDTH - 10.0f)
#define PATH_WIDTH 4.0f

// The cloud sheet covers the lower cliff; keep it below the playable plateau.
#define CLIFF_DEPTH 8.0f
#define CLOUD_SEA_Y -3.5f

#define ROCK_COUNT 6
static const MapRockPlacement kRocks[ROCK_COUNT] = {
    {{15.0f, 0.0f, 10.0f}, 0.6f, 0.5f, 20.0f},
    {{30.0f, 0.0f, 60.0f}, 0.9f, 0.7f, 100.0f},
    {{70.0f, 0.0f, 15.0f}, 0.5f, 0.45f, 200.0f},
    {{85.0f, 0.0f, 55.0f}, 1.1f, 0.8f, 60.0f},
    {{45.0f, 0.0f, 65.0f}, 0.7f, 0.55f, 320.0f},
    {{20.0f, 0.0f, 45.0f}, 0.8f, 0.6f, 150.0f},
};

static MapGroundSurface s_ground;
static MapStripSurface s_path;
static MapRockSet s_rocks;         // decorative scattered rocks — prop_lit, shadow on
static MapSkyDome s_sky;
static MapCloudSea s_cloudSea;
static bool s_ready = false;

void InitVerdantPathMap(void)
{
    // 1. Lighting/fog — section 4
    Environment_SetAmbientColor((Color){60, 65, 85, 255});
    Environment_SetSunColor((Color){200, 205, 220, 255});
    Environment_SetSunDirection((Vector3){0.5f, -0.8f, -0.3f});
    Environment_SetShadowColor((Color){10, 10, 15, 150});

    EnvFogConfig fog = {0};
    fog.enabled = true;
    fog.color = (Color){40, 45, 60, 255};
    fog.start = 60.0f;
    fog.end = 140.0f;
    fog.density = 1.0f;
    Environment_SetFogConfig(fog);

    // 2. Floating-island ground — heightmap generated with (keep the size small, see the script's docstring):
    //    python3 scripts/generate_island_heightmap.py assets/heightmaps/<map_name>_island.png 64 <seed>
    s_ground = MapProp_CreateGroundHeightmap("assets/heightmaps/verdant_path_island.png",
                                    MAP_WIDTH, MAP_DEPTH, CLIFF_DEPTH, 12.0f,
                                    "assets/textures/ground_splat_mask.png", // splatMapPath (R=1 grass, R=0 dirt)
                                    "assets/textures/grass_ground_diffuse.png",
                                    "assets/textures/dirt_diffuse.png");

    // 3. Stone path — path_blend.fs handles its own lighting/edge, normal/roughness unused (NULL)
    s_path = MapProp_CreateStrip(PATH_LENGTH, PATH_WIDTH, 2.0f,
                                 "assets/textures/stone_path_diffuse.png",
                                 NULL, NULL);

    // 4. Scattered rocks — 1 model, many positions (section 11's "1 model, many draw calls" principle)
    s_rocks = MapProp_CreateRocks("assets/textures/rock_diffuse.png",
                                  "assets/textures/rock_normal.png",
                                  "assets/textures/rock_roughness.png");

    // Shared floating-plain perimeter, independent of biome materials.
    s_cloudSea = MapProp_CreateCloudSea(MAP_WIDTH + 300.0f, MAP_DEPTH + 300.0f, 50.0f);
    MapBoundaryMistStyle rim = {1.2f, 4.0f, 0.5f, 2.0f, 0.35f};
    if (!MapProp_SetCloudSeaGroundBoundary(&s_cloudSea, &s_ground, -0.35f, &rim))
        TraceLog(LOG_WARNING, "Boundary mist bake failed");
    s_sky = MapProp_CreateSkyDome();

    s_ready = true;
}

void DrawVerdantPathMap(void)
{
    if (!s_ready) return;

    PropLit_UpdateLighting(); // required every frame — s_rocks uses prop_lit (all 3 paths)

    MapProp_DrawGround(&s_ground, kMapCenter);
    MapProp_DrawStrip(&s_path, kMapCenter, 0.01f); // small yOffset avoids z-fighting with the ground
    MapProp_DrawRocks(&s_rocks, kRocks, ROCK_COUNT, true);
    MapProp_DrawSkyDome(&s_sky);
    MapProp_DrawCloudSea(&s_cloudSea, kMapCenter, CLOUD_SEA_Y);
}

void DrawTransparentVerdantPathMap(void)
{
    if (s_ready) MapProp_DrawIslandMist(&s_cloudSea, kMapCenter);
}

void UnloadVerdantPathMap(void)
{
    MapProp_UnloadGround(&s_ground);
    MapProp_UnloadStrip(&s_path);
    MapProp_UnloadRocks(&s_rocks);
    MapProp_UnloadCloudSea(&s_cloudSea);
    MapProp_UnloadSkyDome(&s_sky);
    s_ready = false;
}
```

Declare `Unload{Prefix}Map` in the map header so map switching releases its models. `Update{Prefix}Map` is optional for a static map; cloud animation uses engine time.

If a map needs something the toolkit doesn't yet have (bushes, flower carpets, lakes, hilly terrain...) — add a new function to `maps/toolkit/map_props.h`/`.c` following the `Create*`/`Draw*`/`Unload*` pattern above, or fall back to manual code in sections 8-12 below for that specific piece of the map.

---

## 6b. Sample Source Skeleton — Hand-Drawn With `rlgl` (Advanced / Toolkit Not Yet Supported)

Below is a complete example of a `.c` file for a Desert Lava themed map, drawn entirely by hand with `rlgl` — used when you need an effect the toolkit doesn't have yet (a rippling lava lake, a background moon...), not the default way to build ground/paths/rocks (already covered in section 6):

```c
#include "desert_lava.h"
#include "raylib.h"
#include "rlgl.h"
#include "environment/environment_system.h"
#include <math.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

// Stores animation time (rolling water/lava waves)
static float s_lavaTime = 0.0f;

void InitDesertLavaMap(void) {
    // 1. Configure the lava-night atmosphere (deep blue-black ambient, pale gold moonlight)
    Environment_SetAmbientColor((Color){ 15, 10, 20, 255 }); 
    Environment_SetSunColor((Color){ 90, 70, 50, 255 });    
    Environment_SetSunDirection((Vector3){ 0.5f, -0.8f, -0.3f }); 
    Environment_SetShadowColor((Color){ 5, 2, 8, 200 });

    // 2. Set up dark red fog rising from the magma
    EnvFogConfig fog = {0};
    fog.enabled = true;
    fog.color = (Color){ 25, 10, 10, 255 }; 
    fog.start = 14.0f;
    fog.end = 40.0f;
    fog.density = 1.0f;
    Environment_SetFogConfig(fog);
}

void DrawDesertLavaMap(void) {
    Vector3 center = { 6.0f, 0.0f, 4.4f };
    float radius = 18.05f;
    float poolRadius = 3.0f;

    // --- STEP 1: DRAW THE FLOATING SAND GROUND ---
    rlDisableBackfaceCulling();
    rlBegin(RL_TRIANGLES);
    Color cSandCenter = GetColor(0x3A2518FF); // Nighttime sand color
    Color cSandEdge = GetColor(0x1A0F0AFF);   // Darkens toward the edge
    int segments = 64;
    for (int i = 0; i < segments; i++) {
        float a1 = ((float)i / segments) * 2.0f * PI;
        float a2 = ((float)(i + 1) / segments) * 2.0f * PI;
        Vector3 p1 = { center.x + cosf(a1) * radius, center.y - 0.001f, center.z + sinf(a1) * radius };
        Vector3 p2 = { center.x + cosf(a2) * radius, center.y - 0.001f, center.z + sinf(a2) * radius };
        
        rlColor4ub(cSandCenter.r, cSandCenter.g, cSandCenter.b, 255);
        rlVertex3f(center.x, center.y - 0.001f, center.z);
        rlColor4ub(cSandEdge.r, cSandEdge.g, cSandEdge.b, 255);
        rlVertex3f(p2.x, p2.y, p2.z);
        rlColor4ub(cSandEdge.r, cSandEdge.g, cSandEdge.b, 255);
        rlVertex3f(p1.x, p1.y, p1.z);
    }
    rlEnd();

    // --- STEP 2: DRAW THE LAVA LAKE IN THE MIDDLE (FULLY OPAQUE, ALPHA = 255) ---
    rlBegin(RL_TRIANGLES);
    Color cLavaCenter = GetColor(0xFF5500FF); // Bright orange at the center
    Color cLavaEdge = GetColor(0x8B0000FF);   // Deep red at the lake's edge
    for (int i = 0; i < segments; i++) {
        float a1 = ((float)i / segments) * 2.0f * PI;
        float a2 = ((float)(i + 1) / segments) * 2.0f * PI;
        // Gentle rippling lava wave animation
        float w1 = sinf(a1 * 6.0f + s_lavaTime) * 0.08f;
        float w2 = sinf(a2 * 6.0f + s_lavaTime) * 0.08f;
        Vector3 p1 = { center.x + cosf(a1) * (poolRadius + w1), center.y, center.z + sinf(a1) * (poolRadius + w1) };
        Vector3 p2 = { center.x + cosf(a2) * (poolRadius + w2), center.y, center.z + sinf(a2) * (poolRadius + w2) };
        
        rlColor4ub(cLavaCenter.r, cLavaCenter.g, cLavaCenter.b, 255);
        rlVertex3f(center.x, center.y, center.z);
        rlColor4ub(cLavaEdge.r, cLavaEdge.g, cLavaEdge.b, 255);
        rlVertex3f(p2.x, p2.y, p2.z);
        rlColor4ub(cLavaEdge.r, cLavaEdge.g, cLavaEdge.b, 255);
        rlVertex3f(p1.x, p1.y, p1.z);
    }
    rlEnd();
    rlEnableBackfaceCulling();

    // --- STEP 3: DRAW STATIC OBJECTS & FAKE SHADOWS ---
    Vector3 pillarPos = { center.x + 3.5f, center.y, center.z - 2.5f };
    float pHeight = 0.80f;
    float pRadius = 0.20f;
    // 1. Draw the fake shadow first
    Environment_DrawSmartShadow(pillarPos, ENV_SHAPE_CYLINDER, pRadius, pHeight);
    // 2. Draw a low-poly octagonal-prism stone pillar (segments = 8)
    DrawCylinder((Vector3){pillarPos.x, pillarPos.y + pHeight * 0.5f, pillarPos.z}, pRadius, pRadius, pHeight, 8, GetColor(0x2D1E18FF));
    DrawCylinderWires((Vector3){pillarPos.x, pillarPos.y + pHeight * 0.5f, pillarPos.z}, pRadius, pRadius, pHeight, 8, GetColor(0x4A352BFF));

    // --- STEP 4: DRAW THE DISTANT MOON (Blood Moon) ---
    Vector3 moonPos = { center.x - 60.0f, 30.0f, center.z - 120.0f };
    rlDisableLighting();
    DrawSphere(moonPos, 15.0f, GetColor(0xFF4400FF)); // Vivid blood moon
    rlEnableLighting();
}

void UpdateDesertLavaMap(float dt) {
    // Advance the magma's animation time
    s_lavaTime += dt * 1.5f;
}

void UnloadDesertLavaMap(void) {
    // Free resources (if any external textures were loaded)
}
```

---

## 7. Steps To Create & Ship A Map (For AI/Dev)

To add a new map, follow these steps:

1. **Step 1:** Create a new folder matching the map name under `maps/worlds/` (e.g. `maps/worlds/desert_lava/`).
2. **Step 2:** Create `.h` and `.c` files in that folder — prefer the Toolkit skeleton in section 6; only use the manual `rlgl` skeleton in section 6b for whatever the toolkit doesn't support yet.
3. **Step 3:** Run `make` at the project root in a terminal.
   - The CMake build will automatically run `generate_map_registry.py` to detect the new map, generate registration code into `core/maps_generated.h`, and link it into the game.
4. **Verify:** Launch the game (`./wuxing`), press **`K`** to cycle through maps and check how your new map renders!

---

## 8. Loading & Placing 3D Models In A Map

If you have 3D model files (e.g. bamboo `.obj`, a house `.gltf` with textures), bring them into a map with the following process:

### Step 1: Store the model files
Create a storage folder in the project, e.g.:
- Model: `assets/models/bamboo.obj` (or `.gltf`)
- Accompanying texture: `assets/textures/bamboo_diffuse.png`

### Step 2: Declare and load in the C file
Declare a `static Model` variable at the top of your map's `.c` file to hold the VRAM-loaded resource, load it in `Init`, and free it in `Unload`.

```c
#include "desert_lava.h"
#include "raylib.h"
#include "environment/environment_system.h"

static Model s_bambooModel;
static bool s_bambooLoaded = false;

void InitDesertLavaMap(void) {
    // Load the 3D model from assets
    s_bambooModel = LoadModel("assets/models/bamboo.obj");
    
    // If the model uses an external texture, load it and assign it into the model's material
    if (s_bambooModel.meshCount > 0) {
        Texture2D tex = LoadTexture("assets/textures/bamboo_diffuse.png");
        s_bambooModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    }
    s_bambooLoaded = true;
    
    // Other environment configuration...
}

void DrawDesertLavaMap(void) {
    if (s_bambooLoaded) {
        Vector3 treePos = { 5.0f, 0.0f, 3.0f };
        
        // 1. Draw the fake shadow flush to the ground (radius 0.40m, length 1.80m)
        Environment_DrawSmartShadow(treePos, ENV_SHAPE_CYLINDER, 0.40f, 1.80f);
        
        // 2. Draw the 3D bamboo model (use DrawModelEx to support rotation/scale)
        Vector3 rotationAxis = { 0.0f, 1.0f, 0.0f }; // Rotate around the vertical Y axis
        float rotationAngle = 45.0f; // Rotate 45 degrees
        Vector3 scale = { 1.5f, 1.5f, 1.5f }; // Scale up
        
        DrawModelEx(s_bambooModel, treePos, rotationAxis, rotationAngle, scale, WHITE);
    }
}

void UnloadDesertLavaMap(void) {
    if (s_bambooLoaded) {
        // Free the 3D model from VRAM.
        // NOTE: Raylib's UnloadModel automatically unloads materials and any textures
        // assigned to material maps. Do NOT call UnloadTexture beforehand to avoid double-free.
        UnloadModel(s_bambooModel);
        s_bambooLoaded = false;
    }
}
```

---

## 9. Uneven Terrain (Terrain & Heightmap) Design & Physics Limits

To create hilly terrain, slopes, or pits, you need to keep the distinction between **visual rendering (Graphics)** and **movement physics/collision (Physics/Collision)** of the current Engine in mind:

### A. Current Physics Behavior (Core's limitation)
Currently, the character/monster core physics in `sandbox_core.c` operates under these assumptions:
*   The arena floor is by default perfectly flat at height **`Y = 0.0f`**.
*   Elevated platforms are declared statically via a Pillars array (`pillars`): when a character jumps onto a pillar's top, their standing ground height (`currentGroundY`) is only raised to that pillar's height.
*   *Note:* A map plugin only decides the **graphics**. A map cannot change the Core's collision algorithm on its own unless the Core is updated with a Heightmap API.

### B. Solution 1: Purely Visual Uneven Terrain (Visual-only Hills)
If you only want the player to move on a flat `Y = 0` surface while the visuals show bumpy terrain:
1. Draw dirt mounds by scattering half-buried spheres (`DrawSphere`) or boxes (`DrawCube`).
2. Or load a rough 3D terrain mesh (Heightmap Mesh) drawn overlapping the `Y = 0` elevation.
*Advantage:* Extremely lightweight, easy to draw, no risk of the character getting stuck. The character glides smoothly through/over the gentle bumps.

### C. Solution 2: Creating Pits/Chasms (Holes & Cliffs)
To create sinkholes where a player **falling in gets pulled down by gravity into the abyss and dies**:
1. In the `Draw` function, draw terrain with holes left out (don't draw polygon mesh in that area, exposing dark empty space).
2. Since the Core currently only checks for ring-out when the player exceeds `arenaRadius` (`18.0f` from the center `(6.0f, 0.0f, 4.4f)`), if you want lethal holes *in the middle* of a map, you'll need to coordinate adding circular collision-check logic for that hole in the Core's physics file (or ask the Core Agent to set up an additional no-go/lethal zone, `NAT_CLIFF`).

---

## 10. Loading Textures For A Map (Rock, Sand, Water)

> Ground/path/rocks already have `MapProp_CreateGround`/`CreateStrip`/`CreateRocks` (section 1b) handling texture loading+assignment automatically — only read this section when you need a texture for some other prop type (section 8's free-form 3D model) that the toolkit doesn't yet have a dedicated function for.

To apply an image texture (e.g. rock texture `stone.png`, grass/dirt `grass.png`), there are two approaches depending on how you draw the terrain:

### A. Assigning a texture to an externally loaded 3D Model
```c
static Model s_rockModel;
static bool s_rockLoaded = false;

void InitMap(void) {
    s_rockModel = LoadModel("assets/models/rock.obj");
    
    // Load the rock texture from an image file
    Texture2D rockTex = LoadTexture("assets/textures/stone_diffuse.png");
    
    // Assign the texture to material 0's main color channel (Diffuse Map)
    s_rockModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = rockTex;
    s_rockLoaded = true;
}

void DrawMap(void) {
    if (s_rockLoaded) {
        DrawModel(s_rockModel, (Vector3){ 6.0f, 0.0f, 4.4f }, 1.0f, WHITE);
    }
}

void UnloadMap(void) {
    if (s_rockLoaded) {
        // Free the 3D model from VRAM.
        // NOTE: Raylib's UnloadModel already automatically unloads materials and any textures
        // assigned to material maps. Do NOT call UnloadTexture beforehand to avoid double-free.
        UnloadModel(s_rockModel);
        s_rockLoaded = false;
    }
}
```

### B. Applying a texture directly to hand-drawn `rlgl` geometry (e.g. the ground)
If you draw the arena floor with `rlgl`, you need to bind the texture ID and assign UV coordinates (`rlTexCoord2f`) per vertex:
```c
static Texture2D s_groundTex;

void InitMap(void) {
    s_groundTex = LoadTexture("assets/textures/grass_texture.png");
    // Enable texture repeat (Wrap Mode) if you want the texture to tile over a large area
    SetTextureWrap(s_groundTex, TEXTURE_WRAP_REPEAT);
}

void DrawMap(void) {
    rlSetTexture(s_groundTex.id); // Bind the texture
    rlBegin(RL_TRIANGLES);
        // Vertex 1
        rlTexCoord2f(0.0f, 0.0f); // UV coordinate (0,0)
        rlVertex3f(5.0f, 0.0f, 3.0f);
        
        // Vertex 2
        rlTexCoord2f(1.0f, 0.0f); // UV coordinate (1,0)
        rlVertex3f(6.0f, 0.0f, 3.0f);
        
        // Vertex 3
        rlTexCoord2f(0.5f, 1.0f); // UV coordinate (0.5,1)
        rlVertex3f(5.5f, 0.0f, 4.0f);
    rlEnd();
    rlSetTexture(0); // Unbind the texture when done
}

void UnloadMap(void) {
    UnloadTexture(s_groundTex);
}
```

---

## 11. Memory Optimization: Drawing An Entire Forest/Flower Carpet From 1 Model

> For scattered rocks, `MapProp_CreateRocks`/`MapProp_DrawRocks` (section 1b) already do this correctly for you — only read the rest of this section when scattering a different prop type (bamboo clumps, flower carpets...) with no dedicated toolkit function yet.

**Absolutely do NOT** call `LoadModel` once per bamboo stalk or per flower. This floods VRAM and crashes the game.
*   **Solution:** Load the model **exactly once** in `Init` to cache it in memory, then in the `Draw` function use a `for` loop to draw that same model at many different positions with randomized scale and rotation to build a forest or flower carpet.

### Sample code building a bamboo forest from 1 model:
```c
#define MAX_BAMBOO_TREES 30

static Model s_bambooModel;
static Vector3 s_bambooPositions[MAX_BAMBOO_TREES];
static float s_bambooRotations[MAX_BAMBOO_TREES];
static float s_bambooScales[MAX_BAMBOO_TREES];
static bool s_modelReady = false;

void InitMap(void) {
    s_bambooModel = LoadModel("assets/models/bamboo.obj");
    s_modelReady = true;

    // Randomly generate the bamboo forest's positions once here (do not generate inside Draw — causes stutter)
    for (int i = 0; i < MAX_BAMBOO_TREES; i++) {
        // Generate coordinates around the map's border (radius 10.0m to 14.0m)
        float angle = ((float)i / MAX_BAMBOO_TREES) * 2.0f * PI;
        float radius = 12.0f + (float)GetRandomValue(-200, 200) / 100.0f; 
        s_bambooPositions[i] = (Vector3){
            6.0f + cosf(angle) * radius,
            0.0f,
            4.4f + sinf(angle) * radius
        };
        
        s_bambooRotations[i] = (float)GetRandomValue(0, 360);
        s_bambooScales[i] = 1.0f + (float)GetRandomValue(-20, 20) / 100.0f; // Scale range 0.8f to 1.2f
    }
}

void DrawMap(void) {
    if (!s_modelReady) return;

    Vector3 rotationAxis = { 0.0f, 1.0f, 0.0f }; // Rotate around the Y axis

    // Loop drawing the whole forest
    for (int i = 0; i < MAX_BAMBOO_TREES; i++) {
        // 1. Draw the shadow matching that tree's position (radius 0.35m, length 1.80m)
        Environment_DrawSmartShadow(s_bambooPositions[i], ENV_SHAPE_CYLINDER, 0.35f, 1.80f);
        
        // 2. Draw the bamboo model at that position
        Vector3 scaleVec = { s_bambooScales[i], s_bambooScales[i], s_bambooScales[i] };
        DrawModelEx(s_bambooModel, s_bambooPositions[i], rotationAxis, s_bambooRotations[i], scaleVec, WHITE);
    }
}

void UnloadMap(void) {
    if (s_modelReady) {
        UnloadModel(s_bambooModel);
        s_modelReady = false;
    }
}
```
*Similarly, for a grass or flower carpet, load just one small flower/blade-of-grass model, then loop generating hundreds of nearby random points to cover the arena surface in green.*

---

## 12. Snapping Objects To Uneven Terrain (Snapping to Terrain)

When a map is no longer flat but has hilly terrain (Heightmap), you **cannot** leave a tree's or house's position fixed at `Y = 0.0f`, since they'd float in midair or get buried underground.

### Solution: Query height from the Heightmap image (CPU Height Query)
We use a C helper function that reads a Heightmap image's pixel value (a grayscale image representing height: white is a mountain peak, black is a valley) at coordinate `(X, Z)` and converts it into an actual `Y` height.

#### Height-computing helper function:
```c
// Gets the Y height at a world XZ coordinate based on a Heightmap image
float GetHeightmapHeight(Image heightmap, Vector3 terrainSize, Vector3 terrainCenter, float x, float z) {
    float halfWidth = terrainSize.x / 2.0f;
    float halfLength = terrainSize.z / 2.0f;
    
    // 1. Convert World XZ coordinates to image Pixel (U, V) coordinates
    float normX = (x - (terrainCenter.x - halfWidth)) / terrainSize.x;
    float normZ = (z - (terrainCenter.z - halfLength)) / terrainSize.z;
    
    int pixelX = (int)(normX * heightmap.width);
    int pixelZ = (int)(normZ * heightmap.height);
    
    // 2. Clamp the pixel coordinates within the image bounds
    if (pixelX < 0) pixelX = 0;
    if (pixelX >= heightmap.width) pixelX = heightmap.width - 1;
    if (pixelZ < 0) pixelZ = 0;
    if (pixelZ >= heightmap.height) pixelZ = heightmap.height - 1;
    
    // 3. Read that pixel's color (assuming a grayscale image, take the Red channel value 0-255)
    Color pixel = GetImageColor(heightmap, pixelX, pixelZ);
    
    // 4. Convert the 0-255 value into a Y elevation relative to the terrain's max height (terrainSize.y)
    float height = ((float)pixel.r / 255.0f) * terrainSize.y;
    return height;
}
```

#### How to apply it in a Map's code:
```c
static Model s_terrainModel;
static Model s_treeModel;
static Image s_heightmapImage;
static Vector3 s_terrainSize = { 36.0f, 3.0f, 36.0f }; // Width 36m, max height 3m, depth 36m
static Vector3 s_center = { 6.0f, 0.0f, 4.4f };

// Random positions for 10 bamboo trees
static Vector3 s_treePositions[10];

void InitMap(void) {
    // 1. Load the terrain mesh from the Heightmap image to render it in 3D
    s_heightmapImage = LoadImage("assets/heightmaps/terrain_height.png");
    Mesh mesh = GenMeshHeightmap(s_heightmapImage, s_terrainSize);
    s_terrainModel = LoadModelFromMesh(mesh);
    s_terrainModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = LoadTexture("assets/textures/grass_diffuse.png");
    
    s_treeModel = LoadModel("assets/models/tree.obj");

    // 2. Scatter trees, automatically snapping them to the hilly terrain
    for (int i = 0; i < 10; i++) {
        float x = s_center.x + (float)GetRandomValue(-1200, 1200) / 100.0f; // +/- 12m
        float z = s_center.z + (float)GetRandomValue(-1200, 1200) / 100.0f; // +/- 12m
        
        // Query the heightmap image to get the Y value
        float y = GetHeightmapHeight(s_heightmapImage, s_terrainSize, s_center, x, z);
        
        s_treePositions[i] = (Vector3){ x, y, z };
    }
}

void DrawMap(void) {
    // Draw the hilly terrain
    DrawModel(s_terrainModel, (Vector3){ s_center.x - s_terrainSize.x/2.0f, 0.0f, s_center.z - s_terrainSize.z/2.0f }, 1.0f, WHITE);
    
    // Draw the trees, now snapped to the correct height
    for (int i = 0; i < 10; i++) {
        Environment_DrawSmartShadow(s_treePositions[i], ENV_SHAPE_CYLINDER, 0.40f, 1.80f);
        DrawModel(s_treeModel, s_treePositions[i], 1.0f, WHITE);
    }
}

void UnloadMap(void) {
    UnloadImage(s_heightmapImage); // Free the CPU-side image data
    UnloadModel(s_terrainModel);
    UnloadModel(s_treeModel);
}
```

---

## 13. Virtual Trigger Zones (Elemental Zones) — ../../ROADMAP.md Module 2

Map = pure data: each map only declares the **POSITION** of elemental zones; the
modifier rule (Water = -50% cooldown in a River...) lives centrally in
`game/game_rules.h` (see `game/docs/API.md` §3), NOT in the map.

API (part of `core/map_manager.h`, state of the currently active map):

```c
typedef enum { NAT_NONE = 0, NAT_RIVER, NAT_FOREST, NAT_DESERT_ZONE } NatureZoneType;

typedef struct {
    NatureZoneType type;
    Vector3 center;   // flush to the ground, y = 0
    float   radius;   // XZ distance check (same as Entity_GetNearbyTargets)
} MapZone;

#define MAX_MAP_ZONES 16

void MapManager_SetZones(const MapZone *zones, int count); // call in the map's Init
int            Map_GetZoneCount(void);
const MapZone *Map_GetZone(int index);        // NULL if index is invalid
NatureZoneType Map_QueryZoneAt(Vector3 pos);  // NAT_NONE if outside every zone
void MapManager_DebugDrawZones(void);         // debug rings colored by type (inside BeginMode3D)
```

Rules:
- Zones are **automatically cleared when the map changes** (`MapManager_SetActiveIndex`
  clears before calling the new map's `Init`) — a map with no zones doesn't need
  to call anything.
- A map MUST draw a **visual cue** matching each zone's position (No Tutorial —
  players discover it themselves). Example: `DEFAULT_ARENA` draws 3 self-lit
  vertex-color gradient discs (water blue / forest green / sand yellow, alpha 255 —
  see `maps/worlds/default_arena/default_arena.c`; same technique as a floor
  plate, since a lit material would go black in the night arena).
- Adding a new map with a zone = add a `static const MapZone zones[]` array +
  call `MapManager_SetZones` in `Init{Prefix}Map` + draw the visual cue. No
  engine change needed.

Current consumers: `game/game_screen.c` (applies the rule to the player every frame),
`combat/combat.c` (Earth projectiles in `NAT_FOREST` take -50% damage).
Autotest: `map_trigger_zones` in `main.c`.

`MapSkyDome` owns its model and borrows its cached ResourceManager shader. Draw opaque terrain/props first, then sky and the cloud sheet. Clouds retain a flat, two-triangle opaque plane and write their native surface depth; placing the sheet above the cliff bottom covers submerged terrain consistently for depth-based fog. Cloud world coordinates use explicit translation because the engine's `matModel` includes the view transform.

`MapProp_SetCloudSeaBoundaryContours` bakes one indexed, textured mist ribbon from closed map-local loops. Plateau interior must be on the left of each directed edge: outer loops are counterclockwise in XZ, holes clockwise. Concave contours, disjoint islands, holes, and varying contour heights are supported. Repeated closing endpoints are accepted. Input points are copied into geometry, so the caller can free them. Miter lengths are bounded at sharp corners. Style distances are metres; opacity is 0..1. Invalid input/allocation failure retains the previous model. Zero contours clears it. The 16-bit indexed mesh supports at most 32,760 contour points.

`MapProp_SetCloudSeaGroundBoundary` derives outer contours from a horizontal slice of actual terrain triangles, including indexed and duplicated unindexed meshes. `contourHeight` is relative to the map's draw center Y. Endpoint hashing joins the segments; interior depression loops (lakes) are excluded. Derived contours are simplified to a 0.10m tolerance; terrain/collision geometry is unchanged. Flat meshes without a descending rim should supply explicit contours instead. Non-manifold/open slices or more than 8,192 slice endpoints return false. These operations happen once at initialization.

`MapProp_DrawIslandMist` draws the cached ribbon at the same world center as its terrain, in the transparent pass. It uses one 256px baked periodic RGBA strip, one default-shader texture sample, and no simulation, searches, allocations, noise evaluation, or vertex updates per frame. Depth testing remains active; depth writes and culling are disabled with flushed/restored state. `MapProp_UnloadCloudSea` unloads both its models; its textures are borrowed. Regenerate the strip with `/usr/bin/python3 maps/toolkit/generate_cloud_mist.py` (NumPy/Pillow). `MapIslandBoundary` and its rectangle setters remain compatibility descriptors; the cloud setter no longer builds a raised bank. New map boundaries should use the contour API.

`WUXING_NO_CLOUD_SEA=1` suppresses the Verdant Path background sheet for same-binary frame-cost comparisons; it is a measurement switch, not a quality preset.

Cloud noise uses a separate ResourceManager mipmapped trilinear/repeat variant. Terrain, strips, rock materials, and petals request immutable mipmapped variants; anisotropic requests first establish trilinear filtering so unsupported anisotropy still selects mip levels. Allocation failure retains legacy load-time configuration. Draw opaque terrain first, then sky and the cloud sheet. The opaque sheet tests against the foreground and replaces only deeper surfaces with its native cloud-surface depth. The transparent rim mist preserves depth. Sky/cloud/terrain uniforms must be uploaded inside their active shader scopes; uniform locations are cached at initialization. Unload each map model, leaving cached shaders/textures to ResourceManager.

## Patch Log

| Date | Editor (human/AI) | Section edited | Based on which source | Tier |
|---|---|---|---|---|
| 2027-01-01 | Codex | Open World Dev landscape layer mask | `map_manager.c` | Ground-truth |
| 2027-01-01 | Codex | Terrain biome variants | `map_props_ground.inl` | Ground-truth |
| 2027-01-01 | Codex | Open World grass and time preview | `map_manager.c`, `map_props_grass_edit.inl`, `map_foliage_grid.c`, `map_props_lighting.inl` | Ground-truth |
| 2027-01-01 | Codex | Three grass sizes and meadow placement | `map_props.h`, `map_props_meadow.inl`, `map_props_flora.inl` | Ground-truth |
| 2027-01-01 | Codex | Meadow gust direction and flora update timing | `meadow_wave.glsl`, `meadow_bend.glsl`, `map_world.inl` | Ground-truth |
| 2027-01-01 | Codex | Debris visibility and map profiling | `map_props_debris.inl`, `debris_instanced.vs`, `map_profile.h`, `map_world.inl`, `bai_dau.c`, `scripts/summarize_map_passes.py` | Ground-truth |
| 2026-12-31 | Codex | Meadow compute fields, near template and velocity queues | `map_props_meadow_parametric.inl`, `meadow_cull.comp`, `map_props_nature.inl`, `main.c` | Ground-truth |
| 2026-12-31 | Codex | §1b Ground displacement query | `map_manager.h`, `map_manager.c`, `default_arena.c` | Ground-truth |
| 2026-12-21 | Codex | §1b Đồ Bàn, gates and Champa kit | `map_earthwork.c`, `do_ban.c`, `map_champa_kit.c`, `test_do_ban.py`, site and museum references above | Ground-truth and inferred reconstruction |
| 2026-12-21 | Codex | §1b Cổ Loa and Đông Sơn props | `map_dong_son.inl`, `co_loa.c`, museum and archaeological references above | Ground-truth and inferred reconstruction |
| 2026-12-19 | Codex | Rock terrain fit, groups and roadside clusters | `map_props.h`, `map_props_rocks.inl`, `lam_kinh_road_flora.inl`, `test_rock_placement.py` | Ground-truth |
| 2026-12-18 | Codex | Shared karst mesh and clearance, Long Quang passage, story terrain and shelter | `map_karst.h`, `nui_mat_rong.c`, `nui_mat_rong.inl`, `test_mat_rong.py`, sources above | Ground-truth and inferred reconstruction |
| 2026-12-18 | Codex | Settlement materials, framing and Lam Kinh layout | `map_village_kit.c`, `map_imperial_kit.c`, `lam_kinh_citadel.inl`, cited field reports | Ground-truth and inferred reconstruction |
| 2026-12-18 | Codex | Lam Kinh route, bridge queries, data zones and captures | `map_bridge.h`, `map_props_surface.inl`, `map_zone_data.c`, `bai_dau.c`, `capture_bai_dau.sh` | Ground-truth |
| 2026-12-18 | Codex | Static mesh packing and village bake trace | `map_props_mesh_index.inl`, `map_village_kit.c` | Ground-truth |
| 2026-12-14 | Codex | Shared species, bamboo placement and branch normal and roughness atlas | `map_props_trees.inl`, `tree_bark.glsl`, `generate_tree_bark_material.py` | Ground-truth |
| 2026-12-14 | Codex | Landmark and instanced bark selection | `map_props.h`, `map_props_trees.inl`, `tree_instanced.vs`, `tree_bark.glsl` | Ground-truth |
| 2026-12-14 | Codex | Landmark tree LOD, surface and shadow calls | `map_props.h`, `map_props_trees.inl`, `bai_dau.c`, `capture_bai_dau.sh` | Ground-truth |
| 2026-12-13 | Codex | Adaptive grass curves and Bãi Dâu field controls | `map_props_meadow_parametric.inl`, `meadow_cull.comp`, `bai_dau_flora.inl`, `bai_dau.c`, `capture_bai_dau.sh` | Ground-truth |
| 2026-12-13 | Codex | Tree shadow group bounds and diagnostics | `maps/toolkit/map_props_trees.inl` | Ground-truth |
| 2026-12-13 | Antigravity | Shadow sharpness, speckle removal & performance: 4-tap early-out 3×3 C1 B-spline PCF, world-meter bias + sin(theta) normal offset, `EnvShadow_GetActiveLightVP()`, sun-broadside texel-stable grass shadow casters + grass-on-grass self-speckle rejection, batched/textureless village shadow pass | `env_shadow.h`, `env_shadow.c`, `map_shadow.c`, `shaders/map_shadow.glsl`, `shaders/nature_parametric.glsl`, `shaders/nature_surface.glsl`, `shaders/map_surface.fs`, `shaders/ground_splat.fs`, `core/shaders/surface_lit.fs`, `map_props_nature.inl`, `map_props_trees.inl`, `map_props_meadow.inl`, `map_props_rocks.inl`, `map_props_surface.inl`, `bai_dau.c` | Ground-truth |
| 2026-12-13 | Antigravity | Unified `MapWorld` landscape foundation, generalized surface/region/lighting/landmark/collider/shelter/rim/ore-shadow toolkit modules, and grass blade min/max height & width guardrails with stratified per-clump height variation | `map_world.h`, `map_world.inl`, `map_props.h`, `map_props_meadow.inl`, `map_props_flora.inl`, `map_props_surface.inl`, `map_props_region.inl`, `map_props_lighting.inl`, `map_props_trees.inl`, `map_props_rocks.inl`, `map_props_ground.inl`, `map_props_dem.inl`, `map_props_debris.inl`, `map_props_cull.inl`, `shaders/map_surface.vs/.fs`, `shaders/nature_parametric.glsl`, all 6 worlds under `maps/worlds/` | Ground-truth |
| 2026-12-13 | Codex | Ground masks and shared debris | `map_props_debris.inl`, `debris_instanced.vs`, `debris.fs`, `ground_splat.fs`, `map_props_ground.inl` | Ground-truth |
| 2026-12-13 | Codex | Shared terrain sampling, material coverage, relief and fixed views | `terrain_layers.glsl`, `terrain_surface.glsl`, `terrain_relief.glsl`, `map_props_ground.inl`, `bai_dau_village.fs`, `scripts/capture_bai_dau.sh` | Ground-truth |
| 2026-12-12 | Codex | Shared island flora, rooted wildflowers, biome colours and shadow geometry | `map_props_island_flora.inl`, `map_props_wildflowers.inl`, `meadow_palette.glsl`, `meadow_bend.glsl`, `flower_geometry.glsl` | Ground-truth |
| 2026-12-12 | Codex | Shared grass placement, root coverage and habitat | `map_props_flora.inl`, `map_props_meadow.inl`, `map_ecology.c`, `meadow_palette.glsl` | Ground-truth |
| 2026-12-12 | Codex | Village materials, canopy and quality checks | `bai_dau_village.fs`, `map_props_nature.inl`, `map_props_trees.inl`, `scripts/capture_bai_dau.sh` | Ground-truth |
| 2026-12-12 | Codex | Bounds, sky, reeds and village captures | `map_props.h`, `bai_dau_village.fs`, `scripts/capture_bai_dau.sh` | Ground-truth |
| 2026-12-08 | Codex | Built-in flower field texture selection | `map_props_flora.inl` | Ground-truth |
| 2026-12-04 | Codex | Broadleaf shoot geometry, atlas, LOD, and leaf lighting | `map_props_trees.inl`, `tree_foliage.fs`, `tree_shadow_instanced.vs` | Ground-truth |
| 2026-12-02 | Codex | Ecology influence scopes, meadow atlas and petal filtering | `map_props_influence.inl`, `map_props_meadow_parametric.inl`, `flower_parametric.fs` | Ground-truth |
| 2026-12-02 | Codex | Meadow, flower and cỏ lau light-space caster bounds | `map_props_meadow.inl`, `map_props_flowers.inl`, `map_props_colau.inl` | Ground-truth |
| 2026-11-27 | Codex | Rock variant LOD and lighting setup | `map_props.h`, `map_props_rocks.inl`, `prop_lit.fs` | Ground-truth |
| 2026-10-17 | Antigravity | AAA map visual upgrade based on WebGL meadow reference: botanical spindle seedheads & varieties (rye, wild clover bloom, silvergrass), warm golden sunlit tip shift, V-crease 3D fold, curved normal canopy blend (mix 0.30 w/ up), forward cubic SSS flare & waxy cuticle glint, 3-band botanical canopy palette (deep moss, lush clover, sunlit gold), distant terrain passing wind waves & SSS back-scatter, contact hardening shadow tuning | maps/toolkit/map_props_meadow.inl; maps/toolkit/map_props_meadow_parametric.inl; maps/toolkit/shaders/nature_parametric.glsl; maps/toolkit/shaders/nature_opaque.fs; maps/toolkit/shaders/nature_surface.glsl; maps/toolkit/meadow_palette.h; maps/toolkit/shaders/meadow_palette.glsl; maps/toolkit/shaders/ground_splat.fs; maps/toolkit/map_props_ground.inl; maps/toolkit/shaders/flower_shadow.fs | Ground-truth |
| 2026-10-12 | Codex | DEM provenance, native terrain analysis, packed heightfield and terrain water APIs | maps/pipeline/dem_pipeline.py; maps/toolkit/map_props.h | Ground-truth |
| 2026-10-09 | Codex | Explicit meadow growth form, visibility fade and shared HDR sunlight | maps/toolkit/map_props.h; map_props_meadow_parametric.inl; maps/worlds/verdant_path/verdant_path.c | Ground-truth |
| 2026-10-09 | Codex | Canonical far-blade shape and visible/shadow validation | maps/toolkit/shaders/nature_parametric.glsl; maps/toolkit/map_props_nature.inl; maps/tests/test_meadow_parametric.py; maps/tests/test_meadow_world_space.py | Ground-truth |
| 2026-10-09 | Codex | Shared meadow palette, hemispheric canopy lighting and terrain relief | maps/toolkit/meadow_palette.h; shaders/meadow_palette.glsl; shaders/nature_surface.glsl; scripts/generate_island_heightmap.py; maps/tests/test_verdant_heightmap.py | Ground-truth |
| 2026-10-06 | Codex | Typed rooted receiver channels, material properties and drag ownership | maps/toolkit/map_props_nature.inl; maps/tests/test_nature_local_wind.py | Ground-truth |
| 2026-10-06 | Codex | Rooted Newton-force spring response, ground-relative local wind and periodic diagnostics | maps/toolkit/map_props_nature.inl; maps/tests/test_nature_local_wind.py | Ground-truth |
| 2026-10-05 | Codex | Arbitrary contour mist, terrain extraction, flat background plane | maps/toolkit/map_props_boundary_contour.inl; map_props.h; tests/test_island_boundary.py | Ground-truth |
| 2026-10-05 | Codex | Shared floating-plain perimeter, cached sky shader, background depth policy, baked rim wisps | maps/toolkit/map_props.h; map_props_boundary.inl; map_props_cloud.inl; shaders/cloud_sea.vs | Ground-truth |
| 2026-10-05 | Codex | Cloud minification filtering | maps/toolkit/map_props_cloud.inl; core/resource_manager.h | Ground-truth |
| 2026-10-04 | Codex | Opt-in sky, per-cloud tiling, active water/cloud shader scopes and metric heightmap | `maps/toolkit/map_props.h`, `maps/toolkit/map_props_sky.inl`, `maps/toolkit/map_props_cloud.inl`, `scripts/generate_island_heightmap.py` | Ground-truth |
| 2026-10-03 | Codex | Translation-only parametric meadow world-space contract | `maps/toolkit/map_props_meadow_parametric.inl`, `maps/toolkit/shaders/nature_lit_parametric.vs`, `maps/toolkit/shaders/nature_shadow_parametric.vs`, `maps/tests/test_meadow_world_space.py` | Ground-truth |
| 2026-10-03 | Codex | Prop material coordinate-space and active-camera contract | `maps/toolkit/prop_lit.c`, `maps/toolkit/shaders/prop_lit.fs`, `maps/tests/test_prop_lighting_space.py` | Ground-truth |
| 2026-10-03 | Codex | Exact water wake upload cache and lifecycle | `maps/toolkit/map_props_nature.inl`, `maps/toolkit/map_props.h`, `maps/tests/test_water_wave_upload.py` | Ground-truth |
| 2026-10-02 | Codex | Shared grass atlas, optional compact submissions and ordering, botanical variation, derived terrain relief | `maps/toolkit/map_props_meadow_parametric.inl`, `maps/toolkit/map_props_nature.inl`, `maps/toolkit/shaders/ground_splat.fs` | Ground-truth |
| 2026-10-02 | Codex | Per-tuft visible LOD and narrower distant fog | `maps/toolkit/shaders/nature_parametric.glsl`, `maps/worlds/verdant_path/verdant_path.c` | Ground-truth |
| 2026-09-26 | Codex | Reusable meadow shadow contract | `maps/toolkit/map_props_nature.inl`, `environment/env_shadow.c` | Ground-truth |
| 2026-09-26 | Codex | Radial water depth and shore transparency contract | `maps/toolkit/map_props_nature.inl`, `maps/toolkit/shaders/water_surface.fs` | Ground-truth |

### DEM assets and terrain water

`maps/pipeline/dem_pipeline.py DEM.tif --prefix song_quao --out-dir assets/maps/song_quao`
accepts uncompressed, north-up, single-band GeoTIFFs in a projected metre CRS.
NoData, pixel spacing, CRS and source digest are retained in `_manifest.json`.
Source slope/aspect, curvature, topographic position, contributing area and TWI
are computed before game compression; `_analysis.npz` samples those fields onto
the game grid and includes the recomputed game drainage, terrain and water.
Geology outputs are exposed-substrate/deposition **proxies**, biology is habitat
suitability, and the largest connected lowland plateau is an **inferred** lake.
`--lake-level` supplies its source elevation; bathymetry remains reconstructed.
The valid DEM footprint is not asserted to be a delineated catchment.

`_water_height.png` RG stores a big-endian uint16 normalized over
`HEIGHT_RANGE + CLIFF_DEPTH`, offset by `-CLIFF_DEPTH`; B indicates wet nodes,
A the inferred lake. Interpolate the two terrain triangles per raster cell,
then compare against ground. `_water.obj` is clipped from those same triangles;
UV.x stores vertical water depth in metres. `_habitat.png` uses the existing
coverage/growth/moisture/habitat contract; `_habitat_distance.png` stores signed
road/shore distances. `_landform.png` classes and inference limits are in the manifest.

`MapProp_CreateTerrainWater(meshPath, config)` loads the baked world-space OBJ
with `WATER_SHAPE_TERRAIN` (append-only enum value 3), no synthetic bank/bed or
wake grid. Ground remains the bed; depth comes from UV.x, independent of camera.
The map owns water-height queries from its companion raster. Existing analytical
`MapProp_SampleWaterBed` does not apply to this shape. Model lifetime uses the
normal water unload function; textures/shaders remain ResourceManager-owned.

`MapProp_CreateGroundHeightfield16` decodes `_heightfield.png` RG as uint16;
its signature matches `MapProp_CreateGroundHeightmapEx`. It accepts at most
65,535 nodes, uses indexed immutable geometry, and keeps collision on the same
triangles. The 8-bit `_island_heightmap.png` is a preview/legacy asset.
`WUXING_GROUND_MESH=legacy` expands the exact same 16-bit geometry for A/B timing.
The existing 8-bit loader retains its previous behavior. `_terrain_metrics.png`
is slope/60°, normalized TWI, signed TPI/100 m + 0.5; `_substrate_proxy.png`
is exposed substrate/deposition potential/moisture. Quantitative values live in NPZ.

`_source_analysis.npz` retains native cropped source-grid elevation, slope,
aspect, curvature, topographic position, TWI, contributing area, D8 directions,
outlet basin IDs, primary catchment and lake candidate. Its origin follows the
manifest's source origin plus crop offset. Invalid metric cells are NaN; basin
ID zero is outside. `_main_catchment_mask.png` is the game-grid preview of the
catchment draining to the largest-accumulation source outlet; the manifest
records its area separately from the full valid DEM footprint. Raster-edge
outlets remain potentially truncated by the supplied DEM.

Slope uses projected metre spacing, consistent with [GDAL's slope units](https://gdal.org/en/stable/programs/gdal_raster_slope.html).
TWI uses contributing area per contour width divided by slope, consistent with
[the GRASS topographic-index definition](https://grass.osgeo.org/grass85/manuals/r.watershed.html).
The implementation is a local D8 bake, not an invocation of GRASS.

`MapProp_GetVisibleWaterBoxes(BoundingBox *outBoxes, int maxBoxes)` (`maps/toolkit/map_props.h`) returns the world-space AABBs of water surfaces drawn this frame, padded downward by `maxDepth + 0.50 m` (riverbed depth under `rlDisableDepthMask()`), upward by `waveHeight + 0.35 m`, and XZ by `1.5 m`, for feeding `SSR_SetWaterBounds`.

`VillageScene_DrawOpaqueEx` and `VillageScene_DrawOverlayAndDynamicEx` (`maps/toolkit/map_village_kit.h`) extend `VillageScene_DrawOpaque` / `VillageScene_DrawOverlayAndDynamic` by accepting a `noStoneShader` (`MAP_SURFACE_NO_STONE_WEATHER`) and pre-baked `surfaceGrain` LUT texture (`VILLAGE_SURFACE_GRAIN_LUT`) so non-stone village groups and overlays skip procedural stone-weathering ALU without altering shading.

- 26/10/2026: **DEM Island Pipeline Modularization**: Extracted generic DEM island runtime queries (`MapDemIsland`, `MapDem_*`), procedural vegetation placement algorithms (`MapFlora_GenerateReedPlacements`, `MapFlora_GeneratePampasPlacements`), rock item population/sinking (`MapProp_PopulateRockItems`, `MapProp_AddCragPlacements`), atmospheric spores system (`MapFluffSystem`), shadow grid snapping (`MapProp_SnapShadowFocus`), and skip mask profiling (`MapProp_GetSkipMask`) from `maps/worlds/song_quao/song_quao.c` into `maps/toolkit/`. `song_quao.c` now exclusively contains map-specific constants, flora density tuning, color palettes, and lighting setups.
- 02/12/2026: Independent tree and shrub caster contract, diagnostics, and DEM callback wind inputs. Ground-truth from `map_props_trees.inl`, `map_props_shrubs.inl` and `map_props_dem.inl`.
- 02/01/2027: Documented `MapProp_GetVisibleWaterBoxes` (`map_props.h`/`map_props_water.inl`/`map_props_nature.inl`) and `VillageScene_DrawOpaqueEx` / `VillageScene_DrawOverlayAndDynamicEx` (`map_village_kit.h`/`map_village_kit.c`). Ground-truth.
