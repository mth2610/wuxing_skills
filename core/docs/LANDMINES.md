# core — Landmines

> Distilled, reusable debugging lessons for the **core** module. Format: Symptom → Cause → Rule (`DOC_ARCHITECTURE.md` §6).
> Cross-cutting traps (batching hazard, depth-test-vs-mask, `rlFrustum near<1.0`, lit-material-dark, emitter collision) live in root `ENGINE_LANDMINES.md` — read that too.
> Long session logs and open backlog are in `PROGRESS.md`, not here.

### A shader can compile after its fragment source failed to expand

**Symptom.** A black terrain capture logs an expanded source size error, followed by successful shader compilation and a missing `u_vfxLightCount` warning.

**Cause.** `LoadShaderProcessed` in `core/resource_manager.c` forwards a null fragment source to raylib when expansion fails. The resulting fallback can still have a valid shader ID and be cached.

**Rule.** Check expansion errors before debugging uniforms. `core/shading/shader_preprocessor.c` allows 256 KiB for the full translation unit and 128 KiB per nested include. Run `scripts/run_core_tests.sh shader_preprocessor` to check the real terrain fragment with injected defines.

### Idle terrain still queries the earthquake pools

**Symptom.** The idle VFX tester spends CPU time sampling seismic waves and cracks at floor vertices.

**Cause.** Both effects used to register their height callbacks every update, including frames with empty pools. The crack callback also sampled the same seismic wave again.

**Rule.** Keep displacement slot 1 empty while both pools are idle. `core/composition/earth/earth_ground.inl` combines the old contributions as the wave plus the displacement with greater magnitude, with ties going to the crack. Dropping either contribution changes the visible wave height. Keep counts exact across slot reuse, explicit kills and natural expiry. Run `scripts/run_core_tests.sh earth_ground` for hook and amplitude checks.

### Immediate-Mode Shaders With Custom Samplers Lose Binding 0 Under `rlvk` Without `texture0`

**Symptom.** A custom immediate-mode shader (`rlBegin`/`rlEnd`) with two custom samplers (`u_crackField`, `u_rockNoise`) and no `uniform sampler2D texture0;` compiles cleanly with no warnings, binds `u_rockNoise` normally, yet `u_crackField` silently samples `1×1` white `(1, 1, 1, 1)`.

**Cause.** `third_party/vulkan/rlvk/rlvk_frame.inl` (`rlvkPushSet0Batch`) falls back to `texture0Binding = 0` when a shader does not declare `texture0`, unconditionally pushes `tex0Slot` (default white when `rlSetTexture` is 0) to binding 0, and skips `b == texture0Binding` in its remaining-sampler loop. Whichever custom sampler `shaderc` assigns to binding 0 gets overwritten by default white.

**Rule.** Name the primary immediate-mode sampler `texture0` and wrap the draw in `rlSetTexture(tex.id)` ... `rlDrawRenderBatchActive()` `rlSetTexture(0)` (also keep `SetShaderValueTexture` for GL/GLES). Bind secondary samplers via `SetShaderValueTexture` inside `BeginShaderMode`.

### `rlNormal3f` Is View-Matrix Rotated by `rlvk` Inside `BeginMode3D`

**Symptom.** Immediate-mode VFX shaders packing RGB radiance, IDs, or local unit directions into `rlNormal3f` render with wrong rotated colors (e.g., white-cyan/gold turns magenta/purple) or camera-dependent noise distortion under Vulkan (`rlvk`).

**Cause.** `third_party/vulkan/rlvk/rlvk_matrix.inl` CPU-multiplies `rlNormal3f(x, y, z)` by `RLVK.State.transform` (the camera view matrix) whenever `transformRequired == true` (inside `BeginMode3D`). Only `length(vertexNormal)` stays invariant; `vertexColor` and `vertexTexCoord` pass through untransformed.

**Rule.** Never pack RGB colors, integer IDs, flags, or local-space triplanar directions into `rlNormal3f`. Put discrete IDs/kinds in uniforms (flushing `rlDrawRenderBatchActive()` between values), un-rotated linear chromaticity/attributes in `rlColor4ub`, scalar magnitude in `length(vertexNormal)` if needed, and reconstruct local-space directions from `vertexTexCoord` in the vertex shader.

### Sunken 3D Crevices / Fissures Occluded by Terrain Depth Buffer

**Symptom.** A 3D crack mesh designed with physical depth (plunging below ground level $Y < \text{ground}$) is invisible or clipped away, or terrain displacement creates giant 1.5m blurry funnels and tanks frame rate from 60 to 15 FPS.

**Cause.**
1. The terrain mesh is rendered first into the depth buffer at $Y = \text{ground}$. Subsequent geometry drawn below ground level ($Y = \text{ground} - \text{depth}$) fails the `GL_LEQUAL` depth test against the existing terrain depth buffer and is discarded.
2. In `default_arena.c`, enabling `waveActive = true` causes `ShadeArenaVertex` to run finite-difference normal queries across 576 vertices $\times 4$ samples ($2,304$ queries/frame) with an `eps = 0.30m` radius, turning a $20\text{cm}$ sharp crack into a $1.5\text{m}$ muddy shadow and wasting $15\text{ms}$ of CPU time.

**Rule.**
1. Render sunken chasm meshes using two ordered sub-passes with `rlDisableDepthTest()` and `rlDisableDepthMask()`: Sub-pass A draws outer soil lip transitions, Sub-pass B draws steep vertical rock cliff walls and the sunken chasm floor. This guarantees the canyon interior is never occluded by overlapping outer lips at branch junctions.
2. Ground displacement in `MapManager_GetGroundHeightAt` must use tightly bounded segment radii (`maxRadius = halfWidth * 1.35f`), and `VC_EarthCrack_GetPrimaryWaveData` must return `false` so the costly finite-difference shading loop is bypassed.



**Symptom.** A generated material declares `premultiplied`, calls
`VFX_ResolveBody`, and is drawn under caller-owned blend state. It still renders,
but its soft edges, HDR energy and bright-background colour depend on whichever
blend happened to be active rather than on the declared material model.

**Cause.** The `.mat` compiler validated the spelling of `output` and copied it
into a generated comment, but neither checked the fragment resolver nor emitted
a value the runtime could consume. Both `effect_material` and `crystal` carried
this silent mismatch.

**Rule.** Treat material output, resolver permutation and blend state as one
decision. The compiler rejects a fixed-resolver mismatch and emits
`*_OUTPUT_SURFACE`; opt-in EffectMaterial VFX draws load the matching `OUTPUT_*`
variant and enter it through `Material_BeginVFX`, which rejects an additive/BODY
or alpha-premultiplied/EMISSION mismatch before touching render state. Guards:
`material_output_contract_test.c` and `material_vfx_runtime_test.c`. Keep legacy
loaders isolated until a VFX is deliberately migrated and visually approved.

### A raymarched RenderTexture needs the inverse of its final display flip

**Symptom.** `environment/volumetric/volumetric_gas.c` injected at the exact clicked world point,
but the plume rendered above or below it. Reversing atlas Y made buoyancy look
upward while keeping the source displaced; reversing the complete atlas row
then produced two unequal parallel plumes.

**Cause.** `environment/volumetric/volumetric_gas.c::Volumetric_CompositeVFX` displays the completed
raymarch target with a negative source height. A displayed screen Y therefore
reaches `environment/volumetric/shaders/gas_volume.fs` as `1-screenY`; reconstructing directly
from `fragTexCoord` casts the wrong world ray. A Vulkan micro-repro measured the
error against `GetWorldToScreen`: direct UV missed by 61.79 px, while undoing
the flip missed by only 1.51 px. Atlas reversal only compensated the apparent
motion: it mirrored density inside the world volume, and a full-row reversal
also remapped vertical rows of Z-slice tiles. The Real-Shading §7.26 matrix leak
is a related symptom but not this cause; its `shadow_pipeline` guard passes.
The same correction owns scene depth: sampling depth at the uncorrected
`fragTexCoord` while reconstructing with corrected `uv` pairs the current ray
with the vertically opposite scene row.

**Rule.** Keep `VolumetricGas_UploadAtlas` in direct `(tileY*height+y)` order, undo
the RenderTexture display inversion once in `gas_volume.fs` for inverse
projection, and sample scene depth with that same corrected `uv`; then retain
the final negative-height draw. Guard the atlas and ray boundaries
separately with `gas_atlas_orientation_test`, `gas_screen_uv_test`, and Vulkan
scenario `gas_projection`.

### A rising plume can read as descending when its source is a pulse train

**Symptom.** The simulated density centre moves toward positive world Y, yet
the visible effect seems to step downward and begins above the requested ground
point.

**Cause.** Large, separated source spheres were injected at 10–14 Hz. Each new
lower sphere became brighter than the older rising sphere, so the dominant
screen-space lobe jumped downward at every pulse. The source sphere was also
centred above a volume whose lower boundary equalled the requested point; grid
clamping cut off its lower half and moved the first visible centroid upward.

**Rule.** A continuous gas source uses small mass-normalized micro-injections,
centres them on the supplied world point, and reserves grid space below that
point so boundary clipping does not move the source. Test solver motion and the
authored injection sequence separately: a positive density-centre velocity does
not prove that successive rendered lobes communicate upward motion.

### A depth row mirrored from its ray turns a gas ring into a half-ring

**Symptom.** A raymarched shockwave is complete over sky/empty background but
loses its far half over terrain, sometimes only at particular map positions.
It resembles unstable draw ordering, yet the missing region follows opaque
scene coverage.

**Cause.** The gas composite reconstructed its ray from display-corrected `uv`
but sampled scene depth at uncorrected `fragTexCoord`. On a flat ground plane,
a shader debug view of reconstructed world Y was correct only along the middle
horizontal strip and diverged symmetrically above and below it: the exact
signature of pairing row `y` with depth from row `1-y`. `WUXING_VFX_BG` masked
the bug because it skips the map, leaving no receiver depth to clip against.

**Rule.** Ray direction, sampled depth, and inverse reconstruction must all use
the same display-corrected UV. Validate depth reconstruction on a flat receiver:
its recovered world Y must stay constant over the whole gas box, not merely at
the screen centre. Keep depth clipping enabled so actors and props still occlude
gas correctly.

### Noise range and gate chains — promoted
Both from removing SHOCK RING's texture and rebuilding its tail procedurally
(which is the shipping version)
(`ENGINE_LANDMINES.md`): *An fbm you AVERAGE has no range left for a threshold to
bite on* (and over-stretching clamps it bimodal, which looks the same), and
*Every gate in a chain is a fraction, and their product is not*. The instrument
that settled the first one — painting the field out as the fragment colour for a
single capture — is worth reaching for far earlier than it was here.

### Gas breakup needs both solver curl and low-density erosion

- **Symptom:** Fire and smoke advect in the right direction but remain soft
  tubes with little tearing; fire is one orange tone with no readable hot core.
- **Cause:** `environment/volumetric/gas_sim.c` previously combined semi-Lagrangian advection,
  buoyancy and pressure projection without restoring dissipated curl, while
  `environment/volumetric/shaders/gas_volume.fs` mapped all density through one body color and
  all heat through one emission color.
- **Rule:** Preserve small eddies with bounded vorticity confinement, erode only
  low-density boundaries with multiplicative world-space `fbm3`, and gate a
  narrow orange-to-yellow-to-near-white core from pre-erosion reaction,
  temperature and density. Keep multi-octave breakup HIGH-only;
  `environment/volumetric/shaders/gas_volume.fs` uses single-octave `vnoise3` on MED/LOW.
  Raymarch striping is the separate promoted rule in `ENGINE_LANDMINES.md`.

### A fire volume cannot shade its hot body like cooling smoke

- **Symptom:** The reaction ramp contains orange, yellow and a pale core, but
  the rendered flame is still muddy and dark. On a blue background it develops
  a brown-purple veil, most visibly around Gas Plume and Flame Jet. Once the
  volume is reconstructed smoothly, this can read as a black smoke blanket with
  random white islands inside it.
- **Cause:** Density outlives temperature and reaction, yet all `GAS_FIRE`
  density used one dark carrier and one diffuse-light factor. The latter could
  fall to `0.2`, so even a hot self-emitting sample first contributed a nearly
  black body before emission was added. The first attempted fix lowered that
  carrier's opacity but reused the same reduced alpha for emission, trading the
  dark veil for a dim, milky flame. Cooling density then kept absorbing the
  background after the bright channels dissipated.
- **Rule:** Treat fire extinction, body tone and emission as separate optical
  signals. Hot density is warm, less opaque and self-lit; a separate explicit
  `GAS_SMOKE` volume is neutral, moderately opaque and may retain volume
  shading. Derive emission transport from full density alpha gated by reaction
  and heat, never from smoke coverage. `GAS_FIRE` cooling residue must fade
  while remaining palette-warm;
  create a separate `GAS_SMOKE` layer when an effect actually needs smoke.
  Temperature, reaction and density select the near-white core, while procedural
  noise may only modulate that selection. Reaction may decay faster than density
  to hand fire off to smoke, but should retain at least half its density-relative
  strength after one second for a readable flame body.

### Emissive gas cannot use dormant density as a body shell

- **Symptom:** Fire and energy are surrounded by a dark smoke-like rim. ENERGY
  also develops detached pale points that move randomly through an otherwise
  smooth plasma body.
- **Cause:** ENERGY assigned full body opacity to every density sample, even
  when reaction and temperature were dormant. Its HDR core then used a
  high-threshold procedural noise sample as a selector, so unrelated noise peaks
  became isolated white cores.
- **Rule:** Gate FIRE and ENERGY body coverage by reaction/heat activity; dormant
  density has zero body opacity. Temperature, reaction and density select their
  coherent HDR cores. Noise may modulate a selected core, but its minimum weight
  must remain high enough that noise alone cannot create or erase the core.

### White smoke needs both a bright preset and a lighting floor

- **Symptom:** Nominally neutral smoke reads as black soot, especially on dark
  scenes or in the shadowed half of the volume.
- **Cause:** A mid-grey preset was multiplied by a diffuse floor as low as
  `0.2`, allowing ordinary internal shading to push smoke close to black.
- **Rule:** Default smoke uses a high-luminance, low-chroma preset. Keep material
  tint subtle and retain a grey lighting floor high enough to preserve internal
  depth without turning shadows black. Strongly coloured or black smoke must be
  an explicit authored variant, not the shared `GAS_SMOKE` default.

### A small fire composition must repay opacity removed by the shared shader

- **Symptom:** The shared fire renderer no longer has a dark veil, yet Gas Plume
  becomes a faint beige smudge while Gas Vortex remains clearly readable.
- **Cause:** At the time, Gas Vortex used `GAS_ENERGY` with full carrier opacity,
  density scale `2.2` and an extra `1.6x` emission gain. Gas Plume retained the
  generic FIRE preset's lower injection, `1.8` density scale and unscaled emission after the
  FIRE shader deliberately reduced hot-body coverage.
- **Rule:** When shared optics reduce coverage, measure the composition's
  normalized per-second density and reaction budgets rather than compensating
  with another shader-wide gain. Restore the small primary at its authoring
  site, gate the lift by `GasKind`, and leave smoke/energy variants unchanged.

### Ray-integrated fire can look hot while never crossing the bloom threshold

- **Symptom:** A volumetric flame has a pale center but no readable post-process
  halo, even though the scene target is HDR and bloom is enabled.
- **Cause:** Integrating emission through many low-alpha raymarch samples can
  keep the final HDR fragment below the `1.25` bright-pass threshold. Multiplying
  the bloom candidate by heat and density again after already gating on those
  fields compounds the loss. The opposite compensation is also wrong: taking
  the maximum hot voxel anywhere on the ray and adding it without transmittance
  lets a hidden rear voxel paint a broad white patch over the visible flame.
  Raising all fire emission likewise turns the plume beige and erases its orange
  shoulder.
- **Rule:** Accumulate a separate HDR core radiance with the same front-to-back
  visibility as the volume: `transmittance * densityAlpha * coreWeight`. Add
  that narrow physical signal before the shared premultiplied resolver. The
  carrier remains below threshold, rear hotspots remain attenuated, and only
  the visible reaction/temperature/density core may clear the threshold. Test
  an above-threshold core, a far-below-threshold edge, and front-versus-rear
  contribution.

### A sharp feature on a two-sided swept sheet doubles — promoted
`ENGINE_LANDMINES.md`, *A feature on a two-sided swept sheet is drawn TWICE*.
SHOCK RING's leading edge came out as two concentric circles: the primitive
sweeps its section at ±normal, so a sharp feature placed where the section is
widest is drawn once per sheet. Put sharp features at the fold, where the sheets
coincide.

### A wrapped sheet's minification, and the bloom threshold — both promoted
Two SHOCK RING lessons live in root `ENGINE_LANDMINES.md` because any module with
a shader can repeat them:
- *A sheet wrapped N times around a ring is minified N·W/P — and nothing here
  mipmaps.* Choosing a tiling rate to avoid magnification overshot into 10x
  minification, which with no mip chain is grain, which the coverage ramps then
  average into flat haze.
- *An effect that does not cross the bloom threshold does not glow, and no single
  term shows it.* Multiply the chain out to the number the prefilter tests, and
  keep coverage and brightness on separate resolver arguments.

### An emissive mask that WIDENS with intensity spends the coverage it needs on bright ground
RIFT BOLT (`vc_rift_bolt.inl`) is a dark crust with light escaping through a
fissure network, built specifically so the darkening budget
(`BRIGHT_BACKGROUND_VFX_SPEC.md` §5.7) is structural rather than a tuning value.
Its first measured matrix said otherwise: on white, `darken%` 9.9 and `body%`
0.77 against 4.62 on dark — an 83% collapse, i.e. exactly the additive-only
failure the construction exists to prevent, on an effect whose whole premise is
that it cannot fail that way.

- **Cause.** The fissure gate was `u_crackGate - breathe - 0.05 * u_intensity`.
  That extra term opens the crust WIDER the more alive the bolt is, which reads
  as a good idea and is backwards: coverage is `1 - crackMask`, so at full
  intensity the fissures took most of the shell, coverage went to ~0 over it,
  and what remained was emission over an almost transparent sphere. The gate
  base (0.70) was also below the ridge field's useful range — `ridgedFbm3`
  averages ~0.5 and its branching crests sit near 0.85, so 0.70 selected the
  crests' broad shoulders instead of the crests.
- **The tell.** `body%` divided by its own dark-background value, not `darken%`
  alone. `cover%` looked fine (the additive halo and the sparks hold it up on a
  dark plate) and `structure` looked fine (read `absvar` — it barely moved). The
  number that named the defect was body area collapsing while total footprint
  did not.
- **Rule.** In a coverage-and-emission surface, the emissive mask is the
  COMPLEMENT of the thing that darkens: anything that grows it — intensity,
  charge, a "more energy" knob — spends the darkening budget. Drive those into
  the emission GAIN, which is HDR and free, never into the mask's area. And gate
  a ridge field against the level its crests actually reach, not against its
  mean. Gate 0.70 -> 0.79 with the intensity term removed took white `darken%`
  9.9 -> 83.8 and `|d|` 0.098 -> 0.387 with no other change.
- **Sixth: N spirals inside a sphere is a PIXEL BUDGET, not a taste question.**
  With the twist radii finally inside the shell, all three threads merged into
  one rope (owner: "sao giờ chỉ còn thấy 1 trail?"). The arithmetic says why:
  each ribbon was 10-14 px wide on orbits only 8-16 px from the axis, i.e. **as
  wide as the circle it travelled on**. Three competing constraints share one
  number — the room between the axis and the surface: a strand must stay inside
  the shell (orbit <= 1 radius) or it detaches; it must stay above ~5 px or it
  dashes; and for N strands to READ as N their orbit spacing must exceed their
  ribbon width. So **N strands need roughly N x (ribbon width) of radial room**,
  and at a 20 px radius that caps N at two, not three. Check this budget BEFORE
  authoring the count — it is three lines of arithmetic and it decides a shape
  that no amount of tuning can produce afterwards.

- **Fifth: the twist radius was in the wrong unit, and the threads came off the
  ball.** The wake's spiral radii were authored as multiples of the head's
  DIAMETER while everything they had to stay inside — the shell — is one RADIUS
  from the axis. 0.78 diameters is 1.56 radii, so all three helices ran entirely
  OUTSIDE the sphere and the threads visibly detached from it (owner: "những
  sợi trail xoắn nó tách rời khỏi quả cầu"). **Anything that must stay inside a
  sphere is expressed in its RADIUS; only things measured across it are in
  diameters** — and when one table mixes both (widths in diameters, orbits in
  radii here) each column says which, because the two differ by exactly the
  factor that hides a bug of this shape.
  Worth knowing before hand-rolling the next one: `Trail_SetFollowerOrbit(id,
  radius, speed, axis, phase)` already exists in `core/trails/trail_system.h`.
  It was not used here only because it cannot wander or breathe, which is what
  keeps three helices from reading as machined springs.

- **Fourth, when the wake was given a twist.** Two of the bolt's ribbons were
  put on helices about the flight axis so they braid around the head. At 1.00
  diameter and 24 rad/s against a ~5 m/s emitter the strand left the husk, shot
  to a hard point and folded back — a chevron welded to the head, not a
  corkscrew. **A helix reads as a twist only while its TANGENTIAL speed stays
  well under its FORWARD speed** (`radius * spin` vs `speed`; past roughly 0.35
  the pitch angle is steep enough that consecutive history nodes step across the
  path instead of down it, and every ordering constraint in the trail system
  then fights the motion). So the authored spin is a CEILING and the rate used
  is `min(spin, 0.35 * speed / radius)` — which also means a decelerating
  emitter stops twisting instead of thrashing in place. Because the rate varies,
  the angle must be INTEGRATED per frame; `elapsed * spin` snaps visibly every
  time the clamp moves. Reusable helper: `VC_MotionOrbitAxis` in
  `core/composition/common/vc_motion.h` — the pre-existing orbit/helix helpers
  all go through `VC_RingPointXZ` and turn about WORLD Y, which flattens to
  nothing on anything flying steeply.

- **Third finding, when the body was rescaled.** The husk shipped at 0.35 m
  radius and the owner cut it to 0.12 — inside root `CLAUDE.md`'s 0.10-0.20
  mesh band, where every other projectile in the tree lives. The fissure
  frequency did NOT survive the move: `crackScale = 5.6` had half the pixels to
  live in and the connected network broke into SPECKLE, isolated bright dots,
  with `detail` on white falling 0.203 -> 0.146. **A noise-detail field is
  authored against the body's SIZE ON SCREEN, not against the body.** Halving
  the radius means roughly halving the frequency (5.6 -> 3.0) and widening the
  threshold band (0.065 -> 0.095) so each feature keeps a shoulder to be read
  by; leaving both alone silently converts structure into aliasing, and the
  post-FX then picks the aliasing up as coloured fringing.

- **Second finding from the same matrix, and it ended a primary.** One shed
  debris strand spawned at the bolt's CENTRE at 3.2 radii long crossed the husk
  as a bright bar — with a post-FX streak star on it — and cut the fissure
  network, the one thing the effect is read by. Shortening it and moving it
  behind the shell fixed the capture, and the owner then cut the layer and
  `VFX_ComposeSparkTrail` with it (27/08/2026): a primary whose entire subject
  is one additive dash reads as a dash at every size that registers on screen.
  The general rule survives the deletion — **debris belongs BEHIND the body that
  threw it and subordinate to it in size**, and an additive strand laid across a
  coverage-carrying body erases exactly the structure that body exists to show.

### A source-scanning test starts FAILING because the file it scans grew
`decal_system_test.c` failed on "Read-only render statistics expose CPU culling
results" the moment an unrelated change added ~50 lines to `decal_system.c`.
Every string the assertion looks for was still there, spelled correctly.

- **Cause.** These tests assert on source text: `Has(path, needle)` reads the
  file and runs `strstr`. It read into a **fixed buffer** — `static char
  text[48000]` — and `decal_system.c` had just crossed 49,273 bytes. Everything
  below offset 48,000 became invisible, so assertions about the bottom of a file
  fail while the code is correct.
- **Why it is worse than a normal flake.** It degrades *silently and by
  position*. Nothing reports truncation; the failure names an assertion whose
  subject is fine, so the search starts in the wrong file. And the polarity can
  invert: an assertion of the form `!Has(...)` — "this file must NOT mention X" —
  starts PASSING for every file that outgrows the buffer, which is a guard that
  quietly stops guarding.
- **Rule.** A source-scanning helper reads the WHOLE file — size it with
  `fseek`/`ftell` and allocate — or streams with an overlap window like
  `particle_manager_contract_test.c` does. Never a fixed buffer. Fixed on
  20/08/2026 in `decal_system_test.c` (48 KB) and `smoke_fire_emitter_test.c`
  (64 KB against a 51 KB input — one edit from the cliff). Other tests in
  `core/tests/` still use 300–600 KB buffers; those have room today, and the
  same trap tomorrow.

### A generated sheet renders EMPTY while every term still looks right — two range bugs
Both were hit generating `assets/textures/shock_ring_smoke.png`. Each produces the
same symptom (the consumer draws almost nothing) and neither shows up as a wrong
value anywhere you would look.

- **Normalise an accumulation buffer on a PERCENTILE, not the maximum.**
  A particle/streak sim accumulates: wherever many strokes cross, a handful of
  pixels end up several times hotter than anything else. Dividing the buffer by
  its max then pushes the real content far down — measured at **88% of the sheet
  under alpha 0.1** — so every threshold in the consumer finds nothing. The
  generator's maths is correct, the preview looks plausible, and the effect is
  blank. Take the level ~99.2% of *non-zero* samples fall below and clamp above it.
- **Remap the band the data actually occupies before thresholding it.**
  Thin smoke leaves most of a sheet empty and most of the rest under 0.3, while
  shader constants (`smoothstep(0.26, 0.78, dens)`, an erosion threshold running
  to 0.8) are written as if the field spans 0..1. They then measure against a
  range the data never reaches. Put ONE remap immediately after sampling
  (`sheet = smoothstep(lo, hi, sheet)`) and retune that line when the sheet
  changes — never the thresholds downstream, which encode intent rather than
  the asset's histogram.
- **Rule:** when a new generated asset renders as nothing, plot its channel
  histogram before touching the consumer. Both bugs are visible instantly there
  and invisible everywhere else.

### A texture that wraps a closed ring must be PERIODIC, not merely mapped once
- **Symptom:** a large gap appears in the same place on every ring, every time.
  It reads as an erosion bug and survives every attempt to tune the erosion.
- **Cause:** the strip was authored non-tiling with deliberately blank ends. A
  bare `fract(u * k)` puts those blank ends at fixed angles.
- **Rule:** make the generator periodic in x — wrap the noise lattice AND wrap
  particle positions — and declare `wrap: "repeat"` / `seam: "tileable_both_axes"`
  in `assets/vfx_surface_profiles.json`. Remapping the sample into `0.06..0.94` to
  dodge the margins works, but it is a workaround in the consumer for a defect in
  the asset, and it costs texel density exactly where the ring is largest.

### Wispy filaments are a LEVEL SET, not geometry — never generate them per-cell
- **Symptom:** an effect meant to look like torn smoke with glowing wisps comes
  out as a comb: evenly spaced spikes (a sunburst), or after enough warping,
  evenly spaced curved spikes (eyelashes). Adding per-feature jitter, domain
  warp, staggered roots and varied lengths all improve it and none of them fix
  it — the regular spacing survives every one.
- **Cause:** the construction generated one feature per cell of a subdivided
  coordinate (`fract(u * N)` with a hash per cell). That has a comb built in:
  one feature per cell means the features are evenly spaced BY DEFINITION, and
  the eye reads the spacing long before it reads any per-feature variation.
  Nothing applied afterwards touches the period, because the period is the
  construction.
- **Rule:** build such silhouettes SUBTRACTIVELY. Draw a continuous solid mass,
  then erode it with a threshold on a noise field, and light the narrow band
  where the field crosses that threshold. The lit set is then `{noise == thr}`,
  an **iso-contour of the field**, which is thin everywhere by definition, curls
  because noise gradients curl, and closes into loops because contours of a
  scalar field close. Gaps set the rhythm, and the gaps are organic. Verified
  against reference footage for `VFX_ComposeShockRing` — the bright green wisps
  there are an erosion rim, not strands of smoke.
- **And light the RIM, not the body.** A brightly lit smoke body is a cloud; the
  body must stay dim for the contour to read. Getting this backwards makes the
  effect look like fire.
- **Animate the threshold, not the field.** A climbing threshold sweeps the
  contour through a static field, so the filaments reshape continuously with
  nothing animating them, and the mass tears open on its own schedule.

### In a polar UV, u and v are not the same scale — noise amplitudes do not transfer
- **Symptom:** a ring/disc VFX meant to grow radial wisps renders them running
  the WRONG WAY — tangential dashes or comma marks lying along the ring — even
  though the strand mask is provably thin in u and long in v. Reducing the warp
  makes them straight radial spokes again; there is no amplitude in between that
  gives curved radial strands.
- **Cause:** on a ring, `u` spans the entire circumference (`2*PI*R`) while `v`
  spans only the band or canvas width (for `VFX_ComposeShockRing`,
  `SHOCK_CANVAS_MUL * SHOCK_CORE_RATIO * R = 0.66*R`). One unit of u is therefore
  ~9.5 units of v in WORLD metres. A domain warp written with comparable numeric
  amplitudes on both axes — `u + n*0.09`, `v + n*0.09`, which reads as balanced —
  displaces fragments nine times further tangentially than radially, dragging
  every strand sideways by several times its own length. Nothing in the code
  looks wrong: both numbers are small, and the strand mask really is anisotropic.
- **Rule:** in any polar parametrisation, name the ratio (`const float U_PER_V`)
  and express angular amplitudes in v units divided by it, so they can be read
  against the radial lengths in the same file. This applies to every warp, jitter
  or offset applied to the angular coordinate, not only to noise.
- **Corollary:** a strong warp on `v` is not the mirror of a warp on `u`. It moves
  fragments along the very axis a strand's root and tip are measured on, so it
  CHOPS strands rather than bending them. Keep the radial warp a light ruffle.
- **And:** fade the canvas on RAW `v`, never the warped one — the mesh has a hard
  boundary at v=0/v=1, and coverage the warp pushes past it is clipped by
  geometry into a straight chord across the smoke.

### An additive sprite cannot retain contrast over a bright destination
- **Symptom:** an orange/yellow emitter looks rich against black but its centre
  becomes pale or almost white over a bright sky, terrain, or area light.
- **Cause:** `VFX_BLEND_ADDITIVE` computes source + destination. It never
  replaces or darkens the already-bright destination, while HDR/bloom compresses
  the resulting high values further toward white. This is a blend-law limit, not
  a Vulkan sampler or lighting defect.
- **Rule:** author a shaped emissive effect as an unlit alpha **core** (to retain
  its element hue) plus a larger, lower-energy additive **halo** (to emit). Do
  not use one high-energy additive quad for both jobs. Submit the core through
  `VFXRender_BeginDraw(BODY, ALPHA, ...)` and the halo through
  `VFXRender_BeginDraw(EMISSION, ADDITIVE, ...)`; `bright_vfx_isolation_test.c` is the
  renderer-independent regression probe for this blend law.
- **Manager rule:** `main.c` must route `ParticleManager_DrawBody()` and
  `DrawTrailEntitiesBody()` through the shared BODY pass. Straight alpha keeps
  coloured coverage readable while EMISSION adds radiance into the same HDR
  scene. Decals likewise use
  `DecalSystem_DrawBody()`/`DrawEmission()` so additive cracks never contaminate
  the premultiplied body buffer.

### VFX feature code must not own framebuffer, blend and depth separately
- **Symptom:** particle, trail, ribbon, decal and one-off meshes look different
  despite sharing the same authored appearance; state can also leak into the
  next rlgl batch.
- **Cause:** each producer hand-wires some combination of ScreenDistort target,
  blend law, depth write and flush ordering.
- **Rule:** use `VFXRender_BeginPass` for frame-wide manager batches and
  `VFXRender_BeginDraw`/`VFXRender_BeginAppearance` for standalone geometry.
  Keep manager-internal material bucketing so unification does not create one
  state switch per particle or trail.

### An additive flare sheet can draw a dark fringe when reused as an alpha body
- **Symptom:** a glow is clean on black but gains a grey/black ring when given
  an alpha body for bright-background readability.
- **Cause:** additive blending hides dark RGB texels, while straight alpha
  composites those same texels into the destination. Bilinear filtering also
  pulls dark RGB from transparent border pixels into the visible shoulder.
- **Rule:** any sheet shared with `BLEND_ALPHA` must carry neutral white RGB in
  every texel, including transparent borders; shape only its alpha. Keep an
  authored additive-only flare in emission, or generate a straight-alpha-safe
  mask as `vc_ember_trail.inl` does. Never reuse an additive flare blindly.

### GPU particle blend state must not inherit the CPU particle pass
- **Symptom:** a GPU VFX appears additive in some frames/scenes but alpha-blended
  in others, especially when CPU particles are present too.
- **Cause:** CPU particle drawing changes blend mode per batch and restores alpha
  afterwards. An outer additive scope is not a stack; it cannot restore GPU
  state after that inner change.
- **Rule:** `ParticleManager_Draw` owns the GPU additive scope explicitly after
  CPU drawing. Never wrap the manager in a presumed blend mode at its call site.

### Custom texture binding must go through `SetShaderValueTexture`
- **Symptom:** `texture(u_myTex, ...)` reads back 0 in a shader no matter which slot you bind, for a custom multi-texture shader.
- **Cause:** manual `rlActiveTextureSlot()`/`rlEnableTexture()` binding silently doesn't reach a raylib `Shader`. Hit independently by `flow_map.c` and the soft-particle depth bind.
- **Rule:** bind custom textures with `SetShaderValueTexture()` and let raylib manage the unit; don't hand-roll `rlActiveTextureSlot`/`rlEnableTexture` for a raylib `Shader`.

### Depth-linearization near/far must match the real projection, not the clip-plane globals
- **Symptom:** every depth sample crushes to near-zero; soft-particle occlusion looks uniformly "no occlusion".
- **Cause:** `rlGetCullDistanceNear/Far()` reflects `rlSetClipPlanes`, but `MyBeginMode3D`'s `rlFrustum(...)` hardcodes a different near (10.0). Two unrelated globals; using the clip-plane one is wrong.
- **Rule:** linearize depth with the near/far the actual projection uses. There is no shared source of truth — if `MyBeginMode3D`'s near/far changes, update the `SOFT_PARTICLE_SCENE_NEAR/_FAR` constants in `core/screen_distort.c` too.

### Prefer a shader-side debug view over a CPU numeric readback
- **Symptom:** a CPU 3-point depth readback gives misleading numbers even though it's "numeric".
- **Cause:** the sampled world points don't correspond to the actual visible front-surface fragment at that pixel from an oblique camera.
- **Rule:** numeric beats screenshot-guessing, but a numeric check is only as good as whether it queries the *actual rendered fragment*. Prefer a shader-side debug view (real per-fragment value) over a CPU approximation. Avoid pre-clamped debug views — they hide narrow signals; flag near-zero explicitly.

### Meter-scale: a correct skill file can still look wrong via shared code
- **Symptom:** a fully-converted skill still renders oversized/displaced effects.
- **Cause:** the shared functions it calls (`CastSkill` offsets, `SpawnImpactEffect` presets, `ProcRay_*Config` thickness, `UpdateSkillManager` enemyRadius) had un-rescaled internals.
- **Rule:** when converting a skill, trace *into* every shared function it calls and check that function's own internals are meter-scaled — don't trust a normal-looking signature. Full checklist in `PROGRESS.md` (Item 34).

### Lightning zigzag needs precomputed geometric waypoints, not physics/noise
- **Symptom:** an electric bolt drawn via a physics/noise trail renders as a straight line or a smooth "silk ribbon" sag, never a sharp zigzag.
- **Cause:** `TRAIL_TYPE_PROJECTILE` homing steer damps deviation back to straight every frame; `TRAIL_TYPE_WISP`'s `ConstrainRibbonSegment` distance-solver low-pass-filters per-node jaggedness into a flowing curve. Both are built to stay smooth by design.
- **Rule:** the legacy generic-trail helpers may use a precomputed jagged polyline
  (perpendicular-offset kinks, no `forceField`) rather than physics. For a
  cinematic lightning discharge, use `LightningStroke_SpawnPath` instead: it
  keeps the entire curve in the dedicated continuous lightning field. Do not
  try to make a physics trail produce the kink.

### Moving lightning is one multi-point stroke, never a bolt canvas per segment
- **Symptom:** a curved electric trail has tiny noisy kinks, repeated seams, blue halo facets, or separates into individual bright segments.
- **Cause:** a camera-facing lightning canvas per history segment restarts its local field; a generic Trail material also inherits trail taper/history rules that are wrong for an ionised discharge. Overlapping canvases only hides the cut at some angles and exposes broad polygonal patches at others.
- **Rule:** use `LightningStroke_SpawnPath` / `LightningStroke_SetPath`. It copies a bounded polyline, maps one connected ribbon carrier to normalized arc length, then evaluates the proven two-point lightning shader over that single domain. The curve can bend, but the ion core, corona, field, phase, travel and endpoint treatment remain one stroke. A ground ricochet is still several discrete discharges: stop the prior hop at contact and spawn the next at that exact contact; never feed every hop into one history.

### Check `IsKeyPressed` collisions before binding a test key
- **Symptom:** a debug toggle also cycles the map; effect looks position-dependent when it isn't.
- **Cause:** `KEY_K` is already globally bound in `main.c` (cycle maps); raylib gives no key exclusive ownership, so both handlers fire.
- **Rule:** grep `IsKeyPressed(KEY_` across `main.c`/`sandbox/*.c` before binding any new key in a harness.

---

## Tuning_RegisterFloat before Tuning_Init silently keeps the default

**Symptom.** A float registered with `Tuning_RegisterFloat` ignores the value in
`tuning.cfg` on a fresh run. The feature it drives looks dead. Editing and saving
`tuning.cfg` while the game runs makes it spring to life — which reads like a
hot-reload quirk and sends you looking in the wrong place entirely.

**Cause.** `Tuning_RegisterFloat` (`core/tuning.c:64`) only reads the config file
`if (s_configPath[0] != '\0')` — and that path is set by `Tuning_Init`. `main.c`
calls the subsystem inits (e.g. `InitParticleSystem`, :1017) well BEFORE
`Tuning_Init` (:1063), so anything registering from its own init registers before
the path exists, silently keeps `defaultValue`, and only picks the real value up
on the next mtime change.

**Rule.** Do not register tunables from a subsystem's `Init`. Register lazily on
first use (a `static bool` one-shot in the update/draw path), by which time
`Tuning_Init` has certainly run. If a default of 0 means "feature off", this bug
is invisible rather than merely wrong — see `ParticleLighting_Begin` in
`core/particle_system.c` for the shape to copy.

---

## A shader with `#include` MUST be loaded via `ResourceManager_LoadShader`

**Symptom.** A shader that compiled fine suddenly fails the moment a shared block
is `#include`d into it — or, worse, silently renders wrong because the driver
tolerated the line.

**Cause.** GLSL has no `#include`. The directive works in this project only
because `core/shader_preprocessor.c` resolves it, and that runs **only** inside
`ResourceManager_LoadShader`. raylib's plain `LoadShader` hands the file to the
driver verbatim. Hit in `maps/toolkit/map_props_ground.inl`, which used raw
`LoadShader` and broke as soon as `ground_splat.fs` gained a shared include.

**Rule.** Any `.fs`/`.vs` containing `#include` must be loaded with
`ResourceManager_LoadShader`. Adding an include to an existing shader means
checking its load site too — the two live in different files and nothing links
them. Audit with:

```bash
grep -rln '#include' --include=*.fs --include=*.vs . | while read s; do
  grep -rn "LoadShader" --include=*.c --include=*.inl . | grep -v ResourceManager | grep "$(basename $s)"
done
```

Corollary: `ResourceManager_LoadShader` caches by path, so never call
`UnloadShader` on the result.

---

## Every shared `.glsl` must end with a trailing newline (15/10/2026)

**Symptom.** rlvk fails with `'#' : preprocessor directive cannot be preceded
by another token` at a flattened line that is a clean `#ifndef` in its own
file — the reported line matches no defect anywhere. Here it killed
`trail_deform.fs`, and the dead program made every `u_uvField` lookup return
-1, collapsing mode 2's three strand bundles onto one centre (the log's
`u_uvField loc -1` line was the cascade, not the bug).

