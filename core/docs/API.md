# Core Engine API — Index

> **Index-only, generated from `core/**/*.h` by `scripts/gen_core_api_index.sh`** (ground-truth signatures — never hand-edit the Signature Index; edit the headers and regenerate). This file is the map; the headers are the territory.
>
> - **How to USE these APIs** (patterns, worked examples, contracts, the "why"): [`API_GUIDE.md`](API_GUIDE.md) — the prose companion to this index.
> - **Struct fields / enum semantics:** open the header named in each section (structs are listed by name).
> - **Simulated volumetric VFX:** [Environment Volumetric API](../../environment/volumetric/docs/API.md).
> - **Composition layer** (`VFX_Compose*`, material/motion split): guidance in [`COMPOSITION_API.md`](COMPOSITION_API.md).
> - **Authoring a skill** (recipes, archetype skeletons): [`RECIPE.md`](../../skills/docs/RECIPE.md), [`SKELETONS.md`](../../skills/docs/SKELETONS.md).
> - **Traps:** [`LANDMINES.md`](LANDMINES.md) (core-local) + [`ENGINE_LANDMINES.md`](../../ENGINE_LANDMINES.md) (cross-cutting — read before touching GL/shaders).
> - **Code standards** (C99, memory, scale, shaders, auto-registry, aesthetic laws): [`AGENT_CODE_STANDARD.md`](../../AGENT_CODE_STANDARD.md). The rules below are the API-usage subset; that file is the full checklist.

## Critical usage rules (what bare signatures don't tell you)
- **No `malloc`/`free`** — static pools only. Load assets via `ResourceManager_Load*`; **never** call `UnloadShader`/`UnloadTexture` in skill code (the manager owns lifetimes).
- **Meter scale** (1 unit = 1 m): mesh radii ~0.10–0.20, force/gravity 3.0–7.0 (vs real 9.81), particle speed 1.0–3.0.
- **A system's `*_Init`/`*_Update`/`*_Draw`/`*_Unload` are the engine-loop lifecycle** — skill code does not call them; it calls the spawn/add entry points only. Exceptions are called out below.
- **Trails:** `SpawnTrailEntity` returns an id. `TRAIL_TYPE_PROJECTILE` self-terminates; manually-driven trails use `KillTrail` when their lifecycle ends. Curved lightning uses `LightningStroke_SpawnPath` so it retains the stroke shader's continuous field and HDR profile.
- **`VFXLight_Spawn` requires a `VFXPriority`** — a full pool evicts the lowest priority. Use `VFX_PRIORITY_HIGH_ULTIMATE` for casts that must not drop.
- **Granular Flow** supports a local secondary effect with `VFX_GranularConfig flow = VFX_Granular_Make(VFX_GRANULAR_JET, GRANULAR_MAT_ICE_SHARD, 96);` and `int handle = VFX_ComposeGranularEx(hand, target, &flow);`. Set `flow.inheritedVelocity` in m/s before casting to inherit motion. For an authored mix start with `VFX_Granular_FromPreset(...)`. A nonzero seed reproduces birth samples. The tester owns the live config.
- **Granular lifetime** returns 0 on rejection, a positive handle for a ground simulation or -1 for airborne tracers. Stop a ground cast with `VFX_KillGranular(handle)`. Dust and free tracers expire naturally. Up to 32 ground casts share the available grain budget, the first active cluster's receiver plane, physical contacts and four spatial waves. `localOnly` suppresses publication to Motion. Use `airborneFree` for wind-driven particles without ground contacts. For custom emitter schedules use `EmissionSink_Granular` and flush its batch.
- **Water** uses `LiquidSurface_ProfileDesc(LIQUID_MOTION_WATER)` for SSF, `LiquidSWE_DefaultDesc()` for SWE, `LiquidMesh_*` for sculpted refractive 3D tubes/strokes/jets/torn splash crowns (drawn inside `VFX_Compose_DrawRefraction`), and `LiquidDroplets_*` for zero-allocation ballistic refracting water beads/mist/glints (auto-rippling map water on impact). Override body, crest and foam together. `LiquidSWESample.columnMetres` is local thickness before view-angle correction in `core/shaders/common/liquid_water.glsl`.
- **Metaballs:** call `MetaballFX_RegisterBlob` every frame per blob (1-frame lifetime); never call `MetaballFX_Prepare`, `MetaballFX_Composite`, or `MetaballFX_DrawRegistered` from skill code.
- **ScreenDistort:** skills only call `ScreenDistort_Add` (auto-expires after `lifetime`); the rest is engine lifecycle.
- **VFX rendering:** manager batches enter `VFXRender_BeginPass(BODY/EMISSION)` once per frame-wide pass. Standalone particle/ribbon/mesh draws use `VFXRender_BeginAppearance` or `VFXRender_BeginDraw`; the scope owns target, blend, depth-write and mandatory flushes. Never call `ScreenDistort_BeginVFX*` or hand-roll blend/depth state in feature code.
- **EffectMaterial:** existing `Material_Begin/End` is the compatibility path and does not own blend state. New surface-aware materials load through `Material_LoadCustomVFX`/`Material_LoadCustomShaderVFX` and must draw through `Material_BeginVFX/EndVFX`, which structurally pairs the shader output permutation with its blend law and rejects additive/BODY or alpha-premultiplied/EMISSION drift before changing state.
- **Custom shader textures:** bind via `SetShaderValueTexture`, not `rlActiveTextureSlot`/`rlEnableTexture` — see `LANDMINES.md`.
- **Cooldowns** are keyed `(skillIndex, agentId)`; call `SkillManager_TriggerCooldown` at cast, `SkillManager_CanCast` to gate.
- **Composition rule:** element colors/gradients/force-fields come from `VFX_Material(VC_MAT_*)`; motion math (orbit/ring/jitter/breathe) from `vc_motion.h`. Assemble new `VFX_Compose*` from material + motion + primitives — hard-coded colors only for deliberate identity breaks, with a comment.
- **`CameraFX_Shake` defaults to 0** — never add camera shake to a default skill; expose it as a tunable defaulting to 0.

## Element colors
`ELEMENT_COLOR_{WATER,WOOD,FIRE,EARTH,METAL,TAIJI}` (see `core/presets/vfx_presets.h`). Use these, not ad-hoc RGB, except for deliberate identity breaks.

---

## Signature Index (by header)

### `core/resource_manager.h`
```c
  void ResourceManager_Init(void);
  void ResourceManager_Unload(void);
  Texture2D ResourceManager_LoadTexture(const char *filePath);
  Texture2D ResourceManager_LoadTextureVariant(const char *filePath, bool generateMipmaps, int filter, int wrap);
  Shader ResourceManager_LoadShader(const char *vsFilePath, const char *fsFilePath);
  Shader ResourceManager_LoadShaderVariant(const char *vsFilePath, const char *fsFilePath, const char *defines);
  Sound ResourceManager_LoadSound(const char *filePath);
  Font ResourceManager_LoadFont(const char *filePath, int baseSize);
  Model ResourceManager_LoadModel(const char *filePath);
  ModelAnimation *ResourceManager_LoadModelAnimations(const char *filePath, int *outCount);
```

### `core/vfx_surface_registry.h`
```c
  const VFX_SurfaceProfile *VFX_SurfaceRegistry_Get(VFX_SurfaceId id);
```
**Enums:** VFX_SurfacePrimitive { VFX_SURFACE_PRIMITIVE_RIBBON,VFX_SURFACE_PRIMITIVE_TUBE,VFX_SURFACE_PRIMITIVE_PUFF,VFX_SURFACE_PRIMITIVE_FIRE_TONGUE,VFX_SURFACE_PRIMITIVE_DECAL,VFX_SURFACE_PRIMITIVE_DISC };VFX_SurfaceWrap { VFX_SURFACE_WRAP_CLAMP,VFX_SURFACE_WRAP_REPEAT } VFX_SurfaceFilter { VFX_SURFACE_FILTER_BILINEAR,VFX_SURFACE_FILTER_POINT };VFX_SurfaceBlend { VFX_SURFACE_BLEND_CONSUMER_DEFINED,VFX_SURFACE_BLEND_ALPHA,VFX_SURFACE_BLEND_ADDITIVE,VFX_SURFACE_BLEND_MULTIPLIED } VFX_SurfaceRole { VFX_SURFACE_ROLE_TRAIL,VFX_SURFACE_ROLE_RESIDUE,VFX_SURFACE_ROLE_SCORCH,VFX_SURFACE_ROLE_IMPACT,VFX_SURFACE_ROLE_RUNE };VFX_SurfaceId { VFX_SURFACE_ENERGY_RIBBON,VFX_SURFACE_SMOKE_STRAND,VFX_SURFACE_ENERGY_TUBE,VFX_SURFACE_SMOKE_ROIL_NIAGARA,VFX_SURFACE_SMOKE_PUFF_DARK_NIAGARA,VFX_SURFACE_SMOKE_PUFF_LIGHT_NIAGARA,VFX_SURFACE_SMOKE_WISPY_NIAGARA,VFX_SURFACE_FIRE_TONGUE,VFX_SURFACE_FIRE_PUFF,VFX_SURFACE_FIRE_VOLUME,VFX_SURFACE_FIRE_ROIL_NIAGARA,VFX_SURFACE_FIREBALL_NIAGARA,VFX_SURFACE_PLASMA_WISPS_NIAGARA,VFX_SURFACE_FIRE_TONGUE_01,VFX_SURFACE_SMOKE_PUFF_DENSE,VFX_SURFACE_PLASMA_WISPS_VORTEX,VFX_SURFACE_EXPLOSION_CORE_NIAGARA,VFX_SURFACE_EXPLOSION_ROIL_NIAGARA,VFX_SURFACE_EXPLOSION_BURST_NIAGARA,VFX_SURFACE_EXPLOSION_WIDE_NIAGARA,VFX_SURFACE_LENS_FLARE_STAR_NIAGARA,VFX_SURFACE_LENS_FLARE_STREAK_NIAGARA,VFX_SURFACE_MUZZLE_FLASH_FRONT_NIAGARA,VFX_SURFACE_MUZZLE_FLASH_SIDE_NIAGARA,VFX_SURFACE_MUZZLE_FLASH_SPHERE_NIAGARA,VFX_SURFACE_DECAL_RESIDUE,VFX_SURFACE_DECAL_SCORCH,VFX_SURFACE_DECAL_FROST,VFX_SURFACE_DECAL_IMPACT,VFX_SURFACE_DECAL_RUNE,VFX_SURFACE_VOLUME_SMOKE,VFX_SURFACE_VOLUME_FIRE,VFX_SURFACE_VOLUME_STEAM,VFX_SURFACE_VOLUME_NOISE,VFX_SURFACE_VOLUME_ENERGY,VFX_SURFACE_VOLUME_INK,VFX_SURFACE_COUNT }
**Structs** (fields in header): VFX_SurfaceProfile

### `core/tuning.h`
```c
  void Tuning_Init(const char *configPath);
  bool Tuning_RegisterFloat(const char *key, float *value, float defaultValue);
  void Tuning_Update(void);
  void Tuning_Reload(void);
  bool Tuning_LoadFloatsFromPath(const char *path, const char *const *keys, float *outValues, int count);
  bool Tuning_SaveFloats(const char *path, const char *const *keys, const float *values, int count);
```

### `core/granular/granular_sim.h`
```c
  const GranularMaterialProfile *GranularSim_GetMaterialProfile(GranularMaterialId id);
  bool GranularSim_Init(void);
  void GranularSim_Unload(void);
  void GranularSim_Reset(void);
  int GranularSim_SpawnCluster(const GranularGrainState *grains, int count, Vector3 receiverPoint, Vector3 receiverNormal);
  int GranularSim_AppendCluster(const GranularGrainState *grains, int count, Vector3 receiverPoint, Vector3 receiverNormal);
  int GranularSim_ScatterBed(Vector3 center, float radius, int count, const GranularMaterialId *palette, int paletteCount, float grainRadius, float lifetime, unsigned int seed);
  int GranularSim_SpawnWave(const GranularWaveDesc *wave);
  void GranularSim_ClearWaves(void);
  void GranularSim_ApplyForceImpulse(Vector3 center, float radius, Vector3 forceAccel, float swirlRadPerSec);
  void GranularSim_SetTornadoFunnel(Vector3 basePos, float baseRadius, float topRadius, float height, float swirlSpeed, float updraftSpeed, bool active);
  void GranularSim_SetTornadoFunnelEx(Vector3 basePos, float baseRadius, float topRadius, float height, float swirlSpeed, float updraftSpeed, float swayAmp, float implosionPull, bool active);
  void GranularSim_ReleaseHaboobBurst(Vector3 epicenter, float radius, float radialSpeed, float tangentialSpeed, float updraftSpeed);
  void GranularSim_Update(float dt);
  void GranularSim_DrawBody(Camera3D camera);
  void GranularSim_DrawShadowPass(void);
  int GranularSim_GetActiveCount(void);
  int GranularSim_GetAvailableCount(void);
  void GranularSim_RemoveOwner(int owner);
  unsigned int GranularSim_GetGeneration(void);
  GranularSimStats GranularSim_GetStats(void);
  void GranularSim_ClearMapBed(void);
  int GranularSim_SeedMapBedFromGrains(const GranularGrainState *grains, int count);
  int GranularSim_SeedExternalMapBed(const GranularGrainState *grains, int count, GranularBedWakeFn onWake, void *ctx);
  int GranularSim_SeedMapBed(Vector3 center, float radius, int count, const GranularMaterialId *mats, int matCount, unsigned int seed);
  int GranularSim_WakeMapBedNear(Vector3 center, float radius, Vector3 impulse);
  int GranularSim_GetMapBedCount(void);
  float GranularSim_StepCpuDeterministic(GranularGrainState *grains, int count, const GranularMaterialProfile *mat, float dt, Vector3 receiverPoint, Vector3 receiverNormal);
  float GranularSim_StepCpuDeterministicWithWaves(GranularGrainState *grains, int count, const GranularMaterialProfile *matOverride, GranularWaveDesc *waves, int waveCount, float dt, float elapsedTime, Vector3 receiverPoint, Vector3 receiverNormal);
```
**Enums:** GranularMaterialId { GRANULAR_MAT_DESERT_SAND,GRANULAR_MAT_COARSE_GRAVEL,GRANULAR_MAT_LOESS_SOIL,GRANULAR_MAT_GOLD_IRON_SAND,GRANULAR_MAT_VOLCANIC_ASH,GRANULAR_MAT_DRY_LEAF,GRANULAR_MAT_FRESH_LEAF,GRANULAR_MAT_DRY_TWIG,GRANULAR_MAT_FLOWER_PETAL,GRANULAR_MAT_ICE_SHARD,GRANULAR_MAT_SNOW_POWDER,GRANULAR_MAT_CRYSTAL_SHARD,GRANULAR_MAT_METAL_SHARD,GRANULAR_MAT_SHALE_SHARD,GRANULAR_MAT_COUNT };GranularMorphology { GRANULAR_MORPH_FINE_CONTINUUM,GRANULAR_MORPH_ANGULAR_CLOD,GRANULAR_MORPH_PLANAR_LAMINA,GRANULAR_MORPH_ELONGATED_TWIG,GRANULAR_MORPH_CRYSTAL_SHARD,GRANULAR_MORPH_METAL_SHARD,GRANULAR_MORPH_SHALE_SLAB } GranularWaveKind { GRANULAR_WAVE_NONE,GRANULAR_WAVE_RADIAL_IMPULSE,GRANULAR_WAVE_CONICAL_FUNNEL,GRANULAR_WAVE_SPIRAL_CONVERGE,GRANULAR_WAVE_TRAVELLING_JET }
**Structs** (fields in header): GranularMaterialProfile, GranularWaveDesc, GranularGrainState, GranularSimStats

### `core/liquid/liquid_motion.h`
_Inline helpers / macros only — see header._
**Enums:** LiquidMotionProfile { LIQUID_MOTION_WATER,LIQUID_MOTION_POISON,LIQUID_MOTION_MUD,LIQUID_MOTION_LAVA,LIQUID_MOTION_LIQUID_METAL }
**Structs** (fields in header): LiquidMotionDesc

### `core/liquid/liquid_external_field.h`
_Inline helpers / macros only — see header._

### `core/liquid/liquid_body_recipe.h`
_Inline helpers / macros only — see header._
**Enums:** LiquidBodyPhase { LIQUID_BODY_FLIGHT,LIQUID_BODY_IMPACT,LIQUID_BODY_SETTLE }
**Structs** (fields in header): LiquidBodyRecipe, LiquidBodyContext, LiquidBodySeed

### `core/liquid/liquid_impact.h`
```c
  void LiquidImpact_SpawnWater(const LiquidImpactEvent *event);
  void LiquidImpact_SetCollisionQuery(LiquidImpactCollisionQueryFn query, void *userData);
  void LiquidImpact_Update(float dt);
  void LiquidImpact_Draw(void);
  void LiquidImpact_GetStats(int *active, int *max);
```
**Enums:** LiquidImpactBackend { LIQUID_IMPACT_BACKEND_FORCE_FIELD,LIQUID_IMPACT_BACKEND_PBD }
**Structs** (fields in header): LiquidImpactCollision, LiquidImpactEvent

### `core/liquid/liquid_surface.h`
```c
  LiquidDesc LiquidSurface_DielectricDesc(Color body, Color glow, Color soft);
  LiquidDesc LiquidSurface_ProfileDesc(LiquidMotionProfile profile);
  int LiquidSurface_BindMaterial(const LiquidDesc *desc);
  int LiquidSurface_CurrentMaterial(void);
  bool LiquidSurface_RequestBody(LiquidSurfacePriority priority, Vector3 center, float worldRadius, bool alreadyRunning);
  void LiquidSurface_SetReconstructionRadiusFor(LiquidSurfacePriority priority, float radius);
  void LiquidSurface_Init(int width, int height);
  void LiquidSurface_Unload(void);
  void LiquidSurface_SetMaterialColors(Color body, Color glow, Color soft);
  void LiquidSurface_SetReconstructionRadius(float radius);
  void LiquidSurface_HintBody(Vector3 center, float worldRadius);
  void LiquidSurface_RegisterParticle(Vector3 position, float radius);
  void LiquidSurface_RegisterEllipsoid(Vector3 position, Vector3 radii);
  bool LiquidSurface_SubmitParticleStream(const ParticleRenderStream *stream);
  LiquidSurfaceStats LiquidSurface_GetStats(void);
  bool LiquidSurface_HasPending(void);
  void LiquidSurface_Capture(Camera3D camera);
  void LiquidSurface_Composite(void);
```
**Enums:** LiquidClass { LIQUID_CLASS_DIELECTRIC,LIQUID_CLASS_EMISSIVE,LIQUID_CLASS_CONDUCTOR };LiquidSurfacePriority { LIQUID_PRIORITY_MINION,LIQUID_PRIORITY_BASIC,LIQUID_PRIORITY_CAST,LIQUID_PRIORITY_ULTIMATE }
**Structs** (fields in header): LiquidDesc, LiquidSurfaceStats

### `core/liquid/liquid_swe.h`
```c
  void LiquidSWE_Init(void);
  void LiquidSWE_Unload(void);
  LiquidSWEDesc LiquidSWE_DefaultDesc(void);
  int LiquidSWE_Spawn(const LiquidSWEDesc *desc);
  void LiquidSWE_Kill(int handle);
  void LiquidSWE_Stop(int handle);
  void LiquidSWE_SetOrigin(int handle, Vector3 origin, Vector3 forward);
  bool LiquidSWE_IsAnyActive(void);
  void LiquidSWE_ClearEmitters(int handle);
  void LiquidSWE_AddEmitter(int handle, const LiquidSWEEmitter *emitter);
  void LiquidSWE_SetManifold(int handle, int slot, const LiquidSWEManifold *manifold);
  void LiquidSWE_Update(float dt);
  void LiquidSWE_Draw3D(Camera3D cam);
  void LiquidSWE_DrawShadowPass(void);
  bool LiquidSWE_GetStats(int handle, float *outMaxH, float *outTotalVolume, float *outMaxFoam);
  bool LiquidSWE_GetCell(int handle, int ix, int iz, float *outH, float *outB, float *outFoam, float *outWetness);
  float LiquidSWE_GetCryoProgress(int handle);
  Vector3 LiquidSWE_EvalWhipSpine3D(float s, float tau, Vector2 origXZ, Vector2 targetXZ, float archH, float latCurve, float swaySign, float phase);
  Vector3 LiquidSWE_EvalHydroTrajectory3D(float s, Vector2 origXZ, Vector2 targetXZ, float archH, float latCurve, float swaySign, float phase);
  Vector3 LiquidSWE_EvalTwinHorizontalWhip3D(float uLong, float tau, Vector2 origXZ, Vector2 targetXZ, float planeH, float orbR, float swaySign, float phase);
  LiquidSWESample LiquidSWE_EvalManifoldPoint(const LiquidSWEManifold *manifold, float uLong, float uCross, float localH);
```
**Enums:** LiquidSWEShapeType { LIQUID_SWE_SHAPE_SPHERE,LIQUID_SWE_SHAPE_TAI_CHI_WHIP,LIQUID_SWE_SHAPE_TORUS_CHAKRAM,LIQUID_SWE_SHAPE_WATER_SPOUT,LIQUID_SWE_SHAPE_OCTOPUS_FORM,LIQUID_SWE_SHAPE_CURLING_WAVE,LIQUID_SWE_SHAPE_TWIN_WHIP,LIQUID_SWE_SHAPE_COUNT };LiquidSWEPattern { LIQUID_SWE_PATTERN_TIDAL_WAVE,LIQUID_SWE_PATTERN_RADIAL_DELUGE,LIQUID_SWE_PATTERN_TWIN_TIDAL,LIQUID_SWE_PATTERN_TAI_CHI_WHIP,LIQUID_SWE_PATTERN_ORBITAL_CHAKRAM,LIQUID_SWE_PATTERN_WATER_SPOUT,LIQUID_SWE_PATTERN_OCTOPUS_FORM,LIQUID_SWE_PATTERN_CURLING_WAVE,LIQUID_SWE_PATTERN_TRIPLE_DISCS,LIQUID_SWE_PATTERN_TWIN_WHIPS,LIQUID_SWE_PATTERN_AVATAR_STATE,LIQUID_SWE_PATTERN_GLACIAL_SURGE,LIQUID_SWE_PATTERN_FROZEN_OCTOPUS,LIQUID_SWE_PATTERN_COUNT }
**Structs** (fields in header): LiquidSWEEmitter, LiquidSWEManifold, LiquidSWEDesc, LiquidSWESample

### `core/liquid/liquid_mesh.h`
```c
  void LiquidMesh_Init(void);
  Shader LiquidMesh_GetShader(void);
  void LiquidMesh_Unload(void);
  Texture2D LiquidMesh_GetWaveTexture(void);
  bool LiquidMesh_Begin(Camera3D cam, float time, Color deepColor, Color shallowColor, Color foamColor);
  void LiquidMesh_SetMaterialParams(float transmission, float roughness, float ior, float emission);
  void LiquidMesh_End(void);
  void LiquidMesh_DrawTube(int steps, int rings, LiquidMeshTubeEvalFn evalFn, void *userData, LiquidMeshKind kind, float rough, Vector3 refUp, float time, float fade);
  void LiquidMesh_DrawStroke(const LiquidMeshControlPt *pts, int count, int detail, int rings, LiquidMeshKind kind, float foam, float rough, Vector3 refUp, float time, float fade);
  void LiquidMesh_DrawBallisticJet(Vector3 origin, Vector3 initVel, float gravity, float age, float life, float width0, float aspectY, int steps, int rings, LiquidMeshKind kind, float phaseSeed, float time, float fade);
  void LiquidMesh_DrawTornCrown(Vector3 center, float age, float duration, float baseRadius, float expandSpeed, float peakHeight, int cells, int layers, float phaseOffset, float time, float fade);
  void LiquidMesh_DrawOrientedCrown(Vector3 center, Vector3 surfaceNormal, Vector3 forwardHint, float arcSpanRad, float age, float duration, float baseRadius, float expandSpeed, float peakHeight, int cells, int layers, float phaseOffset, float time, float fade);
  void LiquidMesh_DrawSlashArc(Vector3 center, Vector3 forward, Vector3 planeNormal, float radius, float arcSpanRad, float bladeWidth, float thickness, float sweepProgress, float curlAmount, int arcSteps, int crossSteps, float time, float fade);
  LiquidMeshSheetSample LiquidMesh_EvalSheetPoint(const LiquidMeshSheetDesc *desc, float u, float v, float now);
  void LiquidMesh_DrawLagrangianSheet(const LiquidMeshSheetDesc *desc, float now, int cols, int rows, float fade);
```
**Enums:** LiquidMeshKind { LIQUID_MESH_KIND_WATER_BODY,LIQUID_MESH_KIND_FOAMY_CREST,LIQUID_MESH_KIND_DARK_SOCKET,LIQUID_MESH_KIND_GLOW_EYE,LIQUID_MESH_KIND_CRYSTAL_FANG,LIQUID_MESH_KIND_DARK_MAW,LIQUID_MESH_KIND_TORN_CROWN,LIQUID_MESH_KIND_LAGRANGIAN_SHEET };LiquidMeshSheetMode { LIQUID_SHEET_RADIAL_CROWN,LIQUID_SHEET_REBOUND_JET,LIQUID_SHEET_OUTER_SPLASH,LIQUID_SHEET_WAKE_FAN,LIQUID_SHEET_SLASH_LEFT,LIQUID_SHEET_SLASH_RIGHT }
**Structs** (fields in header): LiquidMeshSheetDesc, LiquidMeshSheetSample, LiquidMeshTubeSample, LiquidMeshControlPt

### `core/liquid/liquid_droplets.h`
```c
  void LiquidDroplets_Init(void);
  void LiquidDroplets_Unload(void);
  void LiquidDroplets_Clear(void);
  void LiquidDroplets_Update(float dt);
  void LiquidDroplets_Draw(Camera3D cam);
  bool LiquidDroplets_HasActive(void);
  int LiquidDroplets_GetActiveCount(void);
  void LiquidDroplets_SpawnSingleEx(Vector3 pos, Vector3 vel, float radius, float alpha, float lifetime, float gravity, float drag, float bounce, float windInfluence, LiquidDropletStyle style, bool rippleOnWater);
  void LiquidDroplets_SpawnDelayedEx(Vector3 pos, Vector3 vel, float radius, float alpha, float delaySec, float lifetime, float gravity, float drag, float bounce, float windInfluence, LiquidDropletStyle style, bool rippleOnWater);
  void LiquidDroplets_SpawnSingle(Vector3 pos, Vector3 vel, float radius, float alpha, float lifetime, float gravity, float drag, LiquidDropletStyle style, bool rippleOnWater);
  void LiquidDroplets_SpawnOriented(const LiquidDropletEmitParams *params);
  void LiquidDroplets_SpawnFromSheet(const LiquidMeshSheetDesc *sheet, float now, int density, float amountScale, bool spawnMist, bool rippleOnWater);
  void LiquidDroplets_SpawnBurst(Vector3 origin, Vector3 direction, int count, float speedMin, float speedMax, float spreadRad, float sizeScale, bool includeMist);
  void LiquidDroplets_SpawnCrownSplash(Vector3 center, float radius, int count, float intensity);
  void LiquidDroplets_SpawnStreamShed(Vector3 pos, Vector3 flowVel, float scatterRadius, int count, float sizeScale);
```
**Enums:** LiquidDropletStyle { LIQUID_DROPLET_BEAD,LIQUID_DROPLET_MIST,LIQUID_DROPLET_FOAM_FLECK,LIQUID_DROPLET_STREAK,LIQUID_DROPLET_GLINT };LiquidDropletEmitShape { LIQUID_EMIT_POINT_BURST,LIQUID_EMIT_CONE_SPRAY,LIQUID_EMIT_DISC_RING,LIQUID_EMIT_ARC_FAN,LIQUID_EMIT_LINE_CURTAIN,LIQUID_EMIT_VORTEX_SWIRL }
**Structs** (fields in header): LiquidDropletEmitParams

### `core/liquid/liquid_medium.h`
_Inline helpers / macros only — see header._
**Enums:** LiquidMediumId { LIQUID_MEDIUM_WATER,LIQUID_MEDIUM_POISON,LIQUID_MEDIUM_MUD,LIQUID_MEDIUM_LAVA,LIQUID_MEDIUM_LIQUID_METAL,LIQUID_MEDIUM_COUNT }
**Structs** (fields in header): LiquidMediumDesc

### `core/liquid/liquid_ballistic.h`
_Inline helpers / macros only — see header._
**Structs** (fields in header): LiquidBallisticSolution

