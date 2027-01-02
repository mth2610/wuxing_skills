# Profiling Guide & Ground-Truth Reference

> Ground-truth references verified against `maps/map_manager.h`, `scripts/profile_bai_dau.sh`,
> `scripts/capture_bai_dau.sh`, `scripts/summarize_frame_profile.py`, and `main.c`.

---

## 1. Target Hardware Budget Model (Reference Baseline)
- **Hardware:** macOS Dual-Core Intel i5 1.8 GHz / **Intel Iris Graphics 6000** (Broadwell GT3, 48 EUs, ~768 GFLOPS, **~25.6 GB/s LPDDR3-1600** shared DRAM bandwidth).
- **Backend:** MoltenVK Vulkan 1.1 via `rlvk` (`Caps.noSampledDepth = 1`, depth read served via R32F/R16F linear depth targets).
- **Bandwidth math:** `25.6 GB/s ≈ 25.6 MB/ms` total read + write across all render passes. At `1280×720` (`921,600 px`):
  - `RGBA16F` = `7.37 MB` per full-screen buffer
  - `R32F` / `RGBA8` / `R11G11B10F` = `3.69 MB` per full-screen buffer
  - `R16F` / `R8G8_UNORM` = `1.84 MB` per full-screen buffer
  - Every `1.84 MB` cut from a texture read 7 times/frame saves `~12.9 MB` of DRAM traffic (`~0.5–1.5 ms` real wall time depending on L3 cache pressure).

---

## 2. `WUXING_DEV_HIDDEN_LAYERS` Bitmask Table
Ground-truth enum `MapDevLandscapeLayer` in `maps/map_manager.h:154-170` (a **set** bit **hides** that layer):

| Bit | Hex | Enum | Layer |
|---:|---|---|---|
| 0 | `0x0001` | `MAP_DEV_LAYER_TERRAIN` | Terrain & regional ground |
| 1 | `0x0002` | `MAP_DEV_LAYER_ROCKS` | Rocks & cliffs |
| 2 | `0x0004` | `MAP_DEV_LAYER_DEBRIS` | Pebbles, leaves, twigs, moss |
| 3 | `0x0008` | `MAP_DEV_LAYER_GRASS` | Meadow, foliage grid, rice |
| 4 | `0x0010` | `MAP_DEV_LAYER_FLOWERS` | Wildflowers |
| 5 | `0x0020` | `MAP_DEV_LAYER_REEDS` | Reeds / pampas |
| 6 | `0x0040` | `MAP_DEV_LAYER_SHRUBS` | Shrubs / undergrowth |
| 7 | `0x0080` | `MAP_DEV_LAYER_TREES` | Trees & bamboo |
| 8 | `0x0100` | `MAP_DEV_LAYER_BUILDINGS` | Village buildings & overlays |
| 9 | `0x0200` | `MAP_DEV_LAYER_ROADS` | Roads / approach / bridges |
| 10 | `0x0400` | `MAP_DEV_LAYER_WATER` | River, pond, paddy water + SSR |
| 11 | `0x0800` | `MAP_DEV_LAYER_SKY` | Sky dome |
| 12 | `0x1000` | `MAP_DEV_LAYER_CLOUDS` | Cloud sea |
| 13 | `0x2000` | `MAP_DEV_LAYER_FOG` | Volumetric / height fog + aerial |
| 14 | `0x4000` | `MAP_DEV_LAYER_SHADOWS` | Landscape shadow casters |

### Standard Benchmark Presets
- **`all_on`:** `0x0` (all layers active)
- **`all_off`:** `0x7FFF` (measures fixed frame floor: sky clear, depth copy, post-FX, TAA, character, HUD)
- **`only_terrain`:** `0x7FFE` (all hidden except bit 0)
- **`only_grass`:** `0x7FF7` (all hidden except bit 3)
- **Single-layer ablations off `all_on`:**
  - `no_terrain` = `0x0001` | `no_grass` = `0x0008` | `no_flr_r_sh_rk_db` = `0x0076`
  - `no_trees` = `0x0080` | `no_buildings` = `0x0100` | `no_water` = `0x0400`
  - `no_fog` = `0x2000` | `no_shadows` = `0x4000`

---

## 3. Profiling Commands & Env Vars

