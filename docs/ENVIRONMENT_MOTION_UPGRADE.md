# Environment & Motion System Upgrade — Engineering Tracker

> Living engineering log for the comprehensive Environment, Motion, Rendering, Volumetric Fog, Sky/Cloud, and Martial-Arts Coupling upgrade (`ENVIRONMENT_UPGRADE_TASK.md`).
> Platform tested: macOS (Intel Iris Graphics 6000, Vulkan 1.1 via `rlvk`/MoltenVK). Android/Mali hardware is **not** locally connected; Mali-specific shader/Vulkan rules are enforced statically and marked accordingly.

---

## 1. Status Checklist

Status legend: `TODO` | `IN PROGRESS` | `IMPLEMENTED` | `TESTED` | `BENCHMARKED` | `BLOCKED`

| ID | Work Group | Status | Notes |
|---|---|---|---|
| **Audit** | Full Architecture & Baseline Audit | `BENCHMARKED` | Baseline tests & captures complete |
| **P0.1** | Unified Simulation Clocks (`TimeFX`, pause/slow-mo/hitstop, determinism) | `TESTED` | `TimeFX_SetStep`/`UnscaledSimDelta`/`SimDelta`, `TimeFX_Elapsed` sim-driven, duplicate `KEY_B`/`KEY_V` removed |
| **P0.2** | Explicit Simulation Phases & MotionField/Wind Ownership | `TESTED` | Phase 1 (Producers) -> Phase 2 (`MotionFields`/`Wind`/`Environment`) -> Phase 3 (Consumers); dirty-epoch `MotionGpuScene` cache |
| **P0.3** | Swept Pressure Waves, Substep Time-Offset Parity & Impulse Fixes | `TESTED` | Exact analytical swept spherical wave CPU+GPU, unified `startDelaySec` + grace frame, grass/foliage/particle/granular/trail fixes |
| **P0.4** | Complete Map-Switch Teardown | `TESTED` | `Wind_Reset`, `Weather_ResetImmediate`, `Atmosphere_Reset`, `MapManager_SetBeforeSwitchCallback`, `Main_OnBeforeMapSwitch` |
| **P0.5** | Repair Broken Baseline Tests & P0 Regression Suite | `TESTED` | Fixed `atmosphere_motion_test`, `cloud_shadow_test`, `volumetric_fog_volume.inl`, `frame_delta_determinism_test`, `AutoTest_AtmosphereFogStep`; added `motion_scheduling_parity_test` |
| **P1.1** | Build/Shader Paths, Active Landmines (§10, §15, §25, §28), Depth & Camera Parity | `TESTED` | `CMakeLists.txt` copies, `screen_distort.c` paths/UBO, 2-slot depth ping-pong, `LiquidSurface` §15 fix, `wuxia_shield.fs` linear depth, `CameraFX_Shake` meter-scale, `RenderScale_Frame` ms |
| **P1.2** | TAA Overhaul & Spatial AA / PostFX Fixes | `TESTED` | `TAA_HasValidHistory` 1st-frame fix, LDR YCoCg reactive mask, immediate VRAM release on disable/menu, `fxaa.fs` & `post_process.fs` alpha fix, `PostFX_Unload` |
| **P1.3** | Render Pipeline Performance Wins | `BENCHMARKED` | Removed stray swapchain & distort clears, throttled exposure + 8×8 grid, gated `WorldRefraction`, color-only `MetaballFX` & `Gas` clear removal |
| **P2.0** | Volumetric Fog Foundations & Bug Fixes | `TESTED` | `ShaderPreprocessor_Load`, `!atmos.enabled` local volume fix, `IGNORE_FOCUS_CLEARANCE`, Mali `textureLod`, `surface_lit.fs` double-fog guard, top-down `fogForward` guard, distance+priority ranking, repaired fog tests |
| **P2.1** | Volumetric Density Carving (Volumetric + Height Fog + MotionFields) | `TESTED` | `MAX_FOG_CARVERS=32` static pool (`SPHERE`/`CAPSULE`/`BOX`/`DIRECTIONAL_WAVE`/`PATH_TUBE` CPU tessellation), rim compression, recovery envelope, `MotionFields_CollectFogCarvers` |
| **P2.2** | Procedural Density Advection (Dual-Phase Inverse Warp) | `TESTED` | `FogVolume_SetAdvection` (`CURL`/`VORTEX`/`TOROIDAL`/`THERMAL_PLUME`/`SHEAR_WAKE`), dual-phase warp + Mali-safe non-sin 3D noise + distance LOD |
| **P2.3** | Emissive Volumetric Media (Exact Beer-Lambert HDR) | `TESTED` | `FogVolume_SetOptics` ($\sigma_s/\sigma_a/\mathbf{L}_e/g$), `FogPhiTau` small-$\tau$ Taylor limit (pure emission at $\sigma_t=0$), HDR > 1 FP16 clamp `<=64.0`, legacy `emissive` wired |
| **P2.4** | Temporal Volumetric Reconstruction & Benchmark | `BENCHMARKED` | Lazy 2-slot half-res ping-pong + `prevDepth` reprojection; gated via `WUXING_VOL_TEMPORAL` (`51.36 ms` vs `52.40 ms` static volumetric, `-1.04 ms`) |
| **P3.1** | Night Mode, Dynamic ToD & Cloud Sea Horizon Bug Fixes | `BENCHMARKED` | Fixed 5 maps clobbering night mode, continuous `Environment_GetNightFactor()`, `cloud_sea.fs` nadir singularity & horizon seam, `mau_son` draw order, arc-length boundary UVs |
| **P3.2** | Cloud Sea & Analytical Atmospheric Scattering Upgrade | `BENCHMARKED` | Analytical Rayleigh + Mie + Ozone in `map_sky.glsl`, multi-scale Beer-Powder cloud sea + silver lining, `AtmosphereProfile.optics` wired to fog & `water_surface.fs` (`u_hazeColor`, `u_nightFactor`) |
| **P4.1** | Extended Receiver Masks & Typed-Field-to-Wind Bridge | `TESTED` | Appended `FOG=16`/`CLOTH=32`/`WATER=64`/`GRANULAR=128`/`ALL_ENV=255` (ABI v1 `4960` unchanged), typed-field `Motion_PublishWind` bridge, skipped published prefix in grass CPU accum |
| **P4.2** | Connect All Environmental Receivers | `TESTED` | Trees (`seismic_displacement.glsl`), Water SWE (6×6 overlap probe), Cloth (`TimeFX_Elapsed` + `MOTION_RECEIVER_CLOTH` + 35 m/s² clamp), Motes (force waves), FogVolumes (bg wind), Granular DEM (`u_bgWindVel` + `GRANULAR` mask), Legacy Trails (`MOTION_RECEIVER_TRAIL` + bg wind) |
| **P4.3** | Reusable Martial-Arts Authoring Primitives & Surface-State Zones | `TESTED` | `core/motion/motion_env_recipe.h/.c` (6 composable recipes + `MotionRecipeEnvHooks`), timed `SCORCH`/`FROST`/`WET` surface-state zones (`u_grassZoneKindMask`), `wind_system_test` 94/94 & `environment_martial_coupling_test` 32/32 |

