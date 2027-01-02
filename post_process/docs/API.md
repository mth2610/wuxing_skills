# Post-Processing Module API

Documents the **Post-Processing** module (`post_process/post_fx.h` and `post_process/color_grade_lut.h`). Responsible for full-screen image operations, HDR half-float pipeline, dual-filter bloom pyramid, ACES filmic tone mapping, color grading, 3D LUT strips, FXAA, and transient screen bursts.

## 1. Quick Reference

| Function / Type | Header | Role |
|---|---|---|
| `PostFXConfig` | `post_process/post_fx.h` | Configuration struct controlling bloom, tone mapping, grading, vignette, chromatic aberration, and FXAA. |
| `PostFX_Init(width, height)` | `post_process/post_fx.h` | Initializes offscreen render targets, bloom pyramid FBOs, and compiles post-fx shaders. |
| `PostFX_IsHDR()` | `post_process/post_fx.h` | Returns true if the offscreen chain uses RGBA16F (half-float) format. |
| `PostFX_Unload()` | `post_process/post_fx.h` | Frees all render textures and shaders. |
| `PostFX_Begin()` / `PostFX_End()` | `post_process/post_fx.h` | Binds and unbinds the PostFX offscreen HDR render target. |
| `PostFX_UseDirectSource(tex)` | `post_process/post_fx.h` | Points the composite pass directly at an external texture, bypassing intermediate copies when distortion is inactive. |
| `PostFX_Draw(config)` | `post_process/post_fx.h` | Executes the complete post-fx pipeline (Bloom $\to$ Composite $\to$ FXAA) onto the active framebuffer. |
| `PostFX_SetMonochrome(intensity)` | `post_process/post_fx.h` | Overrides saturation towards greyscale (used for Cảnh Giới Thái Cực). |
| `PostFXMapProfile` | `post_process/post_fx.h` | Optional per-map artistic color-grade, split-toning, bloom, and exposure profile. |
| `PostFX_SetMapProfile(profile)` / `PostFX_ClearMapProfile()` | `post_process/post_fx.h` | Activates or clears a map-scoped post-processing profile without mutating global `PostFXConfig`. Clearing the profile also invalidates temporal AA history. |
| `TAA_NextFrame(camera, width, height)` | `post_process/taa.h` | Configures full-motion TAA (4-sample zero-mean RGSS 2×2 jitter, camera-cut detection, stationary fast-path, depth request) before scene rendering. |
| `TAA_Resolve(currHdr)` | `post_process/taa.h` | Accumulates HDR color (exact-texel native sampling, pixel-own `ndc.z=0` camera reprojection, 5-tap Catmull-Rom motion fetch, subpixel-resample blur compensation, clip-distance anti-ghosting, depth-interval disocclusion, 3×3 YCoCg clip). Returns source when inactive/unready. |
| `SceneTargets_BeginVelocityPass()` / `SceneTargets_EndVelocityPass()` | `post_process/scene_targets.h` | Begin with zeroed color attachments and read-only scene depth. Write UV velocity to output 0 and flags (green = reactivity) to output 1. The separate geometry prepass keeps its normal, velocity and flags outputs at 0, 1 and 2. |
| `SMAA_Init` / `SMAA_Resize` / `SMAA_Resolve` / `SMAA_Shutdown` | `post_process/smaa.h` | Analytical 3-pass SMAA 1x (color+luma local-contrast edge detection, exact Jimenez trapezoid area search with 90° corner preservation, directional neighborhood blending) with zero external LUTs and bit-exact interior texture preservation. |
| `PostFX_SetSMAAEnabled(enabled)` / `PostFX_IsSMAAEnabled()` | `post_process/post_fx.h` | Toggles SMAA 1x morphological AA (env override `WUXING_SMAA=0|1`). |
| `PostFX_RadialBurst(pos, str, dur)` | `post_process/post_fx.h` | Triggers a transient screen-space burst/shockwave centered at a 3D world position. |
| `PostFX_UpdateTransient(cam, dt)` | `post_process/post_fx.h` | Decays active bursts and projects world positions to screen UV coordinates. |
| `ColorGradeLut_Init()` | `post_process/color_grade_lut.h` | Builds and binds the default neutral 16x16 strip LUT. |
| `ColorGradeLut_Load(path)` | `post_process/color_grade_lut.h` | Loads an external $256 \times 16$ 3D LUT strip from disk. |
| `ColorGradeLut_Texture()` | `post_process/color_grade_lut.h` | Returns the active 2D strip texture for shader binding. |
| `SceneTargets_GetWidth()` / `GetHeight()` | `post_process/scene_targets.h` | Size actually in use by the scene chain — the render scale may make it smaller than the window. Anything drawing **into** the scene target must use these. |
| `SceneTargets_SetClipPlanes(nearP, farP)` / `GetNearPlane()` / `GetFarPlane()` | `post_process/scene_targets.h` | Synchronizes the active camera clip range across main 3D projection, depth copy linearization, TAA/SSR/SSGI/ContactShadows, and volumetric/aerial passes (default `1.0..1000.0`; open-world maps raise `farP` up to `6000.0` and restore on unload). |
| `SceneTargets_GetColorFormat()` | `post_process/scene_targets.h` | Active HDR/LDR pixel format (`R11G11B10F` on Vulkan by default for half-bandwidth HDR; `RGBA16F` when `WUXING_FORCE_RGBA16F=1` or probe active). On Vulkan, linear-depth snapshots (`prevDepthTex`) use `R16F` (`RL_PIXELFORMAT_UNCOMPRESSED_R16`, clamped to `65504.0`) and `s_gbFlags` uses `R8G8_UNORM` (`.r`/`.g` only) for half-bandwidth DRAM traffic. |
| `SceneTargets_GetPostBackgroundLuma()` / `GetBackgroundLumaSerial()` | `post_process/scene_targets.h` | Downsampled scene luminance target and monotonic capture serial used to throttle auto-exposure histogram updates. |
| `HiZ_BuildMaxMips(linearDepth, maxMips)` | `post_process/hiz_pyramid.h` | Builds a bounded subset of Hi-Z mip levels (keeping full-pyramid `HiZ_Build()` intact). |
| `HiZ_BuildFirstMinLevel(linearDepth)` | `post_process/hiz_pyramid.h` | Returns a borrowed half-size texture whose red channel matches the minimum depth in mip 1 of the full pyramid. Read it at mip 0. The standalone build does not rotate full-pyramid history. Returns an empty texture if unavailable. |
| `SSR_HasValidHistory()` / `SSR_KeepActiveFromHistory()` | `post_process/ssr.h` | Queries warm temporal history and keeps SSR bound on staggered non-trace frames. |
| `SSR_SetWaterBounds(boxes, count)` | `post_process/ssr.h` | Supplies up to 8 visible water world-space `BoundingBox`es for water-only SSR (when no G-Buffer is bound), masking non-water pixels in `ssr_trace.comp` and enabling 1-fetch early-out in `ssr_resolve.comp`. |
| `SSGI_HasValidHistory()` / `SSGI_KeepActiveFromHistory()` | `post_process/ssgi.h` | Queries warm temporal history and keeps SSGI bound on staggered non-trace frames. |
| `ContactShadows_HasValidResult()` / `ContactShadows_KeepActiveFromHistory()` | `post_process/contact_shadows.h` | Queries warm result and keeps contact shadows bound on staggered non-trace frames. |
| `SceneTargets_BeginWorldRefraction()` / `EndWorldRefraction()` | `post_process/scene_targets.h` | Brackets the 3D refraction layer (shield / metaball 3D) that runs after `SceneTargets_End`: scene FBO with the **target** viewport, then the window viewport back for the 2D composite layer. |
| `SceneTargets_RequestSoftDepthRegion(rect)` | `post_process/scene_targets.h` | Arms the part of the depth buffer soft particles need this frame. `rect` is in **scene-target** pixels; build it from a world position via `SceneTargets_WindowRectToTarget()` (`GetWorldToScreen` output is window pixels). |
| `SceneTargets_WindowRectToTarget(rect)` | `post_process/scene_targets.h` | Converts a window-space rectangle to scene-target pixels (identity at scale 1.0). |
| `SceneTargets_Resize(w, h)` | `post_process/scene_targets.h` | Rebuilds the size-dependent scene buffers for a new render scale. Textures only: no shader reload. |
| `PostFX_GetWidth()` / `GetHeight()` | `post_process/post_fx.h` | Size of the post chain (main HDR copy / bloom / LDR AA source), equal to the scene size. |
| `PostFX_Resize(w, h)` | `post_process/post_fx.h` | Rebuilds the post-chain targets; shaders, LUT and uniform locations survive. |
| `RenderScale_Init(w, h)` | `post_process/render_scale.h` | Sets up the adaptive render scale (or a fixed `WUXING_RENDER_SCALE`). |
| `RenderScale_Frame(submitMs, intervalMs, w, h)` | `post_process/render_scale.h` | Once per frame, after drawing: feeds the controller. Decides on the submit time, uses the interval only as confirmation. |
| `RenderScale_TakeResize(&w, &h)` | `post_process/render_scale.h` | At the top of the frame: true when the scale changed; caller then calls the two Resize functions. |
| `RenderScale_GetScale()` / `GetWidth()` / `GetHeight()` | `post_process/render_scale.h` | Current rung (1.0 … floor), and the derived size. |