### `core/force_field.h`
_Inline helpers / macros only — see header._
**Enums:** ForceType { FORCE_GRAVITY_DIR,FORCE_GRAVITY_POINT,FORCE_VORTEX,FORCE_WIND,FORCE_NOISE_PERLIN,FORCE_NOISE_CURL,FORCE_DRAG,FORCE_VISCOSITY,FORCE_RADIAL_AXIS,FORCE_VORTEX_AXIS,FORCE_VECTOR_TEXTURE,FORCE_RECEIVER_PLANE }
**Structs** (fields in header): ForceLayer, ForceField, ForceLayerGPU, ForceFieldGPU

### `core/motion/motion_path.h`
_Inline helpers / macros only — see header._
**Structs** (fields in header): MotionPath, MotionPathSample

### `core/motion/motion_path_transport.h`
_Inline helpers / macros only — see header._
**Structs** (fields in header): MotionPathTransport, MotionPathTransportSnapshot, MotionPathTransportState

### `core/motion/motion_flow.h`
_Inline helpers / macros only — see header._
**Enums:** MotionFlowDomain { MOTION_FLOW_TUBE,MOTION_FLOW_SPHERE }
**Structs** (fields in header): MotionFlowDesc, MotionFlowNoiseDerivative, MotionFlowSpectrum

### `core/motion/physical_field.h`
_Inline helpers / macros only — see header._
**Enums:** FieldShape { FIELD_SPHERE,FIELD_CAPSULE,FIELD_BOX,FIELD_PATH_TUBE };FieldTrajectoryMode { FIELD_TRAJECTORY_STATIC,FIELD_TRAJECTORY_PATH } ReceiverMode { RECEIVER_FREE,RECEIVER_ROOTED,RECEIVER_STATIC,RECEIVER_KINEMATIC,RECEIVER_TRACER };ForceLawType { FORCE_LAW_NEWTONS,FORCE_LAW_ACCELERATION,FORCE_LAW_RADIAL_ATTRACTION,FORCE_LAW_SPRING,FORCE_LAW_BUOYANCY,FORCE_LAW_DRAG,FORCE_LAW_PATH_GUIDE,FORCE_LAW_MOVING_GUIDE,FORCE_LAW_CURL_FORCE } GuidePreset { GUIDE_MANUAL,GUIDE_LOOSE,GUIDE_BALANCED,GUIDE_TIGHT };BodyLaminaPreset { BODY_LAMINA_LEAF_DRY,BODY_LAMINA_LEAF_FRESH,BODY_LAMINA_PETAL_FRESH }
**Structs** (fields in header): FieldVolume, FieldTransform, FieldTrajectory, FieldLifetime, BodyPhysicalProperties, MediumProperties, ReceiverConstraints, GuideTuning, GuideController, ForceLaw, FlowField, FieldDesc, FieldControllerResponse, FieldSample, ThinLaminaMaterial, FieldPreparedQuery

### `core/motion/motion_frame.h`
```c
  MotionFrameHandle MotionFrame_Create(Matrix transform);
  bool MotionFrame_Update(MotionFrameHandle handle,Matrix transform,float dt,bool discontinuity);
  void MotionFrame_Destroy(MotionFrameHandle handle);
  void MotionFrame_Reset(void);
  bool MotionFrame_Snapshot(MotionFrameHandle handle,Vector3 localOffset,MotionFrameSnapshot *snapshot);
```
**Structs** (fields in header): MotionFrameSnapshot, MotionFrameSlot, MotionFrameRegistry

### `core/motion/motion_fields.h`
```c
  MotionGuideDesc MotionGuide_Default(void);
  MotionTargetDesc MotionTarget_Default(void);
  FieldDesc MotionField_Default(void);
  MotionFieldHandle MotionFields_CreateField(const FieldDesc *desc);
  bool MotionFields_SetObstacles(MotionFieldHandle handle, const MotionObstacle *obstacles, int count, MotionObstacleResponse response);
  bool MotionFields_SetTransform(MotionFieldHandle handle,const FieldTransform *transform);
  bool MotionFields_BindFrame(MotionFieldHandle handle,MotionFrameHandle frame, const FieldTransform *localFrame);
  void MotionFields_RefreshFrames(void);
  MotionFieldHandle MotionFields_SpawnStaticAttractor(Vector3 center, float radiusM, float pullStrengthN, float durationSec, float attackSec, float fadeSec);
  MotionFieldHandle MotionFields_SpawnMovingGuide(const MotionPath *path, float speedMps, float radiusM, float pullStrengthN, float swirlSpeedMps, float turbulenceSpeedMps, float durationSec);
  MotionFieldHandle MotionFields_SpawnStaticVortex(Vector3 center, Vector3 axis, float radiusM, float swirlSpeedMps, float inwardPullN, float durationSec, float attackSec, float fadeSec);
  MotionFieldHandle MotionFields_SpawnMovingTornado(const MotionPath *path, float travelSpeedMps, float radiusM, float pullStrengthN, float swirlSpeedMps, float updraftMps, float durationSec);
  MotionFieldHandle MotionFields_SpawnTornadoColumn(Vector3 origin, const MotionPath *path, float travelSpeedMps, float radiusM, float heightM, float inwardPullN, float swirlSpeedMps, float updraftMps, float turbulenceSpeedMps, float durationSec);
  MotionFieldHandle MotionFields_SpawnRadialBurst(Vector3 center, float radiusM, float outwardForceN, float upwardAccelMps2, float turbulenceSpeedMps, float durationSec, float attackSec, float fadeSec);
  MotionFieldHandle MotionFields_SpawnPressureWave(Vector3 center, float speedMps, float halfWidthM, float peakForceN, float decayDistanceM, float durationSec, float attackSec, float fadeSec, unsigned int receiverMask);
  MotionFieldHandle MotionFields_SpawnToroidalFlow(const MotionToroidalDesc *desc);
  MotionFieldHandle MotionFields_SpawnDirectionalPressureWave(const MotionDirectionalWaveDesc *desc);
  MotionFieldHandle MotionFields_SpawnTerrainPressureWave(const MotionTerrainWaveDesc *desc, MotionTerrainHeightFn sampleHeight,void *userData);
  MotionFieldHandle MotionFields_SpawnThermalPlume(const MotionThermalPlumeDesc *desc);
  MotionFieldHandle MotionFields_CreateWake(const MotionWakeDesc *desc);
  bool MotionFields_RecordWake(MotionFieldHandle handle, Vector3 position, Vector3 velocityMps, bool discontinuity);
  bool MotionFields_EndWake(MotionFieldHandle handle);
  void MotionFields_SampleBody(Vector3 position, Vector3 velocity, const BodyPhysicalProperties *body, const MediumProperties *medium, const ReceiverConstraints *constraints, float dt, unsigned int mask, MotionReceiver *receiver, FieldSample *sample);
  void MotionFields_SampleSpatialBodyAtOffset(Vector3 position, Vector3 velocity, const BodyPhysicalProperties *body, const MediumProperties *medium, const ReceiverConstraints *constraints, float dt, float timeOffset, unsigned int mask, MotionReceiver *receiver, FieldSample *out);
  void MotionFields_SampleBodyAtOffset(Vector3 position, Vector3 velocity, const BodyPhysicalProperties *body, const MediumProperties *medium, const ReceiverConstraints *constraints, float dt, float timeOffsetSec, unsigned int mask, MotionReceiver *receiver, FieldSample *sample);
  void MotionFields_SampleExternalBody(Vector3 position, Vector3 velocity, const BodyPhysicalProperties *body, const MediumProperties *medium, const ReceiverConstraints *constraints, unsigned int mask, FieldSample *sample);
  void MotionFields_SampleExternalBodyStep(Vector3 position, Vector3 velocity, const BodyPhysicalProperties *body, const MediumProperties *medium, const ReceiverConstraints *constraints, float dt, unsigned int mask, FieldSample *sample);
  void MotionFields_Reset(void);
  void MotionFields_Update(float dt);
  MotionFieldHandle MotionFields_CreateGuide(const MotionGuideDesc *desc);
  MotionFieldHandle MotionFields_CreateTarget(const MotionTargetDesc *desc);
  bool MotionFields_IsAlive(MotionFieldHandle handle);
  void MotionFields_Stop(MotionFieldHandle handle);
  int MotionFields_GetGuideCount(void);
  int MotionFields_GetTargetCount(void);
  void MotionFields_Sample(Vector3 position, Vector3 velocity, float massKg, float dt, unsigned int mask, MotionReceiver *receiver, MotionFieldSample *sample);
  void MotionFields_SampleAnchored(Vector3 position, Vector3 velocity, float massKg, float dt, unsigned int mask, MotionFieldSample *sample);
  bool MotionFields_GetAnchoredBounds(unsigned int mask, Vector3 *minimum, Vector3 *maximum);
  MotionArrivalMode MotionFields_AdvanceReceiver(MotionReceiver *receiver, Vector3 previous, Vector3 current, Vector3 velocity);
  bool MotionFields_GetArrival(MotionFieldHandle guide, MotionArrivalProfile *out);
  bool MotionFields_GetPathTransport(MotionFieldHandle field, MotionPathTransportSnapshot *snapshot);
  bool MotionFields_Capture(MotionFieldHandle guide, Vector3 position, MotionReceiver *receiver);
  int MotionFields_CollectFogCarvers(MotionFogCarverDesc *out, int maxCount);
```
**Enums:** MotionReceiverMask { MOTION_RECEIVER_PARTICLE,MOTION_RECEIVER_FOLIAGE,MOTION_RECEIVER_ALL,MOTION_RECEIVER_TRAIL,MOTION_RECEIVER_MESH,MOTION_RECEIVER_ALL_COMPONENTS,MOTION_RECEIVER_FOG,MOTION_RECEIVER_CLOTH,MOTION_RECEIVER_WATER,MOTION_RECEIVER_GRANULAR,MOTION_RECEIVER_ALL_ENV };MotionFormation { MOTION_FORMATION_STREAM,MOTION_FORMATION_SHELL } MotionGuideMode { MOTION_GUIDE_SUSTAINED,MOTION_GUIDE_PULSE };MotionArrivalMode { MOTION_ARRIVAL_RELEASE,MOTION_ARRIVAL_DESTROY,MOTION_ARRIVAL_HOLD,MOTION_ARRIVAL_ORBIT }
**Structs** (fields in header): MotionTargetDesc, MotionArrivalEvent, MotionArrivalProfile, MotionGuideDesc, MotionReceiver, MotionFieldSample, MotionToroidalDesc, MotionDirectionalWaveDesc, MotionTerrainWaveDesc, MotionThermalPlumeDesc, MotionWakeDesc, MotionFogCarverDesc

### `core/motion/motion_recipe.h`
_Inline helpers / macros only — see header._
**Enums:** MotionFieldRecipeKind { MOTION_RECIPE_MOVING_GUIDE,MOTION_RECIPE_PATH_STREAM,MOTION_RECIPE_ORBIT,MOTION_RECIPE_AIRFLOW,MOTION_RECIPE_CONVERGE,MOTION_RECIPE_BLAST }
**Structs** (fields in header): MotionFieldRecipe

### `core/motion/motion_body.h`
_Inline helpers / macros only — see header._

### `core/motion/motion_profile.h`
_Inline helpers / macros only — see header._
**Structs** (fields in header): MotionBodyProfile

### `core/particles/particle_dynamics.h`
_Inline helpers / macros only — see header._

### `core/particles/particle_field_capabilities.h`
_Inline helpers / macros only — see header._

### `core/particles/particle_field_integration.h`
_Inline helpers / macros only — see header._

### `core/particles/particle_travel.h`
_Inline helpers / macros only — see header._
**Structs** (fields in header): ParticleTravelPath, ForceField

### `core/particles/particle_system.h`
```c
  void InitParticleSystem(void);
  void ParticleSystem_SpawnLegacy(ParticleConfig config);
  void ParticleSystem_ClearSurfaceOverlay(int owner);
  void ParticleSystem_DrawSurfaceOverlays(Camera3D camera, Texture2D texture);
  bool ParticleSystem_TrySpawnCanonical(ParticleConfig config, int emitterId, int renderMode);
  void ParticleSystem_SpawnFromEmitter(ParticleConfig config, int emitterId, int renderMode);
  int ParticleSystem_GetSurfaceSamples(int emitterId, ParticleSurfaceSample *outSamples, int maxSamples);
  int ParticleSystem_CountSurfaceSamples(int emitterId);
  bool ParticleSystem_IsForceFieldInUse(const ForceField *field);
  int ParticleSystem_GetSurfaceSamplesSpaced(int emitterId, ParticleSurfaceSample *outSamples, int maxSamples);
  void SpawnParticle(ParticleConfig config);
  void ParticleSystem_GetStats(int *active, int *max);
  void UpdateParticles(float dt);
  void DrawParticles(Camera3D camera, Texture2D texture);
  void DrawParticlesBody(Camera3D camera, Texture2D texture);
  void DrawParticlesEmission(Camera3D camera, Texture2D texture);
  void UnloadParticleSystem(void);
  Texture2D ParticleSystem_DefaultSprite(void);
  Texture2D ParticleSystem_ElementSparkSprite(void);
  Texture2D ParticleSystem_GlowSprite(void);
  Texture2D ParticleSystem_SparkCapsuleSprite(void);
  void ParticleSystem_SpawnGlow(ParticleConfig core);
  void ParticleSystem_SetLighting(float strength01, float scatter01);
  void ParticleSystem_GetLighting(float *outStrength, float *outScatter);
  bool IsParticleSystemActive(void);
  bool ParticleSystem_HasAdditiveParticles(void);
  bool ParticleSystem_HasVolumeParticles(void);
  void ParticleSystem_SpawnRadialBurst(Vector3 origin, float sizeScale, const ParticleRadialBurstConfig *cfg);
  void SpawnParticleOnMesh(const struct MeshAdjacency *adj, Matrix transform, ParticleConfig config);
  void ParticleSystem_ResetForceFieldRegistry(void);
```
**Structs** (fields in header): ParticleSurfaceSample, ParticleRadialBurstConfig, ParticleConfig

### `core/particles/particle_manager.h`
```c
  void ParticleManager_Init(void);
  void ParticleManager_Unload(void);
  const ParticleGPUCaps *ParticleSystem_GetGPUCaps(void);
  ParticleEmitterHandle ParticleManager_CreateEmitter(const ParticleEmitterDesc *desc);
  void ParticleManager_DestroyEmitter(ParticleEmitterHandle handle);
  void ParticleManager_Emit(ParticleEmitterHandle handle, int count);
  void ParticleManager_EmitBatch(ParticleEmitterHandle handle, const ParticleConfig *particles, int count);
  ParticleEmitterStatus ParticleManager_GetEmitterStatus(ParticleEmitterHandle handle);
  bool ParticleManager_GetSurfaceStream(ParticleEmitterHandle handle, ParticleRenderStream *outStream);
  int ParticleManager_CopySurfaceSamples(const ParticleRenderStream *stream, ParticleSurfaceSample *outSamples, int maxSamples);
  int ParticleManager_CountSurfaceSamples(const ParticleRenderStream *stream);
  int ParticleManager_CopySurfaceSamplesSpaced(const ParticleRenderStream *stream, ParticleSurfaceSample *outSamples, int maxSamples);
  bool ParticleManager_DrawSurfaceStream(const ParticleRenderStream *stream, Camera3D camera, Texture2D texture);
  bool ParticleManager_DrawSurfaceBackStream(const ParticleRenderStream *stream, Camera3D camera);
  bool ParticleManager_DrawSurfaceStreams(const ParticleSurfaceCaptureStream *streams, int count, Camera3D camera, Texture2D texture);
  bool ParticleManager_DrawSurfaceBackStreams(const ParticleSurfaceCaptureStream *streams, int count, Camera3D camera);
  int ParticleManager_GetSurfaceCaptureInstanceCount(void);
  bool ParticleManager_IsForceFieldInUse(const ForceField *field);
  void ParticleManager_SetSurfaceCaptureFrontDepth(Texture2D texture);
  void ParticleManager_Update(float dt);
  void ParticleManager_Draw(Camera3D camera, Texture2D fallbackTexture);
  void ParticleManager_DrawBody(Camera3D camera, Texture2D fallbackTexture);
  void ParticleManager_DrawEmission(Camera3D camera, Texture2D fallbackTexture);
  void ParticleManager_SpawnSurfaceOverlay(ParticleConfig config, int owner);
  void ParticleManager_ClearSurfaceOverlay(int owner);
  void ParticleManager_DrawSurfaceOverlays(Camera3D camera, Texture2D fallbackTexture);
  bool ParticleManager_HasEmissionParticles(void);
  void ParticleManager_GetStats(ParticleManagerStats *outStats);
  void ParticleManager_SpawnCompatibility(ParticleConfig config);
```
**Structs** (fields in header): ParticleGPUCaps, ParticleEmitterDesc, ParticleRenderStream, ParticleSurfaceCaptureStream, ParticleManagerStats

### `core/mesh_adjacency.h`
```c
  void MeshAdjacency_Build(MeshAdjacency *out, Mesh mesh);
  Vector3 MeshAdjacency_SampleVertex(const MeshAdjacency *adj);
  Vector3 MeshAdjacency_SampleEdge(const MeshAdjacency *adj);
  int MeshAdjacency_GeneratePath(const MeshAdjacency *adj, int startVertex, int length, Vector3 *outPath);
```
**Structs** (fields in header): MeshAdjacency

### `core/emitter/emitter.h`
```c
  void EmissionSystem_Init(void);
  void EmissionSystem_Unload(void);
  EmissionHandle Emission_Create(const EmissionConfig *config, Vector3 origin);
  bool Emission_Step(EmissionHandle handle, Vector3 origin, float dt);
  bool Emission_Stop(EmissionHandle handle);
  bool Emission_Destroy(EmissionHandle handle);
  bool Emission_GetStats(EmissionHandle handle, EmissionStats *stats);
```
**Structs** (fields in header): EmissionSample, EmissionSpawn, EmissionConfig, EmissionStats

### `core/emitter/emitter_sources.h`
```c
  bool EmissionSource_Mesh(void *source, uint32_t *seed, EmissionSample *sample);
```
**Structs** (fields in header): EmissionMeshSource

### `core/emitter/emitter_sinks.h`
```c
  bool EmissionSink_Particle(void *user,const EmissionSpawn *spawn);
  bool EmissionSink_Ribbon(void *user,const EmissionSpawn *spawn);
  bool EmissionSink_Granular(void *user, const EmissionSpawn *spawn);
  int EmissionGranularSink_Flush(EmissionGranularSink *sink);
```
**Structs** (fields in header): EmissionParticleSink, EmissionRibbonSink, EmissionGranularSink

### `core/emitter/particle_source.h`
```c
  bool EmissionSource_Particle(void *source, uint32_t *seed, EmissionSample *sample);
  bool Emission_ApplyParticleSource(const ParticleEmissionSource *source, struct ParticleConfig *particle);
```
**Structs** (fields in header): ParticleEmissionSource, EmissionParticleSourceAdapter

### `core/emitter/legacy_particle_emitter.h`
```c
  void InitEmitterSystem(void);
  int CreateEmitter(EmitterConfig config, Vector3 startPos);
  void UpdateEmitterTarget(int id, Vector3 newPos, float dt);
  void StopEmitter(int id);
  void KillEmitter(int id);
  void EmitterSystem_GetStats(int *active, int *max);
```
**Structs** (fields in header): EmitterConfig

### `core/emitter/preset_emitter.h`
```c
  void EmitterSystem_Init(void);
  void EmitterSystem_Update(float dt);
  int Emitter_AttachToPoint(EmitterPreset type, Vector3 pos, float ratePerSecond, float duration);
  void Emitter_Stop(int emitterId);
  void EmitterSystem_Unload(void);
```
**Enums:** EmitterPreset { EMITTER_FIRE,EMITTER_SNOW,EMITTER_WATER_SPURT,EMITTER_SHOCKED_SPARKS,EMITTER_WOOD_LEAVES,EMITTER_EARTH_DUST,EMITTER_METAL_SPARKS,EMITTER_TAIJI_MOTES }
**Structs** (fields in header): ParticleEmitter

### `core/emitter/mesh_surface_source.h`
```c
  bool EmissionSource_MeshSurface(void *source, uint32_t *seed, EmissionSample *sample);
  uint32_t EmissionSeed_Next(uint32_t *seed);
  float EmissionSeed_Random01(uint32_t *seed);
  unsigned int EmissionBacklog_Step(EmissionBacklogClock *clock, float rate, float gain, float dt, unsigned int cap);
  void EmissionBacklog_Queue(EmissionBacklogClock *clock, float count);
```
**Structs** (fields in header): EmissionMeshSurfaceSource, EmissionBacklogClock

### `core/emitter/emission_events.h`
_Inline helpers / macros only — see header._
**Enums:** EmissionEventKind { EMISSION_EVENT_LIVE,EMISSION_EVENT_DEATH,EMISSION_EVENT_COLLISION,EMISSION_EVENT_ARRIVAL }
**Structs** (fields in header): EmissionEvent

### `core/emitter/particle_children.h`
```c
  void EmissionChildren_Init(EmissionChildSpawnFn spawn,EmissionChildRandomFn random,void *user);
  EmissionChildrenHandle EmissionChildren_Bind(int parentSlot,const ParticleConfig *parent);
  void EmissionChildren_Release(EmissionChildrenHandle handle);
  void EmissionChildren_Publish(EmissionChildrenHandle handle,const EmissionEvent *event);
  EmissionChildrenStats EmissionChildren_GetStats(void);
  void EmissionImpact_Init(void);
  EmissionChildrenHandle EmissionImpact_Retain(const ParticleConfig *config);
  void EmissionImpact_Release(EmissionChildrenHandle handle);
  void EmissionImpact_Publish(EmissionChildrenHandle handle,int count,const EmissionEvent *event);
  void EmissionLegacy_CollisionDust(Vector3 position,EmissionRandomIntFn random,void *user);
```
**Structs** (fields in header): EmissionChildrenStats

### `core/emitter/emitter_gpu.h`
```c
  bool EmissionGpu_Init(void);
  void EmissionGpu_Unload(void);
  bool EmissionGpu_SetParent(unsigned int slot,const ParticleConfig *config,int owner);
  void EmissionGpu_ReleaseParent(unsigned int slot);
  void EmissionGpu_Dispatch(unsigned int parentBuffer,unsigned int parentCount,float dt);
  unsigned int EmissionGpu_ChildBuffer(void);
  unsigned int EmissionGpu_ChildBodyBuffer(void);
  bool EmissionGpu_HasChildren(void);
  unsigned int EmissionGpu_BlendMask(void);
```
**Structs** (fields in header): EmissionGpuParticle, EmissionGpuTemplate, EmissionGpuParent

### `core/trails/trail_ribbon.h`
```c
  TrailRibbonConfig TrailRibbon_Default(void);
  int TrailRibbon_Spawn(const TrailRibbonConfig *config);
  bool TrailRibbon_ReleaseHead(int trailId);
  const TrailRibbonState *TrailRibbon_GetState(int trailId);
  TrailRibbonBackend TrailRibbon_GetBackend(int trailId);
  TrailAttachmentHandle TrailAttachment_Create(Matrix transform);
  bool TrailAttachment_Update(TrailAttachmentHandle handle, Matrix transform, float dt, bool discontinuity);
  void TrailAttachment_Destroy(TrailAttachmentHandle handle);
  void TrailRibbonSystem_Reset(void);
  void TrailRibbonSystem_BeginUpdate(float dt, float time);
  void TrailRibbonSystem_EndUpdate(void);
  bool TrailRibbonSystem_Update(int trailId, float dt);
  void TrailRibbonSystem_Kill(int trailId);
  void TrailRibbonSystem_Draw(Camera3D camera, int layerFilter);
  bool TrailRibbonSystem_IsModern(int trailId);
  void TrailRibbonSystem_Unload(void);
  void TrailRibbon_BindAppearance(Shader shader, const TrailEntity *trail, Camera3D camera, int layerFilter);
  float TrailRibbon_WidthEnvelope(const TrailEntity *trail, float headRatio, float time);
  float TrailRibbon_LayerAlpha(const TrailEntity *trail, const TrailLayer *layer, int layerFilter);
```
**Structs** (fields in header): TrailRibbonAppearance, TrailRibbonConfig

### `core/trails/trail_system.h`
```c
  Shader Trail_GetVolumeShader(void);
  void TrailSystem_SetGlobalTexture(Texture2D tex);
  Texture2D TrailSystem_GetGlobalTexture(void);
  void InitTrailSystem(void);
  int SpawnTrailEntity(TrailConfig config);
  TrailEntity *GetTrail(int id);
  void KillTrail(int id);
  void UpdateTrailSystem(float dt);
  void DrawTrailEntities(Camera3D camera);
  void DrawTrailEntitiesBody(Camera3D camera);
  void DrawTrailEntitiesEmission(Camera3D camera);
  void UnloadTrailSystem(void);
  int GetActiveTrailCount(void);
  void TrailSystem_GetStats(int *active, int *max);
  void UpdateFollowerPosition(int id, Vector3 newTipPos);
  void Trail_AttachToTransform(int id, const Matrix *targetTransform, Vector3 localOffset);
  void Trail_SetFollowerOrbit(int id, float radius, float speed, Vector3 axis, float phase);
  void SetFollowerAxis(int id, Vector3 axisOrigin, Vector3 axisDir);
  void Trail_SetLateralOffset(int id, Vector3 worldOffset);
  void Trail_SetFrozen(int id, bool frozen);
  void Trail_SetStaticPath(int id, Vector3 tail, Vector3 head, int nodeCount);
  void Trail_SetHdrGain(int id, float gain);
  void Trail_SetFlowMap(int id, Texture2D flowMap, float speed, float strength, float tiling);
```
**Enums:** TrailType { TRAIL_TYPE_PROJECTILE,TRAIL_TYPE_WISP,TRAIL_TYPE_PORTAL,TRAIL_TYPE_FOLLOWER };TrailShape { TRAIL_SHAPE_RIBBON,TRAIL_SHAPE_TUBE } TrailWidthEnvelopeType { TRAIL_WIDTH_ENVELOPE_UNIFORM,TRAIL_WIDTH_ENVELOPE_TAPER_TAIL,TRAIL_WIDTH_ENVELOPE_TAPER_BOTH,TRAIL_WIDTH_ENVELOPE_PULSE,TRAIL_WIDTH_ENVELOPE_SMOKE_LIFECYCLE,TRAIL_WIDTH_ENVELOPE_SMOKE_WIDEN,TRAIL_WIDTH_ENVELOPE_ENERGY_BLADE }
**Structs** (fields in header): TrailLayer, TrailDeformConfig, TrailMaterialConfig, TrailSectionPoint, TrailConfig, TrailVolumeOptics, TrailVolumeWake, TrailEntity

### `core/ribbon_strip.h`
```c
  void DrawRibbonStripEx(const RibbonPoint *points, int count, Texture2D texture, Camera3D camera, RibbonMode mode, Vector3 fixedNormal);
  void DrawRibbonStripProfiledEx(const RibbonPoint *points, int count, Texture2D texture, Camera3D camera, RibbonMode mode, Vector3 fixedNormal, VFXContrastProfileId contrastProfile, VFXContrastLayer contrastLayer);
  void DrawRibbonStripDeformedEx(const RibbonPoint *points, int count, Texture2D texture, Camera3D camera, RibbonMode mode, Vector3 fixedNormal);
  void DrawRibbonStripDeformedProfiledEx(const RibbonPoint *points, int count, Texture2D texture, Camera3D camera, RibbonMode mode, Vector3 fixedNormal, VFXContrastProfileId contrastProfile, VFXContrastLayer contrastLayer);
  void DrawRibbonStrip(const RibbonPoint *points, int count, Texture2D texture, Camera3D camera);
  bool DrawRibbonStripAppearanceEx(const RibbonPoint *points, int count, Texture2D texture, Camera3D camera, const VFXRibbonDrawConfig *config);
  void Ribbon_ConstrainSegment(Vector3 *a, Vector3 *b, float restLen, bool pinnedA, RibbonConstrainMode mode);
  void Ribbon_ComputeArcLengthUV(RibbonPoint *points, int count);
  void Ribbon_ComputeCrossFrame(const Vector3 *points, int count, RibbonMode mode, Vector3 fixedNormal, Camera3D camera, Vector3 *outAxisA, Vector3 *outAxisB);
  RibbonMidpointConfig Ribbon_MidpointDefaultConfig(void);
  int Ribbon_GenerateMidpointDisplacement(Vector3 from, Vector3 to, const RibbonMidpointConfig *config, Vector3 *outPoints, int outCapacity);
  void DrawRibbonEnergyField(const Vector3 *points, int count, float width, const float *widthEnvelope, const RibbonEnergyFieldLayer *layers, int layerCount, Texture2D texture, RibbonMode mode, Vector3 fixedNormal, Camera3D camera, float time);
```
**Enums:** RibbonMode { RIBBON_CAMERA_FACING,RIBBON_WORLD_UP,RIBBON_FIXED_NORMAL };RibbonConstrainMode { RIBBON_CONSTRAIN_EXACT,RIBBON_CONSTRAIN_MAX,RIBBON_CONSTRAIN_MIN }
**Structs** (fields in header): RibbonPoint, VFXRibbonDrawConfig, RibbonMidpointConfig, RibbonEnergyFieldLayer

