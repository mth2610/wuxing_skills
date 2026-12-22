#ifndef SKILL_HELPER_H
#define SKILL_HELPER_H

#include "raylib.h"
#include "skills/skill_curve.h"
#include "core/force_field.h"
#include "skills/skill_manager.h"
#include <stdbool.h>
#include "post_process/camera_context.h"

// 1. Effect Preset
typedef enum {
    EFFECT_PRESET_FIRE_EXPLOSION,
    EFFECT_PRESET_ICE_SHATTER,
    EFFECT_PRESET_WATER_SPLASH,
    EFFECT_PRESET_LIGHTNING_IMPACT,
    EFFECT_PRESET_EARTH_CRACK,
    EFFECT_PRESET_WOOD_BLOOM,
    EFFECT_PRESET_METAL_SHARD,
    EFFECT_PRESET_TAIJI_BURST
} EffectPresetType;

#include "core/composition/visual_composer.h"

// F0 purge (28/07/2026): `SpawnImpactEffect` / `SpawnCastEffect` /
// `SpawnProjectileTrail` were aliases for VFX_ComposeImpact / VFX_ComposeCast /
// VFX_ComposeProjectileTrail, all three of which are deleted. The aliases are
// gone rather than pointed at something else — an alias that quietly changes
// what it means is how a purge turns into a mystery.
//
// There is deliberately no automatic visual successor wired for cast, impact,
// or projectile trails; rebuilding them belongs to the owning skill.

// Element → material, for callers still holding an EffectPresetType. Kept next
// to the enum so a new preset cannot be added without seeing it.
static inline VC_MaterialId SkillHelper_PresetMaterial(EffectPresetType p)
{
    switch (p)
    {
    case EFFECT_PRESET_FIRE_EXPLOSION:    return VC_MAT_FIRE;
    case EFFECT_PRESET_ICE_SHATTER:       return VC_MAT_ICE;
    case EFFECT_PRESET_WATER_SPLASH:      return VC_MAT_WATER;
    case EFFECT_PRESET_LIGHTNING_IMPACT:  return VC_MAT_LIGHTNING;
    case EFFECT_PRESET_EARTH_CRACK:       return VC_MAT_EARTH;
    case EFFECT_PRESET_WOOD_BLOOM:        return VC_MAT_WOOD;
    case EFFECT_PRESET_METAL_SHARD:       return VC_MAT_METAL;
    case EFFECT_PRESET_TAIJI_BURST:       return VC_MAT_TAIJI;
    default:                              return VC_MAT_QI;
    }
}



// Audio presets — reuse EffectPresetType so skill authors call the same enum
// value for both image and sound. Each loads (via ResourceManager_LoadSound,
// cached) and plays a per-element Sound on first use, then just PlaySound()s
// the cached handle on subsequent calls. No Flight-stage preset (looping/
// ambient audio during flight is a different mechanism than one-shot
// PlaySound; out of scope here).
//
// NOTE: as of this writing no per-element SFX assets exist under assets/ yet
// (content gap, not a Core Agent decision) — these currently TraceLog a
// one-time LOG_WARNING per missing preset and return without playing
// anything or crashing. Once real .wav/.ogg assets are added under
// assets/sounds/, wire the paths into the switch in skill_helper.c.
void PlayCastSound(EffectPresetType preset);
void PlayImpactSound(EffectPresetType preset);

// 2. Damage Volume
typedef enum {
    SHAPE_CIRCLE,
    SHAPE_BOX,
    SHAPE_CONE
} ShapeType;

typedef struct {
    ShapeType shape;
    Vector3 center;
    float radius;
    float damagePerSecond;
    float tickInterval;
    float duration;
    bool active;
    float timer;
    float tickTimer;
} DamageVolume;

void DamageVolume_Init(void);
void DamageVolume_Update(float dt);
int SpawnDamageVolume(DamageVolume config);
void DamageVolume_Unload(void);

// 3. Skill Timeline
typedef struct {
    float current;
    float duration;
} SkillTimeline;

void Timeline_Start(SkillTimeline *t, float duration);
bool Timeline_Event(SkillTimeline *t, float triggerTime, float dt);
bool Timeline_Finished(SkillTimeline *t);

// 3b. Layered Timeline (staggered multi-layer schedule)
#define TIMELINE_MAX_LAYERS 8

typedef struct {
    const char *tag;
    float start;
    float duration; // >0: continuous window (IsLayerActive/LayerProgress). ~0: one-shot event (LayerEvent)
} TimelineLayer;