**Cause.** `ProcessIncludes` splices includes by bare text with no
line-boundary guarantee. `core/shaders/common/lighting.glsl` ended in `}`
with no `\n`, so the next expansion fused onto it: `} #ifndef ...`.

**Rule.** (1) Shared `.glsl` files end with `\n`. Audit:
`for f in $(git ls-files '*.glsl'); do tail -c1 "$f" | grep -q $'\n' || echo "$f"; done`.
(2) The preprocessor now appends the missing `\n` itself, so a future
un-terminated include is harmless instead of a fused line — but keep (1), the
guard is backstop, not licence.

---

## std140: a `vec3` or `float` ARRAY uniform uploads garbage under rlvk

**Symptom.** A shader's scalar uniforms arrive correctly but an ARRAY uniform is
zero or nonsense. Nothing errors. The feature driven by the array silently does
nothing, and every other diagnostic (the value is computed, the location is
valid, `SetShaderValueV` is called) reports healthy.

**Cause.** rlvk is a real Vulkan backend and packs uniforms into **std140**
blocks. In std140 every array element is padded to a 16-byte boundary — so
`vec3 arr[4]` has a stride of 16 bytes, not 12, and `float arr[4]` a stride of
16, not 4. `SetShaderValueV(shader, loc, data, SHADER_UNIFORM_VEC3, 4)` uploads
12 bytes per element, tightly packed. Element 0 happens to land correctly;
everything after it is read from the wrong offset.

**CORRECTION (23/07/2026) — this entry's original diagnosis was wrong.** It
claimed E2's `u_vfxLightPos[4]` (vec3) and `u_vfxLightRadius[4]` (float) "arrived
corrupt". They did not. `rlSetUniform` in `third_party/vulkan/rlvk/rlvk_shader.inl`
already strides array writes by 16 bytes, so a `vec3[]` upload is handled
correctly; a headless probe that compiled the real shaders and read the UBO
staging back confirmed every element landed at the right offset, before and after
the vec4 rewrite. The lights were dark for a completely different reason — see
"A positional effect lights nothing" below. The vec3→vec4 rewrite was therefore a
change that fixed nothing, and it cost a session because it was believed to have.

The rule below still stands on its own merits (it is correct under desktop GL and
any other std140 consumer, and it removes a class of trap), but do **not** cite
this entry as evidence that an array uniform is your problem: measure the staging
bytes first. The probe that does it is ~120 lines against `rlLoadShaderProgram` +
`rlGetLocationUniform` + `RLVK.shaderSlots[id].fsStage`, and it runs in ~2 s.

**Rule.** Never declare a `vec3[]` or `float[]` uniform array. Use `vec4[]` and
pack the spare component (radius into `.w`, a flag into `.a`). Correct under
std140 and under desktop GL alike, and it removes the trap rather than
documenting around it. A `mat4[]` is already 16-byte aligned and is safe.

**How it was found** (the method matters more than the fact): a debug mode in the
shared GLSL that painted each suspect quantity — world position, then
attenuation, then the count alone, then the array element alone. Position was
correct and the count was correct while the array was not, which localised the
fault in one run after several rounds of guessing had not.

---

## A positional effect lights nothing: `matModel` is model×view, so `fragPosition` is VIEW space

**Symptom.** A point light (or any radial falloff / distance fade) has no effect
whatsoever — not faint, *nothing* — on every lit surface simultaneously:
character, ground, path. The sun and ambient on those same shaders look right.
Every check passes: the pool has lights, all three shaders compile and reflect
every `u_vfxLight*` uniform, the uploaded bytes reach the UBO staging at the
correct std140 offsets, and the debug wire sphere lands exactly on the effect.

**Cause.** raylib's `DrawMesh` builds the matrix it uploads as

```c
matModel = modelTransform * rlGetMatrixTransform();
```

and inside a 3D pass `rlGetMatrixTransform()` returns **the view matrix**, not
identity: `rlPushMatrix()` in `RL_MODELVIEW` mode sets rlgl's `transformRequired`
and redirects the current matrix to `RLGL.State.transform`, so `MyBeginMode3D`'s
`rlLoadIdentity()` + `rlMultMatrixf(matView)` write the view there. Measured, not
inferred: `rlGetMatrixTransform()`'s translation row came back bit-identical to
`MatrixLookAt(camera.position, camera.target, camera.up)`'s.

Consequence: every shader in this project that writes

```glsl
fragPosition = vec3(matModel * vec4(vertexPosition, 1.0));   // labelled "world space"
```

is producing a **view-space** position. The VFX lights were uploaded in world
space, so `length(lightPos - fragPos)` measured roughly the camera distance
(40+ m) instead of the true ~1 m, `clamp(1 - d/radius)` pinned to 0, and nothing
was ever lit — at any quality tier, on any surface, with no error anywhere.
Directional lighting never noticed because it uses no position at all.

**Rule.** `matModel` is not a model matrix here. Put the light and the fragment
in the **same** space and name that space in a comment. Two working precedents:

- `core/vfx_light.c` — `VFXLight_ShaderSpaceMatrix()` transforms light positions
  by `rlGetMatrixTransform()` before upload, meeting the surfaces in view space.
  The view matrix is rigid, so the radius (a length) needs no conversion.
- `maps/toolkit/ground_shadow.c` — folds `MatrixInvert(rlGetMatrixTransform())`
  into its light-VP matrix, going the other way, back to world.

Anything reading that matrix must run **inside** the 3D pass. `VFXLight_BindAll`
was originally called from the update block, where the matrix is identity and the
conversion is a silent no-op; it is now called immediately after `MyBeginMode3D`,
and `VFXLight_ShaderSpaceMatrix` logs a warning if it ever sees identity again.
`core/tests/vfx_light_space_test.c` asserts the call ordering in `main.c` so the
move cannot be quietly undone.

**The decoy — this is the expensive part.** Debug mode 1 painted
`fract(fragPosition)` and produced a clean 1 m colour grid, which was written
down as proof that `fragPosition` was genuine world space. It proves no such
thing: `fract()` of a *translated* position is an identical grid. The one debug
view aimed at the actual fault reported success, and two sessions were then spent
looking everywhere else — at std140 padding, at rlvk's uniform delivery, at
whether Vulkan supported dynamic lights at all.

A debug view that renders the wrong quantity is worse than no debug view
(`core/CLAUDE.md` §6). `fract(pos)` can only show the *gradient*; it is blind to
the *origin*, and the origin was the bug. What settled it in one run was mode 7:
paint `length(lightPos - fragPos)` directly. It has no dark spot anywhere, so the
two positions were nowhere near each other — a fact no amount of staring at an
unlit floor would have produced.