### `core/decals/decal_system.h`
```c
  void DecalSystem_Init(void);
  void DecalSystem_Add(Vector3 pos, float rotation, float scale, Texture2D texture, float lifetime, Color tint);
  void DecalSystem_AddEx(Vector3 pos, float rotation, float rotSpeed, float scaleStart, float scaleEnd, Texture2D texture, float lifetime, Color tint, BlendMode blendMode, float yOffset);
  void DecalSystem_AddFlowEx(Vector3 pos, float rotation, float rotSpeed, float scaleStart, float scaleEnd, Texture2D texture, float lifetime, Color tint, BlendMode blendMode, float yOffset, float flowSpeed, float flowStrength, float glowIntensity);
  void DecalSystem_AddOrientedEx(Vector3 pos, Vector3 normal, float rotation, float rotSpeed, float scaleStart, float scaleEnd, Texture2D texture, float lifetime, Color tint, BlendMode blendMode, float yOffset);
  void DecalSystem_AddConformalEx(Vector3 pos, float rotation, float rotSpeed, float scaleStart, float scaleEnd, Texture2D texture, float lifetime, Color tint, BlendMode blendMode, float yOffset, GroundHeightSampleFn heightFn, void *heightUserData, GroundSurfaceSampleFn surfaceFn, float edgePhase, float fadeInSeconds, float fadeOutSeconds, float maxSlopeDegrees);
  DecalHandle DecalSystem_AddConformalMaterialEx(Vector3 pos, float rotation, float rotSpeed, float scaleStart, float scaleEnd, Texture2D texture, float lifetime, Color tint, BlendMode blendMode, float yOffset, GroundHeightSampleFn heightFn, void *heightUserData, GroundSurfaceSampleFn surfaceFn, float edgePhase, float fadeInSeconds, float fadeOutSeconds, float maxSlopeDegrees, const DecalMaterialParams *material);
  bool DecalSystem_Destroy(DecalHandle handle);
  bool DecalSystem_IsAlive(DecalHandle handle);
  bool DecalSystem_SetTransform(DecalHandle handle, Vector3 position, Vector3 normal, float rotationRadians);
  void DecalSystem_AddStreak(const Vector3 *points, int count, float rotation, float scale, Texture2D texture, float lifetime, Color tint);
  void DecalSystem_Update(float dt);
  void DecalSystem_SetCamera(Camera3D camera);
  void DecalSystem_DrawBody(void);
  void DecalSystem_DrawEmission(void);
  bool DecalSystem_HasEmission(void);
  void DecalSystem_Draw(void);
  void DecalSystem_Unload(void);
  void DecalSystem_GetStats(int *active, int *max);
  void DecalSystem_GetRenderStats(DecalRenderStats *outStats);
```
**Structs** (fields in header): DecalMaterialParams, DecalEntity, DecalRenderStats

### `core/lightning/lightning_stroke.h`
```c
  LightningStrokeConfig LightningStroke_DefaultConfig(void);
  int LightningStroke_Spawn(Vector3 from, Vector3 to, const LightningStrokeConfig *config);
  void LightningStroke_SetEndpoints(int handle, Vector3 from, Vector3 to);
  int LightningStroke_SpawnPath(const Vector3 *points, int pointCount, const LightningStrokeConfig *config);
  void LightningStroke_SetPath(int handle, const Vector3 *points, int pointCount);
  void LightningStroke_Stop(int handle, float postImpactDuration);
  void LightningStroke_Kill(int handle);
  void LightningStroke_Update(float dt);
  void LightningStroke_DrawLayer(Camera3D camera, LightningStrokeRenderLayer layer);
```
**Enums:** LightningStrokeRenderLayer { LIGHTNING_STROKE_RENDER_BODY,LIGHTNING_STROKE_RENDER_HALO,LIGHTNING_STROKE_RENDER_CORE }
**Structs** (fields in header): LightningStrokeConfig

### `core/vfx_contrast.h`
```c
  const VFXContrastProfile *VFXContrast_Get(VFXContrastProfileId id);
  Color VFXContrast_ApplyBodyColor(Color color, const VFXContrastProfile *profile);
  Color VFXContrast_ApplyAccentColor(Color color, const VFXContrastProfile *profile);
  unsigned char VFXContrast_ScaleAlpha(unsigned char alpha, float multiplier);
  Color VFXContrast_ApplyColor(Color color, VFXContrastProfileId id, VFXContrastLayer layer);
  float VFXContrast_ApplyBodyOpacity(float authoredOpacity, VFXContrastProfileId id);
  float VFXContrast_ApplyEmissionIntensity(float authoredIntensity, VFXContrastProfileId id);
  float VFXContrast_ApplyEmissionThreshold(float authoredThreshold, VFXContrastProfileId id);
  void VFXContrast_GetShaderParams(VFXContrastProfileId id, float outParams[4]);
```
**Enums:** VFXContrastProfileId { VFX_CONTRAST_NONE,VFX_CONTRAST_SMOKE,VFX_CONTRAST_FIRE,VFX_CONTRAST_ENERGY,VFX_CONTRAST_MAGIC,VFX_CONTRAST_DUST,VFX_CONTRAST_COUNT };VFXContrastLayer { VFX_CONTRAST_BODY,VFX_CONTRAST_EMISSION }
**Structs** (fields in header): VFXContrastProfile

### `core/vfx_appearance.h`
```c
  VFXResolvedAppearance VFXAppearance_Resolve(VFXAppearanceId id, VFXResolvedAppearance legacy);
  bool VFXResolvedAppearance_UsesBody(VFXResolvedAppearance appearance);
  bool VFXResolvedAppearance_UsesEmission(VFXResolvedAppearance appearance);
```
**Enums:** VFXAppearanceId { VFX_APPEARANCE_INHERIT,VFX_APPEARANCE_NORMAL,VFX_APPEARANCE_SMOKE,VFX_APPEARANCE_DUST,VFX_APPEARANCE_GLOW,VFX_APPEARANCE_FIRE,VFX_APPEARANCE_MAGIC,VFX_APPEARANCE_COUNT };VFXSurfaceMode { VFX_SURFACE_ALPHA,VFX_SURFACE_ADDITIVE,VFX_SURFACE_PREMULTIPLIED }
**Structs** (fields in header): VFXResolvedAppearance

### `core/vfx_render.h`
```c
  void VFXRender_BeginPass(VFXRenderPass pass);
  void VFXRender_EndPass(void);
  VFXRenderScope VFXRender_BeginDraw(VFXRenderPass pass, VFXSurfaceMode surface, bool depthWrite);
  VFXRenderScope VFXRender_BeginAppearance(VFXRenderPass pass, VFXAppearanceId appearanceId, VFXResolvedAppearance legacy, bool depthWrite, VFXResolvedAppearance *outResolved);
  void VFXRender_EndDraw(VFXRenderScope *scope);
  bool VFXRender_AppearanceDrawsPass(VFXResolvedAppearance appearance, VFXRenderPass pass);
  const char *VFXRender_OutputDefines(VFXSurfaceMode surface);
  VFXContrastLayer VFXRender_ContrastLayer(VFXRenderPass pass);
```
**Enums:** VFXRenderPass { VFX_RENDER_PASS_BODY,VFX_RENDER_PASS_EMISSION }
**Structs** (fields in header): VFXRenderScope

### `core/metaball_fx.h`
```c
  void MetaballFX_Init(int width, int height);
  void MetaballFX_Unload(void);
  void MetaballFX_RegisterBlob(Vector3 worldPos, float radius);
  bool MetaballFX_HasRegisteredBlobs(void);
  void MetaballFX_Prepare(Camera3D camera, Color tint, float threshold, float smoothness);
  void MetaballFX_Composite(void);
  void MetaballFX_DrawRegistered(Camera3D camera, Color tint, float threshold, float smoothness);
```

### `core/color_gradient.h`
```c
  bool ColorGradient_AddStop(ColorGradient *g, float t, Color color);
  Color ColorGradient_Sample(const ColorGradient *g, float t);
  ColorGradient ColorGradient_MakeElectric(void);
  void ColorGradient_StandardFade(ColorGradient *grad, Color baseColor, float midT, float brightenAmount);
  Texture2D ColorGradient_BakeLUT(const ColorGradient *g, int width);
```
**Structs** (fields in header): GradientStop, ColorGradient

### `core/float_curve.h`
```c
  bool FloatCurve_AddStop(FloatCurve *c, float t, float value);
  float FloatCurve_Sample(const FloatCurve *c, float t);
```
**Structs** (fields in header): FloatCurveStop, FloatCurve

### `core/uv/flow_map.h`
```c
  FlowMap FlowMap_Create(Shader shader, Texture2D flowTex, const char *timeUniformName);
  FlowMap FlowMap_CreateWithVortexTexture(Shader shader, int texSize, const char *timeUniformName);
  FlowMap FlowMap_CreateWithTrailTexture(Shader shader, int texSize, float swirl, const char *timeUniformName);
  void FlowMap_Apply(const FlowMap *fm, Shader shader, float time);
  void FlowMap_Unload(FlowMap *fm);
```
**Structs** (fields in header): FlowMapConfig, FlowMap

### `core/deform/mesh_deform.h`
```c
  void MeshDeform_Clear(MeshDeformField *f);
  bool MeshDeform_AddLayer(MeshDeformField *f, MeshDeformLayer layer);
  MeshDeformField MeshDeform_CreatePreset(MeshDeformPreset preset);
  MeshDeformResult MeshDeform_Evaluate(const MeshDeformField *f, Vector2 surf, Vector2 mat, float time, Vector3 normal, Vector3 axis, Vector3 tangent);
  float MeshDeform_EvaluateLayer(const MeshDeformField *f, const MeshDeformLayer *L, Vector2 surf, Vector2 mat, float time);
  float MeshDeform_SampleImage(const unsigned char *px, int w, int h, int channel, float u, float v);
  float MeshDeform_SampleLattice(float u, float v, float w, int periodU, int periodV);
  void MeshDeform_PackGPU(const MeshDeformField *f, float *outFloats , float *outMeta );
  MeshDeformLocs MeshDeform_CacheLocations(Shader shader);
  void MeshDeform_Apply(const MeshDeformField *f, Shader shader, const MeshDeformLocs *locs);
```
**Enums:** MeshDeformKind { MESH_DEFORM_NOISE_CHANNEL,MESH_DEFORM_SINE,MESH_DEFORM_CURL,MESH_DEFORM_KIND_COUNT };MeshDeformDirection { MESH_DEFORM_DIR_NORMAL_SCALE,MESH_DEFORM_DIR_NORMAL_OFFSET,MESH_DEFORM_DIR_AXIS,MESH_DEFORM_DIR_TANGENT,MESH_DEFORM_DIR_COUNT } MeshDeformPreset { MESH_DEFORM_PRESET_TUBE_CHURN,MESH_DEFORM_PRESET_BEAM_RIPPLE,MESH_DEFORM_PRESET_SMOKE_COLUMN,MESH_DEFORM_PRESET_COUNT }
**Structs** (fields in header): MeshDeformLayer, MeshDeformField, MeshDeformResult, MeshDeformLocs

### `core/uv/uv_deform.h`
```c
  void UVDeform_Clear(UVDeformField *f);
  bool UVDeform_AddLayer(UVDeformField *f, UVDeformLayer layer);
  UVDeformField UVDeform_CreatePreset(UVDeformPreset preset);
  void UVDeform_SetPhase(UVDeformField *f, float basePhase);
  float UVDeform_Envelope(UVEnvelopeKind kind, float c, float start, float end);
  float UVDeform_SinePhase(float turns, float phase, float amp);
  float UVDeform_Sine(float drive, float t, float freq, float speed, float phase, float amp);
  float UVDeform_FoldAngle(float radians);
  float UVDeform_NoiseFlow(float sA, float sB, float amp);
  Vector2 UVDeform_EvaluateLayer(const UVDeformLayer *L, Vector2 uv, Vector2 mat, float t, Vector2 noisePair);
  Vector2 UVDeform_Evaluate(const UVDeformField *f, Vector2 uv, Vector2 mat, float t, Vector2 noisePair);
  void UVDeform_PackGPU(const UVDeformField *f, float *outFloats , float *outMeta );
  UVDeformLocs UVDeform_CacheLocations(Shader shader);
  void UVDeform_Apply(const UVDeformField *f, Shader shader, const UVDeformLocs *locs);
```
**Enums:** UVDeformKind { UV_DEFORM_SINE,UV_DEFORM_NOISE_FLOW,UV_DEFORM_FLOWMAP,UV_DEFORM_SWIRL,UV_DEFORM_KIND_COUNT };UVEnvelopeKind { UV_ENV_NONE,UV_ENV_RAMP,UV_ENV_BELL,UV_ENV_SMOOTHSTEP,UV_ENV_HEAD_WELD,UV_ENV_HEAD_WELD_SQ,UV_ENV_KIND_COUNT } UVDeformPreset { UV_DEFORM_PRESET_SIN_WAVE_TRAIL,UV_DEFORM_PRESET_SCROLL_V,UV_DEFORM_PRESET_VORTEX,UV_DEFORM_PRESET_COUNT }
**Structs** (fields in header): UVDeformLayer, UVDeformField, UVDeformLocs

### `core/uv/surface_flow.h`
```c
  void SurfaceFlow_Clear(SurfaceFlow *sf);
  bool SurfaceFlow_AddLayer(SurfaceFlow *sf, SurfaceFlowLayer layer);
  float SurfaceFlow_Pan(float t, float speed);
  float SurfaceFlow_AlongV(float stretched, float base, float scale, float pan, bool stretch);
  float SurfaceFlow_AcrossU(float across, float centre, float halfWidth);
  Vector2 SurfaceFlow_LayerUV(const SurfaceFlow *sf, int layer, Vector2 uv, Vector2 mat, float t);
  void SurfaceFlow_PackGPU(const SurfaceFlow *sf, float t, float *outFloats, float *outMeta );
  SurfaceFlowLocs SurfaceFlow_CacheLocations(Shader shader);
  void SurfaceFlow_Apply(const SurfaceFlow *sf, Shader shader, const SurfaceFlowLocs *locs, float t);
```
**Enums:** SurfaceFlowBlend { SURFACE_FLOW_MUL,SURFACE_FLOW_ADD,SURFACE_FLOW_MAX,SURFACE_FLOW_BLEND_COUNT }
**Structs** (fields in header): SurfaceFlowLayer, SurfaceFlow, SurfaceFlowLocs

### `core/uv/uv_fx.h`
_Inline helpers / macros only — see header._
**Structs** (fields in header): UVFxLocs

### `core/path_spline.h`
```c
  Vector3 GetBezierPoint(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t);
  Vector3 GetBezierTangent(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 target, float t);
  PathSplineSpan PathSpline_PrepareCentripetal(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3);
  Vector3 PathSpline_Evaluate(const PathSplineSpan *span, float t);
  Vector3 CatmullRom_Centripetal(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t);
  int SamplePath(const Vector3 *path, int pathCount, float spacing, Vector3 *outSegments, int maxSegments);
```
**Structs** (fields in header): PathSplineSpan

### `core/sprite_anim.h`
```c
  void SpriteAnim_Init(SpriteAnim *anim, int rows, int cols, int frameCount, float fps, AnimPlayMode mode);
  void SpriteAnim_Update(SpriteAnim *anim, float dt);
  Rectangle SpriteAnim_GetUVRect(const SpriteAnim *anim);
  bool SpriteAnim_IsFinished(const SpriteAnim *anim);
  void SpriteAnim_Reset(SpriteAnim *anim);
  void SpriteAnim_SetFrameMetadata(SpriteAnim *anim, const SpriteAnimFrameMeta *meta, int metaCount);
  Rectangle SpriteAnim_CalculateUV(const SpriteAnim *template, float age, int *outFrame);
  Rectangle SpriteAnim_CalculateUVBlend(const SpriteAnim *template, float age, Rectangle *outNext, float *outBlend);
  SpriteAnimFrameSample SpriteAnim_CalculateFrameSampleBlend( const SpriteAnim *template, float age, SpriteAnimFrameSample *outNext, float *outBlend);
```
**Enums:** AnimPlayMode { ANIM_ONCE,ANIM_LOOP,ANIM_RANDOM_START,ANIM_PING_PONG }
**Structs** (fields in header): SpriteAnimFrameMeta, SpriteAnimFrameSample, SpriteAnim

### `core/vfx_light.h`
```c
  void VFXLight_Init(void);
  void VFXLight_Reset(void);
  void VFXLight_Spawn(Vector3 pos, Color color, float radius, float lifetime, VFXPriority priority);
  void VFXLight_Update(float dt);
  void VFXLight_GetActive(VFXLightData *out, int *count, int maxCount);
  void VFXLight_GetStats(int *active, int *max);
  bool VFXLight_HasActiveOrDebug(void);
  void VFXLight_BindToShader(Shader shader, int maxLights);
  void VFXLight_RegisterShader(Shader shader);
  void VFXLight_BindAll(int maxLights);
  void VFXLight_DrawDebug(void);
  void VFXLight_DebugTestLight(Vector3 pos);
```
**Enums:** VFXPriority { VFX_PRIORITY_LOW,VFX_PRIORITY_HIGH_ULTIMATE }
**Structs** (fields in header): VFXLightData

### `core/debug_draw.h`
```c
  void DebugDraw_SetEnabled(bool enabled);
  bool DebugDraw_IsEnabled(void);
  void DebugDraw_Sphere(Vector3 pos, float radius, Color color);
  void DebugDraw_Circle(Vector3 center, float radius, Color color);
```

### `core/motion_controller.h`
```c
  void Motion_Init(MotionState *s, MotionParams params, Vector3 startPos, Vector3 target);
  void Motion_Step(MotionState *s, float dt);
  bool Motion_Arrived(const MotionState *s);
```
**Enums:** MotionType { MOTION_LINEAR,MOTION_HOMING,MOTION_BALLISTIC,MOTION_SPIRAL,MOTION_ORBIT,MOTION_BOOMERANG }
**Structs** (fields in header): MotionParams, MotionState

### `core/status_vfx.h`
```c
  int StatusVFX_Attach(int agentId, EffectPresetType element, float duration);
  void StatusVFX_Detach(int handle);
  void StatusVFX_Update(float dt);
  void StatusVFX_Draw(void);
  void StatusVFX_GetStats(int *active, int *max);
```

### `core/afterimage.h`
```c
  void Afterimage_Init(void);
  void Afterimage_Spawn(Model model, Matrix transform, Color tint, float life);
  void Afterimage_Update(float dt);
  void Afterimage_Draw(void);
  void Afterimage_GetStats(int *active, int *max);
```

### `core/vfx_model/vfx_model.h`
```c
  void VFXModel_Init(void);
  void VFXModel_Unload(void);
  void VFXModel_Update(float dt);
  void VFXModel_UpdateFrame(Camera3D camera);
  void VFXModel_Draw(void);
  bool VFXModel_HasLiquidInstances(void);
  void VFXModel_DrawRefraction(void);
  void VFXModel_DrawShadowPass(void);
  int VFXModel_RegisterAsset(const char *glbPath);
  bool VFXModel_IsAssetValid(int assetHandle);
  int VFXModel_GetClipCount(int assetHandle);
  int VFXModel_GetBoneCount(int assetHandle);
  int VFXModel_FindClip(int assetHandle, const char *clipName);
  int VFXModel_FindBone(int assetHandle, const char *boneName);
  int VFXModel_Spawn(int assetHandle, const VFXModelSpawnParams *params);
  void VFXModel_Kill(int instanceHandle);
  void VFXModel_KillAll(void);
  bool VFXModel_IsAlive(int instanceHandle);
  void VFXModel_SetTransform(int instanceHandle, Vector3 position, Vector3 rotationEuler, float scale);
  void VFXModel_SetPoseMatrix(int instanceHandle, Matrix worldMatrix);
  void VFXModel_SetDissolve(int instanceHandle, float dissolve01);
  void VFXModel_SetSpineReveal(int instanceHandle, float revealStart01, float revealEnd01);
  void VFXModel_SetColors(int instanceHandle, Color tint, Color glowColor, float glowIntensity);
  bool VFXModel_PlayClip(int instanceHandle, const char *clipName, bool loop, float speed, float crossFadeSec);
  bool VFXModel_PlayClipIndex(int instanceHandle, int clipIndex, bool loop, float speed, float crossFadeSec);
  float VFXModel_GetNormalizedTime(int instanceHandle);
  bool VFXModel_GetBoneWorldMatrix(int instanceHandle, int boneIndex, Matrix *outWorldMatrix);
  bool VFXModel_GetBoneWorldPos(int instanceHandle, const char *boneName, Vector3 *outPos, Vector3 *outForward);
  void VFXModel_SetSpinePathOverride(int instanceHandle, int spineBoneCount, float headArcDist, float bodyScale, float bankStrength, float jawOpenRadians, VFXModelSpineCurveFn curveFn, void *userData);
  void VFXModel_ClearSpinePathOverride(int instanceHandle);
  void VFXModel_PackAffineRows(Matrix m, float outRows12[12]);
  Matrix VFXModel_TransformToMatrix(Transform t);
  Matrix VFXModel_ComputeSkinMatrix(Transform bindPose, Transform animPose);
  void VFXModel_GetStats(int *activeInstances, int *maxInstances, int *loadedAssets);
```
**Enums:** VFXModelStyle { VFX_MODEL_STYLE_SOLID_LIT,VFX_MODEL_STYLE_QI_SPIRIT,VFX_MODEL_STYLE_SOLID_AURA,VFX_MODEL_STYLE_LIQUID_WATER }
**Structs** (fields in header): VFXModelSpawnParams

### `core/surface_material.h`
```c
  void SurfaceMaterial_Init(void);
  Shader SurfaceMaterial_GetShader(void);
  Shader SurfaceMaterial_GetSkinnedShader(void);
  bool SurfaceMaterial_HasSkinnedShader(void);
  void SurfaceMaterial_SetSkinnedBoneRows(const Vector4 *rows, int boneCount);
  void SurfaceMaterial_Apply(Model *model);
  void SurfaceMaterial_UpdateFrame(Camera3D camera);
  void SurfaceMaterial_SetMatcapActive(Texture2D matcap, float amount);
  void SurfaceMaterial_ClearMatcap(void);
  void SurfaceMaterial_SetNormalMapActive(Texture2D normalMap);
  void SurfaceMaterial_ClearNormalMap(void);
  void SurfaceMaterial_SetAniso(float anisoShininess);
  void SurfaceMaterial_ClearAniso(void);
  void SurfaceMaterial_SetSSS(float strength, float power);
  void SurfaceMaterial_SetSSSExt(float strength, float power, Color sssColor, float distortion);
  void SurfaceMaterial_ClearSSS(void);
  void SurfaceMaterial_SetAlphaCutoff(float cutoff);
  void SurfaceMaterial_ClearAlphaCutoff(void);
  void SurfaceMaterial_SetSpecParams(float specStrength, float shininess);
  void SurfaceMaterial_RestoreSpecDefaults(void);
  void SurfaceMaterial_SetPBRParams(float roughness, float metallic, float clearcoat, float sheen, float stylizedWrap);
  void SurfaceMaterial_RestorePBRDefaults(void);
  void SurfaceMaterial_SetMetallicRoughnessMap(Texture2D mrTex);
  void SurfaceMaterial_ClearMetallicRoughnessMap(void);
  void SurfaceMaterial_SetWetness(float wetness);
  void SurfaceMaterial_SetStudioLightRig(Camera3D camera, Vector3 keyToLight, Color keyColor, float keyIntensity, Color skyColor, Color groundColor, Color rimColor, float rimStrength, float rimPower);
  void SurfaceMaterial_RestoreStudioDefaults(void);
  void SurfaceMaterial_BeginShadowCast(Model model, Shader depthShader);
  void SurfaceMaterial_EndShadowCast(Model model);
```

### `core/gfx_quality.h`
```c
  void GfxQuality_Set(GfxQuality q);
  GfxQuality GfxQuality_Get(void);
  GfxQuality GfxQuality_Default(void);
  void GfxQuality_InitDefault(void);
  void GfxQuality_SetAuto(bool enabled);
  bool GfxQuality_IsAuto(void);
  void GfxQuality_UpdateAuto(float frameSeconds);
  GfxQuality GfxQuality_Cycle(void);
  const char *GfxQuality_GetName(GfxQuality q);
```
**Enums:** GfxQuality { GFX_UNLIT,GFX_LOW,GFX_MED,GFX_HIGH,GFX_ULTRA }

### `core/gfx_settings.h`
```c
  void GfxSettings_SetPersistenceEnabled(bool enabled);
  bool GfxSettings_IsPersistenceEnabled(void);
  void GfxSettings_InitGlobal(const char *savePath);
  const GfxSettings *GfxSettings_Get(void);
  uint32_t GfxSettings_GetRevision(void);
  uint32_t GfxSettings_GetSaveCount(void);
  void GfxSettings_FillPreset(GfxSettings *out, GfxPreset preset);
  GfxPreset GfxSettings_DefaultPreset(void);
  GfxPreset GfxSettings_DetectPreset(const GfxSettings *s);
  void GfxSettings_ApplyPreset(GfxPreset preset);
  void GfxSettings_UpdateCustom(const GfxSettings *next);
  void GfxSettings_SetFpsCap(int fpsCap);
  void GfxSettings_SetTonemapMode(int tonemapMode);
  void GfxSettings_SetDoFEnabled(bool enabled);
  void GfxSettings_SetMotionBlurEnabled(bool enabled);
  void GfxSettings_ResetDefaults(void);
  void GfxSettings_SyncFromAutoQuality(GfxQuality resolvedTier);
  void GfxSettings_SyncFromExternalQuality(GfxQuality externalTier);
  bool GfxSettings_NeedsHiZ(void);
  bool GfxSettings_NeedsGBuffer(void);
  bool GfxSettings_HasVulkanCompute(void);
  float GfxSettings_GetRenderScaleRung(int index);
  int GfxSettings_GetRenderScaleIndex(float scale);
  float GfxSettings_SnapRenderScale(float scale);
  int GfxSettings_GetFpsCapOption(int index);
  int GfxSettings_GetFpsCapIndex(int fpsCap);
  int GfxSettings_SanitizeFpsCap(int fpsCap);
  float GfxSettings_EstimateGpuLoad01(const GfxSettings *s);
  bool GfxSettings_LoadFromFile(GfxSettings *out, const char *filePath);
  bool GfxSettings_SaveToFile(const GfxSettings *s, const char *filePath);
  bool GfxSettings_SaveGlobal(void);
```
**Enums:** GfxPreset { GFX_PRESET_AUTO,GFX_PRESET_LOW,GFX_PRESET_MED,GFX_PRESET_HIGH,GFX_PRESET_ULTRA,GFX_PRESET_CUSTOM };GfxAAMode { GFX_AA_OFF,GFX_AA_FXAA,GFX_AA_TAA,GFX_AA_SMAA } GfxShadowLevel { GFX_SHADOW_OFF,GFX_SHADOW_LOW,GFX_SHADOW_MED,GFX_SHADOW_HIGH,GFX_SHADOW_ULTRA };GfxFogLevel { GFX_FOG_OFF,GFX_FOG_HEIGHT,GFX_FOG_VOLUMETRIC }
**Structs** (fields in header): GfxSettings