typedef struct {
    float current;
    TimelineLayer layers[TIMELINE_MAX_LAYERS];
    int layerCount;
} LayeredTimeline;

void Timeline_LayeredStart(LayeredTimeline *t);
bool Timeline_AddLayer(LayeredTimeline *t, const char *tag, float start, float duration);
bool Timeline_IsLayerActive(const LayeredTimeline *t, int layerIndex);
float Timeline_LayerProgress(const LayeredTimeline *t, int layerIndex);
bool Timeline_LayerEvent(const LayeredTimeline *t, int layerIndex, float dt);

// 3c. Curve-driven flight (CORE_ISSUES.md Item 34 follow-up: sandbox-tunable
// system upgrade). One frame's advance for a projectile whose speed follows
// a SkillCurve over time — NOT over fraction-of-distance-to-target. This
// matters: indexing a speed curve by distance-progress makes a far-away
// target silently stretch the whole curve over a longer path, and leaves
// nothing capping how far a cast can travel. Here, t01 = clamp(elapsed /
// maxDuration, 0, 1) indexes speedCurve; *traveled accumulates
// SkillCurve_Eval(speedCurve, t01) * dt and is clamped to maxRange.
// *arrived becomes true the moment *traveled reaches min(targetDistance,
// maxRange), or elapsed + dt >= maxDuration — whichever happens first. This
// guarantees a cast can never fly farther than maxRange or longer than
// maxDuration regardless of target distance or the curve's shape.
// maxDuration/maxRange are meant to be ordinary sandbox tunables themselves
// (phase = the flight phase's tag), so both the ramp shape and the hard cap
// are adjustable.
void SkillHelper_StepCurveFlight(const SkillCurve *speedCurve, float elapsed, float dt,
                                  float maxDuration, float maxRange, float targetDistance,
                                  float *traveled, bool *arrived);

// 3d. Single-force-layer evaluation. Evaluates one ForceLayer (core/force_field.h)
// without needing to build a whole ForceField container just to hold it — for
// a skill's tunable "extra force" applied only during one phase (register the
// layer's own float fields, e.g. .strength, as ordinary phase-tagged
// SkillTunableEntry rows). axisOrigin/axisDir only matter for
// FORCE_RADIAL_AXIS/FORCE_VORTEX_AXIS layers — pass (Vector3){0} for
// anything else, same convention as ForceField_Evaluate.
Vector3 SkillHelper_EvaluateForceLayer(const ForceLayer *layer, Vector3 pos, Vector3 vel,
                                        float time, Vector3 axisOrigin, Vector3 axisDir);

// 3e. Fully-configurable, always-additive tunable force mix. All 8 curated
// ForceTypes are simultaneously available — each with its own strength
// (0 = that type contributes nothing) AND its own full relevant parameter
// set (direction/origin/noise as applicable), not just a shared strength
// number. There's no "select one type" step: dial up as many types as you
// want at once (e.g. curl + gravity-point together), and they all compose
// into the same ForceField. A skill wanting an independent mix per phase
// declares one static SkillForceMix per phase and calls
// SkillForceMix_MakeTunables once. Excludes FORCE_RADIAL_AXIS/
// FORCE_VORTEX_AXIS/FORCE_VECTOR_TEXTURE (need axis/GPU context a generic
// per-phase mix doesn't have).
typedef struct {
    float windStrength, windDirX, windDirY, windDirZ, windNoiseScale, windNoiseSpeed;
    float perlinStrength, perlinNoiseScale, perlinNoiseSpeed;
    float curlStrength, curlNoiseScale, curlNoiseSpeed;
    float gravDirStrength, gravDirX, gravDirY, gravDirZ;
    float gravPtStrength, gravPtOriginX, gravPtOriginY, gravPtOriginZ;
    float vortexStrength, vortexOriginX, vortexOriginY, vortexOriginZ, vortexDirX, vortexDirY, vortexDirZ;
    float dragStrength;
    float viscosityStrength;
} SkillForceMix;

// Adds one ForceLayer per component whose strength != 0 (skips the rest —
// keeps ForceField's layer budget, FORCE_FIELD_MAX_LAYERS in
// core/force_field.h, from being spent on inactive components). Call this
// fresh right before each use (not just once at Init) so live sandbox edits
// take effect immediately, same as any other tunable-driven ForceField.
// NOTE: if a phase's own base physics already uses several layers AND the
// user dials up many of the 8 mix components at once, the total can exceed
// FORCE_FIELD_MAX_LAYERS (8) — ForceField_AddLayer silently drops layers
// past that cap rather than crashing, so the least-recently-added mix
// components would stop applying in that (unlikely) all-8-at-once case.
void SkillForceMix_AddLayers(const SkillForceMix *mix, ForceField *ff);