---

## 2. Data Structures

### `PostFXConfig`
Main parameter struct for configuring the post-processing stack:

```c
typedef struct {
  // Bloom
  bool bloomEnabled;
  float bloomThreshold; // HDR luma threshold (>1.0 = emissive only)
  float bloomIntensity; // Additive intensity scale
  float bloomScatter;   // Pyramid fold mix factor (default: 0.65)

  // Chromatic Aberration
  bool chromaticEnabled;
  float chromaticStrength;

  // Vignette
  bool vignetteEnabled;
  float vignetteRadius;    // Bright circle radius [0.0 .. 1.5]
  float vignetteSoftness;  // Edge falloff [0.0 .. 1.0]

  // Color Grading
  bool colorGradeEnabled;
  float contrast;          // [0.5 .. 2.0]
  float saturation;        // [0.0 .. 2.0]
  Vector3 colorTint;       // RGB tint multiplier
  Vector3 shadowTint;      // Shadow luminance tint
  Vector3 highlightTint;   // Highlight luminance tint

  // Tone Mapping
  bool  tonemapEnabled;
  float exposure;          // Pre-curve scene brightness [0.5 .. 2.0]

  // 3D Colour-grade LUT
  bool  lutEnabled;
  float lutStrength;       // Blend factor [0.0 .. 1.0]

  // Radial Blur / Transient Screen Bursts
  bool    radialBlurEnabled;
  Vector2 radialBlurCenter;   // Screen UV [0.0 .. 1.0]
  float   radialBlurStrength; // Sample offset scale
  float   radialBlurFalloff;  // UV radius for full strength

  // Anamorphic Streak Bloom
  bool  bloomStreakEnabled;
  float bloomStreakStrength; // Blend of streak vs circular tap [0.0 .. 1.0]
  float bloomStreakAngle;    // Radians (0 = horizontal)
} PostFXConfig;
```

