# Zero-Visual-Loss Optimization Catalog

> Every pattern below is grounded in verified Wuxing Skills code and measured real-time Ultra FPS gains.

---

## 1. DRAM Bandwidth Reduction (Highest ROI on iGPU / Mobile)

1. **Half-precision linear depth (`R16F` vs `R32F`):**
   - `post_process/scene_targets.c` (`LoadLinearDepthTarget`): use `RL_PIXELFORMAT_UNCOMPRESSED_R16` (`VK_FORMAT_R16_SFLOAT`, `1.84 MB` at 720p vs `3.69 MB`) on Vulkan. Halves linear-depth DRAM reads across GTAO, Volumetric Fog, Aerial Perspective, SSR, TAA, and Depth Copy.
   - **Mandatory companion guards (`ENGINE_LANDMINES.md` §33):**
     - Clamp writer output to `min(linear, 65504.0)` (`depth_copy_camera.fs`, `depth_copy.fs`).
     - Relax sky depth threshold from `0.999999` to `<= 0.998` (FP16 10-bit mantissa has ~0.1% step near `farPlane`) in `volumetric_fog.fs`, `height_fog.fs`, `height_fog_composite.fs`, `volumetric_composite.fs`.
2. **Narrow G-Buffer flags (`R8G8_UNORM` vs `RGBA8`):**
   - `post_process/scene_targets.c`: `s_gbFlags` only writes/reads `.r` and `.g`; `RLVK_PIXELFORMAT_R8G8_UNORM` (`103`, mandatory in Vulkan 1.1) cuts bandwidth 50% (`3.69 MB → 1.84 MB`).
3. **Lazy flags fetch on velocity-only TAA pass (`TAA_VEL_ONLY_FLAGS`):**
   - `post_process/shaders/taa.fs`, `post_process/taa.c`: when no G-Buffer prepass ran, `u_flagsTex` is only non-zero where swaying vegetation wrote `u_velocityTex`. Read `u_velocityTex` first and skip `u_flagsTex` on ~80% of screen pixels.
4. **Pure-sky TAA fast path:**
   - `post_process/shaders/taa.fs`: on pure sky (`currIsSky && !usedVelocity`), use 1-tap bilinear `u_historyTex` instead of 5-tap Catmull-Rom, and skip the 4 diagonal neighborhood taps whenever `isSmoothSky && reactiveMask <= 0.001` (saves 8 full-res `RGBA16F` fetches/sky-pixel during camera pans).
5. **Half-bandwidth HDR scene buffer (`R11G11B10F`):**
   - Already active by default on Vulkan in `post_process/scene_targets.c` (`SceneTargets_GetColorFormat()`).

---

## 2. Compute & Screen-Space Masking

1. **Individual 3D AABB water bounds for water-only SSR:**
   - `maps/toolkit/map_props_water.inl`, `maps/toolkit/map_props_nature.inl`, `main.c`, `post_process/ssr.c`, `post_process/shaders/ssr_trace.comp`, `post_process/shaders/ssr_resolve.comp`.
   - When `hasGbuf == 0`, test reconstructed `worldPos` in `ssr_trace.comp` against up to 8 individual visible water 3D AABBs (never merge multi-altitude rivers into one union AABB!), padded **downward** by `maxDepth + 0.50 m` (because water renders with `rlDisableDepthMask()`, so `linearDepthTex` stores the riverbed), upward by `waveHeight + 0.35 m`, and XZ by `1.5 m`.
   - Write sentinel `vec4(0, 0, -1, 0)` on non-water/sky pixels; `ssr_resolve.comp` reads center first and early-outs on `hCenter.z < -0.5` (**1 fetch instead of 20** on ~90% of screen).
2. **Fog + Aerial depth early-reject & unrolled 2×2 bilateral fallback:**
   - `environment/shaders/aerial_perspective_common.glsl`, `environment/volumetric/shaders/height_fog_composite.fs`.

---

## 3. Compile-Time Shader Specialization (`#ifdef` Variants)
Always keep the full shader variant loaded and switch automatically whenever dynamic features turn on (`ENGINE_LANDMINES.md` §32):