### `core/material/material_system.h`
```c
  void EffectMaterial_ConfigureRadiant(EffectMaterialParams *params, const RadiantMaterialConfig *config);
  void EffectMaterial_ConfigureAbsorptive(EffectMaterialParams *params, const AbsorptiveMaterialConfig *config);
  void MaterialSystem_Init(void);
  void MaterialSystem_Unload(void);
  void Material_Get(EffectMaterial *outMat, MaterialPreset preset);
  void Material_LoadCustom(EffectMaterial *outMat, const EffectMaterialParams *params);
  void Material_LoadCustomShader(EffectMaterial *outMat, const EffectMaterialParams *params, const char* vsPath, const char* fsPath);
  void Material_LoadCustomVFX(EffectMaterial *outMat, const EffectMaterialParams *params, const EffectMaterialVFXOutput *output);
  void Material_LoadCustomShaderVFX(EffectMaterial *outMat, const EffectMaterialParams *params, const char *vsPath, const char *fsPath, const EffectMaterialVFXOutput *output);
  void Material_SetFloat(EffectMaterial *mat, const char *uniformName, float val);
  void Material_Begin(EffectMaterial mat);
  void Material_End(void);
  bool Material_BeginVFX(EffectMaterial mat, VFXRenderPass pass, bool depthWrite, VFXRenderScope *outScope);
  void Material_EndVFX(VFXRenderScope *scope);
  void EffectMaterialInstanced_Load(EffectMaterialInstanced *outMat, const EffectMaterialParams *params);
  void EffectMaterialInstanced_Begin(EffectMaterialInstanced mat);
  void EffectMaterialInstanced_End(void);
  void CrystalMaterial_Load(CrystalMaterial *outMat, const CrystalMaterialParams *params);
  void CrystalMaterial_Begin(CrystalMaterial mat);
  void CrystalMaterial_End(void);
  void CrystalMaterial_SetGrowProgress(CrystalMaterial mat, float progress);
  void CrystalMaterialInstanced_Load(CrystalMaterialInstanced *outMat, const CrystalMaterialParams *params);
  void CrystalMaterialInstanced_Begin(CrystalMaterialInstanced mat);
  void CrystalMaterialInstanced_SetGrowProgress(CrystalMaterialInstanced mat, float progress);
  void CrystalMaterialInstanced_End(void);
```
**Enums:** MaterialPreset { MAT_FIRE,MAT_ICE,MAT_WATER,MAT_PORTAL,MAT_ROCK,MAT_METAL,MAT_GLASS,MAT_CUSTOM };VfxMaterialClass { VFX_MAT_CLASS_EMISSIVE,VFX_MAT_CLASS_ABSORPTIVE } EffectMaterialGeometryMode { EFFECT_MATERIAL_GEOMETRY_MESH,EFFECT_MATERIAL_GEOMETRY_IMMEDIATE }
**Structs** (fields in header): EffectMaterialParams, RadiantMaterialConfig, AbsorptiveMaterialConfig, EffectMaterialVFXOutput, EffectMaterial, CrystalMaterialParams, CrystalMaterial, VfxParamDesc

### `core/geometry/procedural_mesh_utils.h`
```c
  void DrawCoreSphere(Vector3 center, float radius, int rings, int slices, Color color);
  void DrawCoreBillboardQuad(Vector3 center, float halfSize, Camera3D cam, Color color);
  void DrawCoreOrientedQuad(Vector3 center, Vector3 normal, float halfSize, Color color);
  void DrawCoreCrossQuads(Vector3 base, float halfWidth, float height, int planeCount, Color color);
  void DrawCoreGroundPatch(Vector3 center, float halfSize, int subdiv, float yLift, GroundHeightSampleFn heightFn, void *userData, Color color);
  void DrawCoreCylinder(Vector3 bottom, Vector3 top, float radiusBottom, float radiusTop, int slices, Color color);
  void DrawCoreCone(Vector3 bottom, float radius, float height, int slices, Color color);
  void DrawCorePlaneRect(Vector3 center, Vector2 size, Color color);
  void DrawCorePlanePolygon(Vector3 center, float radius, int sides, Color color);
  void DrawCoreCube(Vector3 position, float width, float height, float length, Color color);
  void DrawCoreTorus(Vector3 center, float innerRadius, float outerRadius, int sides, int rings, Color color);
  void DrawCorePrism(Vector3 bottom, Vector3 top, float radius, int sides, Color color);
  void ProceduralMesh_DrawCrescentSlash(Vector3 center, Vector3 forward, Vector3 right, float radius, float width, float arcAngle, float tiltAngle, Color color);
  Vector3 ProceduralMesh_BezierPoint(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t);
  Vector3 ProceduralMesh_BezierTangent(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t);
  Vector3 ProceduralMesh_BezierPoint(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t);
  Vector3 ProceduralMesh_BezierTangent(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t);
  Vector3 PMSweptSection_ClampOffset(Vector3 rawOffset, float localRadius, float maxRadiusFrac, float ringGapLimit);
  PMTubeConfig PMTube_DefaultConfig(void);
  void PMTube_BuildAlongPath(PMTubeMesh *out, const Vector3 *pathPoints, int pathCount, float baseRadius, float startT, float endT, float time, int segments, int radialSegs, const PMTubeConfig *cfg);
  void PMTube_Draw(const PMTubeMesh *data, float uvLengthScale);
  void PMTube_DrawEx(const PMTubeMesh *data, float uvLengthScale, float uvOffset);
  void PMTube_DrawFaded(const PMTubeMesh *data, float uvLengthScale, float uvOffset, Color base, float fadeInEnd, float fadeOutStart, float metresPerTile);
  void PMTube_DrawFadedColored(const PMTubeMesh *data, float uvLengthScale, float uvOffset, Color headColor, Color tailColor, float fadeInEnd, float fadeOutStart, float metresPerTile);
  PMDropletConfig PMDroplet_DefaultConfig(void);
  void PMDroplet_BuildAlongPath(PMDropletMesh *out, const Vector3 *pathPoints, int pathCount, float baseRadius, float startT, float endT, float time, int segments, int radialSegs, const PMDropletConfig *cfg);
  void PMDroplet_Draw(const PMDropletMesh *data, float uvLengthScale);
  void PMDroplet_DrawEx(const PMDropletMesh *data, float uvLengthScale, float uvOffset);
  PMCapsuleConfig PMCapsule_DefaultConfig(void);
  void PMCapsule_BuildAlongPath(PMCapsuleMesh *out, const Vector3 *pathPoints, int pathCount, float baseRadius, float startT, float endT, float time, int segments, int radialSegs, const PMCapsuleConfig *cfg);
  void PMCapsule_Draw(const PMCapsuleMesh *data, float uvLengthScale);
  void PMCapsule_DrawEx(const PMCapsuleMesh *data, float uvLengthScale, float uvOffset);
  void PMDroplet_BuildBezier(PMDropletMesh *out, Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float baseRadius, float flowProgress, float time, int segments, int radialSegs, const PMDropletConfig *cfg);
  WavePlaneConfig ProceduralMesh_DefaultWavePlaneConfig(void);
  void ProceduralMesh_BuildWavePlane(WavePlaneMeshData *out, Vector3 center, float width, float length, int segmentsX, int segmentsZ, float time, const WavePlaneConfig *cfg);
  void ProceduralMesh_DrawWavePlane(const WavePlaneMeshData *data, Color color);
  ShockwaveMeshConfig ProceduralMesh_DefaultShockwaveConfig(void);
  void ProceduralMesh_BuildShockwave(ShockwaveMeshData *out, Vector3 center, const ShockwaveMeshConfig *cfg, int slices, int radials, GroundHeightSampleFn heightFn, void *userData);
  void ProceduralMesh_DrawShockwave(const ShockwaveMeshData *data, const Color *radialColors);
  CurlingWaveConfig ProceduralMesh_DefaultCurlingWaveConfig(void);
  void ProceduralMesh_BuildCurlingWave(CurlingWaveMeshData *out, Vector3 baseCenter, Vector3 widthDirection, const CurlingWaveConfig *cfg, int profileSegs, int widthSegs);
  void ProceduralMesh_DrawCurlingWave(const CurlingWaveMeshData *data, Color color);
  void ProceduralMesh_BuildRock(RockMeshData *out, Vector3 center, float radius, float jitterAmount, int seed, int subdivisions);
  void ProceduralMesh_DrawRock(const RockMeshData *data, Color color);
  Mesh ProceduralMesh_BuildRockTemplateMesh(float radius, float jitterAmount, int seed, int subdivisions);
  ShardClusterConfig ProceduralMesh_DefaultShardClusterConfig(void);
  void ProceduralMesh_BuildShardCluster(ShardClusterMeshData *out, Vector3 origin, Vector3 mainDirection, int shardCount, float minLength, float maxLength, int seed, const ShardClusterConfig *cfg);
  void ProceduralMesh_DrawShardCluster(const ShardClusterMeshData *data, Color color);
  VortexFunnelConfig ProceduralMesh_DefaultVortexFunnelConfig(void);
  void ProceduralMesh_BuildVortexFunnel(VortexFunnelMeshData *out, Vector3 center, const VortexFunnelConfig *cfg, int heightSegs, int radialSegs, float time);
  void ProceduralMesh_DrawVortexFunnel(const VortexFunnelMeshData *data, Color color);
  void ProceduralMesh_BuildFissure(FissureMeshData *out, const Vector3 *pathPoints, int pathPointCount, float width, float depth, float jaggedness, int seed);
  void ProceduralMesh_DrawFissure(const FissureMeshData *data, Color color);
  void ProceduralMesh_DrawFissurePartial(const FissureMeshData *data, Color color, int maxSegments);
  void ProceduralMesh_DrawFissureShaded(const FissureMeshData *data, const Color crossColors[FISSURE_CROSS_VERTS], int maxSegments);
  Mesh ProceduralMesh_CreateBaseGrid(float width, float length, int segmentsX, int segmentsZ);
  Mesh ProceduralMesh_CreateBaseCylinder(int radialSegs, int heightSegs);
  MeshDisplacementParams ProceduralMesh_DefaultDisplacementParams(void);
  void ProceduralMesh_SetDisplacementUniforms(Shader shader, const MeshDisplacementParams *params);
  void ProceduralMesh_UnloadBase(Mesh *mesh);
  void ProceduralMesh_DrawOrganicStonePillar(Vector3 pillarPos, float currentHeight, float baseRad, float topRad);
  void ProceduralMesh_DrawOrganicPuddle(Vector3 pos, float radius);
  void ProceduralMesh_DrawCrystal(Vector3 pos, const CrystalDesc *desc, float progress, Color color);
  void ProceduralMesh_BuildCrystalCluster(CrystalClusterMeshData *out, Vector3 center, const CrystalDesc *desc, int count, int seed, float progress);
  void ProceduralMesh_DrawCrystalClusterMesh(const CrystalClusterMeshData *data, Color color);
  void ProceduralMesh_DrawCrystalCluster(Vector3 center, const CrystalDesc *desc, int count, int seed, float progress, Color color);
  Mesh ProceduralMesh_BuildCrystalClusterMesh(const CrystalDesc *desc, int count, int seed);
  Mesh ProceduralMesh_BuildCrystalTemplateMesh(const CrystalDesc *desc);
  void ProceduralMesh_DrawBakedCrystalCluster(Mesh mesh, Material material, Matrix transform);
  Material ProceduralMesh_GetPassthroughMaterial(Shader shader);
  PMRmfTubeConfig PMRmfTube_DefaultConfig(void);
  void PMRmf_BuildFrames(const Vector3 *positions, const Vector3 *tangents, int count, Vector3 *outRight, Vector3 *outUp);
  void PMRmf_BuildTube(const Vector3 *pathPoints, int pathCount, const PMRmfTubeConfig *cfg, PMRmfTubeMesh *outMesh);
  void PMRmf_Draw(const PMRmfTubeMesh *mesh, Color tint, float uvVScale, float uvVOffset);
```
**Structs** (fields in header): PMTubeConfig, PMTubeMesh, PMDropletConfig, PMDropletMesh, PMCapsuleConfig, PMCapsuleMesh, WavePlaneConfig, WavePlaneMeshData, ShockwaveMeshConfig, ShockwaveMeshData, CurlingWaveConfig, CurlingWaveMeshData, RockMeshData, ShardClusterConfig, ShardClusterMeshData, VortexFunnelConfig, VortexFunnelMeshData, FissureMeshData, MeshDisplacementParams, CrystalDesc, CrystalClusterMeshData, PMRmfTubeConfig, PMRmfTubeMesh

### `core/composition/fire/surface_burn.h`
```c
  VFX_SurfaceBurnConfig VFX_SurfaceBurn_DefaultConfig(void);
  VFX_SurfaceBurnConfig *VFX_SurfaceBurn_GetLiveConfig(void);
  const char *VFX_SurfaceBurnMode_Name(VFX_SurfaceBurnMode mode);
  int VFX_SurfaceBurn_GetParams(VFX_SurfaceBurnConfig *cfg, VFX_ParamDef *out, int max);
  int VFX_ComposeSurfaceBurn(const VFX_SurfaceBurnConfig *cfg);
  int VFX_ComposeSurfaceBurnRadial(Vector3 center, float radius, const VFX_SurfaceBurnConfig *cfg);
  int VFX_ComposeSurfaceBurnPath(Vector3 a, Vector3 b, float halfWidth, const VFX_SurfaceBurnConfig *cfg);
  void VFX_KillSurfaceBurn(int handle);
  void VFX_SurfaceBurn_KillAll(void);
  int VC_SurfaceBurn_GetActiveCount(void);
  void VC_SurfaceBurn_Update(float dt);
```
**Structs** (fields in header): VFX_SurfaceBurnConfig