### `PostFXMapProfile`
Optional per-map cinematic grading override applied inside `PostFX_Draw`:

```c
typedef struct {
  bool    enabled;
  float   contrast;
  float   saturation;
  Vector3 shadowTint;
  Vector3 highlightTint;
  float   bloomIntensity;
  float   exposure;
  float   bloomThreshold; // >0 overrides config bloomThreshold
  float   bloomKnee;      // >0 overrides default knee
  float   hueRestore;     // 0..1 filmic hue restore on ACES
  float   gtaoStrength;   // >0 enables on High and overrides Ultra's 0.42. <0 disables.
  Vector3 gtaoTint;       // Multi-bounce colored AO tint (0 = legacy neutral black)
  float   bloomScatter;   // >0 overrides default 0.65 bloom pyramid spread
  float   highlightProtection; // (0,1] enables HDR metering, shadow recovery and neutral highlight rolloff
  float   gtaoRadius;      // Positive outer radius in metres, zero retains single-scale AO
  float   gamutCompression; // [0,1] blend toward soft grade and hue-preserving gamut limits
} PostFXMapProfile;
```

Set the profile before the scene pass. A positive `highlightProtection` enables the bounded log meter in `scene_targets.c`. Mode switches and explicit `SceneTargets_InvalidateViewHistory()` cuts prime exposure from the next valid background. The VFX background retains its linear RGB channels. Alpha is reserved for metering. Zero retains the legacy meter and tone curve.

`exposure.fs` meters that alpha channel on a grid up to 64 × 64. Before ACES, `post_process.fs` lifts shaded surfaces with a shared RGB multiplier. The lift preserves black and fades to zero when the brightest exposed channel reaches 0.48.