---

## 2. Current Architecture & Confirmed Baseline Findings

### 2.1 Baseline Build & Test Matrix (Commit `f53ceda7`)
- **Build:** `cmake --build build -j4` — **PASS** (0 errors).
- **Validators:** `validate_shader_includes.py` (73 shaders), `validate_vfx_surface_registry.py` (32 profiles), `validate_vfx_surface_contract.py` (36 draw sites) — **ALL PASS**.
- **Runtime Vulkan Autotest (`WUXING_AUTOTEST=1 ./build/wuxing`):** **PASS** (exit code 0).
- **Standalone Core Headless Tests (`scripts/run_core_tests.sh`):**
  - `motion`: 17/21 passed. **Baseline failures:** `atmosphere_motion_test` (build fail: missing stubs after `atmosphere.c` update), `flame_motion_vector_test` (2 shader string checks — pre-existing), `guided_motion_test` (build fail — pre-existing), `liquid_motion_profile_test` (pre-existing).
  - `fog`/`volumetric`: 1/8 passed (`volumetric_fog_quality_test` only). **Baseline failures:** 6 tests read obsolete `core/volumetric/shaders/` paths; `volumetric_fog_shape_upload_test` fails build (`volumetric_fog_volume.inl` missing `<math.h>`).
  - `frame_delta_determinism_test`: **FAIL** (4 `.inl` files use `GetFrameTime()`/`GetTime()`).
  - `fxaa_pass_test`: **FAIL** (1 assertion: `with FXAA off the composite still targets the swapchain directly`).
  - `wind_system_test`: **78/94 passed, 16 failed** (shader/vegetation contract checks).
  - `granular_sim_test`: **PASS** (12/12).
  - `environment/tests/cloud_shadow_test.c`: **BUILD FAIL** (missing stubs after `environment_system.c` update).
  - `maps/tests` (`unittest`): 16 passed, 8 import/build errors (pre-existing test harness drift).

### 2.2 Baseline Benchmarks (macOS Intel Iris Graphics 6000, Vulkan/MoltenVK, Default HIGH)
- Contended parallel batch captures (`/tmp/env_upgrade_baseline/`):
  - `song_quao` `cliff_panorama`: `21.79 ms` (`45.9 FPS`)
  - `ninh_thuan` day: `20.73 ms` (`48.2 FPS`)
  - `mau_son` day: `31.50 ms` (`31.7 FPS`)
- Sequential uncontended `song_quao` baseline (`/tmp/env_upgrade_baseline/`):
  - `song_quao` `hero_bank`: `39.49 ms` (`25.3 FPS`)
  - `song_quao` `gameplay_center`: `38.60 ms` (`25.9 FPS`)

### 2.3 Confirmed Architectural Bugs & Bottlenecks
1. **P0 — Simulation Scheduling:**
   - `Wind_Update(dt)` runs LAST (`main.c:2034`) after particles, trails, granular, foliage, cloud shadows, and nature interaction.
   - `MotionFields_Update(dt)` buried inside `VFX_Compose_Update` (`visual_composer.c:122`), splitting birth-frame semantics across producers; 3 redundant `MotionFields_PackGpu` calls per frame.
   - `VFXTest_Draw3D` (`main.c:2282`) mutates simulation timers and spawns VFX/fields mid-render.
   - `Nature_AddAnchoredMotion` & `VFX_FoliageSystem_Update` double/quadruple-integrate swept waves (`offset=0` in substep loops); spherical `pressureWave` has no swept `dt` integration (tunnels on thin waves); `startDelaySec` and expiry grace windows mismatch between CPU/GPU/broadphase/`IsAlive`.
   - `TimeFX_Elapsed()` ignores pause/slow-mo/hitstop; duplicate `KEY_B` & `KEY_V` handlers; `MapManager_SetActiveIndex` never calls outgoing map `Unload()` and never resets `MotionFields`, `Wind`, `Weather`, `FogVolume`, `Atmosphere`, or `GranularSim` map bed.