| System | Defines | Activation Gate | Source Files |
|---|---|---|---|
| **Trees** (`BARK`/`FOLIAGE`/`CARD`) | `TREE_NO_DYNAMIC_LIGHTS`, `TREE_NO_DEBUG` | `!ClusteredLights_IsActive() && !VFXLight_HasActiveOrDebug() && GfxDebug_GetView()==0 && GfxDebug_GetShaderFlags()==0` | `tree_foliage.fs`, `map_props_trees.inl` |
| **Volumetric Fog** | `VOL_FOG_LEAN` | `carverCount == 0 && !anyVolEmit && !anyComplexAdvect` | `volumetric_fog.fs`, `fog_media_common.glsl`, `volumetric_fog.c` |
| **Grass & Meadow** | `NATURE_NO_VFX_LIGHTS`, `NATURE_NO_GRASS_STATE`, `NATURE_NO_DEBUG`, `NATURE_SHADOW_SOLID` | `!VFXLight_HasActiveOrDebug()`, inactive grass state, solid parametric casters | `nature_opaque.fs`, `nature_surface.glsl`, `nature_shadow.fs`, `map_props_meadow_parametric.inl` |
| **Flowers** | `NATURE_NO_VFX_LIGHTS`, `NATURE_SHADOW_SOLID` | `!VFXLight_HasActiveOrDebug()`; solid shadow caster always | `flower_parametric.fs`, `map_props_flowers.inl` |
| **Shrubs & Debris** | `SHRUB_NO_VFX_LIGHTS`, `DEBRIS_NO_VFX_LIGHTS` | `!VFXLight_HasActiveOrDebug()` | `shrub_foliage.fs`, `map_props_shrubs.inl`, `debris.fs`, `map_props_debris.inl` |
| **Terrain / Region / Village / Batch** | `MAP_SHADOW_FILTER_QUALITY`, `MAP_SURFACE_NO_CLUSTERED`, `MAP_SURFACE_NO_DEBUG`, `MAP_SURFACE_NO_STONE_WEATHER`, `VILLAGE_SURFACE_GRAIN_LUT` | Synced to `EnvShadow_GetQuality()` + non-stone village pass + no clustered/debug | `map_surface.fs`, `map_shadow.glsl`, `map_village_kit.c`, `bai_dau.c` |
| **Skinned Characters** | `SURFACE_LIT_LEAN` | No active dynamic lights / debug views | `surface_lit.fs`, `surface_material.c` |
| **PostFX Composite** | `POSTFX_LEAN`, `POSTFX_NO_LUT`, `POSTFX_NO_GAMUT` (keep `u_hueRestore`) | LUT/gamut/radial-blur/debug inactive | `post_process.fs`, `post_fx.c` |

---

## 4. Per-Fragment → Vertex Hoisting & Shadow/Cloud Early-Outs
- **Hoist light-space projection to VS:** Compute `v_lightSpace = u_lightVP * vec4(world, 1.0)` and `v_staticLightSpace = u_staticLightVP * vec4(world, 1.0)` in the vertex shader (`debris_instanced.vs`, `shrub_instanced.vs`, `tree_instanced.vs`) instead of two `mat4 * vec4` multiplies per fragment.
- **Skip redundant static shadow fetches inside dynamic coverage:** Define `#define MAP_SHADOW_NEAR_PRIORITY 1` on near receivers (`map_surface.fs`, `tree_foliage.fs`, `shrub_foliage.fs`, `debris.fs`) so fragments with `dynamicCoverage >= 1.0` never touch `staticShadowMap`.
- **Guard cloud shadow fetches behind `shadow > 0.001`:** `0.0 * cloudVis == 0.0`; skipping `Environment_CloudVisibility` on shadowed pixels (`tree_foliage.fs`, `shrub_foliage.fs`, `debris.fs`, `flower_parametric.fs`) saves 1–2 texture fetches on ~40–60% of shaded geometry with bit-exact math.

---

