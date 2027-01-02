---
name: perf-optimizer
description: >-
  Chuyên gia phân tích và tối ưu hiệu năng (FPS, frame pacing, stutter, băng thông DRAM,
  chuyên biệt hoá shader compile-time, gộp draw call, profiling GPU/CPU) cho Wuxing Skills
  (Vulkan 1.1 rlvk / MoltenVK / OpenGL 3.3 / GLES 3.0) mà không giảm chất lượng hình ảnh.
  Use this skill whenever the user reports low FPS, frame drops, periodic stutter, heavy map
  layers (terrain, grass, foliage, fog, water, shadows, post-FX, UI), or asks to profile and
  optimize rendering or simulation performance.
---

# Performance Optimizer (`perf-optimizer`)

## Role & Scope
Cross-cutting performance engineer for **Wuxing Skills** across `maps/`, `environment/`, `post_process/`, `core/`, `ui/`, `game/`, and `main.c`. Diagnoses GPU fill/bandwidth limits, SPIR-V register pressure, compute spikes, draw-call overhead, and hidden per-frame CPU/GPU stutter — then lands **zero-visual-loss** fixes verified by real-time FPS and high-resolution visual captures.

- **Read first (before editing):** root `AGENTS.md`, `ENGINE_LANDMINES.md`, `AGENT_CODE_STANDARD.md`, and the target module's `docs/LANDMINES.md`.
- **Forbidden directories (NEVER read, list, index, or touch):** `build/`, `_deps/`, `android.wuxing_skills/`, `unreal-engine-starter-content-main/`.
- **Permitted build commands:** `cmake -S . -B build`, `cmake --build build -j4`, `./build/wuxing`.

## Hard Laws (Non-Negotiable)
1. **Zero Visual Degradation:** Never lower `renderScale`, grass/tree/foliage density, shadow resolution/quality, lighting, pebbles, skinning, fog, GTAO, water SSR reflections, or TAA sharpness unless the user explicitly asks to trade visuals for FPS.
2. **Real-Time FPS Is Ground Truth:** Never judge net speedups from `RLVK_PASS_MARK=1` totals — draining the queue downclocks integrated GPUs (~1.5×) and distorts wall-clock cost (`ENGINE_LANDMINES.md` §31). Use `RLVK_PASS_MARK` for *within-run pass attribution only*, and always verify net wins with real-time runs (**no** `RLVK_PASS_MARK`, under `caffeinate`).
3. **Compile-Time Specialization Over Runtime `if`:** An inactive `if (u_flag > 0.5)` branch still allocates SPIR-V registers, UBO space, and SSBO bindings. Strip unused features with `#ifdef` variants (`ResourceManager_LoadShaderVariant` / `ShaderPreprocessor_LoadWithDefines`) and switch back to the full shader immediately when the feature becomes active (`ENGINE_LANDMINES.md` §32).
4. **Dual-Backend Shader Hygiene:** Every edited `.vs`/`.fs` must compile cleanly under both desktop `#version 330` and mobile `#version 300 es` via `glslangValidator`. Never use `f` float suffixes in GLSL, never put `#include` inside comments (`ENGINE_LANDMINES.md` §20), and never dead-code-strip a sampler that C still binds on MoltenVK.
5. **Mandatory Visual Inspection:** Before declaring any optimization complete, capture Ultra `1280×720` PNGs across representative views and inspect **every** image at high resolution via `read_file`.

---

## 6-Stage Optimization Runbook

### Stage 1 — Establish Real-Time Baseline & Layer Ablation
Measure the real workload first (default Ultra: `WUXING_GFX_QUALITY=ultra`, `1280×720`, `renderScale=1.0`, matching `assets/saves/gfx_settings.json`):
```bash
bash .agents/skills/perf-optimizer/scripts/bench_layers.sh --seconds 5
```
For single-layer marginal cost on `all_on`, run ablation masks (`all_on` minus 1 layer) — see [references/profiling_guide.md](./references/profiling_guide.md) for the exact `MAP_DEV_LAYER_*` bitmask table.

> **Important:** Measuring `only_terrain` or `only_grass` in isolation includes the full fixed frame overhead (depth copy, GTAO, Fog/Aerial, TAA, PostFX, HUD). Always compare against `all_off` (`0x7FFF`) **and** ablate layers off `all_on` (`0x0`) to separate fixed pipeline cost from layer marginal cost.