// Fills outEntries[0..28] (29 entries, one per field above) with this mix's
// tunables, all tagged with `phase` and labeled "<labelPrefix><fieldName>"
// (e.g. labelPrefix "cast_force_" -> "cast_force_wind_strength",
// "cast_force_curl_noise_scale", ...). Caller appends these into its own
// combined SkillTunableEntry array and calls RegisterSkillTunables itself —
// this only fills entries, doesn't register. Returns 29.
#define SKILL_FORCE_MIX_TUNABLE_COUNT 29
int SkillForceMix_MakeTunables(SkillForceMix *mix, const char *labelPrefix,
                                const char *phase, SkillTunableEntry *outEntries);

// Legacy preset emitter API now belongs to its dedicated module.
#include "core/emitter/preset_emitter.h"

// 5. Mesh Preset
typedef enum {
    MESH_PRESET_DISC,
    MESH_PRESET_RING,
    MESH_PRESET_CONE,
    MESH_PRESET_TORNADO,
    MESH_PRESET_CYLINDER,
    MESH_PRESET_SPHERE,
    MESH_PRESET_SHOCKWAVE,
    MESH_PRESET_PYRAMID,
    MESH_PRESET_TETRAHEDRON
} MeshPresetType;

void DrawEffectMesh(MeshPresetType type, Vector3 pos, Vector3 scale, Color color);

// 6. Shader Material System
#include "core/material/material_system.h"

void Material_LoadElement(EffectMaterial *outMat, EffectPresetType element);

// 7. Ground Decal
typedef enum {
    // Earth
    DECAL_PRESET_CRACK,            // crack.png
    DECAL_PRESET_EARTH_SHATTER,    // tex_crack_mask.png
    DECAL_PRESET_EARTH_RUNE,       // decals/decal_earth_rune.png

    // Fire
    DECAL_PRESET_BURN,             // scorch_mark.png
    DECAL_PRESET_FIRE_LAVA,        // decals/decal_lava_crack.png

    // Water
    DECAL_PRESET_WATER,            // water_caustics.png
    DECAL_PRESET_WATER_SPLASH,     // decals/decal_splash_ring.png
    DECAL_PRESET_WATER_RIPPLE,     // decals/decal_water_ripple.png
    DECAL_PRESET_ICE,              // decals/decal_frost_ring.png

    // Wood
    DECAL_PRESET_WOOD_ROOT,        // decals/decal_root_mark.png
    DECAL_PRESET_WOOD_MOSS,        // decals/decal_moss_stain.png

    // Metal
    DECAL_PRESET_METAL_SLASH,      // decals/decal_slash_mark.png
    DECAL_PRESET_METAL_CRATER,     // decals/decal_impact_crater.png
    DECAL_PRESET_METAL_RUNE,       // decals/decal_metal_rune.png

    // Taiji
    DECAL_PRESET_TAIJI_RING,       // decals/decal_taiji_ring.png
    DECAL_PRESET_TAIJI_LIGHTNING,  // decals/decal_lightning_char.png
    DECAL_PRESET_TAIJI_WIND,       // decals/decal_wind_groove.png

    // Generic (no element tint baked in — caller sets tint to taste)
    DECAL_PRESET_GENERIC_IMPACT_RING, // generic/impact_ring.png
    DECAL_PRESET_GENERIC_GLOW,        // generic/glow_circle.png
    DECAL_PRESET_GENERIC_SHADOW       // generic/shadow_blob.png
} DecalPresetType;

void SpawnGroundDecal(DecalPresetType type, Vector3 pos, float radius, float duration);
// Full-control variant — exposes all AddEx params. scaleStart/scaleEnd let the decal
// grow or shrink over its lifetime; rotSpeed spins continuously (deg/s); yOffset lifts
// the decal off the ground plane (use ~0.02f to avoid z-fighting).
void SpawnGroundDecalEx(DecalPresetType type, Vector3 pos,
                        float scaleStart, float scaleEnd, float lifetime,
                        float rotSpeed, float yOffset);

// 8. Camera Impulse
typedef struct {
    float magnitude;
    float duration;
    float frequency;
    float falloff;
} CameraImpulse;

void CameraFX_AddImpulse(Vector3 origin, CameraImpulse impulse);