### Real-Time Gameplay FPS (Ground Truth — NO `RLVK_PASS_MARK`)
```bash
caffeinate -u -t 300 bash -c '
WUXING_GFX_QUALITY=ultra WUXING_DEV_HIDDEN_LAYERS=0x0 ./build/wuxing \
  --bai-dau --benchmark-gameplay --benchmark-visible --benchmark-seconds 5 >/tmp/run.log 2>&1
python3 scripts/summarize_frame_profile.py --metric delivered /tmp/run.log
'
```
Or use the bundled helper:
```bash
bash .agents/skills/perf-optimizer/scripts/bench_layers.sh --seconds 5
bash .agents/skills/perf-optimizer/scripts/bench_layers.sh --modes "all_on:0x0 no_grass:0x0008 no_fog:0x2000 no_water:0x0400"
```

### Fixed-View 4-Camera Profile (`scripts/profile_bai_dau.sh`)
```bash
# Real-time delivered FPS across courtyard, field, hill, river (Ultra = 4, High = 3):
WUXING_GFX_QUALITY=4 bash scripts/profile_bai_dau.sh /tmp/bai_dau_prof

# Per-pass attribution ONLY (do NOT compare totals across different drain counts!):
WUXING_GFX_QUALITY=4 WUXING_PROFILE_PASS_MARK=1 bash scripts/profile_bai_dau.sh /tmp/bai_dau_pass courtyard
```

### Hidden Spike & Draw-Call Diagnostics
- **`WUXING_FRAME_PROFILE=1`:** Emits per-frame `FRAME_PROFILE` (`total`, `update`, `acquire`, `shadow`, `opaque`, `transparent`, `fog`, `exposure`, `post`, `ui`, `present`, `delivered`) and `UPDATE_PROFILE` (`screen`, `terrain`, `skills`, `compose`, `particles`, `map`, `prepare`).
- **`RLVK_PROFILE=1`:** Emits `VKPROFILE fb=<id> draws=<n> ...` showing draw calls and FBO switches per pass.
- **`RLVK_PASS_MARK=1`:** Inserts GPU queue drains at `rlvkPassMark(label)` points for **within-run attribution only**.
  - **TRAP:** Adding/removing `rlvkPassMark` calls changes drain count (e.g., 16 vs 36 drains), which changes GPU boost clocks on Intel Iris 6000 (~1.5× swing). Never compare `VKPASS` ms across builds with different drain counts (`ENGINE_LANDMINES.md` §31).

### Interpreting VSync Beat vs Real Stutter
Under macOS 60 Hz 3-drawable `FIFO` swapchain (`16.67 ms` VBlank):
- If true GPU time is ~19–21 ms, `delivered` prints a rhythmic 4-frame beat (`~16.7, ~16.7, ~16.7, ~29 ms`, averaging `~20 ms = ~50 FPS`) as the 3-drawable queue drains and catches up.
- Distinguish this from a **real stutter** by checking:
  1. `UPDATE_PROFILE` spikes (`map > 0.3 ms` or `screen > 1.0 ms`).
  2. Alternating odd/even `present`/`acquire` spikes correlated with `exposure > 0.01 ms` or `SSR_Render` running on even frames.
  3. Uncapped runs (`RLVK_UNCAPPED_PRESENT=1` in `scripts/profile_bai_dau.sh`).

---

## 4. Mandatory Ultra Visual Verification Views
Capture all 5 representative Ultra `1280×720` views (`bench_layers.sh --capture /tmp/perf_vis`) and inspect **every PNG** with `read_file(MediaResolution="high")`:

| View | Camera (`eye` → `target`) | What to Inspect |
|---|---|---|
| `dinh` | `31,7,-5` → `17,2,-18` | Village roofs/tiles/plaster, stone courtyard, GTAO foundation/well creases (check `R16F` depth banding), PCSS shadows, banyan bark/leaves |
| `field` | `-4,2.3,48` → `-14,0.45,49` | Dense parametric grass blades, 3D wildflowers, shrubs, bamboo/trees, distant hills |
| `hill` | `-43,17,-74` → `7,2,-16` | Wide panorama, horizon/sky transition (`R16F` `0.998` cutoff), volumetric fog, aerial perspective, ponds/paddies |
| `river` | `-52,4,-17` → `-69,1,-29` | Water SSR tree-line reflections (3D AABB bounds check), river mist, shore pebbles/debris shadows |
| `gameplay` | `--bai-dau --benchmark-replay --explore-frames 120` | Hero character (`SURFACE_LIT_LEAN` + skinned VS), batched HUD borders/text/minimap/skill diamonds, TAA sharpness |
