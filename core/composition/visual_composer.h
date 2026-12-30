#ifndef VISUAL_COMPOSER_H
#define VISUAL_COMPOSER_H

// ============================================================================
// VISUAL COMPOSER — the Đợt E/F survivor set
//
// F0 (the purge) was executed on 28/07/2026 by the owner's instruction: every
// composition predating the Đợt E/F rebuild was DELETED, along with the two
// spirit components built during it. The survivor set is the eleven documented
// in full below, on top of the engine layers they sit on (VFX_Sequence,
// vfx_light, post-FX, particle, trail, decal).
//
// **The block at the bottom (`@gen:vc_declarations`) is NOT part of that set.**
// Those are pre-Đợt-E effects the owner restored on purpose, to have something
// to rewrite the two water skills against. They are a working scaffold with a
// planned end date, not survivors — do not build new work on them, and do not
// let them quietly become permanent. A restored `.inl` also needs its `#include`
// back in visual_composer.c: a file that exists but is not included compiles
// into nothing and fails at LINK time, which is how this batch first surfaced.
//
// The reasoning, from the spec (§F0): there is no point porting, relighting or
// documenting effects that are about to be replaced, and the old set was built
// before the F1 lit-particle foundation existed — every one of them was authored
// against a lighting model that no longer applies.
//
// **Skills are deliberately bare right now.** The old `VFX_ComposeCast` /
// `VFX_ComposeImpact` / `VFX_ComposeProjectileTrail` backbone went with the
// purge, so a skill's visuals are whatever it rebuilds from this set. That is
// E7's job (the retrofit checkpoint), and it is the point of the stop-gate: the
// plan is proven by rebuilding three skills from these pieces, or it is
// re-scoped.
// ============================================================================

#include "raylib.h"
#include "core/particles/particle_system.h"
#include "core/particles/particle_manager.h"
#include "core/composition/common/vc_motion.h"   // Motion Library (orbit/helix/jitter/breathe)
#include "core/presets/vc_material.h"            // Element Material Table (VC_MaterialId)
#include "core/geometry/procedural_mesh_utils.h" // GroundHeightSampleFn (H2 ground wave)
#include "core/trails/trail_recipe.h"            // TrailPresetId + what a preset row contains
#include "core/trails/trail_ribbon.h"
#include "environment/volumetric/volumetric_gas.h"                 // Volumetric smoke/fire/energy simulation
#include "core/liquid/liquid_motion.h"
#include "core/granular/granular_sim.h"
#include "core/composition/fire/surface_burn.h"
#include "core/composition/common/vc_params.h"   // Universal VFX Parameter System

// ── Per-frame drivers ───────────────────────────────────────────────────────
// The pooled components (character aura) and the E3 sequencer ride these two
// calls, already wired in main.c. A new pooled component needs no main.c edit.
// Load shared first-hit assets while entering a playable screen.
void VFX_Compose_PrewarmCombat(void);
// Borrowed shader handles for render-target pipeline prewarming. Getters never
// allocate or draw and can return a zero handle before VFX_Compose_PrewarmCombat.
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

/* ── Primary: one-shot lightning arc ──────────────────────────────────────── */
// A bounded, flickering geometric arc between arbitrary world-space endpoints.
// `from` may be the character's cast socket and `to` the hit/click point. The
// result owns itself through its travel plus `postImpactDuration`; SetEndpoints supports a moving source,
// while Kill is only for cancellation. Seed 0 derives a stable seed from the
// endpoints, otherwise callers can make replays deterministic explicitly.
// This visual primitive never spawns a point light: the owning skill chooses
// whether its cast source and/or hit point need gameplay-facing contact lights.
typedef struct {
    VC_MaterialId material;
    float width;             // body half-width in metres; default 0.075
    float lifetime;          // legacy total-life fallback when postImpactDuration is negative
    float travelDuration;    // source-to-target discharge time; default 0.10
    float postImpactDuration; // seconds to keep arcing after impact; default 0.30, 0 = die on impact
    float coreEmission;      // HDR ion-channel multiplier; default 4.5
    float haloEmission;      // low-energy field multiplier; default 0.32
    float jaggedness;        // maximum lateral displacement in metres; default 0.80
    float flickerInterval;  // seconds between geometric re-seeds; default 0.045
    int branchCount;         // 0..2 secondary branches; default 0 (opt-in)
    unsigned int seed;
} VFX_LightningArcConfig;

VFX_LightningArcConfig VFX_LightningArc_DefaultConfig(void);
int  VFX_LightningArc_Spawn(Vector3 from, Vector3 to, const VFX_LightningArcConfig *config);
void VFX_LightningArc_SetEndpoints(int handle, Vector3 from, Vector3 to);
void VFX_LightningArc_Kill(int handle);

// ── Primary: moving lightning trail ─────────────────────────────────────────
// A bounded, history-driven electrical curve. Feed the moving head through
// SetHead; Core maps the retained polyline to one continuous lightning stroke,
// then dissipates it on Stop. This is for a sword tip, projectile, dash, or
// any curved electrical motion; use LightningArc when both endpoints are known
// at spawn time.
typedef struct {
    VC_MaterialId material;
    float width;             // half-width in metres; default 0.055
    float pointLifetime;     // history duration in seconds; default 0.26
    // Retained for source compatibility. Path detail is now bounded history
    // plus the stroke shader, rather than a segment-per-sample renderer.
    float sampleDistance;
    float jaggedness;        // local electrical displacement, metres; default 0.16
    float coreEmission;      // HDR ion-channel multiplier; default 4.2
    float haloEmission;      // soft field multiplier; default 0.36
    float flickerInterval;   // seconds; default 0.045
    unsigned int seed;
} VFX_LightningTrailConfig;

VFX_LightningTrailConfig VFX_LightningTrail_DefaultConfig(void);
int  VFX_LightningTrail_Spawn(Vector3 head, const VFX_LightningTrailConfig *config);
void VFX_LightningTrail_SetHead(int handle, Vector3 head);
void VFX_LightningTrail_Stop(int handle);
void VFX_LightningTrail_Kill(int handle);

// Reference fixture: ground-hopping electric aftershocks. It is deliberately
// a composition built ON LightningTrail, not an alternate core renderer.
void VFX_ComposeLightningGroundRicochet(Vector3 impactPos, VC_MaterialId material,
                                        float scale, unsigned int seed);

// ── P0 primary lifecycle vocabulary ─────────────────────────────────────────
// Event: call once and it self-dissipates. Draw: call each frame, no owned pool.
// Emitter/Trail: Spawn returns a handle; Update/Set may retune it; Stop/Kill
// releases it. FlameVolume is the documented legacy exception until P2 turns it
// into a per-instance FlameEmitter; its sandbox fixture is therefore timed.

// ── F2. Smoke / dust puff ───────────────────────────────────────────────────
// ── Primary VFX: Smoke Volume (UE5 Niagara Architecture) ────────────────────
// Five semantic styles: heavy roil, dark puff, light puff, wispy smoke, and
// a self-emissive energy wisp. The energy variant uses its own plasma surface
// contract rather than interpreting packed smoke RGB as colour.
// Implements Morton-Taylor-Turner plume dynamics, radial entrainment, and 6-way lighting.
typedef enum {
    VFX_SMOKE_STYLE_ROIL = 0,        // Heavy thermal convection column (smoke_roil_8x8)
    VFX_SMOKE_STYLE_PUFF_DARK = 1,   // Dense black detonation smoke (smoke_puff_8x8)
    VFX_SMOKE_STYLE_PUFF_LIGHT = 2,  // Light hit / impact dust smoke (smoke_puff_light_8x8)
    VFX_SMOKE_STYLE_WISPY = 3,       // Dispersed drifting smoke wisps (smoke_wispy_8x8)
    VFX_SMOKE_STYLE_ENERGY_WISP = 4, // Additive plasma wisp (plasma_wisps_8x8)
    VFX_SMOKE_STYLE_COUNT,
    VFX_SMOKE_STYLE_DEFAULT = VFX_SMOKE_STYLE_ROIL,
} VFX_SmokeStyle;

void VFX_ComposeSmokeVolume(Vector3 pos, float scale, float density, VFX_SmokeStyle style);
int  VFX_SmokeVolumeEmitter_Spawn(Vector3 pos, float scale, float density, VFX_SmokeStyle style);
void VFX_SmokeVolumeEmitter_SetTransform(int handle, Vector3 pos, Vector3 wind);
void VFX_SmokeVolumeEmitter_SetDensity(int handle, float density01);
void VFX_SmokeVolumeEmitter_Stop(int handle);
void VFX_KillSmokeVolumeEmitter(int handle);
const char *VFX_SmokeStyle_Name(VFX_SmokeStyle style);

// ── F3. Flame / Ambient Fire (Niagara NS_Fire & Flame Volume) ───────────────
// Continuous fire with thermal buoyancy, Planck black-body cooling, vortex swirling
// dynamics and smoke transition. Continuous — call every frame; emission is a RATE
// derived from a live-count target, so density does not move with the frame rate.
typedef enum {
    VFX_FLAME_STYLE_NIAGARA_ROIL = 0, // UE5 Niagara Fire Roil 8x8 + Vortex Swirl (Default)
    VFX_FLAME_STYLE_VOLUME = 1,       // Raymarched volume puff (4-channel packed sheet)
    VFX_FLAME_STYLE_COLUMN = 2,       // Single vertical flame tongue column
    VFX_FLAME_STYLE_PUFF = 3,         // Multi-sprite directionless puff
    VFX_FLAME_STYLE_FIREBALL = 4,     // Dense swirling fireball
    VFX_FLAME_STYLE_FIRE_TONGUE_01 = 5, // Taichi rising flame tongue 01
    VFX_FLAME_STYLE_COUNT = 6,
    VFX_FLAME_STYLE_DEFAULT = VFX_FLAME_STYLE_NIAGARA_ROIL
} VFX_FlameStyle;

// ── GENERALIZED GUIDED FIRE SYSTEM ──────────────────────────────────────────
typedef enum {
    VFX_FIRE_PRESET_CUSTOM = 0,
    VFX_FIRE_PRESET_TORCH,          // Point source, steady updraft, anchored, slender tongue
    VFX_FIRE_PRESET_CAMPFIRE,       // Circular bed, pulsing embers, updraft + eddy turbulence
    VFX_FIRE_PRESET_FIRE_TORNADO,   // Swirling cylinder vortex, high angular speed, buoyant column
    VFX_FIRE_PRESET_FLAMETHROWER,   // Directional jet spray forward, free momentum, billowing puffs
    VFX_FIRE_PRESET_FIREBALL,       // Expanding spherical blast, radial shock, rolling puffs
    VFX_FIRE_PRESET_FIRE_WALL,      // Linear ribbon edge, upward licking flames, anchored
    VFX_FIRE_PRESET_GROUND_FIRE,    // Surface clinging flame creeping over terrain
    VFX_FIRE_PRESET_COUNT
} VFX_FirePreset;

typedef enum {
    VFX_FIRE_MODE_SHADER_TONGUE = 0, // Procedural Bézier tongue (Zero flipbook, dynamic advection)
    VFX_FIRE_MODE_SHADER_PUFF   = 1, // Procedural rolling puff (Zero flipbook, radial billow)
    VFX_FIRE_MODE_FLIPBOOK_TONGUE = 2, // Authored flipbook tongue atlas
    VFX_FIRE_MODE_FLIPBOOK_PUFF   = 3, // Authored flipbook puff with optical-flow motion vectors
    VFX_FIRE_MODE_COUNT           = 4
} VFX_FireMode;

typedef enum {
    VFX_FIRE_EMITTER_POINT = 0,     // Single focal point (torch tip, wand socket, impact center)
    VFX_FIRE_EMITTER_CIRCLE,        // Horizontal disc/circle (bonfire bed, summoning circle)
    VFX_FIRE_EMITTER_SPHERE,        // 3D sphere volume (fireball, explosive core, plasma orb)
    VFX_FIRE_EMITTER_LINE,          // 1D line segment (fire wall, flame blade trail, trench)
    VFX_FIRE_EMITTER_RING,          // Expanding or static ring (shock ring, halo of flame)
    VFX_FIRE_EMITTER_HEMISPHERE,    // Ground dome / hemisphere
    VFX_FIRE_EMITTER_COUNT
} VFX_FireEmitterShape;

typedef enum {
    VFX_FIRE_EMIT_STEADY = 0,       // Continuous uniform emission rate
    VFX_FIRE_EMIT_PULSING,          // Periodic rhythmic breathing flame (natural wood fire surging)
    VFX_FIRE_EMIT_BURST,            // Concentrated one-shot burst / detonation
    VFX_FIRE_EMIT_SPRAY,            // High-pressure directional stream (flamethrower nozzle)
    VFX_FIRE_EMIT_COUNT
} VFX_FireEmissionMode;

typedef enum {
    VFX_FIRE_MOTION_AIRFLOW = 0,    // Thermal updraft (buoyant lift + turbulence + mild curl)
    VFX_FIRE_MOTION_VORTEX,         // Swirling spiral whirlwind / fire tornado
    VFX_FIRE_MOTION_BLAST,          // Explosive radial centrifugal expansion
    VFX_FIRE_MOTION_JET,            // Directional forward jet / stream
    VFX_FIRE_MOTION_INWARD,         // Suction / implosion (drawing ambient flames to center)
    VFX_FIRE_MOTION_COUNT
} VFX_FireMotionType;

typedef enum {
    VFX_FIRE_ATTACH_ANCHORED = 0,   // Clings to emitter origin (moves with torch / weapon / source)
    VFX_FIRE_ATTACH_FREE,           // Fully detached into world space (carried by wind & ballistic velocity)
    VFX_FIRE_ATTACH_SURFACE_CLING,  // Hugs the terrain surface (crawling ground fire)
    VFX_FIRE_ATTACH_COUNT
} VFX_FireAttachment;

typedef struct VFX_FireConfig {
    VFX_FirePreset preset;
    VFX_FireMode mode;
    VFX_FireEmitterShape emitterShape;
    VFX_FireEmissionMode emissionMode;
    VFX_FireMotionType motionType;
    VFX_FireAttachment attachment;

    // Particle & Lifecycle
    int particleCount;      // Live particle count budget (5 to 1000)
    float particleRadius;   // m (visual radius per particle)
    float lifetime;         // s (particle lifespan)
    float riseMultiplier;   // Initial launch / vertical velocity multiplier
    float emitDuration;     // s (0 = continuous, >0 = timed duration)

    // Emitter Geometry
    float sourceRadius;     // m (radius for circle, sphere, ring)
    float sourceLength;     // m (length for line / fire wall)

    // Motion Field & Aerodynamics
    float fieldRadius;      // m (influence radius of motion field)
    float fieldSpeed;       // m/s (travel speed of jet / airflow)
    float swirlSpeed;       // m/s (tangential velocity of vortex)
    float turbulenceSpeed;  // m/s (micro-eddy curl intensity)
    float buoyancy;         // m/s^2 (thermal upward acceleration)

    // Fire Optics & Physical Essence
    float intensity;        // Global radiant brightness multiplier (0.5 to 5.0)
    float coreHeat;         // Incandescent core temperature / Planck peak (0.5 to 3.0)
    float distortion;       // Noise advection / warp scale (0.0 to 1.0)
    float softness;         // Edge falloff & soot envelope (0.05 to 1.0)
    float emissiveBoost;    // Bloom & HDR radiance multiplier (0.5 to 4.0)
    float flickerRate;      // Hz (flame breathing & light flicker frequency, 0 to 30)

    // Secondary Effects & Lights
    bool emitSparks;        // Emit shed embers / sparks from flame tips
    bool emitSmoke;         // Emit cooling soot / smoke from decaying flames
    bool dynamicLight;      // Cast real-time flickering warm point light onto scene
} VFX_FireConfig;