2. **P1 — Render Pipeline, TAA & Performance:**
   - Missing `CMakeLists.txt` copies for `taa.fs`, `depth_copy_camera.fs`, `soft_particle.glsl`; missing `depth_copy_camera.fs` has no fallback to `depthCopyShader`.
   - `screen_distort.c:38,53` loads obsolete `core/shaders/distortion.fs` (array size 8 vs 16 UBO overflow) and `core/shaders/distortion_mesh.*` (dead mesh distortion).
   - Active `ENGINE_LANDMINES.md` violations: §10 (`scene_targets.c:415-416`), §15 (`LiquidSurface_Composite` samples `renderTex.depth` while `renderTex` is bound), §28 (`SceneTargets_BeginAuxTarget` saves `rlGetMatrixModelview` instead of `rlGetMatrixTransform`).
   - Stray `ClearBackground(BLACK)` at `main.c:2404` opens/clears/stores an empty swapchain pass every frame; redundant `ClearBackground(BLACK)` at `main.c:2368`; unconditional `WorldRefraction` block at `main.c:2330-2344`; `RenderScale_Frame` receives seconds instead of ms (`main.c:2567`); `CameraFX_Shake` still 1cm-scale (`22/18/15` m) with accumulating roll; `wuxia_shield.fs` double-linearizes depth with wrong planes; `PostFX_Unload()` never called.
   - TAA: 1st-frame settle pop (raw jittered frame with FXAA off + RCAS 0.25 on), ghosting on LDR/mid VFX (`Peak <= 1.25`) & active distortion, 14.7 MB VRAM pinned 300 frames after disable / indefinitely in menus.
3. **P2 — Volumetric Fog:**
   - `!atmos.enabled` kills all local fog volumes on `ninh_thuan`, `phu_quoc`, `ly_son`, `default_arena`.
   - `LocalFade` punches a 1–3 m hole around player in all local/skill volumes.
   - Raw `LoadShader()` bypasses `ShaderPreprocessor` (`#include` & GLES 3.0).
   - Mali divergent implicit-LOD texture reads in `volumetric_fog.fs:75,195` & `volumetric_composite.fs:33`.
   - `surface_lit.fs` double-fogs when post-process fog is active; `LocalFogVolume.emissive` is dead; no density carving, no procedural advection, no emissive transfer, no temporal reconstruction.
4. **P3 — Cloud Sea, Sky & Atmospheric Scattering:**
   - All 5 world maps clobber `Environment_ApplyMoonlightNight()` with daytime `AtmosphereProfile`.
   - Dynamic ToD midnight (`t=0.92`) renders daytime sky & clouds; cloud shadows stay active at night.
   - `cloud_sea.fs:50` clamps unnormalized `v_viewVec.y` (nadir zenith singularity) and passes zenith-damped sunlight to `MapSkyRadianceEx` (horizon seam); `mau_son` draws SkyDome before CloudSea; `map_sky.glsl` lacks trailing `\n` and zenith `moonDir` cross guard.
   - `AtmosphereProfile.optics` ignored by volumetric/height fog; `water_surface.fs` hardcodes sky reflection.
5. **P4 — Martial-Arts Environment Coupling:**
   - Typed `MotionFields` never publish to `Wind`; 0 skills call `MotionFields_*`; grass double-forces published motion airflow; trees disconnected from MotionFields & seismic displacement; water SWE disconnected from Wind/Motion; cloth (`SpringBone`) disconnected from MotionFields; motes ignore force waves; Granular DEM (CPU & GPU) disconnected from Wind; `FogVolume_UpdateMotion` ignores background Wind.

---

## 3. Dependency DAG
`P0 (Clocks, Scheduling, Parity, Map Reset)` -> `P1 (Render Pipeline, Depth Ping-Pong, TAA, Perf)` -> `P2 (Volumetric Carving, Advection, Emission, Temporal)` -> `P3 (Cloud Sea, Sky, Atmospheric Scattering)` -> `P4 (Receiver Coupling & Reusable Authoring Primitives)`

---

## 4. Phase Progress Log