### `core/composition/visual_composer.h`
```c
  void VFX_Compose_PrewarmCombat(void);
  Shader VFX_Compose_GetSurfaceBurnShader(void);
  Shader VFX_Compose_GetSurfaceFreezeShader(void);
  Shader VFX_Compose_GetEarthCrackFieldShader(void);
  Shader VFX_Compose_GetEarthCrackParticleShader(void);
  Shader VFX_Compose_GetEarthFractureShader(void);
  Shader VFX_Compose_GetShockwaveShader(void);
  Shader VFX_Compose_GetShockRingShader(void);
  Shader VFX_Compose_GetSlashShader(void);
  Shader VFX_Compose_GetGuidingWindShader(void);
  void VFX_Compose_UpdateProducers(float dt);
  void VFX_Compose_UpdateConsumers(float dt);
  void VFX_Compose_Update(float dt);
  void VFX_Compose_Draw3D(Camera3D cam);
  VFX_LightningArcConfig VFX_LightningArc_DefaultConfig(void);
  int VFX_LightningArc_Spawn(Vector3 from, Vector3 to, const VFX_LightningArcConfig *config);
  void VFX_LightningArc_SetEndpoints(int handle, Vector3 from, Vector3 to);
  void VFX_LightningArc_Kill(int handle);
  VFX_LightningTrailConfig VFX_LightningTrail_DefaultConfig(void);
  int VFX_LightningTrail_Spawn(Vector3 head, const VFX_LightningTrailConfig *config);
  void VFX_LightningTrail_SetHead(int handle, Vector3 head);
  void VFX_LightningTrail_Stop(int handle);
  void VFX_LightningTrail_Kill(int handle);
  void VFX_ComposeLightningGroundRicochet(Vector3 impactPos, VC_MaterialId material, float scale, unsigned int seed);
  void VFX_ComposeSmokeVolume(Vector3 pos, float scale, float density, VFX_SmokeStyle style);
  int VFX_SmokeVolumeEmitter_Spawn(Vector3 pos, float scale, float density, VFX_SmokeStyle style);
  void VFX_SmokeVolumeEmitter_SetTransform(int handle, Vector3 pos, Vector3 wind);
  void VFX_SmokeVolumeEmitter_SetDensity(int handle, float density01);
  void VFX_SmokeVolumeEmitter_Stop(int handle);
  void VFX_KillSmokeVolumeEmitter(int handle);
  const char *VFX_SmokeStyle_Name(VFX_SmokeStyle style);
  VFX_FireConfig VFX_Fire_DefaultConfig(void);
  VFX_FireConfig *VFX_Fire_GetLiveConfig(void);
  void VFX_Fire_ApplyPreset(VFX_FireConfig *cfg, VFX_FirePreset preset);
  int VFX_Fire_GetParams(VFX_FireConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeFireEx(Vector3 pos, const VFX_FireConfig *cfg);
  void VFX_KillFire(int handle);
  void VFX_Fire_Warmup(void);
  const char *VFX_FirePreset_Name(VFX_FirePreset preset);
  const char *VFX_FireMode_Name(VFX_FireMode mode);
  const char *VFX_FireEmitterShape_Name(VFX_FireEmitterShape shape);
  const char *VFX_FireEmissionMode_Name(VFX_FireEmissionMode mode);
  const char *VFX_FireMotion_Name(VFX_FireMotionType motion);
  const char *VFX_FireAttachment_Name(VFX_FireAttachment attachment);
  VFX_GuidedEarthConfig VFX_GuidedEarth_DefaultConfig(void);
  VFX_GuidedEarthConfig *VFX_GuidedEarth_GetLiveConfig(void);
  void VFX_GuidedEarth_ApplyPreset(VFX_GuidedEarthConfig *cfg, VFX_GuidedEarthPreset preset);
  int VFX_GuidedEarth_GetParams(VFX_GuidedEarthConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeGuidedEarth(const VFX_GuidedEarthConfig *cfg);
  int VFX_ComposeGuidedEarthEx(Vector3 source, Vector3 target, const VFX_GuidedEarthConfig *cfg);
  void VFX_KillGuidedEarth(int handle);
  const char *VFX_GuidedEarthPreset_Name(VFX_GuidedEarthPreset preset);
  const char *VFX_EarthRockStyle_Name(VFX_EarthRockStyle style);
  const char *VFX_EarthSpawnMode_Name(VFX_EarthSpawnMode mode);
  const char *VFX_EarthTrajectory_Name(VFX_EarthTrajectoryMode traj);
  const char *VFX_EarthImpact_Name(VFX_EarthImpactMode impact);
  void VC_GuidedEarth_Update(float dt);
  void VC_GuidedEarth_Draw3D(Camera3D cam);
  void VC_GuidedEarth_DrawShadowPass(void);
  VFX_SeismicWaveConfig VFX_SeismicWave_DefaultConfig(void);
  VFX_SeismicWaveConfig *VFX_SeismicWave_GetLiveConfig(void);
  void VFX_SeismicWave_ApplyPreset(VFX_SeismicWaveConfig *cfg, VFX_SeismicWavePreset preset);
  int VFX_SeismicWave_GetParams(VFX_SeismicWaveConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeSeismicWave(const VFX_SeismicWaveConfig *cfg);
  int VFX_ComposeSeismicWaveEx(Vector3 source, Vector3 target, const VFX_SeismicWaveConfig *cfg);
  void VFX_KillSeismicWave(int handle);
  const char *VFX_SeismicWavePreset_Name(VFX_SeismicWavePreset preset);
  const char *VFX_SeismicWaveStyle_Name(VFX_SeismicWaveStyle style);
  void VC_SeismicWave_Update(float dt);
  void VC_SeismicWave_Draw3D(Camera3D cam);
  void VC_SeismicWave_DrawShadowPass(void);
  float VC_SeismicWave_GetGroundDisplacementAt(float x, float z);
  bool VC_SeismicWave_GetPrimaryWaveData(Vector4 *outOriginDir, Vector4 *outWaveParams, Vector4 *outWaveProfile);
  VFX_EarthSpikeConfig VFX_EarthSpike_DefaultConfig(void);
  VFX_EarthSpikeConfig *VFX_EarthSpike_GetLiveConfig(void);
  void VFX_EarthSpike_ApplyPreset(VFX_EarthSpikeConfig *cfg, VFX_EarthSpikePreset preset);
  void VFX_EarthSpike_ApplyStyle(VFX_EarthSpikeConfig *cfg, VFX_EarthSpikeStyle style);
  int VFX_EarthSpike_GetParams(VFX_EarthSpikeConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeEarthSpike(const VFX_EarthSpikeConfig *cfg);
  int VFX_ComposeEarthSpikeEx(Vector3 source, Vector3 target, const VFX_EarthSpikeConfig *cfg);
  void VFX_KillEarthSpike(int handle);
  void VFX_EarthSpike_KillAll(void);
  const char *VFX_EarthSpikePreset_Name(VFX_EarthSpikePreset preset);
  const char *VFX_EarthSpikeShape_Name(VFX_EarthSpikeShape shape);
  const char *VFX_EarthSpikeStyle_Name(VFX_EarthSpikeStyle style);
  const char *VFX_EarthSpikeFormation_Name(VFX_EarthSpikeFormation formation);
  const char *VFX_EarthSpikeExit_Name(VFX_EarthSpikeExit exitMode);
  void VC_EarthSpike_Update(float dt);
  void VC_EarthSpike_Draw3D(Camera3D cam);
  void VC_EarthSpike_DrawShadowPass(void);
  int VFX_StoneArmor_Spawn(Vector3 pos, Vector3 forward, VFX_StoneArmorMode mode, float scale, float duration);
  void VFX_StoneArmor_SetTransform(int handle, Vector3 pos, Vector3 forward);
  void VFX_StoneArmor_SetActivePlates(int handle, int activePlates);
  void VFX_StoneArmor_Stop(int handle);
  void VFX_StoneArmor_Kill(int handle);
  void VC_StoneArmor_Update(float dt);
  void VC_StoneArmor_Draw3D(Camera3D cam);
  int VFX_StoneFormationZone_Spawn(Vector3 center, float radius, float duration);
  void VFX_StoneFormationZone_SetPulse(int handle, float pulse01);
  void VFX_StoneFormationZone_Stop(int handle);
  void VFX_StoneFormationZone_Kill(int handle);
  void VC_StoneFormationZone_Update(float dt);
  void VC_StoneFormationZone_Draw3D(Camera3D cam);
  VFX_EarthCrackConfig VFX_EarthCrack_DefaultConfig(void);
  VFX_EarthCrackConfig *VFX_EarthCrack_GetLiveConfig(void);
  void VFX_EarthCrack_ApplyPreset(VFX_EarthCrackConfig *cfg, VFX_EarthCrackPreset preset);
  void VFX_EarthCrack_ApplyStyle(VFX_EarthCrackConfig *cfg, VFX_EarthCrackStyle style);
  int VFX_EarthCrack_GetParams(VFX_EarthCrackConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeEarthCrack(const VFX_EarthCrackConfig *cfg);
  int VFX_ComposeEarthCrackRadial(Vector3 epicenter, float radius, const VFX_EarthCrackConfig *cfgOrNull);
  int VFX_ComposeEarthCrackPath(const Vector3 *pathWaypoints, int count, float width, const VFX_EarthCrackConfig *cfgOrNull);
  int VFX_ComposeEarthCrackAB(Vector3 start, Vector3 end, float width, const VFX_EarthCrackConfig *cfgOrNull);
  void VFX_KillEarthCrack(int handle);
  void VFX_EarthCrack_KillAll(void);
  const char *VFX_EarthCrackPreset_Name(VFX_EarthCrackPreset preset);
  const char *VFX_EarthCrackStyle_Name(VFX_EarthCrackStyle style);
  const char *VFX_EarthCrackMode_Name(VFX_EarthCrackMode mode);
  void VC_EarthCrack_Update(float dt);
  void VC_EarthCrack_Draw3D(Camera3D cam);
  VFX_GranularConfig VFX_Granular_DefaultConfig(void);
  VFX_GranularConfig VFX_Granular_FromPreset(VFX_GranularPreset preset);
  VFX_GranularConfig VFX_Granular_Make(VFX_GranularMotion motion, GranularMaterialId material, int count);
  VFX_GranularConfig *VFX_Granular_GetLiveConfig(void);
  void VFX_Granular_ApplyPreset(VFX_GranularConfig *cfg, VFX_GranularPreset preset);
  int VFX_Granular_GetParams(VFX_GranularConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  const char *VFX_GranularPreset_Name(VFX_GranularPreset preset);
  int VFX_ComposeGranular(Vector3 pos, VFX_GranularPreset preset);
  int VFX_ComposeGranularEx(Vector3 source, Vector3 target, const VFX_GranularConfig *cfg);
  void VFX_KillGranular(int handle);
  VFX_SandFunnelConfig VFX_SandFunnel_DefaultConfig(void);
  void VFX_SandFunnel_Warmup(void);
  int VFX_ComposeSandFunnel(Vector3 basePos, VC_MaterialId matId, const VFX_SandFunnelConfig *cfg);
  void VFX_SandFunnel_UpdateState(int handle, Vector3 basePos, Vector3 velocity, float power01, float implosion01);
  void VFX_SandFunnel_Stop(int handle);
  void VFX_KillSandFunnel(int handle);
  VFX_GuidedLiquidConfig VFX_GuidedLiquid_DefaultConfig(void);
  VFX_GuidedLiquidConfig *VFX_GuidedLiquid_GetLiveConfig(void);
  void VFX_GuidedLiquid_ApplyPreset(VFX_GuidedLiquidConfig *cfg, VFX_GuidedLiquidPreset preset);
  int VFX_GuidedLiquid_GetParams(VFX_GuidedLiquidConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeGuidedLiquid(const VFX_GuidedLiquidConfig *cfg);
  int VFX_ComposeGuidedLiquidEx(Vector3 source, Vector3 target, const VFX_GuidedLiquidConfig *cfg);
  int VFX_ComposeGuidedLiquidPreset(Vector3 source, Vector3 target, VFX_GuidedLiquidPreset preset);
  int VFX_ComposeGuidedLiquidScaled(Vector3 source, Vector3 target, VFX_GuidedLiquidPreset preset, float scale);
  VFX_GuidedLiquidConfig VFX_GuidedLiquid_PresetConfig(VFX_GuidedLiquidPreset preset);
  void VFX_KillGuidedLiquid(int handle);
  const char *VFX_GuidedLiquidPreset_Name(VFX_GuidedLiquidPreset preset);
  const char *VFX_LiquidSpawnMode_Name(VFX_LiquidSpawnMode mode);
  const char *VFX_LiquidEmissionShape_Name(VFX_LiquidEmissionShape shape);
  const char *VFX_LiquidTrajectory_Name(VFX_LiquidTrajectoryMode traj);
  const char *VFX_LiquidImpact_Name(VFX_LiquidImpactMode impact);
  const char *VFX_LiquidBackend_Name(VFX_LiquidRenderBackend backend);
  bool VFX_GuidedLiquid_IsAnyActive(void);
  void VC_GuidedLiquid_Update(float dt);
  void VC_GuidedLiquid_Draw3D(Camera3D cam);
  void VC_GuidedLiquid_SubmitSurface(void);
  void VC_GuidedLiquid_DrawShadowPass(void);
  void VC_GuidedLiquid_DrawRefraction(Camera3D cam);
  const char *VFX_WaterDragonPreset_Name(VFX_WaterDragonPreset preset);
  VFX_WaterDragonConfig VFX_WaterDragon_DefaultConfig(void);
  void VFX_WaterDragon_ApplyPreset(VFX_WaterDragonConfig *cfg, VFX_WaterDragonPreset preset);
  VFX_WaterDragonConfig *VFX_WaterDragon_GetLiveConfig(void);
  int VFX_WaterDragon_GetParams(VFX_WaterDragonConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeWaterDragon(const VFX_WaterDragonConfig *cfg);
  int VFX_ComposeWaterDragonEx(Vector3 source, Vector3 target, const VFX_WaterDragonConfig *cfg);
  void VFX_KillWaterDragon(int handle);
  bool VFX_WaterDragon_IsAnyActive(void);
  void VC_WaterDragon_Update(float dt);
  void VC_WaterDragon_Draw3D(Camera3D cam);
  void VC_WaterDragon_DrawRefraction(Camera3D cam);
  const char *VFX_WaterSplashPreset_Name(VFX_WaterSplashPreset preset);
  VFX_WaterSplashConfig VFX_WaterSplash_DefaultConfig(void);
  void VFX_WaterSplash_ApplyPreset(VFX_WaterSplashConfig *cfg, VFX_WaterSplashPreset preset);
  VFX_WaterSplashConfig *VFX_WaterSplash_GetLiveConfig(void);
  int VFX_WaterSplash_GetParams(VFX_WaterSplashConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeWaterSplash(const VFX_WaterSplashConfig *cfg);
  int VFX_ComposeWaterSplashEx(Vector3 position, Vector3 direction, const VFX_WaterSplashConfig *cfg);
  int VFX_ComposeWaterSplashOriented(Vector3 position, Vector3 direction, Vector3 surfaceNormal, const VFX_WaterSplashConfig *cfg);
  void VFX_KillWaterSplash(int handle);
  bool VFX_WaterSplash_IsAnyActive(void);
  void VC_WaterSplash_Update(float dt);
  void VC_WaterSplash_Draw3D(Camera3D cam);
  void VC_WaterSplash_DrawRefraction(Camera3D cam);
  void VC_WaterSplash_DrawShadowPass(void);
  void VFX_WaterContact_Reset(void);
  void VFX_WaterContact_Update(int slot, Vector3 pos, Vector3 vel, float radius, bool jumpedFromWater, bool dashing, float dt);
  const char *VFX_WaterDropletsPreset_Name(VFX_WaterDropletsPreset preset);
  VFX_WaterDropletsConfig VFX_WaterDroplets_DefaultConfig(void);
  void VFX_WaterDroplets_ApplyPreset(VFX_WaterDropletsConfig *cfg, VFX_WaterDropletsPreset preset);
  VFX_WaterDropletsConfig *VFX_WaterDroplets_GetLiveConfig(void);
  int VFX_WaterDroplets_GetParams(VFX_WaterDropletsConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeWaterDroplets(const VFX_WaterDropletsConfig *cfg);
  int VFX_ComposeWaterDropletsEx(Vector3 position, Vector3 direction, Vector3 planeNormal, const VFX_WaterDropletsConfig *cfg);
  void VFX_KillWaterDroplets(int handle);
  bool VFX_WaterDroplets_IsAnyActive(void);
  void VC_WaterDroplets_Update(float dt);
  void VC_WaterDroplets_Draw3D(Camera3D cam);
  VFX_TsunamiConfig VFX_Tsunami_DefaultConfig(void);
  VFX_TsunamiConfig *VFX_Tsunami_GetLiveConfig(void);
  void VFX_Tsunami_ApplyPreset(VFX_TsunamiConfig *cfg, VFX_TsunamiPreset preset);
  VFX_TsunamiConfig VFX_Tsunami_Preset(VFX_TsunamiPreset preset);
  int VFX_Tsunami_GetParams(VFX_TsunamiConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  const char *VFX_TsunamiPattern_Name(VFX_TsunamiPattern pattern);
  const char *VFX_TsunamiPreset_Name(VFX_TsunamiPreset preset);
  int VFX_ComposeTsunami(const VFX_TsunamiConfig *cfg);
  int VFX_ComposeTsunamiEx(Vector3 source, Vector3 target, const VFX_TsunamiConfig *cfg);
  void VFX_KillTsunami(int handle);
  bool VFX_Tsunami_IsAnyActive(void);
  void VC_Tsunami_Update(float dt);
  void VC_Tsunami_Draw3D(Camera3D cam);
  void VC_Tsunami_SubmitSurface(void);
  void VC_Tsunami_DrawShadowPass(void);
  VFX_MistVeilConfig VFX_MistVeil_DefaultConfig(void);
  VFX_MistVeilConfig *VFX_MistVeil_GetLiveConfig(void);
  void VFX_MistVeil_ApplyPreset(VFX_MistVeilConfig *cfg, VFX_MistVeilPreset preset);
  int VFX_MistVeil_GetParams(VFX_MistVeilConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  const char *VFX_MistVeilPreset_Name(VFX_MistVeilPreset preset);
  void VFX_ComposeMistVeilConfig(Vector3 source, Vector3 target, const VFX_MistVeilConfig *cfg);
  VFX_ColdAirflowConfig VFX_ColdAirflow_DefaultConfig(void);
  VFX_ColdAirflowConfig *VFX_ColdAirflow_GetLiveConfig(void);
  void VFX_ColdAirflow_ApplyPreset(VFX_ColdAirflowConfig *cfg, VFX_ColdAirflowPreset preset);
  const char *VFX_ColdAirflowMode_Name(VFX_ColdAirflowMode mode);
  const char *VFX_ColdAirflowPreset_Name(VFX_ColdAirflowPreset preset);
  int VFX_ColdAirflow_GetParams(VFX_ColdAirflowConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeColdAirflow(const VFX_ColdAirflowConfig *cfg);
  void VFX_ColdAirflow_UpdateSocket(int handle, Vector3 pos, Vector3 vel);
  void VFX_ColdAirflow_Stop(int handle);
  void VFX_KillColdAirflow(int handle);
  void VFX_ColdAirflow_KillAll(void);
  int VC_ColdAirflow_GetActiveCount(void);
  void VC_ColdAirflow_Update(float dt);
  VFX_CrystalDesc VFX_Crystal_DefaultDesc(VFX_CrystalStyle style);
  const char *VFX_CrystalStyle_Name(VFX_CrystalStyle style);
  int VFX_Crystal_Spawn(const VFX_CrystalDesc *desc);
  void VFX_Crystal_Kill(int handle);
  void VC_Crystal_ClearAll(void);
  int VC_Crystal_GetActiveCount(void);
  void VC_Crystal_Update(float dt);
  void VC_Crystal_Draw3D(Camera3D cam);
  void VC_Crystal_DrawRefraction(Camera3D cam);
  void VC_Crystal_DrawShadowPass(void);
  void VFX_Compose_PrepareRefraction(Camera3D cam);
  bool VFX_Compose_HasPreparedRefraction(void);
  void VFX_Compose_DrawRefraction(Camera3D cam);
  void VFX_Compose_UnloadRefraction(void);
  void VFX_CrystalShatter_Spawn(Vector3 center, Vector3 impulseDir, float spreadSpeed, int count, float shardScale, VFX_CrystalStyle style);
  int VC_CrystalShatter_GetActiveCount(void);
  void VC_CrystalShatter_ClearAll(void);
  int VFX_FreezePatch_Spawn(Vector3 center, float maxRadius, float spreadTime, float holdTime, float fadeTime, Color iceColor, Color frostColor);
  void VC_FreezePatch_ClearAll(void);
  int VC_FreezePatch_GetActiveCount(void);
  void VC_FreezePatch_Update(float dt);
  void VC_FreezePatch_Draw3D(Camera3D cam);
  VFX_SurfaceFreezeConfig VFX_SurfaceFreeze_DefaultConfig(void);
  VFX_SurfaceFreezeConfig *VFX_SurfaceFreeze_GetLiveConfig(void);
  void VFX_SurfaceFreeze_ApplyPreset(VFX_SurfaceFreezeConfig *cfg, VFX_SurfaceFreezePreset preset);
  void VFX_SurfaceFreeze_ApplyStyle(VFX_SurfaceFreezeConfig *cfg, VFX_SurfaceFreezeStyle style);
  int VFX_SurfaceFreeze_GetParams(VFX_SurfaceFreezeConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeSurfaceFreeze(const VFX_SurfaceFreezeConfig *cfg);
  int VFX_ComposeSurfaceFreezeRadial(Vector3 center, float radius, float spreadDuration, float holdDuration);
  int VFX_ComposeSurfaceFreezePath(Vector3 pointA, Vector3 pointB, float width, float spreadDuration, float holdDuration);
  void VFX_KillSurfaceFreeze(int handle);
  void VFX_SurfaceFreeze_KillAll(void);
  int VC_SurfaceFreeze_GetActiveCount(void);
  const char *VFX_SurfaceFreezeMode_Name(VFX_SurfaceFreezeMode mode);
  const char *VFX_SurfaceFreezeStyle_Name(VFX_SurfaceFreezeStyle style);
  const char *VFX_SurfaceFreezePreset_Name(VFX_SurfaceFreezePreset preset);
  void VC_SurfaceFreeze_Update(float dt);
  void VC_SurfaceFreeze_Draw3D(Camera3D cam);
  void VC_SurfaceFreeze_DrawRefraction(Camera3D cam);
  VFX_IceCrystalConfig VFX_IceCrystal_DefaultConfig(void);
  VFX_IceCrystalConfig *VFX_IceCrystal_GetLiveConfig(void);
  void VFX_IceCrystal_ApplyPreset(VFX_IceCrystalConfig *cfg, VFX_IceCrystalPreset preset);
  int VFX_IceCrystal_GetParams(VFX_IceCrystalConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  const char *VFX_IceCrystalPreset_Name(VFX_IceCrystalPreset preset);
  int VFX_ComposeIceCrystalEx(Vector3 source, Vector3 target, const VFX_IceCrystalConfig *cfg);
  void VFX_KillIceCrystal(int handle);
  bool VFX_IceCrystal_IsAnyActive(void);
  void VC_IceCrystal_Update(float dt);
  void VC_IceCrystal_Draw3D(Camera3D cam);
  void VC_IceCrystal_DrawShadowPass(void);
  VFX_FrostEchoConfig VFX_FrostEcho_DefaultConfig(void);
  VFX_FrostEchoConfig *VFX_FrostEcho_GetLiveConfig(void);
  int VFX_FrostEcho_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  int VFX_FrostEcho_Spawn(Vector3 pos, Vector3 forward, const VFX_FrostEchoConfig *cfg);
  void VFX_FrostEcho_Detonate(int handle);
  void VFX_FrostEcho_Kill(int handle);
  void VC_FrostEcho_Update(float dt);
  void VC_FrostEcho_Draw3D(Camera3D cam);
  void VC_FrostEcho_DrawRefraction(Camera3D cam);
  void VC_FrostEcho_DrawShadowPass(void);
  VFX_IceSwordArrayConfig VFX_IceSwordArray_DefaultConfig(void);
  VFX_IceSwordArrayConfig *VFX_IceSwordArray_GetLiveConfig(void);
  int VFX_IceSwordArray_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  int VFX_IceSwordArray_Spawn(Vector3 origin, Vector3 targetCenter, const VFX_IceSwordArrayConfig *cfg);
  void VFX_IceSwordArray_SetAnchor(int handle, Vector3 anchorPos);
  void VFX_IceSwordArray_TriggerPlunge(int handle, Vector3 targetCenter);
  void VFX_IceSwordArray_DetonateAll(int handle);
  void VFX_IceSwordArray_Kill(int handle);
  void VC_IceSwordArray_Update(float dt);
  void VC_IceSwordArray_Draw3D(Camera3D cam);
  void VC_IceSwordArray_DrawRefraction(Camera3D cam);
  void VC_IceSwordArray_DrawShadowPass(void);
  void VFX_ComposeFlame(Vector3 pos, VC_MaterialId matId, float scale, float intensity);
  void VFX_ComposeAmbientFire(Vector3 pos, VC_MaterialId matId, float scale, float intensity);
  void VFX_ComposeAmbientFireEx(Vector3 pos, VC_MaterialId matId, float scale, float intensity, VFX_FlameStyle style);
  const char *VFX_FlameStyle_Name(VFX_FlameStyle style);
  void VFX_ComposeFlameVolume(Vector3 pos, VC_MaterialId matId, float scale, float intensity);
  void VFX_ComposeFireballBurst(Vector3 pos, VC_MaterialId matId, float scale, float severity01);
  int VFX_FlameEmitter_Spawn(Vector3 pos, VC_MaterialId matId, float scale, float intensity);
  int VFX_FlameEmitter_SpawnEx(Vector3 pos, VC_MaterialId matId, float scale, float intensity, VFX_FlameStyle style);
  void VFX_FlameEmitter_SetTransform(int handle, Vector3 pos, Vector3 wind);
  void VFX_FlameEmitter_SetIntensity(int handle, float intensity01);
  void VFX_FlameEmitter_SetStyle(int handle, VFX_FlameStyle style);
  void VFX_FlameEmitter_SetVortex(int handle, float strength);
  void VFX_FlameEmitter_Stop(int handle);
  void VFX_KillFlameEmitter(int handle);
  VFX_GasPlumeConfig VFX_GasPlume_DefaultConfig(GasKind kind);
  int VFX_ComposeGasPlume(Vector3 pos, VC_MaterialId mat, const VFX_GasPlumeConfig *config);
  int VFX_GasPlume_Spawn(Vector3 pos, VC_MaterialId mat, const VFX_GasPlumeConfig *config);
  void VFX_GasPlume_SetIntensity(int handle, float intensity01);
  void VFX_GasPlume_Stop(int handle);
  void VFX_KillGasPlume(int handle);
  VFX_GasVortexConfig VFX_GasVortex_DefaultConfig(void);
  int VFX_ComposeGasVortex(Vector3 pos, VC_MaterialId mat, const VFX_GasVortexConfig *config);
  int VFX_GasVortex_Spawn(Vector3 pos, VC_MaterialId mat, const VFX_GasVortexConfig *config);
  void VFX_GasVortex_SetIntensity(int handle, float intensity01);
  void VFX_GasVortex_Stop(int handle);
  void VFX_KillGasVortex(int handle);
  VFX_GasShockwaveConfig VFX_GasShockwave_DefaultConfig(void);
  void VFX_GasShockwave_ApplyPreset(VFX_GasShockwaveConfig *config, VFX_GasShockwavePreset preset);
  const char *VFX_GasShockwavePreset_Name(VFX_GasShockwavePreset preset);
  VFX_GasShockwaveConfig *VFX_GasShockwave_GetLiveConfig(void);
  int VFX_GasShockwave_GetParams(VFX_GasShockwaveConfig *config, VFX_ParamDef *out, int max);
  void VFX_ComposeGasShockwave(Vector3 pos, VC_MaterialId mat, const VFX_GasShockwaveConfig *config);
  int VFX_GasShockwave_Spawn(Vector3 pos, VC_MaterialId mat, const VFX_GasShockwaveConfig *config);
  void VFX_GasShockwave_Stop(int handle);
  void VFX_KillGasShockwave(int handle);
  int VFX_ComposePalmQiImpact(Vector3 impact, Vector3 direction, VC_MaterialId material, GasPriority priority);
  void VFX_KillPalmQiImpact(int handle);
  VFX_FlameJetConfig VFX_FlameJet_DefaultConfig(void);
  void VFX_ComposeFlameJet(Vector3 start, Vector3 end, VC_MaterialId mat, const VFX_FlameJetConfig *config);
  int VFX_FlameJet_Spawn(Vector3 start, Vector3 end, VC_MaterialId mat, const VFX_FlameJetConfig *config);
  void VFX_FlameJet_SetIntensity(int handle, float intensity01);
  void VFX_FlameJet_Stop(int handle);
  void VFX_KillFlameJet(int handle);
  VFX_ShieldDesc VFX_Shield_DefaultDesc(VFX_ShieldPreset preset);
  const char *VFX_ShieldPreset_Name(VFX_ShieldPreset preset);
  const char *VFX_ShieldGroundMode_Name(VFX_ShieldGroundMode mode);
  int VFX_Shield_GetParams(VFX_ShieldDesc *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_Shield_SpawnEx(Vector3 pos, VC_MaterialId mat, float radius, float intensity, const VFX_ShieldDesc *desc);
  void VFX_Shield_SetGroundMode(int handle, VFX_ShieldGroundMode mode);
  void VFX_Shield_SetDesc(int handle, const VFX_ShieldDesc *desc);
  void VFX_Shield_TriggerImpact(int handle, Vector3 impactWorld);
  int VFX_ShieldShell_Spawn(Vector3 pos, VC_MaterialId mat, float radius, float intensity);
  int VFX_ShieldShell_SpawnEx(Vector3 pos, VC_MaterialId mat, float radius, float intensity, const VFX_ShieldSurface *surface);
  void VFX_ShieldShell_SetTransform(int handle, Vector3 pos);
  void VFX_ShieldShell_SetIntensity(int handle, float intensity01);
  void VFX_ShieldShell_SetSurface(int handle, const VFX_ShieldSurface *surface);
  void VFX_ShieldShell_SetImpact(int handle, Vector3 impactWorld, float timeSinceImpact);
  void VFX_ShieldShell_SetGroundContact(int handle, bool onGround);
  void VFX_ShieldShell_Stop(int handle);
  void VFX_KillShieldShell(int handle);
  void VFX_ShieldShell_DrawRefraction(Camera3D camera);
  void VFX_FlowShield_DrawRefraction(Camera3D camera);
  const char *VFX_RuneCircleVariant_Name(VFX_RuneCircleVariant variant);
  VFX_RuneCircleVariant VFX_RuneCircle_VariantForMaterial(VC_MaterialId mat);
  VFX_RuneCircleConfig *VFX_RuneCircle_GetLiveConfig(void);
  int VFX_RuneCircle_GetParams(VFX_RuneCircleConfig *cfg, VFX_ParamDef *out, int maxOut);
  void VFX_ComposeRuneCircleVariant(Vector3 center, Vector3 normal, VFX_RuneCircleVariant variant, float radius, float t01, int ringCount);
  void VFX_ComposeRuneCircle(Vector3 center, Vector3 normal, VC_MaterialId mat, float radius, float t01, int ringCount);
  void VFX_ComposeCoreGlow(Vector3 center, VC_MaterialId mat, float radius, float intensity01);
  VFX_ShockwaveDesc VFX_Shockwave_DefaultDesc(VFX_ShockwaveVariant variant);
  const char *VFX_ShockwaveVariant_Name(VFX_ShockwaveVariant variant);
  const char *VFX_ShockwaveShape_Name(VFX_ShockwaveShape shape);
  int VFX_Shockwave_GetParams(VFX_ShockwaveDesc *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeShockwave(Vector3 center, Vector3 normal, VC_MaterialId mat, float radius, float t01);
  void VFX_ComposeShockwaveEx(Vector3 center, Vector3 normal, VC_MaterialId mat, float radius, float t01, const VFX_ShockwaveDesc *desc);
  int VFX_SpawnShockwave(Vector3 center, Vector3 normal, VC_MaterialId mat, float radius, float duration);
  int VFX_SpawnShockwaveEx(Vector3 center, Vector3 normal, VC_MaterialId mat, float radius, float duration, const VFX_ShockwaveDesc *desc);
  VFX_ShockwaveSphereDesc VFX_ShockwaveSphere_DefaultDesc(VFX_ShockwaveVariant variant);
  int VFX_ShockwaveSphere_GetParams(VFX_ShockwaveSphereDesc *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeShockwaveSphere(Vector3 center, VC_MaterialId mat, float radius, float t01);
  void VFX_ComposeShockwaveSphereEx(Vector3 center, VC_MaterialId mat, float radius, float t01, const VFX_ShockwaveSphereDesc *desc);
  void VFX_ComposeShockRing(Vector3 center, Vector3 normal, VC_MaterialId mat, float radius, float t01);
  int VFX_SpawnShockRing(Vector3 center, Vector3 normal, VC_MaterialId mat, float radius, float duration);
  VFX_ShockRingDesc VFX_ShockRing_DefaultDesc(VFX_ShockRingVariant variant);
  const char *VFX_ShockRingVariant_Name(VFX_ShockRingVariant variant);
  int VFX_ShockRing_GetParams(VFX_ShockRingDesc *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeShockRingEx(Vector3 center, Vector3 normal, VC_MaterialId mat, float radius, float t01, const VFX_ShockRingDesc *desc);
  int VFX_SpawnShockRingEx(Vector3 center, Vector3 normal, VC_MaterialId mat, float radius, float duration, const VFX_ShockRingDesc *desc);
  void VFX_ComposeDebrisShards(Vector3 pos, Vector3 vel, VC_MaterialId mat, float scale, int count);
  void VFX_ComposeDissolveExit(Vector3 pos, VC_MaterialId mat, float scale, float t01);
  void VFX_ComposeSweepSlash(Vector3 origin, Vector3 dir, VC_MaterialId mat, float length, float arcRad, float t01);
  void VFX_ComposeSweepSlashEx(Vector3 origin, Vector3 dir, Vector3 planeNormal, VC_MaterialId mat, float length, float arcRad, float t01);
  void VFX_ComposeCentripetalSlash(Vector3 origin, float yaw, VC_MaterialId mat, float progress, float duration, Camera3D camera);
  void VFX_ComposeCentripetalSlashEx(Vector3 origin, float yaw, Color coreColor, Color rimColor, float progress, float duration, Camera3D camera);
  VFX_OpticalFlareConfig VFX_OpticalFlare_DefaultConfig(void);
  VFX_OpticalFlareConfig *VFX_OpticalFlare_GetLiveConfig(void);
  const char *VFX_OpticalFlareVariant_Name(VFX_OpticalFlareVariant variant);
  int VFX_OpticalFlare_GetParams(VFX_OpticalFlareConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_DrawOpticalStarburstStreak(Vector3 pos, Color coreCol, Color streakCol, float starRadius, float streakLength, float streakThickness, float intensity, Camera3D camera);
  void VFX_ComposeOpticalFlare(Vector3 pos, float starRadius, float streakLength, float intensity, Camera3D camera);
  void VFX_ComposeOpticalFlareEx(Vector3 pos, const VFX_OpticalFlareConfig *cfg, Camera3D camera);
  int VFX_OpticalFlare_Spawn(Vector3 pos, const VFX_OpticalFlareConfig *cfg, float duration);
  VFX_GroundPulseConfig VFX_GroundPulse_DefaultConfig(VFX_GroundPulsePreset preset);
  VFX_GroundPulseConfig *VFX_GroundPulse_GetLiveConfig(void);
  void VFX_GroundPulse_ApplyPreset(VFX_GroundPulseConfig *cfg, VFX_GroundPulsePreset preset);
  const char *VFX_GroundPulsePreset_Name(VFX_GroundPulsePreset preset);
  int VFX_GroundPulse_GetParams(VFX_GroundPulseConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeGroundPulse(Vector3 center, VFX_GroundPulsePreset preset, float radius, float t01);
  void VFX_ComposeGroundPulseEx(Vector3 center, float t01, const VFX_GroundPulseConfig *cfg);
  int VFX_SpawnGroundPulse(Vector3 center, VFX_GroundPulsePreset preset, float radius, float duration);
  int VFX_SpawnGroundPulseEx(Vector3 center, const VFX_GroundPulseConfig *cfg);
  const char *VFX_SwordFanPreset_Name(VFX_SwordFanPreset preset);
  VFX_SwordFanConfig VFX_SwordFan_DefaultConfig(VFX_SwordFanPreset preset);
  void VFX_SwordFan_ApplyPreset(VFX_SwordFanConfig *cfg, VFX_SwordFanPreset preset);
  VFX_SwordFanConfig *VFX_SwordFan_GetLiveConfig(void);
  int VFX_SwordFan_GetParams(VFX_SwordFanConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeSwordFan(Vector3 center, Vector3 forward, VFX_SwordFanPreset preset, float outerRadius, float arcDeg, float t01);
  void VFX_ComposeSwordFanEx(Vector3 center, Vector3 forward, Vector3 normal, float t01, const VFX_SwordFanConfig *cfg);
  int VFX_SwordFan_Spawn(Vector3 center, Vector3 forward, VFX_SwordFanPreset preset, float outerRadius, float arcDeg, float duration);
  int VFX_SwordFan_SpawnEx(Vector3 center, Vector3 forward, Vector3 normal, const VFX_SwordFanConfig *cfg);
  void VFX_SwordFan_Kill(int handle);
  const char *VFX_QiSwordOrbitPreset_Name(VFX_QiSwordOrbitPreset preset);
  VFX_QiSwordOrbitConfig VFX_QiSwordOrbit_DefaultConfig(VFX_QiSwordOrbitPreset preset);
  void VFX_QiSwordOrbit_ApplyPreset(VFX_QiSwordOrbitConfig *cfg, VFX_QiSwordOrbitPreset preset);
  VFX_QiSwordOrbitConfig *VFX_QiSwordOrbit_GetLiveConfig(void);
  int VFX_QiSwordOrbit_GetParams(VFX_QiSwordOrbitConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeQiSwordOrbitEx(Vector3 center, float t01, const VFX_QiSwordOrbitConfig *cfg, Camera3D cam);
  int VFX_QiSwordOrbit_Spawn(Vector3 center, VFX_QiSwordOrbitPreset preset, int swordCount, float startRadius, float duration);
  int VFX_QiSwordOrbit_SpawnEx(Vector3 center, const VFX_QiSwordOrbitConfig *cfg);
  void VFX_QiSwordOrbit_Kill(int handle);
  int VFX_MeshParticleEmitter_Spawn(const VFX_MeshParticleEmitterDesc *desc);
  int VFX_ComposeMeshParticleEmitter(const VFX_MeshParticleEmitterDesc *desc);
  void VFX_MeshParticleEmitter_SetTransform(int handle, Matrix transform);
  void VFX_MeshParticleEmitter_SetVariant(int handle, VFX_MeshParticleVariant variant);
  void VFX_MeshParticleEmitter_SetIntensity(int handle, float intensity01);
  void VFX_MeshParticleEmitter_Kill(int handle);
  void VFX_KillMeshParticleEmitter(int handle);
  const char *VFX_MeshParticleVariant_Name(VFX_MeshParticleVariant variant);
  const char *VFX_MeshSurfaceAuraVariant_Name(VFX_MeshSurfaceAuraVariant variant);
  VFX_MeshSurfaceAuraParams VFX_MeshSurfaceAuraParams_MakeVariant(VFX_MeshSurfaceAuraVariant variant);
  void VFX_DrawMeshSurfaceAura(Mesh mesh, Matrix transform, const VFX_MeshSurfaceAuraParams *params);
  void VFX_DrawModelSurfaceAura(Model model, Matrix transform, const VFX_MeshSurfaceAuraParams *params);
  void VFX_ComposeGuidingWind(Vector3 startPos, Vector3 targetPos, float progress, Camera3D camera);
  void VFX_ComposeLightShaft(Vector3 from, Vector3 to, VC_MaterialId mat, float width, float intensity);
  int VFX_ComposeTrail(const Matrix *followTransform, VC_MaterialId mat, float width, float lifetime, TrailPresetId preset);
  int VFX_ComposeTrailEx(const Matrix *followTransform, VC_MaterialId mat, float width, float lifetime, TrailPresetId preset, const VFX_TrailSurface *surface);
  const char *VFX_TrailPreset_Name(TrailPresetId preset);
  int VFX_TrailPresetStrandCount(TrailPresetId preset);
  bool VFX_TrailConfigApplyStrandPreset(TrailConfig *cfg, TrailPresetId preset, int strand, VC_MaterialId mat);
  bool VFX_TrailConfigApplyPreset(TrailConfig *cfg, TrailPresetId preset, VC_MaterialId mat);
  bool VFX_TrailRibbonApplyStrandPreset(TrailRibbonConfig *config, TrailPresetId preset, int strand, VC_MaterialId mat);
  bool VFX_TrailRibbonApplyPreset(TrailRibbonConfig *config, TrailPresetId preset, VC_MaterialId mat);
  void VFX_TrailSetWidth(int handle, float width01);
  void VFX_TrailSetHdrGain(int handle, float gain);
  void VFX_KillTrail(int handle);
  void VFX_Trail_Extinguish(int handle);
  const TrailRecipe *VFX_TrailGetPresetRecipe(TrailPresetId preset);
  VFX_VolumeTrailConfig VFX_VolumeTrail_DefaultConfig(void);
  void VFX_VolumeTrail_ApplyPreset(VFX_VolumeTrailConfig *cfg, VFX_VolumeTrailPreset preset);
  int VFX_VolumeTrail_GetParams(VFX_VolumeTrailConfig *cfg, VFX_ParamDef *out, int max);
  int VFX_VolumeTrail_SpawnEx(const VFX_VolumeTrailConfig *cfg, Vector3 origin, Vector3 axis, const Matrix *followTransform);
  bool VFX_VolumeTrail_UpdateConfig(int handle, const VFX_VolumeTrailConfig *cfg);
  bool VFX_VolumeTrail_IsActive(int handle);
  void VFX_VolumeTrail_SetOriginAxis(int handle, Vector3 origin, Vector3 axis);
  void VFX_VolumeTrail_SetDrift(int handle, Vector3 worldDrift);
  void VFX_VolumeTrail_SetEmissionScale(int handle, float scale);
  const char *VFX_VolumeTrailPreset_Name(VFX_VolumeTrailPreset preset);
  int VFX_VolumeTrail_Spawn(VFX_VolumeTrailPreset preset, Vector3 origin, Vector3 axis, const Matrix *followTransform, float scale);
  int VFX_ComposeSmokeColumn(Vector3 pos, VC_MaterialId mat, float radius, float height, VFX_ColumnKind kind, bool funnel);
  void VFX_SmokeColumn_Stop(int handle);
  int VFX_ComposeVolumeTrail(const Matrix *followTransform, VC_MaterialId mat, float radius, float lifetime, VFX_VolumeKind kind, bool funnel);
  int VFX_ComposeVolumeTrailEx(const Matrix *followTransform, VC_MaterialId mat, float radius, float lifetime, VFX_VolumeKind kind, const VFX_TrailSurface *surface);
  void VFX_VolumeTrail_Stop(int handle);
  void VFX_KillVolumeTrail(int handle);
  float VFX_GroundHeightFromMap(float worldX, float worldZ, void *unused);
  bool VFX_GroundSurfaceFromMap(float worldX, float worldZ, Vector3 *outPosition, Vector3 *outNormal, void *unused);
  void VFX_BeginWaterStreams(float time);
  void VFX_EndWaterStreams(void);
  void VFX_Trail_Stop(int trailId);
  const char *VFX_RibbonBurstVariant_Name(VFX_RibbonBurstVariant variant);
  VFX_RibbonBurstConfig VFX_RibbonBurst_DefaultConfig(void);
  VFX_RibbonBurstConfig *VFX_RibbonBurst_GetLiveConfig(void);
  int VFX_RibbonBurst_GetParams(VFX_RibbonBurstConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeRibbonBurstEx(Vector3 pos, const VFX_RibbonBurstConfig *cfg);
  void VFX_ComposeRibbonBurstVariant(Vector3 pos, VC_MaterialId matId, float scale, float severity01, VFX_RibbonBurstVariant variant);
  const char *VFX_DecalVariant_Name(VFX_DecalVariant variant);
  const char *VFX_SurfaceParticleRingVariant_Name(VFX_SurfaceParticleRingVariant variant);
  const char *VFX_ParticleRingVariant_Name(VFX_ParticleRingVariant variant);
  const char *VFX_ParticleRingOrientation_Name(VFX_ParticleRingOrientation orientation);
  const char *VFX_ParticleRingPreset_Name(VFX_ParticleRingPreset preset);
  VFX_ParticleRingConfig VFX_ParticleRing_DefaultConfig(void);
  void VFX_ParticleRing_ApplyPreset(VFX_ParticleRingConfig *cfg, VFX_ParticleRingPreset preset);
  VFX_ParticleRingConfig *VFX_ParticleRing_GetLiveConfig(void);
  int VFX_ParticleRing_GetParams(VFX_ParticleRingConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeParticleRingEx(Vector3 pos, const VFX_ParticleRingConfig *cfg);
  void VFX_ComposeParticleRingPreset(Vector3 pos, Vector3 normal, VFX_ParticleRingPreset preset, VC_MaterialId matId, float scale, float severity01);
  const char *VFX_ImpactDustVariant_Name(VFX_ImpactDustVariant variant);
  const char *VFX_ImpactDustShape_Name(VFX_ImpactDustShape shape);
  const char *VFX_ImpactDustPreset_Name(VFX_ImpactDustPreset preset);
  const char *VFX_ImpactDustMedium_Name(VFX_ImpactDustMedium medium);
  VFX_ImpactDustConfig VFX_ImpactDust_DefaultConfig(void);
  void VFX_ImpactDust_ApplyPreset(VFX_ImpactDustConfig *cfg, VFX_ImpactDustPreset preset);
  VFX_ImpactDustConfig *VFX_ImpactDust_GetLiveConfig(void);
  int VFX_ImpactDust_GetParams(VFX_ImpactDustConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeImpactDustEx(Vector3 pos, const VFX_ImpactDustConfig *cfg);
  void VFX_ComposeImpactDustPreset(Vector3 pos, Vector3 direction, VFX_ImpactDustPreset preset, VC_MaterialId matId, float scale, float severity01);
  void VFX_SurfaceImpact_Emit(const VFX_SurfaceImpactEvent *event);
  const char* VFX_WoodReactionState_Name(VFX_WoodReactionState state);
  const char* VFX_WoodVineCombo_Name(VFX_WoodVineCombo combo);
  const char* VFX_WoodLeafShape_Name(VFX_WoodLeafShape shape);
  const char* VFX_WoodFlowerType_Name(VFX_WoodFlowerType type);
  VFX_WoodLeavesConfig VFX_WoodLeaves_DefaultConfig(void);
  void VFX_ComposeWoodLeaves(const VFX_WoodLeavesConfig *config);
  VFX_WoodFlowerConfig VFX_WoodFlower_DefaultConfig(void);
  void VFX_ComposeWoodFlower(const VFX_WoodFlowerConfig *config);
  VFX_WoodPetalConfig VFX_WoodPetal_DefaultConfig(void);
  void VFX_ComposeWoodPetals(const VFX_WoodPetalConfig *config);
  VFX_WoodVineConfig VFX_WoodVine_DefaultConfig(void);
  const char* VFX_WoodVineVariant_Name(VFX_WoodVineVariant variant);
  const char* VFX_WoodVineStyle_Name(VFX_WoodVineStyle style);
  void VFX_ComposeWoodVineSeedSprout(Vector3 impactPos, float progress, unsigned int seed, VFX_WoodVineStyle style);
  void VFX_ComposeWoodVine(const VFX_WoodVineConfig *config);
  bool VFX_GuidedParticleApplyStyle(ParticleConfig *particle, VFX_GuidedParticleStyle style, VC_MaterialId material);
  VFX_GuidedMotionConfig VFX_GuidedMotion_DefaultConfig(void);
  int VFX_GuidedMotion_GetParams(VFX_GuidedMotionConfig *cfg,VFX_ParamDef *outParams,int maxParams);
  MotionFieldHandle VFX_ComposeGuidedMotionEx(const VFX_GuidedMotionConfig *config);
  void VFX_ComposeGuidedMotion(Vector3 source, Vector3 target);
  VFX_GuidedParticleConfig VFX_GuidedParticle_DefaultConfig(void);
  int VFX_GuidedParticle_GetParams(VFX_GuidedParticleConfig *cfg,VFX_ParamDef *outParams,int maxParams);
  MotionFieldHandle VFX_ComposeGuidedParticleEx(const VFX_GuidedParticleConfig *config);
  VFX_MotionRibbonConfig VFX_MotionRibbon_DefaultConfig(void);
  int VFX_MotionRibbon_GetParams(VFX_MotionRibbonConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_TrailApplyMotionConfig(const VFX_MotionRibbonConfig *cfg);
  int VFX_WoodLeaves_GetParams(VFX_WoodLeavesConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_WoodFlower_GetParams(VFX_WoodFlowerConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_WoodPetals_GetParams(VFX_WoodPetalConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_WoodVine_GetParams(VFX_WoodVineConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  VFX_LiquidOrbConfig VFX_LiquidOrb_DefaultConfig(void);
  VFX_LiquidOrbConfig *VFX_LiquidOrb_GetLiveConfig(void);
  int VFX_LiquidOrb_GetParams(VFX_LiquidOrbConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeLiquidOrbEx(const VFX_LiquidOrbConfig *config);
  VFX_FoliageSpawnParams VFX_FoliageSpawnParams_Default(void);
  void VFX_FoliageSystem_Init(void);
  void VFX_FoliageSystem_Reset(void);
  int VFX_FoliageSystem_GetActiveCount(void);
  int VFX_FoliageSystem_SpawnCluster(const VFX_FoliageSpawnParams *params);
  int VFX_FoliageSystem_DetachInRadius(Vector3 center, float radius, Vector3 impulse);
  void VFX_FoliageSystem_SetForceField(const struct ForceField *ff);
  void VFX_FoliageSystem_ClearForceField(void);
  void VFX_FoliageSystem_SetHomingTarget(Vector3 targetPos, float suctionStrength, float swirlStrength);
  void VFX_FoliageSystem_ClearHomingTarget(void);
  bool VFX_FoliageSystem_IsHomingActive(void);
  void VFX_FoliageSystem_Update(float dt, const struct ForceField *externalForceField);
  void VFX_FoliageSystem_Draw(void);
  void VFX_FoliageSystem_DrawShadowPass(void);
  int VFX_Foliage_SpawnFreeLeaves(Vector3 center, float radius, int count, float mass, VFX_WoodVineStyle style);
  int VFX_Foliage_SpawnFreePetals(Vector3 center, float radius, int count, float mass, VFX_WoodFlowerType flowerType, VFX_WoodVineStyle style);
  int VFX_Foliage_SpawnAttachedLeaves(const VFX_BotanicalSocket *sockets, int socketCount, VFX_WoodLeafShape shape, VFX_WoodVineStyle style);
  int VFX_Foliage_SpawnAttachedFlowers(const VFX_BotanicalSocket *sockets, int socketCount, VFX_WoodFlowerType type, VFX_WoodVineStyle style);
  int VFX_Foliage_DetachInRadius(Vector3 center, float radius, Vector3 impulse);
  void VC_WoodFoliage_Update(float dt);
  void VC_WoodFoliage_Draw3D(Camera3D cam);
  VFX_MetalBladesConfig VFX_MetalBlades_DefaultConfig(void);
  int VFX_ComposeMetalBlades(Vector3 origin, Vector3 forward, const VFX_MetalBladesConfig *cfg);
  void VFX_MetalBlades_SetOrigin(int handle, Vector3 origin, Vector3 forward);
  int VFX_MetalBlades_LaunchNext(int handle, Vector3 targetPos);
  bool VFX_MetalBlades_GetBladeState(int handle, int bladeIdx, Vector3 *outPos, bool *outLaunched, bool *outActive);
  void VFX_MetalBlades_ImpactBlade(int handle, int bladeIdx, Vector3 impactPos);
  void VFX_MetalBlades_Kill(int handle);
  void VC_MetalBlades_Update(float dt);
  void VC_MetalBlades_Draw3D(Camera3D cam);
  void VC_MetalBlades_DrawShadowPass(void);
  VFX_SlashConfig VFX_Slash_DefaultConfig(VFX_SlashPreset preset);
  const char *VFX_SlashPreset_Name(VFX_SlashPreset preset);
  VFX_SlashConfig *VFX_Slash_GetLiveConfig(void);
  VFX_SlashConfig *VFX_Slash_GetThrustLiveConfig(void);
  void VFX_Slash_ApplyPreset(VFX_SlashConfig *cfg, VFX_SlashPreset preset);
  int VFX_Slash_GetParams(VFX_SlashConfig *cfg, VFX_ParamDef *out, int maxCount);
  int VFX_Slash_Spawn(const VFX_SlashConfig *cfg);
  void VFX_Slash_Kill(int handle);
  void VFX_Slash_DrawImmediate(const VFX_SlashConfig *cfg, float t01, Camera3D cam);
  void VFX_Slash_DrawThrustImmediate(const VFX_SlashConfig *cfg, float t01, Camera3D cam);
  bool VFX_Slash_DrawRibbonImmediate(const VFX_SlashConfig *cfg, const Vector3 *bases, const Vector3 *tips, const float *uCoords, const float *alphas, int sectionCount);
  Texture2D VFX_Slash_GetMask(void);
  Texture2D VFX_Slash_GetHaloMask(void);
  int VFX_Slash_SpawnFromWeapon(VFX_SlashPreset preset, Vector3 worldBase, Vector3 worldTip, Vector3 swingDir, Vector3 planeNormal, float arcDeg, float duration, float scale);
  int VFX_Slash_SpawnThrust(VFX_SlashPreset preset, Vector3 origin, Vector3 dir, float length, float radius, float duration, float scale);
  int VFX_Slash_BeginWeaponRibbon(VFX_SlashPreset preset, float duration, float scale);
  void VFX_Slash_FeedWeaponSample(int handle, Vector3 worldBase, Vector3 worldTip);
  void VFX_Slash_EndWeaponRibbon(int handle);
  int VFX_MetalSlash_Spawn(Vector3 origin, Vector3 dir, Vector3 planeNormal, float radius, float arcDeg, float duration, float scale, bool groundScar);
  int VFX_MetalLance_Spawn(Vector3 pos, Vector3 dir, float scale, float duration);
  void VFX_MetalLance_SetPos(int handle, Vector3 pos, Vector3 dir);
  void VFX_MetalLance_Kill(int handle);
  int VFX_MetalCrescentWave_Spawn(Vector3 origin, Vector3 dir, float rollDeg, float range, float coneDeg, float duration, float scale);
  int VFX_MetalSeverLine_Spawn(Vector3 startPos, Vector3 endPos, float duration, float scale);
  int VFX_SteelGlint_Spawn(Vector3 pos, Vector3 dir, float scale, float duration);
  int VFX_MetalIaidoCoil_Spawn(Vector3 pos, Vector3 dir, float range, float duration);
  void VFX_MetalIaidoCoil_Draw(Vector3 pos, Vector3 dir, float progress, float range, Camera3D cam);
  void VC_MetalSlash_Update(float dt);
  void VC_MetalSlash_Draw3D(Camera3D cam);
  int VFX_MetalResonanceArray_Spawn(Vector3 casterPos, Vector3 targetPos, float radius, float telegraphSecs, float eruptSecs);
  void VFX_MetalResonanceArray_Kill(int handle);
  void VC_MetalResonanceArray_Update(float dt);
  void VC_MetalResonanceArray_Draw3D(Camera3D cam);
  int VFX_MetalParryGuard_Spawn(Vector3 pos, float radius, float duration);
  void VFX_MetalParryGuard_SetTransform(int handle, Vector3 pos, Vector3 forward);
  void VFX_MetalParryGuard_TriggerDeflect(int handle, Vector3 deflectPos);
  void VFX_MetalParryGuard_Stop(int handle);
  void VFX_MetalParryGuard_Kill(int handle);
  void VC_MetalParryGuard_Update(float dt);
  void VC_MetalParryGuard_Draw3D(Camera3D cam);
  int VFX_MetalMagneticZone_Spawn(Vector3 center, float radius, float duration);
  void VFX_MetalMagneticZone_SetPulse(int handle, float pulse01);
  void VFX_MetalMagneticZone_Stop(int handle);
  void VFX_MetalMagneticZone_Kill(int handle);
  void VC_MetalMagneticZone_Update(float dt);
  void VC_MetalMagneticZone_Draw3D(Camera3D cam);
  const char *VFX_TenRingsPreset_Name(VFX_TenRingsPreset preset);
  const char *VFX_TenRingsMode_Name(VFX_TenRingsMode mode);
  VFX_TenRingsConfig VFX_TenRings_DefaultConfig(VFX_TenRingsMode mode, VFX_TenRingsPreset preset);
  VFX_TenRingsConfig *VFX_TenRings_GetLiveConfig(void);
  int VFX_TenRings_GetParams(VFX_TenRingsConfig *cfg, VFX_ParamDef *out, int maxCount);
  void VFX_ComposeTenRingsEx(Vector3 center, Vector3 forward, float t01, const VFX_TenRingsConfig *cfgIn, Camera3D cam);
  int VFX_TenRings_SpawnEx(Vector3 origin, Vector3 forward, const VFX_TenRingsConfig *cfgIn);
  void VFX_TenRings_SetTransform(int handle, Vector3 origin, Vector3 forward);
  void VFX_TenRings_SetAnchors(int handle, Vector3 rightElbow, Vector3 rightHand, Vector3 leftElbow, Vector3 leftHand);
  void VFX_TenRings_SetProjectile(int handle, int shot, Vector3 pos, bool returning);
  void VFX_TenRings_TriggerBurst(int handle, Vector3 pos, int sparkCount);
  void VFX_TenRings_PulseDeflect(int handle, Vector3 hitPos);
  void VFX_TenRings_SetResonance(int handle, bool enabled);
  void VFX_TenRings_TriggerSurge(int handle);
  void VFX_TenRings_SpawnPulse(Vector3 center, Vector3 normal, VFX_TenRingsPreset preset, float radius, float duration, float intensity, bool inward);
  void VFX_TenRings_Stop(int handle);
  void VFX_TenRings_Kill(int handle);
  const char *VFX_MartialEnvBurstPreset_Name(VFX_MartialEnvPreset preset);
  VFX_MartialEnvBurstConfig VFX_MartialEnvBurst_DefaultConfig(void);
  void VFX_MartialEnvBurst_ApplyPreset(VFX_MartialEnvBurstConfig *cfg, VFX_MartialEnvPreset preset);
  VFX_MartialEnvBurstConfig *VFX_MartialEnvBurst_GetLiveConfig(void);
  int VFX_MartialEnvBurst_GetParams(VFX_MartialEnvBurstConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeMartialEnvBurstEx(Vector3 origin, Vector3 dir, const VFX_MartialEnvBurstConfig *cfg, bool loop);
  int VFX_ComposeMartialEnvBurst(Vector3 origin);
  void VFX_KillMartialEnvBurst(int handle);
  void VFX_ComposeBlackHole(VC_MaterialId matId, Vector3 pos, float radius, float time);
  void VFX_ComposeRibbonBurst(Vector3 pos, VC_MaterialId matId, float scale, float severity01);
  void VFX_ComposeDecal(Vector3 pos, VC_MaterialId matId, float scale, float severity01, float lifetimeScale);
  void VFX_ComposeDecalVariant(Vector3 pos, VC_MaterialId matId, float scale, float severity01, float lifetimeScale, VFX_DecalVariant variant);
  void VFX_ComposeEmberBurst(Vector3 pos, Vector3 normal, VC_MaterialId matId, float scale, float severity01);
  void VFX_ComposeFissureStreak(Vector3 start, Vector3 end, float width, float progress, float time);
  int VFX_ComposeFlowShield(Vector3 pos, VC_MaterialId mat, float radius, float intensity);
  int VFX_ComposeGasMaterialLab(Vector3 pos, VC_MaterialId mat);
  void VFX_ComposeGroundDustRing(Vector3 pos, VC_MaterialId matId, float scale, float severity01);
  void VFX_ComposeGuidedParticle(Vector3 source, Vector3 target);
  void VFX_ComposeIceCrystal(Vector3 basePos, int seed);
  void VFX_ComposeImpactDust(Vector3 pos, VC_MaterialId matId, float scale, float severity01);
  void VFX_ComposeImpactDustVariant(Vector3 pos, VC_MaterialId matId, float scale, float severity01, VFX_ImpactDustVariant variant);
  int VFX_ComposeLightningArc(Vector3 from, Vector3 to, VC_MaterialId material, float width);
  void VFX_ComposeLiquidBench(Vector3 center,float spacing,float t01);
  void VFX_ComposeLiquidImpact(Vector3 pos);
  void VFX_ComposeMistVeil(Vector3 pos, float radius, float duration);
  void VFX_ComposeMistVeilEx(Vector3 pos, VC_MaterialId matId, float radius, float duration);
  void VFX_ComposeParticleUpgradesTest(Vector3 pos);
  int VFX_ComposeRefBands(Vector3 pos, float scale);
  int VFX_ComposeRefParticles(Vector3 pos, float scale);
  int VFX_ComposeShieldShell(Vector3 pos, VC_MaterialId mat, float radius, float intensity);
  int VFX_ComposeSmokeTrail(const Matrix *followTransform, VC_MaterialId mat, float radius, float lifetime, VFX_ColumnKind kind, bool funnel);
  void VFX_ComposeStonePillar(Vector3 basePos, float progress);
  void VFX_ComposeSurfaceParticleRing(Vector3 pos, VC_MaterialId matId, float scale, float severity01, VFX_SurfaceParticleRingVariant variant);
  void VFX_ComposeWaterStream(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float radius, float progress, float time);
  void VFX_ComposeWaterStreamOnPath(const Vector3 *pathPoints, int pathCount, float radius, float progress, float segmentLengthRatio, float time);
  void VFX_ComposeWoodVineCluster(Vector3 center, float radius, float height, float growth, float wither, float sapPhase, int vineCount, unsigned int seed);
  void VFX_DrawIceCrystalBurst(Vector3 center, int crystalCount, int seed, float growProgress);
  void VFX_DrawWaterStreamOnPath(const Vector3 *pathPoints, int pathCount, float radius, float progress, float segmentLengthRatio, float time, float phaseOffset);
  void VFX_FlowShield_SetIntensity(int handle, float intensity01);
  void VFX_FlowShield_SetTransform(int handle, Vector3 pos);
  int VFX_FlowShield_Spawn(Vector3 pos, VC_MaterialId mat, float radius, float intensity);
  void VFX_FlowShield_Stop(int handle);
  void VFX_KillFlowShield(int handle);
  void VFX_KillGasMaterialLab(int handle);
  void VFX_KillRefBands(int id);
  void VFX_KillRefParticles(int id);
  void VFX_LiquidOrb_Spawn(Vector3 start, Vector3 target, LiquidMotionProfile profile);
  void VFX_SmokeTrail_Stop(int handle);
  void VFX_Compose_SubmitScreenSpaceVFX(void);
  void VFX_ComposeDeflectFlash(Vector3 pos, Vector3 normal, VC_MaterialId mat, float scale);
  void VFX_ComposeClashBurst(Vector3 pos, int elemA, int elemB, int outcome);
  void VFX_ComposeCleanseBurst(Vector3 pos, VC_MaterialId mat, float radius);
  void VFX_ComposeMeditateAura(Vector3 pos, float progress01, float time);
  void VFX_DrawAgentStatusVisual(const VFX_AgentStatusVisual *v, Camera3D cam);
  const char *VFX_MartialShockConePreset_Name(VFX_MartialShockConePreset preset);
  VFX_MartialShockConeConfig VFX_MartialShockCone_DefaultConfig(void);
  void VFX_MartialShockCone_ApplyPreset(VFX_MartialShockConeConfig *cfg, VFX_MartialShockConePreset preset);
  VFX_MartialShockConeConfig *VFX_MartialShockCone_GetLiveConfig(void);
  int VFX_MartialShockCone_GetParams(VFX_MartialShockConeConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeMartialShockConeEx(Vector3 origin, Vector3 dir, float t01, const VFX_MartialShockConeConfig *cfg, unsigned int seed);
  void VFX_ComposeMartialShockCone(Vector3 origin, Vector3 dir, VC_MaterialId mat, float length, float maxRadius, float t01);
  int VFX_MartialShockCone_SpawnEx(Vector3 origin, Vector3 dir, const VFX_MartialShockConeConfig *cfg, float duration);
  int VFX_MartialShockCone_Spawn(Vector3 origin, Vector3 dir, VC_MaterialId mat, float length, float maxRadius, float duration);
  int VFX_MartialShockCone_SpawnCruise(Vector3 origin, Vector3 dir, const VFX_MartialShockConeConfig *cfg, float duration);
  void VFX_MartialShockCone_SetTransform(int handle, Vector3 origin, Vector3 dir);
  void VFX_MartialShockCone_Stop(int handle);
  VFX_TalismanConfig VFX_Talisman_DefaultConfig(void);
  VFX_TalismanConfig *VFX_Talisman_GetLiveConfig(void);
  int VFX_Talisman_GetParams(VFX_TalismanConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeTalisman(const VFX_TalismanConfig *config);
  void VFX_Talisman_Throw(Vector3 origin, Vector3 aimDir);
  void VFX_Talisman_SpawnBurst(Vector3 center, int count, VFX_TalismanPalette palette, float speed, float lifeSecs);
  void VFX_Talisman_Reset(void);
  void VC_Talisman_DrawShadowPass(void);
  int VFX_DragonQi_GetAsset(void);
  int VFX_ComposeDragonQi(Vector3 origin, VC_MaterialId material);
  void VFX_KillDragonQi(int handle);
  Vector3 VFX_DragonCurve_Evaluate(float s, void *userData);
  MotionFieldHandle VFX_DragonQi_CreateMotionWake(float radiusM, float emissionDurationSec, float tailLifetimeSec, float swirlMps);
  void VFX_DragonQi_UpdateMotionWake(MotionFieldHandle handle, Vector3 headPos, Vector3 headVel);
  void VFX_DragonQi_EndMotionWake(MotionFieldHandle *handle, bool immediate);
  void VFX_DragonQi_EmitWakeSparks(Vector3 pos, Vector3 velDir, float scale, int count);
  void VFX_ComposeDragonSlam(Vector3 impactPos, float scale, bool withGroundCrack);
  void VFX_ComposePalmPrint(Vector3 pos, Vector3 normal, float radius, float duration);
  const char *VFX_InkSpreadVariant_Name(VFX_InkSpreadVariant v);
  VFX_InkSpreadConfig VFX_InkSpread_DefaultConfig(void);
  VFX_InkSpreadConfig *VFX_InkSpread_GetLiveConfig(void);
  int VFX_InkSpread_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeInkSpreadNormalEx(Vector3 center, Vector3 normal, float t01, const VFX_InkSpreadConfig *cfg);
  void VFX_ComposeInkSpreadEx(Vector3 center, float t01, const VFX_InkSpreadConfig *cfg);
  void VFX_ComposeInkSpread(Vector3 center, float radius, float t01, VFX_InkSpreadVariant variant);
  int VFX_InkSpread_SpawnNormalEx(Vector3 center, Vector3 normal, const VFX_InkSpreadConfig *cfg, float duration);
  int VFX_InkSpread_SpawnEx(Vector3 center, const VFX_InkSpreadConfig *cfg, float duration);
  int VFX_InkSpread_Spawn(Vector3 center, float radius, float duration, VFX_InkSpreadVariant variant);
  void VFX_InkSpread_Kill(int handle);
  const char *VFX_QiStrandsVariant_Name(VFX_QiStrandsVariant v);
  VFX_QiStrandsConfig VFX_QiStrands_DefaultConfig(void);
  VFX_QiStrandsConfig *VFX_QiStrands_GetLiveConfig(void);
  int VFX_QiStrands_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeQiStrandsEx(Vector3 center, float t01, const VFX_QiStrandsConfig *cfg);
  void VFX_ComposeQiStrands(Vector3 center, float radius, int strandCount, float t01, VFX_QiStrandsVariant variant);
  int VFX_QiStrands_SpawnEx(Vector3 center, const VFX_QiStrandsConfig *cfg, float duration);
  int VFX_QiStrands_Spawn(Vector3 center, float radius, float duration, VFX_QiStrandsVariant variant);
  void VFX_QiStrands_Kill(int handle);
  const char *VFX_StrikeBeamVariant_Name(VFX_StrikeBeamVariant v);
  VFX_StrikeBeamConfig VFX_StrikeBeam_DefaultConfig(void);
  VFX_StrikeBeamConfig *VFX_StrikeBeam_GetLiveConfig(void);
  int VFX_StrikeBeam_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeStrikeBeamEx(Vector3 groundPos, float t01, const VFX_StrikeBeamConfig *cfg);
  void VFX_ComposeStrikeBeam(Vector3 groundPos, float height, float width, float t01, VFX_StrikeBeamVariant variant);
  int VFX_StrikeBeam_SpawnEx(Vector3 groundPos, const VFX_StrikeBeamConfig *cfg, float duration);
  int VFX_StrikeBeam_Spawn(Vector3 groundPos, float height, float width, float duration, VFX_StrikeBeamVariant variant);
  void VFX_StrikeBeam_Kill(int handle);
  const char *VFX_TaijiMotesVariant_Name(VFX_TaijiMotesVariant v);
  VFX_TaijiMotesConfig VFX_TaijiMotes_DefaultConfig(void);
  VFX_TaijiMotesConfig *VFX_TaijiMotes_GetLiveConfig(void);
  int VFX_TaijiMotes_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_TaijiMotes_Trigger(Vector3 center, const VFX_TaijiMotesConfig *cfg);
  void VFX_ComposeTaijiMotesEx(Vector3 center, float t01, const VFX_TaijiMotesConfig *cfg);
  void VFX_ComposeTaijiMotes(Vector3 center, float radius, float t01, VFX_TaijiMotesVariant variant);
  int VFX_TaijiMotes_SpawnEx(Vector3 center, const VFX_TaijiMotesConfig *cfg, float duration);
  int VFX_TaijiMotes_Spawn(Vector3 center, float radius, float duration, VFX_TaijiMotesVariant variant);
  void VFX_TaijiMotes_Kill(int handle);
  const char *VFX_PalmSealMode_Name(VFX_PalmSealMode mode);
  VFX_PalmSealConfig VFX_PalmSeal_DefaultConfig(void);
  VFX_PalmSealConfig *VFX_PalmSeal_GetLiveConfig(void);
  int VFX_PalmSeal_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposePalmSealEx(Vector3 pos, Vector3 forwardOrNormal, float t01, const VFX_PalmSealConfig *cfg);
  void VFX_ComposePalmSeal(Vector3 pos, Vector3 forwardOrNormal, VC_MaterialId mat, float radius, float t01);
  int VFX_PalmSeal_SpawnEx(Vector3 pos, Vector3 forwardOrNormal, const VFX_PalmSealConfig *cfg, float duration);
  void VFX_PalmSeal_Kill(int handle);
  const char *VFX_VenomMiasmaMode_Name(VFX_VenomMiasmaMode mode);
  VFX_VenomMiasmaConfig VFX_VenomMiasma_DefaultConfig(void);
  VFX_VenomMiasmaConfig *VFX_VenomMiasma_GetLiveConfig(void);
  int VFX_VenomMiasma_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeVenomMiasmaEx(Vector3 center, float t01, const VFX_VenomMiasmaConfig *cfg);
  void VFX_ComposeVenomMiasma(Vector3 center, float radius, float t01, VFX_VenomMiasmaMode mode);
  int VFX_VenomMiasma_SpawnEx(Vector3 center, const VFX_VenomMiasmaConfig *cfg, float duration);
  void VFX_VenomMiasma_SetPulse(int handle, float pulse01);
  void VFX_VenomMiasma_Kill(int handle);
  VFX_VenomSporeConfig VFX_VenomSpore_DefaultConfig(void);
  VFX_VenomSporeConfig *VFX_VenomSpore_GetLiveConfig(void);
  int VFX_VenomSpore_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeVenomSporeCloudEx(Vector3 origin, Vector3 dir, float t01, const VFX_VenomSporeConfig *cfg);
  void VFX_ComposeVenomSporeCloud(Vector3 origin, Vector3 dir, float radius, float t01);
  int VFX_VenomSporeCloud_SpawnEx(Vector3 origin, Vector3 dir, const VFX_VenomSporeConfig *cfg, float duration);
  void VFX_VenomSporeCloud_Kill(int handle);
  VFX_VenomSkullConfig VFX_VenomSkull_DefaultConfig(void);
  VFX_VenomSkullConfig *VFX_VenomSkull_GetLiveConfig(void);
  int VFX_VenomSkull_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeVenomSkullEx(Vector3 origin, Vector3 dir, float t01, const VFX_VenomSkullConfig *cfg);
  void VFX_ComposeVenomSkull(Vector3 origin, Vector3 dir, float radius, float t01);
  int VFX_VenomSkull_SpawnEx(Vector3 origin, Vector3 dir, const VFX_VenomSkullConfig *cfg, float duration);
  void VFX_VenomSkull_Kill(int handle);
  VFX_VenomBubblesConfig VFX_VenomBubbles_DefaultConfig(void);
  VFX_VenomBubblesConfig *VFX_VenomBubbles_GetLiveConfig(void);
  int VFX_VenomBubbles_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeVenomBubblesEx(Vector3 origin, Vector3 dir, float t01, const VFX_VenomBubblesConfig *cfg);
  void VFX_ComposeVenomBubbles(Vector3 origin, Vector3 dir, float radius, float t01);
  int VFX_VenomBubbles_SpawnEx(Vector3 origin, Vector3 dir, const VFX_VenomBubblesConfig *cfg, float duration);
  void VFX_VenomBubbles_Kill(int handle);
  VFX_PollenConfig VFX_PollenBurst_DefaultConfig(void);
  VFX_PollenConfig *VFX_PollenBurst_GetLiveConfig(void);
  int VFX_PollenBurst_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposePollenBurstEx(Vector3 origin, Vector3 dir, float t01, const VFX_PollenConfig *cfg);
  void VFX_ComposePollenBurst(Vector3 origin, Vector3 dir, VFX_PollenVariant variant, float radius, float t01);
  int VFX_PollenBurst_SpawnEx(Vector3 origin, Vector3 dir, const VFX_PollenConfig *cfg, float duration);
  void VFX_PollenBurst_Kill(int handle);
  VFX_MeteorDiveConeConfig VFX_MeteorDiveCone_DefaultConfig(void);
  VFX_MeteorDiveConeConfig *VFX_MeteorDiveCone_GetLiveConfig(void);
  int VFX_MeteorDiveCone_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeMeteorDiveConeEx(Vector3 tipPos, Vector3 diveDir, float t01, const VFX_MeteorDiveConeConfig *cfg);
  void VFX_ComposeMeteorDiveCone(Vector3 tipPos, Vector3 diveDir, float radius, float t01);
  int VFX_MeteorDiveCone_SpawnEx(Vector3 tipPos, Vector3 diveDir, const VFX_MeteorDiveConeConfig *cfg, float duration);
  void VFX_MeteorDiveCone_UpdateTransform(int handle, Vector3 tipPos, Vector3 diveDir);
  void VFX_MeteorDiveCone_Pulse(int handle, float boost01);
  void VFX_MeteorDiveCone_Stop(int handle);
  void VFX_MeteorDiveCone_Kill(int handle);
  VFX_FireRingBladeConfig VFX_FireRingBlade_DefaultConfig(void);
  VFX_FireRingBladeConfig *VFX_FireRingBlade_GetLiveConfig(void);
  int VFX_FireRingBlade_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeFireRingBladeEx(Vector3 pos, Vector3 forward, float t01, const VFX_FireRingBladeConfig *cfg);
  void VFX_ComposeFireRingBlade(Vector3 pos, Vector3 forward, float radius, float t01);
  int VFX_FireRingBlade_SpawnEx(Vector3 pos, Vector3 forward, const VFX_FireRingBladeConfig *cfg, float duration);
  void VFX_FireRingBlade_Kill(int handle);
  VFX_SolarOrbitFlaresConfig VFX_SolarOrbitFlares_DefaultConfig(void);
  VFX_SolarOrbitFlaresConfig *VFX_SolarOrbitFlares_GetLiveConfig(void);
  int VFX_SolarOrbitFlares_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
  void VFX_ComposeSolarOrbitFlaresEx(Vector3 center, float t01, const VFX_SolarOrbitFlaresConfig *cfg);
  void VFX_ComposeSolarOrbitFlares(Vector3 center, float radius, float t01);
  int VFX_SolarOrbitFlares_SpawnEx(Vector3 center, const VFX_SolarOrbitFlaresConfig *cfg, float duration);
  void VFX_SolarOrbitFlares_SetCenter(int handle, Vector3 center);
  void VFX_SolarOrbitFlares_TriggerIntercept(int handle, Vector3 hitPos);
  void VFX_SolarOrbitFlares_Stop(int handle);
  void VFX_SolarOrbitFlares_Kill(int handle);
  const char *VFX_VolumetricEnergyPalette_Name(VFX_VolumetricEnergyPalette palette);
  VFX_VolumetricEnergyPalette VFX_VolumetricEnergyPalette_FromMaterial(VC_MaterialId mat);
  VFX_VolumetricQiChargeConfig VFX_VolumetricQiCharge_DefaultConfig(void);
  VFX_VolumetricQiChargeConfig *VFX_VolumetricQiCharge_GetLiveConfig(void);
  int VFX_VolumetricQiCharge_GetParams(VFX_VolumetricQiChargeConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeVolumetricQiCharge(const VFX_VolumetricQiChargeConfig *config);
  int VFX_ComposeVolumetricQiChargeSimple(Vector3 center, VC_MaterialId mat, float scale, float duration);
  void VFX_KillVolumetricQiCharge(int handle);
  void VFX_VolumetricQiCharge_KillAll(void);
  int VC_VolumetricQiCharge_GetActiveCount(void);
  void VC_VolumetricQiCharge_Update(float dt);
  void VC_VolumetricQiCharge_Draw3D(Camera3D cam);
  void VC_VolumetricQiCharge_DrawRefraction(Camera3D cam);
  VFX_VolumetricEnergyBurstConfig VFX_VolumetricEnergyBurst_DefaultConfig(void);
  VFX_VolumetricEnergyBurstConfig *VFX_VolumetricEnergyBurst_GetLiveConfig(void);
  int VFX_VolumetricEnergyBurst_GetParams(VFX_VolumetricEnergyBurstConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeVolumetricEnergyBurst(const VFX_VolumetricEnergyBurstConfig *config);
  int VFX_ComposeVolumetricEnergyBurstSimple(Vector3 center, VC_MaterialId mat, float scale, float duration);
  void VFX_KillVolumetricEnergyBurst(int handle);
  void VFX_VolumetricEnergyBurst_KillAll(void);
  int VC_VolumetricEnergyBurst_GetActiveCount(void);
  void VC_VolumetricEnergyBurst_Update(float dt);
  void VC_VolumetricEnergyBurst_Draw3D(Camera3D cam);
  void VC_VolumetricEnergyBurst_Prepare(Camera3D cam);
  bool VC_VolumetricEnergyBurst_HasPrepared(void);
  void VC_VolumetricEnergyBurst_DrawRefraction(Camera3D cam);
  void VC_VolumetricEnergyBurst_Unload(void);
  const char *VFX_RaymarchShockwaveShape_Name(VFX_RaymarchShockwaveShape shape);
  VFX_RaymarchShockwaveConfig VFX_RaymarchShockwave_DefaultConfig(void);
  VFX_RaymarchShockwaveConfig *VFX_RaymarchShockwave_GetLiveConfig(void);
  int VFX_RaymarchShockwave_GetParams(VFX_RaymarchShockwaveConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeRaymarchShockwave(const VFX_RaymarchShockwaveConfig *config);
  int VFX_ComposeRaymarchShockwaveSimple(Vector3 center, VC_MaterialId mat, VFX_RaymarchShockwaveShape shape, float scale, float duration);
  void VFX_KillRaymarchShockwave(int handle);
  void VFX_RaymarchShockwave_KillAll(void);
  int VC_RaymarchShockwave_GetActiveCount(void);
  void VC_RaymarchShockwave_Update(float dt);
  void VC_RaymarchShockwave_Draw3D(Camera3D cam);
  void VC_RaymarchShockwave_Prepare(Camera3D cam);
  bool VC_RaymarchShockwave_HasPrepared(void);
  void VC_RaymarchShockwave_DrawRefraction(Camera3D cam);
  void VC_RaymarchShockwave_Unload(void);
  const char *VFX_VolumetricQiTransferStyle_Name(VFX_VolumetricQiTransferStyle style);
  const char *VFX_VolumetricQiTransferPalette_Name(VFX_VolumetricQiTransferPalette palette);
  VFX_VolumetricQiTransferPalette VFX_VolumetricQiTransferPalette_FromMaterial(VC_MaterialId mat);
  VFX_VolumetricQiTransferConfig VFX_VolumetricQiTransfer_DefaultConfig(void);
  VFX_VolumetricQiTransferConfig *VFX_VolumetricQiTransfer_GetLiveConfig(void);
  int VFX_VolumetricQiTransfer_GetParams(VFX_VolumetricQiTransferConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeVolumetricQiTransfer(const VFX_VolumetricQiTransferConfig *config);
  int VFX_ComposeVolumetricQiTransferSimple(Vector3 startPos, Vector3 endPos, VC_MaterialId mat, VFX_VolumetricQiTransferStyle style, float radius, float duration);
  bool VFX_VolumetricQiTransfer_SetEndpoints(int handle, Vector3 startPos, Vector3 endPos);
  bool VFX_VolumetricQiTransfer_SetIntensity(int handle, float intensity01);
  void VFX_VolumetricQiTransfer_ReplayFront(int handle);
  void VFX_VolumetricQiTransfer_Stop(int handle);
  bool VFX_VolumetricQiTransfer_IsActive(int handle);
  void VFX_KillVolumetricQiTransfer(int handle);
  void VFX_VolumetricQiTransfer_KillAll(void);
  int VC_VolumetricQiTransfer_GetActiveCount(void);
  void VC_VolumetricQiTransfer_Update(float dt);
  void VC_VolumetricQiTransfer_Draw3D(Camera3D cam);
  void VC_VolumetricQiTransfer_Prepare(Camera3D cam);
  bool VC_VolumetricQiTransfer_HasPrepared(void);
  void VC_VolumetricQiTransfer_DrawRefraction(Camera3D cam);
  void VC_VolumetricQiTransfer_Unload(void);
  const char *VFX_ArcaneNodeMode_Name(VFX_ArcaneNodeMode mode);
  const char *VFX_ArcaneNodeOrientation_Name(VFX_ArcaneNodeOrientation orient);
  VFX_ArcaneNodeConfig VFX_ArcaneNode_DefaultConfig(void);
  VFX_ArcaneNodeConfig *VFX_ArcaneNode_GetLiveConfig(void);
  int VFX_ArcaneNode_GetParams(VFX_ArcaneNodeConfig *cfg, VFX_ParamDef *outParams, int maxParams);
  int VFX_ComposeArcaneNode(const VFX_ArcaneNodeConfig *config);
  int VFX_ComposeArcaneNodeSimple(Vector3 position, VC_MaterialId mat, VFX_ArcaneNodeMode mode, float radius, float duration);
  bool VFX_ArcaneNode_SetPosition(int handle, Vector3 position);
  bool VFX_ArcaneNode_SetNormal(int handle, Vector3 normal);
  bool VFX_ArcaneNode_SetIntensity(int handle, float intensity01);
  void VFX_ArcaneNode_TriggerPulse(int handle);
  void VFX_ArcaneNode_Stop(int handle);
  bool VFX_ArcaneNode_IsActive(int handle);
  void VFX_KillArcaneNode(int handle);
  void VFX_ArcaneNode_KillAll(void);
  int VC_ArcaneNode_GetActiveCount(void);
  void VC_ArcaneNode_Update(float dt);
  void VC_ArcaneNode_Draw3D(Camera3D cam);
  void VC_ArcaneNode_Prepare(Camera3D cam);
  bool VC_ArcaneNode_HasPrepared(void);
  void VC_ArcaneNode_DrawRefraction(Camera3D cam);
  void VC_ArcaneNode_Unload(void);
```
**Enums:** VFX_SmokeStyle { VFX_SMOKE_STYLE_ROIL,VFX_SMOKE_STYLE_PUFF_DARK,VFX_SMOKE_STYLE_PUFF_LIGHT,VFX_SMOKE_STYLE_WISPY,VFX_SMOKE_STYLE_ENERGY_WISP,VFX_SMOKE_STYLE_COUNT,VFX_SMOKE_STYLE_DEFAULT };VFX_FlameStyle { VFX_FLAME_STYLE_NIAGARA_ROIL,VFX_FLAME_STYLE_VOLUME,VFX_FLAME_STYLE_COLUMN,VFX_FLAME_STYLE_PUFF,VFX_FLAME_STYLE_FIREBALL,VFX_FLAME_STYLE_FIRE_TONGUE_01,VFX_FLAME_STYLE_COUNT,VFX_FLAME_STYLE_DEFAULT } VFX_FirePreset { VFX_FIRE_PRESET_CUSTOM,VFX_FIRE_PRESET_TORCH,VFX_FIRE_PRESET_CAMPFIRE,VFX_FIRE_PRESET_FIRE_TORNADO,VFX_FIRE_PRESET_FLAMETHROWER,VFX_FIRE_PRESET_FIREBALL,VFX_FIRE_PRESET_FIRE_WALL,VFX_FIRE_PRESET_GROUND_FIRE,VFX_FIRE_PRESET_COUNT };VFX_FireMode { VFX_FIRE_MODE_SHADER_TONGUE,VFX_FIRE_MODE_SHADER_PUFF,VFX_FIRE_MODE_FLIPBOOK_TONGUE,VFX_FIRE_MODE_FLIPBOOK_PUFF,VFX_FIRE_MODE_COUNT } VFX_FireEmitterShape { VFX_FIRE_EMITTER_POINT,VFX_FIRE_EMITTER_CIRCLE,VFX_FIRE_EMITTER_SPHERE,VFX_FIRE_EMITTER_LINE,VFX_FIRE_EMITTER_RING,VFX_FIRE_EMITTER_HEMISPHERE,VFX_FIRE_EMITTER_COUNT };VFX_FireEmissionMode { VFX_FIRE_EMIT_STEADY,VFX_FIRE_EMIT_PULSING,VFX_FIRE_EMIT_BURST,VFX_FIRE_EMIT_SPRAY,VFX_FIRE_EMIT_COUNT } VFX_FireMotionType { VFX_FIRE_MOTION_AIRFLOW,VFX_FIRE_MOTION_VORTEX,VFX_FIRE_MOTION_BLAST,VFX_FIRE_MOTION_JET,VFX_FIRE_MOTION_INWARD,VFX_FIRE_MOTION_COUNT };VFX_FireAttachment { VFX_FIRE_ATTACH_ANCHORED,VFX_FIRE_ATTACH_FREE,VFX_FIRE_ATTACH_SURFACE_CLING,VFX_FIRE_ATTACH_COUNT } VFX_GuidedEarthPreset { VFX_EARTH_PRESET_CUSTOM,VFX_EARTH_PRESET_BOULDER_LOB,VFX_EARTH_PRESET_ROCK_BARRAGE,VFX_EARTH_PRESET_METEOR_CRUSH,VFX_EARTH_PRESET_MUD_SLUG,VFX_EARTH_PRESET_JADE_SHARDS,VFX_EARTH_PRESET_SAND_SWARM,VFX_EARTH_PRESET_COUNT };VFX_EarthRockStyle { VFX_EARTH_STYLE_BOULDER,VFX_EARTH_STYLE_JAGGED_SLATE,VFX_EARTH_STYLE_MUD_CHUNK,VFX_EARTH_STYLE_GRAVEL_SWARM,VFX_EARTH_STYLE_JADE_CRYSTAL,VFX_EARTH_STYLE_MAGMA_ROCK,VFX_EARTH_STYLE_COUNT } VFX_EarthSpawnMode { VFX_EARTH_SPAWN_GROUND_EMERGE,VFX_EARTH_SPAWN_SURROUND_RING,VFX_EARTH_SPAWN_ORBITAL_CONVERGE,VFX_EARTH_SPAWN_LEVITATE_RISE,VFX_EARTH_SPAWN_INSTANT_LAUNCH,VFX_EARTH_SPAWN_COUNT };VFX_EarthTrajectoryMode { VFX_EARTH_TRAJ_PARABOLIC_ARC,VFX_EARTH_TRAJ_GUIDED_HOMING,VFX_EARTH_TRAJ_SPIRAL_BARREL,VFX_EARTH_TRAJ_HIGH_CATAPULT,VFX_EARTH_TRAJ_COUNT } VFX_EarthImpactMode { VFX_EARTH_IMPACT_SHATTER,VFX_EARTH_IMPACT_CRATER_CRACK,VFX_EARTH_IMPACT_QUAKE_SHOCKWAVE,VFX_EARTH_IMPACT_PIERCE_EMBED,VFX_EARTH_IMPACT_COUNT };VFX_SeismicWavePreset { VFX_SEISMIC_PRESET_CUSTOM,VFX_SEISMIC_PRESET_ROLLING_SWELL,VFX_SEISMIC_PRESET_JAGGED_FRACTURE,VFX_SEISMIC_PRESET_TECTONIC_PULSE,VFX_SEISMIC_PRESET_RAPID_TREMOR,VFX_SEISMIC_PRESET_JADE_CHASM,VFX_SEISMIC_PRESET_MAGMA_FISSURE,VFX_SEISMIC_PRESET_COUNT } VFX_SeismicWaveStyle { VFX_SEISMIC_STYLE_ROLLING_EARTH,VFX_SEISMIC_STYLE_FRACTURED_SLABS,VFX_SEISMIC_STYLE_JAGGED_SPIKES,VFX_SEISMIC_STYLE_JADE_CRYSTAL,VFX_SEISMIC_STYLE_MAGMA_BASALT,VFX_SEISMIC_STYLE_COUNT };VFX_StoneArmorMode { VFX_STONE_ARMOR_FULL_BODY,VFX_STONE_ARMOR_SHOULDER_RAM } VFX_GranularPreset { VFX_GRANULAR_PRESET_SAND_GEYSER,VFX_GRANULAR_PRESET_DUNE_AVALANCHE,VFX_GRANULAR_PRESET_QUICKSAND_VORTEX,VFX_GRANULAR_PRESET_SAND_BLAST_JET,VFX_GRANULAR_PRESET_BOULDER_CRUSH_TALUS,VFX_GRANULAR_PRESET_HOURGLASS_PILLAR,VFX_GRANULAR_PRESET_WUXIA_LEAF_PALM_STRIKE,VFX_GRANULAR_PRESET_BLOSSOM_QI_TEMPEST,VFX_GRANULAR_PRESET_FROST_SHARD_BLIZZARD,VFX_GRANULAR_PRESET_EARTH_SHATTER_WAVE,VFX_GRANULAR_PRESET_DESERT_SAND_TEMPEST,VFX_GRANULAR_PRESET_AUTUMN_GALE_WHIRLWIND,VFX_GRANULAR_PRESET_CRYSTAL_METAL_STORM,VFX_GRANULAR_PRESET_FROST_SNOW_FREE_DRIFT,VFX_GRANULAR_PRESET_COUNT };VFX_GranularMotion { VFX_GRANULAR_MOTION_PRESET,VFX_GRANULAR_ERUPTION,VFX_GRANULAR_SURGE,VFX_GRANULAR_VORTEX,VFX_GRANULAR_JET,VFX_GRANULAR_COLLAPSE,VFX_GRANULAR_PILLAR,VFX_GRANULAR_SWEEP,VFX_GRANULAR_CYCLONE,VFX_GRANULAR_MOTION_COUNT } VFX_GuidedLiquidPreset { VFX_LIQUID_PRESET_CUSTOM,VFX_LIQUID_PRESET_WATER_ORB,VFX_LIQUID_PRESET_TORRENT_JET,VFX_LIQUID_PRESET_VORTEX_DRAGON,VFX_LIQUID_PRESET_ORBITAL_DELUGE,VFX_LIQUID_PRESET_SPRING_GUSH,VFX_LIQUID_PRESET_WHIP_LASH,VFX_LIQUID_PRESET_LOTUS_BURST,VFX_LIQUID_PRESET_COUNT };VFX_LiquidSpawnMode { VFX_LIQUID_SPAWN_BURST,VFX_LIQUID_SPAWN_STREAM,VFX_LIQUID_SPAWN_SURROUND_RING,VFX_LIQUID_SPAWN_ORBITAL_CONVERGE,VFX_LIQUID_SPAWN_GROUND_GUSH,VFX_LIQUID_SPAWN_CONE_SPRAY,VFX_LIQUID_SPAWN_COUNT } VFX_LiquidEmissionShape { VFX_LIQUID_SHAPE_SPHERE,VFX_LIQUID_SHAPE_RING,VFX_LIQUID_SHAPE_CYLINDER,VFX_LIQUID_SHAPE_HELIX,VFX_LIQUID_SHAPE_DISC,VFX_LIQUID_SHAPE_COUNT };VFX_LiquidTrajectoryMode { VFX_LIQUID_TRAJ_PARABOLIC_ARC,VFX_LIQUID_TRAJ_GUIDED_HOMING,VFX_LIQUID_TRAJ_SPIRAL_CORKSCREW,VFX_LIQUID_TRAJ_HIGH_CATAPULT,VFX_LIQUID_TRAJ_JET_STREAM,VFX_LIQUID_TRAJ_SERPENTINE_WAVE,VFX_LIQUID_TRAJ_COUNT } VFX_LiquidImpactMode { VFX_LIQUID_IMPACT_SPLASH_CROWN,VFX_LIQUID_IMPACT_EXPANDING_PUDDLE,VFX_LIQUID_IMPACT_VORTEX_MAELSTROM,VFX_LIQUID_IMPACT_EXPLOSIVE_BURST,VFX_LIQUID_IMPACT_DELUGE_CASCADE,VFX_LIQUID_IMPACT_PIERCING_DRILL,VFX_LIQUID_IMPACT_COUNT };VFX_LiquidRenderBackend { VFX_LIQUID_BACKEND_METABALL3D,VFX_LIQUID_BACKEND_SSF,VFX_LIQUID_BACKEND_HYBRID,VFX_LIQUID_BACKEND_MESH,VFX_LIQUID_BACKEND_COUNT } VFX_WaterDragonPreset { VFX_WATER_DRAGON_PRESET_THUY_LONG_TRAM,VFX_WATER_DRAGON_PRESET_XUAT_HAI,VFX_WATER_DRAGON_PRESET_DU_LONG,VFX_WATER_DRAGON_PRESET_COUNT };VFX_WaterSplashPreset { VFX_WATER_SPLASH_IMPACT_CROWN,VFX_WATER_SPLASH_ARC_SLASH,VFX_WATER_SPLASH_DIRECTIONAL_SURGE,VFX_WATER_SPLASH_WALL_IMPACT,VFX_WATER_SPLASH_GEYSER,VFX_WATER_SPLASH_PLUNGE,VFX_WATER_SPLASH_PRESET_COUNT } VFX_WaterDropletsPreset { VFX_WATER_DROPLETS_RADIAL_BURST,VFX_WATER_DROPLETS_DIRECTIONAL_SPRAY,VFX_WATER_DROPLETS_SLASH_WHIP,VFX_WATER_DROPLETS_MIST_CASCADE,VFX_WATER_DROPLETS_VORTEX_SWIRL,VFX_WATER_DROPLETS_RAIN_CURTAIN,VFX_WATER_DROPLETS_RICOCHET,VFX_WATER_DROPLETS_PRESET_COUNT };VFX_TsunamiPattern { VFX_TSUNAMI_TIDAL_WAVE,VFX_TSUNAMI_RADIAL_DELUGE,VFX_TSUNAMI_TWIN_TIDAL,VFX_TSUNAMI_ATLA_TAI_CHI_WHIP,VFX_TSUNAMI_ATLA_ORBITAL_CHAKRAM,VFX_TSUNAMI_ATLA_WATER_SPOUT,VFX_TSUNAMI_ATLA_OCTOPUS_FORM,VFX_TSUNAMI_ATLA_CURLING_WAVE,VFX_TSUNAMI_ATLA_TRIPLE_DISCS,VFX_TSUNAMI_ATLA_TWIN_WHIPS,VFX_TSUNAMI_ATLA_AVATAR_STATE,VFX_TSUNAMI_ATLA_GLACIAL_SURGE,VFX_TSUNAMI_ATLA_FROZEN_OCTOPUS,VFX_TSUNAMI_PATTERN_COUNT } VFX_TsunamiPreset { VFX_TSUNAMI_PRESET_CUSTOM,VFX_TSUNAMI_PRESET_TIDAL_SURGE,VFX_TSUNAMI_PRESET_TWIN_PINCER,VFX_TSUNAMI_PRESET_RADIAL_FLOOD,VFX_TSUNAMI_PRESET_SWIFT_FLASH,VFX_TSUNAMI_PRESET_ABYSSAL_WALL,VFX_TSUNAMI_PRESET_TAI_CHI_WHIP,VFX_TSUNAMI_PRESET_ORBITAL_CHAKRAM,VFX_TSUNAMI_PRESET_WATER_SPOUT,VFX_TSUNAMI_PRESET_OCTOPUS_FORM,VFX_TSUNAMI_PRESET_CURLING_WAVE,VFX_TSUNAMI_PRESET_TRIPLE_DISCS,VFX_TSUNAMI_PRESET_TWIN_WHIPS,VFX_TSUNAMI_PRESET_AVATAR_STATE,VFX_TSUNAMI_PRESET_GLACIAL_SURGE,VFX_TSUNAMI_PRESET_FROZEN_OCTOPUS,VFX_TSUNAMI_PRESET_COUNT };VFX_MistVeilPreset { VFX_MIST_PRESET_RIVER_SHROUD,VFX_MIST_PRESET_STEAM_GEYSER,VFX_MIST_PRESET_FROST_BREATH,VFX_MIST_PRESET_CRYO_AURA,VFX_MIST_PRESET_BLIZZARD_VORTEX,VFX_MIST_PRESET_PHASE_STEAM_BURST,VFX_MIST_PRESET_VENOM_SHROUD,VFX_MIST_PRESET_COUNT } VFX_CrystalStyle { VFX_CRYSTAL_STYLE_ICE,VFX_CRYSTAL_STYLE_JADE,VFX_CRYSTAL_STYLE_RUBY,VFX_CRYSTAL_STYLE_AMETHYST,VFX_CRYSTAL_STYLE_GOLD,VFX_CRYSTAL_STYLE_STEEL,VFX_CRYSTAL_STYLE_OBSIDIAN,VFX_CRYSTAL_STYLE_COUNT };VFX_IceCrystalPreset { VFX_ICE_PRESET_GLACIAL_SPIRE,VFX_ICE_PRESET_FROST_SPIKE_WAVE,VFX_ICE_PRESET_ICE_PRISON_RING,VFX_ICE_PRESET_ICE_LANCE_VOLLEY,VFX_ICE_PRESET_LOTUS_FROST_NOVA,VFX_ICE_PRESET_GLACIAL_WALL,VFX_ICE_PRESET_SNOW_AVALANCHE,VFX_ICE_PRESET_COUNT } VFX_FrostEchoStyle { VFX_FROST_ECHO_STYLE_ICE_STATUE,VFX_FROST_ECHO_STYLE_SPECTRAL_SWORD };VFX_IceSwordArrayMode { VFX_ICE_SWORD_CANOPY_RAIN,VFX_ICE_SWORD_HALO_VOLLEY,VFX_ICE_SWORD_LOTUS_WHEEL,VFX_ICE_SWORD_ORBIT_GUARD,VFX_ICE_SWORD_SOLO_PLANT } VFX_GasShockwavePreset { VFX_GAS_SHOCKWAVE_PRESET_PRESSURE_FRONT,VFX_GAS_SHOCKWAVE_PRESET_DUST_SURGE,VFX_GAS_SHOCKWAVE_PRESET_THERMAL_BLOOM,VFX_GAS_SHOCKWAVE_PRESET_VORTEX_WAKE,VFX_GAS_SHOCKWAVE_PRESET_DOUBLE_PULSE,VFX_GAS_SHOCKWAVE_PRESET_COUNT };VFX_ShieldPreset { VFX_SHIELD_PRESET_CHANKHI,VFX_SHIELD_PRESET_BAGUA,VFX_SHIELD_PRESET_KIMCHUNG,VFX_SHIELD_PRESET_NGOCTHANH,VFX_SHIELD_PRESET_LOIDINH,VFX_SHIELD_PRESET_XICHVIEM,VFX_SHIELD_PRESET_HUYENBANG,VFX_SHIELD_PRESET_LUULY,VFX_SHIELD_PRESET_PHONGTRAO,VFX_SHIELD_PRESET_VENOM_AEGIS,VFX_SHIELD_PRESET_COUNT } VFX_ShieldGroundMode { VFX_SHIELD_GROUND_HEMI,VFX_SHIELD_GROUND_SUNKEN,VFX_SHIELD_GROUND_DOME30,VFX_SHIELD_GROUND_FULL,VFX_SHIELD_GROUND_COUNT };VFX_RuneCircleVariant { VFX_RUNE_PHAN_THIEN,VFX_RUNE_BAT_QUAI,VFX_RUNE_TRU_TIEN,VFX_RUNE_HUYET_SAT,VFX_RUNE_U_MINH,VFX_RUNE_TINH_TU,VFX_RUNE_VARIANT_COUNT } VFX_RuneCirclePosture { VFX_RUNE_POSTURE_GROUND,VFX_RUNE_POSTURE_PORTAL,VFX_RUNE_POSTURE_COUNT };VFX_ShockwaveShape { VFX_SHOCKWAVE_SHAPE_VOLUMETRIC,VFX_SHOCKWAVE_SHAPE_SPHERE,VFX_SHOCKWAVE_SHAPE_DISC,VFX_SHOCKWAVE_SHAPE_CRESCENT,VFX_SHOCKWAVE_SHAPE_CYLINDER,VFX_SHOCKWAVE_SHAPE_CONE,VFX_SHOCKWAVE_SHAPE_COUNT } VFX_ShockwaveVariant { VFX_SHOCKWAVE_SWORD_QI,VFX_SHOCKWAVE_GOLD,VFX_SHOCKWAVE_BLOOD,VFX_SHOCKWAVE_FROST,VFX_SHOCKWAVE_THUNDER,VFX_SHOCKWAVE_EIGHT_WINDS,VFX_SHOCKWAVE_SOLAR_INFERNO,VFX_SHOCKWAVE_VARIANT_COUNT };VFX_ShockwaveFrontShape { VFX_SHOCK_FRONT_ROUND,VFX_SHOCK_FRONT_OCTAGON,VFX_SHOCK_FRONT_LOTUS8,VFX_SHOCK_FRONT_JAGGED,VFX_SHOCK_FRONT_COUNT } VFX_ShockRingVariant { VFX_SHOCK_RING_IMPACT,VFX_SHOCK_RING_PARRY,VFX_SHOCK_RING_SONIC,VFX_SHOCK_RING_PULSE,VFX_SHOCK_RING_CONCUSSIVE,VFX_SHOCK_RING_VARIANT_COUNT };VFX_OpticalFlareVariant { VFX_OPTICAL_FLARE_CINE_STREAK,VFX_OPTICAL_FLARE_IMPACT_CORE,VFX_OPTICAL_FLARE_TAIJI_FLASH,VFX_OPTICAL_FLARE_FLASH_ORIGINAL,VFX_OPTICAL_FLARE_FLASH_CLASH,VFX_OPTICAL_FLARE_FLASH_HEAVY,VFX_OPTICAL_FLARE_VARIANT_COUNT } VFX_GroundPulsePreset { VFX_GROUND_PULSE_WATER,VFX_GROUND_PULSE_EARTH,VFX_GROUND_PULSE_PRESET_COUNT };VFX_SwordFanPreset { VFX_SWORD_FAN_AZURE_INK,VFX_SWORD_FAN_SILVER_MACH,VFX_SWORD_FAN_SOLAR_BLADE,VFX_SWORD_FAN_PRESET_COUNT } VFX_QiSwordOrbitPreset { VFX_QI_SWORD_ORBIT_DOC_CO,VFX_QI_SWORD_ORBIT_SOLAR,VFX_QI_SWORD_ORBIT_JADE,VFX_QI_SWORD_ORBIT_PRESET_COUNT };VFX_MeshParticleVariant { VFX_MESH_PARTICLE_VARIANT_PLASMA_WISP_STATIC,VFX_MESH_PARTICLE_VARIANT_PLASMA_WISP_RISE,VFX_MESH_PARTICLE_VARIANT_SMOKE_LIGHT_RISE,VFX_MESH_PARTICLE_VARIANT_SMOKE_DARK_RISE,VFX_MESH_PARTICLE_VARIANT_FIRE_ROIL,VFX_MESH_PARTICLE_VARIANT_EMBER_SPARK_LIFT,VFX_MESH_PARTICLE_VARIANT_COUNT } VFX_MeshSurfaceAuraVariant { VFX_MESH_SURFACE_AURA_CYAN,VFX_MESH_SURFACE_AURA_VIOLET,VFX_MESH_SURFACE_AURA_AMBER,VFX_MESH_SURFACE_AURA_EMBER,VFX_MESH_SURFACE_AURA_VARIANT_COUNT };VFX_VolumeTrailPreset { VFX_VOLUME_TRAIL_SMOKE_PLUME,VFX_VOLUME_TRAIL_STEAM_VENT,VFX_VOLUME_TRAIL_FLAME_JET,VFX_VOLUME_TRAIL_SOOT_WAKE,VFX_VOLUME_TRAIL_FROST_WAKE,VFX_VOLUME_TRAIL_ARCANE_WAKE,VFX_VOLUME_TRAIL_INCENSE_THREAD,VFX_VOLUME_TRAIL_CINDER_COLUMN,VFX_VOLUME_TRAIL_JADE_VORTEX,VFX_VOLUME_TRAIL_GROUND_FOG,VFX_VOLUME_TRAIL_EMBER_WAKE,VFX_VOLUME_TRAIL_DUST_SKID,VFX_VOLUME_TRAIL_INK_WAKE,VFX_VOLUME_TRAIL_THUNDER_WAKE,VFX_VOLUME_TRAIL_VENOM_WAKE,VFX_VOLUME_TRAIL_VENOM_COLUMN,VFX_VOLUME_TRAIL_SOLAR_METEOR,VFX_VOLUME_TRAIL_DRAGON_BREATH,VFX_VOLUME_TRAIL_FIRE_TORNADO,VFX_VOLUME_TRAIL_WATER_TORRENT,VFX_VOLUME_TRAIL_SAND_DEVIL,VFX_VOLUME_TRAIL_TAIJI_YIN_YANG,VFX_VOLUME_TRAIL_SWORD_QI_WAKE,VFX_VOLUME_TRAIL_PRESET_COUNT } VFX_VolumeKind { VFX_VOLUME_SMOKE,VFX_VOLUME_FIRE,VFX_VOLUME_STEAM,VFX_VOLUME_ENERGY,VFX_VOLUME_INK,VFX_VOLUME_KIND_COUNT,VOL_ENERGY,VOL_SMOKE,VOL_FIRE };VFX_VolumeProfile { VFX_VOLUME_PROFILE_PLUME,VFX_VOLUME_PROFILE_COMET,VFX_VOLUME_PROFILE_JET,VFX_VOLUME_PROFILE_COLUMN,VFX_VOLUME_PROFILE_COUNT } VFX_ColumnKind { VFX_COLUMN_SMOKE,VFX_COLUMN_FIRE,VFX_COLUMN_STEAM,VFX_COLUMN_ENERGY,VFX_COLUMN_KIND_COUNT };VFX_RibbonBurstVariant { VFX_RIBBON_BURST_OUTWARD,VFX_RIBBON_BURST_CONVERGE,VFX_RIBBON_BURST_VORTEX_CONVERGE,VFX_RIBBON_BURST_VORTEX_OUTWARD,VFX_RIBBON_BURST_FOUNTAIN,VFX_RIBBON_BURST_STATIC,VFX_RIBBON_BURST_VARIANT_COUNT } VFX_DecalVariant { VFX_DECAL_VARIANT_IMPACT,VFX_DECAL_VARIANT_SCORCH,VFX_DECAL_VARIANT_FROST,VFX_DECAL_VARIANT_COUNT };VFX_SurfaceParticleRingVariant { VFX_SURFACE_PARTICLE_RING_VARIANT_DUST,VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_PUFF_DARK,VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_WISP,VFX_SURFACE_PARTICLE_RING_VARIANT_ENERGY_WISP,VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_PUFF_DENSE,VFX_SURFACE_PARTICLE_RING_VARIANT_PLASMA_VORTEX,VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_ROIL,VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_ROIL,VFX_SURFACE_PARTICLE_RING_VARIANT_FIREBALL,VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_TONGUE,VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_VOLUME,VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_DUST,VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_FIRE_PUFF,VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_FIRE_TONGUE,VFX_SURFACE_PARTICLE_RING_VARIANT_SPARK_RING,VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT } VFX_ParticleRingOrientation { VFX_PARTICLE_RING_ORIENT_GROUND,VFX_PARTICLE_RING_ORIENT_AIR_HORIZONTAL,VFX_PARTICLE_RING_ORIENT_VERTICAL,VFX_PARTICLE_RING_ORIENT_TILTED_45,VFX_PARTICLE_RING_ORIENT_CROSS_PLANES,VFX_PARTICLE_RING_ORIENT_CUSTOM,VFX_PARTICLE_RING_ORIENT_COUNT };VFX_ParticleRingPreset { VFX_PARTICLE_RING_PRESET_CUSTOM,VFX_PARTICLE_RING_PRESET_GROUND_DUST,VFX_PARTICLE_RING_PRESET_AIR_SHOCK_RING,VFX_PARTICLE_RING_PRESET_FIRE_HALO,VFX_PARTICLE_RING_PRESET_FIRE_BLAST_WALL,VFX_PARTICLE_RING_PRESET_PLASMA_GATE,VFX_PARTICLE_RING_PRESET_SMOKE_COLLAR,VFX_PARTICLE_RING_PRESET_QI_SPARK_RING,VFX_PARTICLE_RING_PRESET_CROSS_CLASH,VFX_PARTICLE_RING_PRESET_COUNT } VFX_ImpactDustVariant { VFX_IMPACT_DUST_VARIANT_DUST_PUFF,VFX_IMPACT_DUST_VARIANT_DARK_SMOKE_PUFF,VFX_IMPACT_DUST_VARIANT_SMOKE_WISP,VFX_IMPACT_DUST_VARIANT_ENERGY_WISP,VFX_IMPACT_DUST_VARIANT_SHADER_DUST,VFX_IMPACT_DUST_VARIANT_COUNT };VFX_ImpactDustShape { VFX_IMPACT_DUST_SHAPE_BURST,VFX_IMPACT_DUST_SHAPE_DIRECTIONAL,VFX_IMPACT_DUST_SHAPE_FAN_PLANE,VFX_IMPACT_DUST_SHAPE_GROUND_RING,VFX_IMPACT_DUST_SHAPE_BACK_WAKE,VFX_IMPACT_DUST_SHAPE_COUNT } VFX_ImpactDustPreset { VFX_IMPACT_DUST_PRESET_CUSTOM,VFX_IMPACT_DUST_PRESET_PUNCH,VFX_IMPACT_DUST_PRESET_PALM_STRIKE,VFX_IMPACT_DUST_PRESET_KICK,VFX_IMPACT_DUST_PRESET_CLASH,VFX_IMPACT_DUST_PRESET_GROUND_SLAM,VFX_IMPACT_DUST_PRESET_QI_IMPACT,VFX_IMPACT_DUST_PRESET_FOOTSTEP,VFX_IMPACT_DUST_PRESET_COUNT };VFX_ImpactDustMedium { VFX_IMPACT_DUST_MEDIUM_AUTO,VFX_IMPACT_DUST_MEDIUM_FLOUR,VFX_IMPACT_DUST_MEDIUM_EARTH,VFX_IMPACT_DUST_MEDIUM_SNOW,VFX_IMPACT_DUST_MEDIUM_ASH,VFX_IMPACT_DUST_MEDIUM_STONE,VFX_IMPACT_DUST_MEDIUM_QI_MIST,VFX_IMPACT_DUST_MEDIUM_COUNT } VFX_ImpactSurface { VFX_IMPACT_SURFACE_EARTH,VFX_IMPACT_SURFACE_FIRE,VFX_IMPACT_SURFACE_WOOD,VFX_IMPACT_SURFACE_METAL,VFX_IMPACT_SURFACE_WATER,VFX_IMPACT_SURFACE_COUNT };VFX_WoodVineVariant { WOOD_VINE_VARIANT_SERPENTINE,WOOD_VINE_VARIANT_ENTANGLE,WOOD_VINE_VARIANT_SPIKE_SPEAR,WOOD_VINE_VARIANT_ANCIENT_ROOT,WOOD_VINE_VARIANT_SEED_SPROUT,WOOD_VINE_VARIANT_BAMBOO,WOOD_VINE_VARIANT_COUNT } VFX_WoodVineStyle { WOOD_VINE_STYLE_JADE_EMERALD,WOOD_VINE_STYLE_BLOOD_BRAMBLE,WOOD_VINE_STYLE_GOLDEN_AMBER,WOOD_VINE_STYLE_WITHER_GHOST,WOOD_VINE_STYLE_COUNT };VFX_WoodReactionState { WOOD_REACTION_NORMAL,WOOD_REACTION_WATER,WOOD_REACTION_METAL,WOOD_REACTION_FIRE,WOOD_REACTION_COUNT } VFX_WoodVineCombo { WOOD_VINE_COMBO_AUTO,WOOD_VINE_COMBO_BARE_STEM,WOOD_VINE_COMBO_THORNY_BRAMBLE,WOOD_VINE_COMBO_LEAFY_TENDRIL,WOOD_VINE_COMBO_LOTUS_BLOOM,WOOD_VINE_COMBO_ORCHID_BLOOM,WOOD_VINE_COMBO_PLUM_BLOSSOM,WOOD_VINE_COMBO_FULL_FLOURISH,WOOD_VINE_COMBO_WITHERED_AUTUMN,WOOD_VINE_COMBO_COUNT };VFX_WoodLeafShape { WOOD_LEAF_SHAPE_OVAL,WOOD_LEAF_SHAPE_WILLOW,WOOD_LEAF_SHAPE_MAPLE,WOOD_LEAF_SHAPE_COUNT } VFX_WoodFlowerType { WOOD_FLOWER_TYPE_LOTUS,WOOD_FLOWER_TYPE_ORCHID,WOOD_FLOWER_TYPE_PLUM_BLOSSOM,WOOD_FLOWER_TYPE_COUNT };VFX_GuidedOutput { VFX_GUIDED_PARTICLES,VFX_GUIDED_TRAILS,VFX_GUIDED_BOTH } VFX_GuidedPattern { VFX_GUIDED_ROUTE,VFX_GUIDED_ORBIT,VFX_GUIDED_AIRFLOW,VFX_GUIDED_CONVERGE,VFX_GUIDED_BLAST };VFX_GuidedTrailStyle { VFX_GUIDED_TRAIL_PLAIN,VFX_GUIDED_TRAIL_ENERGY_SILK,VFX_GUIDED_TRAIL_SMOKE_WISP,VFX_GUIDED_TRAIL_BLADE,VFX_GUIDED_TRAIL_WATER_STREAM,VFX_GUIDED_TRAIL_SWORD_COMET,VFX_GUIDED_TRAIL_SILK,VFX_GUIDED_TRAIL_WOOD_SPIRAL,VFX_GUIDED_TRAIL_LIGHTNING,VFX_GUIDED_TRAIL_FIRE_JET,VFX_GUIDED_TRAIL_DRAGON,VFX_GUIDED_TRAIL_INK,VFX_GUIDED_TRAIL_TALISMAN,VFX_GUIDED_TRAIL_ICE_SHARD,VFX_GUIDED_TRAIL_WIND_BLADE,VFX_GUIDED_TRAIL_CROSS_BEAM,VFX_GUIDED_TRAIL_DEMONIC,VFX_GUIDED_TRAIL_TAIJI,VFX_GUIDED_TRAIL_GALAXY,VFX_GUIDED_TRAIL_WISP,VFX_GUIDED_TRAIL_BACKDROP,VFX_GUIDED_TRAIL_MAGIC,VFX_GUIDED_TRAIL_STYLE_COUNT } VFX_GuidedTrailMotion { VFX_GUIDED_TRAIL_MOTION_FIELD,VFX_GUIDED_TRAIL_MOTION_SPLINE,VFX_GUIDED_TRAIL_MOTION_GUIDED };VFX_GuidedTrailAlign { VFX_GUIDED_TRAIL_ALIGN_AUTO,VFX_GUIDED_TRAIL_ALIGN_RADIAL,VFX_GUIDED_TRAIL_ALIGN_SURFACE,VFX_GUIDED_TRAIL_ALIGN_CUSTOM } VFX_GuidedParticleStyle { VFX_GUIDED_PARTICLE_PLAIN,VFX_GUIDED_PARTICLE_FLAME_TONGUE_SHADER,VFX_GUIDED_PARTICLE_FLAME_PUFF_SHADER,VFX_GUIDED_PARTICLE_FIRE_ROIL_FLIPBOOK,VFX_GUIDED_PARTICLE_FIRE_TONGUE_FLIPBOOK,VFX_GUIDED_PARTICLE_FIREBALL_FLIPBOOK,VFX_GUIDED_PARTICLE_EMBER_SPARK,VFX_GUIDED_PARTICLE_PLASMA_WISP,VFX_GUIDED_PARTICLE_SMOKE_DENSE,VFX_GUIDED_PARTICLE_DUST_CLOUD_SHADER,VFX_GUIDED_PARTICLE_STYLE_COUNT };VFX_GuidedSourceShape { VFX_GUIDED_SOURCE_SPHERE,VFX_GUIDED_SOURCE_RING,VFX_GUIDED_SOURCE_SHAPE_COUNT } LiquidRenderBackend { LIQUID_RENDER_METABALL3D,LIQUID_RENDER_SSF };VFX_BotanicalKind { BOTANICAL_KIND_LEAF,BOTANICAL_KIND_PETAL,BOTANICAL_KIND_FLOWER_HEAD } VFX_BotanicalState { BOTANICAL_STATE_ATTACHED,BOTANICAL_STATE_FREE,BOTANICAL_STATE_SETTLED };VFX_SlashShape { VFX_SLASH_SHAPE_ARC,VFX_SLASH_SHAPE_CROSS,VFX_SLASH_SHAPE_WHIRLWIND,VFX_SLASH_SHAPE_CRESCENT_WAVE,VFX_SLASH_SHAPE_SEVER_LINE,VFX_SLASH_SHAPE_THRUST,VFX_SLASH_SHAPE_WEAPON_RIBBON } VFX_SlashTexId { VFX_SLASH_TEX_AIR_MACH,VFX_SLASH_TEX_SUMIE_BRUSH,VFX_SLASH_TEX_WATER_CAUSTICS,VFX_SLASH_TEX_FLAME_PLASMA,VFX_SLASH_TEX_LIGHTNING_ARCS,VFX_SLASH_TEX_VORONOI_ICE,VFX_SLASH_TEX_SACRED_RUNES,VFX_SLASH_TEX_VOID_COSMOS,VFX_SLASH_TEX_CRACKED_MAGMA,VFX_SLASH_TEX_SILK_RIBBON,VFX_SLASH_TEX_COUNT };VFX_SlashPreset { VFX_SLASH_PRESET_AIR_MACH,VFX_SLASH_PRESET_FLAME_PLASMA,VFX_SLASH_PRESET_SUMIE_INK,VFX_SLASH_PRESET_VOID_COSMOS,VFX_SLASH_PRESET_WATER_CAUSTICS,VFX_SLASH_PRESET_LIGHTNING_ARCS,VFX_SLASH_PRESET_VORONOI_ICE,VFX_SLASH_PRESET_BLOOD_MOON,VFX_SLASH_PRESET_SACRED_RUNES,VFX_SLASH_PRESET_CRACKED_MAGMA,VFX_SLASH_PRESET_JADE_WIND,VFX_SLASH_PRESET_GLACIAL_INK,VFX_SLASH_PRESET_FORGED_STEEL,VFX_SLASH_PRESET_AZURE_QI,VFX_SLASH_PRESET_COUNT } VFX_TenRingsPreset { VFX_TEN_RINGS_HOLY,VFX_TEN_RINGS_LAM_NGAN,VFX_TEN_RINGS_HOANG_KIM,VFX_TEN_RINGS_HAN_THIET,VFX_TEN_RINGS_PRESET_COUNT };VFX_TenRingsMode { VFX_TEN_RINGS_MODE_FOREARM,VFX_TEN_RINGS_MODE_WHIP,VFX_TEN_RINGS_MODE_BARRAGE,VFX_TEN_RINGS_MODE_SLAM,VFX_TEN_RINGS_MODE_SCATTER,VFX_TEN_RINGS_MODE_AEGIS,VFX_TEN_RINGS_MODE_GALE,VFX_TEN_RINGS_MODE_COUNT } VFX_MartialEnvPreset { VFX_MARTIAL_ENV_GROUND_WAVE,VFX_MARTIAL_ENV_WIND_SWEEP,VFX_MARTIAL_ENV_RISING_BURST,VFX_MARTIAL_ENV_PRESET_COUNT };VFX_MartialShockConePreset { VFX_SHOCKCONE_PRESSURE_FRONT,VFX_SHOCKCONE_HELICAL_WAKE,VFX_SHOCKCONE_GROUND_BREAKER,VFX_SHOCKCONE_TWIN_PULSE,VFX_SHOCKCONE_NEEDLE_FRONT,VFX_SHOCKCONE_GLIDING,VFX_SHOCKCONE_PRESET_COUNT,VFX_SHOCKCONE_MACH_PUNCH,VFX_SHOCKCONE_QI_VORTEX,VFX_SHOCKCONE_CONCUSSIVE_BREAKER } VFX_TalismanFlightMode { VFX_TALISMAN_MODE_CLOSEUP,VFX_TALISMAN_MODE_FALLING,VFX_TALISMAN_MODE_VORTEX,VFX_TALISMAN_MODE_THROW,VFX_TALISMAN_MODE_COUNT };VFX_TalismanVisualMode { VFX_TALISMAN_VISUAL_HANDMADE,VFX_TALISMAN_VISUAL_GLOW,VFX_TALISMAN_VISUAL_COUNT } VFX_TalismanPalette { VFX_TALISMAN_PALETTE_IMPERIAL,VFX_TALISMAN_PALETTE_FIRE,VFX_TALISMAN_PALETTE_THUNDER,VFX_TALISMAN_PALETTE_MIXED,VFX_TALISMAN_PALETTE_COUNT };VFX_DragonCurveKind { VFX_DRAGON_CURVE_S_SURGE,VFX_DRAGON_CURVE_HELIX,VFX_DRAGON_CURVE_RISING_ERUPT,VFX_DRAGON_CURVE_DIVE_SLAM,VFX_DRAGON_CURVE_ORBIT,VFX_DRAGON_CURVE_KICK_ARC } VFX_InkSpreadVariant { VFX_INK_SUMI_E_THICK,VFX_INK_PALE_MIST,VFX_INK_CRIMSON_BLOOD,VFX_INK_GOLDEN_OBSIDIAN,VFX_INK_TAIJI_QI_SWIRL,VFX_INK_AZURE_VORTEX,VFX_INK_HOLY_BLOOM,VFX_INK_VENOM_MIASMA,VFX_INK_SOLAR_EMBER,VFX_INK_GLACIAL_FROST,VFX_INK_COBALT_MIST,VFX_INK_VARIANT_COUNT };VFX_QiStrandsVariant { VFX_QI_STRANDS_WHITE_SUMIE,VFX_QI_STRANDS_DARK_INK,VFX_QI_STRANDS_AZURE_WIND,VFX_QI_STRANDS_GOLD_DRAGON,VFX_QI_STRANDS_VENOM_SILK,VFX_QI_STRANDS_GLACIAL_WIND,VFX_QI_STRANDS_VARIANT_COUNT } VFX_StrikeBeamVariant { VFX_STRIKE_BEAM_TAIJI_WHITE,VFX_STRIKE_BEAM_AZURE_THUNDER,VFX_STRIKE_BEAM_SOLAR_GOLD,VFX_STRIKE_BEAM_CRIMSON,VFX_STRIKE_BEAM_VARIANT_COUNT };VFX_TaijiMotesVariant { VFX_TAIJI_MOTES_DUAL_INK_QI,VFX_TAIJI_MOTES_INK_SPLASH,VFX_TAIJI_MOTES_SPIRIT_SWIRL,VFX_TAIJI_MOTES_GOLD_YIN_YANG,VFX_TAIJI_MOTES_VENOM_ICHOR,VFX_TAIJI_MOTES_VARIANT_COUNT } VFX_PalmSealMode { VFX_PALM_SEAL_PROJECTILE,VFX_PALM_SEAL_STAMP,VFX_PALM_SEAL_MODE_COUNT };VFX_VenomMiasmaMode { VFX_VENOM_MIASMA_TELEGRAPH,VFX_VENOM_MIASMA_POOL,VFX_VENOM_MIASMA_SANCTUARY,VFX_VENOM_MIASMA_MODE_COUNT } VFX_VenomSkullMode { VFX_VENOM_SKULL_LUNGE,VFX_VENOM_SKULL_RISING };VFX_VenomBubblesMode { VFX_VENOM_BUBBLES_CONE,VFX_VENOM_BUBBLES_FIELD } VFX_PollenVariant { VFX_POLLEN_FLOWER,VFX_POLLEN_VENOM };VFX_PollenMode { VFX_POLLEN_CONE,VFX_POLLEN_CLOUD }
**Structs** (fields in header): VFX_LightningArcConfig, VFX_LightningTrailConfig, VFX_FireConfig, VFX_GuidedEarthConfig, VFX_SeismicWaveConfig, VFX_EarthSpikeConfig, VFX_EarthCrackConfig, VFX_GranularConfig, VFX_SandFunnelConfig, VFX_GuidedLiquidConfig, VFX_WaterDragonConfig, VFX_WaterSplashConfig, VFX_WaterDropletsConfig, VFX_TsunamiConfig, VFX_MistVeilConfig, VFX_ColdAirflowConfig, VFX_CrystalDesc, VFX_SurfaceFreezeConfig, VFX_IceCrystalConfig, VFX_FrostEchoConfig, VFX_IceSwordArrayConfig, VFX_GasPlumeConfig, VFX_GasVortexConfig, VFX_GasShockwaveConfig, VFX_FlameJetConfig, VFX_ShieldDesc, VFX_ShieldSurface, VFX_RuneCircleConfig, VFX_ShockwaveDesc, VFX_ShockwaveSphereDesc, VFX_ShockRingDesc, VFX_OpticalFlareConfig, VFX_GroundPulseConfig, VFX_SwordFanConfig, VFX_QiSwordOrbitConfig, VFX_MeshParticleEmitterDesc, VFX_MeshSurfaceAuraParams, VFX_TrailSurface, VFX_VolumeTrailConfig, VFX_RibbonBurstConfig, VFX_ParticleRingConfig, VFX_ImpactDustConfig, VFX_SurfaceImpactEvent, VFX_WoodLeavesConfig, VFX_WoodFlowerConfig, VFX_WoodPetalConfig, VFX_WoodVineConfig, VFX_GuidedParticleConfig, VFX_MotionRibbonConfig, VFX_LiquidOrbConfig, VFX_FoliageSpawnParams, VFX_MetalBladesConfig, VFX_SlashConfig, VFX_TenRingsConfig, VFX_MartialEnvBurstConfig, VFX_AgentStatusVisual, VFX_MartialShockConeConfig, VFX_TalismanConfig, VFX_DragonCurveSpec, VFX_InkSpreadConfig, VFX_QiStrandsConfig, VFX_StrikeBeamConfig, VFX_TaijiMotesConfig, VFX_PalmSealConfig, VFX_VenomMiasmaConfig, VFX_VenomSporeConfig, VFX_VenomSkullConfig, VFX_VenomBubblesConfig, VFX_PollenConfig, VFX_MeteorDiveConeConfig, VFX_FireRingBladeConfig, VFX_SolarOrbitFlaresConfig, VFX_VolumetricQiChargeConfig, VFX_VolumetricEnergyBurstConfig, VFX_RaymarchShockwaveConfig, VFX_VolumetricQiTransferConfig, VFX_ArcaneNodeConfig, VFX_BotanicalSocket

