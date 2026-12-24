# Environment Volumetric API

`environment/volumetric/volumetric.h` owns the lifecycle of atmospheric fog and simulated volumes. Both use screen-space raymarching and depth-aware reconstruction into the scene color buffer.

## 1. Quick Reference

| Signature | Description |
|---|---|
| `void Volumetric_Init(int width, int height)` | Initializes fog and simulated volumes |
| `void Volumetric_Unload(void)` | Releases fog and simulated-volume resources |
| `void Volumetric_Update(float dt)` | Advances the admitted simulated volume |
| `bool Volumetric_HasPendingVFX(void)` | Checks for visible simulated density |
| `void Volumetric_PrepareVFX(Camera3D camera)` | Raymarches and denoises the simulated volume after scene depth is available |
| `void Volumetric_CompositeVFX(void)` | Blends the prepared volume in the VFX body pass |
| `void VolumetricFog_Resize(int width, int height)` | Notifies atmospheric fog of a resize for lazy target recreation |
| `void VolumetricFog_Render(Camera3D camera)` | Runs low-res raymarch and bilateral composite passes |
| `bool VolumetricFog_IsEnabled(void)` | Query master toggle |
| `void VolumetricFog_SetEnabled(bool enabled)` | Enable/disable volumetric pass |
| `void VolumetricFog_SetGodRayIntensity(float intensity)` | Adjust brightness of sunlight shafts |
| `float VolumetricFog_GetGodRayIntensity(void)` | Query god-ray intensity multiplier |

---

## 2. Calling Convention & Pipeline Position

`VolumetricFog_Render()` must be called **after** the 3D scene opaque pass finishes and `SceneTargets_SnapshotDepth()` has recorded the scene depth, and **before** post-processing (`PostFX_Draw()`):

```c
// In main.c render loop:
SceneTargets_SnapshotDepth();
// CompositeScreenSpaceVFX prepares the volume, then composites it in the VFX body pass.
CompositeScreenSpaceVFX(camera);
VolumetricFog_Render(camera);
PostFX_Draw(&postFXConfig);
```

Quality tier scaling:
- **`GFX_LOW` / `GFX_UNLIT`**: A volumetric fog request resolves to the analytical height-fog pass through `volumetric_fog_quality.h`.
- **`GFX_MED` / `GFX_HIGH` / `GFX_ULTRA`**: `volumetric_fog.c` uses
  6 / 18 / 32 steps without temporal history and 6 / 12 / 20 with history.

On High and Ultra with a full-resolution depth snapshot,
`volumetric_fog.c` evaluates fog at scene resolution. Height fog draws
directly into the scene. Raymarched fog uses a matching intermediate
target so each output pixel has a sample at its own depth, even when
adjacent rows on distant terrain differ by more than 2 m.

The raymarched tiers use depth-aware reconstruction in
`shaders/volumetric_composite.fs`. The 3×3 quadratic B-spline filters premultiplied radiance and
opacity together and rejects samples whose view-depth difference reaches the
configured threshold (2 m in `volumetric_fog.c`).

## 3. Simulated gas volumes

`volumetric_gas.h` replaces the former `core/gas/gas_system.h` header.
Use `VolumetricGas_Preset`, `VolumetricGas_Create`, `VolumetricGas_Inject`,
`VolumetricGas_SetVisibility`, `VolumetricGas_IsAlive` and
`VolumetricGas_Destroy` for the former `GasVolume_*` operations. The gas
descriptions, handles, and material enums retain their existing layout.
Read or reset the rolling CPU submission and simulation counters with
`VolumetricGas_GetPerfStats` and `VolumetricGas_ResetPerfStats`.

`volumetric_gas.c` admits one simulated volume for all gas VFX. Smoke, fire,
and energy each use density, temperature, and reaction fields. A rejected
request returns `GAS_VOLUME_INVALID`. The volume's visibility and scene-depth
occlusion are independent of the atmospheric fog mode and map fog volumes.

Gas Plume, Gas Vortex, Gas Shockwave, Gas Material Lab, and Flame Jet retain
their existing composition entry points in `core/composition/visual_composer.h`.

## Patch Log

| Date | Editor | Section edited | Based on which source | Tier |
|---|---|---|---|---|
| 2026-12-24 | Codex | §2 Native resolution with full depth | `volumetric_fog.c` | Ground-truth |
| 2026-12-12 | Codex | §2 Bilateral reconstruction | `shaders/volumetric_composite.fs` | Ground-truth |
| 2026-12-12 | Codex | §2 High and Ultra shaft sample counts | `volumetric_fog.c` | Ground-truth |
| 2026-10-03 | Codex | Reconstruction and quality tiers | core/volumetric/volumetric_fog.c; core/volumetric/shaders/volumetric_composite.fs | Ground-truth |
| 2026-12-03 | Codex | Volumetric lifecycle and simulated gas API | `volumetric.h`, `volumetric_gas.h`, `volumetric_gas.c`, `main.c` | Ground-truth |