## 5. Draw-Call Batching & CPU Upload Discipline
- **Never mix `RL_TRIANGLES` (`DrawLineEx`) inside `RL_QUADS` HUD batches:** Use `WuxiaUI_DrawLineQuad` (`ui/ui_theme.h`, `ui/ui_theme.c`) — cut `frame_end` HUD draws from `156 → 53 draws/frame`.
- **Avoid mid-frame `UpdateMeshBuffer()` on device-local VBOs:** Costs `~1.4 ms`/call via render-pass split (`ENGINE_LANDMINES.md` §30); keep per-frame deformed meshes GPU-skinned or host-mapped.
- **Check hidden triggers of `SceneTargets_RequestFullResolutionDepth()`:** Any single caller forces full-res depth across the frame (e.g., `AtmosphereLUT_PreFrame` in `environment/atmosphere_lut.c`).

---

## 6. Dual-Backend Shader Validation Snippet
Always verify desktop `#version 330` AND mobile `#version 300 es` after any shader edit:
```bash
python3 maps/tests/test_bai_dau_shaders.py
python3 - <<'PY'
import re, subprocess, tempfile
from pathlib import Path
ROOT = Path(".")
def expand(p):
    return re.sub(r'^\s*#include\s+"([^"]+)"', lambda m: expand(ROOT / m[1]),
                  (ROOT / p).read_text(), flags=re.MULTILINE)

# Add any edited standalone .fs/.vs files + define permutations here:
checks = [
    ("environment/volumetric/shaders/volumetric_fog.fs", ["", "#define VOL_FOG_LEAN 1\n"]),
    ("post_process/shaders/taa.fs", ["", "#define TAA_NATIVE_RES 1\n#define TAA_NO_DEBUG 1\n#define TAA_VEL_ONLY_FLAGS 1\n"]),
    ("post_process/shaders/post_process.fs", ["", "#define POSTFX_LEAN 1\n#define POSTFX_NO_LUT 1\n#define POSTFX_NO_GAMUT 1\n"]),
    ("core/shaders/surface_lit.fs", ["", "#define SURFACE_LIT_LEAN 1\n"]),
]
with tempfile.TemporaryDirectory() as d:
    for rel, variants in checks:
        body = expand(rel).split("\n", 1)[1]
        for es in (False, True):
            ver = "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n" if es else "#version 330\n"
            for i, defs in enumerate(variants):
                out = Path(d) / f"{Path(rel).stem}_{int(es)}_{i}.frag"
                out.write_text(ver + defs + body)
                r = subprocess.run(["glslangValidator", str(out)], capture_output=True, text=True)
                assert r.returncode == 0, f"FAIL {rel} es={es} defs={defs!r}\n{r.stdout}\n{r.stderr}"
print("Standalone desktop+GLES shader checks PASSED")
PY
```

---

## 7. Rejected Dead Ends (Do NOT Repeat)
- **`FIFO → IMMEDIATE` swapchain hacks:** Masks VSync pacing without reducing actual GPU work; breaks frame stability.
- **Runtime-only `if` gating without `#ifdef`:** Fails to reduce SPIR-V register pressure, UBO size, or SSBO slot bindings on Intel Gen8 / MoltenVK.
- **Splitting grass/tree LOD2 shaders without cutting bandwidth/bindings:** Adds state switches for negligible ALU savings when the frame is bandwidth-bound.
- **Single union AABB across multiple water altitudes for SSR:** Regional far rivers (`Y = -8.70 m`) merged with village ponds (`Y = -0.26 m`) span the whole flat village and disable culling (`ENGINE_LANDMINES.md` §34).
- **Gating `VOL_FOG_LEAN` on `sigmoidEnabled < 0.5f`:** River-valley maps (`Environment_DeriveRiverAtmosphere`, e.g., Bãi Dâu) enable the sigmoid inversion layer permanently — keep `FogMeanLayerDensity` + `FogLayerModulation` inside `VOL_FOG_LEAN` and strip carvers/emission/3D-advection instead.
- **Comparing `RLVK_PASS_MARK` numbers across differing drain counts:** Extra drains throttle iGPU clocks and invert real A/B rankings.