With perspective depth available, `post_fx.c` enables GTAO on Ultra and on High for profiles with positive `gtaoStrength`. A negative profile strength or `WUXING_GTAO=0` disables it. `GTAO_Render` in `gtao.c` returns visibility at the current linear depth resolution, either full scene size or half size rounded up.

A positive `gtaoRadius` selects `GTAO_RenderWithRadius` when AO is active. In `gtao.c` the outer radius is bounded to 0.5–5 m and the contact radius is the smaller of 0.48 m and 32% of the outer radius. The horizon shader in `shaders/gtao.fs` combines both distances before selecting each blocker. `PostFX_SetCamera` in `post_fx.c` requests full scene depth for this mode. `SceneTargets_RequestFullResolutionDepth` in `scene_targets.c` applies to the next snapshot and leaves the persistent depth policy intact. The existing half-resolution fallback remains available.

In `shaders/post_process.fs`, `gamutCompression` softens the contrast endpoints before split toning. After tinting and before the optional LUT, it rolls off display luminance above 0.94 and reduces chroma along a constant-hue direction near the RGB limits. At zero the original contrast and channel clamps apply.

---

## 3. Core Invariants & Calling Conventions

1. **HDR Domain Preservation:**
   - Scene rasterization and bloom pyramid levels 0–5 operate in linear HDR space using `RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16`.
   - ACES tone mapping converts HDR scene radiance into display-referred $[0.0, 1.0]$ LDR.
2. **Display-Referred Color LUT:**
   - The 3D strip LUT is applied **after** tone mapping on display-referred values. Applying a LUT to HDR scene radiance would clamp highlights.
3. **FXAA Placement:**
   - FXAA operates on perceptual luminance after tone mapping. When FXAA is enabled, the composite renders to `ldrTex` before FXAA resolves to the backbuffer.
4. **Direct Source Bypass (`PostFX_UseDirectSource`):**
   - When no distortion shockwaves are active, `PostFX_UseDirectSource()` is called instead of `PostFX_Begin()` / `PostFX_End()`, eliminating an unnecessary full-screen HDR blit (~15 MB per frame at 720p).
5. **Transient Screen Burst Trauma Model:**
   - Bursts are registered via `PostFX_RadialBurst(worldPos, strength, duration)`. Only the highest-magnitude burst is projected and active at any time, preventing competing focal points.


---

## 4. Adaptive Render Scale

The frame is fill-bound: on the target hardware (Intel iGPU through rlvk/MoltenVK at 1280x720,
HIGH) the cost tracks the number of shaded pixels almost linearly, so the scene chain renders at
`scale * display` and the post composite upscales to the swapchain with the blit that already
existed for the Android native-size mismatch.

**The rung is a per-map constant, not a per-second variable.** Every change reallocates the scene
and post chains (~35 MB at 720p) and rebuilds six framebuffers: a hitch of tens of milliseconds,
a window for the compositor to present a blank frame, and — because the frame sits next to the
16.67 ms refresh — a 1.5 ms step can flip the delivered rate between one and two refreshes. A
controller that tracks the budget therefore oscillates 60 → 30 fps and flashes the screen on each
step. Both were observed in play.

- **Ladder:** `1.00, 0.92, 0.85, 0.78, 0.72, 0.68`. Defaults to **1.00 fixed native resolution** (`s_adaptive = false`) because graphics quality tiers (`UNLIT`, `LOW`, `MED`, `HIGH`, `ULTRA`) are explicitly chosen by the user. Adaptive stepping or fixed sub-native rungs are opt-in via environment variables.
- **Settle:** the first ~2 s after a map/screen change are ignored — asset and effect ramp-in is
  not the steady state (a calibration in that window claimed 11.6 ms where the steady state was
  16.8 ms, and the controller then had to walk itself back down).
- **Down:** one rung after ~1.3 s of sustained submit > 16.0 ms (up to 5 per map, enough to walk
  to the floor). Never on a single hitch frame.
- **Up:** one rung after ~4 s of sustained submit < 12.2 ms, **once per map**. If a down-step
  follows within 15 s, the up-step is marked wrong and never retried on that map.
- **Signal:** the *submit* time of the frame (top of the frame → just before `EndDrawing`),
  excluding the vsync wait. A delivered interval saturates at one refresh under
  `SetTargetFPS(60)` and cannot distinguish a 9 ms frame from a 16.5 ms one, so it is not used.