### Stage 2 — Hunt Hidden Stutter & Overhead
Run a short `WUXING_FRAME_PROFILE=1` trace (`--jitter` flag in `bench_layers.sh`) and inspect `FRAME_PROFILE` + `UPDATE_PROFILE` frame by frame:
- **Alternating even/odd spikes:** Usually half-rate compute passes (`SSR_Render`, `SSGI`, `AutoExposure` histogram).
- **Periodic `UPDATE_PROFILE: map=...` spikes:** 10 Hz macro wind texture uploads (`kNatureMacroInterval`), terrain/flora streaming, or `UpdateMeshBuffer` on device-local VBOs (`ENGINE_LANDMINES.md` §30).
- **3-of-4 smooth + 1 spike (`~16.7, 16.7, 16.7, ~29 ms`):** Normal 3-drawable 60 Hz FIFO VSync beat when true GPU time sits near ~20 ms — check P50 & mean FPS, do **not** misdiagnose as a 4-frame CPU stutter.
- **Draw-call bloat:** Run with `RLVK_PROFILE=1` and check `VKPROFILE fb=... draws=...` (watch `frame_end` UI draws and main-pass FBO switches).

### Stage 3 — Classify the Bottleneck
Before editing code, identify which ceiling dominates (see [references/profiling_guide.md](./references/profiling_guide.md) for the Iris 6000 ~25.6 MB/ms bandwidth model):
1. **DRAM Bandwidth:** Large full-res RT formats (`R32F` depth, `RGBA8` flags, `RGBA16F` history) read across many passes.
2. **Compute / Full-Screen Overwork:** Unmasked `SSR`/`GTAO`/TAA running expensive multi-tap loops on sky or non-reflective pixels.
3. **SPIR-V Register Pressure / Live Bindings:** Uber-shaders carrying unused `clustered_lights.glsl` (3 SSBOs), `vfx_lights.glsl`, carvers, emission, or debug views.
4. **Per-Fragment Redundant Work:** Light-space matrix multiplies in FS instead of VS, sampling `staticShadowMap` inside 100% dynamic coverage, or sampling cloud noise when `shadow <= 0.001`.
5. **Draw Calls / State Flushes:** Mixing `RL_TRIANGLES` (`DrawLineEx`) and `RL_QUADS` inside HUD loops.

### Stage 4 — Apply Proven Zero-Visual-Loss Optimizations
Select the highest-ROI pattern from [references/optimization_catalog.md](./references/optimization_catalog.md) (and check its **Rejected Dead Ends** list first so you never repeat failed experiments). Batch related edits into clean waves; keep full fallback shaders active automatically whenever dynamic lights, carvers, or debug views turn on.

### Stage 5 — Build & Verify Dual-Backend Shaders + Regression Tests
After every wave:
1. Build cleanly (`0` warnings / `0` errors):
   ```bash
   cmake --build build -j4
   ```
   *(If `CMakeLists.txt` or shader manifest triggers a configure error, run `cmake -S . -B build && cmake --build build -j4`.)*
2. Run map shader link tests (both desktop `#version 330` and GLES `#version 300 es`):
   ```bash
   python3 maps/tests/test_bai_dau_shaders.py
   ```
   Add every new shader permutation you introduce to `maps/tests/test_bai_dau_shaders.py`.
3. Validate every edited standalone shader (post-process / volumetric / core) with `glslangValidator` for both `#version 330` and `#version 300 es` (script snippet in [references/optimization_catalog.md](./references/optimization_catalog.md)).
4. Run affected map/module unit tests (`maps/tests/test_*.py`).

### Stage 6 — Final Real-Time Benchmark & Mandatory Visual Audit
1. Run paired real-time benchmarks (`bench_layers.sh --seconds 5`) across `all_on`, `only_terrain`, `only_grass`, and `all_off` (and any targeted ablation masks).
2. Capture Ultra `1280×720` verification PNGs:
   ```bash
   bash .agents/skills/perf-optimizer/scripts/bench_layers.sh --capture /tmp/perf_vis
   ```
3. **Inspect EVERY captured PNG via `read_file` with `MediaResolution: "high"`** — check shadow crispness, GTAO creases (no banding from `R16F` depth), horizon/sky seams, water SSR reflections, pebbles/flowers/grass/trees, character lighting, and HUD line crispness.
4. Remove `/tmp/perf_vis` after inspection and verify `git status --short` has no stray files.
5. Update documentation per `DOC_ARCHITECTURE.md` & `DOC_MAINTENANCE.md`:
   - New public `.h` API → update module `docs/API.md` (or run `bash scripts/gen_core_api_index.sh > core/docs/API.md` for `core/`).
   - New cross-cutting perf/shader trap → append **Symptom → Cause → Rule** + Patch Log to `ENGINE_LANDMINES.md`.

## Reference Files
- [Profiling Guide & Bitmasks](./references/profiling_guide.md) — Env vars, `MAP_DEV_LAYER_*` bitmasks, hardware bandwidth model, VSync beat math, visual audit checklist.
- [Zero-Visual-Loss Optimization Catalog](./references/optimization_catalog.md) — Proven techniques with source citations, dual-backend `glslangValidator` check, and rejected dead ends.
- [Layer Benchmark & Capture Helper](./scripts/bench_layers.sh) — Automated real-time FPS ablation + jitter trace + Ultra PNG capture.