VFX_FireConfig VFX_Fire_DefaultConfig(void);
VFX_FireConfig *VFX_Fire_GetLiveConfig(void);
void VFX_Fire_ApplyPreset(VFX_FireConfig *cfg, VFX_FirePreset preset);
int VFX_Fire_GetParams(VFX_FireConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int VFX_ComposeFireEx(Vector3 pos, const VFX_FireConfig *cfg);
#define VFX_ComposeGuidedFire VFX_ComposeFireEx
void VFX_KillFire(int handle);
void VFX_Fire_Warmup(void);
const char *VFX_FirePreset_Name(VFX_FirePreset preset);
const char *VFX_FireMode_Name(VFX_FireMode mode);
const char *VFX_FireEmitterShape_Name(VFX_FireEmitterShape shape);
const char *VFX_FireEmissionMode_Name(VFX_FireEmissionMode mode);
const char *VFX_FireMotion_Name(VFX_FireMotionType motion);
const char *VFX_FireAttachment_Name(VFX_FireAttachment attachment);

// ── GENERALIZED GUIDED EARTH SYSTEM ─────────────────────────────────────────
typedef enum {
    VFX_EARTH_PRESET_CUSTOM = 0,
    VFX_EARTH_PRESET_BOULDER_LOB,     // Massive single boulder lobbed in a high arc, heavy crushing impact
    VFX_EARTH_PRESET_ROCK_BARRAGE,    // Rapid volley of 6-8 sharp slates/rock projectiles with tight spread
    VFX_EARTH_PRESET_METEOR_CRUSH,    // High-altitude plunging magma rock with smoke, crater & seismic shock
    VFX_EARTH_PRESET_MUD_SLUG,        // Heavy ductile clay/mud mass, low trajectory, muddy splash impact
    VFX_EARTH_PRESET_JADE_SHARDS,     // Swarm of crystalline jade needles converging & corkscrewing forward
    VFX_EARTH_PRESET_SAND_SWARM,      // Cloud of coarse gravel & sand nodules sweeping along parabolic curve
    VFX_EARTH_PRESET_COUNT
} VFX_GuidedEarthPreset;

typedef enum {
    VFX_EARTH_STYLE_BOULDER = 0,      // Heavy rounded/rough granite boulder
    VFX_EARTH_STYLE_JAGGED_SLATE,     // Angular squashed slate / rock shards
    VFX_EARTH_STYLE_MUD_CHUNK,        // Soft lumpy clay/mud clump
    VFX_EARTH_STYLE_GRAVEL_SWARM,     // Multi-pebble gravel cluster
    VFX_EARTH_STYLE_JADE_CRYSTAL,     // Translucent glowing jade crystalline facets
    VFX_EARTH_STYLE_MAGMA_ROCK,       // Basalt rock with incandescent glowing veins
    VFX_EARTH_STYLE_COUNT
} VFX_EarthRockStyle;

typedef enum {
    VFX_EARTH_SPAWN_GROUND_EMERGE = 0, // Erupts upward out of the fractured ground (tactical rear arc)
    VFX_EARTH_SPAWN_SURROUND_RING,     // 360-degree perimeter ring / scattered field around caster
    VFX_EARTH_SPAWN_ORBITAL_CONVERGE,  // Converges inward from surrounding orbit before launching
    VFX_EARTH_SPAWN_LEVITATE_RISE,     // Hovers & bobs with tectonic qi before blasting forward
    VFX_EARTH_SPAWN_INSTANT_LAUNCH,    // Instant ballistic ejection from caster socket
    VFX_EARTH_SPAWN_COUNT
} VFX_EarthSpawnMode;

typedef enum {
    VFX_EARTH_TRAJ_PARABOLIC_ARC = 0, // True ballistic parabolic trajectory with authored apex
    VFX_EARTH_TRAJ_GUIDED_HOMING,     // Dynamic homing curve adjusting to moving targets
    VFX_EARTH_TRAJ_SPIRAL_BARREL,     // Parabolic arc with corkscrew swirl around trajectory axis
    VFX_EARTH_TRAJ_HIGH_CATAPULT,     // Steep mortar catapult lob (high apex, nearly vertical plunge)
    VFX_EARTH_TRAJ_COUNT
} VFX_EarthTrajectoryMode;

typedef enum {
    VFX_EARTH_IMPACT_SHATTER = 0,     // Shatters violently into bouncing physical debris chips & dust
    VFX_EARTH_IMPACT_CRATER_CRACK,    // Impacts ground creating crater, radial fissure streaks & decals
    VFX_EARTH_IMPACT_QUAKE_SHOCKWAVE, // Releases expansive ground wave shock ring + heavy camera tremor
    VFX_EARTH_IMPACT_PIERCE_EMBED,    // Embeds firmly into terrain with lingering wisps of dust
    VFX_EARTH_IMPACT_COUNT
} VFX_EarthImpactMode;

typedef struct VFX_GuidedEarthConfig {
    VFX_GuidedEarthPreset preset;
    VFX_EarthRockStyle style;
    VFX_EarthSpawnMode spawnMode;
    VFX_EarthTrajectoryMode trajectoryMode;
    VFX_EarthImpactMode impactMode;

    // Physical Geometry & Formation
    int rockCount;          // Number of rock entities (1 to 24)
    float rockRadius;       // Primary rock radius in meters (0.05 to 2.5m)
    float rockSquashY;      // Vertical aspect ratio / flatness (0.2 to 2.0)
    float rockSquashZ;      // Depth aspect ratio / thickness (0.2 to 2.0)
    float jaggedness;       // Procedural vertex perturbation amount (0.0 to 1.0)
    float clusterSpread;    // Radius of multi-rock escort swarm (0.0 to 3.0m)
    float sizeVariation;    // Scale variation across cluster (0.0 = uniform, 0.6 = apex + shards)

    // Phase 1: Emergence
    float emergeDuration;   // Preparation / emergence duration in seconds (0.0 to 3.0s)
    float hoverDuration;    // Levitation hold duration before firing (0.0 to 2.0s)
    float emergeHeight;     // Initial subterranean depth / hover height (m)
    bool emergeGroundDust;  // Emit billow dust puffs upon emerging
    bool emergeCracks;      // Spawn launch fissure cracks / stress marks

    // Phase 2: Flight & Parabolic Motion
    Vector3 source;         // Origin point
    Vector3 target;         // Destination point
    float launchStaggerDelay;// Sequential firing delay between consecutive rocks (0.0s = simultaneous volley, 0.05-0.35s = rapid sequential barrage)
    float travelSpeed;      // Flight velocity in m/s (2.0 to 60.0)
    float arcHeight;        // Parabolic arc apex height in meters (0.2 to 20.0)
    float arcVariation;     // Apex arc height variation across rocks (0.0 = uniform, 1.0 = highly varied)
    float trajectorySpread; // Lateral trajectory spread fan angle / width (0.0 to 2.5m)
    float targetSpread;     // Target impact area scatter radius (0.0 = pinpoint, > 0.0 = area bombardment)
    float gravityScale;     // Ballistic gravity factor (0.0 to 3.0)
    float swirlSpeed;       // Spiral barrel roll angular velocity in rad/s
    float tumbleSpeed;      // Autonomous rock tumbling speed in deg/s
    bool emitDustTrail;     // Shed earth dust motes along flight path
    float dustRate;         // Dust particles shed per second
    bool emitTrailRibbon;   // Trailing atmospheric qi ribbon
    float ribbonWidth;      // Ribbon strip width in meters

    // Phase 3: Impact & Aftermath
    int shatterChips;       // Number of physical tumbling debris chips (0 to 48)
    float shatterVelocity;  // Radial ejection speed of debris chips (m/s)
    float impactDustRadius; // Expanding particulate dust puff cloud radius (m)
    float impactShake;      // Camera shake trauma intensity (0.0 to 1.0)
    bool impactCraterCrack; // Spawn radial ground fissure streaks
    bool impactShockRing;   // Propagate ground wave shock ring

    // Material Optics & Shading
    VC_MaterialId matId;    // Base element material ID
    Color rockBaseColor;    // Base diffuse rock tint
    Color veinColor;        // Glowing mineral / magma / jade vein color
    float veinIntensity;    // Vein glow boost / emissive power (0.0 to 4.0)
    float ambientGain;      // Ambient floor to prevent black-on-black in night arena (0.1 to 0.6)
    float specularGain;     // Facet specular glint multiplier (0.0 to 3.0)
} VFX_GuidedEarthConfig;

VFX_GuidedEarthConfig  VFX_GuidedEarth_DefaultConfig(void);
VFX_GuidedEarthConfig *VFX_GuidedEarth_GetLiveConfig(void);
void                   VFX_GuidedEarth_ApplyPreset(VFX_GuidedEarthConfig *cfg, VFX_GuidedEarthPreset preset);
int                    VFX_GuidedEarth_GetParams(VFX_GuidedEarthConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                    VFX_ComposeGuidedEarth(const VFX_GuidedEarthConfig *cfg);
int                    VFX_ComposeGuidedEarthEx(Vector3 source, Vector3 target, const VFX_GuidedEarthConfig *cfg);
void                   VFX_KillGuidedEarth(int handle);
const char            *VFX_GuidedEarthPreset_Name(VFX_GuidedEarthPreset preset);
const char            *VFX_EarthRockStyle_Name(VFX_EarthRockStyle style);
const char            *VFX_EarthSpawnMode_Name(VFX_EarthSpawnMode mode);
const char            *VFX_EarthTrajectory_Name(VFX_EarthTrajectoryMode traj);
const char            *VFX_EarthImpact_Name(VFX_EarthImpactMode impact);
void                   VC_GuidedEarth_Update(float dt);
void                   VC_GuidedEarth_Draw3D(Camera3D cam);
void                   VC_GuidedEarth_DrawShadowPass(void);

// ── GENERALIZED SEISMIC WAVE SYSTEM (HỆ THỔ: ĐỊA CHẤN BA) ───────────────────
typedef enum {
    VFX_SEISMIC_PRESET_CUSTOM = 0,
    VFX_SEISMIC_PRESET_ROLLING_SWELL,     // Smooth rolling terrain swell with grass-parting wave
    VFX_SEISMIC_PRESET_JAGGED_FRACTURE,   // Aggressive tectonic rupture with tilting rock slabs
    VFX_SEISMIC_PRESET_TECTONIC_PULSE,    // Massive high-amplitude ground upheaval with terminal burst
    VFX_SEISMIC_PRESET_RAPID_TREMOR,      // High-speed multi-crested ripple train racing to target
    VFX_SEISMIC_PRESET_JADE_CHASM,        // Crystalline jade ridges & glowing emerald veins
    VFX_SEISMIC_PRESET_MAGMA_FISSURE,     // Basalt crust tearing open with incandescent magma core
    VFX_SEISMIC_PRESET_COUNT
} VFX_SeismicWavePreset;

typedef enum {
    VFX_SEISMIC_STYLE_ROLLING_EARTH = 0,  // Smooth continuous undulating terrain wave
    VFX_SEISMIC_STYLE_FRACTURED_SLABS,    // Tilting fractured rock plates & stone slabs
    VFX_SEISMIC_STYLE_JAGGED_SPIKES,      // Jagged geological rock spines bursting along crest
    VFX_SEISMIC_STYLE_JADE_CRYSTAL,       // Translucent crystalline jade slabs
    VFX_SEISMIC_STYLE_MAGMA_BASALT,       // Dark basalt slabs with glowing red-hot magma veins
    VFX_SEISMIC_STYLE_COUNT
} VFX_SeismicWaveStyle;

typedef struct VFX_SeismicWaveConfig {
    VFX_SeismicWavePreset preset;
    VFX_SeismicWaveStyle style;

    // Wave Dynamics & Ground Undulation
    float travelSpeed;      // Velocity along path in m/s (4.0 to 40.0)
    float waveWidth;        // Lateral corridor width in meters (0.8 to 6.0)
    float waveAmplitude;    // Peak ground vertical displacement in meters (0.1 to 2.5)
    float wavelength;       // Spatial wavelength of crest in meters (0.8 to 6.0)
    float packetLength;     // Active longitudinal packet length in meters (1.5 to 10.0)
    int   rippleCount;      // Number of wave crests in packet (1 to 4)

    // Tectonic Slabs / Rock Plates
    int   slabCount;        // Number of lifting rock slabs along corridor (0 to 16)
    float slabRadius;       // Slab base radius in meters (0.15 to 1.5)
    float slabSquashY;      // Slab vertical flatness ratio (0.15 to 0.8)
    float slabTiltMult;     // Multiplier on wave-induced tilt angle (0.0 to 2.5)
    float jaggedness;       // Procedural roughness of rock slabs (0.0 to 1.0)

    // Soil & Dust Particulates
    bool  emitDust;         // Emit billow dust puffs along moving wave crest
    float dustRate;         // Dust spawn rate (puffs/sec)
    bool  emitDebris;       // Shed bouncing debris chips
    int   debrisChips;      // Chunks per burst
    bool  emitFissure;      // Draw trailing fissure streak along ground
    bool  windImpulse;      // Part grass via Wind system

    // Terminal Impact at Target
    bool  impactBurst;      // Trigger terminal eruption when reaching target
    float impactRadius;     // Terminal shockwave radius
    bool  terminalPillar;   // Thrust stone pillar at target impact

    // Shading & Optics
    VC_MaterialId matId;
    Color soilColor;
    Color rockColor;
    Color veinColor;
    float veinGlow;         // Emissive vein brightness (0.0 to 4.0)
    float ambientGain;      // Ambient floor (0.15 to 0.6)
    float specularGain;     // Specular glint (0.0 to 3.0)

    // Endpoints
    Vector3 source;
    Vector3 target;
} VFX_SeismicWaveConfig;

VFX_SeismicWaveConfig  VFX_SeismicWave_DefaultConfig(void);
VFX_SeismicWaveConfig *VFX_SeismicWave_GetLiveConfig(void);
void                   VFX_SeismicWave_ApplyPreset(VFX_SeismicWaveConfig *cfg, VFX_SeismicWavePreset preset);
int                    VFX_SeismicWave_GetParams(VFX_SeismicWaveConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                    VFX_ComposeSeismicWave(const VFX_SeismicWaveConfig *cfg);
int                    VFX_ComposeSeismicWaveEx(Vector3 source, Vector3 target, const VFX_SeismicWaveConfig *cfg);
void                   VFX_KillSeismicWave(int handle);
const char            *VFX_SeismicWavePreset_Name(VFX_SeismicWavePreset preset);
const char            *VFX_SeismicWaveStyle_Name(VFX_SeismicWaveStyle style);
void                   VC_SeismicWave_Update(float dt);
void                   VC_SeismicWave_Draw3D(Camera3D cam);
void                   VC_SeismicWave_DrawShadowPass(void);
float                  VC_SeismicWave_GetGroundDisplacementAt(float x, float z);
bool                   VC_SeismicWave_GetPrimaryWaveData(Vector4 *outOriginDir, Vector4 *outWaveParams, Vector4 *outWaveProfile);

// ── Unified Earth Spikes & Stone Pillars API ────────────────────────────────
typedef enum VFX_EarthSpikePreset {
    VFX_EARTH_SPIKE_PRESET_STONE_PILLAR = 0,
    VFX_EARTH_SPIKE_PRESET_EARTH_SPIKES,
    VFX_EARTH_SPIKE_PRESET_SPIKE_WAVE,
    VFX_EARTH_SPIKE_PRESET_EARTH_PRISON,
    VFX_EARTH_SPIKE_PRESET_JADE_SPIRE,
    VFX_EARTH_SPIKE_PRESET_MAGMA_CRAG,
    VFX_EARTH_SPIKE_PRESET_COUNT
} VFX_EarthSpikePreset;

typedef enum VFX_EarthSpikeShape {
    VFX_EARTH_SPIKE_SHAPE_PILLAR = 0,
    VFX_EARTH_SPIKE_SHAPE_SPIKE,
    VFX_EARTH_SPIKE_SHAPE_OBELISK,
    VFX_EARTH_SPIKE_SHAPE_SLAB,
    VFX_EARTH_SPIKE_SHAPE_COUNT
} VFX_EarthSpikeShape;

typedef enum VFX_EarthSpikeStyle {
    VFX_EARTH_SPIKE_STYLE_GRANITE = 0,
    VFX_EARTH_SPIKE_STYLE_SOIL,
    VFX_EARTH_SPIKE_STYLE_BASALT,
    VFX_EARTH_SPIKE_STYLE_MAGMA,
    VFX_EARTH_SPIKE_STYLE_JADE,
    VFX_EARTH_SPIKE_STYLE_COUNT
} VFX_EarthSpikeStyle;

typedef enum VFX_EarthSpikeFormation {
    VFX_EARTH_SPIKE_FORMATION_SINGLE = 0,
    VFX_EARTH_SPIKE_FORMATION_CLUSTER,
    VFX_EARTH_SPIKE_FORMATION_RING,
    VFX_EARTH_SPIKE_FORMATION_LINE,
    VFX_EARTH_SPIKE_FORMATION_COUNT
} VFX_EarthSpikeFormation;

typedef enum VFX_EarthSpikeExit {
    VFX_EARTH_SPIKE_EXIT_SHATTER = 0,
    VFX_EARTH_SPIKE_EXIT_SINK,
    VFX_EARTH_SPIKE_EXIT_PERSIST,
    VFX_EARTH_SPIKE_EXIT_COUNT
} VFX_EarthSpikeExit;

typedef struct VFX_EarthSpikeConfig {
    VFX_EarthSpikePreset preset;
    VFX_EarthSpikeShape shape;
    VFX_EarthSpikeStyle style;
    VFX_EarthSpikeFormation formation;
    VFX_EarthSpikeExit exitMode;

    Vector3 source;
    Vector3 target;

    // Dimensions
    float height;
    float baseRadius;
    float topRadiusRatio;
    int facetCount;
    int heightSegments;
    float jaggedness;
    float tiltMaxDeg;

    // Formation parameters
    int spikeCount;
    float formationRadius;
    float staggerDelay;

    // Lifecycle & Timings
    float eruptDuration;
    float holdDuration;
    float retractDuration;
    float yOvershoot;

    // Colors & Optics
    Color baseColor;
    Color accentColor;
    float ambientGain;
    float specularGain;
    float emissionIntensity;

    // Environmental & Particulate Reactions
    bool emitDust;
    float dustScale;
    bool emitDebris;
    int debrisChips;
    bool spawnGroundCrack;
    bool groundWaveBurst;
    bool screenShake;
    float traumaAmount;
    bool windImpulse;
    float windRadius;
} VFX_EarthSpikeConfig;

VFX_EarthSpikeConfig  VFX_EarthSpike_DefaultConfig(void);
VFX_EarthSpikeConfig *VFX_EarthSpike_GetLiveConfig(void);
void                  VFX_EarthSpike_ApplyPreset(VFX_EarthSpikeConfig *cfg, VFX_EarthSpikePreset preset);
void                  VFX_EarthSpike_ApplyStyle(VFX_EarthSpikeConfig *cfg, VFX_EarthSpikeStyle style);
int                   VFX_EarthSpike_GetParams(VFX_EarthSpikeConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                   VFX_ComposeEarthSpike(const VFX_EarthSpikeConfig *cfg);
int                   VFX_ComposeEarthSpikeEx(Vector3 source, Vector3 target, const VFX_EarthSpikeConfig *cfg);
void                  VFX_KillEarthSpike(int handle);
void                  VFX_EarthSpike_KillAll(void);
const char           *VFX_EarthSpikePreset_Name(VFX_EarthSpikePreset preset);
const char           *VFX_EarthSpikeShape_Name(VFX_EarthSpikeShape shape);
const char           *VFX_EarthSpikeStyle_Name(VFX_EarthSpikeStyle style);
const char           *VFX_EarthSpikeFormation_Name(VFX_EarthSpikeFormation formation);
const char           *VFX_EarthSpikeExit_Name(VFX_EarthSpikeExit exitMode);

void                  VC_EarthSpike_Update(float dt);
void                  VC_EarthSpike_Draw3D(Camera3D cam);
void                  VC_EarthSpike_DrawShadowPass(void);

// ── Bàn Thạch Bát Cực Quyền: Stone Plate Armor & Octagonal Formation Zone ───
typedef enum {
    VFX_STONE_ARMOR_FULL_BODY = 0,
    VFX_STONE_ARMOR_SHOULDER_RAM = 1
} VFX_StoneArmorMode;

int  VFX_StoneArmor_Spawn(Vector3 pos, Vector3 forward, VFX_StoneArmorMode mode, float scale, float duration);
void VFX_StoneArmor_SetTransform(int handle, Vector3 pos, Vector3 forward);
void VFX_StoneArmor_SetActivePlates(int handle, int activePlates);
void VFX_StoneArmor_Stop(int handle);
void VFX_StoneArmor_Kill(int handle);
void VC_StoneArmor_Update(float dt);
void VC_StoneArmor_Draw3D(Camera3D cam);

int  VFX_StoneFormationZone_Spawn(Vector3 center, float radius, float duration);
void VFX_StoneFormationZone_SetPulse(int handle, float pulse01);
void VFX_StoneFormationZone_Stop(int handle);
void VFX_StoneFormationZone_Kill(int handle);
void VC_StoneFormationZone_Update(float dt);
void VC_StoneFormationZone_Draw3D(Camera3D cam);

// ── Generalized Earth Surface Crack & Fissure API ───────────────────────────
typedef enum VFX_EarthCrackMode {
    VFX_EARTH_CRACK_MODE_RADIAL_POINT = 0, // Spreads radially from 1 epicenter point
    VFX_EARTH_CRACK_MODE_PATH_AB,          // Spreads from A to B along path C
    VFX_EARTH_CRACK_MODE_COUNT
} VFX_EarthCrackMode;

typedef enum VFX_EarthCrackPreset {
    VFX_EARTH_CRACK_PRESET_RADIAL_BURST = 0,
    VFX_EARTH_CRACK_PRESET_FISSURE_PATH,
    VFX_EARTH_CRACK_PRESET_SEISMIC_CHASM,
    VFX_EARTH_CRACK_PRESET_MOLTEN_VEINS,
    VFX_EARTH_CRACK_PRESET_DARK_FISSURE,
    VFX_EARTH_CRACK_PRESET_JADE_FRACTURE,
    VFX_EARTH_CRACK_PRESET_CELESTIAL_GOLD,
    VFX_EARTH_CRACK_PRESET_COUNT
} VFX_EarthCrackPreset;

typedef enum VFX_EarthCrackStyle {
    VFX_EARTH_CRACK_STYLE_ANCIENT_EARTH = 0,
    VFX_EARTH_CRACK_STYLE_MOLTEN_BASALT,
    VFX_EARTH_CRACK_STYLE_DARK_ABYSS,
    VFX_EARTH_CRACK_STYLE_JADE_QI,
    VFX_EARTH_CRACK_STYLE_CELESTIAL_GOLD,
    VFX_EARTH_CRACK_STYLE_ABYSSAL_VOID,
    VFX_EARTH_CRACK_STYLE_COUNT
} VFX_EarthCrackStyle;

typedef struct VFX_EarthCrackConfig {
    VFX_EarthCrackPreset preset;
    VFX_EarthCrackMode   mode;
    VFX_EarthCrackStyle  style;

    // Endpoints / Control points
    Vector3  source;                 // Epicenter for RADIAL, Start point A for PATH
    Vector3  target;                 // End point B for PATH (optional for RADIAL)
    Vector3  pathPoints[16];         // Explicit path C waypoints (if > 0, overrides line A->B)
    int      pathPointCount;         // Number of waypoints in path C

    // Dimensions & Morphology
    float    length;                 // Max radius for RADIAL, or path length override
    float    mainWidth;              // Width of main fissure (e.g. 0.25m - 1.2m)
    float    branchWidth;            // Width of secondary branches (e.g. 0.08m - 0.4m)
    float    depth;                  // Depth of fissure chasm (e.g. 0.15m - 0.8m)
    float    jaggedness;             // Noise jitter amplitude (0.0 to 1.5)
    int      radialBranchCount;      // Number of radial spokes (3 to 12)
    int      subBranchDensity;       // Number of lateral tributary splits (0 to 10)
    int      seed;                   // Procedural deterministic seed

    // Timing & Propagation
    float    spreadDuration;         // Time to propagate fully (e.g. 0.3s - 1.5s)
    float    holdDuration;           // Time crack stays fully open (e.g. 1.0s - 5.0s)
    float    fadeDuration;           // Fade out time (e.g. 0.5s - 2.0s)
    bool     linearSpread;           // false (default): eased front, fast then slow —
                                     // reads as "the crack has already finished".
                                     // true: constant-speed front, so a fissure can be
                                     // locked to a projectile's speed (gap stays put).

    // Shading & Optics
    Color    soilColor;              // Outer rim soil/rock color
    Color    rockColor;              // Inner cliff wall rock color
    Color    glowColor;              // Subterranean vein emission color
    Color    leadFrontColor;         // Tearing tip hot stress glow
    float    veinGlowIntensity;      // Emission intensity (0.5 to 4.0)
    float    pulseSpeed;             // Vein pulse frequency

    // Environmental Coupling
    bool     emitDust;               // Spawn dust puffs at advancing tip
    bool     emitDebris;             // Spawn flying rock shards
    bool     emitDecal;              // Spawn conformal ground stress decal
    bool     windShockwave;          // Trigger grass-parting wind gust
    bool     cameraTrauma;           // Trigger screen shake on impact
} VFX_EarthCrackConfig;

VFX_EarthCrackConfig  VFX_EarthCrack_DefaultConfig(void);
VFX_EarthCrackConfig *VFX_EarthCrack_GetLiveConfig(void);
void                  VFX_EarthCrack_ApplyPreset(VFX_EarthCrackConfig *cfg, VFX_EarthCrackPreset preset);
void                  VFX_EarthCrack_ApplyStyle(VFX_EarthCrackConfig *cfg, VFX_EarthCrackStyle style);
int                   VFX_EarthCrack_GetParams(VFX_EarthCrackConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                   VFX_ComposeEarthCrack(const VFX_EarthCrackConfig *cfg);
int                   VFX_ComposeEarthCrackRadial(Vector3 epicenter, float radius, const VFX_EarthCrackConfig *cfgOrNull);
int                   VFX_ComposeEarthCrackPath(const Vector3 *pathWaypoints, int count, float width, const VFX_EarthCrackConfig *cfgOrNull);
int                   VFX_ComposeEarthCrackAB(Vector3 start, Vector3 end, float width, const VFX_EarthCrackConfig *cfgOrNull);
void                  VFX_KillEarthCrack(int handle);
void                  VFX_EarthCrack_KillAll(void);
const char           *VFX_EarthCrackPreset_Name(VFX_EarthCrackPreset preset);
const char           *VFX_EarthCrackStyle_Name(VFX_EarthCrackStyle style);
const char           *VFX_EarthCrackMode_Name(VFX_EarthCrackMode mode);

void                  VC_EarthCrack_Update(float dt);
void                  VC_EarthCrack_Draw3D(Camera3D cam);

// ── Granular Materials: Sand, Gravel, Leaves, Petals, Twigs, Ice & Snow ──────
typedef enum {
    VFX_GRANULAR_PRESET_SAND_GEYSER = 0,       // Sa Trụ Xung Thiên: erupting sand column -> 3D dune cone
    VFX_GRANULAR_PRESET_DUNE_AVALANCHE,        // Lưu Sa Cuồng Triều: advancing saltating sand wave
    VFX_GRANULAR_PRESET_QUICKSAND_VORTEX,      // Lưu Sa Hắc Động: swirling funnel sinkhole
    VFX_GRANULAR_PRESET_SAND_BLAST_JET,        // Cuồng Sa Phá Kích: directional scouring sand jet -> talus
    VFX_GRANULAR_PRESET_BOULDER_CRUSH_TALUS,   // Thạch Phá Thiên Kinh: collapsing gravel/loam talus heap
    VFX_GRANULAR_PRESET_HOURGLASS_PILLAR,      // Kim Sa Trụ: levitating gold-iron sand -> avalanching cone
    VFX_GRANULAR_PRESET_WUXIA_LEAF_PALM_STRIKE,// Lạc Diệp Chưởng Phong: leaf/twig bed -> Qi charge -> palm wave sweep
    VFX_GRANULAR_PRESET_BLOSSOM_QI_TEMPEST,    // Lạc Hoa Cuồng Phong: petals & jade leaves in rising vortex tempest
    VFX_GRANULAR_PRESET_FROST_SHARD_BLIZZARD,  // Hàn Băng Tuyết Bạo: snow powder + ice shard freezing jet
    VFX_GRANULAR_PRESET_EARTH_SHATTER_WAVE,    // Thổ Liệt Toái Thạch: mixed gravel, soil & twigs shockfront
    VFX_GRANULAR_PRESET_DESERT_SAND_TEMPEST,   // Cuồng Sa Bão Táp: sand + soil clods + gravel + dry twigs/leaves funnel
    VFX_GRANULAR_PRESET_AUTUMN_GALE_WHIRLWIND, // Thu Phong Lạc Diệp: dry/fresh leaves + twigs + soil whirlwind
    VFX_GRANULAR_PRESET_CRYSTAL_METAL_STORM,   // Kim Tinh Cuồng Phong: metal shards + crystal shards + gold-iron sand cyclone
    VFX_GRANULAR_PRESET_FROST_SNOW_FREE_DRIFT, // Tuyết Tự Do: airborne snow/ice tracers advected by the Wind force field (no DEM bed)
    VFX_GRANULAR_PRESET_COUNT
} VFX_GranularPreset;

// Motion and palette are independent. PRESET resolves the choreography from
// preset for source compatibility with designated and zero-initialized configs.
typedef enum {
    VFX_GRANULAR_MOTION_PRESET = 0,
    VFX_GRANULAR_ERUPTION,
    VFX_GRANULAR_SURGE,
    VFX_GRANULAR_VORTEX,
    VFX_GRANULAR_JET,
    VFX_GRANULAR_COLLAPSE,
    VFX_GRANULAR_PILLAR,
    VFX_GRANULAR_SWEEP,
    VFX_GRANULAR_CYCLONE,
    VFX_GRANULAR_MOTION_COUNT
} VFX_GranularMotion;

typedef struct VFX_GranularConfig {
    VFX_GranularPreset preset;
    int     materialId;        // GranularMaterialId
    int     grainCount;        // 1..4096, capped to available slots
    float   grainRadius;       // Physical grain radius in meters (0.015..0.09)
    float   spreadRadius;      // Initial cluster / nozzle radius in meters
    float   launchSpeed;       // Initial ejection speed (m/s)
    float   swirlSpeed;        // Vortex angular impulse (rad/s or m/s)
    float   lifetime;          // Settled mound persistence (s)
    float   dustIntensity;     // Coupled fine dust cloud intensity [0..1.5]
    Vector3 source;
    Vector3 target;
    // Generalized multi-material & multi-phase choreography fields (append-only)
    int     secondaryMaterialId; // Optional mixed material (e.g. twigs/petals/ice/soil)
    float   secondaryRatio;      // [0..0.5] fraction of grains using secondaryMaterialId
    float   bedRadius;           // Pre-scattered ground bed radius (m)
    float   chargeDuration;      // Phase 1 Qi gather anticipation duration (s)
    float   waveSpeed;           // Phase 2 travelling wavefront speed (m/s)
    int     tertiaryMaterialId;  // Optional 3rd debris material (e.g. gravel/leaves/crystal)
    float   tertiaryRatio;       // [0..0.35] fraction of grains using tertiaryMaterialId
    // ── Free airborne mode (append-only) ─────────────────────────────────────
    // airborneFree=false (legacy default): DEM grains — ground bed, contact
    //   collisions, charge/jet waves; grains settle and pile.
    // airborneFree=true: free tracers — CPU particles with NO bed, NO contact
    //   solver and NO ground-wave choreography. Each grain keeps only its
    //   authored launch velocity (along source->target), then moves freely:
    //   material airDrag decays it while windInfluence couples velocity to the
    //   Wind system field (macro wind + Wind_SpawnGust/Vortex/RadialBlast
    //   vorticles). Use for airborne matter (snow, petals, ash, spray) whose
    //   motion must read as carried by wind / sword displacement, not ballistics.
    //   grainCount is clamped to 512 in this mode (shared CPU particle pool).
    bool    airborneFree;
    bool    ringDistribution;    // Free mode: spawn on a ring/curtain around the source->target axis at spreadRadius; false = disc cluster biased toward source along the segment
    float   freeWindInfluence;   // Free mode: Wind coupling [0..1]; <=0 means 1.0 (full advection)
    VFX_GranularMotion motion;   // Ignored for free drift
    Vector3 inheritedVelocity;   // Added at birth, m/s in world space
    unsigned int seed;           // Nonzero for repeatable placement, zero varies per cast
    bool localOnly;              // Do not publish guides/vortices to other Motion receivers
} VFX_GranularConfig;

VFX_GranularConfig VFX_Granular_DefaultConfig(void);
VFX_GranularConfig VFX_Granular_FromPreset(VFX_GranularPreset preset);
// Single-material local secondary effect. No dust or published motion fields.
VFX_GranularConfig VFX_Granular_Make(VFX_GranularMotion motion, GranularMaterialId material, int count);
VFX_GranularConfig *VFX_Granular_GetLiveConfig(void);
void VFX_Granular_ApplyPreset(VFX_GranularConfig *cfg, VFX_GranularPreset preset);
int VFX_Granular_GetParams(VFX_GranularConfig *cfg, VFX_ParamDef *outParams, int maxParams);
const char *VFX_GranularPreset_Name(VFX_GranularPreset preset);
// 0 = rejected, positive = independent DEM handle, -1 = fire-and-forget
// airborne particles. Shared DEM contacts and spatial waves affect nearby grains.
// Kill stops the owned grains, waves and guide. Already emitted dust/tracers expire.
int VFX_ComposeGranular(Vector3 pos, VFX_GranularPreset preset);
int VFX_ComposeGranularEx(Vector3 source, Vector3 target, const VFX_GranularConfig *cfg);
void VFX_KillGranular(int handle);

// Legacy source spellings. New callers use Granular Flow.
#define VFX_GranularSandConfig VFX_GranularConfig
#define VFX_GranularSand_DefaultConfig VFX_Granular_DefaultConfig
#define VFX_GranularSand_GetLiveConfig VFX_Granular_GetLiveConfig
#define VFX_GranularSand_ApplyPreset VFX_Granular_ApplyPreset
#define VFX_GranularSand_GetParams VFX_Granular_GetParams
#define VFX_GranularSandPreset_Name VFX_GranularPreset_Name
#define VFX_ComposeGranularSand VFX_ComposeGranular
#define VFX_ComposeGranularSandEx VFX_ComposeGranularEx
#define VFX_KillGranularSand VFX_KillGranular

// ── Cohesive Volumetric Sand / Dust Funnel (Core Funnel + Shear Veil + Ground Skirt) ──
typedef struct VFX_SandFunnelConfig {
    float baseRadiusM;   // Narrow waist / foot radius (m)
    float topRadiusM;    // Upper anvil crown radius (m)
    float heightM;       // Total funnel column height (m)
    float skirtRadiusM;  // Ground-sweeping scouring dust skirt radius (m)
    float swayAmpM;      // Dual-harmonic sinuous spine sway amplitude (m)
    float spinSpeed;     // Helical wind curtain rotation speed
    float opacity;       // Master alpha opacity [0..1]
    float durationSec;   // 0 = caller-controlled until Stop/Kill
    // Appended fields (0 = legacy smooth crown / co-rotating layers).
    float scallopM;      // Crown-lip angular wave amplitude (m); 0 = smooth anvil crown
    float scallopFreq;   // Crown-lip angular frequency (lobes around); <=0.5 defaults to 8
    float counterSpin01; // 0..1: blends the inner core layer to counter-rotation (Taiji vortex read)
} VFX_SandFunnelConfig;

VFX_SandFunnelConfig VFX_SandFunnel_DefaultConfig(void);
void VFX_SandFunnel_Warmup(void);
int  VFX_ComposeSandFunnel(Vector3 basePos, VC_MaterialId matId, const VFX_SandFunnelConfig *cfg);
void VFX_SandFunnel_UpdateState(int handle, Vector3 basePos, Vector3 velocity,
                                float power01, float implosion01);
void VFX_SandFunnel_Stop(int handle);
void VFX_KillSandFunnel(int handle);

// ── GENERALIZED GUIDED LIQUID SYSTEM (HỆ THỦY: DẪN LỰC THỦY QUÁI) ───────────
typedef enum {
    VFX_LIQUID_PRESET_CUSTOM = 0,
    VFX_LIQUID_PRESET_WATER_ORB,      // Cohesive guided water orb with ballistic arc & splash crown
    VFX_LIQUID_PRESET_TORRENT_JET,    // High-pressure piercing water jet torrent & whirlpool drill
    VFX_LIQUID_PRESET_VORTEX_DRAGON,  // Double-helix corkscrew water dragon into maelstrom
    VFX_LIQUID_PRESET_ORBITAL_DELUGE, // Converging ring overhead lobbed into crashing deluge cascade
    VFX_LIQUID_PRESET_SPRING_GUSH,    // Artesian ground geyser erupting upward into splash crown
    VFX_LIQUID_PRESET_WHIP_LASH,      // Serpentine undulating water whip lash
    VFX_LIQUID_PRESET_LOTUS_BURST,    // Homing water lotus orb detonating in radial shockwave burst
    VFX_LIQUID_PRESET_COUNT
} VFX_GuidedLiquidPreset;

typedef enum {
    VFX_LIQUID_SPAWN_BURST = 0,       // Instant simultaneous cluster ejection from cast socket
    VFX_LIQUID_SPAWN_STREAM,          // Staggered continuous fluid jet emitted sequentially over time
    VFX_LIQUID_SPAWN_SURROUND_RING,   // 360-degree perimeter ring welling up around caster before launch
    VFX_LIQUID_SPAWN_ORBITAL_CONVERGE,// Satellite droplets spiraling inward into core before slingshot launch
    VFX_LIQUID_SPAWN_GROUND_GUSH,     // Artesian geyser erupting vertically from ground before accelerating
    VFX_LIQUID_SPAWN_CONE_SPRAY,      // Directional nozzle fan spray expanding outward
    VFX_LIQUID_SPAWN_COUNT
} VFX_LiquidSpawnMode;

typedef enum {
    VFX_LIQUID_SHAPE_SPHERE = 0,      // Uniform volume sphere cluster
    VFX_LIQUID_SHAPE_RING,            // Toroidal perimeter ring / donut
    VFX_LIQUID_SHAPE_CYLINDER,        // Vertical water column / cylinder
    VFX_LIQUID_SHAPE_HELIX,           // Double-helix spiral strand
    VFX_LIQUID_SHAPE_DISC,            // Flat circular planar disc
    VFX_LIQUID_SHAPE_COUNT
} VFX_LiquidEmissionShape;

typedef enum {
    VFX_LIQUID_TRAJ_PARABOLIC_ARC = 0,// Ballistic parabolic arc with authored apex height
    VFX_LIQUID_TRAJ_GUIDED_HOMING,    // Dynamic tracking homing curve tracking target position
    VFX_LIQUID_TRAJ_SPIRAL_CORKSCREW, // Helical corkscrew swirl around trajectory axis
    VFX_LIQUID_TRAJ_HIGH_CATAPULT,    // Steep mortar catapult lob with high altitude and plunge
    VFX_LIQUID_TRAJ_JET_STREAM,       // High-velocity straight piercing beam torrent
    VFX_LIQUID_TRAJ_SERPENTINE_WAVE,  // Undulating sinusoidal transverse water serpent
    VFX_LIQUID_TRAJ_COUNT
} VFX_LiquidTrajectoryMode;

typedef enum {
    VFX_LIQUID_IMPACT_SPLASH_CROWN = 0,// Worthington splash crown with radial projectile droplets
    VFX_LIQUID_IMPACT_EXPANDING_PUDDLE,// Spreading ground water puddle with Fresnel reflection & normal waves
    VFX_LIQUID_IMPACT_VORTEX_MAELSTROM,// Swirling centrifugal maelstrom whirlpool at target location
    VFX_LIQUID_IMPACT_EXPLOSIVE_BURST, // High-pressure radial hydraulic shockwave burst + vapor cloud
    VFX_LIQUID_IMPACT_DELUGE_CASCADE,  // Vertical downward rain deluge and cascading ripple pool
    VFX_LIQUID_IMPACT_PIERCING_DRILL,  // Continuous high-velocity whirlpool drill eroding ground
    VFX_LIQUID_IMPACT_COUNT
} VFX_LiquidImpactMode;

typedef enum {
    VFX_LIQUID_BACKEND_METABALL3D = 0,// Analytical 3D true metaball raymarching with Beer-Lambert absorption
    VFX_LIQUID_BACKEND_SSF,           // Screen Space Fluid depth reconstruction with shimmer waves
    VFX_LIQUID_BACKEND_HYBRID,        // 3D Metaball core body + SSF splash/satellite droplets
    VFX_LIQUID_BACKEND_MESH,          // Sculpted refractive 3D LiquidMesh tubes/jets/crowns + LiquidDroplets
    VFX_LIQUID_BACKEND_COUNT
} VFX_LiquidRenderBackend;

typedef struct VFX_GuidedLiquidConfig {
    VFX_GuidedLiquidPreset preset;
    VFX_LiquidSpawnMode spawnMode;
    VFX_LiquidEmissionShape emissionShape;
    VFX_LiquidTrajectoryMode trajectoryMode;
    VFX_LiquidImpactMode impactMode;
    VFX_LiquidRenderBackend renderBackend;
    int liquidProfile; // LiquidMotionProfile: 0=Water, 1=Poison, 2=Mud, 3=Lava, 4=Metal

    // Phase 1: Emission & Shape
    int particleCount;          // 4 to 96 fluid droplets/blobs
    float emissionRadius;       // Outer radius of emission shape in meters (0.05 to 5.0m)
    float emissionInnerRadius;  // Inner donut radius for ring shape (0.0 to 4.0m)
    float coneAngleDeg;         // Fan/cone spread angle in degrees (5 to 90)
    float dropletRadius;        // Base droplet radius in meters (0.04 to 0.60m)
    float blobVariation;        // Size variation across particles (0.0 to 0.8)
    float emergeDuration;       // Gather/charge duration in seconds (0.0 to 3.0s)
    float hoverDuration;        // Hold/swirl duration before launch (0.0 to 2.0s)
    float launchStaggerDelay;   // Sequential release cadence (0.0s = volley, >0 = stream)

    // Phase 2: Guiding Forces & Flight
    Vector3 source;             // Origin point
    Vector3 target;             // Target destination
    float travelSpeed;          // Velocity in m/s (3.0 to 50.0)
    float arcHeight;            // Ballistic arc apex in meters (0.0 to 15.0m)
    float arcVariation;         // Height variance across particles (0.0 to 1.0)
    float guideRadius;          // Influence radius of guiding motion field (m)
    float pullForceN;           // Force pulling particles towards guide (0.1 to 10.0 N)
    float forwardForceN;        // Forward thrust along trajectory (0.05 to 5.0 N)
    float swirlSpeed;           // Helical vortex swirl velocity (rad/s, 0.0 to 25.0)
    float turbulenceSpeed;      // Curl noise turbulence speed (m/s, 0.0 to 8.0)
    float fluidDrag;            // Viscous medium drag (0.1 to 5.0)
    float gravityScale;         // Real-world gravity multiplier (g * 9.81 m/s2)
    bool emitMistTrail;         // Shed water vapor/mist motes along flight path
    bool emitQiRibbon;          // Trailing atmospheric water Qi streamer
    float ribbonWidth;          // Ribbon strip width in meters

    // Phase 3: Impact & Aftermath
    int splashDropletCount;     // Secondary bouncing splash droplets (0 to 48)
    float splashVelocity;       // Radial splash droplet velocity (m/s)
    float wetRadius;            // Expanding wet moisture radius (0.0 to 6.0m)
    float wetDuration;          // Wet moisture persistence / drying duration (seconds)
    float puddleRadius;         // Deprecated alias for wetRadius
    float puddleDuration;       // Deprecated alias for wetDuration
    bool impactCrown;           // Worthington splash crown fluid geometry
    bool impactShockRing;       // Radial ground wave shock ring
    bool impactDecal;           // Deprecated
    float impactMistRadius;     // Water vapor cloud puff radius (m)
    float impactShake;          // Camera shake trauma intensity (0.0 to 1.0)
    float windBlastRadius;      // Radial wind blast flattening grass/foliage (m)

    // Optics & Appearance
    Color liquidBodyColor;      // Deep fluid albedo (Beer-Lambert core)
    Color liquidGlowColor;      // Specular rim / Qi glow
    Color liquidFoamColor;      // Foam / highlight horizon reflection
    float ior;                  // Index of refraction (1.333 for water)
    float specularPower;        // Dual-lobe specular glint sharpness
    float foamAmount;           // Foam gain along turbulent boundaries
    float threshold;            // Metaball field potential surface threshold

    // Physical medium (SI). Zero keeps the measured value for `liquidProfile`,
    // so a new liquid is authored as density / viscosity / surface tension and
    // every derived behaviour (drag, deformation damping, atomisation, puddle
    // spreading) follows instead of being tuned per effect.
    float mediumDensityKgM3;      // 0 = profile default (water 998.2)
    float mediumViscosityPaS;     // 0 = profile default (water 1.002e-3)
    float mediumSurfaceTensionNm; // 0 = profile default (water 0.0728)
    float cohesionScale;          // 0 = 1.0; multiplies the binding actuator
} VFX_GuidedLiquidConfig;

VFX_GuidedLiquidConfig  VFX_GuidedLiquid_DefaultConfig(void);
VFX_GuidedLiquidConfig *VFX_GuidedLiquid_GetLiveConfig(void);
void                    VFX_GuidedLiquid_ApplyPreset(VFX_GuidedLiquidConfig *cfg, VFX_GuidedLiquidPreset preset);
int                     VFX_GuidedLiquid_GetParams(VFX_GuidedLiquidConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                     VFX_ComposeGuidedLiquid(const VFX_GuidedLiquidConfig *cfg);
int                     VFX_ComposeGuidedLiquidEx(Vector3 source, Vector3 target, const VFX_GuidedLiquidConfig *cfg);
/* One-call skill integration: apply a named preset, then fire it between two
 * world points. `scale` multiplies every spatial dimension (emission radius,
 * guide radius, droplet size, arc, puddle, mist, wind) and takes the square
 * root of travel speed, so a 2x skill reads as the same motion, larger and
 * slower, instead of a different effect. scale <= 0 means 1.0. */
int                     VFX_ComposeGuidedLiquidPreset(Vector3 source, Vector3 target,
                                                      VFX_GuidedLiquidPreset preset);
int                     VFX_ComposeGuidedLiquidScaled(Vector3 source, Vector3 target,
                                                      VFX_GuidedLiquidPreset preset, float scale);
VFX_GuidedLiquidConfig  VFX_GuidedLiquid_PresetConfig(VFX_GuidedLiquidPreset preset);
void                    VFX_KillGuidedLiquid(int handle);
const char             *VFX_GuidedLiquidPreset_Name(VFX_GuidedLiquidPreset preset);
const char             *VFX_LiquidSpawnMode_Name(VFX_LiquidSpawnMode mode);
const char             *VFX_LiquidEmissionShape_Name(VFX_LiquidEmissionShape shape);
const char             *VFX_LiquidTrajectory_Name(VFX_LiquidTrajectoryMode traj);
const char             *VFX_LiquidImpact_Name(VFX_LiquidImpactMode impact);
const char             *VFX_LiquidBackend_Name(VFX_LiquidRenderBackend backend);
bool                    VFX_GuidedLiquid_IsAnyActive(void);
void                    VC_GuidedLiquid_Update(float dt);
void                    VC_GuidedLiquid_Draw3D(Camera3D cam);
void                    VC_GuidedLiquid_SubmitSurface(void);
void                    VC_GuidedLiquid_DrawShadowPass(void);
void                    VC_GuidedLiquid_DrawRefraction(Camera3D cam);

// ── Water Dragon (Thủy Long Trảm — Sculpted Liquid Dragon + Splash Crown) ────
typedef enum {
    VFX_WATER_DRAGON_PRESET_THUY_LONG_TRAM = 0, // Balanced serpentine charge -> surge -> splash crown
    VFX_WATER_DRAGON_PRESET_XUAT_HAI,           // Towering high-arch surge & heavy impact geyser
    VFX_WATER_DRAGON_PRESET_DU_LONG,            // Fast low-skimming wake strike across water
    VFX_WATER_DRAGON_PRESET_COUNT
} VFX_WaterDragonPreset;

typedef struct VFX_WaterDragonConfig {
    Vector3 source;
    Vector3 target;
    float travelSpeed;      // Velocity in m/s (4.0 to 24.0)
    float bodyRadius;       // Water stream radius in meters (0.18 to 0.85m)
    float arcHeight;        // Ballistic arc apex in meters (0.3 to 5.0m)
    float swimFrequency;    // Serpentine swimming undulation frequency (3.0 to 20.0 rad/s)
    float swimAmplitude;    // S-curve wave lateral amplitude in meters (0.1 to 1.5m)
    float headScale;        // 3D Dragon mesh scale multiplier (0.5 to 2.2)
    float spiralSpeed;      // Helical tendril spin rate (4.0 to 30.0 rad/s)
    float spiralRadius;     // Helical tendril coil radius (0.3 to 2.0m)
    Color waterBodyColor;   // Deep water marine-teal body
    Color waterGlowColor;   // Shallow jade-aqua sheen & light
    Color waterFoamColor;   // Crest foam highlight
    float puddleRadius;     // Ground impact splash radius (1.2 to 6.0m)
    float puddleDuration;   // Impact splash duration (seconds)
    bool impactGeyser;      // Arching ballistic jets & dual torn splash crowns
    bool impactDecal;       // Wet splash ground decal
    // Append-only fields for the sculpted liquid dragon system
    VFX_WaterDragonPreset preset;
    float chargeDuration;   // Pre-launch gathering water swirl (seconds)
    bool useDragonMesh;     // Render GPU-skinned dragon_v12_gold.glb in LIQUID_WATER style
    int filamentCount;      // Number of spiraling peeling liquid filaments (0..12)
    float dropletScale;     // Scale multiplier for shedding & impact water droplets
} VFX_WaterDragonConfig;

const char            *VFX_WaterDragonPreset_Name(VFX_WaterDragonPreset preset);
VFX_WaterDragonConfig  VFX_WaterDragon_DefaultConfig(void);
void                   VFX_WaterDragon_ApplyPreset(VFX_WaterDragonConfig *cfg, VFX_WaterDragonPreset preset);
VFX_WaterDragonConfig *VFX_WaterDragon_GetLiveConfig(void);
int                    VFX_WaterDragon_GetParams(VFX_WaterDragonConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                    VFX_ComposeWaterDragon(const VFX_WaterDragonConfig *cfg);
int                    VFX_ComposeWaterDragonEx(Vector3 source, Vector3 target, const VFX_WaterDragonConfig *cfg);
void                   VFX_KillWaterDragon(int handle);
bool                   VFX_WaterDragon_IsAnyActive(void);
void                   VC_WaterDragon_Update(float dt);
void                   VC_WaterDragon_Draw3D(Camera3D cam);
void                   VC_WaterDragon_DrawRefraction(Camera3D cam);

// ── Water Splash & Wave Slash (Thủy Hoa / Thủy Trảm Sóng Nước) ───────────────
typedef enum {
    VFX_WATER_SPLASH_IMPACT_CROWN = 0, // Layered Worthington crown + ballistic tongues (any surface normal)
    VFX_WATER_SPLASH_ARC_SLASH,        // Sculpted 3D double-curved refractive water blade arc (any 3D plane/roll)
    VFX_WATER_SPLASH_DIRECTIONAL_SURGE,// Forward-blasting asymmetric splash fan + leaping surge tongues
    VFX_WATER_SPLASH_WALL_IMPACT,      // Angled/vertical surface radial splash sheet flaring along surfaceNormal
    VFX_WATER_SPLASH_GEYSER,           // Sustained erupting vertical liquid column + pulsing collar crown
    VFX_WATER_SPLASH_PLUNGE,           // Fast compact wading/entry splash + double map-water ripple
    VFX_WATER_SPLASH_PRESET_COUNT
} VFX_WaterSplashPreset;

typedef struct VFX_WaterSplashConfig {
    VFX_WaterSplashPreset preset;
    Vector3 position;
    Vector3 direction;
    Vector3 surfaceNormal;   // Arbitrary 3D surface/slash-plane normal (default +Y)
    float rollDeg;           // Tilt slash/splash plane around direction (-180..180 deg)
    float arcSpanDeg;        // Angular span (35..360 deg; <360 = directional fan / slash arc)
    float radius;
    float intensity;
    float duration;
    int dropletCount;        // Lightweight accent rim beads when accentDroplets is enabled
    int jetCount;
    float dropletScale;
    float crownHeight;
    float sheetThickness;    // 3D volumetric thickness for slash wave blade (meters)
    int crownLayers;         // 1 or 2 concentric crown skirts
    bool includeMist;
    bool includeCrown;
    bool includeSlashWave;   // Render sculpted 3D double-curved crescent water slash wave
    bool accentDroplets;     // Lightweight optional rim spray (full droplet VFX is WATER DROPLETS)
    bool rippleOnWater;
    Color deepColor;
    Color shallowColor;
    Color foamColor;
} VFX_WaterSplashConfig;

const char            *VFX_WaterSplashPreset_Name(VFX_WaterSplashPreset preset);
VFX_WaterSplashConfig  VFX_WaterSplash_DefaultConfig(void);
void                   VFX_WaterSplash_ApplyPreset(VFX_WaterSplashConfig *cfg, VFX_WaterSplashPreset preset);
VFX_WaterSplashConfig *VFX_WaterSplash_GetLiveConfig(void);
int                    VFX_WaterSplash_GetParams(VFX_WaterSplashConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                    VFX_ComposeWaterSplash(const VFX_WaterSplashConfig *cfg);
int                    VFX_ComposeWaterSplashEx(Vector3 position, Vector3 direction, const VFX_WaterSplashConfig *cfg);
int                    VFX_ComposeWaterSplashOriented(Vector3 position, Vector3 direction, Vector3 surfaceNormal, const VFX_WaterSplashConfig *cfg);
void                   VFX_KillWaterSplash(int handle);
bool                   VFX_WaterSplash_IsAnyActive(void);
void                   VC_WaterSplash_Update(float dt);
void                   VC_WaterSplash_Draw3D(Camera3D cam);
void                   VC_WaterSplash_DrawRefraction(Camera3D cam);
void                   VC_WaterSplash_DrawShadowPass(void);

// Universal character-to-water interaction (Open World, Arena, Sandbox — all maps).
// Drives swept-segment plunge splashes (Lagrangian crown + rebound jet + rim pinch-off),
// takeoff water bursts, spatially-spaced wading/swimming/dashing V-wakes & spray droplets,
// idle treading ripples, soft water contact shadow, and MapManager_SetWaterInteractor.
void                   VFX_WaterContact_Reset(void);
void                   VFX_WaterContact_Update(int slot, Vector3 pos, Vector3 vel, float radius,
                                               bool jumpedFromWater, bool dashing, float dt);

// ── Water Droplets (Thủy Châu Phi Tiễn / Hạt Nước Văng) ─────────────────────
typedef enum {
    VFX_WATER_DROPLETS_RADIAL_BURST = 0,  // 360-deg spherical/hemispherical drop explosion
    VFX_WATER_DROPLETS_DIRECTIONAL_SPRAY, // Focused cone spray along any 3D direction
    VFX_WATER_DROPLETS_SLASH_WHIP,        // Centrifugal planar arc of teardrops & streaks at any roll angle
    VFX_WATER_DROPLETS_MIST_CASCADE,      // Continuous waterfall/fountain spray & fine wind-drifting mist
    VFX_WATER_DROPLETS_VORTEX_SWIRL,      // Helical orbiting droplets & foam flecks around any 3D axis
    VFX_WATER_DROPLETS_RAIN_CURTAIN,      // Falling sunlit raindrops & eave drips with ground bounce
    VFX_WATER_DROPLETS_RICOCHET,          // Angled wall/cliff/shield splashback along planeNormal
    VFX_WATER_DROPLETS_PRESET_COUNT
} VFX_WaterDropletsPreset;

typedef struct VFX_WaterDropletsConfig {
    VFX_WaterDropletsPreset preset;
    int emissionShape;      // LiquidDropletEmitShape (0..5)
    Vector3 position;
    Vector3 direction;
    Vector3 planeNormal;    // Arbitrary 3D plane/surface normal (default +Y)
    float rollDeg;          // Plane roll angle around direction (-180..180 deg)
    float arcSpanDeg;       // Arc span for slash fan (20..360 deg)
    float spreadDeg;        // Cone/elevation spread half-angle (deg)
    float emitRadius;       // Spawn disc/ring/vortex radius (m)
    float lineLength;       // Curtain segment length (m)
    bool continuous;        // Sustained emitter vs one-shot burst
    float duration;
    float emitRate;         // Droplets/sec when continuous
    int beadCount;          // Initial burst droplet count
    float speedMin;
    float speedMax;
    float liftSpeed;
    float dropletScale;
    float gravity;
    float drag;
    float bounce;           // Solid ground bounce restitution (0..0.65)
    float windInfluence;    // 0..1 world wind advection
    bool includeMist;
    bool includeFoam;
    bool includeStreaks;
    bool rippleOnWater;
} VFX_WaterDropletsConfig;

const char              *VFX_WaterDropletsPreset_Name(VFX_WaterDropletsPreset preset);
VFX_WaterDropletsConfig  VFX_WaterDroplets_DefaultConfig(void);
void                     VFX_WaterDroplets_ApplyPreset(VFX_WaterDropletsConfig *cfg, VFX_WaterDropletsPreset preset);
VFX_WaterDropletsConfig *VFX_WaterDroplets_GetLiveConfig(void);
int                      VFX_WaterDroplets_GetParams(VFX_WaterDropletsConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                      VFX_ComposeWaterDroplets(const VFX_WaterDropletsConfig *cfg);
int                      VFX_ComposeWaterDropletsEx(Vector3 position, Vector3 direction, Vector3 planeNormal, const VFX_WaterDropletsConfig *cfg);
void                     VFX_KillWaterDroplets(int handle);
bool                     VFX_WaterDroplets_IsAnyActive(void);
void                     VC_WaterDroplets_Update(float dt);
void                     VC_WaterDroplets_Draw3D(Camera3D cam);

// ── Tsunami SWE & ATLA Hydro-Manifold (Thủy Triều & Thủy Pháp Sóng Nông) ─────
typedef enum {
    VFX_TSUNAMI_TIDAL_WAVE = 0,       // Surging curling wall advancing along source -> target
    VFX_TSUNAMI_RADIAL_DELUGE,        // 360-degree expanding flood ring from source
    VFX_TSUNAMI_TWIN_TIDAL,           // Twin converging side waves clashing at target
    VFX_TSUNAMI_ATLA_TAI_CHI_WHIP,    // Skill 1: Thai Cuc Thuy Tien (Coiling & snapping water whip)
    VFX_TSUNAMI_ATLA_ORBITAL_CHAKRAM, // Skill 2: Thien Khong Thuy Hoan (Tilted 3D torus chakram)
    VFX_TSUNAMI_ATLA_WATER_SPOUT,     // Skill 3: Ton Su Thuy Long Quyen (Helical water cyclone)
    VFX_TSUNAMI_ATLA_OCTOPUS_FORM,    // Skill 4: Bat Xuc Thuy Hinh (8-tentacle octopus form)
    VFX_TSUNAMI_ATLA_CURLING_WAVE,    // Skill 5: Cuong Dao Quyen Vu (Overhanging curling wave)
    VFX_TSUNAMI_ATLA_TRIPLE_DISCS,    // Skill 6: Lien Hoan Thuy Luan (3 razor water discs)
    VFX_TSUNAMI_ATLA_TWIN_WHIPS,      // Skill 7: Song Tien Toan Phong (Twin horizontal spinning whips)
    VFX_TSUNAMI_ATLA_AVATAR_STATE,    // Skill 8: Thai Cuc Avatar State (Orb + Ring + Whip)
    VFX_TSUNAMI_ATLA_GLACIAL_SURGE,   // Cryo 1: Surging wave flash-freezes into glacial wall
    VFX_TSUNAMI_ATLA_FROZEN_OCTOPUS,  // Cryo 2: 8 water tentacles freeze into icy cage
    VFX_TSUNAMI_PATTERN_COUNT
} VFX_TsunamiPattern;

typedef enum {
    VFX_TSUNAMI_PRESET_CUSTOM = 0,
    VFX_TSUNAMI_PRESET_TIDAL_SURGE,     // Classic curling crescent tsunami wave
    VFX_TSUNAMI_PRESET_TWIN_PINCER,     // Twin converging side waves clashing at target
    VFX_TSUNAMI_PRESET_RADIAL_FLOOD,    // 360-degree expanding flood ring
    VFX_TSUNAMI_PRESET_SWIFT_FLASH,     // Fast low-profile river dash wave
    VFX_TSUNAMI_PRESET_ABYSSAL_WALL,    // Towering deep-jade tidal wall
    VFX_TSUNAMI_PRESET_TAI_CHI_WHIP,    // ATLA Skill 1: Thai Cuc Thuy Tien
    VFX_TSUNAMI_PRESET_ORBITAL_CHAKRAM, // ATLA Skill 2: Thien Khong Thuy Hoan
    VFX_TSUNAMI_PRESET_WATER_SPOUT,     // ATLA Skill 3: Ton Su Thuy Long Quyen
    VFX_TSUNAMI_PRESET_OCTOPUS_FORM,    // ATLA Skill 4: Bat Xuc Thuy Hinh
    VFX_TSUNAMI_PRESET_CURLING_WAVE,    // ATLA Skill 5: Cuong Dao Quyen Vu
    VFX_TSUNAMI_PRESET_TRIPLE_DISCS,    // ATLA Skill 6: Lien Hoan Thuy Luan
    VFX_TSUNAMI_PRESET_TWIN_WHIPS,      // ATLA Skill 7: Song Tien Toan Phong
    VFX_TSUNAMI_PRESET_AVATAR_STATE,    // ATLA Skill 8: Thai Cuc Avatar State
    VFX_TSUNAMI_PRESET_GLACIAL_SURGE,   // ATLA Cryo 1: Han Bang Thuy Trieu
    VFX_TSUNAMI_PRESET_FROZEN_OCTOPUS,  // ATLA Cryo 2: Bang Xuc Han Nguc
    VFX_TSUNAMI_PRESET_COUNT
} VFX_TsunamiPreset;

typedef struct VFX_TsunamiConfig {
    VFX_TsunamiPreset preset;
    VFX_TsunamiPattern pattern;
    Vector3 source;
    Vector3 target;
    float waveHeight;       // Peak wave height in meters (0.8 to 4.5m)
    float waveSpeed;        // Propagation speed in m/s (3.0 to 16.0m/s)
    float width;            // Lateral wave width in meters (4.0 to 20.0m)
    float length;           // Run-up length in meters (6.0 to 24.0m)
    float duration;         // Total lifetime in seconds (1.5 to 6.0s)
    float curlIntensity;    // Breaking-crest overhang intensity (0.0 to 1.5)
    float drag;             // Bed friction drag (0.1 to 2.5)
    bool emitCrestSpray;    // Emit SSF breaking-crest spray droplets
    bool emitWetGround;     // Spawn ground-wetting / absorption marks
    Color deepColor;        // Deep water Beer-Lambert body color
    Color crestColor;       // Translucent sunlit crest jade-cyan
    Color foamColor;        // Breaking foam whitecap color
    float evaporation;      // Ground drainage/evaporation rate (0.02 to 0.65)
    float obstacleScale;    // Target obstacle bathymetry radius scale (0 = off, 0.5..1.8)
    float skillPower;       // Hydro-force emitter multiplier (0.6 to 2.0)
    int renderMode;         // 0: AAA Hydro-Combat, 1: Velocity & Foam, 2: Heightfield
    float cryoMode;         // 0.0: pure liquid, 1.0: flash-freeze into glacial ice & hoarfrost
} VFX_TsunamiConfig;

VFX_TsunamiConfig  VFX_Tsunami_DefaultConfig(void);
VFX_TsunamiConfig *VFX_Tsunami_GetLiveConfig(void);
void               VFX_Tsunami_ApplyPreset(VFX_TsunamiConfig *cfg, VFX_TsunamiPreset preset);
VFX_TsunamiConfig  VFX_Tsunami_Preset(VFX_TsunamiPreset preset);
int                VFX_Tsunami_GetParams(VFX_TsunamiConfig *cfg, VFX_ParamDef *outParams, int maxParams);
const char        *VFX_TsunamiPattern_Name(VFX_TsunamiPattern pattern);
const char        *VFX_TsunamiPreset_Name(VFX_TsunamiPreset preset);
int                VFX_ComposeTsunami(const VFX_TsunamiConfig *cfg);
int                VFX_ComposeTsunamiEx(Vector3 source, Vector3 target, const VFX_TsunamiConfig *cfg);
void               VFX_KillTsunami(int handle);
bool               VFX_Tsunami_IsAnyActive(void);
void               VC_Tsunami_Update(float dt);
void               VC_Tsunami_Draw3D(Camera3D cam);
void               VC_Tsunami_SubmitSurface(void);
void               VC_Tsunami_DrawShadowPass(void);

// ── Mist, Steam, Cold Frost Vapor & Blizzard System (Vụ Khí / Hàn Khí) ──────
typedef enum {
    VFX_MIST_PRESET_RIVER_SHROUD = 0,  // Sương Ẩn Giang Hồ: silky ground mist + god-rays + dew motes
    VFX_MIST_PRESET_STEAM_GEYSER,      // Nhiệt Thủy Hơi Nước: buoyant rising hot steam plume
    VFX_MIST_PRESET_FROST_BREATH,      // Hàn Khí Xung Kích: directional sub-zero frost cone jet
    VFX_MIST_PRESET_CRYO_AURA,         // Hàn Băng Hộ Thể: heavy katabatic ground-hugging cold mist
    VFX_MIST_PRESET_BLIZZARD_VORTEX,   // Tuyết Vũ Hàn Phong: swirling snow & freezing fog cyclone
    VFX_MIST_PRESET_PHASE_STEAM_BURST, // Thủy Hỏa Hóa Vụ: explosive flash-evaporation steam ring
    VFX_MIST_PRESET_VENOM_SHROUD,      // Độc Vụ Trùng Trùng: low-altitude creeping dark-jade poison mist
    VFX_MIST_PRESET_COUNT
} VFX_MistVeilPreset;

typedef struct VFX_MistVeilConfig {
    VFX_MistVeilPreset preset;
    VC_MaterialId matId;
    float radius;
    float duration;
    float density;          // 0.3 to 2.0
    float buoyancy;         // -0.5 (katabatic sink) to +2.5 (hot steam rise) m/s
    float swirlSpeed;       // Tangential vortex speed (rad/s)
    float jetSpeed;         // Forward directional speed for Frost Breath (m/s)
    float snowDensity;      // Ice/snow mote ratio (0.0 to 1.0)
    bool  volumetricFog;    // Spawn 3D FogVolume_SpawnTransient for god-rays
} VFX_MistVeilConfig;

VFX_MistVeilConfig  VFX_MistVeil_DefaultConfig(void);
VFX_MistVeilConfig *VFX_MistVeil_GetLiveConfig(void);
void                VFX_MistVeil_ApplyPreset(VFX_MistVeilConfig *cfg, VFX_MistVeilPreset preset);
int                 VFX_MistVeil_GetParams(VFX_MistVeilConfig *cfg, VFX_ParamDef *outParams, int maxParams);
const char         *VFX_MistVeilPreset_Name(VFX_MistVeilPreset preset);
void                VFX_ComposeMistVeilConfig(Vector3 source, Vector3 target, const VFX_MistVeilConfig *cfg);

// ── Particle-Driven Cold Airflow / Hàn Khí System ───────────────────────────
// Pure-particle, zero-raymarch, zero-ribbon cold airflow primitive driven by a
// single 8x8 dust-puff flipbook (VFX_SURFACE_SMOKE_PUFF_LIGHT_NIAGARA + BC5 normal):
//   1. Braided velocity-sheared core filaments (eliminates discrete beads)
//   2. Billowing volumetric mist shoulders (normal-lit white frost depth)
//   3. Katabatic ground-crawling cold fog (heavy downward sink + floor slide)
//   4. Spatially distributed curl-fluttering white snowflakes (zero clumping)
typedef enum VFX_ColdAirflowMode {
    VFX_COLD_AIRFLOW_MODE_PATH_STREAM = 0,  // Braided helical cold-air stream along source -> target / pathPoints
    VFX_COLD_AIRFLOW_MODE_ARC_SWEEP,        // Sweeping crescent fan of sheared cold vapor across an angular arc
    VFX_COLD_AIRFLOW_MODE_VORTEX_CONVERGE,  // 360-deg inward-spiralling cold cyclone hugging the ground
    VFX_COLD_AIRFLOW_MODE_VORTEX_ORBIT,     // Orbiting white cold-mist halo wrapping around a caster or point
    VFX_COLD_AIRFLOW_MODE_RADIAL_BLOOM,     // Radial burst that sinks katabatically and creeps across terrain
    VFX_COLD_AIRFLOW_MODE_LIMB_WAKE,        // Continuous caller-updated socket stream (hands / feet / weapons)
    VFX_COLD_AIRFLOW_MODE_COUNT
} VFX_ColdAirflowMode;

typedef enum VFX_ColdAirflowPreset {
    VFX_COLD_AIRFLOW_PRESET_PALM_CURRENT = 0,   // Hàn Lưu: braided forward cold-air river (PATH_STREAM)
    VFX_COLD_AIRFLOW_PRESET_CRESCENT_SWEEP,     // Phất Tuyết: sweeping diagonal crescent mist + snow (ARC_SWEEP)
    VFX_COLD_AIRFLOW_PRESET_FROST_CYCLONE,      // Hồi Phong: 360-deg converging cold vortex (VORTEX_CONVERGE)
    VFX_COLD_AIRFLOW_PRESET_MOON_HALO,          // Bão Nguyệt: serene orbiting cold-mist halo (VORTEX_ORBIT)
    VFX_COLD_AIRFLOW_PRESET_EARTH_SLAM_BLOOM,   // Hợp Ấn: heavy katabatic floor-crawling blast (RADIAL_BLOOM)
    VFX_COLD_AIRFLOW_PRESET_LIMB_STREAM,        // Thủ Pháp: continuous hand/foot cold-vapor wake (LIMB_WAKE)
    VFX_COLD_AIRFLOW_PRESET_COUNT
} VFX_ColdAirflowPreset;

typedef struct VFX_ColdAirflowConfig {
    VFX_ColdAirflowPreset  preset;
    VFX_ColdAirflowMode    mode;

    // Endpoints / Curved Spine (world meters)
    Vector3 source;
    Vector3 target;
    Vector3 forward;                // Optional heading axis for ARC_SWEEP (zero derives from target - source)
    Vector3 pathPoints[16];         // Optional curved waypoints (>= 2 overrides straight source -> target)
    int     pathPointCount;

    // Spatial Geometry (meters & degrees)
    float   radius;                 // Stream tube radius (PATH) or ring/sweep radius (ARC/VORTEX/BLOOM)
    float   strandRadius;           // Helical braid offset radius around spine (meters)
    float   arcSpanDeg;             // Angular sweep span for ARC_SWEEP (degrees, 30..360)
    int     strandCount;            // Braided helical filaments (1..3; default 2)
    float   helixTurns;             // Revolutions along path or per second for rings/vortices

    // Timing & Kinematics (seconds, m/s)
    float   emitDuration;           // Active emission window (seconds; <= 0 = caller-controlled for LIMB_WAKE)
    float   particleLifetime;       // Base puff lifetime (seconds)
    float   flowSpeed;              // Longitudinal stream / radial burst speed (m/s)
    float   swirlSpeed;             // Tangential swirl velocity (m/s)
    float   drag;                   // Air drag s^-1 (snap-to-hang deceleration)
    float   katabaticSink;          // Downward cold-air gravity acceleration (m/s^2, positive = sinks)
    float   stretchStrength;        // Velocity-aligned puff elongation (0.0..0.85)
    float   curlStrength;           // Divergence-free 3D curl turbulence gain

    // Particle Density & Layered Mix
    float   density;                // Master puff emission rate multiplier (0.25..2.5)
    float   puffRadius;             // Base puff quad radius (meters, 0.12..0.75)
    float   opacity;                // Peak puff alpha (0.15..0.85)
    float   shoulderRatio;          // [0..1] soft billowing isotropic puffs rolling off the sheared core
    float   katabaticRatio;         // [0..1] heavy floor-hugging ground-crawl mist layer
    float   snowRatio;              // [0..1] curl-fluttering spatially-distributed snowflakes

    // White-First Frost Palette (alpha=0 uses pure white + cool alabaster-silver shadow defaults)
    Color   tintColor;
    Color   shadowColor;
    float   backlitStrength;        // Forward Mie scattering rim gain (0..2.2)
    bool    collideGround;          // Let katabatic layer flatten & creep across terrain height
    bool    driveWindField;         // Couple a subtle matching Wind/MotionField wake when spawned
    int     seed;                   // Deterministic RNG seed (0 = auto-unique)
} VFX_ColdAirflowConfig;

VFX_ColdAirflowConfig  VFX_ColdAirflow_DefaultConfig(void);
VFX_ColdAirflowConfig *VFX_ColdAirflow_GetLiveConfig(void);
void                   VFX_ColdAirflow_ApplyPreset(VFX_ColdAirflowConfig *cfg, VFX_ColdAirflowPreset preset);
const char            *VFX_ColdAirflowMode_Name(VFX_ColdAirflowMode mode);
const char            *VFX_ColdAirflowPreset_Name(VFX_ColdAirflowPreset preset);
int                    VFX_ColdAirflow_GetParams(VFX_ColdAirflowConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                    VFX_ComposeColdAirflow(const VFX_ColdAirflowConfig *cfg);
void                   VFX_ColdAirflow_UpdateSocket(int handle, Vector3 pos, Vector3 vel);
void                   VFX_ColdAirflow_Stop(int handle);
void                   VFX_KillColdAirflow(int handle);
void                   VFX_ColdAirflow_KillAll(void);
int                    VC_ColdAirflow_GetActiveCount(void);
void                   VC_ColdAirflow_Update(float dt);

// ── Generalized Primary Crystal & Faceted Shatter (Ice, Gems, Metals) ────────
typedef enum {
    VFX_CRYSTAL_STYLE_ICE = 0,
    VFX_CRYSTAL_STYLE_JADE,
    VFX_CRYSTAL_STYLE_RUBY,
    VFX_CRYSTAL_STYLE_AMETHYST,
    VFX_CRYSTAL_STYLE_GOLD,
    VFX_CRYSTAL_STYLE_STEEL,
    VFX_CRYSTAL_STYLE_OBSIDIAN,
    VFX_CRYSTAL_STYLE_COUNT
} VFX_CrystalStyle;

typedef struct VFX_CrystalDesc {
    Vector3 pos;
    Vector3 dir;        // growth/axis direction (default {0, 1, 0})
    float height;       // meters
    float radius;       // meters
    float eruptTime;    // seconds to emerge
    float holdTime;     // seconds to hold
    float fadeTime;     // seconds to dissolve/shatter
    float delay;        // seconds before emerging
    float rollDeg;      // spin around growth axis
    VFX_CrystalStyle style;
    bool castShadow;
    bool shatterOnEnd;
} VFX_CrystalDesc;

VFX_CrystalDesc VFX_Crystal_DefaultDesc(VFX_CrystalStyle style);
const char     *VFX_CrystalStyle_Name(VFX_CrystalStyle style);
int             VFX_Crystal_Spawn(const VFX_CrystalDesc *desc);
void            VFX_Crystal_Kill(int handle);
void            VC_Crystal_ClearAll(void);
int             VC_Crystal_GetActiveCount(void);
void            VC_Crystal_Update(float dt);
void            VC_Crystal_Draw3D(Camera3D cam);
void            VC_Crystal_DrawRefraction(Camera3D cam);
void            VC_Crystal_DrawShadowPass(void);
void            VFX_Compose_PrepareRefraction(Camera3D cam);
bool            VFX_Compose_HasPreparedRefraction(void);
void            VFX_Compose_DrawRefraction(Camera3D cam);
void            VFX_Compose_UnloadRefraction(void);

void            VFX_CrystalShatter_Spawn(Vector3 center, Vector3 impulseDir,
                                         float spreadSpeed, int count,
                                         float shardScale, VFX_CrystalStyle style);
int             VC_CrystalShatter_GetActiveCount(void);
void            VC_CrystalShatter_ClearAll(void);

// ── Conformal Ground & Water Freeze Patch Primary ────────────────────────────
int             VFX_FreezePatch_Spawn(Vector3 center, float maxRadius,
                                      float spreadTime, float holdTime, float fadeTime,
                                      Color iceColor, Color frostColor);
void            VC_FreezePatch_ClearAll(void);
int             VC_FreezePatch_GetActiveCount(void);
void            VC_FreezePatch_Update(float dt);
void            VC_FreezePatch_Draw3D(Camera3D cam);

// ── Realistic Surface Freezing VFX (Radial Circle & Directional Path A -> B) ─
typedef enum VFX_SurfaceFreezeMode {
    VFX_SURFACE_FREEZE_MODE_RADIAL = 0,     // Circular radial freeze expanding 360 deg from source
    VFX_SURFACE_FREEZE_MODE_PATH_AB,        // Directional creeping freeze from point A (source) -> point B (target)
    VFX_SURFACE_FREEZE_MODE_COUNT
} VFX_SurfaceFreezeMode;

typedef enum VFX_SurfaceFreezeStyle {
    VFX_SURFACE_FREEZE_STYLE_NATURAL_GLAZE = 0, // Balanced realistic glaze ice, internal fractures & hoarfrost rim
    VFX_SURFACE_FREEZE_STYLE_BLACK_ICE,         // Thick dark glassy lake ice, deep parallax cracks, sparse frost
    VFX_SURFACE_FREEZE_STYLE_HOARFROST_RIME,    // Feathered crystalline winter hoarfrost & matte rime crust
    VFX_SURFACE_FREEZE_STYLE_PERMAFROST_CRUST,  // Heavy compacted glacier crust with raised frost ridges
    VFX_SURFACE_FREEZE_STYLE_SNOW_ICE,
    VFX_SURFACE_FREEZE_STYLE_COUNT
} VFX_SurfaceFreezeStyle;

typedef enum VFX_SurfaceFreezePreset {
    VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE = 0,
    VFX_SURFACE_FREEZE_PRESET_PATH_FROST_TRAIL,
    VFX_SURFACE_FREEZE_PRESET_RADIAL_BLACK_ICE,
    VFX_SURFACE_FREEZE_PRESET_PATH_HOARFROST,
    VFX_SURFACE_FREEZE_PRESET_PERMAFROST_FIELD,
    VFX_SURFACE_FREEZE_PRESET_SNOW_ICE,
    VFX_SURFACE_FREEZE_PRESET_COUNT
} VFX_SurfaceFreezePreset;

typedef struct VFX_SurfaceFreezeConfig {
    VFX_SurfaceFreezePreset preset;
    VFX_SurfaceFreezeMode   mode;
    VFX_SurfaceFreezeStyle  style;

    // Endpoints / Control points (world meters)
    Vector3 source;                 // Center in RADIAL mode, start point A in PATH_AB mode
    Vector3 target;                 // End point B in PATH_AB mode
    Vector3 pathPoints[16];         // Optional curved waypoints A -> ... -> B (if >= 2, overrides straight A -> B)
    int     pathPointCount;

    // Dimensions & Morphology (meters)
    float   radius;                 // Max radius in RADIAL mode (0.45..12.0 m)
    float   pathWidth;              // Corridor half-width in PATH_AB mode (0.25..4.5 m)
    float   iceThickness;           // Optical Snell-parallax thickness (0.015..0.22 m)
    float   frostDensity;           // Hoarfrost rime coverage balance (0.0..1.15)
    float   crackDensity;           // Internal cleavage & surface stress fracture strength (0.0..1.6)
    float   dendriteJaggedness;     // Perimeter crystalline dendrite irregularity (0.0..1.3)
    float   refractionStrength;     // Screen-space underlying surface refraction (0.0..1.0)
    int     seed;                   // Deterministic seed (0 = auto-unique per spawn)

    // Timing & Lifecycle (seconds)
    float   spreadDuration;         // Time for freeze front to reach full radius or B
    float   holdDuration;           // Solid frozen hold duration
    float   thawDuration;           // Organic melt/thaw duration (perimeter melts first -> wet glaze)
    bool    linearSpread;           // false: physical decelerating front; true: constant-speed front

    // Restrained Natural Ice Palette
    Color   deepIceColor;           // Deep glacial slate absorption color
    Color   glazeTintColor;         // Subtle glaze midtone tint
    Color   rimeFrostColor;         // Crisp matte crystalline hoarfrost albedo
    float   roughness;              // Base clear-glaze roughness
    float   specularGain;           // Sun/sky specular highlight strength
} VFX_SurfaceFreezeConfig;

VFX_SurfaceFreezeConfig  VFX_SurfaceFreeze_DefaultConfig(void);
VFX_SurfaceFreezeConfig *VFX_SurfaceFreeze_GetLiveConfig(void);
void                     VFX_SurfaceFreeze_ApplyPreset(VFX_SurfaceFreezeConfig *cfg, VFX_SurfaceFreezePreset preset);
void                     VFX_SurfaceFreeze_ApplyStyle(VFX_SurfaceFreezeConfig *cfg, VFX_SurfaceFreezeStyle style);
int                      VFX_SurfaceFreeze_GetParams(VFX_SurfaceFreezeConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                      VFX_ComposeSurfaceFreeze(const VFX_SurfaceFreezeConfig *cfg);
int                      VFX_ComposeSurfaceFreezeRadial(Vector3 center, float radius,
                                                        float spreadDuration, float holdDuration);
int                      VFX_ComposeSurfaceFreezePath(Vector3 pointA, Vector3 pointB, float width,
                                                      float spreadDuration, float holdDuration);
void                     VFX_KillSurfaceFreeze(int handle);
void                     VFX_SurfaceFreeze_KillAll(void);
int                      VC_SurfaceFreeze_GetActiveCount(void);
const char              *VFX_SurfaceFreezeMode_Name(VFX_SurfaceFreezeMode mode);
const char              *VFX_SurfaceFreezeStyle_Name(VFX_SurfaceFreezeStyle style);
const char              *VFX_SurfaceFreezePreset_Name(VFX_SurfaceFreezePreset preset);
void                     VC_SurfaceFreeze_Update(float dt);
void                     VC_SurfaceFreeze_Draw3D(Camera3D cam);
void                     VC_SurfaceFreeze_DrawRefraction(Camera3D cam);

// ── Glacial Ice Spikes, Prison Ring, Ice Lance Volley & Snow (Hàn Băng) ──────
typedef enum {
    VFX_ICE_PRESET_GLACIAL_SPIRE = 0,  // Hàn Băng Trụ: towering central ice spire + cluster
    VFX_ICE_PRESET_FROST_SPIKE_WAVE,   // Băng Tiễn Phá Địa: progressive line of spikes source -> target
    VFX_ICE_PRESET_ICE_PRISON_RING,    // Hàn Băng Tuyệt Trận: 360-deg ring of tilted ice pillars
    VFX_ICE_PRESET_ICE_LANCE_VOLLEY,   // Băng Châm Liên Kích: hovering halo of lances firing at target
    VFX_ICE_PRESET_LOTUS_FROST_NOVA,   // Băng Liên Hoa Nở: multi-tiered blooming crystal lotus
    VFX_ICE_PRESET_GLACIAL_WALL,       // Băng Thành Hộ Thuẫn: crescent ice barrier wall
    VFX_ICE_PRESET_SNOW_AVALANCHE,     // Tuyết Lở Hàn Băng: rolling snow surge + erupting ice shards
    VFX_ICE_PRESET_COUNT
} VFX_IceCrystalPreset;

typedef struct VFX_IceCrystalConfig {
    VFX_IceCrystalPreset preset;
    VFX_CrystalStyle style;
    Vector3 source;
    Vector3 target;
    int   crystalCount;     // 3 to 24
    float height;           // Peak crystal height in meters (0.6 to 3.6m)
    float radius;           // Base crystal radius in meters (0.08 to 0.45m)
    float formationRadius;  // Ring/cluster/wall spread radius in meters (0.6 to 5.5m)
    float eruptDuration;    // Emergence / charge time (s)
    float holdDuration;     // Active hold time (s)
    float shatterDuration;  // Shatter / melt duration (s)
    float travelSpeed;      // Lance/wave speed (m/s)
    bool  emitFrostMist;    // Spawn cold vapor puffs on eruption
    bool  emitSnowMotes;    // Spawn glittering snow/frost motes
    bool  emitShatterChips; // Spawn bouncing ice shard chips on shatter
} VFX_IceCrystalConfig;

VFX_IceCrystalConfig  VFX_IceCrystal_DefaultConfig(void);
VFX_IceCrystalConfig *VFX_IceCrystal_GetLiveConfig(void);
void                  VFX_IceCrystal_ApplyPreset(VFX_IceCrystalConfig *cfg, VFX_IceCrystalPreset preset);
int                   VFX_IceCrystal_GetParams(VFX_IceCrystalConfig *cfg, VFX_ParamDef *outParams, int maxParams);
const char           *VFX_IceCrystalPreset_Name(VFX_IceCrystalPreset preset);
int                   VFX_ComposeIceCrystalEx(Vector3 source, Vector3 target, const VFX_IceCrystalConfig *cfg);
void                  VFX_KillIceCrystal(int handle);
bool                  VFX_IceCrystal_IsAnyActive(void);
void                  VC_IceCrystal_Update(float dt);
void                  VC_IceCrystal_Draw3D(Camera3D cam);
void                  VC_IceCrystal_DrawShadowPass(void);

// ── Tuyết Vực Kiếm Pháp: Frozen Humanoid Ice-Statue Clone & 3D Ice Sword Array ─
typedef enum {
    VFX_FROST_ECHO_STYLE_ICE_STATUE = 0,    // Frozen glacial-ice sculpture (legacy default)
    VFX_FROST_ECHO_STYLE_SPECTRAL_SWORD = 1 // Translucent azure-ink sword phantom (Độc Cô Kiếm Ảnh)
} VFX_FrostEchoStyle;

typedef struct VFX_FrostEchoConfig {
    Model   model;          // Reference to humanoid Model to freeze (never unloaded)
    Vector3 pos;
    Vector3 forward;
    float   yawRad;         // Facing yaw (radians around +Y); used if hasYaw is true
    bool    hasYaw;         // False -> derive yaw from forward vector
    float   scale;          // Uniform model scale (<= 0 defaults to 1.0f)
    float   height;         // Reference statue height in meters (default 1.78m)
    float   radius;         // Ground frost footprint radius (default 0.42m)
    float   holdSecs;
    int     shatterChips;
    Color   bodyColor;
    Color   rimColor;
    bool    shatterOnEnd;
    VFX_FrostEchoStyle style;  // Append-only: 0 = ice statue, 1 = spectral sword phantom
    bool    skipGroundInk;     // Append-only: suppress automatic ground InkSpread/QiStrands
    bool    showSpectralBlade; // Append-only: draw a glowing spectral Jian blade in phantom's grip
    float   bladeYawOffRad;    // Append-only: sword yaw offset relative to clone yaw
    float   bladePitchDeg;     // Append-only: sword pitch (+up / -down, default 12 deg)
    float   bladeLength;       // Append-only: sword blade length in meters (default 1.85m)
    bool    hasBladeHandPos;   // Append-only: anchor spectral blade to model-space hand bone
    Vector3 bladeHandLocal;    // Append-only: model-space hand position from CharacterModel_GetBoneTransform
} VFX_FrostEchoConfig;

VFX_FrostEchoConfig  VFX_FrostEcho_DefaultConfig(void);
VFX_FrostEchoConfig *VFX_FrostEcho_GetLiveConfig(void);
int                  VFX_FrostEcho_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
int                  VFX_FrostEcho_Spawn(Vector3 pos, Vector3 forward, const VFX_FrostEchoConfig *cfg);
void                 VFX_FrostEcho_Detonate(int handle);
void                 VFX_FrostEcho_Kill(int handle);
void                 VC_FrostEcho_Update(float dt);
void                 VC_FrostEcho_Draw3D(Camera3D cam);
void                 VC_FrostEcho_DrawRefraction(Camera3D cam);
void                 VC_FrostEcho_DrawShadowPass(void);

typedef enum {
    VFX_ICE_SWORD_CANOPY_RAIN = 0,
    VFX_ICE_SWORD_HALO_VOLLEY,
    VFX_ICE_SWORD_LOTUS_WHEEL,   // Spinning horizontal guillotine wheel -> radial inward iris snap
    VFX_ICE_SWORD_ORBIT_GUARD,   // Floating mirror-blades continuously orbiting a tracked anchor
    VFX_ICE_SWORD_SOLO_PLANT     // Single majestic upright Sovereign Jian planted in the earth
} VFX_IceSwordArrayMode;

typedef struct VFX_IceSwordArrayConfig {
    VFX_IceSwordArrayMode mode;
    Vector3               origin;
    Vector3               targetCenter;
    int                   swordCount;
    float                 swordScale;
    float                 canopyRadius;
    float                 canopyHeight;
    float                 emergeDuration;
    float                 plungeSpeed;
    float                 holdEmbedSecs;
    float                 autoPlungeDelay;
    float                 autoDetonateDelay;
    Color                 bladeColor;
    Color                 rimColor;
    bool                  noGroundInk;   /* Append-only: true suppresses the automatic ground InkSpread disc (canopy modes) */
    float                 wheelFlightSecs; /* Append-only (LOTUS_WHEEL): >0 = blades are summoned around
                                            * `origin` and fly tip-first to the target ring over this many
                                            * seconds, THEN the wheel starts spinning. 0 = manifest in place. */
} VFX_IceSwordArrayConfig;

VFX_IceSwordArrayConfig  VFX_IceSwordArray_DefaultConfig(void);
VFX_IceSwordArrayConfig *VFX_IceSwordArray_GetLiveConfig(void);
int                      VFX_IceSwordArray_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
int                      VFX_IceSwordArray_Spawn(Vector3 origin, Vector3 targetCenter, const VFX_IceSwordArrayConfig *cfg);
void                     VFX_IceSwordArray_SetAnchor(int handle, Vector3 anchorPos);
void                     VFX_IceSwordArray_TriggerPlunge(int handle, Vector3 targetCenter);
void                     VFX_IceSwordArray_DetonateAll(int handle);
void                     VFX_IceSwordArray_Kill(int handle);
void                     VC_IceSwordArray_Update(float dt);
void                     VC_IceSwordArray_Draw3D(Camera3D cam);
void                     VC_IceSwordArray_DrawRefraction(Camera3D cam);
void                     VC_IceSwordArray_DrawShadowPass(void);

// Unified / Generalized API
void VFX_ComposeFlame(Vector3 pos, VC_MaterialId matId, float scale, float intensity);
void VFX_ComposeAmbientFire(Vector3 pos, VC_MaterialId matId, float scale, float intensity);
void VFX_ComposeAmbientFireEx(Vector3 pos, VC_MaterialId matId, float scale, float intensity, VFX_FlameStyle style);
const char *VFX_FlameStyle_Name(VFX_FlameStyle style);
void VFX_ComposeFlameVolume(Vector3 pos, VC_MaterialId matId, float scale, float intensity);
// One-shot NE_Explosion fireball layer. It is intentionally separate from the
// rate-based ambient-fire emitter: one call creates the complete 16-24 puff burst.
void VFX_ComposeFireballBurst(Vector3 pos, VC_MaterialId matId, float scale,
                              float severity01);

int  VFX_FlameEmitter_Spawn(Vector3 pos, VC_MaterialId matId, float scale, float intensity);
int  VFX_FlameEmitter_SpawnEx(Vector3 pos, VC_MaterialId matId, float scale, float intensity, VFX_FlameStyle style);
void VFX_FlameEmitter_SetTransform(int handle, Vector3 pos, Vector3 wind);
void VFX_FlameEmitter_SetIntensity(int handle, float intensity01);
void VFX_FlameEmitter_SetStyle(int handle, VFX_FlameStyle style);
void VFX_FlameEmitter_SetVortex(int handle, float strength);
void VFX_FlameEmitter_Stop(int handle);
void VFX_KillFlameEmitter(int handle);

// ── Volumetric gas plume ───────────────────────────────────────────────────
// A stationary simulated volume. Unlike SmokeColumn/FlameVolume, this advects
// density, heat and reaction through the gas grid and is depth-aware against
// scene geometry. Spawn once; Stop ends feeding and preserves the dissipating
// volume, while Kill removes it immediately. Mobile v1 admits one plume.
typedef struct {
    GasKind kind;
    GasPriority priority;
    float radius;           // half-width in metres; default 0.9
    float height;           // volume height in metres; default 3.2
    float emitDuration;     // seconds of active feeding; default 1.8
    float decayDuration;    // seconds retained after feed ends; default 2.2
    float intensity;        // 0..1 density/emission scale; default 1
    float pulsesPerSecond;  // fixed-rate micro-injections; fire default 24
    Vector3 wind;           // world-space drift velocity in m/s
    /* Optional post-simulation optics. Zero inherits the GasKind preset;
     * negative disables a control. See GasVolumeDesc for bounded ranges. */
    float detailStrength;
    float shadowStrength;
    float backgroundAdapt;
    /* False keeps shipping material tinting. True retains the GasKind preset
     * palette for diagnostics or effects whose identity is kind-driven. */
    bool usePresetPalette;
} VFX_GasPlumeConfig;

VFX_GasPlumeConfig VFX_GasPlume_DefaultConfig(GasKind kind);
int  VFX_ComposeGasPlume(Vector3 pos, VC_MaterialId mat,
                         const VFX_GasPlumeConfig *config);
int  VFX_GasPlume_Spawn(Vector3 pos, VC_MaterialId mat,
                        const VFX_GasPlumeConfig *config);
void VFX_GasPlume_SetIntensity(int handle, float intensity01);
void VFX_GasPlume_Stop(int handle);
void VFX_KillGasPlume(int handle);

// ── Volumetric gas vortex ──────────────────────────────────────────────────
// A rotating energy-gas composition. Orbiting sources inject tangential,
// inward, and upward velocity into one depth-aware simulated volume, producing
// a rising corkscrew rather than a stationary plume. Mobile v1 admits one gas
// volume, so spawning this may replace an equal/lower-priority gas effect.
typedef struct {
    GasPriority priority;
    float radius;           // outer vortex radius in metres; default 1.35
    float height;           // simulation volume height; default 3.4
    float emitDuration;     // seconds of active orbit feeding; default 2.6
    float decayDuration;    // seconds retained after feed ends; default 2.0
    float intensity;        // 0..1 density/emission scale; default 1
    float pulsesPerSecond;  // moving sources per second; default 30
    float angularSpeed;     // source orbit speed in radians/second; default 5.2
    float lift;             // world-space upward injection speed; default 1.15
} VFX_GasVortexConfig;

VFX_GasVortexConfig VFX_GasVortex_DefaultConfig(void);
int  VFX_ComposeGasVortex(Vector3 pos, VC_MaterialId mat,
                          const VFX_GasVortexConfig *config);
int  VFX_GasVortex_Spawn(Vector3 pos, VC_MaterialId mat,
                         const VFX_GasVortexConfig *config);
void VFX_GasVortex_SetIntensity(int handle, float intensity01);
void VFX_GasVortex_Stop(int handle);
void VFX_KillGasVortex(int handle);

// ── Volumetric gas shockwave ───────────────────────────────────────────────
// One-shot gas fronts and wakes. Start from a preset and edit the config
// before spawning. The active instance snapshots it and shares Gas v1's
// single admitted volume with the other gas compositions.
typedef enum {
    VFX_GAS_SHOCKWAVE_PRESET_PRESSURE_FRONT = 0,
    VFX_GAS_SHOCKWAVE_PRESET_DUST_SURGE,
    VFX_GAS_SHOCKWAVE_PRESET_THERMAL_BLOOM,
    VFX_GAS_SHOCKWAVE_PRESET_VORTEX_WAKE,
    VFX_GAS_SHOCKWAVE_PRESET_DOUBLE_PULSE,
    VFX_GAS_SHOCKWAVE_PRESET_COUNT
} VFX_GasShockwavePreset;

typedef struct {
    GasPriority priority;
    float radius;           // final wave radius in metres; default 2.8
    float height;           // simulation volume height; default 3.0
    float expandDuration;   // active expansion time; default 0.72 seconds
    float decayDuration;    // retained smoke time after expansion; default 1.7
    float intensity;        // 0..1 density/emission scale; default 1
    float ringsPerSecond;   // complete injection rings per second; default 18
    float outwardSpeed;     // residual radial gas velocity in m/s; default 1.0
    float lift;             // upward gas velocity in m/s; default 0.42
    VFX_GasShockwavePreset preset; // selects the source profile and gas material
} VFX_GasShockwaveConfig;

VFX_GasShockwaveConfig VFX_GasShockwave_DefaultConfig(void);
void VFX_GasShockwave_ApplyPreset(VFX_GasShockwaveConfig *config,
                                 VFX_GasShockwavePreset preset);
const char *VFX_GasShockwavePreset_Name(VFX_GasShockwavePreset preset);
VFX_GasShockwaveConfig *VFX_GasShockwave_GetLiveConfig(void);
int VFX_GasShockwave_GetParams(VFX_GasShockwaveConfig *config,
                              VFX_ParamDef *out, int max);
// NULL selects Pressure Front. Spawn returns 0 when admission fails or
// intensity is zero. Stop ends injection and fades the existing wake.
void VFX_ComposeGasShockwave(Vector3 pos, VC_MaterialId mat,
                             const VFX_GasShockwaveConfig *config);
int  VFX_GasShockwave_Spawn(Vector3 pos, VC_MaterialId mat,
                            const VFX_GasShockwaveConfig *config);
void VFX_GasShockwave_Stop(int handle);
void VFX_KillGasShockwave(int handle);

// One-shot qi impact at a caller-supplied ground contact point.
// The horizontal component of direction orients the fan. Returns 0 on refusal.
int VFX_ComposePalmQiImpact(Vector3 impact, Vector3 direction, VC_MaterialId material,
                            GasPriority priority);
void VFX_KillPalmQiImpact(int handle);

// ── PRIMARY. Volumetric flame jet ──────────────────────────────────────────
// A directed cone of simulated fire from start to end. Each fixed-rate pulse
// lays overlapping lobes along the whole segment, so the attack reads
// immediately; reaction supplies the hot core while retained density cools
// into a dark smoky tail. Mobile Gas v1 admits one volume at a time.
typedef struct {
    GasPriority priority;
    float radius;           // terminal half-width in metres; default 0.62
    float emitDuration;     // seconds of active fire feeding; default 0.85
    float decayDuration;    // retained cooling smoke time; default 1.35
    float intensity;        // 0..1 density/emission scale; default 1
    float pulsesPerSecond;  // complete four-lobe pulses/sec; default 20
    float speed;            // forward gas velocity in m/s; default 4.8
    float turbulence;       // lateral edge breakup in m/s; default 1.10
    float lift;             // upward velocity mixed toward the tip; default 0.55
    unsigned int seed;      // deterministic edge variation
} VFX_FlameJetConfig;

VFX_FlameJetConfig VFX_FlameJet_DefaultConfig(void);
void VFX_ComposeFlameJet(Vector3 start, Vector3 end, VC_MaterialId mat,
                         const VFX_FlameJetConfig *config);
int  VFX_FlameJet_Spawn(Vector3 start, Vector3 end, VC_MaterialId mat,
                        const VFX_FlameJetConfig *config);
void VFX_FlameJet_SetIntensity(int handle, float intensity01);
void VFX_FlameJet_Stop(int handle);
void VFX_KillFlameJet(int handle);

// ── P4. Unified Wuxia Shield (merged ShieldShell + FlowShield) ───────────────
// 9 procedural martial/xianxia/glass presets + 4 ground-cut modes + impact ripples.
typedef enum {
    VFX_SHIELD_PRESET_CHANKHI = 0,  // Hộ Thể Chân Khí — swirling silky Qi currents
    VFX_SHIELD_PRESET_BAGUA,        // Thủy Mặc Bát Quái — 8 trigrams SDF + ink + cinnabar
    VFX_SHIELD_PRESET_KIMCHUNG,     // Kim Chung Tráo — bronze bell relief + standing wave
    VFX_SHIELD_PRESET_NGOCTHANH,    // Ngọc Thanh Tiên Tráo — jade glass + clouds + gold veins
    VFX_SHIELD_PRESET_LOIDINH,      // Lôi Đình Độ Kiếp — thunderclouds + lightning arcs
    VFX_SHIELD_PRESET_XICHVIEM,     // Xích Viêm Hỏa Tráo — obsidian flame + magma + embers
    VFX_SHIELD_PRESET_HUYENBANG,    // Huyền Băng Kính — 3D Voronoi ice crystal facets
    VFX_SHIELD_PRESET_LUULY,        // Lưu Ly Bảo Châu — optical glass IOR 1.52 + dispersion
    VFX_SHIELD_PRESET_PHONGTRAO,    // Thanh Phong Hộ Tráo — jade-cyan cyclone + wind blades
    VFX_SHIELD_PRESET_VENOM_AEGIS,  // Bích Độc Hộ Tráo — obsidian-jade venom mist + toxin veins + blisters
    VFX_SHIELD_PRESET_COUNT
} VFX_ShieldPreset;

typedef enum {
    VFX_SHIELD_GROUND_HEMI = 0,     // 50% hemisphere above ground
    VFX_SHIELD_GROUND_SUNKEN,       // 75% sunken sphere above ground
    VFX_SHIELD_GROUND_DOME30,       // 30% formation dome cap
    VFX_SHIELD_GROUND_FULL,         // 100% full sphere (no ground cut)
    VFX_SHIELD_GROUND_COUNT
} VFX_ShieldGroundMode;

typedef struct {
    VFX_ShieldPreset preset;
    VFX_ShieldGroundMode groundMode;
    float elevation;
    float opacity;
    float fresnel;
    float seam;
    float speed;
    float backWall;
    float relief;
    float emission;
    float refraction;
    bool  usePresetColors;          // true = authored Wuxia palette; false = VC_MaterialId tint
} VFX_ShieldDesc;

VFX_ShieldDesc VFX_Shield_DefaultDesc(VFX_ShieldPreset preset);
const char *VFX_ShieldPreset_Name(VFX_ShieldPreset preset);
const char *VFX_ShieldGroundMode_Name(VFX_ShieldGroundMode mode);
int  VFX_Shield_GetParams(VFX_ShieldDesc *cfg, VFX_ParamDef *outParams, int maxParams);
int  VFX_Shield_SpawnEx(Vector3 pos, VC_MaterialId mat, float radius, float intensity, const VFX_ShieldDesc *desc);
void VFX_Shield_SetGroundMode(int handle, VFX_ShieldGroundMode mode);
void VFX_Shield_SetDesc(int handle, const VFX_ShieldDesc *desc);
void VFX_Shield_TriggerImpact(int handle, Vector3 impactWorld);

// Legacy surface payload & compatibility entry points (all route to unified shield).
typedef struct {
    Texture2D body;
    Texture2D flowMap;
    Texture2D mask;
    Texture2D packedMap;
    Texture2D matcapMap;
    float flowSpeed;
    float flowStrength;
    float flowTiling;
    float maskTiling;
} VFX_ShieldSurface;

int  VFX_ShieldShell_Spawn(Vector3 pos, VC_MaterialId mat, float radius, float intensity);
int  VFX_ShieldShell_SpawnEx(Vector3 pos, VC_MaterialId mat, float radius,
                             float intensity, const VFX_ShieldSurface *surface);
void VFX_ShieldShell_SetTransform(int handle, Vector3 pos);
void VFX_ShieldShell_SetIntensity(int handle, float intensity01);
void VFX_ShieldShell_SetSurface(int handle, const VFX_ShieldSurface *surface);
void VFX_ShieldShell_SetImpact(int handle, Vector3 impactWorld, float timeSinceImpact);
void VFX_ShieldShell_SetGroundContact(int handle, bool onGround);
void VFX_ShieldShell_Stop(int handle);
void VFX_KillShieldShell(int handle);
void VFX_ShieldShell_DrawRefraction(Camera3D camera);
void VFX_FlowShield_DrawRefraction(Camera3D camera);

// ── E5.1. Glint sparkle ─────────────────────────────────────────────────────
// Anisotropic star glints over a Fibonacci point cloud (the holy/metal/faith
// ── E5.2. Rune circle (Cổ Ấn Vạn Pháp — 6 WebGL-derived Ancient Seal variants)
// 3 counter-rotating parallax layers (inner core + main script, outer script +
// geometric motifs, perimeter energy pulse) + pinpoint orbital embers.
// `normal` = plane normal ((0,1,0) = flat ground seal; horizontal = standing portal).
// `t01` 0→1 drives symmetric ignite sweep / hold / fade. Continuous.
typedef enum {
    VFX_RUNE_PHAN_THIEN = 0, // Phần Thiên Cổ Ấn — Ancient Fire Seal (amber/gold)
    VFX_RUNE_BAT_QUAI   = 1, // Bát Quái Thái Cực Ấn — Classic Dao Gold + Bagua + Double Octagon
    VFX_RUNE_TRU_TIEN   = 2, // Tru Tiên Kiếm Ấn — Frost Steel Cyan + 8 Geometric Sword Blades
    VFX_RUNE_HUYET_SAT  = 3, // Huyết Sát Ma Ấn — Abyssal Crimson + Sawtooth & Altar Spikes
    VFX_RUNE_U_MINH     = 4, // U Minh Linh Ấn — Jade Soul Seal + Bronze Mirror Notches + Hexagrams
    VFX_RUNE_TINH_TU    = 5, // Tinh Tú Chu Thiên Ấn — Violet Astral Astrolabe + 28 Mansions
    VFX_RUNE_VARIANT_COUNT
} VFX_RuneCircleVariant;

typedef enum {
    VFX_RUNE_POSTURE_GROUND = 0, // Flat ground seal (terrain-conformed)
    VFX_RUNE_POSTURE_PORTAL = 1, // Standing vertical portal seal
    VFX_RUNE_POSTURE_COUNT
} VFX_RuneCirclePosture;

typedef struct {
    VFX_RuneCircleVariant variant;
    VFX_RuneCirclePosture posture;
    float radius;
    float spinSpeed;
    float glow;
    float embers;
    float parallax;
    float erosion;   // 0..1 carved weathering, wobble, patina & pitting (WebGL2 default 0.64)
    float cracks;    // 0..1 Voronoi fracture network & bleed glow (WebGL2 default 0.58)
    float stone;     // 0..1 carved stone slab mode (WebGL2 default 0.0)
} VFX_RuneCircleConfig;

const char *VFX_RuneCircleVariant_Name(VFX_RuneCircleVariant variant);
VFX_RuneCircleVariant VFX_RuneCircle_VariantForMaterial(VC_MaterialId mat);
VFX_RuneCircleConfig *VFX_RuneCircle_GetLiveConfig(void);
int VFX_RuneCircle_GetParams(VFX_RuneCircleConfig *cfg, VFX_ParamDef *out, int maxOut);
void VFX_ComposeRuneCircleVariant(Vector3 center, Vector3 normal,
                                  VFX_RuneCircleVariant variant,
                                  float radius, float t01, int ringCount);
void VFX_ComposeRuneCircle(Vector3 center, Vector3 normal, VC_MaterialId mat, float radius, float t01, int ringCount);

// ── PRIMARY. Core glow ──────────────────────────────────────────────────────
// One hot point of light: a near-white core, a mid glow kept just over the bloom
// threshold, and a camera-facing circular starburst (soft falloff, ring, four
// long cardinal rays and four shorter diagonals). Every composite that needs a
// destination or a source wants exactly this — a charge's centre, an orb's
// heart, a muzzle, a rune's hub.
//
// THREE sprites and not one, and the reason is not taste: the bright pass clamps
// each pixel's contribution, so bloom SIZE comes from how many pixels clear the
// threshold, not how far one clears it. The mid layer is the one that buys the
// bloom; the core supplies the white; the outer procedural sheet supplies the
// ring/rays and reaches zero smoothly before the billboard edge.
//
// Immediate mode — call every frame while the glow should exist. Emits by rate.
// `intensity01` drives brightness, size and the point light together.
void VFX_ComposeCoreGlow(Vector3 center, VC_MaterialId mat, float radius, float intensity01);


// ── PRIMARY. Unified 6-Mesh Shockwave & Shock Cone (WebGL2-derived) ────────
// One single-pass renderer (procedural periodic-noise sheet) covering Flat Ring,
// Ridged Ring, Crescent Arc, Cylinder Wall, Sphere/Hemisphere Shell, and
// Truncated Cone. MartialShockCone routes through this same pool and shader.
// Progress runs from 0 to 1. Radius is the target front radius in metres.
// VC_MAT_COUNT selects the preset palette. A material ID supplies element colours.
typedef enum {
    VFX_SHOCKWAVE_SHAPE_VOLUMETRIC = 0, // Ridged Ring (Vành có gờ, terrain-conforming near ground)
    VFX_SHOCKWAVE_SHAPE_SPHERE,         // Sphere / Hemisphere Shell (Vỏ cầu / Bán cầu via polarDeg)
    VFX_SHOCKWAVE_SHAPE_DISC,           // Flat Ring (Vành phẳng, terrain-conforming near ground)
    VFX_SHOCKWAVE_SHAPE_CRESCENT,       // Crescent Arc (Bán nguyệt, dual-arc cutout + beveled edge)
    VFX_SHOCKWAVE_SHAPE_CYLINDER,       // Cylinder Wall (Thành trụ)
    VFX_SHOCKWAVE_SHAPE_CONE,           // Truncated Shock Cone (Nón cụt, travels along arcForward)
    VFX_SHOCKWAVE_SHAPE_COUNT
} VFX_ShockwaveShape;

typedef enum {
    VFX_SHOCKWAVE_SWORD_QI = 0, // Original / Jade-Cyan caustic ripples
    VFX_SHOCKWAVE_GOLD,         // Imperial amber-gold fire-style surge
    VFX_SHOCKWAVE_BLOOD,        // Swirling crimson fire-style vortices
    VFX_SHOCKWAVE_FROST,        // Pale azure original-style freeze wave
    VFX_SHOCKWAVE_THUNDER,      // Electric violet-lilac net & crackling shell
    VFX_SHOCKWAVE_EIGHT_WINDS,  // Wind Qi mist-pearl silk wake
    VFX_SHOCKWAVE_SOLAR_INFERNO,// Fire Ring (Hỏa hoàn) vermilion-gold thermal corona
    VFX_SHOCKWAVE_VARIANT_COUNT
} VFX_ShockwaveVariant;

typedef enum {
    VFX_SHOCK_FRONT_ROUND = 0,  // default: smooth WebGL2 front
    VFX_SHOCK_FRONT_OCTAGON,    // crisp Bát Quái octagon boundary, apothem-normalized
    VFX_SHOCK_FRONT_LOTUS8,     // 8-petal lotus mandala front
    VFX_SHOCK_FRONT_JAGGED,     // torn lightning/crystal perimeter
    VFX_SHOCK_FRONT_COUNT
} VFX_ShockwaveFrontShape;

typedef struct {
    VFX_ShockwaveShape shape;
    VFX_ShockwaveVariant variant;
    float intensity;
    float thickness;
    float bloomBoost;
    float arcSpan;       // total angle in radians (CRESCENT defaults to PI when 0 or >= 2*PI)
    Vector3 arcForward;  // arc facing direction; for CONE, travel direction
    bool inward;
    unsigned int seed;
    // Appended fields (default via VFX_Shockwave_DefaultDesc; zero-init keeps legacy behaviour).
    VFX_ShockwaveFrontShape frontShape; // ring/disc/crescent/cylinder only; ignored for SPHERE/CONE
    int echoExtra;       // extra lagged echo bands behind the front: 0=none, 1..2 add narrower echoes
    float anticipationSec; // SPAWN only (VFX_SpawnShockwaveEx): inward Qi-gather phase before the outward wave; ignored when inward
    bool crackReveal;    // SPAWN only: spawn a synced radial EarthCrack as the outward front launches
    // Appended WebGL2 Shockwave + unified MartialShockCone controls (0/false = default).
    float width;         // 0 = shape default; normalized band width (0.01..1.0)
    float height;        // 0 = shape default; normalized ridge/cylinder/cone height ratio
    float crest;         // 0 = default 0.75; peak position across the band (0.05..0.95)
    float tip;           // 0 = default 0.12; small cone radius ratio for CONE
    float polarDeg;      // 0 = default 180; SPHERE colatitude degrees (180=sphere, 90=hemisphere)
    bool noDistortion;   // true disables wriggle/rumble vertex displacement
    bool showCollar;     // true adds a trailing secondary collar ring (CONE / shock cone)
    bool twinPulse;      // true emits a staggered follower pulse (TWIN_PULSE)
    bool cruise;         // true holds expansion at style peak with looping flow (GLIDING)
    float flowTime;      // >= 0 overrides shader advection time (s) when cruise=true
    float swirl;         // twist multiplier for cone flow (0 = preset default 1.0)
    int lod;             // 0 = auto from GfxQuality_Get(); 1=low, 2=mid, 3=high
    bool wireframe;      // debug lattice wireframe overlay
} VFX_ShockwaveDesc;

typedef struct {
    VFX_ShockwaveVariant variant;
    float intensity;
    float bloomBoost;
    unsigned int seed;
} VFX_ShockwaveSphereDesc;

VFX_ShockwaveDesc VFX_Shockwave_DefaultDesc(VFX_ShockwaveVariant variant);
const char *VFX_ShockwaveVariant_Name(VFX_ShockwaveVariant variant);
const char *VFX_ShockwaveShape_Name(VFX_ShockwaveShape shape);
int VFX_Shockwave_GetParams(VFX_ShockwaveDesc *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_ComposeShockwave(Vector3 center, Vector3 normal, VC_MaterialId mat,
                          float radius, float t01);
void VFX_ComposeShockwaveEx(Vector3 center, Vector3 normal, VC_MaterialId mat,
                            float radius, float t01, const VFX_ShockwaveDesc *desc);
int VFX_SpawnShockwave(Vector3 center, Vector3 normal, VC_MaterialId mat,
                        float radius, float duration);
int VFX_SpawnShockwaveEx(Vector3 center, Vector3 normal, VC_MaterialId mat,
                          float radius, float duration, const VFX_ShockwaveDesc *desc);

VFX_ShockwaveSphereDesc VFX_ShockwaveSphere_DefaultDesc(VFX_ShockwaveVariant variant);
int VFX_ShockwaveSphere_GetParams(VFX_ShockwaveSphereDesc *cfg,
                                 VFX_ParamDef *outParams, int maxParams);
void VFX_ComposeShockwaveSphere(Vector3 center, VC_MaterialId mat, float radius, float t01);
void VFX_ComposeShockwaveSphereEx(Vector3 center, VC_MaterialId mat, float radius,
                                  float t01, const VFX_ShockwaveSphereDesc *desc);

// Source and saved-value compatibility for existing gameplay callers.
void VFX_ComposeShockRing(Vector3 center, Vector3 normal, VC_MaterialId mat,
                          float radius, float t01);
int VFX_SpawnShockRing(Vector3 center, Vector3 normal, VC_MaterialId mat,
                        float radius, float duration);

typedef enum {
    VFX_SHOCK_RING_IMPACT = 0,
    VFX_SHOCK_RING_PARRY,
    VFX_SHOCK_RING_SONIC,
    VFX_SHOCK_RING_PULSE,
    VFX_SHOCK_RING_CONCUSSIVE,
    VFX_SHOCK_RING_VARIANT_COUNT
} VFX_ShockRingVariant;

typedef struct {
    VFX_ShockRingVariant variant;
    float intensity;     // 1.0f = authored; scales body + emission
    float thickness;     // 1.0f = authored; scales bell/section
    float arcSpan;       // radians; >= 2*PI (default) = full ring
    Vector3 arcForward;  // arc centre direction, projected into ring plane
    bool inward;         // false = expand outward, true = contract inward (implosion)
    unsigned int seed;   // 0 = auto (position hash + pool salt)
} VFX_ShockRingDesc;

VFX_ShockRingDesc VFX_ShockRing_DefaultDesc(VFX_ShockRingVariant variant);
const char *VFX_ShockRingVariant_Name(VFX_ShockRingVariant variant);
int  VFX_ShockRing_GetParams(VFX_ShockRingDesc *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_ComposeShockRingEx(Vector3 center, Vector3 normal, VC_MaterialId mat,
                            float radius, float t01, const VFX_ShockRingDesc *desc);
int  VFX_SpawnShockRingEx(Vector3 center, Vector3 normal, VC_MaterialId mat,
                          float radius, float duration, const VFX_ShockRingDesc *desc);


// ── PRIMARY. Debris shards ──────────────────────────────────────────────────
// Angular chips thrown off an impact or a break. NOT sprites, and that is the
// definition rather than a preference: a thing that is the same shape from every
// angle is a SPARK. A chip is a squashed, per-instance-jittered box that TUMBLES,
// and its faces are flat-shaded on the CPU against an authored key direction —
// so the tumble is visible as faces changing brightness and occasionally
// flashing. (Authored, not lit: a lit material on small geometry in the night
// arena is black-on-black, ENGINE_LANDMINES §3.)
//
// Chips OCCLUDE, so they draw BLEND_ALPHA and depth-write; the dust they shed
// EMITS, so it is additive and unlit. That is one effect, two draws, per the
// blend law — never one draw compromising between them.
//
// ONE-SHOT: `count` chips per CALL, from a state transition. Calling it from a
// draw path spawns a burst every frame and exhausts the pool in about two.
// `vel` is the burst's base velocity in m/s and the chips spread in a cone
// around it; pass a zero vector for the classic upward scatter off a surface.
// `scale` is a chip's longest axis in metres. `count` is clamped DOWN by the
// quality tier and by a per-call ceiling of 24.
void VFX_ComposeDebrisShards(Vector3 pos, Vector3 vel, VC_MaterialId mat,
                             float scale, int count);

// ── E5.4. Dissolve exit ─────────────────────────────────────────────────────
// The shared erosion-out: an alpha mask eaten away by noise with a bright
// leading edge, shedding embers. Attach to ANY effect's death instead of
// inventing another fade. Continuous, `t01` 0→1 while dying.
void VFX_ComposeDissolveExit(Vector3 pos, VC_MaterialId mat, float scale, float t01);

// ── E6.5. Sweep slash ───────────────────────────────────────────────────────
// A weapon-art arc: a ribbon band whose HEAD outruns its TAIL along one arc,
// masked by a generated blade-streak sheet (hot against the outer edge, smeared
// inward, striated along the sweep), with screen refraction and sparks off the
// leading edge. Continuous, `t01` 0→1 over the swing. `dir` = where the arc's
// MIDPOINT points, `length` = arc radius in metres, `arcRad` = swept angle.
// The swing plane is tilted off horizontal by the `slash_tilt` tunable.
void VFX_ComposeSweepSlash(Vector3 origin, Vector3 dir, VC_MaterialId mat,
                           float length, float arcRad, float t01);
void VFX_ComposeSweepSlashEx(Vector3 origin, Vector3 dir, Vector3 planeNormal,
                             VC_MaterialId mat, float length, float arcRad, float t01);

// ── E6.5b. Centripetal Catmull-Rom Martial Arts Slash ─────────────────────────
// A dynamic crescent cleave evaluated via Centripetal Catmull-Rom Spline (alpha=0.5).
// Features needle-sharp tapered tips, dual camera-facing aura and cutting core,
// planar slicing disk presence, tip lighting, wind radial blast, and stretched sparks.
// `origin` = character/weapon anchor, `yaw` = facing angle in radians,
// `progress` = 0..1 swing progress over `duration` (seconds).
void VFX_ComposeCentripetalSlash(Vector3 origin, float yaw, VC_MaterialId mat,
                                float progress, float duration, Camera3D camera);

void VFX_ComposeCentripetalSlashEx(Vector3 origin, float yaw, Color coreColor, Color rimColor,
                                  float progress, float duration, Camera3D camera);

// ── E6.5c. Skinned Mesh Surface Aura Emitter ─────────────────────────────────
// Uniform O(1) barycentric surface sampling across the animated character mesh.
// Emits elemental aura particles flowing outward along surface normals.

// ── E6.5d. Optical Starburst & Anamorphic Cine Streak (VFX 1) ────────────────
typedef enum {
    VFX_OPTICAL_FLARE_CINE_STREAK = 0, // Multi-ray starburst + anamorphic cine streak
    VFX_OPTICAL_FLARE_IMPACT_CORE,     // Radiant dual-pass starburst impact flash (no cine bar)
    VFX_OPTICAL_FLARE_TAIJI_FLASH,     // Compact 12-point Taiji core flash + soft halo (HTML 8C)
    VFX_OPTICAL_FLARE_FLASH_ORIGINAL,  // WebGL2 FlashFX 01: dual crossed optical flare (Nguyên bản)
    VFX_OPTICAL_FLARE_FLASH_CLASH,     // WebGL2 FlashFX 02: blade clash razor cross & glints (Giao kiếm)
    VFX_OPTICAL_FLARE_FLASH_HEAVY,     // WebGL2 FlashFX 03: heavy blunt fiery crown & sparks (Trọng kích)
    VFX_OPTICAL_FLARE_VARIANT_COUNT
} VFX_OpticalFlareVariant;

typedef struct {
    VFX_OpticalFlareVariant variant;
    VC_MaterialId material;
    float starRadius;
    float streakLength;
    float streakThickness;
    float intensity;
    // Appended WebGL2 FlashFX controls (0/false = default).
    float ageSeconds; // >= 0 explicit hit age; < 0 loops smoothly in immediate mode
    float rollRad;    // image-plane rotation in radians
    float bloomBoost; // 0 = default 1.0
    bool  depthTest;  // FlashFX world occlusion (default false = always visible)
} VFX_OpticalFlareConfig;

VFX_OpticalFlareConfig  VFX_OpticalFlare_DefaultConfig(void);
VFX_OpticalFlareConfig *VFX_OpticalFlare_GetLiveConfig(void);
const char             *VFX_OpticalFlareVariant_Name(VFX_OpticalFlareVariant variant);
int                     VFX_OpticalFlare_GetParams(VFX_OpticalFlareConfig *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_DrawOpticalStarburstStreak(Vector3 pos, Color coreCol, Color streakCol,
                                    float starRadius, float streakLength,
                                    float streakThickness, float intensity, Camera3D camera);
void VFX_ComposeOpticalFlare(Vector3 pos, float starRadius, float streakLength, float intensity, Camera3D camera);
void VFX_ComposeOpticalFlareEx(Vector3 pos, const VFX_OpticalFlareConfig *cfg, Camera3D camera);
int  VFX_OpticalFlare_Spawn(Vector3 pos, const VFX_OpticalFlareConfig *cfg, float duration);

// ── PRIMARY. Ground Pulse (WebGL2 GroundPulseFX: Thủy chấn / Địa liệt) ─────
// Radial expanding ground-hugging shock pulse with concentric ripple/dust bands,
// velocity slivers or tumbling rock flakes, and baked radial fracture cracks.
typedef enum {
    VFX_GROUND_PULSE_WATER = 0, // Thủy chấn: cyan/ice caustic ripple waves + splash slivers
    VFX_GROUND_PULSE_EARTH,     // Địa liệt: glowing radial fracture cracks + dust/ember flakes
    VFX_GROUND_PULSE_PRESET_COUNT
} VFX_GroundPulsePreset;

typedef struct {
    VFX_GroundPulsePreset preset;
    VC_MaterialId         material;    // VC_MAT_COUNT = authentic WebGL2 preset palette
    float                 radius;      // target ground radius in metres (default 5.82)
    float                 duration;    // seconds (0 = preset default: 0.88 water / 1.28 earth)
    float                 intensity;   // radiance multiplier (default 1.0)
    float                 bloomBoost;  // 0 = default 1.2
    bool                  hideDetails; // true skips splash slivers / tumbling rock flakes
    unsigned int          seed;
} VFX_GroundPulseConfig;

VFX_GroundPulseConfig  VFX_GroundPulse_DefaultConfig(VFX_GroundPulsePreset preset);
VFX_GroundPulseConfig *VFX_GroundPulse_GetLiveConfig(void);
void                   VFX_GroundPulse_ApplyPreset(VFX_GroundPulseConfig *cfg, VFX_GroundPulsePreset preset);
const char            *VFX_GroundPulsePreset_Name(VFX_GroundPulsePreset preset);
int                    VFX_GroundPulse_GetParams(VFX_GroundPulseConfig *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_ComposeGroundPulse(Vector3 center, VFX_GroundPulsePreset preset, float radius, float t01);
void VFX_ComposeGroundPulseEx(Vector3 center, float t01, const VFX_GroundPulseConfig *cfg);
int  VFX_SpawnGroundPulse(Vector3 center, VFX_GroundPulsePreset preset, float radius, float duration);
int  VFX_SpawnGroundPulseEx(Vector3 center, const VFX_GroundPulseConfig *cfg);

// ── SwordFanArc: Pleated Radial Sword-Qi Fan & Leading Crescent Rim ─────────
// Analytical 0-sampler shader rendering a curved 3D polar fan of N fwidth-AA
// sword-light ribs behind a blazing crescent edge with a dark ink body carrier.
typedef enum {
    VFX_SWORD_FAN_AZURE_INK = 0, // Độc Cô Cửu Kiếm: ink-indigo + cobalt-azure + ice-white rim
    VFX_SWORD_FAN_SILVER_MACH,   // Vô Ảnh Kim: gunmetal + cold silver + pure white rim
    VFX_SWORD_FAN_SOLAR_BLADE,   // Hỏa Diễm: charred soot + amber-orange + solar-gold rim
    VFX_SWORD_FAN_PRESET_COUNT
} VFX_SwordFanPreset;

typedef struct {
    VFX_SwordFanPreset preset;
    float innerRadius;   // hub cutout radius in metres (default 0.55)
    float outerRadius;   // crescent tip radius in metres (default 3.25)
    float arcDeg;        // total fan sweep angle in degrees (default 108)
    float cupHeight;     // vertical bow lift at fan midpoint (default 0.22)
    int   ribCount;      // radial blade ribs (default 18, clamped 4..40)
    float duration;      // lifetime in seconds for pooled spawns (default 0.65)
    float intensity;     // brightness & coverage multiplier (default 1.15)
    float bloomBoost;    // HDR bloom scale (default 1.25)
    float inkDensity;    // dark body carrier opacity for bright backgrounds (default 0.88)
    bool  reverseSweep;  // flip angular sweep direction
    float seed;          // deterministic rib variation seed (0 = position-derived)
} VFX_SwordFanConfig;

const char         *VFX_SwordFanPreset_Name(VFX_SwordFanPreset preset);
VFX_SwordFanConfig  VFX_SwordFan_DefaultConfig(VFX_SwordFanPreset preset);
void                VFX_SwordFan_ApplyPreset(VFX_SwordFanConfig *cfg, VFX_SwordFanPreset preset);
VFX_SwordFanConfig *VFX_SwordFan_GetLiveConfig(void);
int                 VFX_SwordFan_GetParams(VFX_SwordFanConfig *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_ComposeSwordFan(Vector3 center, Vector3 forward, VFX_SwordFanPreset preset, float outerRadius, float arcDeg, float t01);
void VFX_ComposeSwordFanEx(Vector3 center, Vector3 forward, Vector3 normal, float t01, const VFX_SwordFanConfig *cfg);
int  VFX_SwordFan_Spawn(Vector3 center, Vector3 forward, VFX_SwordFanPreset preset, float outerRadius, float arcDeg, float duration);
int  VFX_SwordFan_SpawnEx(Vector3 center, Vector3 forward, Vector3 normal, const VFX_SwordFanConfig *cfg);
void VFX_SwordFan_Kill(int handle);

// ── QiSwordOrbit: Phi Kiếm Quy Hoàn (Spinning Qi-Sword Inward Spiral Return) ─
// 7..12 translucent pure-qi Jian spirit swords orbiting in contracting spirals
// ("quay vòng vòng") with curved glowing qi-ribbon tails, crackling lightning
// trails, and a central convergence absorption halo (wr8MJJUyttA 00:24–00:27).
typedef enum {
    VFX_QI_SWORD_ORBIT_DOC_CO = 0, // Electric cyan-azure & white spine (Độc Cô Cửu Kiếm)
    VFX_QI_SWORD_ORBIT_SOLAR,      // Golden-white spine & crimson-amber qi
    VFX_QI_SWORD_ORBIT_JADE,       // White-jade spine & emerald wind qi
    VFX_QI_SWORD_ORBIT_PRESET_COUNT
} VFX_QiSwordOrbitPreset;

typedef struct {
    VFX_QiSwordOrbitPreset preset;
    int   swordCount;      // 3..12 translucent pure-qi swords (default 9)
    float startRadius;     // outer spawn ring radius in metres (default 4.85)
    float endRadius;       // convergence inner radius in metres (default 0.22)
    float revolutions;     // full circular orbits during return (default 2.15)
    float swordLength;     // spirit Jian length in metres (default 1.38)
    float baseHeight;      // mean hover height above center in metres (default 0.92)
    float duration;        // total spiral + absorption lifetime in seconds (default 1.35)
    float intensity;       // radiance & coverage gain (default 1.25)
    float bloomBoost;      // HDR bloom scale (default 1.30)
    bool  lightningTails;  // attach crackling VFX_LightningTrail arcs to orbiting swords
    bool  clockwise;       // reverse spin direction
    float seed;            // deterministic angle/height offset seed
} VFX_QiSwordOrbitConfig;

const char             *VFX_QiSwordOrbitPreset_Name(VFX_QiSwordOrbitPreset preset);
VFX_QiSwordOrbitConfig  VFX_QiSwordOrbit_DefaultConfig(VFX_QiSwordOrbitPreset preset);
void                    VFX_QiSwordOrbit_ApplyPreset(VFX_QiSwordOrbitConfig *cfg, VFX_QiSwordOrbitPreset preset);
VFX_QiSwordOrbitConfig *VFX_QiSwordOrbit_GetLiveConfig(void);
int                     VFX_QiSwordOrbit_GetParams(VFX_QiSwordOrbitConfig *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_ComposeQiSwordOrbitEx(Vector3 center, float t01, const VFX_QiSwordOrbitConfig *cfg, Camera3D cam);
int  VFX_QiSwordOrbit_Spawn(Vector3 center, VFX_QiSwordOrbitPreset preset, int swordCount, float startRadius, float duration);
int  VFX_QiSwordOrbit_SpawnEx(Vector3 center, const VFX_QiSwordOrbitConfig *cfg);
void VFX_QiSwordOrbit_Kill(int handle);

// ── Generic mesh VFX: independent particle emitter and surface aura ─────────
typedef enum {
    VFX_MESH_PARTICLE_VARIANT_PLASMA_WISP_STATIC = 0,
    VFX_MESH_PARTICLE_VARIANT_PLASMA_WISP_RISE,
    VFX_MESH_PARTICLE_VARIANT_SMOKE_LIGHT_RISE,
    VFX_MESH_PARTICLE_VARIANT_SMOKE_DARK_RISE,
    VFX_MESH_PARTICLE_VARIANT_FIRE_ROIL,
    VFX_MESH_PARTICLE_VARIANT_EMBER_SPARK_LIFT,
    VFX_MESH_PARTICLE_VARIANT_COUNT
} VFX_MeshParticleVariant;

typedef struct {
    const Mesh *mesh;
    const Model *model;
    Matrix transform;
    VFX_MeshParticleVariant variant;
    VC_MaterialId material;
    float intensity;
    unsigned int seed;
} VFX_MeshParticleEmitterDesc;

int VFX_MeshParticleEmitter_Spawn(const VFX_MeshParticleEmitterDesc *desc);
int VFX_ComposeMeshParticleEmitter(const VFX_MeshParticleEmitterDesc *desc);
void VFX_MeshParticleEmitter_SetTransform(int handle, Matrix transform);
void VFX_MeshParticleEmitter_SetVariant(int handle, VFX_MeshParticleVariant variant);
void VFX_MeshParticleEmitter_SetIntensity(int handle, float intensity01);
void VFX_MeshParticleEmitter_Kill(int handle);
void VFX_KillMeshParticleEmitter(int handle);
const char *VFX_MeshParticleVariant_Name(VFX_MeshParticleVariant variant);

typedef struct {
    Color materialColor;
    float rimWidth;
    float rimIntensity;
    float opacity;
} VFX_MeshSurfaceAuraParams;

typedef enum {
    VFX_MESH_SURFACE_AURA_CYAN = 0,
    VFX_MESH_SURFACE_AURA_VIOLET,
    VFX_MESH_SURFACE_AURA_AMBER,
    VFX_MESH_SURFACE_AURA_EMBER,
    VFX_MESH_SURFACE_AURA_VARIANT_COUNT
} VFX_MeshSurfaceAuraVariant;

const char *VFX_MeshSurfaceAuraVariant_Name(VFX_MeshSurfaceAuraVariant variant);
VFX_MeshSurfaceAuraParams VFX_MeshSurfaceAuraParams_MakeVariant(VFX_MeshSurfaceAuraVariant variant);

void VFX_DrawMeshSurfaceAura(Mesh mesh, Matrix transform,
                             const VFX_MeshSurfaceAuraParams *params);
void VFX_DrawModelSurfaceAura(Model model, Matrix transform,
                              const VFX_MeshSurfaceAuraParams *params);

// ── E6.5i. Ghost of Tsushima Guiding Wind Ribbon (VFX 6) ─────────────────────
void VFX_ComposeGuidingWind(Vector3 startPos, Vector3 targetPos, float progress, Camera3D camera);

// ── E6.7. Light shaft ───────────────────────────────────────────────────────
// Godrays. Camera-facing tapered ribbons that CONVERGE at `from` and widen
// toward `to`, each breathing on its own clock, with a hot narrow core over a
// wide soft one so the luma clears the bloom threshold and E1's streak bloom
// does the rest. Continuous. `width` = the cone's FULL width at `to`, metres.
// NOTE: no soft-particle depth fade (a second sampler unbinds texture0 under
// rlvk), so shafts fade by distance along their own length, not by what they hit.
void VFX_ComposeLightShaft(Vector3 from, Vector3 to, VC_MaterialId mat,
                           float width, float intensity);

// ── H1. Swept trail ─────────────────────────────────────────────────────────
// The swept weapon/body trail: a strip that records where something HAS BEEN,
// instead of sprites re-emitted along its path. Đợt H's first task, because
// `core/trail_system.h` was 18 shipping entry points that no composition used.
//
// `followTransform` is sampled at its ORIGIN every frame and must stay valid
// until VFX_KillTrail (typically a static Matrix on the owning skill).
// `width` is the FULL width in metres at its widest — a CEILING, not a value:
// the drawn width is also capped against the length the tip actually travelled
// (1:20 blade, 1:10 ribbon, 1:40 filament), so a slow or hard-turning weapon
// gets a thin trail rather than a fat stub. `lifetime` is the tail's memory in
// seconds (how long a laid-down point stays in the strip), clamped to 1.0 s by
// TRAIL_HISTORY_COUNT.
//
// ONE-SHOT + POOLED: call once from a state transition, keep the handle, and
// release it. Calling it every frame stacks trails until the pool (8) recycles.
// Kill does not cut the strip out of existence — it stops the feed, and the
// strip drains its own history and fades, which is the wind-down.
//
// Per-instance sheet inputs. A recipe owns geometry, layer ratios and blend;
// the caller owns its visual identity. Pass NULL to the `Ex` functions to use
// the recipe defaults. A non-NULL value has no hidden fallback for flow/mask:
// a zero texture id disables that pass deliberately.
//
// Example:
//   VFX_TrailSurface s = {.texture = body, .flowMap = flow,
//                         .flowSpeed = 0.7f, .flowStrength = 0.18f,
//                         .flowTiling = 1.5f};
//   VFX_ComposeTrailEx(&xf, VC_MAT_WATER, 0.35f, 0.7f,
//                      TRAIL_PRESET_MAIN, &s);
typedef struct {
    Texture2D texture;   // body sheet; id == 0 keeps the recipe default sheet
    Texture2D flowMap;   // RG direction map; id == 0 disables flow distortion
    Texture2D noiseMask; // R erosion mask; id == 0 disables dissolve erosion
    float flowSpeed;
    float flowStrength;
    float flowTiling;
    float dissolve;
    float maskTiling;
} VFX_TrailSurface;

// ── PRIMARY. THE trail ──────────────────────────────────────────────────────
// One composition for every ribbon-shaped trail. What used to be two entry
// points over two private style tables (VFX_ComposeRibbonTrail with
// VFX_RIBBON_*, VFX_ComposeStrandTrail with VFX_STRAND_*) backed by two
// hand-written fragment modes is now one call selecting a row of
// `k_trailPresets[]` — see core/trails/trail_recipe.h for what a row contains
// and core/composition/common/vc_trail.inl for the rows themselves.
//
// `preset` is a TrailPresetId: BLADE / MAIN / WISP / BACKDROP are the swept
// cloth-driven ribbons; ENERGY / SMOKE are the wave-driven strand trails.
//
//   int h = VFX_ComposeTrail(&xf, VC_MAT_FIRE, 0.1f, 2.0f, TRAIL_PRESET_MAIN);
//   VFX_TrailSetWidth(h, 0.0f);   // ramped wind-down
//   VFX_KillTrail(h);             // or let it drain when it stops being fed
//
// The Ex form supplies a per-instance surface (its own sheet/flow map/mask)
// without touching the shared preset row.
int  VFX_ComposeTrail(const Matrix *followTransform, VC_MaterialId mat,
                      float width, float lifetime, TrailPresetId preset);
int  VFX_ComposeTrailEx(const Matrix *followTransform, VC_MaterialId mat,
                        float width, float lifetime, TrailPresetId preset,
                        const VFX_TrailSurface *surface);
/* Copies the same preset appearance used by swept trails into a physical chain.
 * Geometry, lifetime, body and Motion ownership remain with the caller. */
const char *VFX_TrailPreset_Name(TrailPresetId preset);
int  VFX_TrailPresetStrandCount(TrailPresetId preset);
bool VFX_TrailConfigApplyStrandPreset(TrailConfig *cfg, TrailPresetId preset, int strand, VC_MaterialId mat);
bool VFX_TrailConfigApplyPreset(TrailConfig *cfg, TrailPresetId preset, VC_MaterialId mat);
bool VFX_TrailRibbonApplyStrandPreset(TrailRibbonConfig *config, TrailPresetId preset, int strand, VC_MaterialId mat);
bool VFX_TrailRibbonApplyPreset(TrailRibbonConfig *config, TrailPresetId preset, VC_MaterialId mat);
void VFX_TrailSetWidth(int handle, float width01); // ramped, for wind-down
// Per-instance EMISSION lift (the recipe's `hdrGain`, which is what bloom
// catches). Each trail owns a copy of its preset row, so this brightens ONE
// ribbon without editing the shared preset — use it when a dim preset's SHAPE is
// what you want and its brightness is not. 1.0 = the preset's own value.
void VFX_TrailSetHdrGain(int handle, float gain);
void VFX_KillTrail(int handle);
// Immediate cut: the strip is gone this frame instead of draining. For a ribbon
// that is ABSORBED at a destination rather than left behind — pair it with a
// width ramp to nothing over the last stretch, or the cut pops.
void VFX_Trail_Extinguish(int handle);
const TrailRecipe *VFX_TrailGetPresetRecipe(TrailPresetId preset);

// Swept volumes share one renderer and handle pool. Presets either feed a
// shaped plume along a world-space axis or leave a wake along a moving source.
// Spawn once per activation. Stop detaches the source immediately and lets
// the remaining material fade. Kill releases it immediately.
typedef enum {
    VFX_VOLUME_TRAIL_SMOKE_PLUME = 0,
    VFX_VOLUME_TRAIL_STEAM_VENT,
    VFX_VOLUME_TRAIL_FLAME_JET,
    VFX_VOLUME_TRAIL_SOOT_WAKE,
    VFX_VOLUME_TRAIL_FROST_WAKE,
    VFX_VOLUME_TRAIL_ARCANE_WAKE,
    VFX_VOLUME_TRAIL_INCENSE_THREAD,
    VFX_VOLUME_TRAIL_CINDER_COLUMN,
    VFX_VOLUME_TRAIL_JADE_VORTEX,
    VFX_VOLUME_TRAIL_GROUND_FOG,
    VFX_VOLUME_TRAIL_EMBER_WAKE,
    VFX_VOLUME_TRAIL_DUST_SKID,
    VFX_VOLUME_TRAIL_INK_WAKE,
    VFX_VOLUME_TRAIL_THUNDER_WAKE,
    VFX_VOLUME_TRAIL_VENOM_WAKE,
    VFX_VOLUME_TRAIL_VENOM_COLUMN,
    VFX_VOLUME_TRAIL_SOLAR_METEOR,
    VFX_VOLUME_TRAIL_DRAGON_BREATH,
    VFX_VOLUME_TRAIL_FIRE_TORNADO,
    VFX_VOLUME_TRAIL_WATER_TORRENT,
    VFX_VOLUME_TRAIL_SAND_DEVIL,
    VFX_VOLUME_TRAIL_TAIJI_YIN_YANG,
    VFX_VOLUME_TRAIL_SWORD_QI_WAKE,
    VFX_VOLUME_TRAIL_PRESET_COUNT,
} VFX_VolumeTrailPreset;

typedef enum {
    VFX_VOLUME_SMOKE  = 0, // absorbing gaseous volume wake (smoke, dark miasma, dust)
    VFX_VOLUME_FIRE   = 1, // blazing flame volume wake
    VFX_VOLUME_STEAM  = 2, // wispy water vapor / steam wake
    VFX_VOLUME_ENERGY = 3, // glowing magical energy / plasma wake with filament core
    VFX_VOLUME_INK    = 4, // sumi-e ink wash / calligraphic miasma volume
    VFX_VOLUME_KIND_COUNT,
    // Compatibility aliases
    VOL_ENERGY = VFX_VOLUME_ENERGY,
    VOL_SMOKE  = VFX_VOLUME_SMOKE,
    VOL_FIRE   = VFX_VOLUME_FIRE,
} VFX_VolumeKind;

typedef enum {
    VFX_VOLUME_PROFILE_PLUME  = 0, // widens from source to tail (smoke, steam, dust)
    VFX_VOLUME_PROFILE_COMET  = 1, // wide near head, tapers to wispy needle tail
    VFX_VOLUME_PROFILE_JET    = 2, // narrow nozzle -> full body -> tapered flame/water tip
    VFX_VOLUME_PROFILE_COLUMN = 3, // broad column/vortex with pinched crown
    VFX_VOLUME_PROFILE_COUNT,
} VFX_VolumeProfile;

typedef struct {
    int preset;            // VFX_VolumeTrailPreset, stored as int for the inspector
    VFX_VolumeKind kind;
    int material;          // VC_MaterialId, or VC_MAT_COUNT for the authored tint
    Color tint;            // head / source palette for this preset
    bool fixed;
    float radius;
    float span;            // plume reach in metres, or wake history in seconds (up to 3.0s)
    float narrowRadius;    // fraction of the radius at the source
    float taper;
    float noise;
    float scroll;
    float tile;
    float opacity;         // optical density multiplier
    float emission;        // core and corona multiplier (>0 enables premultiplied glow)
    float churn;
    float offset;
    float rise;            // m/s, signed vertical drift (or flow speed for fixed plumes)
    float sway;
    float helix;
    float fade;            // seconds after Stop
    float aspect;          // vertical scale of the swept section
    float puffs;           // radius modulation, as a fraction
    float puffRate;        // convected pulses per second
    float bend;            // plume tip deflection in radii
    float turns;           // number of centreline turns along the plume
    float tailFade;        // start of old-end fade along the sweep
    // Append-only visual & lifecycle extensions (zero = safe default)
    Color tailTint;        // far-end RGB tint (a == 0 -> inherit head tint)
    int profileShape;      // VFX_VolumeProfile, stored as int for inspector
    float headFade;        // source-end fade-in fraction (0 -> auto: 0.03 wake / 0.10 fixed)
    float erode;           // silhouette noise erosion strength [0..1]
    float litStrength;     // 3D scene lighting response [0..1]
    float softFade;        // terrain/character depth contact fade distance in metres
    float shimmer;         // high-frequency plasma shimmer [0..0.3]
    float blackbody;       // fire blackbody radiance blend [0..1]
    Vector3 drift;         // optional 3D world drift velocity (zero -> uses rise on +Y)
    VFXPriority priority;  // eviction priority (default VFX_PRIORITY_LOW)
    unsigned int seed;     // 0 = auto-seeded per spawn to prevent twin lockstep
    // Structural archetype controls (zero = smooth single-shell round tube)
    float twistSpeed;      // circumferential swirl speed around funnel (vortices/tornadoes)
    int   flutes;          // cross-section rib count (3..4 for braided water/tornado/qi)
    float fluteAmp;        // rib radial depth [0..0.4]
    float fluteTwist;      // helical rib twist turns along the tube
    float crescentArch;    // curved crescent arch for flat blade/slash ribbons
    float fresnelSpec;     // grazing liquid/ice specular & foam rim highlight
    float rimHalo;         // inverted dark-core / luminous calligraphic rim glow
    float coreWidth;       // >0 activates concentric 2nd shell at coreWidth * radius
    float coreWhiten;      // whiten factor [0..1] on 2nd shell
    float coreAlpha;       // alpha multiplier on 2nd shell (0 -> 0.75)
    float coreScroll;      // scroll multiplier on 2nd shell (0 -> 1.45)
} VFX_VolumeTrailConfig;

VFX_VolumeTrailConfig VFX_VolumeTrail_DefaultConfig(void);
void VFX_VolumeTrail_ApplyPreset(VFX_VolumeTrailConfig *cfg, VFX_VolumeTrailPreset preset);
int VFX_VolumeTrail_GetParams(VFX_VolumeTrailConfig *cfg, VFX_ParamDef *out, int max);
int VFX_VolumeTrail_SpawnEx(const VFX_VolumeTrailConfig *cfg, Vector3 origin,
                           Vector3 axis, const Matrix *followTransform);
// Edit an active configured trail without clearing its history or clock.
// Source mode is fixed at spawn. A mode change requires a new instance.
bool VFX_VolumeTrail_UpdateConfig(int handle, const VFX_VolumeTrailConfig *cfg);
bool VFX_VolumeTrail_IsActive(int handle);
// Live origin/axis aiming for fixed plumes, directional jets and conduits.
void VFX_VolumeTrail_SetOriginAxis(int handle, Vector3 origin, Vector3 axis);
// Live 3D wind/drift velocity for moving wakes.
void VFX_VolumeTrail_SetDrift(int handle, Vector3 worldDrift);
// Cheap per-frame emission intensity multiplier for channeling/charging skills.
void VFX_VolumeTrail_SetEmissionScale(int handle, float scale);

const char *VFX_VolumeTrailPreset_Name(VFX_VolumeTrailPreset preset);
// Fixed presets use origin and axis (zero means up). Wake presets require a
// caller-owned transform valid until Stop or Kill, and sample its translation.
// Scale multiplies the authored dimensions. Pass 1 for the default size.
// Returns a nonnegative handle, or -1 for invalid input or an exhausted pool.
int VFX_VolumeTrail_Spawn(VFX_VolumeTrailPreset preset, Vector3 origin,
                         Vector3 axis, const Matrix *followTransform, float scale);

typedef enum {
    VFX_COLUMN_SMOKE = 0,
    VFX_COLUMN_FIRE,
    VFX_COLUMN_STEAM,
    VFX_COLUMN_ENERGY,
    VFX_COLUMN_KIND_COUNT
} VFX_ColumnKind;

int  VFX_ComposeSmokeColumn(Vector3 pos, VC_MaterialId mat, float radius,
                            float height, VFX_ColumnKind kind, bool funnel);
void VFX_SmokeColumn_Stop(int handle);

int  VFX_ComposeVolumeTrail(const Matrix *followTransform, VC_MaterialId mat,
                            float radius, float lifetime, VFX_VolumeKind kind, bool funnel);
int  VFX_ComposeVolumeTrailEx(const Matrix *followTransform, VC_MaterialId mat,
                               float radius, float lifetime, VFX_VolumeKind kind,
                               const VFX_TrailSurface *surface);
void VFX_VolumeTrail_Stop(int handle);
void VFX_KillVolumeTrail(int handle);
// ── H2. Ground wave ─────────────────────────────────────────────────────────
// An expanding ring of ground-CONFORMING geometry: it rises, it has a lip whose
// crest leads, and its inner face is brighter than its outer one — the thing a
// flat additive decal cannot do. `radius` is where the front arrives at t01 = 1,
// in metres. `heightFn` (procedural_mesh_utils.h) is sampled per vertex so the
// wave follows a slope instead of clipping through it; pass NULL for flat at
// `center.y`. Additive and unlit with an AUTHORED shading gradient — a lit
// material on ground geometry is black-on-black in the night arena
// The terrain sampler almost every caller wants: the ACTIVE map's ground height.
// Pass it as `heightFn` (with ud = NULL). Passing NULL instead gives a flat ring
// at center.y, which looks correct on level ground and wrong on any slope.
float VFX_GroundHeightFromMap(float worldX, float worldZ, void *unused);
bool VFX_GroundSurfaceFromMap(float worldX, float worldZ, Vector3 *outPosition,
                              Vector3 *outNormal, void *unused);

// PURGE (27/08/2026): `VFX_ComposeSparkTrail` and `vc_spark_trail.inl` are DELETED
// at the owner's call — "nó rất xấu". It was a primary whose entire subject was ONE
// additive dash with a curved tail, and at any size that actually read on screen it
// read as a dash: RIFT BOLT's first capture had a single shed spark crossing the husk
// as a bright bar with a post-FX streak star on it. Same rule as the F0 purge in
// `core/skill_helper.h` — the NAME is gone rather than pointed at something else.
//
// Its two consumers went with it: RIFT BOLT's debris layer was cut, and CONTACT SPARK
// — which only ever used the shared curves and the 1:28 aspect, never the entry point —
// now owns them itself as `CONTACT_SPARK_ASPECT` / `s_contactSparkWidth`. A future
// debris primitive is a fresh authoring job, not a revival of this one.

// PURGE (17/08/2026): `VFX_ComposeProjectile` / `VFX_KillProjectile` and
// `vc_projectile.inl` are DELETED, with deliberately no successor. It was measured, not
// judged: of the three largest in-band effects it scored worst on every axis on a bright
// background — it lost 79% of its body area, attenuated only 28.7% of its own footprint
// (i.e. it was riding on added light, §4/§5.7), and its internal structure collapsed 10x.
// Numbers and method: `third_party/vulkan/docs/BRIGHT_BACKGROUND_VFX_SPEC.md` §11b,
// reproducible via `scripts/render_vfx_matrix.sh`.
//
// It had no gameplay consumer — the only caller was the sandbox NEWFX fixture. Following
// the F0 purge rule in `core/skill_helper.h`: the names are gone rather than pointed at
// something else, because an alias that quietly changes meaning is how a purge turns into
// a mystery. Rebuilding a bolt is a fresh authoring job, and §5.2–5.6 is the recipe.
//
// NOTE `VFX_ComposeVolumeTrail` SURVIVES this. It was the projectile's field layer, but
// it is also a fixture of its own and its shader `core/trails/shaders/trail_volume.fs` is
// shared with the trail system's volume tubes and with SMOKE COLUMN — deleting the
// projectile does not remove the structure-collapse defect measured in that shader.

// ── PRIMARY: RIFT BOLT — the projectile head the purge above asked for ──────
// A flying HOLLOW SHELL with a wake of one straight spine and three loose
// spiralling threads. It composes rather than renders: the head is a FlowShield
// instance, the wake is four swept trails, and this composition owns the
// lifecycle, the heading, the speed and the geometry that ties them together.
//
// IT DRAWS NOTHING ITSELF (owner, 27/08/2026: "bản rỗng thì cứ dùng flow shield
// thôi sao phải phức tạp?"). An earlier version carried its own two-wall shell
// shader — a second copy of the hollow membrane, the far-then-near draw order
// and the refraction that vc_flow_shield.inl already owned. `rift_bolt.fs` is
// deleted rather than kept behind a flag.
//
// KNOWN COST OF THAT REUSE, measured: FlowShield's vein field is authored for a
// ~1.5 m dome (`flow_shield_vein_scale`, a GLOBAL tunable it shares with the
// real shield). On a 0.08 m bolt the same filament count lives in about a
// twentieth of the screen area and averages out, so the head has very little
// internal contrast: `absvar` on white 6.7 against 33.2 for the purpose-built
// shell it replaced, `darken%` 73.7 against 84.2. Giving FlowShield a
// per-instance vein scale would fix it and is an API change to an
// owner-approved effect, so it is not made here.
//
// `followTransform` is sampled at its ORIGIN every frame and must stay valid
// until the handle is released (a static Matrix on the owning skill, exactly
// like the trails). The bolt DERIVES its heading and speed from that motion —
// there is no direction argument — so a skill that steers its projectile only
// moves the matrix it was already moving.
//
// SCALE. `radius` is the shell radius in metres; the authoring band is
// 0.06-0.12 and the default is 0.08 (0.16 m across, a fist). That is BELOW root
// CLAUDE.md's 0.10-0.20 mesh band, on the owner's call: a thrown bolt is the
// smallest thing the band covers and reads as a projectile rather than an orb
// only well under fire_ball's 0.25 m combat collider. Every wake width and
// twist radius is a multiple of this, so one number rescales the whole effect.
//
// NOTE FlowShield takes a GROUND point and lifts the sphere half a radius above
// it (SHIELD_BURIED_LIFT); this composition cancels that, so `pos` here really
// is the centre. See RiftBolt_ShieldAnchor.
//
// ONE-SHOT + POOLED (6). Call once from a state transition, keep the handle,
// release it. Stop ends the FEED — shell and ribbons each fade over their own
// Batch helpers for the restored water stream: bind the tube shader once and
// draw N streams inside, instead of a Begin/End per projectile. Not generated —
// the scan only picks up VFX_Compose* entry points.
void VFX_BeginWaterStreams(float time);
void VFX_EndWaterStreams(void);

// Ends trail emission while preserving the laid ribbon so it drifts and
// dissolves on its own. VFX_KillTrail(handle) remains available for an
// immediate cut.
void VFX_Trail_Stop(int trailId);

typedef enum {
    VFX_RIBBON_BURST_OUTWARD = 0,         // Radial outward burst from center
    VFX_RIBBON_BURST_CONVERGE,            // Outer shell strands rushing inward into center
    VFX_RIBBON_BURST_VORTEX_CONVERGE,     // Swirling spiral strands converging into center
    VFX_RIBBON_BURST_VORTEX_OUTWARD,      // Swirling spiral strands erupting outward
    VFX_RIBBON_BURST_FOUNTAIN,            // Upward cone eruption with gravity arc
    VFX_RIBBON_BURST_STATIC,              // Stationary radial star strands at center
    VFX_RIBBON_BURST_VARIANT_COUNT
} VFX_RibbonBurstVariant;

typedef struct {
    VFX_RibbonBurstVariant variant;
    TrailPresetId trailPreset;
    int material;             // VC_MaterialId, or VC_MAT_COUNT for preset's authored palette
    int count;                // Strand count (1..28)
    float scale;              // Overall spatial/length scale
    float speed;              // Launch/travel speed in m/s (<=0 uses variant default)
    float swirlSpeed;         // Angular swirl speed in rad/s for vortex variants (<=0 uses default)
    float gatherRadius;       // Outer shell radius in m for converge variants (<=0 uses default)
    float lengthScale;        // Multiplier on strand length
    float widthScale;         // Multiplier on strand width
    float lifetimeScale;      // Multiplier on strand lifetime
    float coneAngleDeg;       // 180 = full sphere; <180 = cone around axis
    Vector3 axis;             // Axis/normal (zero defaults to {0, 1, 0})
} VFX_RibbonBurstConfig;

const char *VFX_RibbonBurstVariant_Name(VFX_RibbonBurstVariant variant);
VFX_RibbonBurstConfig VFX_RibbonBurst_DefaultConfig(void);
VFX_RibbonBurstConfig *VFX_RibbonBurst_GetLiveConfig(void);
int VFX_RibbonBurst_GetParams(VFX_RibbonBurstConfig *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_ComposeRibbonBurstEx(Vector3 pos, const VFX_RibbonBurstConfig *cfg);
void VFX_ComposeRibbonBurstVariant(Vector3 pos, VC_MaterialId matId, float scale, float severity01, VFX_RibbonBurstVariant variant);

typedef enum {
    VFX_DECAL_VARIANT_IMPACT = 0,
    VFX_DECAL_VARIANT_SCORCH,
    VFX_DECAL_VARIANT_FROST,
    VFX_DECAL_VARIANT_COUNT
} VFX_DecalVariant;

const char *VFX_DecalVariant_Name(VFX_DecalVariant variant);

typedef enum {
    VFX_SURFACE_PARTICLE_RING_VARIANT_DUST = 0,
    VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_PUFF_DARK,
    VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_WISP,
    VFX_SURFACE_PARTICLE_RING_VARIANT_ENERGY_WISP,
    VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_PUFF_DENSE,
    VFX_SURFACE_PARTICLE_RING_VARIANT_PLASMA_VORTEX,
    VFX_SURFACE_PARTICLE_RING_VARIANT_SMOKE_ROIL,
    VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_ROIL,
    VFX_SURFACE_PARTICLE_RING_VARIANT_FIREBALL,
    VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_TONGUE,
    VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_VOLUME,
    VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_DUST,
    VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_FIRE_PUFF,
    VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_FIRE_TONGUE,
    VFX_SURFACE_PARTICLE_RING_VARIANT_SPARK_RING,
    VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT
} VFX_SurfaceParticleRingVariant;

typedef VFX_SurfaceParticleRingVariant VFX_ParticleRingVariant;

const char *VFX_SurfaceParticleRingVariant_Name(VFX_SurfaceParticleRingVariant variant);
const char *VFX_ParticleRingVariant_Name(VFX_ParticleRingVariant variant);

// Spatial plane/angle of the expanding particle ring.
// Elevation adds along world +Y from `pos`; gameplay callers passing an already
// airborne world center should set `orientation = CUSTOM`, explicit `normal`,
// and `elevation = 0.0f`.
typedef enum {
    VFX_PARTICLE_RING_ORIENT_GROUND = 0,     // Horizontal XZ ring hugging ground contact
    VFX_PARTICLE_RING_ORIENT_AIR_HORIZONTAL, // Elevated horizontal XZ ring floating in mid-air
    VFX_PARTICLE_RING_ORIENT_VERTICAL,       // Upright ring perpendicular to ground (facing yaw)
    VFX_PARTICLE_RING_ORIENT_TILTED_45,      // Diagonal 45-degree mid-air ring
    VFX_PARTICLE_RING_ORIENT_CROSS_PLANES,   // Twin intersecting +/-45-degree mid-air rings
    VFX_PARTICLE_RING_ORIENT_CUSTOM,         // Explicit `normal` (or pitchDeg/yawDeg if zero)
    VFX_PARTICLE_RING_ORIENT_COUNT
} VFX_ParticleRingOrientation;

typedef enum {
    VFX_PARTICLE_RING_PRESET_CUSTOM = 0,
    VFX_PARTICLE_RING_PRESET_GROUND_DUST,    // Ground-hugging dust blast with gentle upward flare
    VFX_PARTICLE_RING_PRESET_AIR_SHOCK_RING, // Upright mid-air sonic/qi pressure ring
    VFX_PARTICLE_RING_PRESET_FIRE_HALO,      // Diagonal 45-degree ray-marched flame halo
    VFX_PARTICLE_RING_PRESET_FIRE_BLAST_WALL,// Upright vertical roaring fire ring
    VFX_PARTICLE_RING_PRESET_PLASMA_GATE,    // Upright swirling plasma vortex ring + sparks
    VFX_PARTICLE_RING_PRESET_SMOKE_COLLAR,   // Elevated horizontal roiling smoke collar
    VFX_PARTICLE_RING_PRESET_QI_SPARK_RING,  // Upright radial velocity-stretched spark ring
    VFX_PARTICLE_RING_PRESET_CROSS_CLASH,    // Twin intersecting mid-air energy shock rings
    VFX_PARTICLE_RING_PRESET_COUNT
} VFX_ParticleRingPreset;

typedef struct VFX_ParticleRingConfig {
    VFX_ParticleRingPreset      preset;
    VFX_ParticleRingVariant     variant;
    VFX_ParticleRingOrientation orientation;
    VC_MaterialId               material;

    Vector3 normal;          // Optional explicit ring axis (CUSTOM); zero uses pitch/yaw
    float   pitchDeg;        // Ring axis tilt from +Y (0=ground XZ, 45=tilted, 90=vertical)
    float   yawDeg;          // Horizontal heading of tilted/vertical ring axis (-180..180)
    float   elevation;       // Height offset along world +Y from anchor pos (metres)

    float   scale;           // Spatial scale (metres)
    float   severity01;      // Population & energy intensity [0..1]
    float   innerRadius;     // Starting R1 radius as multiple of scale
    float   arcSpanDeg;      // Angular sweep (60..360; <360 creates a crescent arc)
    float   tiltOutDeg;      // Launch cone flare off the ring plane (-45..+45 deg)
    float   speedMul;        // Outward expansion velocity multiplier
    float   drag;            // Linear drag s^-1
    float   gravityScale;    // Gravity multiplier (0 keeps mid-air rings crisp)
    float   swirlSpin;       // Tangential spin kick (m/s scaled by speed & scale)

    float   opacityMul;      // Opacity/density multiplier
    float   lifetimeMul;     // Lifetime multiplier
    float   particleSizeMul; // Particle radius multiplier
    float   accentRatio;     // [0..1] secondary grit (dust/smoke) or stretched sparks (energy/fire)
    float   lobeStrength;    // [0..1] organic 2-3 lobe speed/radius asymmetry
    bool    velocityAlign;   // Align billboards along velocity vector (streaks/blades)
    Color   tintOverride;    // alpha > 0 overrides default variant base tint
} VFX_ParticleRingConfig;

const char *VFX_ParticleRingOrientation_Name(VFX_ParticleRingOrientation orientation);
const char *VFX_ParticleRingPreset_Name(VFX_ParticleRingPreset preset);
VFX_ParticleRingConfig VFX_ParticleRing_DefaultConfig(void);
void VFX_ParticleRing_ApplyPreset(VFX_ParticleRingConfig *cfg, VFX_ParticleRingPreset preset);
VFX_ParticleRingConfig *VFX_ParticleRing_GetLiveConfig(void);
int  VFX_ParticleRing_GetParams(VFX_ParticleRingConfig *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_ComposeParticleRingEx(Vector3 pos, const VFX_ParticleRingConfig *cfg);
void VFX_ComposeParticleRingPreset(Vector3 pos, Vector3 normal, VFX_ParticleRingPreset preset,
                                   VC_MaterialId matId, float scale, float severity01);

typedef enum {
    VFX_IMPACT_DUST_VARIANT_DUST_PUFF = 0,
    VFX_IMPACT_DUST_VARIANT_DARK_SMOKE_PUFF,
    VFX_IMPACT_DUST_VARIANT_SMOKE_WISP,
    VFX_IMPACT_DUST_VARIANT_ENERGY_WISP,
    VFX_IMPACT_DUST_VARIANT_SHADER_DUST,
    VFX_IMPACT_DUST_VARIANT_COUNT
} VFX_ImpactDustVariant;

const char *VFX_ImpactDustVariant_Name(VFX_ImpactDustVariant variant);

// Spatial geometry of the contact dust event (what hit what).
typedef enum {
    VFX_IMPACT_DUST_SHAPE_BURST = 0,   // Radial 360-degree burst with slight lift (general hit / default)
    VFX_IMPACT_DUST_SHAPE_DIRECTIONAL, // High-speed forward cone along `direction` (punch, kick, palm strike)
    VFX_IMPACT_DUST_SHAPE_FAN_PLANE,   // Thin equatorial disc perpendicular to `direction` (clash, parry)
    VFX_IMPACT_DUST_SHAPE_GROUND_RING, // Low ground-hugging apron + central billow (slam, stomp, landing)
    VFX_IMPACT_DUST_SHAPE_BACK_WAKE,   // Entry collar + elongated slipstream wake (pierce, knockback)
    VFX_IMPACT_DUST_SHAPE_COUNT
} VFX_ImpactDustShape;

// Wuxia combat presets combining shape, physical medium, snap-to-hang drag and layer mix.
typedef enum {
    VFX_IMPACT_DUST_PRESET_CUSTOM = 0,
    VFX_IMPACT_DUST_PRESET_PUNCH,       // Tight ivory flour snap + short directional cone + crisp specks
    VFX_IMPACT_DUST_PRESET_PALM_STRIKE, // Heavy chuong luc: wide billowing fan + collar + lingering haze
    VFX_IMPACT_DUST_PRESET_KICK,        // Sweeping kick: elongated spray + velocity streaks + airborne grit
    VFX_IMPACT_DUST_PRESET_CLASH,       // Skill/weapon clash: double-sided perpendicular disc + dense core
    VFX_IMPACT_DUST_PRESET_GROUND_SLAM, // Slam/landing: heavy ground-hugging earth apron + soil specks
    VFX_IMPACT_DUST_PRESET_QI_IMPACT,   // Internal-energy hit: backlit flour mist tinted by element glow
    VFX_IMPACT_DUST_PRESET_FOOTSTEP,    // Light footfall: low-budget, soft fade
    VFX_IMPACT_DUST_PRESET_COUNT
} VFX_ImpactDustPreset;

// Physical powder medium controlling base albedo, core shadow tint, scatter and fallout weight.
typedef enum {
    VFX_IMPACT_DUST_MEDIUM_AUTO = 0,   // Blend warm dust/flour with `material` (legacy compatibility)
    VFX_IMPACT_DUST_MEDIUM_FLOUR,      // Classic wuxia film chalk/wheat flour (warm ivory, high hang)
    VFX_IMPACT_DUST_MEDIUM_EARTH,      // Dry loess/arena sand & soil (warm ochre, heavier grit)
    VFX_IMPACT_DUST_MEDIUM_SNOW,       // Cold snow / frost powder (cool alabaster, steel shadow)
    VFX_IMPACT_DUST_MEDIUM_ASH,        // Charcoal / scorched soot (slate dark core)
    VFX_IMPACT_DUST_MEDIUM_STONE,      // Limestone / granite dust (cool pale grey, dense grit)
    VFX_IMPACT_DUST_MEDIUM_QI_MIST,    // Element-tinted qi powder mist with soft backlit rim
    VFX_IMPACT_DUST_MEDIUM_COUNT
} VFX_ImpactDustMedium;

typedef struct VFX_ImpactDustConfig {
    VFX_ImpactDustPreset  preset;
    VFX_ImpactDustVariant variant;      // Surface renderer: flipbook variants or zero-texture SHADER_DUST
    VFX_ImpactDustShape   shape;        // Contact geometry
    VFX_ImpactDustMedium  medium;       // Palette & powder physics preset
    VC_MaterialId         material;     // Element tint contribution (AUTO / QI_MIST / ENERGY_WISP)

    Vector3 direction;                  // Strike axis or surface normal; zero falls back to +Y
    float   scale;                      // Spatial scale in metres (1.0 ~= limb strike, 1.5 ~= heavy palm)
    float   severity01;                 // Impact force [0..1]: scales count, snap speed, density & grit
    float   coneAngleDeg;               // Half-angle for DIRECTIONAL / BACK_WAKE (12..85 deg)
    float   speedMul;                   // Initial burst velocity multiplier
    float   hangDrag;                   // Exponential air drag s^-1 (high = cinematic flour snap-to-hang)
    float   opacityMul;                 // Coverage/density multiplier
    float   lifetimeMul;                // Duration multiplier
    float   buoyancy;                   // Gentle vertical drift m/s^2 (negative settles, positive rises)
    float   backlitStrength;            // Forward Mie scattering gain [0..2.5]
    float   recoilRatio;                // [0..1] fraction of spray kicked backward/sideways along contact

    float   coreRatio;                  // [0..1] hero impact core billow
    float   streakRatio;                // [0..1] high-velocity stretched powder jets
    float   gritRatio;                  // [0..1] crisp fine flour/soil flecks
    float   ringRatio;                  // [0..1] equatorial/ground shock collar puffs

    Color   tintOverride;               // alpha > 0 overrides medium base color
    Color   shadowOverride;             // alpha > 0 overrides medium core shadow color
    bool    collideGround;              // Let grit/low skirt bounce/slide on ground plane
    float   groundY;                    // Floor elevation when collideGround && !useWorldGround
    bool    useWorldGround;             // Sample map terrain height via VFX_GroundHeightFromMap
} VFX_ImpactDustConfig;

const char *VFX_ImpactDustShape_Name(VFX_ImpactDustShape shape);
const char *VFX_ImpactDustPreset_Name(VFX_ImpactDustPreset preset);
const char *VFX_ImpactDustMedium_Name(VFX_ImpactDustMedium medium);
VFX_ImpactDustConfig VFX_ImpactDust_DefaultConfig(void);
void VFX_ImpactDust_ApplyPreset(VFX_ImpactDustConfig *cfg, VFX_ImpactDustPreset preset);
VFX_ImpactDustConfig *VFX_ImpactDust_GetLiveConfig(void);
int  VFX_ImpactDust_GetParams(VFX_ImpactDustConfig *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_ComposeImpactDustEx(Vector3 pos, const VFX_ImpactDustConfig *cfg);
void VFX_ComposeImpactDustPreset(Vector3 pos, Vector3 direction, VFX_ImpactDustPreset preset,
                                 VC_MaterialId matId, float scale, float severity01);

/* Receiver vocabulary is deliberately supplied by gameplay/collision. The map
 * sampler owns geometry and normals, not a semantic material classification. */
typedef enum {
    VFX_IMPACT_SURFACE_EARTH = 0,
    VFX_IMPACT_SURFACE_FIRE,
    VFX_IMPACT_SURFACE_WOOD,
    VFX_IMPACT_SURFACE_METAL,
    VFX_IMPACT_SURFACE_WATER,
    VFX_IMPACT_SURFACE_COUNT
} VFX_ImpactSurface;

typedef struct {
    Vector3 position;
    Vector3 normal;
    VC_MaterialId material;
    VFX_ImpactSurface surface;
    float scale;
    float severity01;
} VFX_SurfaceImpactEvent;

/* One collision event, composed from existing dust, decal, spark and fluid
 * primitives. It owns no pool and is safe to call from projectiles or skills. */
void VFX_SurfaceImpact_Emit(const VFX_SurfaceImpactEvent *event);

// ── Primary VFX: Wood Growth Vine & Tendril (RMF + Growth Dynamics) ─────────
typedef enum {
    WOOD_VINE_VARIANT_SERPENTINE = 0, // Organic free-space searching tendril
    WOOD_VINE_VARIANT_ENTANGLE,       // Helical wrap & constrict around target model
    WOOD_VINE_VARIANT_SPIKE_SPEAR,    // Explosive straight piercing wooden javelin/spear
    WOOD_VINE_VARIANT_ANCIENT_ROOT,   // Heavy gnarled ground crawler hugging terrain
    WOOD_VINE_VARIANT_SEED_SPROUT,    // Ground seed impact eruption with uncurling shoots
    WOOD_VINE_VARIANT_BAMBOO,         // Jointed culm pinned to startPos and targetPos
    WOOD_VINE_VARIANT_COUNT
} VFX_WoodVineVariant;

typedef enum {
    WOOD_VINE_STYLE_JADE_EMERALD = 0, // Dark bog-oak + brilliant cyan-jade veins (High contrast on grass)
    WOOD_VINE_STYLE_BLOOD_BRAMBLE,    // Mahogany bark + blazing ruby/cinnabar veins (Red vs green grass)
    WOOD_VINE_STYLE_GOLDEN_AMBER,     // Ancient ironwood + molten golden-amber veins
    WOOD_VINE_STYLE_WITHER_GHOST,     // Silver weathered timber + eerie violet soul veins
    WOOD_VINE_STYLE_COUNT
} VFX_WoodVineStyle;

// ── Wuxing Elemental Reaction States (Universal for Botanical Systems) ───────
typedef enum {
    WOOD_REACTION_NORMAL = 0,    // Normal organic growth (Dormant/Standard)
    WOOD_REACTION_WATER,         // Thủy sinh Mộc: Hydration bloom (leaves & flowers emerge)
    WOOD_REACTION_METAL,         // Kim khắc Mộc: Severed cut (cut tip drops, stump withers)
    WOOD_REACTION_FIRE,          // Hỏa thiêu Mộc: Combustion (charcoal embers & ash dissolve)
    WOOD_REACTION_COUNT
} VFX_WoodReactionState;

const char* VFX_WoodReactionState_Name(VFX_WoodReactionState state);

// ── Modular Child Combination Presets (Composite VFX assembly) ──────────────
typedef enum {
    WOOD_VINE_COMBO_AUTO = 0,         // Auto: dynamic reaction & style driven
    WOOD_VINE_COMBO_BARE_STEM,        // Bare stem: bark only, no thorns/foliage
    WOOD_VINE_COMBO_THORNY_BRAMBLE,   // Bramble: bark + thorns
    WOOD_VINE_COMBO_LEAFY_TENDRIL,    // Leafy vine: bark + thorns + foliage leaves
    WOOD_VINE_COMBO_LOTUS_BLOOM,      // Sacred Lotus: foliage + Lotus flowers
    WOOD_VINE_COMBO_ORCHID_BLOOM,     // Celestial Orchid: foliage + Orchid flowers
    WOOD_VINE_COMBO_PLUM_BLOSSOM,     // Ironwood Plum: foliage + Plum Blossom flowers
    WOOD_VINE_COMBO_FULL_FLOURISH,    // Full flourish: twin + thorns + leaves + flowers
    WOOD_VINE_COMBO_WITHERED_AUTUMN,  // Withered autumn: withered browning foliage
    WOOD_VINE_COMBO_COUNT
} VFX_WoodVineCombo;

const char* VFX_WoodVineCombo_Name(VFX_WoodVineCombo combo);

// ── Leaf Shapes & Flower Types (Atomic Botanical Components) ────────────────
typedef enum {
    WOOD_LEAF_SHAPE_OVAL = 0,    // Broadleaf / oval blade (verdant, jade)
    WOOD_LEAF_SHAPE_WILLOW,      // Slender elongated tendril blade
    WOOD_LEAF_SHAPE_MAPLE,       // Lobed / serrated bramble blade (blood bramble)
    WOOD_LEAF_SHAPE_COUNT
} VFX_WoodLeafShape;

const char* VFX_WoodLeafShape_Name(VFX_WoodLeafShape shape);

typedef enum {
    WOOD_FLOWER_TYPE_LOTUS = 0,     // Sacred Jade Lotus (multi-tier chalice petals)
    WOOD_FLOWER_TYPE_ORCHID,        // Wild Celestial Orchid (asymmetric fan petals)
    WOOD_FLOWER_TYPE_PLUM_BLOSSOM,  // Five-petal Ironwood Plum Blossom (apricot/ruby blossom)
    WOOD_FLOWER_TYPE_COUNT
} VFX_WoodFlowerType;

const char* VFX_WoodFlowerType_Name(VFX_WoodFlowerType type);

// ── Universal VFX Socket Contract (Anchor points for child attachment) ──────
// Generalized attachment anchor across all elemental composite effects.
typedef struct VFX_Socket {
    Vector3 pos;        // Surface attachment origin in world space
    Vector3 normal;     // Outward normal vector (perpendicular to parent surface)
    Vector3 tangent;    // Direction along the parent spine / flow axis
    union {
        float param;    // Normalized distance along parent curve/spine [0..1]
        float arc;      // Botanical alias
    };
    union {
        float scale;    // Local parent thickness / radius scale (metres)
        float stemRadius; // Botanical alias
    };
} VFX_Socket;

// Botanical alias: 100% binary and source field compatible
typedef struct VFX_Socket VFX_BotanicalSocket;

// ── Atomic Wood Leaf Configuration ──────────────────────────────────────────
typedef struct {
    bool  attached;               // true: anchored to host sockets; false: free physical airborne simulation
    Vector3 origin;               // center of spawn/distribution (metres)
    float radius;                 // dispersion radius (metres)
    int   count;                  // number of leaves N (e.g. 16 to hundreds)
    float mass;                   // Mass override in kg; <=0 derives from sheet material
    Vector3 initialVelocity;      // ejection velocity in m/s
    float velocitySpread;         // velocity scatter in m/s
    const VFX_BotanicalSocket *sockets; // Surface attachment sockets (when attached == true)
    int   socketCount;
    float growth;                 // Growth emergence progress [0..1]
    float wither;                 // Decay/wither progress [0..1]
    float swayAmp;                // Flutter sway under wind (metres)
    float size;                   // Blade scale in metres; <=0 uses species dimensions (oval blade 8 cm)
    VFX_WoodLeafShape shape;
    VFX_WoodVineStyle style;
    unsigned int seed;
    BodyLaminaPreset bodyMaterial; /* Zero selects dry leaf; defaults select fresh. Positive mass overrides derived mass. */
} VFX_WoodLeavesConfig;

VFX_WoodLeavesConfig VFX_WoodLeaves_DefaultConfig(void);
void                 VFX_ComposeWoodLeaves(const VFX_WoodLeavesConfig *config);

// ── Atomic Wood Flower Configuration ────────────────────────────────────────
typedef struct {
    bool  attached;               // true: anchored to host sockets; false: free physical airborne simulation
    Vector3 origin;               // center of spawn/distribution (metres)
    float radius;                 // dispersion radius (metres)
    int   count;                  // number of flowers/petals M (e.g. 12 to hundreds)
    float mass;                   // Mass in kg for compound flower-head proxy
    Vector3 initialVelocity;      // ejection velocity in m/s
    float velocitySpread;         // velocity scatter in m/s
    const VFX_BotanicalSocket *sockets; // Surface attachment sockets (when attached == true)
    int   socketCount;
    float growth;                 // Bloom opening progress [0..1]
    float wither;                 // Decay/wilting progress [0..1]
    float swayAmp;                // Breeze flutter (metres)
    float size;                   // Blossom radius scale (metres, default ~0.14m)
    VFX_WoodFlowerType type;
    VFX_WoodVineStyle  style;
    unsigned int seed;
} VFX_WoodFlowerConfig;

VFX_WoodFlowerConfig VFX_WoodFlower_DefaultConfig(void);
void                 VFX_ComposeWoodFlower(const VFX_WoodFlowerConfig *config);

// ── Atomic Wood Petals Configuration (Standalone / Always Free Falling) ─────
typedef struct {
    Vector3 origin;               // center of spawn/distribution (metres)
    float   radius;               // dispersion radius (metres)
    int     count;                // number of drifting petals (e.g. 32 to hundreds)
    float   mass;                 // Mass override in kg; <=0 derives from sheet material
    Vector3 initialVelocity;      // ejection velocity in m/s
    float   velocitySpread;       // velocity scatter in m/s
    float   size;                 // Blade scale in metres; <=0 uses species dimensions (default plum length 14 mm)
    VFX_WoodFlowerType type;      // petal morphology
    VFX_WoodVineStyle  style;     // elemental color scheme
    unsigned int seed;
    BodyLaminaPreset bodyMaterial; /* Zero selects dry leaf explicitly; DefaultConfig selects fresh petal. */
} VFX_WoodPetalConfig;

VFX_WoodPetalConfig VFX_WoodPetal_DefaultConfig(void);
void                VFX_ComposeWoodPetals(const VFX_WoodPetalConfig *config);

// ── Composite Wood Vine Configuration ───────────────────────────────────────
typedef struct {
    Vector3 startPos;       // Root/emergence origin in world space
    Vector3 targetPos;      // Target or tip destination
    float targetRadius;     // If > 0, wraps around target cylinder/capsule (e.g. 0.38m for character)
    float targetHeight;     // Height of target model to wrap (e.g. 1.8m)
    float length;           // Extended length along path (metres)
    float baseRadius;       // Base thickness at root (metres, default 0.08f)
    float growth;           // Current growth progress [0..1]
    float wither;           // Wither/decay progress [0..1]
    float sapPhase;         // Sap pulse animation phase
    float swayAmp;          // Sway amplitude under wind/motion (metres)
    float coilRadius;       // 0 for direct crawl/whip, >0 for helical spiral
    float coilTurns;        // Number of spiral turns (e.g. 2.2f)
    bool  enableThorns;     // Sprout hooked phyllotaxis thorns along vine
    bool  enableTwin;       // Sprout braided secondary tendril
    bool  enableLeaves;     // Sprout foliage leaves along vine
    VFX_WoodLeavesConfig leaves; // Child A: all leaf variables [a1, a2, a3...]
    bool  enableFlowers;    // Sprout blossoming flowers along vine
    VFX_WoodFlowerConfig flower; // Child B: all flower variables [b1, b2, b3...]
    VFX_WoodVineCombo  combo;      // Modular child combination preset
    float waterFactor;      // 0 = normal dry, 1 = fully hydrated verdant bloom
    float severArc;         // 1.0 = intact, < 1.0 = severed by metal slash at arc
    float fireFactor;       // 0 = normal, 1 = burning charcoal & ash
    bool  castShadow;       // Cast dynamic ground shadows
    VFX_WoodReactionState reaction; // Wuxing elemental reaction state
    VFX_WoodVineVariant variant; // Morphological growth archetype
    VFX_WoodVineStyle   style;   // Elemental tonal palette & contrast style
    unsigned int seed;      // Deterministic PRNG seed
    Vector3 bambooBend;     // Bamboo only: midpoint displacement from chord (world metres).
                            // Zero straightens the culm. Set targetRadius to zero to avoid wrap.
} VFX_WoodVineConfig;

VFX_WoodVineConfig   VFX_WoodVine_DefaultConfig(void);
const char*          VFX_WoodVineVariant_Name(VFX_WoodVineVariant variant);
const char*          VFX_WoodVineStyle_Name(VFX_WoodVineStyle style);
void                 VFX_ComposeWoodVineSeedSprout(Vector3 impactPos, float progress, unsigned int seed, VFX_WoodVineStyle style);
void                 VFX_ComposeWoodVine(const VFX_WoodVineConfig *config);

typedef enum {
    VFX_GUIDED_PARTICLES = 0, VFX_GUIDED_TRAILS = 1, VFX_GUIDED_BOTH = 2
} VFX_GuidedOutput;
typedef enum {
    VFX_GUIDED_ROUTE = 0, VFX_GUIDED_ORBIT, VFX_GUIDED_AIRFLOW,
    VFX_GUIDED_CONVERGE, VFX_GUIDED_BLAST
} VFX_GuidedPattern;
typedef enum {
    VFX_GUIDED_TRAIL_PLAIN = 0,
    VFX_GUIDED_TRAIL_ENERGY_SILK = 1,
    VFX_GUIDED_TRAIL_SMOKE_WISP = 2,
    VFX_GUIDED_TRAIL_BLADE = 3,         // Kiếm Khí (formerly EMBER_FILAMENT alias)
    VFX_GUIDED_TRAIL_WATER_STREAM = 4,
    // Xianxia / Wuxing presets
    VFX_GUIDED_TRAIL_SWORD_COMET = 5,   // Phi Kiếm
    VFX_GUIDED_TRAIL_SILK = 6,          // Tiên Đới
    VFX_GUIDED_TRAIL_WOOD_SPIRAL = 7,   // Linh Toàn
    VFX_GUIDED_TRAIL_LIGHTNING = 8,     // Lôi Điện
    VFX_GUIDED_TRAIL_FIRE_JET = 9,      // Hỏa Diễm
    VFX_GUIDED_TRAIL_DRAGON = 10,       // Long Khí
    VFX_GUIDED_TRAIL_INK = 11,          // Mặc Tích
    VFX_GUIDED_TRAIL_TALISMAN = 12,     // Phù Văn
    VFX_GUIDED_TRAIL_ICE_SHARD = 13,    // Hàn Băng
    VFX_GUIDED_TRAIL_WIND_BLADE = 14,   // Phong Nhận
    VFX_GUIDED_TRAIL_CROSS_BEAM = 15,   // Thập Tự Quang
    VFX_GUIDED_TRAIL_DEMONIC = 16,      // Ma Khí
    VFX_GUIDED_TRAIL_TAIJI = 17,        // Thái Cực
    VFX_GUIDED_TRAIL_GALAXY = 18,       // Tinh Hà
    // Classic core presets (deduplicated)
    VFX_GUIDED_TRAIL_WISP = 19,         // Wisp
    VFX_GUIDED_TRAIL_BACKDROP = 20,     // Backdrop
    VFX_GUIDED_TRAIL_MAGIC = 21,        // Magic Plume
    VFX_GUIDED_TRAIL_STYLE_COUNT = 22
} VFX_GuidedTrailStyle;
#define VFX_GUIDED_TRAIL_EMBER_FILAMENT VFX_GUIDED_TRAIL_BLADE
#define VFX_GUIDED_TRAIL_MAIN VFX_GUIDED_TRAIL_PLAIN
typedef enum {
    VFX_GUIDED_TRAIL_MOTION_FIELD=0, VFX_GUIDED_TRAIL_MOTION_SPLINE=1,
    VFX_GUIDED_TRAIL_MOTION_GUIDED=2
} VFX_GuidedTrailMotion;
typedef enum {
    VFX_GUIDED_TRAIL_ALIGN_AUTO = 0,     /* Default: follows route tangent or A->B */
    VFX_GUIDED_TRAIL_ALIGN_RADIAL = 1,   /* Along sphere radius/normal (needle blast / through-center) */
    VFX_GUIDED_TRAIL_ALIGN_SURFACE = 2,  /* Tangent to sphere surface (latitudinal / spherical crawl) */
    VFX_GUIDED_TRAIL_ALIGN_CUSTOM = 3    /* Custom pitch angle (0 deg = radial, 90 deg = surface tangent) */
} VFX_GuidedTrailAlign;
typedef enum {
    VFX_GUIDED_PARTICLE_PLAIN = 0,               /* Legacy glowing orb (GPU/CPU default) */
    VFX_GUIDED_PARTICLE_FLAME_TONGUE_SHADER = 1, /* Mode 5: procedural domain-warped fire tongue */
    VFX_GUIDED_PARTICLE_FLAME_PUFF_SHADER = 2,   /* Mode 6: procedural rolling fire billow */
    VFX_GUIDED_PARTICLE_FIRE_ROIL_FLIPBOOK = 3,  /* Mode 4: 8x8 FireRoil + normal-lit soot */
    VFX_GUIDED_PARTICLE_FIRE_TONGUE_FLIPBOOK = 4,/* Mode 4: 8x8 Taichi fire tongue + normal */
    VFX_GUIDED_PARTICLE_FIREBALL_FLIPBOOK = 5,   /* Mode 4: 8x8 volcanic fireball + normal */
    VFX_GUIDED_PARTICLE_EMBER_SPARK = 6,         /* Velocity-stretched bright ember sparks */
    VFX_GUIDED_PARTICLE_PLASMA_WISP = 7,         /* 8x8 vortex curl-noise elemental wisps */
    VFX_GUIDED_PARTICLE_SMOKE_DENSE = 8,         /* Mode 3: 8x8 normal-lit dense smoke */
    VFX_GUIDED_PARTICLE_DUST_CLOUD_SHADER = 9,   /* Mode 7: zero-texture feathered cloud */
    VFX_GUIDED_PARTICLE_STYLE_COUNT = 10
} VFX_GuidedParticleStyle;
typedef enum {
    VFX_GUIDED_SOURCE_SPHERE = 0, /* Default 3D unit sphere scaled by formationRadius */
    VFX_GUIDED_SOURCE_RING = 1,   /* Horizontal XZ perimeter circle (zero underground spawns) */
    VFX_GUIDED_SOURCE_SHAPE_COUNT = 2
} VFX_GuidedSourceShape;
/* Field-first composition. Zero emitDuration bursts `count` particles; positive
 * emitDuration spreads exactly `count` particles across that interval at the
 * derived average rate. Particle-only bursts use a sphere travelling source to
 * target. Timed emission or any emitted trails use a stationary path tube for
 * distinct endpoints: each node follows its local tangent rather than a moving
 * formation. Trail lifetime includes trailing length / speed. Equal
 * endpoints create a stationary sphere. `speed` sets sphere travel speed or
 * tube particle flow speed. Field life covers emission, estimated transit and fade;
 * `duration` is the manual minimum or an automatic stationary/zero-speed fallback.
 * Pull and forward force are separate Newton channels. Swirl is airflow m/s;
 * automatic formation targets also rotate at swirl/radius through actuator forces.
 * Automatic turbulence is a separate curl-force actuator, compiled from requested
 * characteristic speed as m_ref*U^2/eddy, capped at 25% of guide authority. It
 * replaces this field's airflow turbulence; ordinary Wind/drag remain independent.
 * Manual mode retains legacy turbulence airflow in m/s. No arrival action or implicit target blast.
 * Particle-only `count=0` creates only a field. Guided Motion also requires zero
 * trailCount when trails are selected. Arrival/target effects use independent fields.
 * particleTemplate and emissionSource are copied at cast; borrowed resources
 * retain their normal lifetime. fieldOverride replaces the ENTIRE field in
 * world space, including its trajectory and lifetime. Templates own body/render
 * settings; mass/density/drag/particleRadius apply only without a template.
 * Migration: legacy formation/arrival/guide/target/body overrides were removed;
 * use FieldDesc for spatial motion and ParticleConfig for custom bodies. */
typedef struct VFX_GuidedParticleConfig {
    Vector3 source, target;
    float speed, duration, guideRadius, maxForceNewtons;
    /* Absolute m/s. Defaults: travel12, swirl14.4, turbulence9.6.
     * The sandbox's speed edit preserves flow/travel ratios; direct API values
     * are never rescaled. Default path bows sideways and upward; fieldOverride
     * supplies exact custom paths. */
    float swirlSpeed, turbulenceSpeed;
    int count; /* Total particles: burst at emitDuration=0; otherwise spread over time. */
    float emitDuration; /* seconds; average rate is derived as count/emitDuration. */
    float emissionRate; /* Deprecated compatibility field; Guided Particle ignores it. */
    float formationRadius; /* Source emission radius, independent of field. */
    float particleRadius;  /* Visual radius, independent of physical density. */
    float massKg, densityKgM3;
    float drag; /* Manual preset only: linear airflow response s^-1. */
    VC_MaterialId material;
    ParticleRenderMode renderMode;
    ParticleRenderStream *surfaceStreamOut;
    const ParticleConfig *particleTemplate;
    const ParticleEmissionSource *emissionSource;
    const FieldDesc *fieldOverride;
    float forwardForceNewtons; /* Tube-only tangent force cap toward `speed`. */
    float gravityScale; /* Body gravity multiplier; zero removes ballistic fall. */
    /* GUIDE_MANUAL=0 preserves legacy explicit force/drag authoring. DefaultConfig
     * selects GUIDE_BALANCED: mass/density derive sphere area/Cd; force budgets,
     * critical damping, and settling time derive once from the reference body,
     * field geometry and speed. A template remains authoritative for its body.
     * Auto burst guides retain spatially captured formation offsets and rotate
     * their force targets with swirl; no receiver position is assigned directly. */
    int guidancePreset; /* GuidePreset from core/motion/physical_field.h. */
    int output; /* VFX_GuidedOutput; legacy zero-initialized configs select particles. */
    int trailCount; /* Independent total chains; shares emission time, not particle count. */
    float trailLength, trailWidth; /* World meters; ignored with trailTemplate. */
    int trailNodes; /* 2..TRAIL_RIBBON_MAX_NODES; ignored with trailTemplate. */
    TrailAttachmentHandle trailAttachment; /* 0 free; otherwise caller-owned head anchor. */
    const TrailRibbonConfig *trailTemplate; /* Copied at cast; borrowed texture/anchor stay live. */
    int motionPattern; /* VFX_GuidedPattern; zero retains existing A-to-B routing. */
    /* Optional shared rigid frame. Source, target, emission source and field
     * override become LOCAL metres. One frame can drive field, births and head
     * anchor. Caller owns its lifetime; destruction freezes field/birth frame
     * and releases anchored ribbons. Zero retains world-space behavior. */
    MotionFrameHandle frame;
    int trailStyle; /* VFX_GuidedTrailStyle; appearance only; ignored with trailTemplate. */
    int trailMotion; /* VFX_GuidedTrailMotion. GUIDED locks progress while fields perturb bounded lateral offsets;
                      SPLINE prescribes smooth route positions;
                     * FIELD retains free-body forces. Ignored by templates/anchors/Orbit/Airflow. */
    int trailAlign;  /* VFX_GuidedTrailAlign; alignment relative to spawn surface/sphere. */
    float trailAlignAngleDeg;    /* Angle between trail spine and normal (0 deg = radial, 90 deg = tangent). */
    float trailVelocityAngleDeg; /* Angle between initial velocity and normal (0 deg = radial, 90 deg = tangent). */
    bool despawnAtCenter;        /* For Converge: particle/trail life matches arrival time at center. */
    int particleStyle;           /* VFX_GuidedParticleStyle; appearance only; ignored with particleTemplate. */
    int emissionShape;           /* VFX_GuidedSourceShape; ignored with emissionSource. */
    float particleLifetime;      /* Optional per-particle/trail life cap in seconds (0 = full field life). */
} VFX_GuidedParticleConfig;
typedef VFX_GuidedParticleConfig VFX_GuidedMotionConfig;
bool VFX_GuidedParticleApplyStyle(ParticleConfig *particle, VFX_GuidedParticleStyle style, VC_MaterialId material);
/* Shared field and source, independent particle/ribbon birth totals. AUTO uses
 * Vulkan resident simulation when supported. Default emits both families.
 * Schedulers copy source descriptors and templates at cast. Resource pointers
 * (mesh, texture, child configs) retain their normal borrowed lifetimes.
 * One callback budget of 2048 per family per update preserves bounded casts.
 * Field stop does not cancel births; emitted bodies drain independently.
 * A supplied fieldOverride is complete, including its receiverMask: include
 * MOTION_RECEIVER_TRAIL when it must move chains. Attachments are never moved
 * by this composition; the caller supplies their Motion-driven transforms. */
VFX_GuidedMotionConfig VFX_GuidedMotion_DefaultConfig(void);
int VFX_GuidedMotion_GetParams(VFX_GuidedMotionConfig *cfg,VFX_ParamDef *outParams,int maxParams);
MotionFieldHandle VFX_ComposeGuidedMotionEx(const VFX_GuidedMotionConfig *config);
void VFX_ComposeGuidedMotion(Vector3 source, Vector3 target);
/* Particle-only compatibility adapters; no additional fixture. */
VFX_GuidedParticleConfig VFX_GuidedParticle_DefaultConfig(void);
int VFX_GuidedParticle_GetParams(VFX_GuidedParticleConfig *cfg,VFX_ParamDef *outParams,int maxParams);
/* Returns field handle, or zero on invalid settings / field or emitter exhaustion.
 * Stop the field with MotionFields_Stop; emission has its own lifetime. */
MotionFieldHandle VFX_ComposeGuidedParticleEx(const VFX_GuidedParticleConfig *config);

// ── Generic Parameter Introspection API (CapsLock + / dynamic editing) ──────
typedef struct {
    int   preset;     // TrailPresetId
    int   material;   // VC_MaterialId
    float width;
    float lifetime;
    int   nodeCount;
    // Motion field parameters (for motion-field-driven ribbon chains)
    float fieldSpeed;
    float swirlSpeed;
    float turbulenceSpeed;
    float fieldRadius;
    float gravityScale;
    // Appearance & Deform live tuning
    float hdrGain;
    float bodyOpacity;
    float rollRate;
    float rollSpeed;
    float driftY;
    float jitterAmp;
    float widthTaper;
} VFX_MotionRibbonConfig;

VFX_MotionRibbonConfig VFX_MotionRibbon_DefaultConfig(void);
int VFX_MotionRibbon_GetParams(VFX_MotionRibbonConfig *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_TrailApplyMotionConfig(const VFX_MotionRibbonConfig *cfg);

int VFX_WoodLeaves_GetParams(VFX_WoodLeavesConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int VFX_WoodFlower_GetParams(VFX_WoodFlowerConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int VFX_WoodPetals_GetParams(VFX_WoodPetalConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int VFX_WoodVine_GetParams(VFX_WoodVineConfig *cfg, VFX_ParamDef *outParams, int maxParams);

// ── Liquid VFX Parameter Introspection & Guided Motion API ────────────────────
typedef enum {
    LIQUID_RENDER_METABALL3D = 0,
    LIQUID_RENDER_SSF = 1
} LiquidRenderBackend;

typedef struct {
    Vector3 start;
    Vector3 target;
    float speed;
    float radius;
    float swirlSpeed;
    float turbulenceSpeed;
    float pullForce;
    int   guidancePreset;
    int   motionProfile;
    int   renderBackend;
    int   blobCount;
    float blobRadius;
    float threshold;
    float ior;
    float roughness;
    float opacity;
} VFX_LiquidOrbConfig;

VFX_LiquidOrbConfig VFX_LiquidOrb_DefaultConfig(void);
VFX_LiquidOrbConfig *VFX_LiquidOrb_GetLiveConfig(void);
int VFX_LiquidOrb_GetParams(VFX_LiquidOrbConfig *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_ComposeLiquidOrbEx(const VFX_LiquidOrbConfig *config);


// ── Universal Botanical Foliage & Petal Simulation System ────────────────────
typedef enum {
    BOTANICAL_KIND_LEAF = 0,
    BOTANICAL_KIND_PETAL,
    BOTANICAL_KIND_FLOWER_HEAD
} VFX_BotanicalKind;

typedef enum {
    BOTANICAL_STATE_ATTACHED = 0, // Anchored to a surface / vine / tree socket
    BOTANICAL_STATE_FREE,         // Airborne under gravity, aerofoil drag, wind & force fields
    BOTANICAL_STATE_SETTLED       // Resting on terrain / ground
} VFX_BotanicalState;

typedef struct {
    VFX_BotanicalKind   kind;
    VFX_WoodLeafShape   leafShape;
    VFX_WoodFlowerType  flowerType;
    VFX_WoodVineStyle   style;
    Vector3 origin;                 // Center of spawn cluster
    float   radius;                 // Distribution radius in metres
    int     count;                  // Number of items to spawn (1 to hundreds)
    bool    attached;               // If true, attempts to anchor to sockets
    const VFX_BotanicalSocket *sockets; // Optional explicit sockets
    int     socketCount;
    Vector3 initialVelocity;        // Base ejection velocity in m/s
    float   velocitySpread;         // Random velocity scatter in m/s
    float   mass;                   // Mass override in kg; <=0 derives from sheet material
    float   size;                   // Blade scale in metres; <=0 resolves leaf/petal species dimensions
    float   growth;                 // Initial growth [0..1]
    float   lifetime;               // Lifetime in seconds
    unsigned int seed;
    float densityKgM3;             // Density override; <=0 uses sheet material (heads: 600 kg/m^3)
    BodyLaminaPreset bodyMaterial; /* Zero is dry leaf; Default selects fresh leaf. No kind-based remapping. */
} VFX_FoliageSpawnParams;

VFX_FoliageSpawnParams VFX_FoliageSpawnParams_Default(void);
void VFX_FoliageSystem_Init(void);
void VFX_FoliageSystem_Reset(void);
int  VFX_FoliageSystem_GetActiveCount(void);
int  VFX_FoliageSystem_SpawnCluster(const VFX_FoliageSpawnParams *params);
int  VFX_FoliageSystem_DetachInRadius(Vector3 center, float radius, Vector3 impulse);
struct ForceField;
void VFX_FoliageSystem_SetForceField(const struct ForceField *ff);
void VFX_FoliageSystem_ClearForceField(void);
void VFX_FoliageSystem_SetHomingTarget(Vector3 targetPos, float suctionStrength, float swirlStrength);
void VFX_FoliageSystem_ClearHomingTarget(void);
bool VFX_FoliageSystem_IsHomingActive(void);
void VFX_FoliageSystem_Update(float dt, const struct ForceField *externalForceField);
void VFX_FoliageSystem_Draw(void);
void VFX_FoliageSystem_DrawShadowPass(void);

// High-level convenient Botanical API (for skills, maps, and visual events)
int  VFX_Foliage_SpawnFreeLeaves(Vector3 center, float radius, int count, float mass, VFX_WoodVineStyle style);
int  VFX_Foliage_SpawnFreePetals(Vector3 center, float radius, int count, float mass, VFX_WoodFlowerType flowerType, VFX_WoodVineStyle style);
int  VFX_Foliage_SpawnAttachedLeaves(const VFX_BotanicalSocket *sockets, int socketCount, VFX_WoodLeafShape shape, VFX_WoodVineStyle style);
int  VFX_Foliage_SpawnAttachedFlowers(const VFX_BotanicalSocket *sockets, int socketCount, VFX_WoodFlowerType type, VFX_WoodVineStyle style);
int  VFX_Foliage_DetachInRadius(Vector3 center, float radius, Vector3 impulse);
void VC_WoodFoliage_Update(float dt);
void VC_WoodFoliage_Draw3D(Camera3D cam);

// ── Metal Element: Flying Blade Array ────────────────────────────────────────
typedef struct {
    int     bladeCount;       // 1..12 blades in halo
    float   bladeScale;       // uniform mesh scale (1.0 = ~0.95m blade)
    float   haloRadius;       // radius of semi-circle behind caster (m)
    float   haloHeight;       // center height above origin (m)
    float   arcDeg;           // angular span of halo (deg)
    float   emergeDuration;   // materialization time (s)
    float   bladeSpeed;       // launch flight speed (m/s)
    float   maxRange;         // max travel distance (m)
    float   trailWidth;       // blade ribbon trail width (m)
    float   autoLaunchDelay;  // >0 = auto-launch sequentially (for standalone fixtures)
    float   autoLaunchGap;    // interval between auto-launches (s)
    Vector3 autoTargetOffset; // target offset from origin when auto-launching
    Color   bladeColor;       // dark forged-steel body color (for bright-bg darken%)
    Color   emissionColor;    // cold-silver / ice-blue edge emission
    float   emissionGain;     // HDR emission multiplier
} VFX_MetalBladesConfig;

VFX_MetalBladesConfig VFX_MetalBlades_DefaultConfig(void);
int  VFX_ComposeMetalBlades(Vector3 origin, Vector3 forward, const VFX_MetalBladesConfig *cfg);
void VFX_MetalBlades_SetOrigin(int handle, Vector3 origin, Vector3 forward);
int  VFX_MetalBlades_LaunchNext(int handle, Vector3 targetPos);
bool VFX_MetalBlades_GetBladeState(int handle, int bladeIdx, Vector3 *outPos, bool *outLaunched, bool *outActive);
void VFX_MetalBlades_ImpactBlade(int handle, int bladeIdx, Vector3 impactPos);
void VFX_MetalBlades_Kill(int handle);
void VC_MetalBlades_Update(float dt);
void VC_MetalBlades_Draw3D(Camera3D cam);
void VC_MetalBlades_DrawShadowPass(void);

// ── Unified Slash VFX Engine (Ported from AAA Sword Slash VFX Studio Pro) ────
// 3D cupped/twisted multi-row crescent grid (segU x segV) + 9 lazy 256x256
// seamless 3-channel procedural textures + 10 distinct GPU shader modes.
// Pure slash only (zero bundled particles, decals, or wake rings).
typedef enum {
    VFX_SLASH_SHAPE_ARC = 0,       // Crescent (single cupped 3D slash)
    VFX_SLASH_SHAPE_CROSS,         // X-Cross (twin staggered intersecting slashes)
    VFX_SLASH_SHAPE_WHIRLWIND,     // 350-deg full wrap-around spin slash
    VFX_SLASH_SHAPE_CRESCENT_WAVE, // Advancing flying crescent wave
    VFX_SLASH_SHAPE_SEVER_LINE,    // Straight spatial sever cut-line
    VFX_SLASH_SHAPE_THRUST,        // 3D piercing lance cone + sonic shock rings
    VFX_SLASH_SHAPE_WEAPON_RIBBON  // Live weapon-bound Catmull-Rom ribbon
} VFX_SlashShape;

typedef enum {
    VFX_SLASH_TEX_AIR_MACH = 0,
    VFX_SLASH_TEX_SUMIE_BRUSH,
    VFX_SLASH_TEX_WATER_CAUSTICS,
    VFX_SLASH_TEX_FLAME_PLASMA,
    VFX_SLASH_TEX_LIGHTNING_ARCS,
    VFX_SLASH_TEX_VORONOI_ICE,
    VFX_SLASH_TEX_SACRED_RUNES,
    VFX_SLASH_TEX_VOID_COSMOS,
    VFX_SLASH_TEX_CRACKED_MAGMA,
    VFX_SLASH_TEX_SILK_RIBBON,
    VFX_SLASH_TEX_COUNT
} VFX_SlashTexId;

typedef enum {
    VFX_SLASH_PRESET_AIR_MACH = 0,      // 1. Vô Ảnh (Air Mach)
    VFX_SLASH_PRESET_FLAME_PLASMA,      // 2. Hỏa Diệm (Solar Fire)
    VFX_SLASH_PRESET_SUMIE_INK,         // 3. Thủy Mặc (Sumi-e Brush + Vermilion)
    VFX_SLASH_PRESET_VOID_COSMOS,       // 4. Hư Không (Black Hole + Starlight)
    VFX_SLASH_PRESET_WATER_CAUSTICS,    // 5. Thủy Triều (Voronoi Water + Foam)
    VFX_SLASH_PRESET_LIGHTNING_ARCS,    // 6. Lôi Điện (High-Voltage Plasma)
    VFX_SLASH_PRESET_VORONOI_ICE,       // 7. Băng Sương (Voronoi Ice Facets)
    VFX_SLASH_PRESET_BLOOD_MOON,        // 8. Huyết Nguyệt (Black Cursed + Crimson)
    VFX_SLASH_PRESET_SACRED_RUNES,      // 9. Thánh Ấn (Golden Mandala Runes)
    VFX_SLASH_PRESET_CRACKED_MAGMA,     // 10. Địa Liệt (Basalt Crust + Lava Veins)
    VFX_SLASH_PRESET_JADE_WIND,         // 11. Phong Nhẫn (Silky Emerald Wind)
    VFX_SLASH_PRESET_GLACIAL_INK,       // 12. Hàn Mặc (Abyssal Ink-Indigo + Glacial Rim)
    VFX_SLASH_PRESET_FORGED_STEEL,      // 13. Hàn Thiết (Tempered Gunmetal + Platinum-Gold Rim)
    VFX_SLASH_PRESET_AZURE_QI,          // 14. Độc Cô Lam Khí (Silky Ice-White Core + Electric Royal-Azure)
    VFX_SLASH_PRESET_COUNT
} VFX_SlashPreset;

typedef struct {
    VFX_SlashShape  shape;
    VFX_SlashPreset preset;
    VFX_SlashTexId  texId;
    int             shaderMode;   // 0..9 matching slash_vfx.fs u_mode
    Vector3         origin;
    Vector3         dir;
    Vector3         planeNormal;
    Vector3         endPos;       // endpoint for VFX_SLASH_SHAPE_SEVER_LINE
    float           radius;       // arc radius (m)
    float           width;        // radial blade width (m)
    float           arcDeg;       // signed arc sweep (+CCW, -CW)
    float           range;        // travel distance for CRESCENT_WAVE
    float           tiltDeg;      // plane tilt off horizontal (deg)
    float           twist;        // 3D blade twist (rad, default 0.24)
    float           duration;
    float           scale;
    float           texScale;
    float           texContrast;
    float           glow;
    float           airEdge;
    float           distortion;   // Screen-space optical refraction strength (0..3.0)
    float           chromatic;    // Optical RGB chromatic dispersion (0..2.5)
    Color           coreColor;
    Color           midColor;
    Color           edgeColor;
} VFX_SlashConfig;

VFX_SlashConfig VFX_Slash_DefaultConfig(VFX_SlashPreset preset);
const char     *VFX_SlashPreset_Name(VFX_SlashPreset preset);
VFX_SlashConfig *VFX_Slash_GetLiveConfig(void);
VFX_SlashConfig *VFX_Slash_GetThrustLiveConfig(void);
void            VFX_Slash_ApplyPreset(VFX_SlashConfig *cfg, VFX_SlashPreset preset);
int             VFX_Slash_GetParams(VFX_SlashConfig *cfg, VFX_ParamDef *out, int maxCount);
int             VFX_Slash_Spawn(const VFX_SlashConfig *cfg);
void            VFX_Slash_Kill(int handle);
void            VFX_Slash_DrawImmediate(const VFX_SlashConfig *cfg, float t01, Camera3D cam);
void            VFX_Slash_DrawThrustImmediate(const VFX_SlashConfig *cfg, float t01, Camera3D cam);
bool            VFX_Slash_DrawRibbonImmediate(const VFX_SlashConfig *cfg,
                                              const Vector3 *bases, const Vector3 *tips,
                                              const float *uCoords, const float *alphas,
                                              int sectionCount);
Texture2D       VFX_Slash_GetMask(void);
Texture2D       VFX_Slash_GetHaloMask(void);

// Weapon-linked helpers (tightly integrated with character/weapon_trail.h & ModularInstance_GetBladeKinematics)
int  VFX_Slash_SpawnFromWeapon(VFX_SlashPreset preset, Vector3 worldBase, Vector3 worldTip,
                               Vector3 swingDir, Vector3 planeNormal,
                               float arcDeg, float duration, float scale);
int  VFX_Slash_SpawnThrust(VFX_SlashPreset preset, Vector3 origin, Vector3 dir,
                           float length, float radius, float duration, float scale);
int  VFX_Slash_BeginWeaponRibbon(VFX_SlashPreset preset, float duration, float scale);
void VFX_Slash_FeedWeaponSample(int handle, Vector3 worldBase, Vector3 worldTip);
void VFX_Slash_EndWeaponRibbon(int handle);

// ── Metal Element: VFX Primitives ─────────────────────────────────────────────
// Legacy slash wrappers delegate to VFX_Slash_Spawn with Steel/Iaido presets.
int  VFX_MetalSlash_Spawn(Vector3 origin, Vector3 dir, Vector3 planeNormal,
                          float radius, float arcDeg, float duration,
                          float scale, bool groundScar);
int  VFX_MetalLance_Spawn(Vector3 pos, Vector3 dir, float scale, float duration);
void VFX_MetalLance_SetPos(int handle, Vector3 pos, Vector3 dir);
void VFX_MetalLance_Kill(int handle);
int  VFX_MetalCrescentWave_Spawn(Vector3 origin, Vector3 dir, float rollDeg,
                                 float range, float coneDeg, float duration, float scale);
int  VFX_MetalSeverLine_Spawn(Vector3 startPos, Vector3 endPos, float duration, float scale);
int  VFX_SteelGlint_Spawn(Vector3 pos, Vector3 dir, float scale, float duration);
int  VFX_MetalIaidoCoil_Spawn(Vector3 pos, Vector3 dir, float range, float duration);
void VFX_MetalIaidoCoil_Draw(Vector3 pos, Vector3 dir, float progress, float range, Camera3D cam);
void VC_MetalSlash_Update(float dt);
void VC_MetalSlash_Draw3D(Camera3D cam);

int  VFX_MetalResonanceArray_Spawn(Vector3 casterPos, Vector3 targetPos, float radius,
                                   float telegraphSecs, float eruptSecs);
void VFX_MetalResonanceArray_Kill(int handle);
void VC_MetalResonanceArray_Update(float dt);
void VC_MetalResonanceArray_Draw3D(Camera3D cam);

int  VFX_MetalParryGuard_Spawn(Vector3 pos, float radius, float duration);
void VFX_MetalParryGuard_SetTransform(int handle, Vector3 pos, Vector3 forward);
void VFX_MetalParryGuard_TriggerDeflect(int handle, Vector3 deflectPos);
void VFX_MetalParryGuard_Stop(int handle);
void VFX_MetalParryGuard_Kill(int handle);
void VC_MetalParryGuard_Update(float dt);
void VC_MetalParryGuard_Draw3D(Camera3D cam);

int  VFX_MetalMagneticZone_Spawn(Vector3 center, float radius, float duration);
void VFX_MetalMagneticZone_SetPulse(int handle, float pulse01);
void VFX_MetalMagneticZone_Stop(int handle);
void VFX_MetalMagneticZone_Kill(int handle);
void VC_MetalMagneticZone_Update(float dt);
void VC_MetalMagneticZone_Draw3D(Camera3D cam);

/* Thập Hoàn Vũ Điệu (Ten Luminous Metal Rings) */
typedef enum {
    VFX_TEN_RINGS_HOLY = 0,   /* Imperial holy gold */
    VFX_TEN_RINGS_LAM_NGAN,
    VFX_TEN_RINGS_HOANG_KIM,
    VFX_TEN_RINGS_HAN_THIET,
    VFX_TEN_RINGS_PRESET_COUNT
} VFX_TenRingsPreset;

typedef enum {
    VFX_TEN_RINGS_MODE_FOREARM = 0,
    VFX_TEN_RINGS_MODE_WHIP,
    VFX_TEN_RINGS_MODE_BARRAGE,
    VFX_TEN_RINGS_MODE_SLAM,
    VFX_TEN_RINGS_MODE_SCATTER,
    VFX_TEN_RINGS_MODE_AEGIS,
    VFX_TEN_RINGS_MODE_GALE,
    VFX_TEN_RINGS_MODE_COUNT
} VFX_TenRingsMode;

typedef struct {
    VFX_TenRingsMode   mode;
    VFX_TenRingsPreset preset;
    float radiusScale;
    float range;
    float duration;
    float intensity;
    float bloomBoost;
    bool  showArcs;
    bool  persistent;  /* Non-expiring snug wrist-worn weapon mode (FOREARM) */
    float seed;
    float auraIntensity; /* Volumetric ring energy aura intensity (default 1.0) */
    float auraReach;     /* Volumetric ring energy outward reach scale (default 1.0) */
} VFX_TenRingsConfig;

const char        *VFX_TenRingsPreset_Name(VFX_TenRingsPreset preset);
const char        *VFX_TenRingsMode_Name(VFX_TenRingsMode mode);
VFX_TenRingsConfig VFX_TenRings_DefaultConfig(VFX_TenRingsMode mode, VFX_TenRingsPreset preset);
VFX_TenRingsConfig *VFX_TenRings_GetLiveConfig(void);
int                VFX_TenRings_GetParams(VFX_TenRingsConfig *cfg, VFX_ParamDef *out, int maxCount);
void               VFX_ComposeTenRingsEx(Vector3 center, Vector3 forward, float t01,
                                         const VFX_TenRingsConfig *cfgIn, Camera3D cam);
int                VFX_TenRings_SpawnEx(Vector3 origin, Vector3 forward, const VFX_TenRingsConfig *cfgIn);
void               VFX_TenRings_SetTransform(int handle, Vector3 origin, Vector3 forward);
void               VFX_TenRings_SetAnchors(int handle, Vector3 rightElbow, Vector3 rightHand,
                                           Vector3 leftElbow, Vector3 leftHand);
/* BARRAGE pairs 0..4 follow world-space shot positions. Send a final
 * returning=true sample on collision or expiry to start recall there. */
void               VFX_TenRings_SetProjectile(int handle, int shot, Vector3 pos, bool returning);
void               VFX_TenRings_TriggerBurst(int handle, Vector3 pos, int sparkCount);
void               VFX_TenRings_PulseDeflect(int handle, Vector3 hitPos);
void               VFX_TenRings_SetResonance(int handle, bool enabled);
/* WebGL Tu Luc (surge): one incandescent wave laps every groove, heat flare
 * decays linearly over ~1.4s. Fire on burst moments (slam/scatter impact). */
void               VFX_TenRings_TriggerSurge(int handle);
void               VFX_TenRings_SpawnPulse(Vector3 center, Vector3 normal, VFX_TenRingsPreset preset,
                                           float radius, float duration, float intensity, bool inward);
void               VFX_TenRings_Stop(int handle);
void               VFX_TenRings_Kill(int handle);

/* Local pressure front and matching motion field. */
typedef enum {
    VFX_MARTIAL_ENV_GROUND_WAVE,
    VFX_MARTIAL_ENV_WIND_SWEEP,
    VFX_MARTIAL_ENV_RISING_BURST,
    VFX_MARTIAL_ENV_PRESET_COUNT
} VFX_MartialEnvPreset;

typedef struct {
    VFX_MartialEnvPreset preset;
    float scale;
    float forceGain;
    float loopSeconds;
    bool  carveMist;          /* Ground Wave and Wind Sweep */
    bool  spawnAmbientMist;
    bool  applySurfaceZone;   /* Optional wet ground for Ground Wave */
    Color tint;               /* Zero alpha selects the preset tint */
} VFX_MartialEnvBurstConfig;

const char *VFX_MartialEnvBurstPreset_Name(VFX_MartialEnvPreset preset);
VFX_MartialEnvBurstConfig VFX_MartialEnvBurst_DefaultConfig(void);
void VFX_MartialEnvBurst_ApplyPreset(VFX_MartialEnvBurstConfig *cfg, VFX_MartialEnvPreset preset);
VFX_MartialEnvBurstConfig *VFX_MartialEnvBurst_GetLiveConfig(void);
int  VFX_MartialEnvBurst_GetParams(VFX_MartialEnvBurstConfig *cfg, VFX_ParamDef *outParams, int maxParams);
/* Returns -1 at capacity. The extended entry point snapshots cfg, including for repeats. */
int  VFX_ComposeMartialEnvBurstEx(Vector3 origin, Vector3 dir, const VFX_MartialEnvBurstConfig *cfg, bool loop);
int  VFX_ComposeMartialEnvBurst(Vector3 origin);
void VFX_KillMartialEnvBurst(int handle);

// @gen:vc_declarations begin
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
// @gen:vc_declarations end

/* Legacy composition names remain source-compatible. */
#include "core/fluid/fluid_motion.h"
#define VFX_ComposeFluidImpact VFX_ComposeLiquidImpact
#define VFX_FluidOrb_Spawn VFX_LiquidOrb_Spawn

// Screen-space producers that submit SSF streams before LiquidSurface_HasPending().
void VFX_Compose_SubmitScreenSpaceVFX(void);

// ── Shared Martial Combat Readability (Clash, Deflect, Cleanse, Meditate, Marks/CC) ──
typedef struct {
    Vector3 position;
    int     marks[5];    /* 0=Water, 1=Wood, 2=Fire, 3=Earth, 4=Metal (0..3 stacks) */
    bool    frozen;
    bool    rooted;
    bool    silenced;
    bool    stunned;
    bool    vulnerable;
    bool    weakened;
    bool    burning;
    bool    bleeding;
} VFX_AgentStatusVisual;

void VFX_ComposeDeflectFlash(Vector3 pos, Vector3 normal, VC_MaterialId mat, float scale);
void VFX_ComposeClashBurst(Vector3 pos, int elemA, int elemB, int outcome);
void VFX_ComposeCleanseBurst(Vector3 pos, VC_MaterialId mat, float radius);
void VFX_ComposeMeditateAura(Vector3 pos, float progress01, float time);
void VFX_DrawAgentStatusVisual(const VFX_AgentStatusVisual *v, Camera3D cam);

// ── Shared Martial Shock-Cone, Water Tether/Mirror, & Fire Martial Primitives ──
typedef enum {
    VFX_SHOCKCONE_PRESSURE_FRONT = 0,
    VFX_SHOCKCONE_HELICAL_WAKE,
    VFX_SHOCKCONE_GROUND_BREAKER,
    VFX_SHOCKCONE_TWIN_PULSE,
    VFX_SHOCKCONE_NEEDLE_FRONT,
    VFX_SHOCKCONE_GLIDING,       // cruise=true: sustained needle cone for dash/glide carriers
    VFX_SHOCKCONE_PRESET_COUNT,

    // Legacy selectors share the default pressure front.
    VFX_SHOCKCONE_MACH_PUNCH = VFX_SHOCKCONE_PRESSURE_FRONT,
    VFX_SHOCKCONE_QI_VORTEX = VFX_SHOCKCONE_PRESSURE_FRONT,
    VFX_SHOCKCONE_CONCUSSIVE_BREAKER = VFX_SHOCKCONE_PRESSURE_FRONT
} VFX_MartialShockConePreset;

typedef struct {
    VFX_MartialShockConePreset preset;
    VC_MaterialId material;
    float length;
    float maxRadius;
    float intensity;
    float swirl;
    bool showRings;
    bool showStreaks;
    // Appended: cruise holds the cone at travel≈0.42 with looping flow
    // (t01 ignored) for dash/glide/skills that carry the front themselves.
    bool cruise;
} VFX_MartialShockConeConfig;

const char *VFX_MartialShockConePreset_Name(VFX_MartialShockConePreset preset);
VFX_MartialShockConeConfig VFX_MartialShockCone_DefaultConfig(void);
void VFX_MartialShockCone_ApplyPreset(VFX_MartialShockConeConfig *cfg, VFX_MartialShockConePreset preset);
VFX_MartialShockConeConfig *VFX_MartialShockCone_GetLiveConfig(void);
int  VFX_MartialShockCone_GetParams(VFX_MartialShockConeConfig *cfg, VFX_ParamDef *outParams, int maxParams);
void VFX_ComposeMartialShockConeEx(Vector3 origin, Vector3 dir, float t01,
                                   const VFX_MartialShockConeConfig *cfg, unsigned int seed);
void VFX_ComposeMartialShockCone(Vector3 origin, Vector3 dir, VC_MaterialId mat,
                                 float length, float maxRadius, float t01);
int  VFX_MartialShockCone_SpawnEx(Vector3 origin, Vector3 dir,
                                  const VFX_MartialShockConeConfig *cfg, float duration);
int  VFX_MartialShockCone_Spawn(Vector3 origin, Vector3 dir, VC_MaterialId mat,
                                float length, float maxRadius, float duration);
// Cruise: sustained cone held at full reach with looping flow. `duration` is
// the cruise lifetime in seconds (fade in/out at both ends); carry it by
// calling SetTransform every frame (handle = SpawnCruise return, 0 = refused).
int  VFX_MartialShockCone_SpawnCruise(Vector3 origin, Vector3 dir,
                                      const VFX_MartialShockConeConfig *cfg, float duration);
void VFX_MartialShockCone_SetTransform(int handle, Vector3 origin, Vector3 dir);
void VFX_MartialShockCone_Stop(int handle);

// ── Daoist Talisman VFX (Phù Chỉ 3D — 6-DOF Paper Aerodynamics) ─────────────
typedef enum {
    VFX_TALISMAN_MODE_CLOSEUP = 0,
    VFX_TALISMAN_MODE_FALLING,
    VFX_TALISMAN_MODE_VORTEX,
    VFX_TALISMAN_MODE_THROW,
    VFX_TALISMAN_MODE_COUNT
} VFX_TalismanFlightMode;

typedef enum {
    VFX_TALISMAN_VISUAL_HANDMADE = 0,
    VFX_TALISMAN_VISUAL_GLOW,
    VFX_TALISMAN_VISUAL_COUNT
} VFX_TalismanVisualMode;

typedef enum {
    VFX_TALISMAN_PALETTE_IMPERIAL = 0,
    VFX_TALISMAN_PALETTE_FIRE,
    VFX_TALISMAN_PALETTE_THUNDER,
    VFX_TALISMAN_PALETTE_MIXED,
    VFX_TALISMAN_PALETTE_COUNT
} VFX_TalismanPalette;

typedef struct VFX_TalismanConfig {
    Vector3                origin;
    VFX_TalismanFlightMode flightMode;
    VFX_TalismanVisualMode visualMode;
    VFX_TalismanPalette    palette;
    int                    count;
    float                  windStrength;
    float                  paperSoftness;
    float                  glowIntensity;
    bool                   castShadow;
} VFX_TalismanConfig;

VFX_TalismanConfig  VFX_Talisman_DefaultConfig(void);
VFX_TalismanConfig *VFX_Talisman_GetLiveConfig(void);
int                 VFX_Talisman_GetParams(VFX_TalismanConfig *cfg, VFX_ParamDef *outParams, int maxParams);
void                VFX_ComposeTalisman(const VFX_TalismanConfig *config);
void                VFX_Talisman_Throw(Vector3 origin, Vector3 aimDir);
void                VFX_Talisman_SpawnBurst(Vector3 center, int count, VFX_TalismanPalette palette, float speed, float lifeSecs);
void                VFX_Talisman_Reset(void);
void                VC_Talisman_DrawShadowPass(void);

// ── Animated 3D Dragon Qi Spirit (Giáng Long Chưởng / 3D VFX Model) ─────────
typedef enum {
    VFX_DRAGON_CURVE_S_SURGE = 0,
    VFX_DRAGON_CURVE_HELIX,
    VFX_DRAGON_CURVE_RISING_ERUPT,
    VFX_DRAGON_CURVE_DIVE_SLAM,
    VFX_DRAGON_CURVE_ORBIT,
    VFX_DRAGON_CURVE_KICK_ARC
} VFX_DragonCurveKind;

typedef struct VFX_DragonCurveSpec {
    VFX_DragonCurveKind kind;
    Vector3 origin;
    Vector3 dir;
    Vector3 right;
    float   groundY;
    float   scale;
    float   range;
    float   radius;
    float   latAmp;
    float   verAmp;
    float   waveSign;
    float   phaseOffset;
    bool    impacted;
    float   impactArc;
} VFX_DragonCurveSpec;

int     VFX_DragonQi_GetAsset(void);
int     VFX_ComposeDragonQi(Vector3 origin, VC_MaterialId material);
void    VFX_KillDragonQi(int handle);
Vector3 VFX_DragonCurve_Evaluate(float s, void *userData);
MotionFieldHandle VFX_DragonQi_CreateMotionWake(float radiusM, float emissionDurationSec,
                                                float tailLifetimeSec, float swirlMps);
void    VFX_DragonQi_UpdateMotionWake(MotionFieldHandle handle, Vector3 headPos, Vector3 headVel);
void    VFX_DragonQi_EndMotionWake(MotionFieldHandle *handle, bool immediate);
void    VFX_DragonQi_EmitWakeSparks(Vector3 pos, Vector3 velDir, float scale, int count);
void    VFX_ComposeDragonSlam(Vector3 impactPos, float scale, bool withGroundCrack);
void    VFX_ComposePalmPrint(Vector3 pos, Vector3 normal, float radius, float duration);

// ── Nong Mac Hoan The Decomposed Primaries ──────────────────────────────────
// 1. INK SPREAD (Common): ground-hugging sumi-e ink wash + bloomable Qi swirl
typedef enum {
    VFX_INK_SUMI_E_THICK = 0,
    VFX_INK_PALE_MIST,
    VFX_INK_CRIMSON_BLOOD,
    VFX_INK_GOLDEN_OBSIDIAN,
    VFX_INK_TAIJI_QI_SWIRL,
    VFX_INK_AZURE_VORTEX,
    VFX_INK_HOLY_BLOOM,
    VFX_INK_VENOM_MIASMA,
    VFX_INK_SOLAR_EMBER,
    VFX_INK_GLACIAL_FROST,
    VFX_INK_COBALT_MIST,
    VFX_INK_VARIANT_COUNT
} VFX_InkSpreadVariant;

typedef struct {
    VFX_InkSpreadVariant variant;
    float radius;
    float swirl;
    float density;
    float speed;
    float emission;
    float qiSwirl;
    bool inward;
    float seed;
} VFX_InkSpreadConfig;

const char          *VFX_InkSpreadVariant_Name(VFX_InkSpreadVariant v);
VFX_InkSpreadConfig  VFX_InkSpread_DefaultConfig(void);
VFX_InkSpreadConfig *VFX_InkSpread_GetLiveConfig(void);
int                  VFX_InkSpread_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                 VFX_ComposeInkSpreadNormalEx(Vector3 center, Vector3 normal, float t01, const VFX_InkSpreadConfig *cfg);
void                 VFX_ComposeInkSpreadEx(Vector3 center, float t01, const VFX_InkSpreadConfig *cfg);
void                 VFX_ComposeInkSpread(Vector3 center, float radius, float t01, VFX_InkSpreadVariant variant);
int                  VFX_InkSpread_SpawnNormalEx(Vector3 center, Vector3 normal, const VFX_InkSpreadConfig *cfg, float duration);
int                  VFX_InkSpread_SpawnEx(Vector3 center, const VFX_InkSpreadConfig *cfg, float duration);
int                  VFX_InkSpread_Spawn(Vector3 center, float radius, float duration, VFX_InkSpreadVariant variant);
void                 VFX_InkSpread_Kill(int handle);

// 2. QI STRAND VEIL (Common): tilted 3D meandering Qi vapor ribbons
typedef enum {
    VFX_QI_STRANDS_WHITE_SUMIE = 0,
    VFX_QI_STRANDS_DARK_INK,
    VFX_QI_STRANDS_AZURE_WIND,
    VFX_QI_STRANDS_GOLD_DRAGON,
    VFX_QI_STRANDS_VENOM_SILK,
    VFX_QI_STRANDS_GLACIAL_WIND,
    VFX_QI_STRANDS_VARIANT_COUNT
} VFX_QiStrandsVariant;

typedef struct {
    VFX_QiStrandsVariant variant;
    float radius;
    float ribbonWidth;
    int strandCount;
    float swirlSpeed;
    float intensity;
    float seed;
} VFX_QiStrandsConfig;

const char          *VFX_QiStrandsVariant_Name(VFX_QiStrandsVariant v);
VFX_QiStrandsConfig  VFX_QiStrands_DefaultConfig(void);
VFX_QiStrandsConfig *VFX_QiStrands_GetLiveConfig(void);
int                  VFX_QiStrands_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                 VFX_ComposeQiStrandsEx(Vector3 center, float t01, const VFX_QiStrandsConfig *cfg);
void                 VFX_ComposeQiStrands(Vector3 center, float radius, int strandCount, float t01, VFX_QiStrandsVariant variant);
int                  VFX_QiStrands_SpawnEx(Vector3 center, const VFX_QiStrandsConfig *cfg, float duration);
int                  VFX_QiStrands_Spawn(Vector3 center, float radius, float duration, VFX_QiStrandsVariant variant);
void                 VFX_QiStrands_Kill(int handle);

// 3. STRIKE BEAM (Common): descending crossed-plane lightning pillar
typedef enum {
    VFX_STRIKE_BEAM_TAIJI_WHITE = 0,
    VFX_STRIKE_BEAM_AZURE_THUNDER,
    VFX_STRIKE_BEAM_SOLAR_GOLD,
    VFX_STRIKE_BEAM_CRIMSON,
    VFX_STRIKE_BEAM_VARIANT_COUNT
} VFX_StrikeBeamVariant;

typedef struct {
    VFX_StrikeBeamVariant variant;
    float height;
    float width;
    int planeCount;
    float intensity;
    float boltJitter;
    float seed;
} VFX_StrikeBeamConfig;

const char           *VFX_StrikeBeamVariant_Name(VFX_StrikeBeamVariant v);
VFX_StrikeBeamConfig  VFX_StrikeBeam_DefaultConfig(void);
VFX_StrikeBeamConfig *VFX_StrikeBeam_GetLiveConfig(void);
int                   VFX_StrikeBeam_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                  VFX_ComposeStrikeBeamEx(Vector3 groundPos, float t01, const VFX_StrikeBeamConfig *cfg);
void                  VFX_ComposeStrikeBeam(Vector3 groundPos, float height, float width, float t01, VFX_StrikeBeamVariant variant);
int                   VFX_StrikeBeam_SpawnEx(Vector3 groundPos, const VFX_StrikeBeamConfig *cfg, float duration);
int                   VFX_StrikeBeam_Spawn(Vector3 groundPos, float height, float width, float duration, VFX_StrikeBeamVariant variant);
void                  VFX_StrikeBeam_Kill(int handle);

// 4. TAIJI MOTES (Common): co-swirling luminous spirit orbs & sumi-e ink droplets
typedef enum {
    VFX_TAIJI_MOTES_DUAL_INK_QI = 0,
    VFX_TAIJI_MOTES_INK_SPLASH,
    VFX_TAIJI_MOTES_SPIRIT_SWIRL,
    VFX_TAIJI_MOTES_GOLD_YIN_YANG,
    VFX_TAIJI_MOTES_VENOM_ICHOR,
    VFX_TAIJI_MOTES_VARIANT_COUNT
} VFX_TaijiMotesVariant;

typedef struct {
    VFX_TaijiMotesVariant variant;
    float radius;
    int count;
    float swirlStrength;
    float particleScale;
} VFX_TaijiMotesConfig;

const char           *VFX_TaijiMotesVariant_Name(VFX_TaijiMotesVariant v);
VFX_TaijiMotesConfig  VFX_TaijiMotes_DefaultConfig(void);
VFX_TaijiMotesConfig *VFX_TaijiMotes_GetLiveConfig(void);
int                   VFX_TaijiMotes_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                  VFX_TaijiMotes_Trigger(Vector3 center, const VFX_TaijiMotesConfig *cfg);
void                  VFX_ComposeTaijiMotesEx(Vector3 center, float t01, const VFX_TaijiMotesConfig *cfg);
void                  VFX_ComposeTaijiMotes(Vector3 center, float radius, float t01, VFX_TaijiMotesVariant variant);
int                   VFX_TaijiMotes_SpawnEx(Vector3 center, const VFX_TaijiMotesConfig *cfg, float duration);
int                   VFX_TaijiMotes_Spawn(Vector3 center, float radius, float duration, VFX_TaijiMotesVariant variant);
void                  VFX_TaijiMotes_Kill(int handle);

// ── Ngũ Độc / Martial Palm Core Primaries ──────────────────────────────────
// 1. PALM SEAL (Common): 3D cupped open martial palm SDF (projectile & stamp)
typedef enum {
    VFX_PALM_SEAL_PROJECTILE = 0,
    VFX_PALM_SEAL_STAMP,
    VFX_PALM_SEAL_MODE_COUNT
} VFX_PalmSealMode;

typedef struct {
    VFX_PalmSealMode mode;
    VC_MaterialId material;
    float radius;
    float cupDepth;
    float density;
    float emissionGain;
    float spinSpeed;
    float rimWeight;
    float pitchTiltDeg;  // Backward tilt for upright isometric readability (default 30 deg)
    Vector3 heading;     // Ground stamp forward direction (+fingertips); {0,0,0} falls back to +Z
    bool mirrorX;
    float seed;
} VFX_PalmSealConfig;

const char         *VFX_PalmSealMode_Name(VFX_PalmSealMode mode);
VFX_PalmSealConfig  VFX_PalmSeal_DefaultConfig(void);
VFX_PalmSealConfig *VFX_PalmSeal_GetLiveConfig(void);
int                 VFX_PalmSeal_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                VFX_ComposePalmSealEx(Vector3 pos, Vector3 forwardOrNormal, float t01, const VFX_PalmSealConfig *cfg);
void                VFX_ComposePalmSeal(Vector3 pos, Vector3 forwardOrNormal, VC_MaterialId mat, float radius, float t01);
int                 VFX_PalmSeal_SpawnEx(Vector3 pos, Vector3 forwardOrNormal, const VFX_PalmSealConfig *cfg, float duration);
void                VFX_PalmSeal_Kill(int handle);

// 2. VENOM MIASMA (Wood): terrain-conforming C9 telegraph / C11 corrosive pool / sanctuary
typedef enum {
    VFX_VENOM_MIASMA_TELEGRAPH = 0,
    VFX_VENOM_MIASMA_POOL,
    VFX_VENOM_MIASMA_SANCTUARY,
    VFX_VENOM_MIASMA_MODE_COUNT
} VFX_VenomMiasmaMode;

typedef struct {
    VFX_VenomMiasmaMode mode;
    float radius;
    float density;
    float emissionGain;
    float boilRate;
    float maxAlpha;
    float seed;
} VFX_VenomMiasmaConfig;

const char            *VFX_VenomMiasmaMode_Name(VFX_VenomMiasmaMode mode);
VFX_VenomMiasmaConfig  VFX_VenomMiasma_DefaultConfig(void);
VFX_VenomMiasmaConfig *VFX_VenomMiasma_GetLiveConfig(void);
int                    VFX_VenomMiasma_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                   VFX_ComposeVenomMiasmaEx(Vector3 center, float t01, const VFX_VenomMiasmaConfig *cfg);
void                   VFX_ComposeVenomMiasma(Vector3 center, float radius, float t01, VFX_VenomMiasmaMode mode);
int                    VFX_VenomMiasma_SpawnEx(Vector3 center, const VFX_VenomMiasmaConfig *cfg, float duration);
void                   VFX_VenomMiasma_SetPulse(int handle, float pulse01);
void                   VFX_VenomMiasma_Kill(int handle);

// 3. VENOM SPORE CLOUD (Wood): pooled multi-instance toxic mist & bioluminescent spores
typedef struct {
    float radius;
    int lobeCount;
    int sporeCount;
    float density;
    float emissionGain;
    float swirlSpeed;
    float directionalBias;
    float seed;
} VFX_VenomSporeConfig;

VFX_VenomSporeConfig  VFX_VenomSpore_DefaultConfig(void);
VFX_VenomSporeConfig *VFX_VenomSpore_GetLiveConfig(void);
int                   VFX_VenomSpore_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                  VFX_ComposeVenomSporeCloudEx(Vector3 origin, Vector3 dir, float t01, const VFX_VenomSporeConfig *cfg);
void                  VFX_ComposeVenomSporeCloud(Vector3 origin, Vector3 dir, float radius, float t01);
int                   VFX_VenomSporeCloud_SpawnEx(Vector3 origin, Vector3 dir, const VFX_VenomSporeConfig *cfg, float duration);
void                  VFX_VenomSporeCloud_Kill(int handle);

// 4. VENOM SKULL (Wood): dual-pass camera-biased cambered phantom toxic skull & smoke mantle
typedef enum {
    VFX_VENOM_SKULL_LUNGE  = 0, // Surges forward along dir from palm strike
    VFX_VENOM_SKULL_RISING = 1  // Emerges upward out of a poison mist/smoke wave
} VFX_VenomSkullMode;

typedef struct {
    VFX_VenomSkullMode mode;
    float radius;        // Skull + smoke mantle radius in meters (default 0.92)
    float travelDist;    // Forward lunge distance (LUNGE) or rise height (RISING) in meters
    float domeDepth;     // 3D camber bulge toward viewer/forward as fraction of radius (default 0.30)
    float density;       // Body ink opacity gain (default 1.15)
    float emissionGain;  // Eye soul-flame & fissure HDR gain (default 2.45)
    float smokeSpeed;    // Billowing smoke animation speed (default 1.15)
    float seed;
} VFX_VenomSkullConfig;

VFX_VenomSkullConfig  VFX_VenomSkull_DefaultConfig(void);
VFX_VenomSkullConfig *VFX_VenomSkull_GetLiveConfig(void);
int                   VFX_VenomSkull_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                  VFX_ComposeVenomSkullEx(Vector3 origin, Vector3 dir, float t01, const VFX_VenomSkullConfig *cfg);
void                  VFX_ComposeVenomSkull(Vector3 origin, Vector3 dir, float radius, float t01);
int                   VFX_VenomSkull_SpawnEx(Vector3 origin, Vector3 dir, const VFX_VenomSkullConfig *cfg, float duration);
void                  VFX_VenomSkull_Kill(int handle);

// 5. VENOM BUBBLES (Wood): single-batch dual-pass rising & popping iridescent toxic bubble swarm
typedef enum {
    VFX_VENOM_BUBBLES_CONE  = 0, // Forward directional cone spray along dir
    VFX_VENOM_BUBBLES_FIELD = 1  // Wide rising bubbling field over circular radius
} VFX_VenomBubblesMode;

typedef struct {
    VFX_VenomBubblesMode mode;
    float radius;        // Cone reach or field radius in meters (default 2.2)
    int bubbleCount;     // 4..24 bubbles per swarm (default 18)
    float minSize;       // Minimum bubble radius in meters (default 0.07)
    float maxSize;       // Maximum bubble radius in meters (default 0.21)
    float riseSpeed;     // Upward buoyancy in m/s (default 1.35)
    float density;       // Meniscus body opacity gain (default 1.10)
    float emissionGain;  // Iridescent rim + specular + pop flash gain (default 2.10)
    float seed;
} VFX_VenomBubblesConfig;

VFX_VenomBubblesConfig  VFX_VenomBubbles_DefaultConfig(void);
VFX_VenomBubblesConfig *VFX_VenomBubbles_GetLiveConfig(void);
int                     VFX_VenomBubbles_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                    VFX_ComposeVenomBubblesEx(Vector3 origin, Vector3 dir, float t01, const VFX_VenomBubblesConfig *cfg);
void                    VFX_ComposeVenomBubbles(Vector3 origin, Vector3 dir, float radius, float t01);
int                     VFX_VenomBubbles_SpawnEx(Vector3 origin, Vector3 dir, const VFX_VenomBubblesConfig *cfg, float duration);
void                    VFX_VenomBubbles_Kill(int handle);

// 6. POLLEN BURST (Wood): dual-pass single-batch flower pollen (Phấn Hoa) & toxic pollen (Phấn Độc)
typedef enum {
    VFX_POLLEN_FLOWER = 0, // Phấn Hoa: luminous golden-amber pollen dust & warm blossom haze
    VFX_POLLEN_VENOM  = 1  // Phấn Độc: chartreuse-gold + toxic-violet grains & dark-jade powder veil
} VFX_PollenVariant;

typedef enum {
    VFX_POLLEN_CONE  = 0,  // Directional palm-wind burst with aerodynamic drag hang-time
    VFX_POLLEN_CLOUD = 1   // Ambient drifting pollen veil over circular area
} VFX_PollenMode;

typedef struct {
    VFX_PollenVariant variant;
    VFX_PollenMode mode;
    float radius;        // Reach (CONE) or radius (CLOUD) in meters (default 2.0)
    int clusterCount;    // 6..44 multi-grain quads (~4 grains each = up to 176 grains)
    float veilDensity;   // Airy powdery haze & grain body opacity gain (default 0.95)
    float emissionGain;  // Shimmering twinkle highlight gain (default 2.25)
    float driftSpeed;    // Gentle Brownian & buoyant drift speed (default 0.72)
    float seed;
} VFX_PollenConfig;

VFX_PollenConfig  VFX_PollenBurst_DefaultConfig(void);
VFX_PollenConfig *VFX_PollenBurst_GetLiveConfig(void);
int               VFX_PollenBurst_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void              VFX_ComposePollenBurstEx(Vector3 origin, Vector3 dir, float t01, const VFX_PollenConfig *cfg);
void              VFX_ComposePollenBurst(Vector3 origin, Vector3 dir, VFX_PollenVariant variant, float radius, float t01);
int               VFX_PollenBurst_SpawnEx(Vector3 origin, Vector3 dir, const VFX_PollenConfig *cfg, float duration);
void              VFX_PollenBurst_Kill(int handle);

// ── Xích Dương Lưu Tinh Chưởng Primaries (Fire) ─────────────────────────────
// 1. METEOR DIVE CONE (Fire): 3D oriented bow-shock plunge shell wrapping an aerial dive
typedef struct {
    VC_MaterialId material;
    float length;        // Axial cone length behind nose tip in meters (default 2.45)
    float radius;        // Max skirt radius in meters (default 0.92)
    float density;       // Dark soot BODY pass opacity gain (default 1.15)
    float emissionGain;  // Leading bow-shock & streak EMISSION HDR gain (default 2.65)
    float swirlSpeed;    // Helical vortex scroll speed (default 2.2)
    float pulseBoost;    // Transient flare boost driven by rapid-palm beats (0..1)
    float seed;
} VFX_MeteorDiveConeConfig;

VFX_MeteorDiveConeConfig  VFX_MeteorDiveCone_DefaultConfig(void);
VFX_MeteorDiveConeConfig *VFX_MeteorDiveCone_GetLiveConfig(void);
int                       VFX_MeteorDiveCone_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                      VFX_ComposeMeteorDiveConeEx(Vector3 tipPos, Vector3 diveDir, float t01, const VFX_MeteorDiveConeConfig *cfg);
void                      VFX_ComposeMeteorDiveCone(Vector3 tipPos, Vector3 diveDir, float radius, float t01);
int                       VFX_MeteorDiveCone_SpawnEx(Vector3 tipPos, Vector3 diveDir, const VFX_MeteorDiveConeConfig *cfg, float duration);
void                      VFX_MeteorDiveCone_UpdateTransform(int handle, Vector3 tipPos, Vector3 diveDir);
void                      VFX_MeteorDiveCone_Pulse(int handle, float boost01);
void                      VFX_MeteorDiveCone_Stop(int handle);
void                      VFX_MeteorDiveCone_Kill(int handle);

// 2. FIRE RING BLADE (Fire): spinning dual-pass fiery chakram ring for curving twin-arc throws
typedef struct {
    float radius;        // Outer blade radius in meters (default 0.86)
    float innerRatio;    // Inner hollow ratio 0.12..0.72 (default 0.34)
    float tiltDeg;       // Banking tilt angle in degrees (default 16)
    float spinSpeed;     // Angular spin velocity in rad/s (default 13.5)
    float bladeTeeth;    // Scythe sawtooth lobes around edge (default 5)
    float density;       // Obsidian blade body opacity gain (default 1.22)
    float emissionGain;  // Cutting rim HDR emission gain (default 2.75)
    float spinSign;      // +1 CCW or -1 CW for mirrored twin throws
    float seed;
} VFX_FireRingBladeConfig;

VFX_FireRingBladeConfig  VFX_FireRingBlade_DefaultConfig(void);
VFX_FireRingBladeConfig *VFX_FireRingBlade_GetLiveConfig(void);
int                      VFX_FireRingBlade_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                     VFX_ComposeFireRingBladeEx(Vector3 pos, Vector3 forward, float t01, const VFX_FireRingBladeConfig *cfg);
void                     VFX_ComposeFireRingBlade(Vector3 pos, Vector3 forward, float radius, float t01);
int                      VFX_FireRingBlade_SpawnEx(Vector3 pos, Vector3 forward, const VFX_FireRingBladeConfig *cfg, float duration);
void                     VFX_FireRingBlade_Kill(int handle);

// 3. SOLAR ORBIT FLARES (Fire): 3 high-speed gyroscopic orbiting solar-flare comets (zero dome)
typedef struct {
    float radius;        // Orbit radius in meters (default 0.98)
    float ribbonWidth;   // Comet ribbon width in meters (default 0.24)
    float orbitSpeed;    // Angular orbit speed in rad/s (default 5.4)
    float arcSpanDeg;    // Trailing ribbon arc span in degrees (default 115)
    float density;       // Charred soot wake opacity gain (default 1.24)
    float emissionGain;  // Comet nucleus & plasma core HDR gain (default 2.80)
    float seed;
} VFX_SolarOrbitFlaresConfig;

VFX_SolarOrbitFlaresConfig  VFX_SolarOrbitFlares_DefaultConfig(void);
VFX_SolarOrbitFlaresConfig *VFX_SolarOrbitFlares_GetLiveConfig(void);
int                         VFX_SolarOrbitFlares_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams);
void                        VFX_ComposeSolarOrbitFlaresEx(Vector3 center, float t01, const VFX_SolarOrbitFlaresConfig *cfg);
void                        VFX_ComposeSolarOrbitFlares(Vector3 center, float radius, float t01);
int                         VFX_SolarOrbitFlares_SpawnEx(Vector3 center, const VFX_SolarOrbitFlaresConfig *cfg, float duration);
void                        VFX_SolarOrbitFlares_SetCenter(int handle, Vector3 center);
void                        VFX_SolarOrbitFlares_TriggerIntercept(int handle, Vector3 hitPos);
void                        VFX_SolarOrbitFlares_Stop(int handle);
void                        VFX_SolarOrbitFlares_Kill(int handle);

// ── Volumetric Raymarched Qi Charge & Energy Burst (64^3 3D Noise Atlas) ────
typedef enum VFX_VolumetricEnergyPalette {
    VFX_VOL_ENERGY_PALETTE_FIRE_THUNDER = 0, // Fire & Ash: charcoal smoke, deep crimson, burnt amber, gold filaments
    VFX_VOL_ENERGY_PALETTE_FROST_PLASMA,     // Frost Plasma: dark slate mist, deep sapphire, electric teal, pale-blue veins
    VFX_VOL_ENERGY_PALETTE_VOID_VIOLET,      // Void Violet: obsidian smoke, deep indigo, magenta-violet cracks
    VFX_VOL_ENERGY_PALETTE_JADE_QI,          // Jade Qi: dark ink-mist, deep emerald, luminous jade filaments
    VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL,     // Golden Metal: iron soot, bronze-amber, molten gold filaments
    VFX_VOL_ENERGY_PALETTE_EARTH_MAGMA,      // Earth Magma: basalt ash, umber-ochre, glowing magma amber
    VFX_VOL_ENERGY_PALETTE_COUNT
} VFX_VolumetricEnergyPalette;

const char                 *VFX_VolumetricEnergyPalette_Name(VFX_VolumetricEnergyPalette palette);
VFX_VolumetricEnergyPalette VFX_VolumetricEnergyPalette_FromMaterial(VC_MaterialId mat);

// 1. VOLUMETRIC QI CHARGE (Tụ khí): spiral vortex implosion, inward tendrils, equatorial inflow disc & singularity lensing
typedef struct VFX_VolumetricQiChargeConfig {
    Vector3                     position;           // World-space center (meters)
    VFX_VolumetricEnergyPalette palette;            // Color/smoke palette preset
    float                       scale;              // Uniform world scale multiplier (meters, default 0.85)
    float                       duration;           // Charge duration in seconds (default 1.55)
    float                       exposure;           // Radiance exposure multiplier (0.30..1.80, default 0.92)
    float                       smokeDensity;       // Absorptive swirling mist multiplier (0.20..2.50, default 1.15)
    float                       turbulence;         // Spiral arm breakup & chaos (0.30..2.20, default 1.25)
    float                       refractionStrength; // Inward gravitational lensing distortion (0..1.50, default 1.0)
    int                         maxSteps;           // Max raymarch steps (20..72, default 40)
    bool                        adaptiveStep;       // Empty-space stride acceleration (default true)
    bool                        looping;            // Continuous looping charge (default false)
    bool                        enableLight;        // Dynamic bounce VFXLight at center (default true)
    unsigned int                seed;               // 0 = reproducible default noise phase
} VFX_VolumetricQiChargeConfig;

VFX_VolumetricQiChargeConfig  VFX_VolumetricQiCharge_DefaultConfig(void);
VFX_VolumetricQiChargeConfig *VFX_VolumetricQiCharge_GetLiveConfig(void);
int                           VFX_VolumetricQiCharge_GetParams(VFX_VolumetricQiChargeConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                           VFX_ComposeVolumetricQiCharge(const VFX_VolumetricQiChargeConfig *config);
int                           VFX_ComposeVolumetricQiChargeSimple(Vector3 center, VC_MaterialId mat, float scale, float duration);
void                          VFX_KillVolumetricQiCharge(int handle);
void                          VFX_VolumetricQiCharge_KillAll(void);
int                           VC_VolumetricQiCharge_GetActiveCount(void);
void                          VC_VolumetricQiCharge_Update(float dt);
void                          VC_VolumetricQiCharge_Draw3D(Camera3D cam);
void                          VC_VolumetricQiCharge_DrawRefraction(Camera3D cam);

// 2. VOLUMETRIC ENERGY BURST (Nổ): anisotropic detonation, plasma jets, optional smoke plumes & Mach shockwave ring
typedef struct VFX_VolumetricEnergyBurstConfig {
    Vector3                     position;           // World-space detonation center (meters)
    VFX_VolumetricEnergyPalette palette;            // Color/smoke palette preset
    float                       scale;              // Uniform world scale multiplier (meters, default 0.85)
    float                       duration;           // Detonation duration in seconds (default 3.15)
    float                       exposure;           // Radiance exposure multiplier (0.30..1.80, default 0.90)
    float                       smokeDensity;       // Absorptive shredded smoke multiplier (0.0..2.50, default 0.0 = no smoke)
    float                       turbulence;         // Domain warp, ejecta spikes & chaos (0.30..2.20, default 1.25)
    float                       refractionStrength; // Outward turbulent shockwave distortion (0..1.50, default 1.0)
    int                         maxSteps;           // Max raymarch steps (16..72, default 32)
    bool                        adaptiveStep;       // Empty-space stride acceleration (default true)
    bool                        enableLight;        // Dynamic detonation VFXLight at center (default true)
    unsigned int                seed;               // 0 = reproducible default noise phase
} VFX_VolumetricEnergyBurstConfig;

VFX_VolumetricEnergyBurstConfig  VFX_VolumetricEnergyBurst_DefaultConfig(void);
VFX_VolumetricEnergyBurstConfig *VFX_VolumetricEnergyBurst_GetLiveConfig(void);
int                              VFX_VolumetricEnergyBurst_GetParams(VFX_VolumetricEnergyBurstConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                              VFX_ComposeVolumetricEnergyBurst(const VFX_VolumetricEnergyBurstConfig *config);
int                              VFX_ComposeVolumetricEnergyBurstSimple(Vector3 center, VC_MaterialId mat, float scale, float duration);
void                             VFX_KillVolumetricEnergyBurst(int handle);
void                             VFX_VolumetricEnergyBurst_KillAll(void);
int                              VC_VolumetricEnergyBurst_GetActiveCount(void);
void                             VC_VolumetricEnergyBurst_Update(float dt);
void                             VC_VolumetricEnergyBurst_Draw3D(Camera3D cam);
void                             VC_VolumetricEnergyBurst_Prepare(Camera3D cam);
bool                             VC_VolumetricEnergyBurst_HasPrepared(void);
void                             VC_VolumetricEnergyBurst_DrawRefraction(Camera3D cam);
void                             VC_VolumetricEnergyBurst_Unload(void);

// 3. RAYMARCH SHOCKWAVE (Sóng xung kích 3D): volumetric Mach ring, dome, supersonic cone & dual pulse
typedef enum VFX_RaymarchShockwaveShape {
    VFX_RAYMARCH_SHOCK_GROUND_RING = 0, // Expanding toroidal Mach pressure ring + vortex wake & echo ring
    VFX_RAYMARCH_SHOCK_SPHERE_DOME,     // Hollow 3D expanding spherical shockwave shell + equatorial belt
    VFX_RAYMARCH_SHOCK_MACH_CONE,       // Layered directional hollow sonic pressure rings + subtle slipstream
    VFX_RAYMARCH_SHOCK_DOUBLE_PULSE,    // Dual counter-swirling resonant shockwave rings
    VFX_RAYMARCH_SHOCK_SHAPE_COUNT
} VFX_RaymarchShockwaveShape;

const char *VFX_RaymarchShockwaveShape_Name(VFX_RaymarchShockwaveShape shape);

typedef struct VFX_RaymarchShockwaveConfig {
    Vector3                     position;           // World-space origin (meters)
    Vector3                     direction;          // Symmetry/up axis (GROUND_RING/DOME/PULSE) or forward blast axis (MACH_CONE)
    VFX_RaymarchShockwaveShape  shape;              // 3D volumetric shockwave geometry preset
    VFX_VolumetricEnergyPalette palette;            // Color/smoke palette preset (default FROST_PLASMA)
    float                       scale;              // Uniform world scale multiplier (meters, default 0.95)
    float                       duration;           // Shockwave duration in seconds (default 1.65)
    float                       exposure;           // Radiance exposure multiplier (0.30..1.80, default 0.92)
    float                       smokeDensity;       // Optional dust/soot entrainment (0.0..2.50, default 0.0 = no smoke)
    float                       turbulence;         // Mach lip warp & radial rib chaos (0.25..2.20, default 1.15)
    float                       refractionStrength; // Full-res shockwave air distortion (0..1.50, default 1.00)
    int                         maxSteps;           // Max raymarch steps (14..64, default 22)
    bool                        adaptiveStep;       // Empty-space stride acceleration (default true)
    bool                        enableLight;        // Dynamic bounce VFXLight at origin (default true)
    unsigned int                seed;               // 0 = reproducible default noise phase
} VFX_RaymarchShockwaveConfig;

VFX_RaymarchShockwaveConfig  VFX_RaymarchShockwave_DefaultConfig(void);
VFX_RaymarchShockwaveConfig *VFX_RaymarchShockwave_GetLiveConfig(void);
int                          VFX_RaymarchShockwave_GetParams(VFX_RaymarchShockwaveConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                          VFX_ComposeRaymarchShockwave(const VFX_RaymarchShockwaveConfig *config);
int                          VFX_ComposeRaymarchShockwaveSimple(Vector3 center, VC_MaterialId mat,
                                                                VFX_RaymarchShockwaveShape shape, float scale, float duration);
void                         VFX_KillRaymarchShockwave(int handle);
void                         VFX_RaymarchShockwave_KillAll(void);
int                          VC_RaymarchShockwave_GetActiveCount(void);
void                         VC_RaymarchShockwave_Update(float dt);
void                         VC_RaymarchShockwave_Draw3D(Camera3D cam);
void                         VC_RaymarchShockwave_Prepare(Camera3D cam);
bool                         VC_RaymarchShockwave_HasPrepared(void);
void                         VC_RaymarchShockwave_DrawRefraction(Camera3D cam);
void                         VC_RaymarchShockwave_Unload(void);

// 4. VOLUMETRIC QI TRANSFER (Truyền Khí / Ma Khí A->B): generalized 3D raymarched braided
//    energy/qi conduit between arbitrary world points A and B with S-curve, direct beam,
//    twin helix & overhead arc siphon styles, A->Mid->B palettes, traveling surge pulses,
//    swirling endpoint coronas, and live endpoint/intensity control for skills/bosses/formations.
typedef enum VFX_VolumetricQiTransferStyle {
    VFX_QI_TRANSFER_STYLE_SINUOUS = 0,  // Undulating 3D S-curve qi/miasma stream (Ma Khí)
    VFX_QI_TRANSFER_STYLE_DIRECT_BEAM,  // Taut high-pressure channeled energy stream
    VFX_QI_TRANSFER_STYLE_TWIN_HELIX,   // Counter-rotating dual helical streams (Yin-Yang / Twin Qi)
    VFX_QI_TRANSFER_STYLE_ARC_SIPHON,   // High sweeping overhead soul/leyline siphon arch
    VFX_QI_TRANSFER_STYLE_QI_WAVE,      // Non-continuous traveling qi palm blast (Chưởng Khí) from A -> B
    VFX_QI_TRANSFER_STYLE_COUNT
} VFX_VolumetricQiTransferStyle;

typedef enum VFX_VolumetricQiTransferPalette {
    VFX_QI_TRANSFER_PALETTE_DEMONIC_VOID = 0, // Tử Linh: deep violet -> indigo -> electric cyan
    VFX_QI_TRANSFER_PALETTE_JADE_SOUL,        // Bích Hồn: luminous emerald -> turquoise -> azure
    VFX_QI_TRANSFER_PALETTE_BLOOD_MOON,       // Huyết Nguyệt: crimson scarlet -> rose-magenta -> ember orange
    VFX_QI_TRANSFER_PALETTE_GOLDEN_FLAME,     // Kim Diễm: flame orange -> imperial gold -> pale gold
    VFX_QI_TRANSFER_PALETTE_FROST_STREAM,     // Hàn Băng: deep sapphire -> glacial teal -> frost cyan
    VFX_QI_TRANSFER_PALETTE_EARTH_LEYLINE,    // Hậu Thổ: basalt amber -> molten ochre -> jade-gold
    VFX_QI_TRANSFER_PALETTE_TAIJI_DUAL,       // Thái Cực: yin ink-indigo -> silver -> yang gold
    VFX_QI_TRANSFER_PALETTE_THUNDER_ARC,      // Lôi Đình: electric violet -> plasma cobalt -> arc cyan
    VFX_QI_TRANSFER_PALETTE_COUNT
} VFX_VolumetricQiTransferPalette;

const char                      *VFX_VolumetricQiTransferStyle_Name(VFX_VolumetricQiTransferStyle style);
const char                      *VFX_VolumetricQiTransferPalette_Name(VFX_VolumetricQiTransferPalette palette);
VFX_VolumetricQiTransferPalette  VFX_VolumetricQiTransferPalette_FromMaterial(VC_MaterialId mat);

typedef struct VFX_VolumetricQiTransferConfig {
    Vector3                         startPos;           // World-space emitter Point A (meters)
    Vector3                         endPos;             // World-space receiver Point B (meters)
    Vector3                         bendNormal;         // Optional curve up-plane normal (zero = auto world +Y)
    VFX_VolumetricQiTransferStyle   style;              // 3D volumetric conduit geometry preset
    VFX_VolumetricQiTransferPalette palette;            // Dual-endpoint A -> Mid -> B color palette
    float                           radius;             // Base stream radius in meters (0.08..2.0, default 0.36)
    float                           bendAmp;            // S-curve / arch bend multiplier (0.0..2.5, default 1.0)
    float                           duration;           // Lifetime in seconds when !looping (default 3.80)
    float                           travelDuration;     // Initial A->B front launch duration (0 = instant, default 0.65)
    float                           flowSpeed;          // Advection & surge pulse speed multiplier (default 1.0)
    float                           exposure;           // Radiance exposure multiplier (0.20..2.50, default 0.96)
    float                           smokeDensity;       // Absorptive dark miasma carrier density (0.0..3.0, default 0.45)
    float                           turbulence;         // Domain warp & filament flutter (0.20..2.50, default 1.05)
    float                           moteDensity;        // 3D helical sparkling embers & 4-point star density (0.0..2.0, default 1.0)
    float                           refractionStrength; // Optional full-res air lensing around stream (0.0..2.0, default 0.35)
    int                             maxSteps;           // Max raymarch steps (16..64, default 32)
    bool                            adaptiveStep;       // Empty-space stride acceleration (default true)
    bool                            looping;            // Continuous channel/tether until Stop/Kill (default false)
    bool                            enableLight;        // Dynamic bounce VFXLight along stream/wave (default true)
    unsigned int                    seed;               // 0 = reproducible default noise phase
    bool                            useCustomColors;    // True to override palette with custom RGB fields below
    Vector3                         colorA;             // Custom endpoint A RGB [0..1]
    Vector3                         colorMid;           // Custom mid-stream RGB [0..1]
    Vector3                         colorB;             // Custom endpoint B RGB [0..1]
    Vector3                         colorCore;          // Custom narrow incandescent core RGB [0..1]
    Vector3                         colorSmoke;         // Custom dark absorptive carrier RGB [0..1]
} VFX_VolumetricQiTransferConfig;

VFX_VolumetricQiTransferConfig  VFX_VolumetricQiTransfer_DefaultConfig(void);
VFX_VolumetricQiTransferConfig *VFX_VolumetricQiTransfer_GetLiveConfig(void);
int                             VFX_VolumetricQiTransfer_GetParams(VFX_VolumetricQiTransferConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                             VFX_ComposeVolumetricQiTransfer(const VFX_VolumetricQiTransferConfig *config);
int                             VFX_ComposeVolumetricQiTransferSimple(Vector3 startPos, Vector3 endPos, VC_MaterialId mat,
                                                                      VFX_VolumetricQiTransferStyle style, float radius, float duration);
bool                            VFX_VolumetricQiTransfer_SetEndpoints(int handle, Vector3 startPos, Vector3 endPos);
bool                            VFX_VolumetricQiTransfer_SetIntensity(int handle, float intensity01);
void                            VFX_VolumetricQiTransfer_ReplayFront(int handle);
void                            VFX_VolumetricQiTransfer_Stop(int handle);
bool                            VFX_VolumetricQiTransfer_IsActive(int handle);
void                            VFX_KillVolumetricQiTransfer(int handle);
void                            VFX_VolumetricQiTransfer_KillAll(void);
int                             VC_VolumetricQiTransfer_GetActiveCount(void);
void                            VC_VolumetricQiTransfer_Update(float dt);
void                            VC_VolumetricQiTransfer_Draw3D(Camera3D cam);
void                            VC_VolumetricQiTransfer_Prepare(Camera3D cam);
bool                            VC_VolumetricQiTransfer_HasPrepared(void);
void                            VC_VolumetricQiTransfer_DrawRefraction(Camera3D cam);
void                            VC_VolumetricQiTransfer_Unload(void);

// 5. VOLUMETRIC ARCANE NODE (Trận Ấn / Điểm Khí): standalone generalized 3D raymarched
// 54. VOLUMETRIC ARCANE NODE — Standalone generalized 3D point-anchored swirling
//    plasma vortex + anamorphic flare + 3D orbital embers (no geometric rune circles).
//    Use independently as Qi Transfer source/target nodes, ground energy arrays,
//    casting focal points, portals, or impact bursts.
typedef enum VFX_ArcaneNodeMode {
    VFX_ARCANE_NODE_EMIT = 0,   // Outward spiraling vortex & radiating embers (source emitter)
    VFX_ARCANE_NODE_ABSORB,     // Inward converging vortex & suction embers (target receiver)
    VFX_ARCANE_NODE_PORTAL,     // Balanced counter-rotating energy vortex / portal gate
    VFX_ARCANE_NODE_IMPACT,     // One-shot expanding burst vortex & shock starburst
    VFX_ARCANE_NODE_MODE_COUNT
} VFX_ArcaneNodeMode;

typedef enum VFX_ArcaneNodeOrientation {
    VFX_ARCANE_NODE_ORIENT_BILLBOARD = 0, // Always faces camera
    VFX_ARCANE_NODE_ORIENT_GROUND,        // Flat horizontal XZ circle on ground
    VFX_ARCANE_NODE_ORIENT_AXIS,          // Oriented perpendicular to custom 3D `normal`
    VFX_ARCANE_NODE_ORIENT_COUNT
} VFX_ArcaneNodeOrientation;

const char *VFX_ArcaneNodeMode_Name(VFX_ArcaneNodeMode mode);
const char *VFX_ArcaneNodeOrientation_Name(VFX_ArcaneNodeOrientation orient);

typedef struct VFX_ArcaneNodeConfig {
    Vector3                         position;       // World-space center (meters)
    Vector3                         normal;         // Axis normal when orientation == ORIENT_AXIS
    VFX_ArcaneNodeMode              mode;           // Behavioral preset (EMIT/ABSORB/PORTAL/IMPACT)
    VFX_ArcaneNodeOrientation       orientation;    // 3D orientation plane (BILLBOARD/GROUND/AXIS)
    VFX_VolumetricQiTransferPalette palette;        // Shared 8 Wuxing palettes
    int                             paletteEnd;     // 0=Source A hue, 1=Target B hue, 2=Mid hue
    float                           radius;         // Outer vortex radius in meters (default 1.05)
    float                           duration;       // Lifetime in seconds when !looping (default 4.0)
    float                           spinSpeed;      // Vortex angular speed multiplier (default 1.0)
    float                           exposure;       // Radiance exposure multiplier (default 1.05)
    float                           smokeDensity;   // Dark absorptive miasma carrier (0.0..3.0, default 0.45)
    float                           turbulence;     // Vortex swirl chaos (default 1.0)
    float                           flareIntensity; // Anamorphic cross-flare & core star intensity (0.0 disables, default 1.0)
    float                           moteDensity;    // Swirling 3D orbital embers density (0.0 disables, default 1.0)
    int                             maxSteps;       // Max raymarch steps (14..48, default 24)
    bool                            looping;        // Continuous until Stop/Kill (ignored for IMPACT)
    bool                            enableLight;    // Dynamic bounce VFXLight at center (default true)
    unsigned int                    seed;           // 0 = reproducible default noise phase
    bool                            useCustomColors;// True to override palette with custom RGB fields below
    Vector3                         colorPrimary;   // Custom primary plasma RGB [0..1]
    Vector3                         colorSecondary; // Custom secondary outer plasma RGB [0..1]
    Vector3                         colorCore;      // Custom pinpoint star core RGB [0..1]
    Vector3                         colorSmoke;     // Custom dark carrier RGB [0..1]
} VFX_ArcaneNodeConfig;

VFX_ArcaneNodeConfig  VFX_ArcaneNode_DefaultConfig(void);
VFX_ArcaneNodeConfig *VFX_ArcaneNode_GetLiveConfig(void);
int                   VFX_ArcaneNode_GetParams(VFX_ArcaneNodeConfig *cfg, VFX_ParamDef *outParams, int maxParams);
int                   VFX_ComposeArcaneNode(const VFX_ArcaneNodeConfig *config);
int                   VFX_ComposeArcaneNodeSimple(Vector3 position, VC_MaterialId mat,
                                                  VFX_ArcaneNodeMode mode, float radius, float duration);
bool                  VFX_ArcaneNode_SetPosition(int handle, Vector3 position);
bool                  VFX_ArcaneNode_SetNormal(int handle, Vector3 normal);
bool                  VFX_ArcaneNode_SetIntensity(int handle, float intensity01);
void                  VFX_ArcaneNode_TriggerPulse(int handle);
void                  VFX_ArcaneNode_Stop(int handle);
bool                  VFX_ArcaneNode_IsActive(int handle);
void                  VFX_KillArcaneNode(int handle);
void                  VFX_ArcaneNode_KillAll(void);
int                   VC_ArcaneNode_GetActiveCount(void);
void                  VC_ArcaneNode_Update(float dt);
void                  VC_ArcaneNode_Draw3D(Camera3D cam);
void                  VC_ArcaneNode_Prepare(Camera3D cam);
bool                  VC_ArcaneNode_HasPrepared(void);
void                  VC_ArcaneNode_DrawRefraction(Camera3D cam);
void                  VC_ArcaneNode_Unload(void);

#endif // VISUAL_COMPOSER_H