// 9. ForceField Preset
typedef enum {
    FORCE_PRESET_FIRE_UPDRAFT,
    FORCE_PRESET_SNOW_BLIZZARD,
    FORCE_PRESET_WATER_VORTEX,
    FORCE_PRESET_EARTH_RUMBLE,
    FORCE_PRESET_WOOD_GROWTH,
    FORCE_PRESET_METAL_IMPLOSION,
    FORCE_PRESET_TAIJI_ORBIT
} ForceFieldPreset;

#include "core/force_field.h"
ForceField ForceField_CreatePreset(ForceFieldPreset preset);

// 10. Skill Builder
typedef struct {
    Vector3 target;
    float scale;
    bool hasExplosion;
    EffectPresetType explosionEffect;
    bool hasDecal;
    DecalPresetType decalType;
    float decalRadius;
    float decalDuration;
    bool hasDamageVolume;
    float damageRadius;
    float damageDps;
    float damageDuration;
} SkillBuildContext;

void SkillBuilder_Start(SkillBuildContext *ctx, Vector3 target, float scale);
void SkillBuilder_AddExplosion(SkillBuildContext *ctx, EffectPresetType vfx);
void SkillBuilder_AddDecal(SkillBuildContext *ctx, DecalPresetType decal, float radius, float duration);
void SkillBuilder_AddDamageVolume(SkillBuildContext *ctx, float radius, float dps, float duration);
void SkillBuilder_Build(SkillBuildContext *ctx);

// Cast-stage hook for the builder pattern. Has its own trigger point — call
// this at cast time (e.g. inside Cast[Name]Skill), separately from
// SkillBuilder_Build() which fires at impact. Fires SpawnCastEffect
// immediately rather than deferring into ctx, since cast and impact happen
// at different points in the skill's lifecycle.
void SkillBuilder_AddCastEffect(SkillBuildContext *ctx, EffectPresetType preset);

// 11. Chain-targeting helper (Item 28)
// Builds the jump list: from origin, finds nearest target within jumpRadius,
// then nearest-to-that not already hit, up to maxJumps.
// Positions are filled via SkillManager_GetAgentPos; unreachable hops skipped.
// Returns the number of hops found (0 if no provider / no targets).
// Use VFX_ChainLightning() (visual_composer.h) to fire the resulting chain.
int  SkillHelper_ChainTargets(Vector3 origin, float jumpRadius,
                              int maxJumps, Vector3 *outPoints, int maxOut);

// Pool stats (Item 32)
void DamageVolume_GetStats(int *active, int *max);

void InitHelperResources(void);

// Melee basic attack hand/foot trails & impact VFX
struct CharacterAnimState;
bool SkillHelper_PlayRequestedAnimation(int agentId, struct CharacterAnimState *anim);
void SkillHelper_StartMeleeTrails(int agentId, const struct CharacterAnimState *anim,
                                  Vector3 charPos, float yaw, int attackType, float duration);
void SkillHelper_UpdateMeleeTrails(int agentId, float dt, const struct CharacterAnimState *anim,
                                   Vector3 charPos, float yaw);
void SkillHelper_SpawnMeleeImpact(int agentId, Vector3 hitPos);

// Kinematic bone-to-VFX helpers: sample exact world-space bone socket position
// and instantaneous swing plane normal (bladeVec x tipVelocity) from the
// character's live skeletal animation so Slash/Projectile VFX align 1:1.
bool SkillHelper_GetBoneWorldPos(const struct CharacterAnimState *anim,
                                 Vector3 charPos, float yaw, const char *boneName,
                                 Vector3 localOffset, Vector3 *outWorldPos);
bool SkillHelper_GetBoneWorldPosTilted(const struct CharacterAnimState *anim,
                                       Vector3 charPos, float yaw,
                                       float pitchRad, float rollRad, float pivotY,
                                       const char *boneName, Vector3 localOffset,
                                       Vector3 *outWorldPos);
bool SkillHelper_SampleBoneSwingPlane(const struct CharacterAnimState *anim,
                                      Vector3 charPos, float yaw, const char *boneName,
                                      Vector3 localTipOffset, Vector3 *outPivot,
                                      Vector3 *outSlashDir, Vector3 *outPlaneNormal);

// Weapon-linked Unified Slash helper: samples the character's right-hand weapon
// hilt/tip (matching character/weapon_trail.c's 0.10m..0.85m blade span) and
// spawns a VFX_Slash preset locked 1:1 to the blade's reach and swing plane.
int  SkillHelper_SpawnWeaponSlash(const struct CharacterAnimState *anim,
                                  Vector3 charPos, float yaw,
                                  VFX_SlashPreset preset, float arcDeg,
                                  float duration, float scale);

#endif // SKILL_HELPER_H