### Phase P0 — Simulation Scheduling, Clocks, Swept Waves & Map Teardown (`TESTED`)
- **Modified files:** `core/time_fx.h/.c`, `core/composition/vfx_sequence.c`, `core/composition/visual_composer.h/.c`, `core/composition/wood/vc_wood_flower.inl`, `core/composition/wood/vc_wood_foliage_system.inl`, `core/composition/water/vc_water_dragon.inl`, `core/composition/water/water_ring.inl`, `core/composition/metal/vc_metal_blades.inl`, `core/gas/gas_system.c`, `core/motion/motion_fields.c`, `core/motion/shaders/motion_fields.glsl`, `core/particles/gpu/particle_gpu_backend.c`, `core/particles/shaders/gpu/particle_motion.glsl`, `core/granular/granular_gpu.c`, `core/trails/trail_ribbon_solver.h`, `environment/wind/wind_system.h/.c`, `environment/weather_system.h/.c`, `environment/atmosphere.h/.c`, `environment/volumetric/volumetric_fog_volume.inl`, `maps/map_manager.h/.c`, `maps/toolkit/map_props.c`, `maps/toolkit/map_props_nature.inl`, `post_process/post_fx.c`, `sandbox/sandbox_core.c`, `sandbox/vfx_test.c`, `sandbox/auto_test_cases.c`, `main.c`, `core/tests/motion_scheduling_parity_test.c` (new), `core/tests/atmosphere_motion_test.c`, `core/tests/frame_delta_determinism_test.c`, `environment/tests/cloud_shadow_test.c`.
- **Key decisions & fixes:**
  - `TimeFX_SetStep(rawDt, unscaledSimDt, simDt)` cleanly separates UI/perf wall-clock, unscaled sim (CameraFX/PostFX), and hitstop/slow-mo scaled sim; `TimeFX_Elapsed()` advances by `simDt` only.
  - `main.c` executes explicit 3-phase tick: Phase 1 (Producers) -> Phase 2 (`MotionFields_Update`, `MotionFields_RefreshFrames`, `Wind_Update`, `Environment_Update`) -> Phase 3 (Consumers).
  - Dirty-epoch cache in `MotionFields_PackGpu` eliminates 3x/frame full-scene re-packing across particle/granular/trail GPU backends while preserving ABI v1 (`4960` bytes) and live `WindZone` reads.
  - Analytical swept spherical `pressureWave` integration (`F(u) = u - u^3 + 0.5*u^3*|u|`) + 1-frame expiry grace window on CPU & GPU guarantees exact timestep-invariant impulse (`30Hz = 60Hz = 120Hz = 0.87500`).
  - Complete map-switch teardown via `MapManager_SetBeforeSwitchCallback(Main_OnBeforeMapSwitch)` + `Wind_Reset`/`Weather_ResetImmediate`/`Atmosphere_Reset`/`FogVolume_ClearAll`.