**Method that worked, for next time.** Order the debug modes so each isolates one
link, and always include a mode that *cannot* be faked:
`5` a flat constant (proves the block's return reaches the output at all),
`3` the count alone, `4` the array element alone, `6` the packed `.w` alone,
`7` the distance (the only one sensitive to the origin). Modes 3/4/5/6 all passed
while 0/2/7 failed, which localised the fault to "the two positions disagree" —
the only thing those two groups differ by.

**Also worth knowing (cost ~4 rounds):** the first screenshots were taken in a
scene where the caster stood off the island plateau, so the "ground" filling the
frame was the *cloud sea*, and a hard-coded green in `ground_splat.fs` appeared
only as a sliver in one corner. Before concluding "this shader has no effect on
screen", make the shader output a flat unmistakable colour and confirm you can
see *where* it is drawing at all.

## Ribbon strips could be silently back-face culled (27/07/2026)

**Symptom.** `VFX_ComposeRuneCircle` drew nothing at all. Its geometry logged as
correct — 97 points, unit-length side vectors, alpha 242, sensible world
positions — and a control shape drawn from the same function at the same spot
appeared normally. Swapping the ribbon's mode to `RIBBON_CAMERA_FACING` made it
appear; `RIBBON_FIXED_NORMAL` stayed invisible.

**Cause.** `DrawRibbonStripEx` called `rlDisableBackfaceCulling()` immediately
before `rlBegin`, with no batch flush. A raster-state change that is not flushed
on both sides does not apply to what is submitted next (ENGINE_LANDMINES §1), so
the disable never took effect for the strip's own quads. A camera-facing strip
always presents its front face and looked fine; a strip lying on a fixed plane
presents its back face from half the viewing angles and was culled entirely.

**Rule.** Flush (`rlDrawRenderBatchActive()`) around EVERY raster/depth state
change, not just depth-mask ones — culling counts. Fixed in
`core/ribbon_strip.c`, so every ribbon consumer inherits it.

**And the diagnostic lesson:** "geometry is correct" and "geometry is visible"
are different claims. The log proved the first and said nothing about the second;
what separated them in one run was drawing a control shape (a plain polygon) from
the same code at the same place — it isolated the state from the maths.

## rlDrawRenderBatchActive() resets the bound texture (27/07/2026)

**Symptom.** A cluster of soft round sprites rendered as a hard bright SQUARE —
but only from the second sprite onward; the first was correct.

**Cause.** The loop flushed the batch between sprites (needed, to change a
per-sprite uniform), and `rlDrawRenderBatchActive()` restores rlgl's default 1x1
WHITE texture as the current binding. Every quad after the flush therefore
sampled solid white: alpha 1 across the whole quad, hence the square.

**Rule.** `rlSetTexture(id)` must be re-issued AFTER every batch flush, not once
before the loop. This pairs with the flush rule (ENGINE_LANDMINES §1) — flushing
is mandatory around state changes, and flushing itself changes state.

## A shader with no consumer has never been compiled (27/07/2026)

`core/shaders/dissolve.fs` sat in the tree unused. Its first consumer (E5.4)
found it failing to compile — `'colDiffuse' : undeclared identifier` — and a
failed compile falls back to the DEFAULT shader silently, so the effect drew as
an ordinary quad with no erosion and nothing in the frame said why.

**Rule.** Treat any never-instantiated shader as unverified code, and read the
compile log the first time it is instantiated. Two smaller traps in the same
file: uniform initialisers (`uniform float edgeWidth = 0.04;`) are ignored with
a warning under this backend, so a caller that forgets to set one gets 0, not
the written default.

## A masked ribbon: which side of the strip is u = 0 (28/07/2026)

**Symptom.** An asymmetric mask on a `DrawRibbonStripEx` band comes out mirrored
— the hot edge on the wrong side of the path. It does not look like a bug on
screen; it looks like the effect is "a bit soft", which is the kind of wrongness
that survives a screenshot review indefinitely.

**Cause.** `ribbon_strip.c` emits u = 0 at `center + side*halfWidth` and u = 1 at
`center - side*halfWidth`, with `side = normalize(cross(tangent, primaryNormal))`.
Nothing about the caller's own geometry decides it. The path is the strip's
CENTRE (u = 0.5), not one of its edges — the band extends `halfWidth` to BOTH
sides of it.

**Rule.** Before authoring an asymmetric mask, work out which world direction
`cross(tangent, normal)` actually points for your path and write the derivation
down. For an arc built as `p(a) = origin + axU cos a + axV sin a` with
`axV = cross(n, axU)`, the basis is right-handed (`axU x axV = n`), so
`tangent x n` is the radial OUTWARD direction — i.e. u = 0 is the outer edge.
Worked example and a headless assertion on it: `VFX_ComposeSweepSlash`
(`core/composition/common/vc_sweep_slash.inl`, `core/tests/sweep_slash_test.c`).

## `stretchStrength` is not a 0..1 fraction (28/07/2026)

**Symptom.** Fast particles meant to read as streaks/sparks draw as ROUND DOTS,
and bloom then inflates each one into a bead. Nothing logs anything wrong.

**Cause.** `stretchFactor = 1 + speed * stretchStrength`
(`core/particle_system.c:1003`). At 4 m/s a "reasonable-looking" 0.10 gives
1.4x — visually identical to no stretch. The only prior user in the tree
(`vc_particle_upgrades_test.inl`) sets 0.04, which is where the wrong intuition
comes from: that value is for a much faster population.

**Rule.** Pick the value from the FACTOR you want at the speed you actually
spawn at: `strength = (factor - 1) / speed`. For a 4 m/s spark wanting a 5x
streak, that is 1.0, not 0.1. Also set `stretchMinSpeed` below the slowest
speed in the population, or the slow tail silently opts out of stretching.

## A spark streak is not automatically a ribbon (20/09/2026)

**Symptom.** A radial spark burst draws long, hair-thin orange wires with tiny
bright dots at their tips. Increasing trail brightness makes the wires more
obvious without making the particles read as hot fragments.

**Cause.** The source Niagara material `M_Sparks` builds a masked analytic
capsule (`Sprite_Capsule` + `MF_MotionStretchSpark`) on a velocity-facing sprite.
Recreating that silhouette with particle trail history changes the primitive:
the whole travelled path becomes persistent ribbon geometry.

A second failure can survive that correction: a broad capsule mask combined
with a strength that sends every particle into the renderer's 3.5x stretch cap,
plus a nearly full-width high-energy additive duplicate, reads as one thick
white lozenge. It loses both speed variation and the narrow hot filament.

**Rule.** Inspect the source material graph before mapping a visual streak to a
Core primitive. For `M_Sparks`, use one `ParticleSystem_SparkCapsuleSprite()`
with velocity facing and `stretchStrength`; keep `trailLength = 0`. Its texture
must own the soft alpha, orange rim, and white core; HDR intensity lets bloom
blur that single silhouette into the visible glow. A second sprite layer turns
the core and rim into exposed concentric borders. Add a ribbon only when the
reference owns a continuous path, not merely an elongated particle silhouette.

## Thickness is a ratio against the thing's OWN length (28/07/2026)

**Symptom.** A new VFX is not broken and not ugly, but reads as the wrong
object: a slash reads as a crescent moon, a swarm's wisps read as shark fins, a
stream reads as a leaf. Tuning colours and brightness never fixes it.

**Cause.** The width was keyed to a parameter that is not the element's own
length. Three cases in one session:
- `SweepSlash`: half-width from the arc's RADIUS, so the aspect ratio moved with
  `arcRad` — 1:10 at a 2.2 rad swing, ~1:3 at a 0.6 rad flick. Right at exactly
  one sweep angle, and nothing said which.
- `SpiritSwarm`: width from the swarm's `spread` while length came from the tail
  fraction. Unrelated quantities; they happened to land at 2.4:1.
- `SpiritStream`: radius from the caller while length came from the path
  segment.

**Rule.** Derive thickness from the length of the SAME thing —
`halfWidth = ownLength * k` — and pick `k` from a target aspect ratio. Working
values from this session: a blade trail ~**1:20** against the arc it travelled;
a comet/wisp ~**1:14**; an energy stream ~**1:10**. Then assert the ratio AND
its invariance in a headless test — the invariance is the assertion that matters,
because the ratio alone passes on the broken formula too, at one parameter value.

**Related:** both ends of a moving element come to a POINT. "Zero at the
endpoint" is not the same property as "comes to a point": `sqrt(s)` is zero at
s=0 and still reaches half width by s=0.25, which draws a blunt club. A lens
(`pow(sin(PI*s), 0.85)`) is the shape; assert symmetry, not the endpoints. A
strip that starts at full width has a flat cap, and a flat cap on a short strip
is the flat base of a triangle.

## The blend law, violated: mist that renders BLACK (28/07/2026)

**Symptom.** A coloured mist/smoke population comes out near-black, on top of a
dark scene. Changing its colour barely helps.

**Cause.** It was `BLEND_ALPHA` with `render.unlit = 0`, i.e. it went through the
lighting multiply — and a night arena has almost no light to multiply by. Both
water skills had this.

**Rule.** `core/particle_system.h` states it: if it would BLOCK light, draw
`BLEND_ALPHA` and light it; if it EMITS light, draw `BLEND_ADDITIVE` and leave it
unlit. Additive output can never be darker than its background, which is exactly
why "energy mist" must be additive. Glowing smoke is TWO draws — an alpha body
plus an additive glow — never one alpha draw turned bright.

**Corollary:** `VFX_ComposeSmokePuff` is *deliberately* dark (its own header says
so) and depends on the lighting pass for brightness. Adding it to an unlit scene
as a "glow" makes a black smudge.

## A sequence called from Draw restarts every frame (28/07/2026)

**Symptom.** After an impact the game appears to enter slow motion for as long as
the effect lasts; lights stack far brighter than authored.

**Cause.** `VFX_ComposeImpactPackage` plays a `VFX_Sequence`. It was called from
a skill's *draw* path, so it re-fired 60 times a second — including its hitstop
beat, which is a time-scale effect.

**Rule.** Know which side of the line a composition sits on before wiring it:
**one-shot** (spawns a population or plays a sequence — call it once, from a
state transition in Update) versus **continuous/immediate-mode** (emits geometry
for the current frame and keeps no state — call it every frame from Draw).
Getting it backwards fails in both directions: a one-shot in Draw stacks, and a
continuous one called once draws a single frame and looks like nothing happened —
which is precisely what made the bench's ICE CRYSTAL entry appear dead when
`sync_vfx_test.py` auto-classified it as one-shot.

**Also:** `VFX_ComposeImpactPackage`'s severity is gated — `>= 0.45` fires
hitstop, `>= 0.35` fires screen distortion. A substitution for a purely visual
burst must stay under 0.45 or every hit in the game develops a stutter.

## Density belongs to the world, not to the array (28/07/2026)

**Symptom.** A row of effects along a path looks right at one range and wrong at
another — separated clumps up close, gaps far away, or the reverse.

**Cause.** Spacing was computed by stepping the path's POINT INDEX. The path had
a fixed point count regardless of length, so the metres between elements changed
with the target distance.

**Rule.** Space things by metres: `count = pathLength / spacingMetres`, clamped.
The array that describes a path is an implementation detail of the path, not a
unit of distance. (Same family as the thickness rule above: derive from the world
quantity, not from whatever number is nearby.)

## An `.inl` is not code until something includes it (28/07/2026)

**Symptom.** A restored/added `.inl` compiles cleanly — and the build fails at
LINK with an undefined symbol for the function it defines.

**Cause.** `core/composition/` is a unit build: `visual_composer.c` includes the
`.inl` files. A file present in the tree but absent from that include list is
compiled into nothing.

**Rule.** Adding or restoring an `.inl` means adding its `#include` in the same
edit. The compiler cannot warn about this, and the link error names the symbol,
not the missing include.

## Inspecting a greyscale sheet: the viewer composites alpha over white (28/07/2026)

**Symptom.** A generated mask looks blown out and nearly white when opened, while
its histogram says it is mostly dark.

**Cause.** The image is RGBA with low alpha; the viewer composites it over a
white background.

**Rule.** To judge a mask, dump RGB with alpha forced to 255 and look at that —
or trust the numbers (mean, percentile coverage) over the picture. Retuning a
sheet against a viewer artifact wastes a full round.

## The bench's play window is 5 seconds, and a bench that cycles state inside it invents symptoms (29/07/2026)

**Symptom.** The owner reported a swept trail "splitting into several strands"
now and then. Nothing in the composition can do that: the two non-FILAMENT
styles spawn exactly one strand, and the arithmetic was green on 57 assertions.

**Cause.** The BENCH, not the effect. `sandbox/vfx_test.c` stops a NEWFX play at
`s_meshTime > 5.0f` (VFXTest_Update). The H1 entry cycled its style on a 4 s
timer inside that window, so a play went BLADE (0-4 s) → RIBBON (4-5 s) → frozen,
and FILAMENT was unreachable. At the switch it called `VFX_KillSweptTrail` and
immediately created the next style — and Kill deliberately does not cut the strip
out of existence, it stops the feed and lets the strip drain. So for ~0.85 s a
fading BLADE and a growing RIBBON were on screen at once: two strands, from a
one-strand effect, once per play.

**Rule.** A bench entry's own timers must fit inside the 5 s play window, and
**state that advances per PLAY belongs on the re-trigger, not on a timer** — the
H1 entry now advances one style per trigger and TraceLogs its name. More
generally: before debugging an effect against what the bench shows, check that
the bench is showing one instance of it. A killed-but-fading effect overlapping
its replacement is the cheapest way to manufacture a symptom the effect does not
have, and the overlap is CORRECT behaviour for the API (a combo's second swing
should start while the first is still fading).

**Corollary — the other way one trail reads as several.** A `TRAIL_TYPE_FOLLOWER`
draws TWO concentric strips, and the inner white core's alpha ignores the alpha
curve entirely (`trail_system.c:961`). Additive plus bloom, that core can read as
a separate bright thread inside the band. `swept_core = 0` in tuning.cfg turns it
off, so the question is answered by looking rather than by rebuilding.

## One axis, two consumers: one needs the SIGN, the other needs CONTINUITY (29/07/2026)

**Symptom.** A FILAMENT swept trail's four strands knotted together near the
head, crossing each other, instead of running parallel as a bundle. Only at some
camera angles and only sometimes — i.e. the shape of report that gets dismissed
as "looks a bit messy".

**Cause.** One vector was serving two purposes. The swing-plane normal
`cross(chord1, chord2)` is used (a) as the ribbon's `fixedNormal`, where its SIGN
is load-bearing because it decides which side of the strip u = 0 lands on, and
(b) as the axis the filament strands are offset along. At an inflection the
curvature genuinely reverses, so the normal flips — correct for (a), and for (b)
it teleports every strand's newest node from +offset to -offset in a single
frame, which is a knot.

**Rule.** When one derived vector feeds two consumers, ask whether each wants the
raw quantity or a *stabilised* one, and keep both. Here: `normal` stays raw for
the ribbon, `lateralAxis` is the same vector flipped to keep `dot(prev, cur) > 0`
and is what the offsets use. Cheap, and the two can never fight again.

**And the second thing that capture showed:** the spread table was
`{-1.0, -0.28, 0.34, 1.0}` — near-uniform gaps, which draws a COMB (four parallel
wires), not a bundle of threads. Regularity is what the eye picks up; no colour or
width change fixes it. The headless test now asserts `minGap/maxGap < 0.85`,
which is what caught the first "irregular" table being 0.861.

## A trail assumes the gap between two samples was SWEPT (29/07/2026)

**Symptom.** A long, perfectly straight, hairline streak crossing the whole
frame, unrelated to the curve the effect was drawing — and "at some spawn
positions it comes out as two strands, at others it doesn't".

**Cause.** `VFX_ComposeSweptTrail` lays nodes along the gap between the previous
frame's tip and this frame's, interpolating sub-frame steps in between. That is
correct for motion and wrong for a **teleport**: dragging the bench's spawn point
(or an agent respawning, or a blink) moves the transform metres in one frame, and
the trail dutifully draws a straight band BRIDGING two places the weapon never
was. The second "strand" is that bridge lying next to the real curve.

**Rule.** Any effect that reconstructs a path from per-frame samples needs a
teleport discriminator, and it cannot be a fixed distance: a real swing covers
0.4 m per frame at 60 fps and 2.5 m during a 100 ms hitch. Scale it with dt and
put a floor under it — `moved > max(45 m/s * dt, 0.75 m)` — then CUT the history
rather than bridging it (a fading bridge is still a bridge). Asserted from both
sides in `core/tests/swept_trail_test.c`: every plausible swing at 30/60/144 fps
and through a hitch must pass, and a 1 m single-frame jump must be caught.

## A mask is authored for a physical WIDTH, and reusing it narrower re-scales every frequency in it (29/07/2026)

**Symptom.** The BLADE swept trail rendered as a DOTTED line — a row of dashes
following the right path — while the same code's RIBBON and FILAMENT strips next
to it were solid.

**Cause.** It borrowed `VFX_ComposeSweepSlash`'s sheet, which H1 was written to
reuse. That sheet carries cross-blade striations at `sin(u*PI*23)` — 11.5 cycles
ACROSS the band — and it was authored for the slash's band, `arcLen*0.044` ≈
0.38 m. A trail band at 1:20 against a 1.2 m tail is 0.06 m: the same texture,
six times narrower on screen, so every frequency in it is six times higher.
`LoadTextureFromImage` produces exactly ONE mip level, so there is nothing to
filter it down with — each pixel samples whichever phase it lands on, and the
strip breaks into dashes.

**Rule.** "Reuse before invent" still holds, but a mask's frequencies are only
valid at the width it was authored for. Before reusing a sheet, compare the two
consumers' widths **in metres**; if they differ by more than ~2x, author a second
sheet at the new width instead of scaling the old one. Keep the SHAPE (hot edge,
smear inward, one slow swell) and drop everything the narrower band cannot
resolve — and widen the rim in proportion, or the edge itself aliases (sigma 0.05
→ 0.16 here). `core/tests/swept_trail_test.c` asserts it by counting direction
changes in the profile: one peak passes, the slash sheet's 12 do not.

**Family:** this is the size half of VFX_PLAN §H6's rule, whose axis half already
says "a sheet authored for a flat beam produces rings when wrapped on a tube".
Both are the same mistake — a sheet carries assumptions its pixels do not state.

## A strip thinner than a pixel renders as DASHES — and the symptom is zoom-dependence (29/07/2026)

**Symptom.** The BLADE swept trail came out dotted. Replacing its mask (see the
entry above) changed nothing. The owner's decisive observation: **it depends on
ZOOM** — solid close in, broken far out, and the TAIL dashed at every zoom.

**Cause.** Geometry, not texture. A strip under ~1 px wide is rasterised where
its centre happens to land inside a pixel and dropped where it does not, which
draws a row of dashes. Two independent instances of it here:
1. Distance. A 6 cm band (1:20 against a 1.2 m tail) is many pixels at 6 m and
   sub-pixel at 90 m — hence the zoom dependence, which is the tell that
   separates this from any texture problem.
2. The tail, at every distance, because the width envelope takes it to ZERO. The
   BLADE alpha curve had 0.48 where the width curve had 0.36: the tail was
   *brighter than it was wide*, so it disintegrated instead of fading.

**Rule, two parts.**
- **Floor the width in SCREEN space and pay for it in alpha.** `minHalf =
  (minPx/2) / pixelsPerMetre`, `alpha *= halfW/minHalf`. The floor alone is worse
  than the dashes — a distant trail becomes a fat opaque worm; conserving
  width x alpha makes it fade instead. `pixelsPerMetre = screenH / (2 d
  tan(fovy/2))`, and `camera` is available via `core/camera_context.h`.
- **A taper's alpha must fall at least as fast as its width.** Anywhere a strip
  narrows to nothing, brightness must lead the narrowing, or the last stretch is
  sub-pixel while still visible. Assert `alpha(s) <= width(s)` over the taper.

**And the layer that fails FIRST is the brightest one:** `TRAIL_TYPE_FOLLOWER`'s
inner core is 0.267x the outer half-width and drawn at full white, so it goes
sub-pixel roughly four times sooner than the band around it. It is gated off
below 5 px of band width — a distance LOD, clamping down only.

**Diagnostic worth reusing:** *ask whether the artefact tracks zoom.* Texture
frequency artefacts change with distance too, but they do not vanish when the
geometry is a handful of pixels wide — sub-pixel geometry does exactly that, and
one sentence from the owner ("zoom cận thì ít đứt") separated the two after a
whole round had been spent on the wrong one.

## A mask decides how wide an effect LOOKS, independently of how wide it IS (29/07/2026)

**Symptom.** One swept-trail style (BLADE) rendered as dashes; the other two,
drawn by the same code on the same paths, were solid. The owner's two decisive
observations: it tracked ZOOM, and it tracked CURVATURE — straight stretches
solid, bends dotted. Two rounds were spent on the wrong causes first (the mask's
frequency content, then a screen-space width floor).

**Cause.** The BLADE sheet put **66% of its alpha in the outer 20% of the band**
and only 9% at the centre (measured, `OuterEnergyFraction` in
`core/tests/swept_trail_test.c`). So a 3-pixel-wide strip displayed a
0.6-pixel-wide bright line, and a sub-pixel line rasterises where its centre
lands inside a pixel and drops where it does not. The geometry was never the
problem: the *feature inside* the geometry was.

**The fact that falsifies every other theory:** FILAMENT has the THINNEST
geometry of the three (1:40 vs the blade's 1:20) and never dashed — because it
uses the centre-weighted global trail sheet (10% in the outer 20%, peak at
u = 0.5). Its visible feature IS its geometry. Any "the strip is sub-pixel"
explanation predicts the opposite ordering, which is how the real cause was
finally cornered.

**Rule.** When authoring a mask for a strip, measure what fraction of its alpha
lies in what fraction of its width, and keep the bright feature a comparable size
to the band. An edge-weighted profile is right for a wide band seen close (the
slash) and is a dashed line on a thin one. Assert it: `OuterEnergyFraction < 0.4`
plus a real value at mid-band.

**And the process lesson, which cost more than the bug.** Each candidate cause
could only be tested by a rebuild, so each round tested exactly one guess. The
fix was to ship the DISCRIMINATORS as tunables — `swept_blade_flat` (swap in the
centre-weighted sheet) and `swept_camfacing` (drop the fixed normal) — so the
next observation settles the question whichever way it falls. When an artefact
survives one confident fix, stop fixing and start instrumenting
(core/CLAUDE.md §5, §6).

## A bench that passes NULL cannot show the one thing the effect exists for (29/07/2026)

**Symptom.** `VFX_ComposeGroundWave` was reported as conforming to the flat parts
of a heightmap map and floating on the slopes — i.e. failing at the single
requirement H2 was written to meet.

**Cause.** Not the composition. The BENCH entry passed `heightFn = NULL`, with a
comment reasoning that "the sandbox floor is flat". NULL means "flat at
center.y", which coincides with the ground exactly where the ground is level and
diverges everywhere else. The effect was never given a terrain sampler, so it
could not conform, and the bench could not have shown it either way.

**Rule, two parts.**
- **A bench entry must exercise the FEATURE, not just the code path.** When an
  effect's reason for existing is a callback, an argument or a mode, the bench
  must pass the real one. A default-argument bench proves the function runs; it
  proves nothing about what it was built for.
- **Ship the obvious adapter with the API.** Every caller of a
  `GroundHeightSampleFn` wants the active map's height, so
  `VFX_GroundHeightFromMap` (over `MapManager_GetGroundHeightAt`) now sits beside
  the composition. An API whose correct use requires each caller to write the
  same five-line shim will be called with NULL.

## A "low-frequency query" called per vertex: 455 raycasts a frame (29/07/2026)

**Symptom.** The grass map ran at **13 fps** while a ground wave was on screen.
The controlled comparison was already in hand: the only change between the fast
run and the slow one was `heightFn` going from NULL to a real sampler.

**Cause.** `MapProp_SampleGroundHeight` is a **ray-triangle test against the
terrain mesh**, and its own header says exactly what it is for: *"slightly more
expensive per call (real ray-triangle test over the mesh) but this is a
low-frequency query (VFX placement, not per-frame-per-particle)"*. The ground
wave sampled it once per vertex — 65 slices x 7 radials = **455 raycasts every
frame**. The map layer was not slow; the caller ignored a contract written in the
line above the function it called.

**Rule.**
- **Read the cost note on any callback before putting it in a per-vertex loop.**
  A `GroundHeightSampleFn` is not a cheap array lookup, and nothing in the type
  says so — the header does.
- **Sample the world at the world's own scale, not the mesh's.** The ground under
  a 5 m ring is described perfectly well by 24 samples; the 455 were describing
  the tessellation, not the terrain. Interpolating between them is EXACT for a
  planar slope, which is what a narrow band sits on.
- **Make the budget independent of the quality tier.** A raycast count derived
  from the slice count grows on exactly the machines the tier gate is protecting.
  Asserted in `core/tests/ground_wave_test.c`.
- Same family as "Density belongs to the world, not to the array" — one is about
  how many things to draw, this is about how often to ask the world a question.

## The halo must not carry the body's texture — again (29/07/2026)

**Symptom.** A swept ribbon's edge came out as a regular SAWTOOTH, long thin
spikes reaching out from an otherwise smooth band. The owner read it as the trail
"cutting itself" into segments. The centre line stayed clean, which is what says
it is the TEXTURE and not the geometry.

**Cause.** All three layers shared one sheet. The fibres inside it wander across
`u` as they travel down `v` — the whole point of them — and near the band's edge
that wander modulates the alpha of the silhouette itself. On the body layer it is
invisible; on the GLOW layer, which is 2.6x wider, the same wander is thrown 2.6x
further out and becomes spikes.

**Rule.** A halo exists to put light BEHIND a shape, not to be a second
silhouette: give it its own sheet with none of the body's structure. Damp interior
detail by the band profile SQUARED so it lives in the middle and is gone before
the edge.

**And the point that costs more than the bug:** this exact lesson was already
written, by this project, in `core/composition/common/vc_sweep_slash.inl` — "WHY
THE HALO MUST NOT CARRY THE RIM" — and repeated here anyway, because it was
recorded as a fact about the slash rather than as a rule about halos. A landmine
filed under one effect's name will be re-stepped-on by the next effect.

## Three additive copies of one pattern sum to something FLAT (29/07/2026)

**Symptom.** A ribbon's flow texture would not visibly move at ANY scroll speed —
1.3, 2.1, 3.6 tiles/sec all read as "the energy just sits there". Five rounds
went on the speed number.

**Cause.** The speed was never the problem. All three layers of the trail drew the
SAME quasi-periodic fibre sheet at three different phases, additively. Averaging
shifted copies of a pattern is how you REMOVE the pattern: the interior structure
cancelled itself into a smooth glow, and a smooth glow cannot be seen to move
however fast it scrolls.

**Rule.** In a multi-pass additive effect, the structure belongs to exactly ONE
layer. The others are lit SHAPES — a halo puts light behind, a core puts a hot
line through the middle — and giving them the body's texture both flattens the
pattern and, on the wider layers, throws its edge artefacts outward (see "The halo
must not carry the body's texture").

**Diagnostic worth reusing:** when a parameter has been swept across an order of
magnitude and nothing on screen changes, the parameter is not connected to the
symptom. Stop tuning and ask what could be cancelling the whole quantity.

## A distance constraint cannot stop node ORDER from reversing (29/07/2026)

**Symptom.** A simulated ribbon developed a fold the owner reported four times as
"it twists itself" — one place along the strip where the band pinched to a wedge
and the shading flipped. Four rounds went on the strip's side vector, its
tangent, and its plane. None of them was the cause.

**Cause.** Arithmetic settled it in one line. The bench swings a 3 m arm at
2.4 rad/s, so the tip runs at 7.2 m/s; the history is sampled at 60 Hz, so nodes
are laid **0.12 m apart**. The cloth sim bounded each node's stray from its laid
position at a flat **0.30 m** — two and a half node spacings. A node was free to
travel clean past its own leader, and the polyline folded back on itself. The
side vector "flipping" was a symptom: it flips because the tangent reverses at a
crossing.

The two rope constraints running underneath could not catch it, and this is the
general point: **distance is a scalar.** A node that has passed THROUGH its
leader is simply "slightly too close" again, so `CONSTRAIN_MIN` pushes them apart
in the reversed order and stabilises the fold instead of undoing it.

**Rule.** In any chain — cloth, rope, ribbon, trail — a per-node displacement
bound must be expressed **relative to the node spacing, not in absolute metres**,
and only along the chain. Split the displacement:

- **along** the chain: bound by a fraction of the spacing, strictly `< 0.5` (both
  ends move, so the gap can close by twice the bound). This is a *correctness*
  bound, and it is cheap — the fraction never needs tuning.
- **across** it: the loose absolute bound. Sag, curl and flutter are almost
  entirely lateral, so the look lives here and the fix costs no motion.

See `SWEPT_ORDER_FRAC` in `core/composition/common/vc_ribbon_trail.inl` and
`Test_NodesCannotCrossTheirNeighbour` in `core/tests/swept_trail_test.c`.

## A scrolling texture made of CONTINUOUS features reads as static (29/07/2026)

**Symptom.** With the sheet-sharing bug above fixed, the ribbon's energy flow
provably scrolled — and the owner still said it looked frozen, then diagnosed it
exactly: *"it is like you are dragging a sine GRAPH along, not a cord oscillating
— this texture is wrong."*

**Cause.** The sheet's fibres were continuous lanes,
`c = lane[f] + wob[f] * sin(2*PI*cyc[f]*v + phase[f])`, each running the full
height of the sheet. Scrolling `v` can then only **translate a rigid pattern**:
every feature is present at every instant, nothing begins and nothing ends. The
eye reads motion far more strongly from things appearing and vanishing than from
a rigid shape sliding, so a rigid pattern at any speed reads as a still image
being moved.

Seamlessness is what forced the mistake. Tiling demands an integer period in `v`,
and the cheapest way to get one is a feature that spans the whole sheet.

**Rule.** Flow is made of **finite streaks**, not lanes: bound each feature in
`v` with a raised-cosine envelope (zero value *and* zero slope at both ends) and
measure `v` with a **circular** distance (`dv -= floorf(dv + 0.5f)`) so the
bounded feature wraps. Then the tiling stays seamless while filaments slide in,
brighten, stretch past and fade — motion the envelope gives for free, independent
of the scroll rate.

**Rule of thumb:** if scrolling a texture faster does not make it look faster,
the pattern has no beginnings or ends in it.

## A scroll built on a MOVING origin is the motion, not a scroll (29/07/2026)

**Symptom.** A trail's flow texture read as frozen. Five rounds went on the
scroll speed; the sheet was proven to be scrolling, and it still looked still.
The owner named the cause without measuring it: *"the UV scroll is in the same
direction as the motion, which is what makes it feel still."*

**Cause.** The flow UV was `arc from the TAIL / tile`. That looks like a
material coordinate and is not one. Once a history ring is full, the tail
retreats at exactly the speed the head advances, so **a fixed piece of the ribbon
sees its own arc value change at the tip speed whether or not anything is
scrolling**. Measured on the bench swing (3 m arm, 2.4 rad/s, 1.10 m tile):

| term | tiles/sec |
|---|---|
| leaked in from the swing | 6.5 |
| the actual scroll | 2.2 |

So **75% of the UV motion was the swing**, with two consequences, both fatal:

- It was *locked to the motion*: the flow accelerated and stopped exactly with
  the blade. Flow that is a function of the movement is read as part of the
  movement — a pattern being dragged, not energy travelling.
- It totalled ~8.8 tiles/sec, about three whole sheet-lengths a second on a band
  a few centimetres wide. **Too fast to track is indistinguishable from not
  moving**, which is why no scroll *speed* ever fixed it.

**Rule.** Scroll against a **material coordinate** — a label stamped on the
geometry when it is created and never revisited (here: metres of emitter path at
the moment the node was laid). Then the scroll term is the *only* thing that
moves the texture, its rate is exactly what you set, and it is independent of how
fast the emitter is driven. Anything measured from a *moving* end of the geometry
— tail, head, first live particle — is not a material coordinate.

**Two diagnostics that generalise:**

- A "the animation looks frozen" bug is one of THREE things, and speed is the
  least likely: it is not moving; it is moving too fast to track; or it is moving
  in lockstep with something else, so the eye cancels it. Measure the rate in the
  frame of the thing being textured before touching the speed.
- An instrument must measure the right frame. The UV log here watched the HEAD's
  `v` — a different node every frame — so it faithfully reported the swing, and
  agreed with the broken code all five rounds.

## A mirror needle must pin the CODE, not the FORMATTING (29/07/2026)

**Symptom.** A formatter reflowed `vc_ribbon_trail.inl` and **seventeen** mirror
assertions failed in one run, with nothing about the behaviour changed.

**Cause.** The needles were written by copying source lines complete with their
column alignment — `#define SWEPT_FLOW_SPEED     2.10f`, five spaces. Alignment
belongs to whatever formats the file, not to the author, so every needle was a
hostage to it.

**Rule.** Collapse whitespace on BOTH sides before matching (`CollapseWS` in
`core/tests/swept_trail_test.c`): any run of spaces, tabs and newlines compares
equal to one space. Multi-line needles then work for free. A test that cries wolf
over whitespace trains people to ignore it, which is worse than not having it.

## Overlapping additive layers clip, and a BUG can hide the clipping (29/07/2026)

**Symptom.** A trail finally moved and folded correctly — and immediately read as
"burnt out, no fine detail left". The flow sheet had been rebuilt twice to get
that detail; none of it was visible.

**Cause.** The three ribbon layers OVERLAP — the core sits inside the body, which
sits inside the halo — and they are additive, so the frame buffer sees their
**sum**:

| | halo | body | core | sum |
|---|---|---|---|---|
| 2026-10-05 | Codex | Arrival side effects and field units | core/motion/motion_fields.c; core/tests/motion_fields_test.c | Ground-truth |
| 2026-10-04 | Codex | Liquid module and test references | core/liquid/liquid_surface.c; core/tests/liquid_material_test.c | Ground-truth |
| before | 0.16 | 0.85 | 1.00 | **2.01** |
| body+core alone, where they overlap | | 0.85 | 1.00 | **1.85** |

1.00 is already full white. Every texel through the body clipped, so the sheet's
filaments were **mathematically unrecoverable** however good the sheet was. No
amount of authoring can put detail into a clipped region.

**The part worth the entry.** Those numbers were unchanged from the version
everyone had been looking at for days, and nobody called it burnt out — because
the ribbon was also FOLDING, and the fold carved dark notches across the band.
The notches were read as detail. Fixing the fold removed the only structure that
was surviving the clipping, so **"it works now" and "it is blown out" arrived in
the same frame**, and the second looked like a regression caused by the first.

**Rule.** For any stack of additive layers drawn over each other, budget the SUM,
not each layer: keep it **below 1.0 through the body** so texture survives, and
let it go over only at the one point that is supposed to blow out (a trail's
head, an impact's centre). Write the budget down as a test — the numbers are
arithmetic and drift silently otherwise (`Test_AdditiveBudget`).

**And the diagnostic:** when fixing a bug makes something look worse, check
whether the bug was supplying contrast. Dashes, flicker, gaps and folds all read
as detail; removing them can expose a saturation or flatness problem that was
there the whole time.

## A hand-written #include silently defeats the archetype generator (29/07/2026)

**Symptom.** `VFX_ComposeProjectile` was completely invisible — no orb, no
trails, nothing in the log, and a clean build.

**Cause.** A stateful composition declares itself by defining
`VC_<Name>_Update(float)` and `VC_<Name>_Draw3D(Camera3D)`;
`scripts/sync_vfx_test.py` then generates three things into
`visual_composer.c` — the `#include` and the two per-frame dispatch calls.

I added the `#include` **by hand**. The generator's early-out was
`if not dropped and not added: return False`, computed from the include list
alone — so with the include already present it decided there was nothing to do
and never wrote either dispatch call. `VC_Projectile_Update` never ran, the
trails were fed a transform that never moved, the idle gate stopped feeding them,
and the orb was never drawn because `Draw3D` never ran either.

That is precisely the failure the function's own docstring says it exists to
prevent: *"a missed call there is worse: it compiles clean and the VFX simply
never appears, because its pool is never ticked."*

**Rule.** Never hand-edit a `@gen:` block — run the generator. And when a
generator's early-out is computed from its TRIGGER rather than from its OUTPUT,
any hand-edit of the trigger silently disables it. `sync_vfx_test.py` now
verifies the dispatch calls themselves and regenerates when they are missing, so
a hand-written include is merely redundant instead of destructive.

**Generalisable:** an idempotence check must compare against what the tool
PRODUCES, not against what tells it to run.

## A stale range check silently CLAMPS a new enum value (30/07/2026)

**Symptom.** A newly added trail style produced something that looked exactly
like the old default. The owner: *"sao nó có khác gì trail bình thường? có nhầm
lẫn gì ko?"* Three rounds went into tuning its alpha, whitening and texture.

**Cause.** `VFX_TRAIL_HAZE` was added as a fourth `VFX_TrailStyle`.
`VFX_ComposeSweptTrail` validated its argument with

```c
if (style < VFX_TRAIL_BLADE || style > VFX_TRAIL_FILAMENT)   // the OLD last style
    style = VFX_TRAIL_BLADE;
```

so every HAZE request was silently turned into BLADE — the narrowest, sharpest
style in the file. The wide faint energy field was never built. Not once.

**Why it survived so long:** a silent clamp produces a **plausible** result
rather than an absent one. An effect that does not appear is noticed in seconds;
an effect that appears as the wrong thing gets argued about, tuned, and rebuilt.
Every visual "fix" applied on top was being applied to a different style.

**What actually caught it** was one log line printing the style, shape and drawn
radius — after four rounds of reading the code and finding every path correct.
The arithmetic was conclusive the moment it existed: drawn radius 0.126 m over
5.04 m travelled is an aspect of 0.0250, which is BLADE exactly, where HAZE's
0.1600 would have given 0.81 m. **When "it looks unchanged" and "the new path
never ran" are indistinguishable on screen, stop reading and print the value.**

**Rules.**
1. Range-check against a **count sentinel** (`VFX_TRAIL_STYLE_COUNT`) added to
   the enum itself, never against the last member by name. Then adding a member
   cannot leave a check behind.
2. **A clamp must announce itself.** Defaulting an out-of-range value without a
   log converts a caller's bug into a rendering mystery.
3. Grep for every range check on an enum when adding a member — the compiler
   will not, because the value is still a valid `int`.

**And a test trap met while pinning this:** a NEGATIVE `FileHas` assertion
matches comments as well as code, so `!FileHas("style > VFX_TRAIL_FILAMENT")`
failed against the comment explaining the fix — the test broke *because* the bug
had been documented. Give a negative needle punctuation only the code can carry.

## Normalising a near-zero vector collapses geometry SILENTLY (30/07/2026)

**Symptom.** A swept tube rendered as a flat plane. No NaN, no crash, nothing in
the log — just wrong geometry that looked like a deliberate ribbon.

**Cause.** The parallel-transported cross-section frame is re-orthogonalised
against the tangent every slice:

```c
right = Vector3Normalize(Vector3Subtract(
    right, Vector3Scale(tangent, Vector3DotProduct(right, tangent))));
```

When the carried frame drifts parallel to the tangent — a path that doubles back,
or two coincident nodes making the tangent garbage — that subtraction yields
~zero, and normalising ~zero returns garbage. `right` and `up` then span nothing,
so every ring's points fall on a LINE and the tube draws as a plane.

**Rule.** Any `Normalize` whose input can degenerate needs a length check and a
defined fallback. The fallback does not have to be as good as the normal path —
here it is the less-stable reference frame — it only has to be *valid*, because
the alternative is not a slightly worse result but a structurally different one.

**And the reason it cost four rounds:** "the tube renders flat" had FOUR
independent causes in this codebase (a ribbon sheet wrapped around a cylinder, a
fix applied to one layer of two, a missing batch flush around the cull state, and
this). Each fix was correct and none of them changed what was on screen, which
read three times as "the fix didn't work". **When a symptom survives a fix you
have verified is correct, look for a second cause rather than doubting the fix.**

## A shared `onUpdate` callback silently re-installs the OTHER effect's physics (03/08/2026)

**Symptom.** The energy trail's own source comment says "no forceField, no
nodeHomeSpring — the swept path stays the spine". Every value it was asked to
render was correct, every uniform arrived, and the ribbon still wandered and
would not hold a clean shape.

**Cause.** `VFX_ComposeEnergyTrail` set `cfg.onUpdate = SmokeTrail_OnUpdate` to
reuse the smoke trail's live-tuning copy. That callback does not only copy
tunables — it ends with the smoke's cloth block, and `smoketrail_curl_strength`
defaults to `1.0`, so every frame it wrote `forceField = &s_smokeTrailUpdraft`,
`nodeHomeSpring`, `nodeHomeMaxDev` and `nodeOrderFrac` onto the energy trail.
The spawn config's omissions were re-filled with a fire updraft one frame later.

**Rule.** A `TrailConfig.onUpdate` (and any other per-frame "apply live tuning"
callback) is not a pure function of tunables — it is authority over the entity's
whole state. Never share one between two effects. If two effects want the same
knobs, share a helper that copies ONLY those fields and give each effect its own
callback. And when a spawn-time field refuses to stay at the value you set,
suspect a per-frame writer before you suspect the field.

## Two shader modes cannot share one authored sheet if they disagree about where the SHAPE lives

**Symptom.** First seen as a band that snakes across a ribbon correctly in the
middle of the strip and blinks out at the crests of its own wave. The deeper
version of the same conflict: the trail rendered as one smooth glowing ribbon
with a clean edge and a clean tail, no matter how the erosion was tuned.

**Cause.** `energy_wisp.png` was authored for the packed-wisp path
(`u_matMode == 1`), which never reads texture alpha and therefore needs an edge
fade baked into every channel. Mode 2 draws its own silhouette, so that baked
fade multiplied its shape by ~0 exactly where the shape reached the strip edge.
Centring the sample on the band's own frame worked around it — but the sheet was
still isotropic CLOUD noise, and cloud noise can only modulate a shape's
BRIGHTNESS. It cannot split one band into many. No shader change can make a
smooth-edged ribbon read as a bundle of hairs when the asset has no hairs in it.

**Rule.** Decide per mode whether the SHAPE lives in the shader or in the sheet,
and do not let two modes share an asset across that line. If the mode draws its
own silhouette, the texture may only be *detail* and must be sampled in the
silhouette's own frame. If the effect needs discrete filaments, they have to
exist in the asset (`scripts/gen_energy_wisp_texture.py` builds them as narrow
Gaussian ridges wandering along V) — and combine with **max**, never a sum:
summing overlapping hairs fills the gaps between them back in, which is the one
thing that must not happen. The gaps ARE the effect.

## The body/emission split — promoted to `ENGINE_LANDMINES.md`

`BLEND_ALPHA` is not premultiplied, so a shader that emits one colour for both
VFX passes dims twice in the body pass and the effect washes out over bright
backgrounds. Any module drawing through `ScreenDistort_BeginVFXBody()` /
`...Emission()` can hit it — see **"BLEND_ALPHA is NOT premultiplied"** in root
`ENGINE_LANDMINES.md`. The trail system's fix is `ResolvePass` in
`core/trails/shaders/trail_deform.fs` plus `TrailMaterialConfig.bodyOpacity`.

The BODY pass still needs tonal separation inside the material. Multiplying
`hdrGain` across the whole strand raises its dark support and hot core together;
the trail keeps its hue but becomes one flat strip over a bright map. The inverse
mistake is just as bad: moving HDR to one very narrow threshold leaves an opaque
red support sheet and makes the yellow core disappear.

For accent-bearing trails, pass coverage through
`VFXContrast_BodyMask(intensity, profileParams)` at the producer, then preserve
that alpha unchanged through the compositor. BODY keeps straight, non-HDR RGB;
EMISSION owns gain and the hot core. `VFX_CONTRAST_NONE` remains identity.
Smoke/dust use neutral alpha and edge sharpness so selecting a profile cannot
reveal their authored soft silhouette.

**Failure đã xảy ra:** compositor từng đổi `a` thành `1-(1-a)^6`. Alpha biên
`0.10` vì thế thành `0.47`; mọi edge-soft/dissolve chạy trước đó đều có vẻ như
không hoạt động. Không đặt nonlinear coverage policy sau khi nhiều loại producer
đã author silhouette riêng.

Một profile alpha không thể cứu strand nếu chính bundle mask có plateau rộng.
Mode 2 từng dùng wrap guard chỉ fade ở 20% ngoài cùng; sheet R/G rộng hoặc fallback
trắng vì thế tạo đúng ba ribbon đỏ đặc. Wrap guard phải đồng thời là cross-profile
thuôn trên toàn bề rộng, và energy bundle phải có center-core hình học riêng được
texture điều biến. Hot core không được phụ thuộc hoàn toàn vào việc asset tình cờ
có texel đạt đúng ngưỡng density.

Màu hot cũng phải lấy từ semantic material. Pha Fire glow `(255,90,20)` về
trắng tạo hồng nhạt, không tạo lõi vàng. Strand lấy target từ
`VFX_ElementMaterial.hotGrad`; với Fire, sample nóng là `(255,180,50)` và energy
profile nâng nó thành gold. `glow` là màu phát sáng chung, không mặc nhiên là
màu nhiệt độ cao nhất.

## A shared `onUpdate` is authority over the whole entity — see above

Also worth stating as a general shape: the energy trail read the smoke trail's
`onUpdate` for its tunables and silently inherited the smoke's force field. Any
"apply live tuning" callback owns everything it touches, so two effects must
never share one. Give each its own and factor the shared *copy* into a helper.

## A "trail texture" is a SHAPE; a filament sheet is a MATERIAL. Tiling decides which

- **Symptom:** a trail effect renders as a uniform rope — no head, no tail, no
  silhouette — however the wave, flow, dissolve and colour parameters are tuned.
- **Cause:** the sheet was authored as a repeating material and sampled with a
  tiling coordinate, when the algorithm expects one complete trail shape whose
  head/tail taper is painted into the texture and whose U maps ONCE across the
  whole trail (the RzFX reference's 拖尾紋理 channels). Every downstream stage
  behaves correctly and still cannot produce a silhouette the input does not
  contain. Three sin-offset samples of a rope are three ropes.
- **Rule:** decide per sheet whether it is a SHAPE (stretch once; taper baked in;
  must not tile) or a MATERIAL (tile by metres; uniform by design), record it
  next to the asset, and give the consumer an explicit switch —
  `TrailMaterialConfig.stretchUV`. Then, when an effect's structure refuses to
  appear no matter how the parameters move, stop turning knobs and ask whether
  the input is the KIND of thing the algorithm consumes.

## Two independent safety clamps computed against different radii can still combine into an unsafe result (05/08/2026)

**Symptom.** A swept tube's vertex deform (`core/geometry/pm_tube.inl`), with
BOTH a radius-scale channel and a vertex-offset channel active, kept
producing stair-stepping / self-intersection on a steeply tapered, moving
tube (`vc_smoke_trail.inl`'s funnel, `radiusTailFrac` 0.12) no matter how the
offset clamp's own shape was tuned (hard clamp → soft-knee tanh clamp, both
tried). 4 rounds of visual-only patches, none of which touched the actual
cause.

**Cause.** Two clamps each individually correct in isolation:
- `PM_TUBE_MIN_RADIUS_FRAC` floors the SCALE channel's `deform` at 0.25 of
  nominal.
- The OFFSET channel's clamp capped `|dOffset|` at `0.55 * ringRadius` —
  but `ringRadius` was the ring's **nominal, undeformed** radius, computed
  independently of how far the SCALE channel had already shrunk that exact
  vertex.

Both channels are separate, uncorrelated noise fields sampled continuously
across the whole mesh, so nothing prevents SCALE hitting its floor at a
vertex while OFFSET simultaneously pushes near its own (nominal-radius-based)
cap at the *same* vertex. Measured
(`core/tests/pm_tube_offset_clamp_test.c`): `finalRadius(0.25x) +
offset(-0.55x of NOMINAL, i.e. of 1.0x) ≈ -0.30x` — negative, the
cross-section folds through its own centreline. This ratio is
**scale-invariant**: it exists identically at `radiusTailFrac=1.0` (no
taper at all), a steeply tapered funnel just makes the absolute artifact
size large relative to the (already small) local geometry, and therefore
visible, while a thick column's texture and distance hide the same defect.

**Rule.** When two independent clamps each bound a *different* quantity that
gets summed into one final result (here: a radius floor and an offset cap,
summed into `finalRadius + dOffset`), each clamp must be expressed in terms
of the *other's already-applied output*, not a value computed in parallel
from the same nominal inputs. Concretely: the offset clamp must take the
SCALE-channel's post-floor radius as its basis
(`PMSweptSection_ClampOffset(rawOffset, finalRadius, ...)`,
`core/geometry/procedural_mesh_utils.c`), not the nominal per-ring radius —
that ordering makes `effectiveRadius > localRadius*(1-maxRadiusFrac) > 0`
true **by construction**, not by hoping the two clamps' worst cases never
coincide. Never assume two safety clamps compose safely just because each
one is independently proven safe — prove the *combination* by number
(sweep both channels' full amplitude range together, not each alone).

## Reusing one coordinate for both the ENVELOPE gate and the NOISE-SAMPLING position couples two unrelated concerns (05/08/2026)

**Symptom.** After fixing the offset-clamp landmine above and enabling
`PMTubeConfig.noiseWavelength` on the smoke trail for the first time
(`vc_smoke_trail.inl`), the churn read as visibly flatter/less varied than
the smoke column using the *identical* layer amplitudes — not the
self-intersection/stair-step symptom from the other landmine, a different
one: "biến đổi ít quá" (too little variation), confirmed even once the
trail's real length had reached steady state (ruled out by a temporary
`TraceLog` of the actual `rawSpanLen`/`tubeNoiseSpanLen` values, which
looked perfectly healthy — the bug was NOT in that number).

**Cause.** `core/geometry/pm_tube.inl`'s `PMTubeShapeDeformNoise` (and
`PMTubeAxisScalar`) called `MeshDeform_Evaluate(field, (Vector2){uu, t}, ...)`
where `t` was **the same value** used for two different things a swept-tube
ring computes:
- the true geometric fraction along the body (`i/segments` in the caller),
  which `MeshDeformLayer.env`/`envStart`/`envEnd` read as `surf.y` — the
  ALONG-BODY ENVELOPE gate, and
- `tNoise` — the material/noise coordinate `noiseWavelength` deliberately
  SCALES to real metres, which is `< t` whenever the tube's current real
  extent is shorter than `noiseWavelength` (the normal case: any
  `core/trails/` follower is hard-capped at `TRAIL_HISTORY_COUNT=60` = 1s of
  history regardless of what `lifetime` asks for).

Every existing caller (`noiseWavelength == 0`) has `tNoise == t` always, so
the coupling was invisible until the trail became the first live consumer
to set `noiseWavelength > 0`. Once `tNoise < t`, the envelope's `surf.y`
input shrank too — and the smoke churn's own envelope kind,
`UV_ENV_HEAD_WELD_SQ = smoothstep(start,end,c) * c * c`, keeps growing with
`c²` **past its ramp zone**, not plateauing at 1.0. Feeding it a
globally-shrunk `c` therefore squares the shrink into the envelope's
magnitude across the ENTIRE body, not merely delaying where it opens —
measured (`core/tests/pm_tube_envelope_coordinate_test.c`): at the trail's
front ring with a typical `tNoise/t` ratio of 0.2-0.5 (matching the values
actually logged), the envelope was suppressed to 4-25% of what the same
ring should carry.

**Rule.** `mesh_deform.h`'s own doc already names half of this principle —
"passing surf.y [into mat] is the mistake that makes a churning body read as
a pre-squeezed shape being dragged." The other half, learned here: it goes
wrong in the OPPOSITE direction too — passing the intentionally-rescaled
MATERIAL coordinate into the ENVELOPE's `surf.y` slot silently scales every
envelope-gated layer's magnitude by however much that rescaling shrank the
coordinate, everywhere, not just at the gate's threshold. Whenever a
function computes more than one coordinate meaning from one input (a
geometric position vs. a rescaled/drifted "material" position), give each
meaning its OWN parameter all the way to the `MeshDeform_Evaluate` call —
never let a rename or a refactor collapse them back into one variable just
because they happen to be equal for every caller tested so far.

## One flag that re-anchors ONE of several emitter-relative quantities is a bug with a plausible name (05/08/2026)

**Symptom.** The smoke trail's churn still read as flat/thin next to the smoke
column after BOTH landmines above were found and fixed, on layer numbers that
are a verbatim copy of the column's. Raising the amplitude knob to 3x
(`smoketrail2_noise = 3.0` in `tuning.cfg`, which silently stayed set for
several rounds of visual comparison) did not close the gap either.

**Cause.** `PMTubeConfig` had a flag named `radiusAnchorAtTail`, added earlier
in the same session to give a moving trail a taper that is thin at its
*leading* end — the trail lays its newest node at `t=1` of the swept path,
the opposite of the column's static path, so `r(t)` had to run on `1-t`. The
name was the bug. The flag does not state a fact about the radius; it states
one fact about the caller — **"my emitter is at the other end of this path"** —
and THREE independent quantities in `pm_tube.inl` anchor to the emitter:

1. the radius profile `r(t)` — thin at the source,
2. the deform ENVELOPE (`MeshDeformLayer.env`, i.e. `UV_ENV_HEAD_WELD` =
   "zero excursion at the source"),
3. the centreline weld (`centerlineAmp * t * t`) — the base does not fidget.

Only (1) was re-anchored. After the flip, `t=0` is the trail's FAT back — so
the widest ring of the tube got envelope **exactly 0** (no churn at all, at
any amplitude), while envelope 1 landed at `t=1`, the `0.12x`-radius front
tip where there is nothing to bulge and where both offset clamps are
tightest. The absolute excursion a viewer sees is
`baseRadius * capsuleCurve(t) * envelope(t) * noise`, so `capsuleCurve x
envelope` is the entire shape of the available churn; measured
(`core/tests/pm_tube_envelope_anchor_test.c`) its peak was **0.197 against
the column's 1.000** on the identical layers — 5x on the scale layer, 8x on
the offset layer whose envelope is squared.

**Why the knob could not rescue it, and why that matters diagnostically.**
Amplitude is a uniform factor on that product, so the deficit is a *ratio*,
invariant under the knob — the trail at 3x still peaked below the column at
2x. A whole round of "it looks the same, turn it up" was therefore
guaranteed to be uninformative before it started. When a knob provably
cannot move the quantity you are looking at, sweeping it is not a weak
experiment, it is a null one.

**Rule.** When a flag re-anchors, mirrors, or reverses a parametrisation,
enumerate every quantity derived from that parametrisation **before**
naming the flag, and derive them all from ONE named intermediate
(`float tEnv = cfg->anchorAtTail ? (1.0f - t) : t;`) rather than repeating
the conditional per consumer. Name the flag after the FACT
(`anchorAtTail`), never after the first consumer you happened to need
(`radiusAnchorAtTail`) — a consumer-shaped name makes the other consumers
look like somebody else's concern, and they will silently keep the old
anchor. A test that asserts each consumer reads the shared intermediate
(3 checks, one per consumer) is what stops a later refactor from
un-anchoring one of them again.

**Corollary on tuning.cfg.** Persisted overrides survive across sessions and
are invisible in code review. Every round of visual comparison in this
session ran at 3x the code default without anyone noticing, and the file
also still carried `smoketrail2_freeze`, a key nothing has registered since
the code that read it was deleted. Before any visual A/B, read the whole
`tuning.cfg` block for the effect under test and state the multipliers in
the report — or log the post-multiplication value, as
`VFX_SMOKE_TRAIL`'s spawn line does (`churn 1.02` vs. the code's 0.34 was
what finally exposed it).

## A coordinate measured from the oldest surviving node is measured from a moving origin (06/08/2026)

**Symptom.** After the anchor fix above landed, the smoke trail's churn stopped
being flat but read as **"đơ đơ"** — stiff, wooden, a rigid embossed pattern
being towed rather than gas moving.

**Cause, part 1 (the loud one, and it was in the log).** `tuning.cfg` carried
`smoketrail2_noise = 5.0` — churn `1.70` against the column's `0.68`. Measured
at that amplitude, **15% of all vertices sat exactly on `PM_TUBE_MIN_RADIUS_FRAC`**
and 3% ballooned past 2.5x nominal. A surface pinned to its clamp over a
seventh of its area is not churning there at all; the clamp *is* the shape,
and a clamp-shaped surface is rigid by definition. At the column's own 2.0x
the floor-hit rate is 2.8% vs the column's 2.1% — i.e. the shapes match, and
everything above that is saturation. **Over-driven and under-driven look
equally "wrong" and are opposite fixes** — which is why the debug line now
reports `floored=%` and `offsetClamped=%` instead of amplitude alone: those
two numbers tell the two apart without a screenshot.

**Cause, part 2.** `pm_tube.inl` computes `tNoise = t * spanLen / wavelength`
— arc distance from the tube's `t=0` end. On a static path that end is a fixed
world point and the coordinate is a true material label. On a **follower**
trail it is the OLDEST SURVIVING NODE, which is dropped and replaced every
frame: the origin slides forward at the emitter's own speed. Measured
(`core/tests/trail_noise_material_anchor_test.c`): one parcel of material is
dragged across **2.34 lattice cells** during its life, so the noise value it
samples is fully re-rolled several times over — the pattern belongs to the
tube, not to the gas. And the drift is exactly `windowLength / wavelength`
cells, a property of the geometry: raising the wavelength to reduce it also
flattens the grain, so no knob removes it.

Fixed by adding `nodeUV[tailNode]` (accumulated distance travelled at lay
time) to `noiseOffset`, in wavelengths — which is precisely what the UV path
in the same function already did, one block earlier, for the same stated
reason ("Anchor UVs in accumulated trail distance instead of that transient
local range").

**Rule.** Two rules, one per half:
1. Any coordinate on a sliding-window buffer must be anchored in an
   accumulating quantity, never in an index or a distance from whichever
   element currently happens to be at the end. If one consumer in a function
   already anchors that way (here, the UVs), a second consumer that does not
   is a bug, not a variation — grep the function for the existing anchor
   before inventing a coordinate.
2. When an effect "looks wrong", establish *which direction* before tuning.
   Instrument the SATURATION of every clamp in the path, not just the output
   magnitude: `meanDev` alone cannot distinguish "too little movement" from
   "so much movement that the safety clamps have become the geometry", and
   those two get opposite corrections.

## Đếm HẾT các hệ quả của một cờ trước khi đặt tên cho nó — bản đếm lần 4 (06/08/2026)

Bổ sung cho mục "One flag that re-anchors ONE of several emitter-relative
quantities" ở trên. Sau khi gom ba hệ quả (bán kính, envelope deform, uốn
trục) vào một biến `tEnv` và tưởng đã xong, hệ quả **thứ tư** lộ ra qua
triệu chứng khác hẳn — "mờ quá" thay vì "phẳng": `PMTube_DrawFaded`'s
vertical alpha mask,

    m(t) = smoothstep(0, fadeInEnd, t) * (1 - smoothstep(fadeOutStart, 1, t))

cũng chạy trên `t` thô. Hai đầu của nó mang hai nghĩa vật lý khác nhau (chỗ
gọi tự ghi: "Chân tắt nhanh (khói phải dính vào nguồn), ngọn tan chậm hơn"),
nên với trail có nguồn phát ở `t=1` thì hai nghĩa bị hoán vị: 28% chiều dài
phía nguồn bị "ngọn tan" kéo alpha về 0 — khói vừa phát ra thì trong suốt —
còn đuôi già nhất, rộng nhất lại đục hoàn toàn.

**Điều làm nó không bị bắt cùng ba cái kia:** nó ở trong hàm VẼ, không phải
hàm DỰNG. Ba consumer đầu đều đọc `cfg` nên khi sửa `cfg` là thấy hết; cái
thứ tư đọc `data` (mesh đã dựng xong), một biên giới khác, nên grep theo
`cfg->` không chạm tới.

**Luật.** Khi một cờ nói một sự thật về HÌNH, hãy chép nó vào chính cấu trúc
DỮ LIỆU của hình (`PMTubeMesh.anchorAtTail`), đừng để nó chỉ sống trong
config. Mọi giai đoạn sau — vẽ, va chạm, cắt LOD — nhận dữ liệu chứ không
nhận config, và mỗi giai đoạn như vậy là một chỗ nữa để quên. Và khi đã tìm
ra consumer thứ N của một cờ, hãy grep theo *dữ liệu* nữa, không chỉ theo
*config*: câu hỏi đúng không phải "chỗ nào đọc cfg->anchorAtTail" mà "chỗ
nào giả định đầu nào là đầu phát".

**Một ghi chú về chính bản sửa này.** Test đầu tiên viết ra khẳng định "hoán
vị hai tham số KHÔNG tương đương lật toạ độ vì mặt nạ bất đối xứng" — đo ra
sai lệch đúng 0.000000: hai cách bằng nhau từng bit
(`smoothstep(0,a,1-t) == 1-smoothstep(1-a,1,t)`). Assert được sửa theo số
đo, không phải số đo bị bỏ đi. Lựa chọn giữa hai cách là chuyện NGỮ NGHĨA
(tên tham số phải tiếp tục đúng, và cột khói dùng chung hàm này mà không
lật), và test giờ nói đúng như vậy — một lý do "vì tên gọi" được ghi lại
trung thực có ích hơn một lý do "vì đúng sai" bịa ra.

## Một số hạng "độ dày" chạy ngược dấu trông y hệt một hiệu ứng đang bị chỉnh sai (06/08/2026)

**Triệu chứng.** Khói của smoke trail mờ, và mờ theo một kiểu rất riêng: đặc
thành hai vệt dọc HAI BÊN thân ống, giữa rỗng. Người dùng nhìn ra trước
("khói nó tập trung ở 2 bên, mật độ thưa"); trước đó nó bị đọc nhầm là "cần
tăng alpha", và mọi lần tăng alpha đều không cứu được phần giữa.

**Nguyên nhân.** `core/trails/shaders/trail_volume.fs` tính

    depth = pow(1.0 - |N·V|, 2)

Đó là công thức **fresnel / vỏ phát sáng ở viền** (bong bóng xà phòng), không
phải công thức khối khí. Với khối khí, thứ cần tính là **ĐỘ DÀY QUANG HỌC**:
đoạn tia nằm trong khối dài nhất khi xuyên qua TÂM và ngắn dần ra mép — và
với mặt trụ, chiều dài đó tỉ lệ đúng với `|N·V|`. Hai công thức không phải hai
cách chỉnh của một hình, chúng là hai hình **ngược nhau**.

Đo được (`core/tests/volume_optical_depth_test.c`): bản cũ cho alpha **đúng
bằng 0.000 tại tâm thân ống** và đỉnh 0.318 tại 0.9 bán kính — một cái vành
rỗng ruột, khớp từng chi tiết với ảnh chụp. Sửa dấu xong, độ đục trung bình
dọc thân tăng **8.02 lần**, nên hằng số density 1.75 cũ trở thành cháy trắng
(đã chuyển thành tunable `vol_density`, mặc định 0.60).

**Vì sao nó sống sót lâu đến vậy, và đây mới là bài học.**
`core/tests/silhouette_test.c` đo ĐÚNG dạng `|N·V|^p` ngay từ đầu
(`EDGE_NDOTV = powf(fabsf(dot(N,V)), p)`) và chứng minh `p >= 2` + cull làm
tan được viền. Nhưng nó kết thúc bằng một ghi chú thành thật: **"NOT PINNED TO
THE SHADER"** — các kết luận của nó từng được áp vào shader rồi **bị revert**,
vì những quan sát đi kèm lần đó lấy từ debug view chỉ vẽ các fragment đã lọt
qua hai `discard`. Test đúng, phép đo đúng, kết luận đúng — và vì không khoá
vào shader, shader trôi ngược dấu mà suite vẫn xanh suốt nhiều tháng.

**Luật.**
1. Một test đo được điều đúng nhưng **không khoá vào chỗ triển khai** thì
   không bảo vệ được gì. Nếu có lý do chính đáng để chưa khoá (như ở đây: số
   đọc bị nhiễm), hãy ghi rõ **điều kiện gì sẽ cho phép khoá** — ghi chú ở
   cuối `silhouette_test.c` làm đúng vậy, và đó là thứ khiến lần này biết
   ngay là đủ điều kiện: một ảnh chụp thẳng từ app, không qua debug view,
   không qua discard nào.
2. Khi một hiệu ứng "mờ" hoặc "nhạt", hãy nhìn **HÌNH DẠNG của cái mờ** trước
   khi vặn cường độ. Mờ đều là vấn đề cường độ; mờ ở giữa mà đặc ở rìa (hay
   ngược lại) là một số hạng sai dấu, và không cường độ nào sửa được — nó
   nhân cả hai vế như nhau. Ở đây chính người dùng đọc ra hình dạng đó trong
   khi mấy vòng trước đó chỉ hỏi "đậm hơn hay nhạt hơn".
3. Đặt tên biến theo ĐẠI LƯỢNG VẬT LÝ (`opticalDepth`), đừng theo vai trò
   trong công thức (`edge`, `depth`): một biến tên `depth` mang giá trị lớn
   nhất ở RÌA thì không ai đọc lướt mà thấy sai, còn `opticalDepth` lớn nhất
   ở rìa thì sai hiển nhiên ngay trên một dòng.

**HẬU KỲ, cùng ngày — và đây mới là phần đắt nhất.** Áp bản sửa cho CẢ nhóm
volume trail lập tức làm CỘT KHÓI hồi quy: "không tự nhiên như trước, khói bị
dồn qua bên trái". Cột đã được chỉnh qua nhiều vòng QUANH công thức cũ, và
công thức cũ đối xứng theo cấu trúc (nó sáng ở CẢ HAI mép, nên mọi bất đối
xứng của pháp tuyến đều bị hai mép che). Công thức mới dồn độ đục vào MỘT
vùng duy nhất (nơi N ∥ V), nên đúng những bất đối xứng đó lộ ra thành "lệch
một bên" — cùng một hình học, cùng một lỗi tiềm ẩn, chỉ khác cái đèn soi.

Bài học: **một bản sửa đúng về vật lý vẫn là hồi quy nếu nó lấy mất cái nhìn
người dùng đã duyệt.** Khi một công thức dùng chung nhiều hiệu ứng và chỉ MỘT
hiệu ứng đang kêu, đừng thay thế — hãy làm CÔNG TẮC, mặc định giữ nguyên hiện
trạng (`u_volMask.x`: 0 = dạng cũ, 1 = độ dày quang học), và để hiệu ứng cần
nó bật lên. Chi phí là một nhánh `mix()`; chi phí của cách kia là bắt người
dùng nhận một hồi quy trên thứ họ không hề hỏi. Và nếu ô uniform cũ còn trống
thì tái dùng nó thay vì nới mảng — tránh luôn landmine layout UBO của rlvk.

## Một con số trả lời hai câu hỏi khác nhau: số node lịch sử vs. số lát hình học (06/08/2026)

**Triệu chứng.** Smoke trail nhìn ở `volume_debug = 5` (vẽ pháp tuyến thành
màu) cho ra các sọc magenta/lục **xen kẽ TỪNG VÀNH** ở đoạn đuôi mảnh — pháp
tuyến đảo hướng giữa hai vành liền kề. Kèm theo: `offsetClamped` 20-65% mỗi
khung, và với số hạng độ dày quang học (`vol_depth_mode = 1`) thì độ đục dồn
lệch hẳn về một bên thay vì bám thân.

**Nguyên nhân.** `trail_system.c` dùng đúng MỘT số, `tubeMaxRings`, cho hai
câu hỏi không liên quan gì nhau:
- "giữ bao nhiêu NODE LỊCH SỬ" → đuôi dài bao lâu
- "dựng hình bằng bao nhiêu LÁT" → lưới mịn tới đâu

Một follower muốn đuôi 1 s thì cần 60 node ở 60 Hz, nên nó **bị buộc** dựng
lưới 60 lát (bị `TUBE_MESH_MAX_SEGMENTS` kẹp còn 48), dù hình chỉ cần 24.

**Vì sao mịn hơn lại XẤU hơn — phần phản trực giác.** Biến dạng churn đo bằng
MÉT và không biết gì về khoảng cách hai vành, nên nhồi vành khít lại không làm
bề mặt mượt hơn, nó làm bề mặt **DỐC hơn** giữa hai vành. Đo được (span
~3.9 m, churn maxDev 0.30-0.66 m):

| | ringGap | độ dốc (dev/ringGap) |
|---|---|---|
| trail, 48 lát | 8.1 cm | **5.54** |
| trail, 24 lát | 16.3 cm | 2.77 |
| cột khói, 40 lát / 5 m | 12.5 cm | 2.40 |

Pháp tuyến trong `pm_tube.inl` dựng lại bằng **sai phân trung tâm dọc thân**,
nên ở độ dốc đó nó gần như nằm ngang và đổi dấu giữa các vành — đúng cái sọc
xen kẽ nhìn thấy. Cột khói chưa bao giờ dính lỗi này không phải vì churn của
nó nhẹ hơn, mà vì vành của nó luôn thưa hơn.

**MỘT NGUYÊN NHÂN, HAI TRIỆU CHỨNG.** Hai cái phanh biến dạng cũng đo theo
ringGap (`PM_TUBE_MAX_OFFSET_RINGS = 0.60 * ringGap`), nên vành khít đồng thời
siết tầng NORMAL_OFFSET: trần offset ở 48 lát là 4.9 cm, thấp xa so với trần
theo bán kính (11.8 cm) — tức trần ringGap mới là cái đang ràng buộc, và đó
chính là `offsetClamped` 20-65%. Tách số lát ra (`tubeGeomSegs = 24`) nới nó
gấp đôi cùng lúc với việc hạ độ dốc một nửa.

**Luật.** Khi một trường cấu hình bị đọc ở hai chỗ trả lời hai câu hỏi khác
nhau, nó là hai trường đang trùng tên — tách ra, và cho cái mới giá trị `0 =
chưa đặt` rơi về cái cũ để mọi caller có sẵn không đổi một bit. Dấu hiệu nhận
ra sớm: khi bạn thấy mình giải thích một hằng số bằng chữ "và" ("60 vành, tức
1 giây đuôi **và** đủ mịn"), đó là hai yêu cầu đang bị ép vào một con số, và
chỉ cần một trong hai đổi là cái kia thành nạn nhân.

**Về phép đo trong test.** Bản nháp đầu của `trail_geom_segs_test.c` khẳng
định "giảm ít nhất 10 độ" và đo được 9.7 — ngưỡng là con số bịa, nhưng vấn đề
lớn hơn là ĐƠN VỊ: `atan` bão hoà, nên trên 70° một thay đổi lớn về độ dốc
thật gần như không làm góc nhúc nhích. Đại lượng đúng là `dev/ringGap`, và
gấp đôi ringGap thì nó giảm ĐÚNG một nửa — không còn ngưỡng tuỳ tiện nào. Khi
một assert suýt trượt, hãy hỏi mình đang đo đúng đại lượng chưa trước khi nới
ngưỡng.

## Một harness đo đúng, nhưng đo NHẦM công thức, thì mọi kết luận của nó nói về một thứ không tồn tại (06/08/2026)

**Bối cảnh.** `core/tests/silhouette_test.c` là một rasteriser phần mềm dựng ra
để trả lời "làm sao cho biên của một khối tan mềm". Nó đo cẩn thận, kết luận
chắc: **phải cull mặt sau**, và **số mũ phải >= 2**. Cả hai đều đúng — cho số
hạng nó mô hình hoá, `EDGE_NDOTV = |N·V|^p`.

**Nhưng shader không ship số hạng đó.** `trail_volume.fs` chạy dạng RIM,
`(1-|N·V|)^p`. Suốt nhiều tháng, mọi khẳng định của harness về việc cull được
đọc như luật chung, trong khi nó chưa bao giờ chạy qua công thức thật. Thêm
`EDGE_RIM` vào harness và đo lại (p=2, ngưỡng "biên còn cứng" = 0.15):

| | một mặt | hai mặt |
|---|---|---|
| **RIM `(1-N·V)^p` — ĐANG SHIP** | **0.252** | 0.384 |
| NDOTV `(N·V)^p` | 0.119 | 0.153 |

Hai điều lật lại cùng lúc:

1. **Cấu hình đang chạy vượt ngưỡng NGAY CẢ KHI ĐÃ CULL** (0.252 so với 0.15).
   Đó chính là "răng cưa" người dùng báo — nó là **số hạng**, không phải khử
   răng cưa hình học. Điều này cũng khớp với việc quét số lát quanh thân 8→48
   chỉ nhích hardness 0.013: đúng, vì cái đang làm biên cứng không nằm ở đó.
2. **"Bắt buộc phải cull" là tính chất của SỐ HẠNG RIM, không phải của hình học
   hai mặt.** Hai mặt + độ dày quang học (0.153) MỀM HƠN một mặt + rim (0.252).
   Lý do có thể suy ra trước khi đo: hai số hạng đạt đỉnh ở hai đầu ĐỐI NHAU của
   thân. Tia sượt rìa cắt qua nhiều facet; với RIM mỗi lát cắt mang giá trị gần
   ĐỈNH, với NDOTV mỗi lát mang gần KHÔNG.

**Luật.**
- Một harness mô hình hoá công thức nào thì kết luận của nó chỉ có giá trị cho
  công thức đó. Khi shader và harness dùng hai dạng khác nhau, hãy **thêm dạng
  của shader vào harness** trước khi trích dẫn bất kỳ kết luận nào — đừng suy
  rộng. Dấu hiệu nhận ra: harness tự ghi "NOT PINNED TO THE SHADER" (file này
  có ghi) mà vẫn được viện dẫn như luật.
- Khi hai lựa chọn đối nhau về hình dạng (đỉnh ở tâm vs đỉnh ở rìa), **mọi kết
  luận phụ thuộc vị trí đỉnh đều đảo dấu theo** — cull, tessellation, thứ tự
  vẽ. Kiểm lại từng cái, đừng mang sang.
- Và nói rõ cho lần sau: hai knob `vol_cull` + `vol_depth_mode` phải đi CÙNG
  nhau. Hai mặt + rim (0.384) là ô tệ nhất bảng, tức đúng cái người ta sẽ vô
  tình chọn khi chỉ bật một trong hai.

## `alphaMul = 0` nghĩa là "ĐẦY", không phải "tắt" — một sentinel làm mọi lệnh ẩn chạy ngược (06/08/2026)

**Triệu chứng.** `beam_probe` được viết để gỡ mọi lớp chồng lên nhau, trong đó
có lõi additive, bằng `.alphaMul = probe ? 0.0f : ...`. Trên màn hình lõi vẫn
sáng nguyên — chủ dự án phải hỏi thẳng "sao không xoá cái lõi luôn".

**Nguyên nhân.** `core/trails/trail_system.c` có, ở HAI chỗ:

```c
float aMul = (ly->alphaMul > 0.0f) ? ly->alphaMul : 1.0f;
```

0 được đọc là "caller chưa đặt" và thay bằng **alpha ĐẦY**. Nên mọi lệnh ẩn
viết là `* 0.0f` làm **đúng điều ngược lại** với thứ nó nói.

**Cái này còn phá một thứ nữa, âm thầm.** Cơ chế self-hide của beam khi hai
đầu gần trùng nhau (DoD case 1 của P4) cũng nhân `live = 0.0f` — nghĩa là một
beam đáng lẽ ẩn thì lại vẽ ở alpha đầy. Nó "pass" trong
`core/tests/beam_geometry_test.c` vì test đó là source-drift guard: nó xác
nhận DÒNG CODE tồn tại, không xác nhận HÀNH VI. Đúng giới hạn mà
`core/CLAUDE.md` §3 đã cảnh báo về mirror test, ở một dạng khác.

**Không sửa ở gốc, và nói rõ vì sao.** Vô số `TrailConfig`/`TrailLayer` khắp
codebase khởi tạo bằng `{0}` và dựa vào việc 0 nghĩa là 1.0; đổi sentinel sẽ
làm mọi trail chưa từng đặt `alphaMul` biến mất cùng lúc. Sentinel này sai
nhưng nó đang gánh. Beam dùng `1e-4f`, và test khoá thêm một assert rằng
sentinel kia còn nguyên — nếu ngày nào nó được sửa, epsilon có thể quay về 0.

**Luật.**
- Một sentinel kiểu "0 = chưa đặt" biến 0 thành giá trị DUY NHẤT không thể
  biểu đạt. Khi 0 cũng là một giá trị hợp lệ và có nghĩa (ẩn, im lặng, đứng
  yên), sentinel đó là một cái bẫy — hãy tra `> 0.0f ?` ở phía consumer TRƯỚC
  khi viết `* 0.0f` để tắt một thứ gì.
- Và: một source-drift guard chứng minh dòng code còn đó, không chứng minh nó
  làm đúng việc. Với những giá trị mà consumer có thể diễn giải lại (0, -1,
  chuỗi rỗng), hãy khoá cả PHÍA CONSUMER trong cùng test — như assert
  `aMul = (ly->alphaMul > 0.0f) ...` vừa thêm.

## Một nhánh debug KHÔNG có cận trên nuốt mọi mode thêm sau nó — và triệu chứng của nó giả dạng một bug hệ thống (06/08/2026)

**Triệu chứng.** `volume_debug = 10` (dải màu `|N·V|`) cho ra một màn hình
**TOÀN ĐỎ** — và nó **không đổi** khi bật/tắt cull, khi đổi nguồn pháp tuyến
(attribute ↔ `dFdx`), khi đổi nguồn vector nhìn (`viewPos - P` ↔ `-P`), khi
set `viewPos` từ camera. Bốn vòng chẩn đoán đi tìm một lỗi ở `N` và `V`.

**Nguyên nhân.** `trail_volume.fs` có:

```glsl
if (u_volDebug > 8.5) { finalColor = vec4(1.0, 0.0, 0.0, 1.0); return; }
```

Không có cận trên. Đúng vào thời điểm viết — nó là nhánh CUỐI, nên "từ 8.5 trở
lên" là mode 9. Khi mode 10 và 11 được thêm vào bên dưới, `volume_debug = 10`
rơi thẳng vào đây, vẽ **hằng số đỏ** rồi `return`. Mode 10 không bao giờ chạy.
Mode 11 cũng vậy.

**Vì sao nó tốn tới bốn vòng.** Triệu chứng là dạng tệ nhất có thể: một hình
ảnh **bất biến** trước mọi công tắc. Sự bất biến đó đọc lên rất giống "lỗi nằm
sâu, ở cả N lẫn V", trong khi nó thật ra nghĩa là **phép đo không chạy**. Một
hằng số thì không thể phân biệt với một đại lượng thật luôn bằng đúng hằng số
đó — và mọi suy luận loại trừ ("N đúng rồi thì phải là V") đều dựa trên tiền
đề rằng ảnh phản ánh một phép tính nào đó.

Chua hơn: shader đã có sẵn mode 8/9 với đúng comment giải thích chúng tồn tại
để làm gì — *"Nothing computed, nothing interpolated: if these do not arrive
as written, no other reading from this shader means anything"* — và không
vòng nào chạy chúng trước. Công cụ phân định nằm ngay đó, được ghi rõ là phải
chạy TRƯỚC mọi phép đọc khác.

**Luật.**
1. **Mọi nhánh debug phải có CẢ HAI cận.** Nhánh cuối cùng không được hưởng
   đặc quyền "mở về phía trên": người thêm mode tiếp theo sẽ không đọc lại nó.
   Đã khoá bằng assert trong `core/tests/beam_geometry_test.c` cho từng mode.
2. **Khi một ảnh chẩn đoán KHÔNG ĐỔI qua nhiều công tắc độc lập, nghi phép đo
   trước khi nghi đối tượng đo.** Bất biến là bằng chứng mạnh cho "không chạy",
   không phải cho "hỏng sâu". Chạy mode hằng số trước — nếu hằng số không tới
   nơi như đã viết thì mọi số đọc khác đều vô nghĩa.
3. **Log phải in cả GIÁ TRỊ lẫn LOCATION của uniform điều khiển debug.** Dòng
   log giờ có `debug %.0f loc %d`; nếu location là -1 thì `SetShaderValue` bỏ
   qua im lặng và debug view chạy ở giá trị mặc định — lại đúng một hằng số
   giả dạng phép đo.

**LẶP LẠI TRONG CÙNG MỘT PHIÊN, và đó mới là phần đáng ghi.** Ngay sau khi
luật trên được viết, cùng hình dạng lỗi xuất hiện lần thứ hai — lần này không
phải ở một *nhánh* mà ở cả *khối bao*:

```glsl
if (u_volDebug > 0.5) {        // <- không cận trên
    ... mode 5, 6, 7, 10 ...
    float q = ... : fade;      // fallback bắt hết phần còn lại
    finalColor = vec4(q,q,q,1.0); return;
}
if (facing < 0.0) discard;
... mode 11, 12 ...            // KHÔNG BAO GIỜ TỚI
```

`volume_debug = 12` vẽ ra ảnh xám (`fade`) thay vì dải màu, và nó trông đủ
"hợp lý" để không ai nghi. Luật §1 ở trên nói "mọi nhánh phải có hai cận" —
chưa đủ: **cái nuốt mode mới không nhất thiết là một nhánh, nó có thể là
phạm vi của cả khối, hoặc một `default`, hoặc một `else` cuối.** Diễn đạt lại
cho đúng:

> Bất kỳ cấu trúc nào "bắt hết phần còn lại" trong một hệ đánh số — nhánh mở,
> khối mở, `else` cuối, `default:` — đều đúng vào lúc viết và sai vĩnh viễn
> sau đó. Đánh số mode mà không đóng khung TỪNG số là một cái bẫy tích luỹ:
> mỗi mode thêm vào lại rơi vào cái bẫy cũ, im lặng, và triệu chứng là một
> ảnh trông hợp lý của một đại lượng khác.

## Chống bệt màu không được triển khai lại ở từng VFX (09/08/2026)

**Triệu chứng.** Particle, ribbon/trail và decal cùng màu nguyên tố nhưng mỗi
loại lại có alpha, HDR gain và ngưỡng emissive riêng. Chỉnh để một loại đọc tốt
trên nền sáng làm loại khác cháy trắng; chỉ tăng additive không thể tạo tương
phản vì additive không bao giờ làm nền tối đi.

**Luật.** Chọn `VFXContrastProfileId` ở composition, để renderer resolve qua
`core/vfx_contrast.h`. Không chép các hệ số chống bệt vào từng skill. Vật chất
phải ở `BODY`/alpha và radiance phải ở `EMISSION`/additive; profile không hợp
thức hóa việc trộn hai semantic layer. `VFX_CONTRAST_NONE` là identity và là
mặc định bắt buộc cho mọi config zero-init cũ.

## The style knob won: a debug override ran a different style row for two sessions (10/08/2026)

**Symptom.** `VFX_ComposeStrandTrail(..., VC_MAT_FIRE, ..., VFX_STRAND_ENERGY)`
rendered as a solid red band with no gold core, on a bright destination and a
dark one alike. Two sessions of shader work on `trail_deform.fs` mode 2 — a new
hot-colour source from `material->hotGrad`, a geometric centreline independent of
the sheet's R/G, a corrected discard, a BODY/EMISSION pass split — every one of
them correct, none of them visible.

**Cause.** `tuning.cfg` still held `strandtrail_style = 1.0` from an earlier
comparison. `s_strandStyleOverride` forces that row onto **every live strand
trail** each frame in `StrandTrail_OnUpdate`, so the ENERGY row (`hotWhiten
0.72`, glow tint, additive, `energy_wisp.png`) was replaced wholesale by SMOKE
(`hotWhiten 0.0` — no hot core exists to colour, body tint, `BLEND_ALPHA`,
`smoke_strand.png`). The red band was the SMOKE style of a Fire material,
rendering exactly as designed.

**Why it survived so long.** Everything that was checked was true and none of it
was the question. The C code computed a gold `hotColor`; `u_colHot` was uploaded;
the shader compiled; `VFX_ComposeStrandTrail` did set `mode = 2`; the regression
tests passed. The unchecked premise was **which style row those correct values
were being written from**. `core/docs/PROGRESS.md` even recorded the right next
step ("prove the mode-2 shader is really running") but blocked on needing
permission to read `sandbox/` — while the answer was in `tuning.cfg` at the repo
root, and in a `LOG_INFO` line the run had already printed.

**Rule.** Reproduce headlessly before editing a shader: `./build/wuxing
--render-vfx <bench index>` renders one VFX bench fixture to a PNG in seconds and
prints the selection log with it, so "is this even the effect I am editing" is
answered before the first edit rather than after the tenth. And any override that
selects a VARIANT (style/preset/mode/tier) must log at `LOG_WARNING`, on change,
naming the file, the forced variant and the REQUESTED one — a line that names
only the winner reads the same whether the override is set or not. Promoted to
`ENGINE_LANDMINES.md` §13; see also the tuning.cfg corollary above, which covers
the scaling-knob half of the same hazard.

## An emission WEIGHT reused as body COVERAGE cannot hold hue on a bright background (10/08/2026)

**Symptom.** The ribbon/swept trail reads as a pale washed-out thread over any
bright destination — "bệt màu" — while looking correctly saturated over the night
sky. Measured on a bright clear: peak chroma **0.31 against 0.61** on the night
sky. Rendering the BODY layer alone made it *worse* (0.18), which is backwards:
the body pass exists precisely so additive radiance is not the only thing holding
the colour.

**Cause.** `k_sweptLayers` authors its stack for an ADDITIVE trail, so
`alphaMul` values (MAIN: 0.10 / 0.36 / 0.30) are **emission weights** — they sum
as light, and being individually small is correct there. `DrawLayeredRibbon` and
`DrawLayeredTube` fed the same numbers straight into the BLEND_ALPHA body pass as
**coverage**, capping the body at 0.36. The compositor then does
`scene*(1 - 0.36) + bodyColor*0.36`, so 64% of a bright destination survives and
the trail's own hue is diluted by construction — no colour, gain or contrast
profile downstream can recover it. `TrailMaterialConfig::bodyOpacity` is the
separately-authored coverage documented for exactly this case, and only the
DEFORM path ever honoured it; the classic layered path silently ignored it.

Compounding it: `TrailLayer::whiten` (layer 1 = 0.06, layer 2 = 0.20) was applied
in the body pass too. Whitening means "hotter than its own colour" **only** where
the result is added to the scene; in the alpha body pass it desaturates the one
layer whose entire job is to carry hue.

**Rule.** An additive layer stack's `alphaMul` is a radiance weight and must
never be reused as alpha coverage — the two passes need separately authored
numbers, the same way BLEND_ALPHA and additive need separately authored colours
(`ENGINE_LANDMINES.md`, "one colour cannot serve both VFX passes"). Route every
layered path through `TrailLayerPassAlphaMul` / `TrailLayerWhitensThisPass` so
the pass split is decided in ONE place; a new layered consumer that reads
`ly->alphaMul` directly reintroduces this. Set `material.bodyOpacity` on any
additive trail that must stay legible over a lit map, re-push it per frame if it
is tunable, and remember 1.0 is not "opaque" — only the sheet-bearing layer draws
in the body pass, still shaped by its own soft alpha, the width taper and the
lifetime curve.

**Diagnostically:** judge a bright-background complaint on a bright background.
Clearing the scene is not enough — the skybox paints over it (`MapManager_DrawActive`
must be skipped too), and the VFX body/emission go to their own render targets,
so the blend the user is complaining about happens in `distortion.fs`, not at
draw time. A body-only render (skip `DrawTrailEntitiesEmission`) separates
"the body carries no colour" from "the emission washes it out" in one frame.

---

## A new blend mode is invisible until every "does this layer have work?" predicate knows about it

**Symptom.** `VFX_BLEND_PREMULTIPLIED` particles spawned, lived, sorted, and
drew nothing. The volume shader compiled, its uniforms resolved, the composition
logged that it was emitting, the sheet and the ramp LUT both had valid texture
ids — and the screen showed a faint smudge where a fire should be.

**Cause.** `main.c:157` runs the emission pass only when
`ParticleManager_HasEmissionParticles()` says there is something in it, and that
predicate bottomed out in `p->blendMode == VFX_BLEND_ADDITIVE`. The draw loop
had already been taught to route PREMULTIPLIED into emission; the *gate* in
front of the whole pass had not. So the particles were correctly filtered out of
the body layer and then the emission layer was skipped as empty.

**Rule.** Adding a blend mode means auditing every predicate that answers "is
there anything to draw in this layer", not just the code that draws it. Write
them as `!= VFX_BLEND_ALPHA` rather than `== VFX_BLEND_ADDITIVE`: the negative
form makes a new emitting mode default to *visible and wrong* instead of
*invisible and silent*, and wrong is the failure mode you can actually see.
Same for `VFXContrast_ApplyColor`'s BODY/EMISSION selector and the draw loop's
own layer filters — the three must agree or a mode falls between them.

## The particle perf counters lied because they were reset once per LAYER

**Symptom.** `particle_perf_log = 1` reported `batches=1` for a scene whose
whole diagnosis rested on the batch count. Worse, turning the tunable on at all
segfaulted: `VFXLight_GetStats(&lights, NULL)` wrote through the NULL `max`.

**Cause.** `DrawParticlesLayer` is called twice a frame (body, then emission)
and the log-and-reset block sat at the end of *both* calls. Whichever pass
happened to cross the one-second boundary printed its own subtotal as the
frame's, and the other pass's work had already been zeroed.

**Rule.** A per-frame counter drained inside a function called more than once
per frame reports a fraction and looks authoritative doing it. Reset on the LAST
call (here `layerFilter == 1`), and give any optional out-param a NULL check —
the instrument you reach for while debugging must not be the thing that crashes.

**And do not benchmark in the headless harness.** `--render-vfx` runs a hidden
window on a fixed `1.0f/60.0f` dt and never presents to a real surface, so
`GetFPS()` there is not a frame rate. Measured on one unchanged scene it
returned 2, 11, 20, 21, 23 and 278 across runs. It is fine for "did this path
run" and for `live`/`quads`/`batches`, which are counted, not timed. Frame-rate
judgements belong in the interactive app.

## The EMISSION layer discards coverage — anything that must OCCLUDE belongs in BODY

**Symptom.** Every emissive VFX looks like a milky white film over a bright
background. Raising a premultiplied particle's alpha from ~0.38 to ~0.77 changed
the composited frame *not at all*.

**Cause.** `ScreenDistort_Composite` adds the emission target with
`BLEND_ADD_COLORS`, whose factors are `(ONE, ONE)` on colour **and on alpha**
(`rlvk_pipeline.inl`). The layer's alpha is never read as coverage, so nothing
drawn into emission can be darker than what is behind it. Over a night sky pure
addition passes for fire; over a bright sky it can only push the destination
toward white, which strips the colour out — the milky film.

**Rule.** Choose the layer by whether the effect must OCCLUDE, not by whether it
emits. The BODY composite in `distortion.fs` is
`scene*(1-a) + (rgb/a)*a`, i.e. premultiplied-over exactly, and `vfxBodyTex` is
the same R16F format as emission — so an HDR emissive effect that also needs
coverage goes in BODY with `VFX_BLEND_PREMULTIPLIED` and loses no headroom.
EMISSION is for things with genuinely no silhouette: sparks, glints, bloom-only
glow. This is what `VFX_ComposeFlameVolume` does.

**Do not "fix" it by compositing emission premultiplied instead.** Additive
producers accumulate `dst.a += src.a²` into that target, so the alpha there is
meaningless-but-large; switching the composite would make every existing
additive effect start punching a hole in the scene. Fixing it properly means
every additive producer must first write `A = 0` via `BLEND_CUSTOM_SEPARATE`,
and there are a dozen of them (`vc_light_shaft`, `vc_rune_circle`,
`vc_ground_wave`, `vc_shock_ring`, `vc_portal_disc`, `vc_energy_orb`, the trail
emission pass…).

**And `rlColorMask` is not an escape hatch: it is a STUB under rlvk.**
`rlvk_renderpass.inl` stores the four booleans in `RLVK.State.colorMask` and
nothing ever reads them — no pipeline field, not in the pipeline key. It
compiles, it runs, it silently does nothing. Masking alpha writes is not
available on the Vulkan backend.

## SSF water reads as opaque plastic — the receiver was CREATING the water column

**Symptom.** A water body rendered through `LiquidSurface` (water orb, fluid
impact) shows as a flat, saturated, fully opaque blob. Nothing of the background
comes through, and the silhouette has no internal depth. It used to look clear;
no shader constant looks obviously wrong.

**Cause.** Two independent ways of deleting the *thickness gradient*, which is
the only thing that makes screen-space fluid read as liquid.

1. `liquid_surface.fs` combined the measured kernel thickness with the distance
   to the opaque receiver behind it as
   `max(kernelThickness, min(0.40, depthGap * 0.90))` (introduced in `0262068`).
   For anything airborne the gap is over a metre, so **every** pixel of the
   silhouette got the same 0.40 m column — 2.5x the measured path, with the
   variation gone. Absorbing a constant path with a constant coefficient
   produces one constant colour: a moulded shell.
2. `DecodeOpticalThickness` mapped the additive chord sum through
   `0.16 * (1 - exp(-p / 0.11))`. A 2,000-splat orb accumulates p ≈ 1.3 m, i.e.
   ~12 knee lengths, so every interior pixel clamped at the 0.16 m cap and the
   decode returned the same number for 12 overlaps as for 24.

**Rule.** In screen-space fluid, **absorption comes from the thickness pass and
nothing else** (van der Laan et al. 2009; Green, GDC 2010). Scene depth behind
the liquid may only *bound* the column — `min`, never `max`. And a saturating
decode must place its knee above the range the authored populations actually
produce; verify that with numbers before tuning colour, because a saturated
thickness buffer is invisible in the final image. Guarded by
`core/tests/liquid_surface_optics_test.c` (the pre-fix formula returns a
core/rim ratio of 1.31 where the test demands > 2.0).

## An FS input with no VS output is not an error — it is a silent `discard`

**Symptom.** A screen-space effect renders patchy, blobby or not at all, with no
shader error, no validation message, and no log line. Tuning the effect's own
maths changes nothing, because the pass is throwing its fragments away before
any of it runs.

**Cause.** GL links varyings **by name** and leaves an unmatched fragment input
*undefined* rather than failing the link; rlvk reproduces that leniency by
demoting the unmatched input to a Private SPIR-V variable
(`rlvk_shaderc.inl::rlvkMatchStageInterface`). `liquid_surface_capture.vs`
declared `v_centerView`, `v_corner`, `v_radius` — while **both** fragment stages
it is paired with (`liquid_capture_particle.fs`, `liquid_surface_thickness.fs`)
open with `if (v_life <= 0.0) discard;`. Every GPU-backend fluid particle's depth
and thickness therefore depended on whatever that undefined variable happened to
contain. The PBD pool's own vertex stage (`liquid_pbd_surface.vs`) does write
`v_life`, so only the particle-backend path was affected — and only in a way that
looks like an art bug.

**Rule.** When a fragment stage gates `discard` on a varying, that varying is a
load-bearing contract: check the vertex stage actually writes it. Neither backend
will tell you. `core/tests/shader_stage_interface_test.c` now checks every
hand-paired VS/FS in the fluid/particle surface path, and asserts the pairings in
`particle_gpu_backend.c` still exist so it cannot drift; extend the pair list when
adding an explicit VS+FS pair. (Pairs where the VS is `NULL` use raylib's default
vertex shader and are outside this test.)

## The refraction tap sampled the target it was drawing into (10/08 → 11/08/2026)

**Symptom.** Water rendered through `LiquidSurface` lost its transparency and read
as cyan plastic with a silver rim — nothing of the background came through, and no
amount of tuning absorption, thickness or scattering brought it back. Nothing was
logged; no shader or validation error.

**Cause.** The SSF composite's whole notion of "see-through" is one sample:
`u_sceneTex` in `liquid_surface.fs`. It used to be safe because
`ScreenDistort_BeginVFXBody()` bound a **separate** `vfxBodyTex` layer, so the
composite drew into one image and sampled another. Retiring the split VFX layers
(`b03b7b6`, 10/08/2026) made the body pass bind `renderTex` itself — the exact
texture `ScreenDistort_GetSceneTexture()` returns. From then on the composite
sampled its own colour attachment: undefined in GL, a read/write hazard in Vulkan.
With the tap returning nothing usable, only the shader's own opaque terms survived
(in-scatter body colour + specular/foam), which is precisely a plastic shell.

**Rule.** A screen-space effect that samples the scene **while drawing into it**
must sample a snapshot, not the live target — and the snapshot must be taken while
the scene is still only a source (for fluid: in `LiquidSurface_Capture`, which runs
before the body pass binds anything). Whenever a render-layer refactor changes what
a pass binds, re-check every consumer that reads the scene texture inside that pass;
the failure mode is a plausible-looking image, not an error. Guarded by
`core/tests/liquid_refraction_source_test.c`, which detects the hazard condition
itself and only then requires the private copy — restore separate layers and the
requirement lapses. Promoted to `ENGINE_LANDMINES.md` #15.

## Four wrong diagnoses, and the debug view that ended it in one look

**Symptom.** A water body drawn through SSF carried wavy parallel bands that
looked exactly like contour lines on a topographic map. They survived four
separate fixes, each of which corrected a genuine defect.

**The four wrong answers**, all reasoned from plausible mechanism rather than
observation: a discontinuous min-gradient selector in the depth filter (a
discontinuous kernel iterated does band); four iterated filter rounds feeding
their own output back (that is a feedback loop); `WaterMultiOctaveWaves`
returning a tangent-space normal that the caller added to a WORLD normal without
projection (a constant world-up bias, modulated by a sine field); and an integer
adaptive filter radius making the smoothing amount a step function of depth
(measurably 8 steps across a 2 m body). Every one was real. None was the cause.

**The actual cause.** `refractedScene += u_sunColor * causticPattern * ...`,
where `causticPattern = pow(sin(x + sin(y)) * sin(y + sin(x)), 3)`. A sin*sin
lattice cubed **is** a set of thin bright lines, and its frequency was scaled by
the water's height above the receiver, so the lines bent and re-spaced across the
body. It was also physically misplaced: a caustic is light focused ONTO the
receiver and belongs on the ground under the water, where it stays put as the
water moves — added into the water's own refracted colour it is a decal stuck to
the liquid.

**Rule.** When a visual artifact survives one fix, stop fixing and build the
observation. A `u_debugView` uniform splitting the composite into its stages
(normal / thickness / specular / wave / refraction, then the refraction path into
offset / validity / path / scene-copy / caustics) attributed it in a single
build: views 1 and 3 cleared the surface and its shading, 9 proved the scene copy
was pixel-exact, 7 proved the validity test never fired, and 11 showed the
pattern alone. Four rounds of reasoning cost more than the view did. Guarded by
`core/tests/liquid_surface_optics_test.c`, which now forbids anything being added
into `refractedScene`.

## `GenMeshTorus(radius, size, ...)` is (TUBE radius, overall scale)

**Symptom.** A torus emitter produced a body with no hole. Thinning the tube
ratio and shrinking the splat kernel changed the body's proportions but never
opened a hole, and the arithmetic said the hole should be 1.46 m across a 2.14 m
body.

**Cause.** The parameters do not mean what the names suggest. raylib passes the
first argument to `par_shapes_create_torus(slices, stacks, radius)`, where
`par_shapes__torus` fixes the **major** radius at 1 and uses that value as the
**minor** one; raylib then scales the whole mesh by `size/2`. So it is
(tube radius, overall scale). `GenMeshTorus(1.0f, tubeRatio, ...)` asks for a
tube exactly as fat as the ring — a torus whose hole is precisely zero — scaled
down by `tubeRatio/2`. The hole was never in the mesh, so no amount of tuning
downstream could reveal it. For a unit ring with tube ratio `t`, the call is
`GenMeshTorus(t, 2.0f, ...)`.

**Also**: par_shapes lays the ring in the **XY** plane with the tube axis along
Z, i.e. standing upright. Code that assumes a ring lying flat in XZ has to rotate
the mesh, not the ring's users.

**Rule.** When a generated mesh does not look like its parameters, read the
generator before tuning anything that consumes it — two sessions of splat-size
and filter tuning here were spent on a shape that had already been ruled out by
one line of par_shapes. The call form matters: `GenMeshTorus(1.0f` was rejected
here because ratio 1.0 makes the tube meet itself.

## A depth buffer can do a MAX reduction — write the complement

**Symptom.** Dual-depth thickness needs the FARTHEST fragment per pixel. The
obvious routes are a `GL_MAX` blend equation or a reversed depth func, and
neither is available here: blending on `R32_SFLOAT` is optional in Vulkan
(rlvk detects it as `Caps.floatBlendR32`, see the root `ENGINE_LANDMINES.md`
entry on format features) and rlgl exposes no depth-func setter at all.

**Cause / fix.** The depth test always keeps the smallest `gl_FragDepth`. Writing
`gl_FragDepth = 1.0 - depth` while storing `depth` in the colour attachment makes
"smallest complement" mean "largest depth", so an ordinary depth test performs
the MAX. `core/liquid/shaders/liquid_capture_particle_back.fs`.

**The consequence that bites.** The two targets now clear in OPPOSITE directions:
the front capture clears to 1 ("nothing in front"), the back to 0 ("nothing
behind"). Clearing the back to 1 like its twin makes every untouched pixel read
as fluid at the near plane and fills the screen. Guarded by
`core/tests/liquid_dual_depth_test.c`.

**Rule.** Before reaching for an optional blend equation or a state setter the
backend does not expose, check whether the fixed-function test you already have
can be inverted into the reduction you want.

## A mirror test can assert a property the shader does not have

**Symptom.** `liquid_dual_depth_test.c` asserted that a splat's chord closes to
zero at its own rim — the textbook sphere property. It failed on correct code.

**Cause.** The capture profile is `sqrt(1 - r2*0.90) * (1 - r2*0.10)`, not
`sqrt(1 - r2)`. The 0.90 is deliberate: it leaves a floor at the disc edge so
overlapping splats do not meet at a depth cliff. The real chord at the rim is 28%
of the diameter, and that floor is *why* a one-splat rim still carries visible
thickness.

**Rule.** Assert what the implementation promises, not what the idealised version
of it would. This is the second time here: a previous session demanded that the
narrow-range filter smooth an edge pixel as hard as an interior one — not a
property of that filter — and chasing it produced a change that looked worse. When
a guard fails on code you believe is right, re-derive the guard's premise before
touching the code.

## Build the measurement before the fix — and let it contradict you

**Symptom.** The SSF thickness work was handed over with "the decode saturates"
as the stated cause of the flat, mass-less look.

**Cause.** It did not, any more. A ruler debug view (1 cm stripes over the decoded
thickness, a colour CODE rather than a grey ramp so it survives the HDR tonemap)
showed **zero** pixels at the cap on either fixture. An earlier knee move had
already fixed saturation; the surviving defect was that an accumulated sum of
overlapping kernel chords is blotchy at splat scale and is not a length at all.

**Rule.** A stripe/step encoding beats a continuous ramp for any debug view that
is composited through tonemapping, and it turns "it looks flat" into a number you
can compare against known geometry — the water ring's 21.6 cm tube diameter is
what proved dual depth was reading the real envelope. Build it first; it costs one
build and it is allowed to overturn the premise you were given.

## Widening a specular lobe brightens it unless the lobe is normalized

**Symptom.** Hard bright dashes on the water ring's tube. Isolating the
composite's additive terms in the sandbox found the sun specular carrying all of
it — a razor needle from the GGX lobe plus a soft cigar from the `sharpGlint`
Blinn lobe. Fresnel contributed nothing (its term rendered ~black), and the back
surface contributed nothing either: it carries no shading at all, only thickness.

**Cause and fix.** A narrow lobe over a normal field that changes fast in screen
space resolves detail the surface does not have. The published answer is normal
filtering (Kaplanyan et al. 2016, in Filament's `normalFiltering` formulation):
widen roughness by the screen-space variance of the normal, because that variance
IS the hidden detail. Widening by hand had already been tried once here
(roughness 0.035 → 0.090, exponents 190/256 → 48/96) and is the wrong control —
too much where the surface is smooth, never enough where it is not.

**The trap.** GGX is normalized and dims itself as it widens. The two
hand-rolled Blinn lobes beside it are NOT: spreading `pow(cos, n)` over a larger
solid angle at a fixed amplitude adds energy. The first attempt removed the
needle and left a bigger, brighter comma — at the variance ceiling that is 25x
the energy. A `pow(cos, n)` lobe's solid angle goes as `1/(n+2)`, so its
amplitude has to be scaled by `(n+2)/(n_base+2)` for the widening to
redistribute instead of add. Guarded by `core/tests/liquid_specular_aa_test.c`.

## Subtract the term; do not read it in isolation

**Symptom.** A white fringe traced the water ring's silhouette. Every additive
term rendered on its own — rimLight, Fresnel×reflection, foam, the dielectric
base — looked innocent, none of them white.

**Cause.** An isolated term is shown against black and goes through the HDR
tonemap on its own. Foam at 0.2–0.7 of its colour reads as a dim teal fringe
alone, and as white when it lands on top of an already-bright blue body. The
decisive view is the composite MINUS one term: `water - foam` removed the fringe
in one look, after `water - specular` did not.

**Rule.** When several terms sum into one image, isolate by subtraction, not by
display. Additive terms interact through the tonemap, and "this one looks dark on
its own" proves nothing.

## `receiverProximity` is a waterline, and the water ring really is half-sunk

**Symptom.** Shoreline foam drew a continuous line around the water ring's
silhouette after dual-depth thickness landed — visible only then, because the old
decode's knee flattened the thickness gradient that gates the term.

**Three fixes that did NOT work, all reverted — do not retry:**

| tried | result |
|---|---|
| slope-normalized mean curvature, the `(1+\|grad z\|^2)^(3/2)` denominator | correct physics, no measurable change: the pixels still firing are one texel INSIDE the silhouette, where the reconstructed surface is genuinely sharply curved (the splat profile rounds each kernel down at its own disc edge) |
| gate `crest` on the receiver instead of scaling it by 0.16 when airborne | no change — the term firing was `shoreline`, not `crest` |
| weight `receiverProximity` by `ndv`, on the theory that a vanishing depth gap at a grazing pixel is an artefact | no change — the reconstructed body does not curve to grazing at its outline, so `ndv` there is ~0.6–0.8, not ~0 |

**What it actually is.** A probe comparing the new BACK depth against the scene
depth showed the splat cloud's far surface reaching or passing the receiver over
nearly the whole tube: the (now removed) water-ring emitter spawned a torus
centred at the cast position, so with a 0.108 m tube at y = 0 the lower half is
below the ground plane. The foam line is the genuine waterline of a half-sunk ring. The foam term
is behaving correctly; dual-depth only made it visible.

**Rule.** Before deciding a term is misfiring, check the fixture's geometry.
Three plausible mechanism fixes were spent on a "silhouette artefact" that was a
real intersection with the ground.

## `sin(dot(worldPosition, k))` is a plane wave, not noise

**Symptom.** A user reported "alternating bright and dark stripes, like optical
interference fringes" on the water ring, most visible from far away, with the
bright marks turning into streaks up close.

**Cause.** `surfaceNoise = sin(dot(worldPosition, vec3(12.3, 7.1, -9.5)))` — a
single plane wave. Rendered on its own it is literally a set of parallel
black-and-white bands wrapped across the body; the bands are what the function
IS, not an artefact of sampling it. One scalar drove three things at once (the
specular roughness, the sharp-glint gate, and the foam pattern), so the same
bands came out as light/dark stripes with foam dashes on the light ones.

**Fix.** `fbm3(worldPosition * 2.7 + ...)` from `core/shaders/common/noise.glsl`,
where `vnoise3`/`fbm3` were added for this. The frequency was chosen to keep the
feature size the sine had (its wavelength and one fbm3 cell are both 0.37 m), so
only the regularity changed, not the scale. Animate by translating the sample
point, not by phase-shifting one wave — a phase shift makes the whole field pulse
in lockstep.

**Rule.** A single sine of a dot product is never "some noise"; it is a grating.
This is the THIRD instance in `liquid_surface.fs` alone — a caustic
`sin(x+sin(y))*sin(y+sin(x))` lattice and a wave perturbation with a constant
up-bias were the other two, and both also presented as regular bands on a curved
body. Anything wanting irregular spatial variation uses `noise.glsl`, which is
also the file that carries the Mali-safe hash. Guarded by
`core/tests/liquid_surface_noise_test.c`, which asserts the field does not repeat
after one feature length along any direction — and mirrors the old expression to
prove the guard can detect the defect.

**Still there, below the visible threshold:** `capFade` inside
`WaterMultiOctaveWaves` is the same construction. It was left alone because
disabling the whole wave perturbation did NOT remove the banding (the probe run
that identified `surfaceNoise` also ruled the wave out), and its amplitude is
0.004. Swap it if it ever becomes visible.

## `DrawTextureRec` sizes its quad from the SOURCE, so it cannot blit down a resolution

**Symptom.** Moving the thickness pipeline to half resolution made the water
surface disappear entirely — not dimmer, not banded, absent.

**Cause.** The resolve pass draws a native-resolution capture into a half-resolution
target. `DrawTextureRec` builds its quad from the SOURCE rectangle's pixel size, so
it emitted a 1280x720 quad into a 640x360 viewport: the visible half of the quad
carries UV 0..0.5, and the pass reads only the top-left quarter of the capture,
magnified. The fluid was nowhere near that quarter.

**Rule.** Between targets of different sizes, use `DrawTexturePro` with an explicit
destination rectangle in the DESTINATION's dimensions. `DrawTextureRec` is only
safe when the two match.

## Verify the picture before you trust a perf number

**Symptom.** A half-resolution change measured as a clean win — the added passes'
cost dropped into the noise across two interleaved runs.

**Cause.** The change had broken the surface (see above), so the "cheaper" build was
rendering no fluid at all. Every one of those measurements was of an empty frame.

**Rule.** A perf run is only a perf run if the frame still contains what you are
measuring. Capture and LOOK at one frame from the optimized build before recording
any timing from it — the same `--render-vfx` invocation produces both.

## The SSF depth filter was the paper's algorithm run through its approximate separation

**Symptom.** Faint stripes on the fluid surface — both vertical AND horizontal —
concentrated beside the silhouette. Five invented boundary conditions had already
failed against this in an earlier session, and the residue was signed off as
"sub-visible".

**The observation that settled it.** Run each pass ALONE and look at the
reconstructed normal: the horizontal pass smears it into horizontal ribbons, the
vertical pass into vertical ones, perfectly complementary. Neither pass ever
samples a diagonal neighbour, so the residue of both is a cross-hatch.

**Cause.** `liquid_depth_narrow_range.fs` was a faithful implementation of Truong
& Yuksel's `filter1D`, run twice — which is an *approximate separation*. Their own
paper says of the bilateral Gaussian that it "is not separable, and an approximate
separation can result in visual artefacts", and that applies to their filter too:
their reference implementation ships a `filter2D` alongside it behind a switch,
which is the tell. The algorithm was right; the way it was being applied was the
approximation.

**Rule.** "We implemented the paper" is not the same as "we are running the
paper's method". Check which variant of it you are running, and whether the
reference offers another. Guarded by `core/tests/liquid_filter_2d_test.c`.

**Note on the tier gate:** 2D is HIGH-only. `GfxQuality_Default()` returns
**GFX_MED on Android**, and a several-hundred-tap loop of dependent fetches on a
Mali tiler is exactly what cannot be judged from a desktop — so the mobile tiers
keep the separable path until someone runs it on a device.

## A 2D filter kernel is quadratic in a radius that GROWS as the camera approaches

**Symptom.** Replacing the separable depth filter with a true 2D kernel cost
nothing at the default framing (18.9 ms against the separable path's 20.0) and
collapsed to **9 fps at close range** (111.9 ms against 30.9). Shipped that way,
because the first measurement was taken at one camera distance.

**Cause.** `adaptiveRadius` is derived from the kernel's PROJECTED size, so it
grows as the camera closes in — up to the tier ceiling of 28. The separable pair
costs O(r); a disc costs O(r²). At r=28 that is 2465 taps against 114, and the
covered pixel count is rising at the same time.

**The fix that was tried first and REVERTED: subsampling the disc.** Stepping it
by a stride bounds the tap count at the same reach, and it worked on paper — 26.8
ms at close range. But a fixed sparse lattice, point-sampled identically on every
pixel, makes the LATTICE visible: the body came out under a fine regular dot grid.
Trading stripes for dots is not a fix. The obvious repair — place the taps on
half-texel centres so hardware bilinear box-filters each step — would rest on
LINEAR filtering of R32F, which Vulkan makes **optional** (rlvk detects it as
`Caps.floatFilterR32`) and which would therefore fail silently on some devices.

**The fix that stands: cap the REACH, not the density.** A dense radius-10 disc is
317 taps whatever the adaptive radius asks for. Being isotropic and gap-free it
still out-smooths the wider separable cross, and it lands at the separable path's
own cost (31.4 ms against 30.9 at close range) with the stripes gone.

**Rule.** Any screen-space kernel whose radius is derived from a projected size
must be measured at more than one camera distance, and a kernel with quadratic
cost needs a hard reach cap, not just a tier ceiling. Guarded by
`core/tests/liquid_filter_2d_test.c`, which asserts the tap count stops growing.

## The SSF CPU ellipsoid path was broken twice over, and nothing could see it

**Symptom.** `LiquidSurface_RegisterParticle` / `LiquidSurface_RegisterEllipsoid`
— public API, part of `LiquidSurface_SubmitParticleStream`'s CPU-backend branch —
rendered nothing. Registering 78 kernels at correct world positions produced an
empty screen.

**Cause.** Two independent defects stacked, both cross-cutting enough to live in
root `ENGINE_LANDMINES.md`: `rlPushMatrix()` does not give you an identity
transform, and the capture rasterized through a near=0.01 frustum that the
composite then inverted as near=1.0.

**Why it survived.** Every other SSF input (GPU splat streams, the PBD crown) is
an immediate-mode billboard that computes its own depth and never touches the
matrix stack, so both defects were invisible to them. The CPU path had **no
fixture** — no skill, no sandbox entry, nothing. The first version of NEW FX ->
LIQUID BENCH exposed both defects by building directly on it. The bench now uses
surface-input force-field emitters: it still reaches this path through
ParticleManager's automatic CPU fallback, while its normal compute run exercises
the instanced GPU path. Keep the projection/unit regression tests; a successful
compute capture alone does not prove the CPU fallback works.

**Rule.** A code path with no fixture is not "probably fine"; it is a path where
defects are unobservable. When adding a fixture for a new feature, prefer the
untested path over the well-trodden one — the original LIQUID BENCH found both
of these on its first run.

## Isolate additive terms by SUBTRACTION, again: lava's washout was a COLOUR

**Symptom.** The emissive liquid class rendered as pale peach rather than lava.
The obvious reading — "the emission term is too strong" — was wrong: halving it
from 2.4 to 1.6 changed almost nothing.

**Cause.** Two things, and the subtraction view separated them in one look.
`water - emission` showed a rich crimson body underneath the whole time, so the
base was never the problem. The emission COLOUR was `VC_Whiten(glow, 0.45)`, and
whitening lifts every channel equally — fire's `(255,90,20)` becomes
`(255,164,126)`, and the blue it adds is exactly what the eye reads as "washed
out". A blackbody gets brighter by climbing red -> orange -> yellow -> white, not
by adding blue. Separately, the saturation constant (`2.0/ref`, "86% at one
reference depth") saturated the term by 0.3 m, and an authored body is 0.3-0.6 m
through the middle — so the whole body sat at full emission with no gradient.

**Rule.** When an additive term looks wrong, subtract it before retuning it. A
washed-out result is as often a desaturated COLOUR as an excessive magnitude, and
the two need opposite fixes. Guarded by `core/tests/liquid_material_test.c`.

## An additive element colour is not a liquid transmission spectrum

**Symptom.** The five-liquid bench moved correctly but water rendered as opaque
blue slime, poison as flat green plastic, and the metal inherited the elemental
blue-energy tint.

**Cause.** `LiquidSurface_ProfileDesc` fed the generic VFX body colours directly
into Beer-Lambert absorption and conductor F0. Those colours were authored for
additive readability, not for light transmitted through a sub-metre liquid.
Separately, clear water received almost the same fixed in-scatter fill as mud.

**Rule.** Author liquid transmission/F0 deliberately rather than assuming an
additive palette is automatically correct. But preserve an existing bright-map
reference when replacing it: at gameplay-scale thickness, the near-white
"physically pure" water spectrum transmitted green grass almost unchanged,
whereas WATER RING's established cyan spectrum retained a readable blue
silhouette. The canonical water profile therefore shares WATER RING's preset;
poison remains visible for a separate reason, its higher grey extinction and
suspended scatter. Scale suspended-particle scatter from that extinction: clean
water gets only a small floor, while opaque mud approaches the full response.
Do not compensate for disappearing water with backdrop-dependent
Fresnel or absorption: those terms change the material without fixing the
composite. The shaded RGB already contains the transmitted scene, so interior
alpha must represent geometric coverage only; applying a thickness ramp there
blends the original scene a second time. Keep the thickness ramp only on the
dilated silhouette fringe. Guarded by `liquid_profile_palette_test.c` and
`liquid_silhouette_coverage_test.c`, and judged in LIQUID BENCH.

## Measure the OUTPUT pixel before retuning a colour

**Symptom.** Lava's molten regions read as pale yellow. Two rounds of tuning
against that reading — halving the emission strength, then narrowing the crust
threshold — changed the shape of the problem but not the colour, and the second
made it worse (hard-edged pale patches, "cracked eggshell").

**Cause.** Both rounds assumed the pipeline was washing the colour out (HDR
clipping, then the ACES tonemap's highlight desaturation). Sampling the rendered
PNG settled it in one measurement: the hot region averaged **(242,187,87),
G/R = 0.77** — which is almost exactly the authored `glow` constant
`(255,200,70)`, G/R = 0.78. Nothing was washing anything out. The colour on
screen was the colour that had been authored, and it was simply too yellow;
molten rock sits near G/R 0.5. Changing the constant to `(255,140,30)` moved the
render to G/R 0.67, B/R 0.13.

**Rule.** When a rendered colour looks wrong, read the pixels out of the
screenshot and compare them against the constant you think produced them, before
touching any term that modulates it. The comparison is two numbers and it
distinguishes "my constant is wrong" from "something downstream is eating it" —
which need opposite fixes. It is the colour equivalent of the subtraction rule
above.

## A mirror can only show what the environment CONTAINS

**Symptom.** Liquid metal read as plastic. Given a hard horizon it stopped
reading as plastic and started reading as two flat plates with a razor line
between them — the user's words: "sao nó chia ra 2 màu rõ rệt vậy".

**Cause.** Both are the same defect at different contrasts. The SSF composite's
environment was a blend between exactly two values, a near-black floor and a
bright sky. A dielectric never notices — it takes a few percent of it under
Fresnel. A conductor is nothing BUT its reflection, so it renders whatever
structure the environment has: a constant renders as flat plastic, and two
levels render as two plates. The horizon's softness was never the variable.

**Rule.** For a conductor, put the work into the environment's CONTENT, not into
the shape of its transitions. Four analytic terms were enough here: a sky graded
horizon-to-zenith, a floor that is dark but lit rather than black, soft
horizontal bands (the studio-softbox trick — the only term that survives on a
body facing a featureless sky), and the sun as a mirrored disc. Corollary: judge
a conductor in a scene that HAS something to reflect. In an empty tester sky
there is a real ceiling on how good it can look, and tuning against that ceiling
just moves the material away from correct.
### A lightning bolt is a distance field, not a stack of geometry bands
- **Symptom:** a source-to-target electric effect reads as a cable, dotted
  wire, or parallel cyan bands despite valid midpoint geometry.
- **Cause:** a full-screen lightning shader first warps a 2D domain and then
  measures distance to one centreline. Translating that into many 3D strips
  turns its body, halo and core into separate pieces of geometry instead.
- **Rule:** render the primary bolt on one camera-facing endpoint-pinned canvas;
  apply its 4+3 octave FBM warp in the fragment shader, then derive all
  body/halo/core coverage from the *same* bounded centreline distance. The
  blue body must remain a low-alpha near-core hue carrier; bridge white core to
  a saturated inner corona, then a pale faint outer field with overlapping
  weights, never opaque bands.
  Midpoint displacement remains useful for opt-in branches and non-lightning
  paths.

### Camera-facing lightning canvas can be entirely backface-culled
- **Symptom:** a spawned lightning stroke is completely invisible, despite a
  valid path and shader.
- **Cause:** the immediate-mode camera-facing canvas is not a closed surface;
  its front winding is not a semantic property of the bolt.
- **Rule:** bracket canvas submission with batch-flushed
  `rlDisableBackfaceCulling()` / `rlEnableBackfaceCulling()`, inside the shared
  lightning renderer rather than at an individual effect call site.

### A one-shot bolt needs an advancing discharge head
- **Symptom:** a source-to-target lightning arc looks like a completed beam
  simply appearing, even when its endpoints and filament shape are correct.
- **Cause:** rendering full body/halo/core coverage at elapsed time zero gives
  the eye no directional event to read; a static midpoint light cannot supply
  that missing propagation cue.
- **Rule:** expose a bounded `travelDuration` on the shared stroke and derive a
  0→1 source-to-target `u_travel` in `core/lightning/lightning_stroke.c`.
  `core/lightning/shaders/lightning_stroke.fs` must gate all coverage behind a
  short antialiased leading edge and reserve any extra emission for that head.
  Never duplicate the timing in an individual composition or sandbox fixture.

### Lightning endpoints must taper independently of the canvas geometry
- **Symptom:** an otherwise thin lightning filament ends in a flat, rectangular
  blue cut at the caster or click point.
- **Cause:** the endpoint-pinned quad accurately reaches the two world points,
  but the fragment coverage continues unchanged until the quad boundary.
- **Rule:** in `core/lightning/shaders/lightning_stroke.fs`, multiply every
  body/core/halo coverage term by one shared endpoint taper, then use a small
  additive contact glint only at the two endpoints. Do not shorten the geometry:
  it would detach the bolt from its source or target.

### Thin HDR mesh cores can disappear before bloom extraction
- **Symptom:** a custom-shader mesh has a white-hot HDR core, yet produces no
  bloom while larger particle sprites in the same scene do.
- **Cause:** the bloom target is quarter-resolution. Sampling the full-size
  scene only once per quarter-resolution fragment can miss a one- or two-pixel
  highlight, so it falls below threshold before the blur chain begins. HDR
  storage and Vulkan blending are not at fault in this case.
- **Rule:** the bright prefilter must gather its whole 4×4 full-resolution
  source cell before thresholding. `bloom_bright.fs` retains the brightest
  HDR sample for thin emitters. Do not compensate by making every mesh core
  wider or raising a per-effect halo. The firefly guard is no longer this
  shader's energy cap — see the next two entries.

### A hard energy clamp makes "glow harder" silently do nothing
- **Symptom:** raising a particle's `emissiveBoost` (or a mesh core's HDR
  value) past a certain point changes the frame not at all. Every knob above
  that point is inert, so tuning turns into guesswork about which knob is
  broken.
- **Cause:** `bloom_bright.fs` cut each pixel's contribution with a hard
  `length()` clamp at 4.0. Past the cap the derivative w.r.t. input brightness
  is exactly zero, and a flat response is indistinguishable from a
  disconnected uniform.
- **Rule:** shape a ceiling, never cut one — `out = e * M / (M + e)` is
  asymptotic to `M` and strictly increasing everywhere, so more emissive always
  reads as more bloom. Isolated fireflies belong to the Karis-weighted first
  downsample (`bloom_downsample.fs`, `u_karis`), which can tell a one-texel
  spike from a genuinely bright core; a per-pixel prefilter cannot, which is
  why it had to cap everything. Guard: `core/tests/bloom_pyramid_contract_test.c`
  asserts strict monotonicity, which a clamp cannot satisfy.

### An upsample chain that overwrites throws the whole pyramid away
- **Symptom:** bloom reads as a tight halo pasted onto bright pixels rather
  than light radiating from them, and making the pyramid deeper does not help —
  it makes it slightly worse.
- **Cause:** each upsample step wrote its destination instead of blending onto
  it, so the final buffer contained only the *smallest* mip stretched back up.
  Every intermediate level was computed and discarded. Nothing looks broken:
  an overwrite still produces a plausible glow, just the wrong one.
- **Rule:** fold, don't replace — `dst = mix(dst, tent(src), scatter)`. The lerp
  form is self-normalising, so pyramid depth costs no extra energy calibration
  (an additive accumulate would multiply total bloom by the level count).
  The factor must reach the blend equation as the *shader's* fragment alpha
  (`u_scatter`), not as the draw tint: a tint alpha that failed to survive
  vertex-colour plumbing would arrive as 1.0 and silently restore the overwrite.

### A shader missing from CMakeLists does not fail — it falls back
- **Symptom:** edits to a `.fs` appear to do nothing when the game runs from
  the build directory, while the same edits work when run from the repo root.
- **Cause:** shaders are `configure_file(... COPYONLY)`'d one by one, and
  `bloom_downsample.fs` / `bloom_upsample.fs` had never been added. `LoadShader`
  on a missing file falls back to raylib's default shader, so the pass keeps
  drawing — as a plain bilinear resize with every uniform gone.
- **Rule:** adding a shader means adding its `configure_file` line in the same
  commit. Same failure shape as the trail shaders (see the comment at that line
  in `CMakeLists.txt`).

### VFX must advance on the engine delta, not GetFrameTime()
- **Symptom:** a headless `--render-vfx` capture differs every run, so any A/B
  measures noise while looking like a clean result.
- **Cause:** `main.c`'s fixed-timestep pin covered only its own `dt`; ~10
  `core/composition/*.inl` accumulators (and the VFX tester itself) re-read
  raylib's wall-clock `GetFrameTime()`.
- **Rule:** simulation reads `TimeFX_RawDelta()`; only perf counters and
  frame-budget gates keep `GetFrameTime()`. Full write-up, including why a
  fixture can look deterministic purely because it has finished:
  `ENGINE_LANDMINES.md` — "A fixed timestep that only pins the LOOP".
  Guard: `core/tests/frame_delta_determinism_test.c`.

### Culling cannot carry a closed volume's optical-interface identity
- **Symptom:** the ShieldShell's far wall rendered as a colourless dark shape,
  and its ground line drew as a BLACK rim — extra coverage with zero radiance.
- **Cause:** the shell selected its back and front interfaces by changing cull
  state around separate body draws. The emission scope could inherit one face,
  so the far wall received the body pass — which only takes light out — but no
  glow. The contact term still raised that wall's alpha
  (`contact * u_contactAlpha`), while its matching `contactGlow` did not run.
- **Rule:** for a closed transparent volume, disable culling in *every* optical
  pass and classify the fragment with `gl_FrontFacing`. Culling is render state,
  not an interface argument; fragment-facing is local to the submitted surface.
  Keep the state changes batch-flushed on both sides. Guard:
  `core/tests/shield_shell_test.c` requires one explicitly two-sided submission
  in each pass and `gl_FrontFacing` in the shader.

### A partial render-texture blit lands in the wrong rows
- **Symptom:** the soft-depth snapshot reported the scene 0.35–1.5 m too far
  away whenever the copied region was smaller than the frame; consumers compared
  against the wrong row of the floor.
- **Cause:** a negative source height mirrors the block, so the block also has to
  be written at its mirrored destination `(H - y - h) / D`. `y / D` is right only
  for a full-frame region — the only region it had ever been used with.
- **Rule:** full write-up in `ENGINE_LANDMINES.md` — "Blitting a SUB-RECTANGLE
  between render textures needs the mirrored destination". Guard:
  `core/tests/soft_depth_region_test.c`. Diagnostic worth reusing: swap the
  partial region for a full-frame one; if the picture changes, the bug is in the
  region plumbing, not in what the consumer computes.

### Appending an override to tuning.cfg does nothing if the key is already there
- **Symptom:** an A/B on `postfx_hue_restore` produced byte-identical frames at
  0.0, 0.5 and 1.0, which "proved" the tone map was not involved. It was.
- **Cause:** `Tuning_RegisterFloat` reads the config with `FindKeyValue`, which
  takes the FIRST match. `tuning.cfg` already contained
  `postfx_hue_restore = 0.5`, so every value appended at the end was dead text.
  Forcing the branch in the shader instead changed 11428 pixels, which is what
  exposed the no-op.
- **Rule:** before an A/B on a tunable, grep `tuning.cfg` for the key and EDIT
  the existing line — never append. Two lines with the same key is a silent
  no-op, not an error. Related and already recorded: persisted overrides survive
  sessions and silently rescale what you are looking at, so read the whole file,
  not just your own key. This machine's `tuning.cfg` also pins
  `postfx_hue_restore = 0.5` where §12.1 documents a shipping default of 0.6 —
  every local measurement is at 0.5.

### A staleness guard that counts core/tests/ cries wolf
- **Symptom:** `render_vfx_matrix.sh` refused to run, naming a `_test.c` file as
  making `./build/wuxing` stale, every time a regression test was added next to
  a fix.
- **Cause:** the guard globbed `core/**/*.c`. `core/tests/*` links nothing from
  the game — `run_core_tests.sh` compiles each suite standalone.
- **Rule:** a freshness guard must cover exactly the sources that go into the
  artifact it protects. One that fires when nothing is wrong is one people learn
  to route around, which defeats it. Fixed by excluding `core/tests/`; the guard
  was re-verified to still fire on a real source change.

### bloom_scatter = 1 means "no near halo at all", and it looks like a hard edge
- **Symptom:** every emissive silhouette cliffed straight from background to its
  rim value in ONE pixel. Measured on ShieldShell: 20 rows outside the rim read
  86,86,86,85,...,88,88 — a perfectly FLAT lift, then 252. Bloom was clearly on
  (setting intensity 0 → 0.35 → 1.5 moved that floor 77 → 87 → 127), so "bloom is
  broken" was not the shape of it: bloom was contributing a uniform veil and no
  gradient.
- **Cause:** the upsample folds each level into the one above with
  `dst = mix(dst, tent(src), scatter)`. At `scatter = 1.0` that is
  `dst = tent(src)` — the finer, sharper level is REPLACED, at every level, so
  the pyramid collapses to its coarsest mip. `BLOOM_SCATTER_DEFAULT` is 0.65 and
  `tuning.cfg`'s own comment says "0 = chỉ quầng sát lõi, 1 = chỉ màn sương rộng
  nhất. Sweep 0.4 -> 0.8" — the persisted value was 1.0, outside its own
  documented range, changed 0.65 → 1.0 in a commit titled "update lut".
- **Rule:** a missing near-field glow is a SCATTER symptom, not an intensity or
  threshold one — raising intensity just makes the flat veil brighter, which is
  how this hid. Scan luminance outward from the silhouette before touching any
  bloom knob: flat means the pyramid collapsed, a ramp means it is working.
  Restoring 0.65 gave a monotone 87 → 203 ramp over 20 px.
- **Consequence to remember:** this is a GLOBAL setting. `BRIGHT_BACKGROUND_VFX_SPEC.md`
  §11b's measured baselines were all taken at scatter 1.0 and are stale; FLAME
  VOLUME alone moves 80677 pixels by more than 4/255. Effects with no
  above-threshold emission (IMPACT DUST, SMOKE COLUMN) are pixel-identical.

### The final bloom composite is part of the pyramid
- **Symptom:** visible 4-pixel stair-steps along bright curved silhouettes once
  `bloom_scatter` was restored — "hạt hạt pixel".
- **Cause:** `bloomTex` is quarter-resolution and the composite magnified it 4x
  with one bilinear tap, which reconstructs as piecewise-linear patches kinking
  on a 4-pixel grid. Invisible while the pyramid was collapsed (no detail to
  alias), visible the moment the near halo came back.
- **Rule:** full write-up in `ENGINE_LANDMINES.md` — "Compositing a QUARTER-RES
  buffer with one bilinear tap". Guard: `core/tests/bloom_pyramid_contract_test.c`
  now rejects the single-fetch composite and requires `u_bloomTexel` to come
  from the live target. Confirmed to fail on the pre-fix shader.
- **Corollary worth remembering:** fixing one thing can EXPOSE a latent defect
  downstream. That is not evidence the fix was wrong — check whether the newly
  visible artifact predates it before reverting anything.

### MSAA cannot reach an offscreen render target — the game had NO anti-aliasing
- **Symptom:** every geometric silhouette landed with binary coverage. Measured
  on the ShieldShell, the last background pixel reads 188 luma and the shell's
  first pixel 252 — a +64 step in ONE pixel, with a perfectly smooth bloom ramp
  on either side of it. That crease is what reads as "the boundary is not
  smooth", and it is not any effect's fault: the map's own ellipse staircases
  identically.
- **Cause:** two things at once. `main.c` never set `FLAG_MSAA_4X_HINT` — and it
  would not have helped, because the hint applies to the WINDOW's framebuffer
  while the scene rasterises into ScreenDistort's offscreen HDR target. A bright
  thin curve on a dark background is the cruellest case for it, which is why a
  shell rim made a renderer-wide gap look like a shell bug.
- **Rule:** before blaming an effect for a hard edge, zoom on unrelated geometry
  in the same frame. If the map staircases too, the gap is the renderer's.
  And remember which framebuffer a config flag applies to: an offscreen target
  needs its own multisample attachment and resolve, or a post-process resolve.
- **Fix taken:** FXAA on the tone-mapped composite (`core/shaders/fxaa.fs`, one
  extra pass and one LDR target). `postfx_fxaa = 0` restores the old output
  exactly — with it off the composite still draws straight to the swapchain, so
  the A/B is against the real previous path, not a second code path. Guard:
  `core/tests/fxaa_pass_test.c`. A true MSAA HDR target remains the better fix
  and belongs to the renderer module.

## Selecting BLEND_ALPHA_PREMULTIPLY does not make a source premultiplied (20/08/2026)

- **Symptom:** an effect swapped from additive to premultiplied comes back BRIGHTER, with
  `darken%` at 0.0 on every background instead of appearing where it was 0.
- **Cause:** `BLEND_ALPHA_PREMULTIPLY` is `(ONE, ONE_MINUS_SRC_ALPHA)` — unlike the other two
  blends, it does not apply alpha for you. A straight source handed to it is scaled by
  `1/alpha`, which blows out every soft edge.
- **Rule:** the blend state and the source's output formula are ONE decision. Shader
  producers carry it in a uniform and pick the matching resolver; fixed-function producers
  need the blend, the vertex tint (`VC_Premultiply`) AND the sheet (`(a,a,a,a)`, not
  `(255,255,255,a)`) all premultiplied. Only particle sites are genuinely one line.
- **Full write-up, including how to tell this apart from a real blend-law result (look at the
  DARK background) and the two migration corollaries:** `ENGINE_LANDMINES.md`, same title.
### Angle-only transparency makes a shield's window visibly concentric

- **Symptom:** a bubble shield has a technically transparent centre, but it reads as a perfect circular hole surrounded by a uniform band.
- **Cause:** its opacity/window mask is derived only from `N·V` (Fresnel or path length), which is radial by construction on a sphere.
- **Rule:** reserve `N·V` for rim/reflection and broad optical depth. Modulate the window with a low-frequency, surface-anchored thickness field; use a seam-safe domain for spherical UVs and a shared `fbm3`, not independent sine bands or a view-space noise field.

## When the path is ANALYTIC, the fix for sub-pixel strokes is not a wider strip — it is leaving geometry (24/08/2026)

**Symptom.** `VFX_ComposeRuneCircle` rendered as an orange wireframe: rings
broken into dashes, glyphs an unreadable smear, the whole thing crawling as it
turned. A pixel scan of the capture put every stroke at 1–5 px, most at 1–3.
On a white plate it measured `cover%` 0.71 against 1.24 on black — the
silhouette was losing 46% of itself to the background.

**Cause.** The same sub-pixel-geometry trap as "A strip thinner than a pixel
renders as DASHES" above, but reached from the other direction: nothing here
was tapering, and no camera move was needed. The strokes were authored thin —
`halfWidth = radius * 0.016` — and a ribbon is geometry, so a triangle narrower
than a pixel is hit or missed, never partially covered. The screen-space width
floor that fixes the trail case would have worked, and would also have been the
wrong tool, because **this path was a circle**. 28 `DrawRibbonStripEx` calls,
~8k vertices and 28 forced batch flushes per frame were being spent to trace
something `cos`/`sin` gives in closed form, and every one of those vertices
inherited the rasteriser's binary coverage.

**Rule.** Before flooring a ribbon's width, ask whether the path has a closed
form. If it does — a circle, an annulus, a polygon, a disc — submit ONE quad or
annulus and compute the shape in the fragment stage against `fwidth`. Analytic
coverage has no sub-pixel floor to work around: a band narrower than a pixel
widens to the pixel and dims by exactly the ratio it widened by, so it reads as
a faint continuous line instead of a bright broken one, at any distance, with no
MSAA and nothing to tune per camera. `core/shaders/rune_circle.fs` `Band()` is
the two-line version; `vc_shock_ring.inl` was already the reference for the
one-`rlBegin`, one-shader annulus. Measured after the move, warmup 90:
`cover%` 7.46 dark / 5.50 white (was 1.24 / 0.71), `absvar` 55.7 / 26.6 (was
26.4 / 13.4), 28 draws → 2.

Ribbon stays correct for paths that are genuinely dynamic — a trail from motion
history, a bolt, a body. It is the wrong primitive for a shape you can write
down.

## A gaussian on a CLAMPED distance is 1.0 across the whole clamped side (24/08/2026)

**Symptom.** The first rune-circle shader draft painted its entire quad as a
flat orange square — corners included — with the intended circle sitting inside
it. `cover%` read 15% and was identical on every background, which looks like a
pass until you notice `detail` had fallen from 0.66 to 0.056.

**Cause.** The halo was built as `exp(-(max(r - k, 0.0) / w) * (max(r - k, 0.0) / w))`,
read as "a skirt starting at `k` and fading outward". It is not. On the clamped
side the numerator is exactly zero, so the exponent is zero and the term is
**1.0 everywhere over there** — a flood with no shape at all. The inward-facing
skirt written that way therefore covered every fragment outside its centre,
which is the entire rest of the quad.

**Rule.** A falloff needs a two-sided bell: `x = (r - k) / w; exp(-x*x)`. Reach
for `max(..., 0.0)` inside a gaussian only when you actually want the clamped
side SOLID, and say so in a comment when you do. And on a single-quad effect,
carry a `rim` guard — `1.0 - smoothstep(a, b, r)` multiplied into both coverage
and emission — so no term can reach the polygon boundary no matter how it is
later retuned; a straight edge drawn across a glow is the one artefact this
primitive can still produce. Pinned as arithmetic, not as a string, in
`core/tests/rune_circle_quality_test.c`.

## An effect that is uniformly hot has no internal contrast left to read (24/08/2026)

**Symptom.** Driving the whole rune circle bright to make it "glow" raised
`cover%` to 15% and stable across backgrounds, and simultaneously destroyed it:
`detail` 0.66 → 0.056, `darken%` 0.0 on every plate including white, `absvar`
62.9 dark → 5.9 white. Visually a luminous smear with the rings still nominally
present inside it.

**Cause, two halves.** Emission can only ADD, so an effect that is hot
everywhere has no way to be darker than bright scenery anywhere, and measures as
absent on it (`BRIGHT_BACKGROUND_VFX_SPEC.md` §5.7). And on a dark background,
uniform brightness is uniform: the internal structure that made the effect
legible was gone even where the effect was clearly visible.

**Rule.** Split the graphic into what is PIGMENT and what is LIGHT, and let only
the second cross the bloom threshold (1.25 HDR luma, `main.c:500`). In the rune
circle that is `line` (keylines, dashes, star — hot, blooms) against `mark`
(the runes — occluding pigment that only flares when a travelling head passes
over it). Two corollaries found while tuning it:
- **Nothing crossing the bloom threshold means every "glow" on screen is
  hand-painted, and a dim orange skirt over black is brown.** The fix for a
  muddy halo is usually to make the source bright enough for the post chain to
  spread it, not to widen the skirt.
- **The emission pass's own coverage is a free axis on dark backgrounds.**
  Premultiplied blending is `(ONE, ONE_MINUS_SRC_ALPHA)`, so coverage declared
  there bites the destination a second time. Sweeping it 0.30 → 1.00 moved
  `darken%` on white from 2.9% to 15.4% and `absvar` from 17.7 to 26.6, while
  the dark-plate figures did not move at all.

## `fbm2(vec2(atan(...), r))` prints a hard radial seam — and a WRAPPED phase used as a noise offset pops (24/08/2026)

**Symptom.** Two separate discontinuities showed up the moment the rune circle
grew noise fields. One is static: a straight radial line down one side of the
disc, through every layer that read the field. The other is periodic: the whole
field jumping, once every several seconds, with nothing in the animation to
explain it.

**Cause.**
1. `atan(y, x)` jumps by 2π at its branch cut, so an angle used directly as a
   noise coordinate is discontinuous there. The field is fine everywhere else,
   which is why it reads as "a seam" rather than as "the noise is broken".
2. Every rotating phase in this effect is folded to `[0, 2π)` on the CPU, which
   is correct and necessary — `u_time` reaches four digits in a match and
   `fract()` cannot recover precision lost before it. But a folded value used as
   an **additive offset into a noise DOMAIN** (`fbm(vec2(a, r + u_flow.y))`)
   steps by a whole period every time it wraps. Folding fixed the precision and
   introduced a pop.

**Rule.**
- Walk the angle around a **circle** in the noise domain and put the radius on a
  third axis: `fbm3(vec3(cos(a), sin(a), r * k) * scale)`. The path is closed, so
  there is nothing to seam. `ground_aura.fs` already did this and says why —
  reuse it rather than rediscovering it. When the field needs no radial
  structure at all (radial rays), a periodic 1-D value noise on a lattice whose
  index `mod()`s is two hashes against fbm3's twenty-four.
- Drive a noise domain with `sin(wrappedPhase)`, never the wrapped phase itself.
  It is bounded and continuous across the wrap. For erosion this is also the
  better look: a field that breathes back and forth beats one that crawls.

## "Bright core, coloured rim" is three terms off one distance, not a brighter colour (24/08/2026)

**Symptom.** The rune circle's strokes were bright, correctly hued and
antialiased, and still read as clean vector art rather than as filaments of
light. Raising the emission made them a brighter flat orange, then a flat
yellow, then white — never a glowing line.

**Cause.** Every fragment of a stroke had the same colour and the same
intensity. A real filament does not: its centre has run out of colour, its
shoulders still have it, and there is a wash of hue around it that the centre is
throwing off. One coverage value cannot express any of that.

**Rule.** Take three terms off the single distance you already computed —
coverage, a centreline weight (`cov * prof^3`), and a wide soft aura at ~3.5x
the half-width that is NOT counted in coverage. Then spend most of the emission
budget on the centreline term and let the tone map do the desaturation: an
intensely bright saturated colour whitens on its own past ACES, so the colour
ramp only has to finish the job. `Band3()` in `core/shaders/rune_circle.fs`.
Deriving the core from a second, narrower `Band()` is the obvious alternative
and is wrong — a narrower band is itself sub-pixel on every thin stroke, so the
core disappears exactly where it is most wanted.

## A coverage-only pigment plate is free on a dark background and decisive on a bright one (24/08/2026)

**Symptom.** The rune circle held its silhouette across backgrounds (`cover%`
within 15%) but `darken%` on the white plate sat at 2.4%, i.e. it was effectively
pure added light there — the runes floated as isolated marks with nothing under
them.

**Cause.** Everything in the composition was either a stroke or a glow. Strokes
are thin by definition, so the total area able to attenuate bright scenery was
tiny no matter how opaque each stroke was.

**Rule.** Give a ground-plane effect a soft disc of elemental pigment in
**coverage only** — no emission term at all — torn by whatever field already
textures its interior. On a night arena it is dark-on-dark and costs nothing
measurable; on stone or snow it is what the inscription sits on. Measured on the
white plate: `darken%` 2.4% → 56.6%, `absvar` 12.0 → 18.3, `|d|` 0.108 → 0.167,
with the dark-plate figures unchanged. Cheapest bright-background win found so
far, and it applies to any decal-like effect, not just this one.

## A flat quad on the ground is not "on the ground" — it z-fights it, then disappears into it (25/08/2026)

**Symptom.** On grass, the rune circle showed a stipple band straight across the
inscription; on rolling ground most of the circle was simply gone, leaving two
unrelated-looking arcs.

**Cause.** One quad at the caster's Y is COPLANAR with the terrain, and terrain
is not a plane. Two failures from one cause: where the depth values agree to
within precision the two surfaces z-fight, and where the ground rises even
slightly above the quad's plane the depth test hides that part of the circle
outright. Neither is visible in the `render_vfx_matrix.sh` captures, because
`WUXING_VFX_BG` skips `MapManager_DrawActive` — there is no receiver in that
harness to fight with. `WUXING_MAP=<name> WUXING_VFX_DAYLIGHT=1
WUXING_VFX_TOPDOWN=1 --render-vfx <i>` is the combination that reproduces it
headlessly, and it should be run for anything that lives on a surface.

**Rule.** Tessellate and drape: a grid mesh whose vertices take the ground's
height DIFFERENCE from the centre (never its absolute height — that would drag a
deliberately airborne circle to the floor), lifted a few cm along the normal.
Keep the texture coordinates on the flat grid index so the pattern does not
stretch where the ground does; the circle is a projection, not a decal painted
on a curved surface.

**And the guard that is easy to miss:** `MapManager_GetGroundHeightAt` answers
`0.0` when there is no map or the map has no height hook, and 0.0 is a perfectly
plausible height. Draping on it teleports every circle to y = 0 on the flat
arena and in the headless harness. Gate on
`MapManager_SampleGroundSurfaceAt(...)`, whose **return value** distinguishes "no
data" from "height is zero"; only its bool carries that information.

## A per-frame cost that was really a defect one layer down (25/08/2026)

**Symptom.** Draping the rune circle over a 7x7 height grid — 49 samples a
frame, deliberately matched to the budget `vc_ground_wave.inl` had already
settled on — cost about **6 ms of CPU per frame** on VERDANT_PATH.

**Cause.** `MapManager_GetGroundHeightAt` bottoms out in raylib's
`GetRayCollisionMesh`, which tests the ray against every triangle of the terrain
mesh — 232-292 µs per sample on VERDANT_PATH's 7,938-triangle island.

**What was built first, and why it was the wrong repair.** This file grew a
round-robin cache: a 4-slot LRU keyed on centre and radius, six samples a frame
while seeding, one a frame after, flat on a miss. It worked — 6.0 ms/frame down
to 0.2 — and every line of it was answering the wrong question. The defect was
in the query, one module down, and fixing it there
(`MapGroundLookup`, ENGINE_LANDMINES.md 21: 232-292 µs → ~0.59 µs, verified
identical on 4,096 probes) deleted the cache, the LRU, the seeding schedule and
their whole class of staleness bugs, and made `vc_ground_wave.inl`'s 48-sample
ration obsolete at the same time.

**Rule.** When a VFX has to ration a shared engine query to stay in budget, cost
the query itself before building the ration. A ~90-line cache in one consumer
and a one-line comment telling the next consumer to do the same is what a
missing index looks like from above. The tell here was that a SECOND consumer
independently arrived at the same workaround — that is not two effects being
expensive, that is one query being wrong.

## Immediate mode transforms BOTH position and normal on the CPU — pass them through untouched (25/08/2026, corrected 26/08/2026)

**Symptom.** ENERGY ORB, drawn with `aura_shell.fs` — a shader whose whole job
is a fresnel rim — had **no visible rim at all**, at any `rimStrength`. It read
as a flat mottled ball. `detail` 0.062, `absvar` 21.3.

**Cause.** `MyBeginMode3D` calls `rlPushMatrix()` in `RL_MODELVIEW`, which arms
rlgl's `transformRequired`, so `rlVertex3f` AND `rlNormal3f` both transform on
the CPU (rlgl.h:1529/1612). Every attribute of an immediate-mode draw therefore
arrives **already in view space**, and `matModel` is that same view matrix — so
`VS_FinalOutput` applies it a second time to both. `aura_shell.vs` did exactly
that, and the fragment stage then used `normalize(viewPos - fragPosition)`,
subtracting a doubly-transformed view-space point from a world-space camera.

**Rule.** For immediate-mode geometry: pass position and normal through
untouched, and take the view vector as `normalize(-fragPosition)` — in view
space the camera is at the origin, so `viewPos` must not appear at all.
`glass_shell.vs` and `core/trails/shaders/trail_volume.vs` both do this; the
latter carries the full derivation.

**THIS ENTRY SHIPPED WRONG FOR A DAY, and how it went wrong is the useful part.**
The first version said position passes through but the normal still needs
`matModel`, on the reasoning that rlgl transforms vertices but not normals.
That is false — `rlNormal3f` transforms too — and the tree already contained a
dedicated regression test proving it, which I did not look for:

    third_party/vulkan/tests/rlvk_visual_test.c, scenario `imm_normal`
        raw vertexNormal      -> view * N          (delta 0.002)
        matModel*vertexNormal -> view * view * N   (delta 0.005)

Three guesses were made about this space question and two were wrong, each
producing a smooth plausible gradient rather than anything that looked like a
bug. **Before reasoning about which space an attribute is in, grep the tests for
one that already measures it.** `imm_normal` is that test, and
`trail_volume.vs` is a 40-line write-up of the same finding sitting in the tree
the whole time.

**And use §9's prescribed probe when there is no test.** Rendering
`fract(length(fragPosition))` settles it in one capture: the gradient is
CONCENTRIC with the silhouette if the space is view (minimum = nearest the
camera) and an OFF-CENTRE crescent if it is world. Two things that probe needs:
keep the output below the 1.25 bloom threshold or the post chain smears one
region into another, and never encode the answer as a NUMBER — ACES plus grade
makes a numeric readout unrecoverable, while a threshold or a shape survives.

### Surface mode does not define vertex space

**Symptom.** The surface-output fixture showed a strong diagonal dark band on
its Alpha sphere while the premultiplied and additive spheres looked flat. It
resembled a broken Vulkan shadow, but `shadow_pipeline` passed and `imm_normal`
measured the real cause: `DrawCoreSphere` is immediate-mode, so its normal already
arrives as `view * N`; the shared mesh vertex path applied `matModel` again.
The fragment stage also dotted that view-space normal with a world-space sun.

**Cause.** Blend/output (`BODY`, `EMISSION`, `PREMULTIPLIED`) and geometry input
space are independent contracts. The first surface-aware material API encoded
only the former and silently assumed mesh input.

**Rule.** Opt-in `EffectMaterialVFXOutput` must declare `geometryMode`. Use
`EFFECT_MATERIAL_GEOMETRY_IMMEDIATE` for `DrawCoreSphere`, raw `rlBegin` and
procedural immediate builders; use the zero-default `MESH` mode for DrawMesh.
The opt-in fragment path keeps normal, view vector and `u_lightDirView` in view
space. Do not patch rlvk's normal delivery: `imm_normal` proves it is correct.
Guard: `material_output_contract_test` plus Vulkan `imm_normal` and
`shadow_pipeline`.

### Hue preservation belongs before compositing, while emission is isolated

**Symptom.** After the normal-space fix, the Alpha sphere shaded correctly but
the 2.2x HDR Premultiplied/Additive spheres still became pale cyan. The input
blue `(70,135,255)` reached per-channel ACES as roughly `(0.60,1.16,2.20)`;
independent channel compression collapsed their separation toward white.

**Cause.** The old full-screen hue restoration knew only
`background + emitter`. Treating that sum's ratio as the emitter hue pulled
channels below a bright background and fabricated occlusion, so it correctly
ships disabled. The surface-aware material path had not implemented the safe
stage identified by that investigation: before compositing, while emission is
still isolated.

**Rule.** Only the opt-in EffectMaterial permutation defines
`VFX_TONEMAP_SAFE_EMISSION`. Additive preserves its isolated emission;
premultiplied preserves the complete `body * coverage + emission` source rather
than correcting emission and then invalidating that correction by adding body.
Both retain the source ratio through the known ACES curve without modifying its
peak bloom energy; fixed resolvers, decals and legacy VFX keep their arithmetic.
Keep its ACES constants synchronized with `post_process.fs`. Guard:
`material_output_contract_test` mirrors the fixture hue/gain numerically and
`material_vfx_runtime_test` verifies that only the opt-in loader selects it.

### A shared tone-map helper does not migrate a custom producer

**Symptom.** The surface-aware EffectMaterial probe retained its blue hue, but
applying the same full inverse-ACES correction to MAGIC Trail made it worse:
the broad orange-red density ramp became a flat saturated neon band.

**Cause.** `VFX_TonemapSafeHDR` being visible to a shader changes no output by
itself. EffectMaterial activates it through a shader permutation; the trail
uber-shader uses uniform-selected passes and continued to call its fixed
BODY/EMISSION arithmetic. More importantly, a ribbon is not a uniform emitter:
most of its area is the colour-bearing carrier and only its dense crest is HDR
excess. Correcting the entire source forced every density level toward the same
display hue and erased the colour roll-off that supplied its internal depth.

**Rule.** Migrate each non-EffectMaterial producer explicitly at its last
isolated-radiance boundary, and preserve its sub-threshold carrier. MAGIC Trail
sets `u_tonemapSafe` from `VFX_CONTRAST_MAGIC`, builds
`colour * gain * coverage`, and blends toward `VFX_TonemapSafeHDR` only by the
HDR-excess fraction `(peak - 1.25) / peak`. Its additive branch submits that
completed radiance with unit source alpha, while its premultiplied branch
retains coverage for destination attenuation. Every other trail profile sends
zero and keeps the old resolver path. This restored the recorded warmup-90
baseline exactly on white (`darken 81.0%`, `absvar 8.6`) and warm
(`39.6%`, `19.5`). Guard: `magic_trail_tonemap_test` pins the preset, C-to-GLSL
wiring, threshold gate and the shipped 1.90-gain ACES arithmetic.

## A rim cannot be brighter than a body that is already at the top of the range (25/08/2026)

**Symptom.** With the space bug above fixed, ENERGY ORB *still* had no rim.

**Cause.** `col += u_glowColor.rgb * fresnel * u_rimStrength * 0.5` adds the
element's glow hue on top of a body already mixed toward that same glow, on a
material whose coverage floor holds alpha near constant. Both are saturated
warm and both are near the top of the tone map's range, so the rim added more
of a hue the surface already had, at a value ACES could not separate. Pushing
`rimStrength` does nothing, which is the tell.

**Rule.** A rim is VALUE contrast, not extra hue. Make room for it by dropping
the body — the orb's base went to 0.30 of the material colour on the sphere
path and `detail` went 0.062 → 0.174, `absvar` 21.3 → 42.5. Same lesson the
rune circle paid for from the other direction ("an effect that is uniformly hot
has no internal contrast left to read"); this is its mirror image, and both say
spend the budget on contrast rather than on brightness.

## A pass GATE that copied its sibling's rule — trail-only particles rendered as nothing (28/08/2026)
`VFX_ComposeConvergeMotes` is authored as trail-only threads
(`render.trailOnly = 1`: no head billboard, the ribbon IS the effect). The
headless capture showed the core glow and **not one thread** — not dim, not thin,
absent — while the particles existed, their trail history filled, and the ribbon
pass was sitting ready to draw them.

- **Cause.** `main.c` runs the emission pass only when
  `ParticleSystem_HasAdditiveParticles()` says there is something in it, and that
  predicate carried `&& !p->trailOnly`. That is the HEAD pass's rule
  (`DrawParticlesLayer` skips a trailOnly particle's billboard) copied into a
  test that also governs the RIBBON pass twenty lines below it, where the same
  particle is the entire content. So the gate reported "no emission particles",
  main.c skipped the pass, and both halves of it went missing.
- **What made it expensive.** Every cheap probe pointed away from the bug. The
  trail draw code was correct, `trailStepTime`/`trailLength`/history were
  correct, and turning `trailOnly` OFF made the arcs appear — which reads as
  "trailOnly is broken" and invites a rewrite of the ribbon path. The thing that
  named it was instrumenting the ribbon loop and finding it **never ran**: zero
  iterations, no particle with `trailLength > 0` ever reaching it, because the
  whole pass above it was never entered.
- **Rule.** A predicate that decides whether a PASS RUNS must admit everything
  that pass DRAWS — check it against every draw loop inside the pass, not just
  the first one. A per-particle skip inside a loop makes one particle invisible;
  the same expression in the gate makes the entire layer invisible, and the
  symptom is indistinguishable from "the effect was authored wrong". Guard:
  `core/tests/trail_only_emission_test.c` sweeps every mode combination and fails
  if the gate rejects anything the ribbon pass would draw. The comment above the
  predicate had already warned that a mode missing from it "is never drawn" — a
  paragraph did not stop it; a test now does.

## A shell primitive that STANDS ON the ground cuts itself in half when it floats (28/08/2026)
`VFX_ComposeShieldShell` is the engine's refracted-glass sphere, and the
re-scored charge converge used it as the ball the threads are drawn into (it has
since moved to `VFX_ComposeFlowShield`, which is lit throughout — the lesson
below is about the shell primitive and still stands for any caller of it). It rendered with a hard
bright ellipse straight across its middle and a dull, flat lower half — a cut
sphere, not a glass ball.

- **Cause, two of them stacked.** The shell's `pos` is a GROUND POINT: it lifts
  the sphere by half its radius and leaves the bottom quarter buried, because its
  first job was a bubble around a character's feet. And its depth term does two
  things at once — it draws the bright terrain-CONTACT band, and it rejects the
  far wall wherever the scene is nearer. Both are right for a bubble on the floor
  and both are wrong in mid-air: the contact band has no surface to sit on, and
  the far-wall rejection leaves a seam with nothing to explain it.
- **The trap in the fix.** `shield_shell_depth_enabled = 0` removes both, and it
  is a GLOBAL tunable — it would take the contact band away from the ground
  shields too, which is most of what makes those read as standing on terrain. A
  floating shell and a ground shell can be alive in the same frame.
- **Rule.** Whether a shell rests on something is a property OF THE SHELL, not of
  the scene: `VFX_ShieldShell_SetGroundContact(handle, false)` (default true, so
  no existing caller changed) zeroes that shell's contact strength, contact alpha
  and depth term inside the per-shell uniform loop. And a caller that wants the
  sphere CENTRED on a point must hand the shell `centre.y - radius *
  SHIELD_BURIED_LIFT`, reading the shell's own macro rather than copying 0.5 —
  every .inl lands in one translation unit, so it compiles against the real value
  instead of silently disagreeing with it.

## Timing an orbital effect in SECONDS breaks it at every other scale (28/08/2026)
The re-authored converge (arcs orbiting a hot core, `vc_converge_motes.inl`) was
tuned at the 1.5 m fixture: an 8-point ribbon at 0.16 s per point drew a clean
120° arc. At the 0.5 m the taiji core test calls it at, the same numbers draw a
**267° closed hoop**, which stops reading as qi being drawn inward at all.

- **Cause.** Under `FORCE_GRAVITY_POINT` (a = strength/(dist+1)) the orbit rate
  goes as sqrt(pull/(r(r+1))), so a small converge turns several times faster
  than a large one. Every duration authored in seconds — ribbon span, lifetime,
  drag — therefore means a different SHAPE at every radius. The old ballistic
  version had the same class of bug hidden inside a test that asserted "flight
  time is scale-invariant" against a constant-acceleration model the engine does
  not implement.
- **Rule.** When motion comes from a force field, author durations as fractions
  of that motion's own period, not as seconds: compute the orbital period once
  and express ribbon span (0.30 turn), lifetime (0.55–0.85 turn) and drag (1.4
  per turn) against it. Then the tell reads identically at 0.3 m and at 3 m, and
  a test can sweep the scale range and assert the swept ANGLE does not move —
  `core/tests/converge_motes_test.c`, which is what caught the 267°.

## A dim preset's SHAPE with a bright instance: lift the copy, never the row (28/08/2026)
The charge converge wants `TRAIL_PRESET_BACKDROP`'s geometry — the widest swept
recipe there is, 1:10 half-width against travelled length — but BACKDROP is
authored as a DIM underlay meant to sit behind another trail, so alone it is grey.

- **The wrong fix, and why it is tempting.** Raising `hdrGain` in the shared row
  is one number and makes the effect look right immediately. It also changes
  every other consumer and every fixture that MEASURES BACKDROP: this repo has a
  recorded bright-background figure for it (TRAIL BACKDROP 98.3% → 0.0% on white,
  ENGINE_LANDMINES.md), which would silently stop describing the thing it names.
- **Rule.** A trail keeps an instance COPY of its preset row, so per-instance
  brightness is available without touching the shared authoring:
  `VFX_TrailSetHdrGain(handle, gain)`. One catch found while wiring it — the
  instance recipe is not enough on its own: each strand ENTITY takes its own copy
  of the material when it is created (`trail_system.c`, the appearance resolve),
  and that copy is what the draw reads, so the setter has to push through to
  `Trail_SetHdrGain` for every live strand. Setting only the composition-side
  recipe compiles, looks correct in a debugger, and changes nothing on screen.

## An effect that ends on a CONDITION needs its fallback timer measured, not felt (28/08/2026)
The charge converge's streamers are supposed to end by ARRIVING at the ball — a
distance test — with a lifetime behind it as a fallback. The owner's report was
that ribbons "biến mất" before reaching it, and they were right: integrating the
shipped launch spread against the shipped attractor showed only **4-35%** of
streamers ever reached the sink. The rest hit the life timer at 1.3-1.9 sink
radii out and vanished in open space, pointing at a ball they never touched.

- **Why nothing looked wrong.** Every number involved was individually sensible —
  a launch a bit under orbital speed, a drag quoted per turn, a life of about
  half a turn — and the arrival condition was right there in the code. What was
  missing was the RELATION between them, which no single value can show and which
  the eye reads instantly as "the effect is broken".
- **The measurement is cheap and the guard is now permanent.** A ~40-line mirror
  of the integrator in `core/tests/converge_motes_test.c` sweeps radius 0.3-3 m
  and t01 0-1 and reports the share that arrive; 0.42-0.60 of a turn scored 4-35%,
  1.2-1.7 scores 95-100%. It is a behavioural test, not a source-string one, and
  it would have failed the day the effect was authored.
- **Rule.** When an effect's exit is a condition (arrival, contact, a threshold)
  with a timer as backstop, the timer is not a look value — it is a claim about
  the motion, and it has to be integrated against that motion. And a second-order
  trap in the same fix: `VFX_TrailSetWidth` scales the WHOLE strip, so tapering a
  ribbon by proximity to its destination thins it while it is still crossing open
  space. Keep such a taper to the last half-radius of the run-in.

## A sparse effect launched by RATE reads as drifting, whatever the paths are (28/08/2026)
The charge converge's four ribbons all moved correctly — right curve, right
speed, arriving at the ball — and the owner's read was still that they were
"bay lượn lờ", floating rather than being cast. Nothing about any single path was
wrong.

- **Cause.** A rate-driven emitter launches independently, so with a population of
  four you are always looking at four ribbons at four unrelated stages of four
  unrelated flights. With hundreds of particles that averages into a texture; with
  four it averages into nothing and the eye reads the absence of a pattern as
  aimlessness. A cast tell has a BEAT — everything appears, everything is drawn
  in, a breath, again.
- **Rule.** Below roughly a dozen elements, drive the population as WAVES: launch
  the whole set at once, spread the directions with a lattice (rotated Fibonacci)
  rather than independent samples — four independent samples clump often enough
  that "from every side" never happens — and clock the next wave off the last
  one's arrival plus a gap. And the part that is easy to get wrong: **flight time
  has to be a property of the WAVE**, not of each element. Birth radius and launch
  speed set the arrival time, so drawing those per element spreads four arrivals
  over more than a full turn and dissolves the beat back into the drifting you
  were trying to remove. One value per wave, jittered a few percent per element.

## "Absorbed" is a CUT, not a wind-down — and reaching the middle needs a capture term (28/08/2026)
Two related complaints about the charge converge's ribbons, both of the form
"they linger": they stopped at the ball's SURFACE rather than going into it, and
after the head was gone the strip kept drifting and fading in open space.

- **The wind-down was the wrong default.** `VFX_Trail_Stop` and `VFX_KillTrail`
  both DETACH and let the strip drain its own history — correct for a weapon
  trail, which would pop if it vanished mid-swing. A ribbon that is ABSORBED is
  the opposite case: it ended because something took it, and the leftover strip
  is exactly the drifting the effect is trying not to do. `VFX_Trail_Extinguish`
  is the immediate cut, and it is only safe paired with a width ramp to nothing
  over the last stretch — cutting a full-width strip pops.
- **The last stretch needs its own rule.** A launch curved enough to look like qi
  keeps sideways speed all the way in, so it swings around the destination
  instead of entering it: at the smallest size NOT ONE streamer reached a target
  a quarter of the ball's radius across. Aiming the launch straighter fixes the
  arithmetic and produces the wheel-of-spokes look that was rejected two rounds
  earlier. The answer is a CAPTURE term — inside ~1.5 destination radii, steer
  the velocity toward the centre at a rate that rises as it closes — so the curve
  lives outside and the destination takes over at the end.
- **Rule.** When an effect ends AT something, decide two things separately: how it
  travels (the look) and how it is taken (the ending). Mixing them makes the
  travel serve the ending and the motion goes stiff. And measure the ending —
  `core/tests/converge_motes_test.c` mirrors the integrator and reports the share
  that actually arrive; it caught the 0% the eye would only have read as "they
  vanish before they get there".
## Bright-background gas needs negative structure and a bounded HDR core (31/08/2026)

- **Symptom:** smoke becomes a flat pale patch, while fire and energy disappear
  into a white or same-hue background even though they look luminous on black.
- **Cause:** additive radiance can only increase the background, and multiplying
  the whole emission field to compensate either clips the carrier white or makes
  bloom replace the material. A single global alpha adjustment cannot preserve
  both body depth and a compact luminous core.
- **Rule:** sample the pre-VFX background luma once per output pixel. On a bright
  plate, strengthen dense extinction while thinning low density, darken the body,
  and attenuate broad emission. Preserve only a front-to-back-integrated,
  reaction-and-density-gated HDR core for fire/energy. Keep the background sample
  outside the ray loop and never use an unattenuated max-along-ray bloom seed.
- **Follow-up symptom:** the volume keeps its silhouette but fire/energy still
  resolves as one uniform white core on both dark and bright plates.
- **Follow-up cause:** a `min()` gate plus a non-zero noise floor labels nearly
  every hot dense voxel as core; a large linear post-loop gain then pushes weak
  neighbouring rays over the bloom threshold too.
- **Follow-up rule:** multiply the independent reaction, density, and detail
  gates, let the detail gate reach zero, and square the bounded front-to-back
  core integral before its modest HDR gain. Broad carrier emission must remain
  sub-threshold on dark backgrounds as well as bright ones.
- **Second follow-up symptom:** once the core became compact, a stable diagonal
  screen-door pattern appeared across smoke, fire, and energy. It was especially
  obvious in the white-hot islands.
- **Second follow-up cause:** MED/LOW raymarch at quarter resolution. Per-pixel
  ray-phase jitter correctly replaced coherent volume bands with decorrelated
  error, but the 4x bilinear enlargement turned each low-resolution error sample
  into a visible block. The old broad clipping had merely hidden the lattice.
- **Second follow-up rule:** keep the full-range jitter (reducing it biases the
  ray integral back toward the shared midpoint), then reconstruct the
  premultiplied low-resolution result with a 3x3 tent before enlargement. Four
  diagonal half-texel bilinear taps implement that tent exactly and add only one
  low-resolution pass; at MED its tap count is 1/24 of the raymarch atlas bound
  and the extra HDR target is about 450 KiB at 1280x720.

## Premultiplied gas passes must write to FBO targets without BLEND_ALPHA (04/09/2026)

- **Symptom:** smoke, fire and energy develop a prominent dark/black fringe or halo
  along their entire perimeter, even over dark blue scenes where smoke should be
  lighter than the background.
- **Cause:** `gas_volume.fs` outputs premultiplied RGBA `(body * a + glow, a)`.
  The intermediate passes in `environment/volumetric/volumetric_gas.c` (`s_raymarchTarget` and
  `s_denoiseTarget`) were rendered under raylib's default `BLEND_ALPHA`.
  The hardware blend unit multiplied RGB by alpha a second (and in denoise, a third)
  time against the cleared target (`dst.rgb = src.rgb * src.a`). When final
  `Volumetric_CompositeVFX` blended with `BLEND_ALPHA_PREMULTIPLY`, the color term
  was nearly zero while alpha subtracted background light (`bg * (1 - a)`),
  creating a dark border.
- **Rule:** intermediate offscreen render target draws that output premultiplied
  data must disable blending via `rlDisableColorBlend()` and flush via
  `rlDrawRenderBatchActive()` before re-enabling (`rlEnableColorBlend()`).
  Guarded by `core/tests/gas_blend_contract_test.c`.

## A CPU simulation shadow is not a mirror when its field or source budget differs (12/09/2026)

- **Symptom:** GPU particles render on one wind trajectory while the CPU copy used
  for collision and arrival events follows another; the discrepancy grows under
  gusts and when many local wind sources are active.
- **Cause:** the CPU wind evaluator used permutation-table Perlin noise and all
  256 vorticles, while the compute shader used hash-gradient noise and silently
  truncated the uploaded list to 16.
- **Rule:** any CPU shadow of GPU simulation must share the observable field
  formula and the complete selected source set. Pin both the numeric field and
  the C/GLSL capacity contract in one focused test. Terrain is part of that
  field: both paths must sample the same baked grid and validity footprint;
  treating a missing sample as Y=0 creates a false cliff at mesh boundaries.
  Guarded by
  `core/tests/wind_system_test.c`.

## A zero restitution receiver is active state, not an empty force layer (13/09/2026)

**Symptom.** Force-field liquid settles correctly on CPU but passes through its
receiver on the compute path when bounce is disabled.

**Cause.** Force-field packing historically discarded every layer whose
`strength` was zero. For `FORCE_RECEIVER_PLANE`, strength is restitution, so zero
means a perfectly inelastic contact rather than a disabled layer.

**Rule.** Filter inactive layers by their own semantics. Always pack receiver
planes, including zero restitution, and keep their post-integration projection
identical across the particle CPU, GPU-shadow and compute paths. Guarded by
`core/tests/liquid_force_field_contract_test.c` and
`core/tests/liquid_receiver_test.c`.

## Central gas injection survives turbulence as a capsule (14/09/2026)

- **Symptom:** a simulated plume has moving internal values but its rendered
  silhouette remains a smooth vertical capsule after raymarching and denoise.
- **Cause:** every pulse deposits density at the exact same world point. Random
  radial velocity and post-simulation noise disturb samples, but the persistent
  density source and its time-integrated footprint remain rotationally
  symmetric.
- **Rule:** distribute overlapping micro-sources around the authored foot and
  inject tangential velocity. Use a low-discrepancy angular sequence so short
  windows cover both horizontal axes while their centroid stays at the requested
  position. Preserve pulse mass and rate; shape diversity must not secretly
  increase simulation load. Guarded by
  `core/tests/gas_plume_runtime_test.c`.

## A baked whole-puff flipbook is a population, not a particle stamp (15/09/2026)

- **Symptom:** particle flame volume becomes a soft orange/yellow slab with a
  broad white centre; individual frames look plausible, but the stable emitter
  loses internal structure and costs excessive fill rate.
- **Cause:** each sprite already contains an entire simulated flame puff. At 68
  concurrent premultiplied sprites, representative centre opacity converges past
  98%, while a near-linear emission gate lets most of every puff add radiance.
- **Rule:** give whole-puff atlases a hard live-count ceiling independent of hot
  tuning values, size the smaller population to keep one connected silhouette,
  and gate emission around authored hot regions rather than the full carrier.
  A pure-flame decoder must derive both mask and radiance from emission alone;
  packed soot/opacity belongs to neither. If a fuel needs smoke, attach a
  separately shaded alpha sub-emitter instead of mixing it into flame output.
  Death sub-emitters must obey their authored metre-scale velocity—never add an
  implicit legacy-scale random burst in the particle system.
  Validate on matched dark and bright plates; particle count alone cannot reveal
  the overdraw. Guarded by `core/tests/flame_volume_optics_test.c`.

## Imported EOO channels are material data, not display RGB (20/09/2026)

- **Symptom:** extracted smoke turns green when drawn as colour, or becomes flat,
  disconnected alpha patches after RGB is discarded.
- **Cause:** the Niagara smoke sheets are channel-packed EOO data rather than
  six-way lightmaps or ordinary RGBA art. In this pack R carries internal light
  detail, G carries transmittance/occlusion, B is unused, and A carries coverage;
  a paired atlas stores signed tangent-space normal XY in RG.
- **Rule:** audit every extracted channel numerically and visually before wiring
  it. Decode `SMOKE_EOO` with its matching `NORMAL_XY` atlas, reconstruct positive
  normal Z, and use the ordinary particle light path. Do not route these sheets
  through six-way lighting and do not reduce them to alpha-only sprites. Guarded
  by `core/tests/smoke_eoo_material_test.c`.
- **Follow-up symptom:** the correct EOO shader code exists and all source-wiring
  tests pass, but the runtime output is still saturated green.
- **Follow-up cause:** a second boolean material selector remained at its default
  on the rendered path, so the shader fell through to ordinary RGBA sampling;
  EOO's dominant G channel then became visible colour. A source-string wiring
  test cannot prove which mutually exclusive decoder actually ran on the GPU.
- **Follow-up rule:** one particle shader must use one numeric material-mode
  selector. EOO smoke is `u_volumeSheet == 3`, reusing the established packed
  material state boundary rather than introducing a parallel boolean. Keep the
  branch before the packed-fire decoder and exclude mode 3 from flame UV warp.
- **Fire variant:** extracted fire uses R as emission, G as transmittance, B as
  unused and A as coverage. It is not the engine-authored `VOLUME` layout where
  G is density and B is self-shadow. Decode it as material mode 4, bind the
  paired `NORMAL_XY` atlas, and derive density as `1-G`. Guarded by
  `core/tests/fire_eoo_material_test.c`.

## A complete default sprite must own its RGB (20/09/2026)

- **Symptom:** the procedural default particle's white core becomes cyan or its
  orange rim becomes yellow/red, depending on the emitter colour; CPU and GPU
  variants disagree in the most visible region.
- **Cause:** the billboard renderer multiplies texture RGB by particle RGB. A
  structured default is a complete material, not a neutral alpha mask, so that
  multiplication destroys its authored white-core/orange-rim hierarchy.
- **Rule:** when no texture and no gradient is authored, retain the default
  sprite's RGB and carry only particle alpha through its lifetime. Explicit
  textures and gradients remain tintable. Apply the same rule before CPU and
  GPU backend submission. Guarded by `core/tests/default_particle_sprite_test.c`.

## A new particle dynamics profile must never silently select an old GPU solver (21/09/2026)

- **Symptom:** a physical profile appears correct in CPU fallback but diverges
  under compute because impulse, mass, drag, wind relaxation, or PD steering
  was not packed into the SSBO/shader.
- **Cause:** adding public configuration data does not add a GPU semantic mirror.
- **Rule:** until every load-bearing term is packed and tested, AUTO profiles
  route to CPU and GPU_ONLY reports `PARTICLE_EMITTER_UNSUPPORTED_MODULE`.
  Guarded by `core/tests/particle_manager_contract_test.c`.

## A motion ribbon samples distance, never frames (22/09/2026)

- **Symptom:** the same moving transform lays a dense, irregular strip at high
  FPS and sparse long segments at low FPS; small per-frame motion is discarded.
- **Cause:** follower history was fed by a sample clock/threshold and replaced
  its newest point every update, losing the fractional travelled distance.
- **Rule:** use `TrailConfig.spacingMeters` and append interpolation points at
  each exact spacing interval. Leave the latest emitted point as the carry,
  never manufacture a zero-length node at rest, and keep `nodeUV` in travelled
  arc length. Guarded by `core/tests/motion_ribbon_trail_test.c`.

## Model fog must compare positions in the same coordinate space (25/09/2026)

- **Symptom:** a nearby character keeps its purple cloth in UNLIT but turns
  pale grey at LOW/HIGH; fog strength changes with the map's world offset.
- **Cause:** raylib can fold the view into `matModel`. The shader compared that
  shader-space position with a world-space camera, making a 4 m ray look 60 m
  long and applying distant blue fog to the character.
- **Rule:** undo the folded view before world-space fog, shadows and VFX light
  calculations. Guard the transform wiring with
  `core/tests/surface_worldspace_test.c` and verify a same-camera HIGH/UNLIT
  capture; source checks alone cannot validate a GPU matrix convention.

## Distant volumetric fog needs ground framing (30/09/2026)

- **Symptom:** haze and god rays disappear at gameplay zoom but emerge far away.
- **Cause:** a camera-distance cutoff beyond the target excluded visible ground
  and local volumes; the 7 m clearance did not follow the projected ground span.
- **Rule:** frame distant atmosphere using horizontal depth behind camera focus
  normalized by the projected ground half-span. Sample local volumes separately
  with a soft focus clearance; preserve near-start profiles. Numeric tests cover
  span scaling, while matched camera captures must validate appearance.

## Smoke column / volume trail mesh must extrude continuously from source (28/09/2026)

- **Symptom:** smoke column (cigarette smoke) or volume trail looks like a static, rigid cylinder or pipe whose skin merely vibrates or slides textures in place, instead of fluid smoke rising and curling away from an emitter.
- **Cause:** initializing a static swept tube path from root to top and only animating UV scroll or vertex noise offsets. Vertex noise oscillates in place around fixed nodal anchors; the mesh itself is not transported.
- **Rule:** for rising smoke columns, extrude mesh nodes dynamically each frame from the source emitter (`node[0]`), advecting node positions along the convective rise velocity vector through fluid zones (laminar -> Kelvin-Helmholtz serpentine wave -> convective turbulent billows). Protect history from stationary follower overwrite with `t->frozen = true` while pushing updated nodal positions into `t->history[k]`. Guard optical depth in `trail_volume.fs` with non-zero chord absorption `pow(d, 0.85)` so central silhouettes do not vanish on bright backgrounds.

## Volumetric depth is axial, while marching distance is radial (30/09/2026)

- **Symptom:** distant fog disappears at gameplay zoom, and thin ground mist
  drops out as the camera retreats.
- **Cause:** the linear scene snapshot contains view-axis depth; using it as
  radial distance reconstructs receivers too close to the camera. Uniform
  intervals also miss sub-metre fog pockets at large view distances.
- **Rule:** divide axial depth by the ray/view-forward dot product, then use
  receiver-concentrated intervals with their actual lengths for optical integration.

## Keep shaft illumination separate from fog density (30/09/2026)

- **Symptom:** patterned haze creates glowing columns with cool fog mixed into rays.
- **Cause:** an authored canopy pattern modulated both fog extinction and lighting.
- **Rule:** keep illumination separate from extinction. Volumetric rays use
  normalized Mie phase and actual dynamic/static shadow visibility, never a
  fictitious global canopy pattern or side-scattering floor. Use sun color for
  both map beams and volumetric rays; see `core/volumetric/docs/LANDMINES.md` §5.

## Ambient motes need inertia and invisible recycling (02/10/2026)

- **Symptom:** dust changes velocity immediately with wind, rises in still air,
  and pops across the camera-centered atmosphere volume.
- **Cause:** `core/atmosphere.c` added scaled instantaneous airflow and periodic
  sway directly to position, gave dust positive vertical drift, and wrapped
  visible motes without fading.
- **Rule:** retain mote velocity, relax toward airflow plus settling/thermal
  slip, integrate both velocity and displacement with the exponential drag
  solution, and fade emission at recycling faces. Size controls response time,
  not steady-state airflow speed. Guard: `core/tests/atmosphere_motion_test.c`.

## Constant-air drag integration still needs trajectory sampling (02/10/2026)

- **Symptom:** ambient particles hesitate or follow different trajectories as
  frame rate changes in a converging vortex.
- **Cause:** `core/atmosphere.c` integrated drag exactly for a constant target,
  but sampled the changing velocity field only at the frame-entry position.
- **Rule:** sample airflow at predicted trajectory midpoints and bound normal
  integration intervals to 1/60 s. The converging-flow regression in
  `core/tests/atmosphere_motion_test.c` compares 30 and 240 FPS; it verifies
  numerical motion, not human visual acceptance.

## Distant fog start does not control its ground footprint (02/10/2026)

- **Symptom:** increasing a distant atmosphere profile's start does not narrow
  the affected meadow region.
- **Cause:** starts above 3 m enable focus-relative framing; the march starts
  at 1.2 m to retain nearby local volumes, while the global haze uses a separate
  projected-ground fade.
- **Rule:** use `VolumetricFog_SetDistantCoverage` to compress that fade toward
  the far edge. Keep density, lighting and local-volume fading independent;
  restore coverage to 1 when leaving a map with a custom footprint. Guard:
  `core/tests/volumetric_fog_distance_test.c`; rendered appearance still needs
  matched-camera captures.

## Half-resolution fog exposes short-period ordered sampling (03/10/2026)

- **Symptom:** meadow sky shows a regular screen grid, especially at low camera
  angles; disabling volumetric fog removes it.
- **Cause:** `core/volumetric/shaders/volumetric_fog.fs` used a repeated 4×4
  Bayer phase for every interval. Upsampling enlarged correlated integration
  error. Cross-module rule: see ENGINE_LANDMINES.md's volume sampling entry.
- **Rule:** use balanced immutable ranks with interval phase decorrelation,
  retaining coverage and step counts. `core/volumetric/volumetric_fog.c` uses
  `TimeFX_Elapsed()` so fixed-frame image comparisons share animation time.
  The sampling test verifies rank distribution and synthetic integration;
  native-resolution captures remain necessary to assess residual grain.
  Reconstruction must filter premultiplied radiance and opacity together and
  reject unrelated depth layers; see `core/volumetric/docs/LANDMINES.md` §3.

## Liquid capture admission and borrowed field lifetimes (04/10/2026)

**Symptom.** Four CPU splashes silently lost later bodies; respawning an orb or
bench changed the forces on particles from the previous body.

**Cause.** CPU submissions immediately consumed a shared 384-sample queue;
destroying an emitter stopped future emission but did not destroy live particles
borrowing its force fields. Body-slot reuse overwrote that storage.

**Rule.** Defer CPU stream admission until capture and share remaining capacity
with max-min quotas and evenly spaced samples. Report admitted/dropped counts.
Retain force-field storage until `ParticleManager_IsForceFieldInUse()` is false;
GPU lifetime leases use simulation dt, including future arrival references.
Do not infer drain from CPU shadow arrival or emitter destruction. Graphics
buffer-limit validation is cross-cutting; see `ENGINE_LANDMINES.md` section 23.

## A liquid fringe's identity cannot be selected by its largest slot id (04/10/2026)

**Symptom.** A dilated water edge borrowed the identity of another nearby liquid,
and its thickness included an unrelated liquid behind it.

**Cause.** Composite chose the maximum cardinal material id; back depth reduced
all materials without consulting the winning front fragment.

**Rule.** Borrow a fringe's identity from the nearest actual depth fragment. Back
capture must match that front material at the same pixel, and reconstruction
must use its material kernel and reject captured neighbors of other materials.
The remaining same-material envelope may still include air gaps between
separated bodies; this is not a density/occupancy thickness solve.

## CPU analytical capture must use the backend's canonical vertex streams (04/10/2026)

**Symptom.** CPU ellipsoid math and shader links passed, but actual float capture
pixels stayed clear.

**Cause.** rlvk records canonical attribute buffers/offsets and uses fixed mesh
formats/strides; `rlSetVertexAttribute` does not configure an arbitrary
interleaved format. The helper's 48-byte vertex layout did not match those
streams.

**Rule.** Use planar position/UV/normal/RGBA8-color/vec4-tangent streams in the
persistent CPU capture VBO. Material ids ride the normalized color byte; radii
ride tangent.xyz. Validate actual front/back depth and per-pixel identity using
`liquid_cpu_capture`, in both perspective and orthographic cameras.

## Cached texture variants must own their sampler and mipmap metadata (05/10/2026)

**Symptom.** Generating mips or changing filtering for a cloud texture also
changes another effect, while later cache returns still report one mip level.

**Cause.** `ResourceManager_LoadTexture` returns cached `Texture2D` structs by
value, sharing one GPU id by literal path. Updating the local copy's mip count
does not update cache metadata; changing its sampler affects every consumer.

**Rule.** Use `ResourceManager_LoadTextureVariant` for immutable path/options
variants with separate GPU ids. It normalizes mipmapped images to RGBA8, uploads
one base level, generates the chain, then caches the resulting mip count.
Anisotropic variants require mipmaps and enable trilinear mip selection before
requesting anisotropy, retaining trilinear sampling when that parameter is unsupported.
Do not mutate or unload borrowed variants. The shared 32-slot cache returns
zero on variant exhaustion instead of leaking an unmanaged resource. Source:
`core/resource_manager.c`; guard: `core/tests/resource_manager_texture_variant_test.c`.

## Arrival side effects and field units (05/10/2026)

**Symptom.** Releasing a guided body produces a blast/wake, unrelated casts suppress
each other's impacts, or heavier bodies accelerate like lighter ones.

**Cause.** Arrival spawned fixed global Wind effects behind the particle update,
used a global cooldown, and treated guidance as acceleration rather than force.

**Rule.** Spatial guide and target FORCE outputs are Newtons, integrated through
actual inverse mass. AIRFLOW outputs are m/s and body drag converts them to motion.
Legacy standalone ForceField/WindZone outputs remain accelerations; their strengths
cannot be copied between unit conventions blindly. Cast templates fire once on
swept arrival; target handles have independent lifetimes. Body actions remain per
receiver. No implicit blast/wake and no shared impact cooldown. Density affects
buoyancy through displaced volume, not an additional mass multiplier on gravity.
Guard: `core/tests/motion_fields_test.c`.

## Continuous-force drag and compact curl flow (05/10/2026)

**Symptom.** Terminal falling speed changes with frame step, or a bounded curl
field develops artificial sinks near its boundary.

**Cause.** An exact drag-only decay is split after a continuous gravity kick;
multiplying the resulting curl velocity by a spatial mask introduces divergence.

**Rule.** Use the shared implicit quadratic drag solve for continuous-force bodies
and verify its terminal equilibrium. Window the vector potential before taking its
curl. Guide tangent velocity damping has no spring denominator until endpoint
position control activates. Reset independent arrival flow phase while preserving
the actual rotated lane offset.


## Duplicate physical response through adapters

See `ENGINE_LANDMINES.md` §24 for shared Wind/direct sampling and material-response ownership.

## Keep path projection and physical sampling passes bounded (07/10/2026)

**Symptom.** Particles sampling a path tube spend excess CPU time in each motion
substep, even when a physical-field pass has no force or flow to contribute.

**Cause.** Resolving the arc-length sample for each improving projection
candidate repeats a table scan; copying a full `FieldDesc` to filter drag laws
also copies its fixed path arrays, and evaluating an empty pass repeats volume
and path work.

**Rule.** Track the winning projected distance and sample it once. Filter force
laws during evaluation, avoid copying descriptors, and return before evaluating
a pass with no matching laws or flow. Preserve the public all-laws evaluator as
the behavior reference. Guard: `core/tests/motion_fields_test.c`.

## Guidance budgets must include formation clearance and effective gravity

**Symptom.** A spring is stable alone but lower formation members escape and fall,
or very light particles oscillate around the requested forward speed.

**Cause.** Smooth support falloff weakens the spring near an offset formation;
a gravity budget based only on 9.81 ignores buoyancy. An explicit tangent-speed
servo can overshoot when dt times gain divided by mass exceeds its stable range.

**Rule.** Derive support from reference net gravity with room for entry offsets
and boundary falloff. Derive critical damping from effective stiffness and actual
receiver mass; solve both positional and velocity controllers implicitly before
applying their force limits. Keep the force budget independent of receiver mass.
Source: `core/motion/physical_field.h`; guards: `core/tests/guidance_physics_test.c`
and `core/tests/test_guided_config.py`.

## Guidance and external forces must share the velocity solve

- **Symptom:** a guided body sags farther at coarser timesteps despite stable
  motion (4 g body, 0.4 N/m guide: 11.51 cm at 120 Hz versus 9.81 cm equilibrium).
- **Cause:** solving the spring/damper first and adding gravity afterwards leaves
  gravity outside the implicit controller response.
- **Rule:** consume step-sample controller metadata with
  `MotionBody_AdvanceFieldVelocity` at the sampling timestep; keep each actuator's
  cap in the bounded joint solve. Preserve raw Newton force queries for custom
  solvers and clear controller metadata for rooted bodies and tracers.
  Source: `core/motion/motion_body.h`; guard: `core/tests/motion_coupling_test.c`.

## Turbulence must not strengthen the guide opposing it

**Symptom.** Increasing curl airflow produces little visible breakup in one cast,
while two overlapping casts appear much more disturbed.

**Cause.** Automatic guide stiffness grew quadratically with the turbulence
amplitude, suppressing the drag-driven displacement it was meant to allow.
Delayed curved guides can also disturb particles through competing actuator
forces even with curl disabled; their airflow blend does not double amplitude.

**Rule.** Derive guide response from transit, rotation and effective gravity;
keep turbulence independent. Verify curl alone with one field and fixed body
properties, and compare overlap with turbulence zero before attributing it to
noise. Guard: `core/tests/guidance_physics_test.c`.

## Guided field disturbance is distinct from atmospheric turbulence

**Symptom.** A fresh single cast at turbulence 8 m/s still looks like a rigid
sphere, even with swirl disabled; numeric airflow tests pass.

**Cause.** Per-particle formation springs oppose aerodynamic displacement.
Dense bodies respond weakly to air drag. Removing turbulence-dependent stiffness
alone does not make airflow a turbulent guiding force. Unbounded windowed curl
force can also overpower guidance near the support edge.

**Rule.** Automatic Guided Particle uses an explicit curl-force law with fixed
reference-body Newton budget and actual receiver mass response. Reserve capture
force authority, bound noise by local support, and use attainable turnover after
saturation. Do not also apply that same noise as airflow. Keep generic airflow
and manual legacy behavior intact. Verify fresh casts with swirl zero at matched
camera/frame; UI changes affect the next cast. Guards: `guidance_physics_test.c`
and `test_guided_config.py`.

## Guided clouds need coherent integral-scale eddies

**Symptom.** Strong guided turbulence looks like independently darting insects
rather than a cloud rolling through a shared flow.

**Cause.** Eddies derived as 0.3 times support radius split the cloud across many
rapidly changing force cells. Formation springs then pull each displaced body
back toward its lane, accentuating individual motion.

**Rule.** Derive automatic guide curl's integral eddy length from the full field
radius, preserving reference-force budgeting and actual mass response. Verify
spatial neighbor correlation across locations and phases, then inspect motion at
the gameplay camera. Leave independently authored force/airflow scales intact.
Guard: `TestCloudCoherence` in `core/tests/guidance_physics_test.c`.

World-space GPU ribbon camera transforms: see `ENGINE_LANDMINES.md`,
"GPU world-space draws must resolve the camera view explicitly".

### Stripes and dark seams on overlapping SSF droplets

**Symptom** — A screen-aligned grid breaks up highlights on a moving water body.
Sparse horizontal and vertical depth samples repeat the same offsets across
adjacent pixels. Differentiating across a gap also turns a depth jump into a
dark rim.

**Rule** — Sample a dense disk in view depth. Reject background and other
materials. Limit the normal fit to the local depth layer and scale the jump
limit with the projected texel size. Compare `GUIDED LIQUID` at frames 40 and
75 against both dark and white plates. For `TSUNAMI SWE`, keep the scene copy
and the draw together in the refraction stage. Sampling a previous frame
changes the apparent colour even when both effects use `LiquidWaterShade`.
On the SWE triangle batch, bind scene colour as `texture0` with `rlSetTexture`
and depth separately via `SetShaderValueTexture`. With both samplers custom,
a black plate rendered white through the wave. Rebind after a batch flush.
Spray uses alpha over the sheet because the snapshot predates both draws.

## Patch Log

| Date | Editor | Section edited | Based on which source | Tier |
|---|---|---|---|---|
| 2026-12-31 | Codex | Fragment source expansion and cached fallback | `core/shading/shader_preprocessor.c`, `core/resource_manager.c`, `core/tests/shader_preprocessor_test.c` | Ground-truth |
| 2026-12-31 | Codex | Idle terrain and earthquake pools | `core/composition/earth/earth_ground.inl`, `vc_seismic_wave.inl`, `vc_earth_crack.inl`, `core/tests/earth_ground_test.c` | Ground-truth |
| 2026-12-23 | Codex | SSF stripes and shared water shading | `core/liquid/shaders/liquid_depth_narrow_range.fs`, `core/liquid/shaders/liquid_surface.fs`, `core/composition/visual_composer.c` | Ground-truth |
| 2026-12-03 | Codex | Simulated gas solver, shader and compositor locations | `environment/volumetric/volumetric_gas.c`, `environment/volumetric/gas_sim.c`, `environment/volumetric/shaders/gas_volume.fs` | Ground-truth |
| 2026-10-09 | Codex | Bounded field response without longitudinal drift | core/motion/motion_path_transport.h; core/tests/motion_path_response_test.c | Ground-truth |
| 2026-10-09 | Codex | Force guidance versus prescribed spline transport | core/motion/motion_path_transport.h; core/trails/trail_ribbon.c; core/tests/ribbon_path_transport_test.c | Ground-truth |
| 2026-10-08 | Codex | Burst chain transport and point-source emission | core/composition/common/vc_guided_motion.inl; core/tests/test_guided_motion.py; core/tests/guided_ribbon_path_test.c | Ground-truth |
| 2026-10-08 | Codex | GPU ribbon camera pointer | ENGINE_LANDMINES.md; core/trails/trail_ribbon_gpu.c | Ground-truth |
| 2026-10-08 | Codex | Shared frame lifetime and post-choreography refresh | core/motion/motion_frame.h; core/motion/motion_fields.c; core/tests/motion_frame_field_test.c; core/tests/test_guided_motion.py | Ground-truth |
| 2026-10-07 | Codex | Joint bounded guide/body solve and SSF motion convention | core/motion/motion_body.h; core/tests/motion_coupling_test.c | Ground-truth and project convention |
| 2026-10-07 | Codex | Physical guidance support and implicit response | core/motion/physical_field.h; core/tests/guidance_physics_test.c | Ground-truth |
| 2026-10-08 | Codex | Parallel ribbon field sampling and batched submission | core/trails/shaders/trail_ribbon.comp; core/trails/trail_ribbon_gpu.c; core/tests/ribbon_gpu_batch_test.c | Ground-truth |
| 2026-10-07 | Codex | Guided route lifetime from transit estimate | core/composition/common/vc_guided_particle.inl; core/tests/test_guided_config.py | Ground-truth |
| 2026-10-07 | Codex | Timed Guided total-count emission | core/composition/common/vc_guided_particle.inl; core/composition/vc_emission.h; core/tests/test_guided_config.py | Ground-truth |
| 2026-10-07 | Codex | Independent physical-field lane state | core/motion/motion_fields.c; core/motion/motion_fields.h; core/tests/motion_fields_test.c | Ground-truth |
| 2026-10-07 | Codex | Guided cloud integral eddy coherence | core/motion/physical_field.h; core/tests/guidance_physics_test.c | Ground-truth and project convention |
| 2026-10-07 | Codex | Explicit guided curl force and capture authority | core/motion/physical_field.h; core/composition/common/vc_guided_particle.inl; core/tests/guidance_physics_test.c | Ground-truth and project convention |
| 2026-10-07 | Codex | Independent curl amplitude and overlapping-guide diagnosis | core/motion/physical_field.h; core/tests/guidance_physics_test.c | Ground-truth |
| 2026-10-07 | Codex | Bounded path projection and physical passes | core/motion/motion_path.h; core/motion/physical_field.h; core/motion/motion_fields.c; core/tests/motion_fields_test.c | Ground-truth |
| 2026-10-06 | Codex | Duplicate physical response | core/wind/wind_system.c; core/motion/motion_body.h; core/tests/particle_external_field_test.c | Ground-truth |
| 2026-10-05 | Codex | Continuous-force drag and bounded curl | core/motion/motion_body.h; core/motion/motion_flow.h; core/tests/motion_flow_test.c | Ground-truth |
| 2026-10-05 | Codex | Cached texture variants | core/resource_manager.c; core/tests/resource_manager_texture_variant_test.c | Ground-truth |
| 2026-10-05 | Codex | Anisotropic variant fallback | core/resource_manager.c; core/resource_manager.h; core/tests/resource_manager_texture_variant_test.c | Ground-truth |
| 2026-10-04 | Codex | Liquid module and test references | core/liquid/liquid_surface.c; core/tests/liquid_material_test.c | Ground-truth |
| 2026-10-03 | Codex | Fog sampling and reproducible animation | core/volumetric/volumetric_fog.c; core/volumetric/shaders/volumetric_fog.fs; core/tests/volumetric_fog_sampling_test.c | Ground-truth |
| 2026-10-04 | Codex | Shadow-derived volumetric illumination | core/volumetric/shaders/volumetric_fog.fs; core/volumetric/docs/LANDMINES.md | Ground-truth |
| 2026-10-03 | Codex | Fog reconstruction pointer | core/volumetric/shaders/volumetric_composite.fs; core/tests/volumetric_fog_composite_test.c | Ground-truth |

## Guided authoring controls must reach the spatial solver (07/10/2026)

**Symptom.** Swirl/drag edits have no effect; a small particle mass displays as zero.
**Cause.** Composition sampled legacy flow fields and never wired new controls;
the shared parameter formatter rounded every float to two decimals, and a fixed
boundary epsilon exceeded the mass edit step.
**Rule.** Build the typed field from the same scalar members exposed by the
inspector; keep descriptor ordering independent of numeric values. Small float
controls use significant digits and step-relative boundary tolerance. Sources:
`core/composition/common/vc_guided_particle.inl`, `core/composition/common/vc_params.h`.
Guards: `core/tests/test_guided_config.py`, `core/tests/vfx_params_test.c`.

## Independent field state must survive legacy guide release (07/10/2026)

**Symptom.** A physical path tube captures a per-particle lane, but on the next
sample its restoring force points back to the shared centerline.

**Cause.** Legacy guide sampling reset the complete `MotionReceiver` when no
legacy guide was bound, erasing receiver-owned state for independent typed fields.

**Rule.** Clear only legacy guide members when releasing a guide; capturing a
legacy guide must preserve independent typed-field bindings. Guard:
`core/tests/motion_fields_test.c` (`TestPhysicalPathLaneRetention`).

## Timed Guided emission must not also burst the total (07/10/2026)

**Symptom.** Increasing Guided emission time still produces a large first-frame
burst, followed by a sparse stream.

**Cause.** The composition emits `count` immediately and separately advances a
rate schedule, treating the total as both a burst and a continuous quantity.

**Rule.** Interpret `count` as the total: emit it immediately only when duration
is zero; otherwise derive the schedule rate as `count / emitDuration`. Guard:
`core/tests/test_guided_config.py`.

## Guided route fields must outlive the last transit (07/10/2026)

**Symptom.** A field expires or fades before late continuous births can reach B,
or a moving burst sphere stops before traversing its route.

**Cause.** Lifetime was based on an authored duration and emission window without
accounting for the generated path length or particle response time.

**Rule.** Keep a routed field active through its emission window, estimated
arc-length/speed transit, response allowance and fade; treat the authored
duration as a minimum/fallback. Guard: `core/tests/test_guided_config.py`.


## Parallelize ribbon field sampling without reordering constraints (08/10/2026)

**Symptom.** A connected ribbon becomes expensive with typed path fields even
without particles; additional ribbons multiply the cost.

**Cause.** `core/trails/shaders/trail_ribbon.comp` originally evaluated every
node and solved its chain in one invocation. `core/trails/trail_ribbon_gpu.c`
also uploaded controls and dispatched separately for each ribbon, leaving node
Motion work serial and preventing one batch from filling the device.

**Rule.** Assign one workgroup per chain, evaluate independent node Motion in
parallel, then use shared-memory barriers before projecting constraints in the
original order on lane zero. Stage controls and dispatch once after TrailSystem
lifetime/attachment processing. Preserve per-node receiver lanes, fixed steps,
node resolution and iteration counts. Guard submission/release semantics with
`core/tests/ribbon_gpu_batch_test.c`; validate numerical state on the device with
`third_party/vulkan/tests/rlvk_ribbon_motion_test.h`. Report synchronized host
wall-time probes separately from GPU timestamps and visible frame timings.

## Shared moving frames must survive unrelated component resets (08/10/2026)

**Symptom.** Resetting trails or fields invalidates an external anchor also used
by another component; a field can also lag a head moved by composition updates.

**Cause.** A shared frame pool inherited trail-local reset ownership, and field
ages/bindings were updated before choreography changed the parent transform.

**Rule.** Generic Motion frames are caller-owned. Compatibility trail wrappers
release only the frames they created; field reset never clears the shared pool.
After choreography, resolve changed frame revisions through
`MotionFields_RefreshFrames` before particle/trail GPU snapshots, without aging
fields again. Cache angular metadata on frame updates, rather than rebuilding
it for each attached ribbon. Destroyed or nonrigid bindings freeze safely and
clear inherited velocities. Guards: `core/tests/motion_frame_field_test.c`,
`core/tests/motion_frame_test.c`, and `core/tests/test_guided_motion.py`.


## Burst spline ribbons must not inherit moving-formation transport (08/10/2026)

**Symptom.** A free ribbon travels from A to B like a translated strip instead
of bending along the spline; its initial tail also cuts across the route.

**Cause.** Burst scheduling selected a moving sphere with captured formation
offsets for every receiver. That law moves a formation, rather than transporting
nodes along their own locations on a path. Tail orientation used the A-to-B chord.

**Rule.** Keep emission timing independent of transport topology. Guided Route
casts emitting ribbons use the shared path tube for bursts and timed emission;
particle-only bursts retain moving formations. Initialize tails opposite the
first path tangent and include length/speed in automatic field life. Constraints
remain in Trail; path forces and transport remain in Motion. No per-node CPU
spline animation or GPU readback. Guards: `guided_ribbon_path_test.c` and
`test_guided_motion.py`.


## Zero-width emission is a point, not a collapsed mesh (08/10/2026)

**Symptom.** Guided with `formationRadius=0` creates a field but emits no bodies.

**Cause.** A zero-scale mesh source has no valid transformed normal. The shared
mesh sampler correctly rejects it, and emission callbacks never reach the sink.

**Rule.** Compile zero-width default sources to `PARTICLE_SOURCE_POINT`, avoiding
mesh creation and sampling entirely. Positive radii retain mesh-edge sources;
authored emission sources remain authoritative. Guard with the production
composer/emitter test in `core/tests/test_guided_motion.py`.

## A force-guided ribbon is not a prescribed spline streak (09/10/2026)

**Symptom.** A free Guided trail wanders like blown silk instead of following the
A-to-B spline smoothly, even with turbulence disabled.

**Cause.** Path guidance supplies forces to an inertial constrained chain. It does
not prescribe node trajectories; damping and stiffness cannot guarantee a smooth
history-shaped streak.

**Rule.** Use Motion's explicit `MotionPathTransport` for prescribed streaks.
Sample consecutive arc-distance offsets with the shared C1 sampler and bypass
force integration and cloth constraints. Keep physical field mode for flutter.
Never duplicate path animation in an emitter or read GPU node positions back.

## Prescribed progress must retain bounded field response (09/10/2026)

**Symptom.** A spline trail either ignores curl/swirl completely or loses direction
when switched back to a free physical chain.

**Cause.** Full position prescription removes transverse degrees of freedom; full
free-body integration gives disturbances authority over longitudinal travel.

**Rule.** Keep route distance authoritative and integrate field response in the
transported normal/binormal frame. Preserve Newton versus airflow units, damp
return independently of disturbance strength, and bound offsets by field radius.
Use the known path frame rather than searching the path again per force sample.
Store GPU transverse state in dedicated mode-owned lanes; reset at spawn and never
reinterpret physical receiver lanes while a physical chain is live.

## The render head is the spacing anchor — moving it freezes the trail (15/10/2026)

**Symptom.** After adding a "live head" (overwriting `history[historyHead]` with the
tip every frame so the strip ends at the true emitter), every spacing-sampled
follower trail went completely blank — footprint at noise floor on all presets,
zero cuts, no errors. Reverting the three-line block restored everything.

**Cause.** `MotionRibbon_SampleFollower`'s append loop measures from
`history[historyHead]` — the head is BOTH the render head and the accumulation
anchor ("the newest retained node is the fractional carry"). Moving the head to
the tip every frame resets the measured distance to one frame of travel, so it
never reaches `spacingMeters`, no node is ever appended, `historyCount` sticks
at 1, and `historyCount > 1` never draws. The original dwell (head waits at the
last spaced point) is structural, not incidental.

**Rule.** Never move `history[historyHead]` except by appending. A live head
needs its own anchor: `spacingAnchor` (last laid control point, advanced only
on appends; re-initialised on spawn/cut/static-path) owns accumulation, the
head slot rides the tip, and the head UV advances by the residual so the arc
origin stays exact. Verify any sampler change with a footprint sweep — a frozen
accumulator fails as total invisibility, not as a visible glitch.

## A follower's lateral offset is authored motion, not an emitter teleport (15/10/2026)

**Symptom.** Multi-strand Motion Ribbon trails cut into disconnected sections
when their spread frame changes, even though the followed transform moves
smoothly.

**Cause.** `Trail_SetLateralOffset` changed the follower's world-space tip but
left `prevAttachPos` at the previous offset. The next follower update counted
the offset delta as emitter travel and `FollowerCut` discarded its history.
Wood Spiral reproduced 0.48 m and 0.81 m apparent jumps in one 1/60 s step.

**Rule.** When an attached follower's authored lateral offset changes, shift
`prevAttachPos` by the same delta. Teleport detection should measure transform
motion only; smooth offset evolution then bends the laid ribbon without cutting
its history.

## Raymarched 3D Implicit Surfaces (Metaballs) Must Match Scene Camera Frustum & Disable Depth Write (19/10/2026)

**Symptom.** 3D metaball liquid (or any raymarched volume) completely disappears
from screen in front of ordinary scene geometry, rendering fully invisible despite
bounding box quads and blobs being submitted.

**Cause.** (1) The raymarch fragment shader computes `gl_FragDepth` from `u_viewProj * hitPos`.
If `u_viewProj` is built with a different near plane (e.g. 0.05m) than the scene's
`MyBeginMode3D` frustum (1.0m to 1000.0m), the resulting non-linear NDC depth is
vastly deeper than the scene depth buffer (e.g. 0.995 vs 0.900 for objects at 5-10m).
The GPU hardware depth test (`LEQUAL`) sees `0.995 > 0.900` and discards every single fragment
as if it were occluded behind the background.
(2) Array uniform queries (`glGetUniformLocation`) on macOS/rlvk return -1 for `"u_blobs"`;
the first element index `"u_blobs[0]"` is mandatory to get a valid uniform location.
Without it, blob arrays remain zeroed and potential fields evaluate to 0/NaN.

**Rule.** Always construct the shader's `u_viewProj` with `MatrixFrustum` using the
identical near/far planes as the active scene camera (`1.0f` to `1000.0f`).
Always query uniform arrays as `"name[0]"`. For transparent refractive liquid volumes,
keep depth test on (`rlEnableDepthTest()`) but disable depth write (`rlDisableDepthMask()`).
When particles have local force fields (`s_waterRingField`, `orb->field`), keep
`receiveMotionFields = false` to avoid high-frequency spring fighting between
competing guidance fields.

## GPU Motion Field & Particle Integration Scaling Trap (24/10/2026)

**Symptom.** Casting 5-6 simultaneous motion fields / guided VFX (e.g. `GUIDED MOTION`)
causes severe FPS drops (e.g. 118 FPS drops to 35 FPS, frame time 8.4ms jumps to 28ms+),
even though CPU frame update time is under 2.0 ms.

**Cause.** (1) `FIELD_PATH_TUBE` in `motion_fields.glsl` lacked spatial bounding rejection,
forcing all 8,192 GPU particle compute threads to unconditionally evaluate 32 Bezier curve
segment projections for every active tube in the arena.
(2) `motionAdvanceStep` unconditionally ran 2 passes (pass 0 and pass 1) for all active fields
even when zero active fields had drag laws.
(3) `mCurl` evaluated finite differences with redundant Perlin noise evaluations and multiple
redundant `mWeight` distance evaluations per particle.
(4) `particle_motion.glsl` ran an open-ended `while(remaining > 1e-6)` substepping loop
at 120Hz (`dt = min(remaining, 1.0/120.0)`). When frame time slowed down to 30ms, the
compute shader executed 4 substeps instead of 2, creating a positive feedback loop that
doubled GPU execution time.

**Rule.**
- Always pack bounding boxes (`capsuleA`/`capsuleB`) for `FIELD_PATH_TUBE` in `MotionGpu_PackField`
  to allow single-instruction AABB early rejection in `mSampleField`.
- Track `hasDrag` in `MotionFields_PackGpu` and pack it into `meta[2]` to skip pass 1 in `motionAdvanceStep`.
- Particle compute integration (`particle_motion.glsl`) must advance with a bounded single frame step
  (`dt = min(u_dt, 1.0/30.0)`), reserving substepping exclusively for XPBD constraint solvers (`trail_ribbon.comp`).
- Use analytic 12-sample finite differences for `mCurl` with weight evaluated once at the sample origin,
  and pack law presence bitflags (`16u` for guide laws) in field `identity[3]` to eliminate shader loops over force laws.
- In `mPath`, eliminate redundant arc-distance `while` loops and divisions; use `bestSeg` and `bestPos` from the initial projection pass directly.
- In `mWeight`, test squared distance against `r*r` (outside) and `coreR*coreR` (core) before performing `sqrt` and cubic smoothstep polynomials.
- Guard `mCurl` calls with `flowParams.x > 0.0` and pass precalculated `w` directly to avoid redundant weight evaluations per particle per field.
- Precalculate `invRadius` in `mSampleField` to replace repeated divisions by radius with multiplications, and guard lane tracking with `!dragPass`.

## Velocity-Stretched Billboarding Foreshortening & Edge-On Collapse (03/11/2026)

**Symptom.** High-capacity fluid particles (droplets/spray in Guided Liquid, water streams,
cascading rain) appear as flattened, squashed horizontal rectangular slabs/wafers ("những ô dẹp")
instead of round spherical droplets or organic teardrops. When moving along the X axis or
swirling in depth, particles collapse into 1-pixel thin slits.

**Cause.** The billboard quad semi-axes were constructed by mixing camera screen basis with
3D world velocity:
```c
Vector3 extX = Vector3Scale(camRight, r);
Vector3 extY = Vector3Scale(vDir, r * stretch); // vDir in 3D world space
```
(1) When particles move along +X (e.g. forward skill trajectory), `vDir` is parallel to `camRight`,
so `extX` and `extY` are colinear. The quad collapses to zero height in Y.
(2) When particles move along Z or vertical arcs, `vDir` has a large component along `camFwd`.
Viewed from an isometric camera, the quad is tilted or viewed edge-on, shrinking its projected
height on screen by $\cos(\theta_{\text{view}})$.
(3) Furthermore, non-uniform vertex coloring across opposite quad corners creates artificial
diagonal stripes across the circular texture.

**Rule.**
- Always project 3D velocity onto the camera view plane before constructing billboard axes:
  ```c
  Vector3 vCam = Vector3Subtract(v, Vector3Scale(camFwd, Vector3DotProduct(v, camFwd)));
  float speedCam = Vector3Length(vCam);
  Vector3 uLong  = (speedCam > 0.20f) ? Vector3Scale(vCam, 1.0f / speedCam) : camUp;
  Vector3 uTrans = Vector3Normalize(Vector3CrossProduct(uLong, camFwd));
  ```
- Scale `extX = uTrans * r` and `extY = uLong * (r * stretch)`. Because `uLong` and `uTrans` are
  guaranteed orthonormal in the camera plane, the quad faces the camera 100% flat at all times,
  guaranteeing an exact 1:1 circular aspect ratio when stationary/slow and clean motion stretching
  without foreshortening or edge-on collapse.
- Assign uniform vertex colors across all 4 quad vertices and rely on radial texture alpha (`glow_circle.png`)
  for smooth circular droplet contours.

## Batch Overflow Texture Reset & Hard Square Particles (03/11/2026)

**Symptom.** High-capacity particle systems (thousands of fluid droplets or spray particles in
Guided Liquid, rain, or dust) render as hard, solid geometric squares ("những ô dẹp / ô vuông")
with sharp 90-degree corners instead of soft circular beads or organic fluid droplets.

**Cause.** In Vulkan 1.1 (`rlvk`) and OpenGL batching architectures, `rlCheckRenderBatchLimit`
flushes the buffer when the vertex count reaches buffer capacity (8192 vertices = 2048 quads).
Upon flushing, `RLVK.State.currentTextureSlot` resets to `RLVK.defaultTextureSlot` (the 1x1 solid
white pixel). If a loop over thousands of particles calls `rlSetTexture` only once before
`rlBegin(RL_QUADS)`:
```c
rlSetTexture(dropletTex.id);
rlBegin(RL_QUADS);
for (int i = 0; i < 2048; i++) { ... } // buffer flushes mid-loop!
rlEnd();
```
Every quad drawn after the batch flush samples the default 1x1 white texture. Because alpha is 1.0
across the entire quad surface, the quads lose all circular transparency and render as flat,
solid-edged squares. Furthermore, in stream emission modes, unlaunched particles (`DROPLET_STATE_IDLE`)
must not linger in world space forming static geometric lattices.

**Rule.**
- Subdivide large quad drawing loops into batch chunks (e.g. 256 quads per chunk) and re-bind
  `rlSetTexture(dropletTex.id)` before each `rlBegin(RL_QUADS)`.
- Generate self-contained procedural droplet textures (`GuidedLiquid_GetDropletTexture`) in RAM
  with antialiased circular alpha ($1.0 - \text{smoothstep}(0.82, 1.0, r)$), 3D spherical dome
  normals, and specular sun highlights to guarantee glossy round droplets under all graphics backends.
- In stream emission modes, unspawned particles must remain dormant at the nozzle with zero radius
  and be strictly skipped during rendering.

## Coherent Fluid Body vs. Billboard Quad Spray Separation (03/11/2026)

**Symptom.** In `Metaball 3D` and `Screen Space Fluid (SSF)` modes, high-particle-count liquids
(e.g. 2,048 droplets in Guided Liquid `Water Orb` or `Stream Jet`) appear as a dense hollow shell
of overlapping flat square panels, sliced facets, or crescent cutouts ("những ô dẹp / bị cắt lát")
encasing a small inner core.

**Cause.** When delegating particles to surface backends (Metaball 3D with 64 blobs or SSF with 384 particles),
if droplets beyond an arbitrary macro threshold (e.g. $i \ge 36$) are rendered as camera-facing billboard
quads while still in coherent body states (`DROPLET_STATE_EMERGING`, `DROPLET_STATE_HOVERING`, or
`DROPLET_STATE_FLYING`), thousands of 2D quads overlap in 3D space with arbitrary draw order and no
back-to-front depth sorting. This produces severe planar slicing and stepped transparent facets over the
fluid surface. Furthermore, passing only the first 36 sequentially indexed droplets to Metaball 3D starves
the outer shell, because Fibonacci sphere offset generation sorts droplets radially from $r = 0$ to $r = R$;
the first 36 droplets only occupy the innermost core ($r < 0.20 R$).

**Rule.**
- In `METABALL3D`, `SSF`, and `HYBRID` backends, billboard quads must **NEVER** render particles that belong
  to the coherent fluid mass (`DROPLET_STATE_EMERGING`, `DROPLET_STATE_HOVERING`, `DROPLET_STATE_FLYING`).
  Billboard quads are strictly gated to detached airborne spray droplets during `DROPLET_STATE_CASCADING`
  (after ground/target impact).
- When droplet counts exceed the shader capacity ($> 64$ blobs in Metaball 3D, $> 384$ particles in SSF),
  seed the surface renderer using **stratified sampling** (`idx = (k * (count - 1)) / (maxBlobs - 1)` for
  $k = 0 \dots \text{maxBlobs} - 1$) so seed blobs span the full radial thickness from core to surface.
  In Metaball 3D, remaining droplets merge their volume into the nearest seed blob via $V_{\text{sum}} = V_a + V_b$
  and $r = \sqrt[3]{V_{\text{sum}}}$, seamlessly reconstructing the full 3D macro body.




## An overpacked liquid body pours itself onto the ground (03/11/2026)

**Symptom.** A guided liquid orb hovering at `source.y = 0.75 m` lost its lower droplets to the
floor *before launch*: 13-42 of 512 droplets entered `DROPLET_STATE_CASCADING` at `launchT ≈ -0.07`
with `pos.y ≈ 0.13-0.18`, and a `GLQ` trace measured a downward contact acceleration of
`-390 m/s^2` (~40 g) on a droplet whose spring offset and relative velocity were both zero.

**Cause.** Two separate mistakes that looked like one.
1. The physical droplet radius was taken verbatim from `cfg->dropletRadius` (0.16 m). 512 such
   spheres inside a 0.45 m emission sphere is a packing fraction of ~23, i.e. 8.8 t of water in
   0.38 m^3 (23 t/m^3). Every force derived from that radius was wrong by the same factor, and
   the neighbour contact term summed one capped push per pair, so a droplet on the *bottom* of the
   cluster (20+ neighbours above it) received a net 40 g field pointing down. No binding spring can
   hold that, which is why the body leaked onto the floor and why "just cap each pair" did not help.
2. `LiquidMedium_StableFraction` returns a **volume** fraction (`We_crit/We`) but callers assigned it
   to the **radius**, so any splash droplet faster than ~1 m/s collapsed to the 0.01 m floor and the
   spray rendered as scratches.

**Rule.**
- Derive the physical droplet radius from the emitter volume, not from the authored blob size:
  `r = cbrt(3 * 0.64 * V_emitter / (4*pi*N))`, clamped above by `cfg->dropletRadius`. Measure
  `V_emitter` from the generated offsets (`r_rms/sqrt(3/5)` so any emission shape works). The
  authored radius is a ceiling, never the body's density.
- Render with a separate **density-field kernel radius** (~1.15 mean spacing). A physical radius that
  is correct for mass/drag is too small to close a metaball isosurface; inflating the *physical*
  radius to fix a coarse body is the bug above, not the fix.
- Bound contact as a **whole**, after summing all neighbours, not per pair: `2*g` total. Per-pair
  caps still accumulate into tens of g on the surface of a cluster.
- A dimensionless ratio applied to a radius must be applied as `w^(1/3)`; keep volume bookkeeping in
  `volumeM3` (summed for the puddle) and never let a breakup fraction silently redefine mass.

---

### Ground Fissures / Surface Fractures Painting Over Foliage or Vanishing Under Terrain

**Symptom.** A ground fissure VFX (such as Earth Crack) rendered on meadow or uneven hill maps (like `song_quao`) appeared as a 2D decal stamped on top of flower petals and grass stems, painting black rock over elevated foliage. Conversely, turning on `rlEnableDepthTest()` made the crack completely vanish under the terrain or grass canopy.

**Cause.**
1. Disabling depth testing (`rlDisableDepthTest()`) caused all fracture quads to overwrite the framebuffer unconditionally, stamping black rock over flowers and grass standing 20–50 cm in the air.
2. Disabling depth testing was originally used because the terrain mesh was rendered as a solid surface in the opaque pass without a cutout. Geometry placed at or below ground elevation ($Y \le Y_{\text{ground}}$) failed the GPU depth test ($Z_{\text{chasm}} > Z_{\text{ground}}$) against the already-rendered terrain.
3. On sloped hills, cross-section vertices sampled only the centerline height $Y_{\text{center}}$, causing lateral vertices on $10^\circ–20^\circ$ slopes to submerge underground by 5–10 cm.
4. Without aerodynamic parting, dense grass blades stood directly inside the fissure volume, occluding the crack when depth testing was enabled.

**Rule.**
- Always enable depth testing (`rlEnableDepthTest()`) for ground fractures so foreground grass blades and flowers properly occlude the crevice beneath them.
- Sample local terrain height per-vertex at each vertex's actual $(X, Z)$ coordinate (`ya0 = MapManager_GetGroundHeightAt(a0_x, a0_z) - dispA`) rather than assuming flat ground across the fracture width.
- Offset crack vertices slightly above the terrain surface ($+2\text{ mm}$ for chasm floor, $+8\text{--}12\text{ mm} + \text{heave}$ for rock shoulders) so they pass depth testing against the solid ground mesh ($Z_{\text{crack}} \le Z_{\text{ground}}$) while remaining far below the vegetation canopy ($Z_{\text{foliage}} \ll Z_{\text{crack}}$).
- Emit radial wind shockwaves (`Wind_SpawnRadialBlast`) along the active needle tip and opened fissure to dynamically part grass blades and wildflowers away from the chasm.

---

## Hierarchical Cross-Pattern Pin-Hole Infill vs 3x3 Loop in Depth Filtering (12/11/2026)

**Symptom.** The narrow-range bilateral depth filter (`core/liquid/shaders/liquid_depth_narrow_range.fs`) performed an unrolled 3x3 loop (8 texture fetches) on empty texels during hole filling (`u_fillHoles != 0`). Across high-resolution full-screen passes with fractured liquid sprays, this added millions of redundant texture lookups on borderline fragments.

**Cause.** >95% of isolated 1-texel pinholes in screen-space fluid depth maps touch at least one valid cardinal neighbour (Left, Right, Down, Up). Querying the full 3x3 neighbourhood unconditionally on every missing pixel wastes memory bandwidth.

**Rule.** Use a two-tiered hierarchical cross-pattern check: fetch cardinal 4 neighbours first (`min(min(nL, nR), min(nD, nU))`); only if all 4 cardinals are missing (`nearest >= 0.99999`) fetch the 4 diagonal corners. This eliminates 50% of texture lookups on typical pinhole boundaries.

---

## SSF occupancy tiles cost more than they save on MoltenVK (04/11/2026)

**Symptom.** The screen-space liquid surface carried an 8x8 occupancy-tile pass whose whole purpose is to
skip the expensive 2D narrow-range depth filter on empty tiles, yet turning it on made the frame *slower*:
the 5-body `WUXING_LIQUID_BENCH=1` fixture at 1280x720 went from 14.4 ms to 19.0 ms, and a single
`WATER ORB` from 16.3 ms to 20.0 ms. Interleaved A/B on a loaded machine still ordered the same way every
pair (15.7/16.1/21.2 ms without tiles vs 20.0/21.4/24.4 ms with them).

**Cause.** Tiles are 1/64 of the screen in pixels, but on MoltenVK the tile pass is a separate render pass
plus a barrier and a second binding of the tile texture. The fixed cost of that round trip is larger than
the per-pixel filter work it removes, and liquid bodies are small on screen anyway (a 0.45 m orb covers
~2% of a 720p frame), so most tiles were already empty and cheap.

**Rule.**
- Keep occupancy tiles **off by default**; they are an opt-in diagnostic (`WUXING_LIQUID_OCCUPANCY=1`),
  not an optimization. Re-enable them only after measuring an interleaved A/B on the target backend —
  never from the pixel fraction alone.
- Measure a pass that adds a render pass or a barrier by its *whole* round trip, not by the work it
  removes. On MoltenVK, "skip 98% of the taps" can still be a net loss.
- Related dead end, same file: sparse (concentric-ring) sampling of the filter disc is forbidden —
  `core/tests/liquid_filter_2d_test.c` records that it printed a visible dot grid. Taps must stay dense.

---

## A raymarched liquid body's thickness is not a fraction of the AABB chord (04/11/2026)

**Symptom.** The metaball 3D branch (`core/liquid/shaders/liquid_metaball3d.fs`) rendered every body as a
flat saturated balloon: the silhouette edge was as opaque as the core, and grazing rays — which pass
through a few millimetres of water — were shaded as if they had crossed a metre of it.

**Cause.** Thickness was estimated as `(tEnd - tHit) * 0.50 + interiorField * 0.80`. `tEnd` is the exit of
the *padded AABB*, not the exit of the isosurface, so the estimate grows with the box, not with the water.
Beer-Lambert absorption (`exp(-absorption * opticalPath)`), the refraction displacement, the
sub-surface term and `edgeCoverage = smoothstep(0.0, 0.025, thickness)` all read that number, so a wrong
thickness makes the whole body uniformly opaque — and no amount of extra specular or fresnel can recover
a silhouette that has no thin edge.

**Rule.**
- Walk the exit instead of estimating it: step inward from `tEnd` to the first isosurface crossing, then
  bisect 3 times. The exit is normally 1-3 steps from `tEnd`, so cap the loop (12 steps here) and keep the
  per-step blob evaluation loop identical to the raymarch's.
- Use the measured span for every downstream optical term. Do not mix a measured hit with an estimated
  span; the mismatch shows up as a hard rim on a body whose interior is transparent.
- The cost is in the noise on the orb fixture (28 blobs, min-of-3 pairs: 9.84/9.81/7.76 ms before vs
  9.79/8.41/8.71 ms after), because `activeCount` per pixel is only the handful of blobs the ray crosses.
  Verify with an interleaved A/B before assuming the extra loop needs a lower quality tier.

## A gas front must be placed at its scheduled ring time (28/11/2026)

- **Symptom.** Catch-up rings pile onto one radius after a slow frame.
- **Cause.** The rate accumulator emits multiple rings using the same
  frame-end position and intensity envelope.
- **Rule.** Place each ring using its own scheduled timestamp. Cap catch-up
  work and discard the oldest overdue rings when needed.
  Source `core/composition/common/vc_gas_shockwave.inl`.

## A fractional power can turn the edge of a mesh into NaN (06/12/2026)

- **Symptom.** The last row of a curved pressure mesh disappears or produces a broken edge.
- **Cause.** Single-precision `sinf(PI)` can round below zero. Raising that value to a fractional power yields NaN in the vertex position.
- **Rule.** Use a bounded profile with explicit finite endpoints and take the normal from the same profile's slope. The shockwave uses `Shockwave_Arch` in `core/composition/common/shockwave_profile.h`. The numerical guard is in `core/tests/shock_ring_test.c`.