- **Contrast-Adaptive Sharpening (CAS / RCAS) & SMAA 1x:** Settled TAA runs true ring-free perceptual FidelityFX RCAS (`0.52` default, reversible `T(l)=sqrt(l/(1+l))` luma domain, `hitMin`/`hitMax` + high-contrast `edgeDamp` + HDR emissive `hdrDamp`, no `[minN, maxN]` peak-canceling clamp) in `post_process.fs`. Analytical **SMAA 1x** (`post_process/smaa.c`, `smaa_edges.fs`/`smaa_weights.fs`/`smaa_blend.fs`) leaves 88–98% of interior texture pixels bit-exact while matching 4× MSAA edge smoothing, applying RCAS only on sub-native scales (`scale < 1.0`). FXAA 3.11 (`fxaa.fs`) uses ridge-protected edge offsets, high-contrast-gated subpixel AA, and `0.0` native sharpening (sub-native RCAS only).
- **World-space passes after `SceneTargets_End`** (shield / liquid-metaball 3D refraction) must be
  bracketed by `SceneTargets_BeginWorldRefraction()` / `SceneTargets_EndWorldRefraction()`:
  re-binding the scene FBO does not restore its viewport, and `EndTextureMode` left it at the
  window size. The 2D layer that follows (gas/liquid/metaball composites, volumetric fog) must
  keep the window viewport — it draws with the window ortho (`post_process/docs/LANDMINES.md` #14).
- **Knobs:** `WUXING_RENDER_SCALE` pins a fixed rung for A/B; `WUXING_RENDER_SCALE_START` changes
  the starting rung; `WUXING_RENDER_SCALE_MIN` moves the floor (default 0.80).
- **Headless captures are pinned to a fixed scale** so a capture is reproducible;
  `WUXING_RENDER_SCALE_ADAPTIVE=1` forces the controller on there for testing.

## Patch Log

| Date | Editor | Section edited | Based on which source | Tier |
|---|---|---|---|---|
| 2027-01-02 | Antigravity | Documented `SSR_SetWaterBounds` (`ssr.h`) and Vulkan `R16F` linear depth + `R8G8_UNORM` flags formats (`scene_targets.c`) | `post_process/ssr.h`, `post_process/ssr.c`, `post_process/scene_targets.c` | Ground-truth |
| 2027-01-01 | Codex | Standalone first minimum-depth level and motion target clear contract | hiz_pyramid.h, scene_targets.c | Ground-truth |
| 2026-12-31 | Codex | Velocity pass attachment contract | scene_targets.h | Ground-truth |
| 2026-12-24 | Codex | Map AO radius, native depth request and gamut compression | post_fx.h, post_fx.c, gtao.c, scene_targets.c, shaders/gtao.fs, shaders/post_process.fs | Ground-truth |
| 2026-12-12 | Codex | Profile occlusion, depth resolution and HDR response | post_fx.c, gtao.c, gtao.h, exposure.fs, post_process.fs | Ground-truth |
| 2026-12-12 | Codex | Optional highlight protection | post_fx.h, scene_targets.c | Ground-truth |
| 2026-11-26 | Codex | Temporal AA quick reference | taa.h, taa.c, post_fx.c | Ground-truth |
| 2026-12-25 | Antigravity | AAA Phases 2/4/5/7: Thin G-Buffer MRT (`scene_targets.h`), Hi-Z pyramid (`hiz_pyramid.h`), ambient-only GTAO + bent normals (`gtao.h`), full-motion TAA/TSR-Lite (`taa.h`), screen-space contact shadows (`contact_shadows.h`), Hi-Z SSR (`ssr.h`), half-res SSGI (`ssgi.h`), 256-bin histogram exposure (`exposure_histogram.h`), AgX/ACES 2.0 + 3D LUT (`post_fx.h`, `color_grade_lut.h`), Bokeh DoF (`dof.h`), Motion Blur (`motion_blur.h`) | `post_process/*.h`, `post_process/shaders/*` | Ground-truth |
| 2026-12-26 | Antigravity | Analytical SMAA 1x (`smaa.h`/`smaa.c`), perceptual ring-free RCAS fix (`post_process.fs`), RGSS-4 crisp TAA with clip-distance anti-ghosting & motion anti-smear (`taa.c`/`taa.fs`), ridge-protected FXAA (`fxaa.fs`) | `post_process/smaa.*`, `post_process/taa.c`, `post_process/post_fx.*`, `post_process/shaders/*` | Ground-truth |