- **Verification (`PASS`):**
  - `cmake --build build -j4`: PASS (0 errors).
  - `motion_scheduling_parity_test` (14/14), `atmosphere_motion_test` (16/16), `frame_delta_determinism_test` (88 files scanned), `motion_fields_test`, `motion_gpu_test`, `granular_sim_test` (12/12), `cloud_shadow_test`: ALL PASS.
  - `validate_shader_includes.py`, `validate_vfx_surface_registry.py`, `validate_vfx_surface_contract.py`: ALL PASS.
  - `WUXING_AUTOTEST=1`: 35/40 passed (`atmosphere_and_fog_volumes`, `shader_permutation`, `cloth_secondary_motion`, `dem_dual_scale_tiled`, `liquid_swe_wiring`, `map_trigger_zones` all PASS; 5 unrelated pre-existing failures: `net_wire_format`, `character_animation_system` missing clip in user's `humanoid_anims.glb`, `ui_wardrobe_system`, `skill_use_xp_and_pvp_nullification`, `net_p2p_explore_optimization`).
- **Next:** Execute P1 (Render Pipeline, TAA, Camera & Depth, Performance).

### Phase P1 — Render Pipeline, TAA, Camera & Depth, Performance (`BENCHMARKED`)
- **Modified files:** `CMakeLists.txt`, `post_process/screen_distort.c`, `post_process/camera_context.h`, `post_process/camera_fx.c`, `post_process/scene_targets.h/.c`, `post_process/taa.h/.c`, `post_process/post_fx.c`, `post_process/gtao.c`, `post_process/shaders/taa.fs`, `post_process/shaders/fxaa.fs`, `post_process/shaders/post_process.fs`, `post_process/shaders/exposure.fs`, `core/liquid/liquid_surface.c`, `core/liquid/shaders/liquid_surface.fs`, `core/gas/gas_system.c`, `core/shaders/wuxia_shield.fs`, `core/metaball_fx.c`, `core/tests/fxaa_pass_test.c`, `main.c`.
- **Key fixes & decisions:**
  - Added missing `CMakeLists.txt` `configure_file` rules for `taa.fs`, `depth_copy_camera.fs`, `core/shaders/common/soft_particle.glsl`.
  - Fixed `screen_distort.c` obsolete paths + §25 base-name-first/`[0]` array lookups + `TimeFX_Elapsed()`.
  - Fixed §10 (`scene_targets.c` `SetShaderValue` moved inside `BeginShaderMode`), §15 (`LiquidSurface_Composite` samples separate linear-depth snapshot instead of bound `renderTex.depth`), §28 (`SceneTargets_BeginAuxTarget` preserves transform stack via `rlPushMatrix`/`rlPopMatrix`), `SOFT_PARTICLE_SHADER_CACHE_SIZE` 8->24, `depth_copy.fs` fallback, and added 2-slot linear depth ping-pong (`SceneTargets_GetPreviousDepthTexture`/`Camera`) + `SceneDepthCamera.viewProjection` for P2.4.
  - Fixed `wuxia_shield.fs` double-linearization of `u_depthTex`, `CameraFX_Shake` meter-scale (`0.22/0.18/0.15` m) + non-accumulating roll, `main.c` `rlSetClipPlanes(1.0f, 1000.0f)`, `RenderScale_Frame` ms conversion, and `PostFX_Unload()` on shutdown.
  - Overhauled TAA (`TAA_HasValidHistory` 1st-frame settle fix, YCoCg LDR neighborhood-distance reactive mask, non-negative clamp, immediate VRAM release on disable/menu, invalidation during visible screen distortion), fixed `fxaa.fs` rejected-`rgbB` mix bug, and added `u_writeLumaAlpha` to `post_process.fs` so swapchain alpha is `1.0` while `ldrTex` keeps pre-dither luma.
  - Removed stray swapchain & distort `ClearBackground(BLACK)`, gated `WorldRefraction` 3D pass on active requests/blobs, throttled `SceneTargets_UpdateExposure` + reduced `exposure.fs` 12×12->8×8, switched `MetaballFX` targets to color-only, and removed redundant `GasSystem` clears.
- **Verification & Benchmark (macOS Intel Iris 6000, Vulkan/MoltenVK, sequential uncontended):**
  - `cmake -S . -B build && cmake --build build -j4`: PASS (0 errors).
  - `fxaa_pass_test` (14/14), `validate_shader_includes.py`, `validate_vfx_surface_registry.py`, `validate_vfx_surface_contract.py`: ALL PASS.
  - `song_quao` `hero_bank`: `39.49 ms (25.3 FPS)` -> **`38.33 ms (26.1 FPS)`** (**-1.16 ms**).
  - `song_quao` `gameplay_center`: `38.60 ms (25.9 FPS)` -> **`38.60 ms (25.9 FPS)`** (parity with 2-slot depth ping-pong & reactive TAA active).
- **Next:** Execute P2 (Volumetric Fog: Foundations, Density Carving, Procedural Advection, Emissive Media, Temporal Reconstruction).

### Phase P2 — Volumetric Fog for Martial-Arts VFX (`BENCHMARKED`)
- **Modified / added files:** `core/motion/motion_fields.h/.c`, `environment/environment_system.h/.c`, `environment/volumetric/volumetric_fog.h/.c`, `environment/volumetric/volumetric_fog_volume.inl`, `environment/volumetric/shaders/fog_media_common.glsl` (new), `environment/volumetric/shaders/volumetric_fog.fs`, `environment/volumetric/shaders/height_fog.fs`, `environment/volumetric/shaders/volumetric_composite.fs`, `core/surface_material.c`, `core/liquid/shaders/liquid_surface.fs` (fixed `sceneDistanceAtSurface` compile error caught during P2 run), `CMakeLists.txt`, `core/tests/volumetric_fog_upgrade_test.c` (new), and repaired `height_fog_framing_test.c`, `volumetric_fog_lighting_test.c`, `volumetric_fog_sampling_test.c`, `volumetric_fog_shape_upload_test.c`, `volumetric_fog_composite_test.c`, `volumetric_fog_distance_test.c`, `volumetric_fog_transport_test.c`.
- **Key decisions & optimizations:**
  - Shared `fog_media_common.glsl` reads `u_carverCount`/`u_carvA..D[8]` uniforms directly (removing a 32-`vec4` by-value array parameter copy that caused register spilling: `height_fog` dropped from `81.31 ms` -> `43.47 ms`, `-37.84 ms`!).
  - Exact Beer-Lambert segment factor `FogPhiTau(tau)` uses Taylor limit `1 - tau/2 + tau^2/6` for `tau < 0.001`, enabling pure emissive linh khí at $\sigma_t = 0$ without `0/0` NaN and HDR > 1 bloom clamped to `<= 64.0` for FP16 safety.
  - Temporal volumetric reconstruction (`s_volumetricTarget[2]`, slot 1 lazily allocated) is opt-in via `WUXING_VOL_TEMPORAL=1` / `VolumetricFog_SetTemporalEnabled(true)` so `FOG_MODE_HEIGHT` pays zero extra VRAM.
- **Verification & Benchmark (macOS Intel Iris 6000, Vulkan/MoltenVK, `song_quao` `hero_bank`):**
  - `volumetric_fog_upgrade_test` (18/18), `height_fog_framing_test`, `volumetric_fog_lighting_test`, `volumetric_fog_sampling_test`, `volumetric_fog_shape_upload_test`, `volumetric_fog_quality_test`: ALL PASS.
  - `validate_shader_includes.py` (73 shaders), `validate_vfx_surface_registry.py`, `validate_vfx_surface_contract.py`: ALL PASS.
  - `FOG_MODE_HEIGHT` (`WUXING_FOG_MODE=1`): `43.47 ms (23.0 FPS)` (down from `81.31 ms` before register-spill fix).
  - `FOG_MODE_VOLUMETRIC` static (`WUXING_FOG_MODE=0, WUXING_VOL_TEMPORAL=0`): `52.40 ms (19.1 FPS)`.
  - `FOG_MODE_VOLUMETRIC` temporal (`WUXING_FOG_MODE=0, WUXING_VOL_TEMPORAL=1`): **`51.36 ms (19.5 FPS)`** (`-1.04 ms` vs static volumetric).

### Phase P3 — Cloud Sea, Sky, Water Reflection & Atmospheric Scattering (`BENCHMARKED`)
- **Modified files:** `environment/environment_system.h/.c`, `environment/volumetric/volumetric_fog.c`, `maps/toolkit/map_props_cloud.inl`, `maps/toolkit/map_props_sky.inl`, `maps/toolkit/map_props_boundary_contour.inl`, `maps/toolkit/map_props_nature.inl`, `maps/toolkit/map_props_water.inl`, `maps/toolkit/map_props_mesh_index.inl` (fixed dirty-tree `mesh->boneIds` compile error), `maps/toolkit/shaders/map_sky.glsl`, `maps/toolkit/shaders/cloud_sea.fs`, `maps/toolkit/shaders/water_surface.fs`, `maps/worlds/mau_son/mau_son.c`, `maps/worlds/ninh_thuan/ninh_thuan.c`, `maps/worlds/phu_quoc/phu_quoc.c`, `maps/worlds/ly_son/ly_son.c`, `maps/worlds/song_quao/song_quao.c`, `environment/tests/cloud_shadow_test.c`.
- **Key fixes & upgrades:**
  - Added continuous `Environment_GetNightFactor(void)` and attenuated cloud shadow daylight factor by `(1 - nightFactor)` while marking `s_cloudFrameDirty = true` on `Environment_SetNightMode`.
  - Guarded `Environment_SetAtmosphereProfile(&atmos)` in all 5 world maps with `if (!Environment_IsNightMode())` so moonlight night mode is never clobbered.
  - Fixed `mau_son.c` draw order (`MapProp_DrawCloudSea` before `MapProp_DrawSkyDome`) and replaced linear boundary UVs with cumulative arc-length UVs in `map_props_boundary_contour.inl`.
  - Upgraded `map_sky.glsl` (trailing `\n`, zenith `cross(refUp, moonDir)` guard, continuous `nightOverride`, analytical Rayleigh + Mie Henyey-Greenstein aureole + Ozone twilight scattering blended with map palettes).
  - Upgraded `cloud_sea.fs` (fixed nadir singularity via normalized `viewDir`, eliminated horizon seam by passing un-damped `actLight` to `MapSkyRadianceEx`, continuous `nightMix` moonlight co-alignment, zero-tap procedural micro-billow + Beer-Powder double scattering + silver lining, all `dFdx`/`dFdy` in uniform control flow).
  - Wired `AtmosphereProfile.optics` (`rayleighLMS`, `mieScattering`) into `volumetric_fog.c`, and wired `u_hazeColor` & `u_nightFactor` into `water_surface.fs` + `map_props_water.inl`.
- **Verification & Benchmark (`/tmp/env_upgrade_p3/`, sequential uncontended, zero errors):**
  - `song_quao` day: `hero_bank = 42.19 ms (23.7 FPS)`, `cliff_panorama = 22.45 ms (44.5 FPS)`.
  - `song_quao` night (`WUXING_NIGHT=1`): `hero_bank = 41.10 ms (24.3 FPS)`, `cliff_panorama = 24.13 ms (41.4 FPS)`.
  - `mau_son` day / night: `18.65 ms (53.6 FPS)` / `18.52 ms (54.0 FPS)`.
  - `ninh_thuan` day: `22.09 ms (45.3 FPS)`.
  - Visually inspected `song_quao_hero_night.png` and `mau_son_night.png`: verified genuine moonlit night sky, indigo water reflections, and billowy moonlit cloud sea with zero horizon seam or nadir singularity.

### Phase P4 — Martial-Arts Environment Coupling & Authoring Primitives (`TESTED`)
- **Modified / added files:** `core/motion/motion_fields.h/.c`, `core/motion/motion_env_recipe.h` (new), `core/motion/motion_env_recipe.c` (new), `CMakeLists.txt`, `main.c`, `maps/toolkit/map_props.h`, `maps/toolkit/map_props_nature.inl`, `maps/toolkit/map_props_water.inl`, `maps/toolkit/shaders/tree_instanced.vs`, `maps/toolkit/shaders/tree_shadow_instanced.vs`, `maps/toolkit/shaders/grass_blade_state.glsl`, `maps/toolkit/shaders/nature_surface.glsl`, `character/modular_character.c`, `character/spring_bone.c`, `environment/atmosphere.c`, `environment/environment_system.c`, `core/granular/granular_sim.c`, `core/granular/granular_gpu.c`, `core/granular/shaders/granular_dem.comp`, `core/trails/trail_system.c`, `core/tests/wind_system_test.c`, `core/tests/volumetric_fog_upgrade_test.c`, `core/tests/environment_martial_coupling_test.c` (new).
- **Key additions & coupling:**
  - **P4.1 Receiver Masks & Wind Bridge:** Appended `MOTION_RECEIVER_FOG = 16`, `CLOTH = 32`, `WATER = 64`, `GRANULAR = 128`, `ALL_ENV = 255` (preserving legacy `ALL = 3`, `ALL_COMPONENTS = 15`, and ABI v1 `MotionGpuField = 4960` bytes). Extended `Motion_PublishWind` to publish bounded airflow (`<= 28 m/s`) from typed fields (`pressureWave`, `directional`, `terrain`, `toroidal`, `thermal`, `wake`, swirling flow). Eliminated grass CPU double-forcing in `map_props_nature.inl` by skipping the published motion prefix when `MOTION_RECEIVER_FOLIAGE` is active.
  - **P4.2 All Environmental Receivers:**
    - Trees: `seismic_displacement.glsl` ground-wave lift + trunk tilt in `tree_instanced.vs` and `tree_shadow_instanced.vs`.
    - Water SWE: coarse 6×6 overlap probe in `MapProp_UpdateWaterSurface` injecting CFL-safe depth/velocity impulses and ripples (zero cost when idle).
    - Cloth: `ModularInstance_SampleWind` switched to `TimeFX_Elapsed()` + `MOTION_RECEIVER_CLOTH` sampling; `spring_bone.c` clamps non-gravity wind accel to `<= 35 m/s²`.
    - Ambient Motes: `environment/atmosphere.c` responds to force-only shockwaves (`<= 18 m/s`) while keeping `atmosphere_motion_test` 16/16 passing.
    - FogVolumes: `FogVolume_UpdateMotion` includes `MOTION_RECEIVER_FOG` and gentle background wind drift for transient volumes when no MotionField overrides.
    - Granular DEM: `MOTION_RECEIVER_GRANULAR` on CPU+GPU and `u_bgWindVel` uploaded to `granular_dem.comp`.
    - Legacy Trails: gentle fallback `Wind_EvaluateVelocity` + `MOTION_RECEIVER_TRAIL` sampling in `trail_system.c`.
  - **P4.3 Authoring Primitives & Surface-State Zones:**
    - Created `core/motion/motion_env_recipe.h/.c` (keeping pre-existing `core/motion/motion_recipe.h` untouched) with 6 composable recipes (`MotionRecipe_ConeBlast`, `MotionRecipe_GroundWave`, `MotionRecipe_BladeWake`, `MotionRecipe_ThermalPlume`, `MotionRecipe_ColdDowndraft`, `MotionRecipe_FormationRing`) + `MotionRecipe_Stop`, decoupled from `environment/`/`maps/` via `MotionRecipeEnvHooks` registered in `main.c` (`Main_RegisterMotionRecipeHooks`).
    - Generalized `MapProp_AddGrassBurnZone` into timed `MapProp_AddSurfaceStateZone(pos, radius, kind, strength, durationSec)` (`MAP_SURFACE_SCORCH`, `MAP_SURFACE_FROST`, `MAP_SURFACE_WET`) + `MapProp_UpdateSurfaceStateZones(dt)`, packed into a single `u_grassZoneKindMask` int uniform in `grass_blade_state.glsl` and shaded in `nature_surface.glsl`.

---

## 5. Final Verification & Cross-Tier Benchmark Matrix

### 5.1 Build, ABI & Validators
- **Build:** `cmake -S . -B build && cmake --build build -j4` — **`[100%] Built target wuxing` (0 errors)**.
- **ABI v1 Invariants (asserted in `environment_martial_coupling_test`):** `sizeof(MotionGpuField) == 4960`, `sizeof(MotionGpuLaw) == 80`, `sizeof(MotionGpuBody) == 192`.
- **Validators:** `validate_shader_includes.py` (73 shaders), `validate_vfx_surface_registry.py` (32 profiles), `validate_vfx_surface_contract.py` (36 draw sites) — **ALL PASS**.

### 5.2 Complete Test Results
- **Standalone C Test Suites (`./scripts/run_core_tests.sh` — 15/15 PASS):**
  - `wind_system_test`: **94/94 PASS** (repaired all 16 stale refactored string/path assertions)
  - `environment_martial_coupling_test` (new): **32/32 PASS**
  - `volumetric_fog_upgrade_test` (new): **18/18 PASS**
  - `motion_scheduling_parity_test` (new): **14/14 PASS**
  - `atmosphere_motion_test`: **16/16 PASS**
  - `fxaa_pass_test`: **14/14 PASS**
  - `granular_sim_test`: **12/12 PASS**
  - `frame_delta_determinism_test`, `motion_fields_test`, `motion_gpu_test`, `height_fog_framing_test`, `volumetric_fog_lighting_test`, `volumetric_fog_sampling_test`, `volumetric_fog_shape_upload_test`, `volumetric_fog_quality_test`: **ALL PASS**.
- **Environment Unit Test:** `environment/tests/cloud_shadow_test.c` — **PASS**.
- **Runtime Vulkan Autotest (`WUXING_AUTOTEST=1 ./build/wuxing`):** **35/40 PASS** (0 regressions from baseline; `atmosphere_and_fog_volumes`, `shader_permutation`, `cloth_secondary_motion`, `dem_dual_scale_tiled`, `liquid_swe_wiring`, `ow_desert_sandbox_and_weather`, `map_trigger_zones`, `modular_character_system` all PASS; 5 unrelated pre-existing failures: `net_wire_format`, `character_animation_system`, `ui_wardrobe_system`, `skill_use_xp_and_pvp_nullification`, `net_p2p_explore_optimization`).

### 5.3 Final Cross-Tier Benchmarks (macOS Intel Iris 6000, Vulkan/MoltenVK, Sequential Uncontended, `/tmp/env_upgrade_final/`)

| Map / Shot | Quality Tier | Baseline | P1 | Final (P0–P4) | Notes |
|---|---|---|---|---|---|
| `song_quao` `hero_bank` | `LOW` | — | — | **20.55 ms (48.7 FPS)** | Zero errors |
| `song_quao` `gameplay_center` | `LOW` | — | — | **21.38 ms (46.8 FPS)** | Zero errors |
| `song_quao` `hero_bank` | `MEDIUM` | — | — | **27.02 ms (37.0 FPS)** | Zero errors |
| `song_quao` `gameplay_center` | `MEDIUM` | — | — | **23.98 ms (41.7 FPS)** | Zero errors |
| `song_quao` `hero_bank` | `HIGH` | 39.49 ms | 38.33 ms | **41.59 ms (24.0 FPS)** | +2.10 ms vs baseline with P2+P3+P4 full active |
| `song_quao` `gameplay_center` | `HIGH` | 38.60 ms | 38.60 ms | **38.15 ms (26.2 FPS)** | **-0.45 ms** vs baseline |
| `song_quao` `hero_bank` | `ULTRA` | — | — | **44.20 ms (22.6 FPS)** | Zero errors |
| `song_quao` `gameplay_center` | `ULTRA` | — | — | **44.01 ms (22.7 FPS)** | Zero errors |
| `mau_son` day | Default | 31.50 ms* | — | **14.82 ms (67.5 FPS)** | *Baseline was contended batch |
| `mau_son` night (`WUXING_NIGHT=1`) | Default | — | — | **19.17 ms (52.2 FPS)** | Genuine moonlit night + cloud sea |
| `ninh_thuan` day | Default | 20.73 ms* | — | **19.71 ms (50.7 FPS)** | Zero errors |

### 5.4 Known Limitations & Unverified Platforms
- **Android / Mali GPU hardware:** Not locally connected. All Mali Vulkan/GLSL constraints (`textureLod` in divergent branches, no `dFdx`/`dFdy` in divergent flow, non-sin hash noise, FP16 HDR clamp `<= 64.0`, `RLVK_MAX_SHADER_UNIFORMS = 160` budget, base-name-first uniform array lookups) were enforced statically and validated on macOS MoltenVK, but **on-device Mali runtime verification remains pending**.
- **Pre-existing unrelated failures:** The 5 `WUXING_AUTOTEST=1` failures (`net_wire_format`, `character_animation_system` missing `withdrawing_sword` clip in user's modified `humanoid_anims.glb`, `ui_wardrobe_system`, `skill_use_xp_and_pvp_nullification`, `net_p2p_explore_optimization`) were present at baseline and outside scope.

---

## 6. Reusable Showcase VFX & Flagship Skill Integration (`TESTED` & Visually Verified)

To make all P0–P4 MotionField, Volumetric Fog Carving/Advection/Emission, Timed Surface-State Zone (`SCORCH`/`FROST`/`WET`), and Environmental Coupling upgrades immediately visible in-game and reusable by future skills:

- **New Reusable Composition:** `core/composition/common/vc_martial_env_burst.inl` (`VFX_ComposeMartialEnvBurst` / `VFX_ComposeMartialEnvBurstEx` / `VFX_KillMartialEnvBurst`), wired into `core/composition/visual_composer.h/.c` and registered as **`MARTIAL ENV BURST`** (index `54`) in `sandbox/vfx_test.c` (`<` / `>` cycles all 6 presets + full Inspector controls):
  - `0: CONE BLAST (GIANG LONG)` — Directional wave + toroidal vortex + ambient mist carving + golden dragon ribbons & particles.
  - `1: GROUND WAVE (DIA CHAN)` — Terrain-following pressure wave + shockwave mist carver + timed `WET` ground zone + debris/dust.
  - `2: BLADE WAKE (KIEM KHI)` — High-speed blade wake corridor + mist tunnel carver + steel-cyan ribbons & sever line.
  - `3: THERMAL PLUME (HOA HE)` — Buoyant thermal plume + glowing HDR emissive fire-smoke volume + timed `SCORCH` grass zone + embers.
  - `4: COLD DOWNDRAFT (BANG HE)` — Swirling cold downdraft + dense icy mist volume + timed `FROST` rime grass zone + ice ribbons.
  - `5: FORMATION RING (PHAP TRAN)` — Toroidal spirit-qi circulation + glowing jade-cyan vortex mist + calm carved center eye + orbiting ribbons.
- **4 Flagship Gameplay Skills Wired to `MotionRecipe_*`:**
  - `skills/fire/gltbc_khang_long_huu_hoi_skill/gltbc_khang_long_huu_hoi_skill.c`: `MotionRecipe_ConeBlast` on launch + `MotionRecipe_ThermalPlume` (glowing smoke + `SCORCH`) on impact.
  - `skills/earth/btbc_dia_liet_chan_ba_skill/btbc_dia_liet_chan_ba_skill.c`: `MotionRecipe_GroundWave` (terrain-following wave + fog carver + `WET` zone).
  - `skills/metal/tcdk_nhat_kiem_doan_thien_skill/tcdk_nhat_kiem_doan_thien_skill.c`: `MotionRecipe_BladeWake` along dash path (wake + fog corridor).
  - `skills/water/ice_crystal_lance_skill/ice_crystal_lance_skill.c`: `MotionRecipe_ColdDowndraft` at target (cold mist + timed `FROST` grass zone).
- **Verification:**
  - `cmake --build build -j4`: PASS (0 errors); all 3 Python validators PASS; `frame_delta_determinism` (89 sources) PASS; `environment_martial_coupling` (32/32) PASS.
  - **Bright-Background Matrix (`scripts/render_vfx_matrix.sh "MARTIAL ENV BURST" 25 55 90`):**
    - Frame 55 (`white`): `cover% = 22.0%`, `darken% = 99.7%`, `structure = 0.080`, `absvar = 9.7`.
    - Frame 90 (`white`): `cover% = 27.1%`, `darken% = 99.9%`, `structure = 0.097`, `absvar = 11.4`.
    - Visually verified `dark_w55.png` and `white_w55.png`: clear volumetric mist carving with rim compression, swirling motion-coupled particles, and curved ribbons on both dark and pure white plates.
  - **Real-Map Visual Captures (`/tmp/env_upgrade_martial_vfx/song_quao_preset_{0,3,4}.png`):** Verified mist carving + grass/river coupling (`preset 0`), HDR glowing orange thermal smoke plume + scorched grass (`preset 3`), and dense icy downdraft mist + frosted silver-blue rime grass (`preset 4`).