### `core/composition/vc_emission.h`
_Inline helpers / macros only — see header._
**Structs** (fields in header): VFX_EmissionSchedule

### `core/composition/vfx_sequence.h`
```c
  VFX_Sequence *VFX_SeqBegin(Vector3 origin, VC_MaterialId mat, float scale);
  void VFX_SeqAt(VFX_Sequence *s, float t, VFX_Beat beat);
  void VFX_SeqSetUnscaled(VFX_Sequence *s, bool unscaled);
  int VFX_SeqPlay(VFX_Sequence *s);
  void VFX_SeqStop(int handle);
  VFX_Sequence *VFX_SeqPreset(Vector3 origin, VC_MaterialId mat, float scale, float anticipation, float burst, float sustain, float dissipate);
  void VFX_Sequence_Update(float scaledDt);
  void VFX_Sequence_GetStats(int *playing, int *max);
```
**Enums:** VFX_BeatKind { VFX_BEAT_COMPOSE,VFX_BEAT_LIGHT,VFX_BEAT_SHAKE,VFX_BEAT_HITSTOP,VFX_BEAT_DISTORT,VFX_BEAT_RADIAL,VFX_BEAT_DECAL,VFX_BEAT_CALLBACK }
**Structs** (fields in header): VFX_Beat, VFX_Sequence

### `core/presets/vfx_presets.h`
```c
  VC_MaterialId VFX_MaterialFromPreset(EffectPresetType preset);
  void VFX_Presets_Init(void);
  const VFX_ImpactPreset* VFX_Preset_GetImpact(EffectPresetType preset);
  const VFX_CastPreset* VFX_Preset_GetCast(EffectPresetType preset);
  const VFX_ProjectilePreset* VFX_Preset_GetProjectile(EffectPresetType preset);
```
**Structs** (fields in header): VFX_ImpactPreset, VFX_CastPreset, VFX_ProjectilePreset

### `core/utils_math.h`
```c
  float Math_Mix(float x, float y, float a);
  float SmoothStep01(float x);
  float Random01(void);
```
