#ifndef MAP_MANAGER_H
#define MAP_MANAGER_H

#include "raylib.h"
#include "core/motion/motion_obstacles.h"

/* Active-map-only provider. Re-register during every map Init. */
void MapManager_SetMotionObstacleQuery(MotionObstacleQueryFn query);
int MapManager_CollectMotionObstacles(Vector3 center, float radiusM,
                                     MotionObstacle *out, int capacity);

typedef bool (*MapGroundSurfaceSampleFn)(float x, float z, Vector3 *outPosition, Vector3 *outNormal);

typedef struct {
    const char* name;
    void (*Init)(void);
    void (*Update)(float dt);
    void (*Draw)(void);
    void (*Unload)(void);
    float (*GetGroundHeight)(float x, float z); // optional, NULL = flat (Y=0)
    MapGroundSurfaceSampleFn SampleGroundSurface; // optional exact mesh receiver
    void (*DrawTransparent)(void);              // optional transparent pass (water, glass)
    bool (*GetWaterInfo)(float x, float z, float *outSurfaceY, float *outWaterDepth); // optional shallow water info
    void (*SetWaterInteractor)(Vector3 position, Vector3 velocity, float radius);     // optional dynamic wake/ripples
    void (*AddWaterRipple)(Vector3 position, float radius, float intensity);          // optional expanding shockwave ring
    void (*ResolveCollision)(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY); // optional solid props/rocks
} MapDefinition;

void MapManager_Init(void);
void MapManager_Register(const char* name, void (*init)(void), void (*update)(float), void (*draw)(void), void (*unload)(void));
// Same as MapManager_Register but with optional GetGroundHeight(x,z), surface sampler,
// and transparent overlay pass (drawTransparent).
void MapManager_RegisterEx(const char* name, void (*init)(void), void (*update)(float), void (*draw)(void),
                           void (*unload)(void), float (*getGroundHeight)(float x, float z),
                           MapGroundSurfaceSampleFn sampleGroundSurface,
                           void (*drawTransparent)(void));
void MapManager_RegisterWaterHooks(const char *name,
                                   bool (*getWaterInfo)(float x, float z, float *outSurfaceY, float *outWaterDepth),
                                   void (*setWaterInteractor)(Vector3, Vector3, float),
                                   void (*addWaterRipple)(Vector3, float, float));
void MapManager_RegisterCollisionHooks(const char *name,
                                       void (*resolveCollision)(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY));
void MapManager_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY);
void MapManager_Update(float dt);
void MapManager_DrawActive(void);
void MapManager_DrawTransparent(void);
void MapManager_Unload(void);

// Absolute world-space ground Y at (x,z) on the currently active map. 0.0f
// (this project's flat-ground convention) if the active map has no
// GetGroundHeight hook registered.
float MapManager_GetGroundHeightAt(float x, float z);
/* True means exact mesh receiver, false may still return heightfield fallback. */
bool MapManager_SampleGroundSurfaceAt(float x, float z, Vector3 *outPosition, Vector3 *outNormal);
/* Callback compatible with MotionTerrainHeightFn; undisplaced height. */
bool MapManager_SampleBaseHeight(float x,float z,void *userData,float *outHeight);
/* Valid heightfield (including flat maps), optional dynamic displacement and normal. */
bool MapManager_SampleHeightfieldAt(float x,float z,float normalStepM,bool displaced,Vector3 *outPosition,Vector3 *outNormal);
/* Static ground receiver for vegetation placement/cache generation.
 * Prefer the exact mesh (one query, normalized normal if requested); otherwise
 * use the registered heightfield, or the flat-map convention if neither exists.
 * A missing/invalid mesh-only receiver returns false. Outputs are optional and
 * remain untouched on failure. No dynamic ground displacement is applied.
 * normalStepM is used only by the heightfield fallback. Water, biome, playable
 * bounds and species/slope filtering are the caller's responsibility. */
bool MapManager_SampleVegetationSurfaceAt(float x, float z, float normalStepM,
                                         Vector3 *outPosition, Vector3 *outNormal);
/* Rebuild static wind terrain after terrain editing; not per-frame deformation. */
void MapManager_RebuildWindTerrain(void);

// Dynamic ground displacement hook (e.g. seismic wave heaving through the terrain).
// When registered, MapManager_GetGroundHeightAt adds this displacement to the map's base height.
typedef float (*MapGroundDisplacementFn)(float x, float z);
// The legacy setter uses slot 0. Earth cracks and seismic waves share slot 1.
void MapManager_SetGroundDisplacementHook(MapGroundDisplacementFn fn);
void MapManager_RegisterGroundDisplacementHook(int slotId, MapGroundDisplacementFn fn);
// True if any displacement callback is registered, including non-wave effects.
bool MapManager_HasGroundDisplacement(void);

// Primary active ground wave parameters hook (for GPU vertex shader displacement).
// When active, writes origin/direction to outOriginDir (xy: source.xz, zw: fwdNorm.xz),
// wave parameters to outWaveParams (x: frontDist, y: totalDist, z: amplitude, w: width),
// and profile parameters to outWaveProfile (x: wavelength, y: packetLength, z: rippleCount, w: 1.0 if active).
typedef bool (*MapGroundWaveParamsFn)(Vector4 *outOriginDir, Vector4 *outWaveParams, Vector4 *outWaveProfile);
void MapManager_SetGroundWaveParamsHook(MapGroundWaveParamsFn fn);
bool MapManager_GetGroundWaveParams(Vector4 *outOriginDir, Vector4 *outWaveParams, Vector4 *outWaveProfile);

// Queries the active map for shallow water at (x, z).
// Returns true if (x, z) is in a water body, writing the water surface Y to outSurfaceY
// and the physical water depth (surfaceY - bedY) to outWaterDepth.
bool MapManager_GetWaterInfoAt(float x, float z, float *outSurfaceY, float *outWaterDepth);

// Passes an interactor (e.g. player) to the active map's water system to generate dynamic wakes and ripples.
void MapManager_SetWaterInteractor(Vector3 position, Vector3 velocity, float radius);

// Adds an expanding circular ripple impulse (e.g. footstep, landing, jump splash) to the active map.
void MapManager_AddWaterRipple(Vector3 position, float radius, float intensity);

// Schedules a physical Mexican-hat wavelet impulse into the active map's water surfaces.
void MapManager_AddWaterImpulse(Vector3 position, float radius, float ringRadius,
                                float velocity, float height, float foam, float delaySec);

// Schedules a 5-pulse Worthington impact sequence (cavity, rim ring, rebound, outer crest, trough).
void MapManager_AddWaterImpact(Vector3 position, float radius, float power);

// Schedules a progressive swept cutting trench + delayed rebound along a straight or curved 3D slash path.
void MapManager_AddWaterSlashWake(Vector3 startPos, Vector3 forward, float length,
                                  float turnRad, float duration, float power);

// Schedules a 3-point V-wake impulse (central depression + paired lateral crests) for wading/gliding.
void MapManager_AddWaterWake(Vector3 position, Vector3 velocity, float power);

// Registers a transient soft contact shadow spot on map water surfaces (e.g. hovering water dragon).
void MapManager_SetWaterShadowSpot(int slot, Vector3 worldPos, float radius, float opacity);

int MapManager_GetCount(void);
const char* MapManager_GetName(int index);
int MapManager_GetActiveIndex(void);
// Valid activation resets direct solar intensity to legacy 1 before map Init;
void MapManager_SetActiveIndex(int index);
// Optional engine-level hook invoked right before switching active maps (tears down motion/VFX state).
typedef void (*MapBeforeSwitchFn)(void);
void MapManager_SetBeforeSwitchCallback(MapBeforeSwitchFn fn);

typedef struct {
    Vector3 spawnPoint;
    Vector3 arenaCenter;
    float arenaRadius;
    bool hasPlayableRect;
    float minX, maxX, minZ, maxZ;
} MapSpatialMetadata;

void MapManager_SetActiveMetadata(const MapSpatialMetadata *meta);

// Returns the recommended player spawn point on the currently active map (Y snapped to ground).
Vector3 MapManager_GetActiveSpawnPoint(void);

// Returns the recommended arena center and radius for the currently active map.
void MapManager_GetActiveBounds(Vector3 *outCenter, float *outRadius);

// Dual-scale single-DEM mode: MOBA (1.0x compact arena) vs OPEN_WORLD (4.0x macro valleys)
typedef enum {
    MAP_SCALE_MOBA = 0,
    MAP_SCALE_OPEN_WORLD
} MapScaleMode;

void         MapManager_SetScaleMode(MapScaleMode mode);
MapScaleMode MapManager_GetScaleMode(void);
float        MapManager_GetWorldScaleXZ(void);
float        MapManager_GetWorldScaleY(void);
bool         MapManager_GetActivePlayableRect(float *minX, float *maxX, float *minZ, float *maxZ);

typedef enum {
    MAP_DEV_LAYER_TERRAIN   = 1u << 0,
    MAP_DEV_LAYER_ROCKS     = 1u << 1,
    MAP_DEV_LAYER_DEBRIS    = 1u << 2,
    MAP_DEV_LAYER_GRASS     = 1u << 3,
    MAP_DEV_LAYER_FLOWERS   = 1u << 4,
    MAP_DEV_LAYER_REEDS     = 1u << 5,
    MAP_DEV_LAYER_SHRUBS    = 1u << 6,
    MAP_DEV_LAYER_TREES     = 1u << 7,
    MAP_DEV_LAYER_BUILDINGS = 1u << 8,
    MAP_DEV_LAYER_ROADS     = 1u << 9,
    MAP_DEV_LAYER_WATER     = 1u << 10,
    MAP_DEV_LAYER_SKY       = 1u << 11,
    MAP_DEV_LAYER_CLOUDS    = 1u << 12,
    MAP_DEV_LAYER_FOG       = 1u << 13,
    MAP_DEV_LAYER_SHADOWS   = 1u << 14,
} MapDevLandscapeLayer;

/* Transient Open World render overrides. A set bit hides the layer. */
unsigned int MapManager_GetDevLandscapeLayers(void);
unsigned int MapManager_GetDevHiddenLayers(void);
/* Apply at the frame boundary. Zero restores the active map's layers. */
void MapManager_SetDevHiddenLayers(unsigned int mask);
/* Map activation publishes the layers it supports. */
void MapManager_SetDevLandscapeLayers(unsigned int mask);

/* Open World development preview. Bounds use meters and density is a fraction
 * of the authored grass roots, in [0, 1]. Tier indices are short, medium, tall. */
#define MAP_GRASS_EDIT_TIER_COUNT 3
typedef struct MapGrassEditTier { float minHeight, maxHeight, minWidth, maxWidth; } MapGrassEditTier;
typedef struct MapGrassEditSettings {
    MapGrassEditTier tiers[MAP_GRASS_EDIT_TIER_COUNT];
    float density;
} MapGrassEditSettings;

unsigned int MapManager_GetGrassEditTierMask(void);
bool MapManager_GetGrassEditLimits(int tier, MapGrassEditTier *out);
bool MapManager_GetGrassEditSettings(MapGrassEditSettings *current, MapGrassEditSettings *defaults);
/* Apply outside render passes. Failure leaves the currently displayed meadow intact. */
bool MapManager_ApplyGrassEditSettings(const MapGrassEditSettings *settings);

struct MapFloraSystem;
struct MapFoliageGrid;
void MapManager_SetGrassEditSource(struct MapFloraSystem *flora, struct MapFoliageGrid *grid);

/* Time of day in [0, 1], where zero is midnight. Reset returns to map/story lighting. */
bool MapManager_GetDevTime(float *outTime);
bool MapManager_SetDevTime(float normalizedTime);
void MapManager_ResetDevTime(void);
/* A map registers these during activation. A NULL time asks it to end preview. */
void MapManager_SetDevTimeSource(bool (*getTime)(float *), void (*previewTime)(const float *));
/* Use the active Environment time-of-day presets on shared worlds. */
void MapManager_UseEnvironmentDevTime(void);

// --- Virtual Trigger Zones (MODULES_ROADMAP.md Module 2) ---
// Map = pure data: a map declares WHERE its nature zones are; the gameplay
// modifier rules (Thủy -50% cooldown in a river, etc.) live in the consumer
// (game/entities), never here.
typedef enum { NAT_NONE = 0, NAT_RIVER, NAT_FOREST, NAT_DESERT_ZONE } NatureZoneType;

typedef struct {
    NatureZoneType type;
    Vector3 center;   // on the floor, y = 0
    float   radius;   // XZ-plane distance check, same convention as
                      // Entity_GetNearbyTargets / ring-out
} MapZone;

#define MAX_MAP_ZONES 16

// Called from a map's Init to declare its zones (copied into the manager).
// Zones are cleared automatically on map switch, so a map with no zones
// simply never calls this. count > MAX_MAP_ZONES is clamped.
void MapManager_SetZones(const MapZone *zones, int count);

// Zones of the currently active map.
int            Map_GetZoneCount(void);
const MapZone *Map_GetZone(int index);          // NULL if index out of range
NatureZoneType Map_QueryZoneAt(Vector3 pos);    // NAT_NONE outside every zone

// Debug visualization: one ground ring per zone, color-coded by type
// (river cyan-blue, forest green, desert ochre). Call inside BeginMode3D.
void MapManager_DebugDrawZones(void);

#endif // MAP_MANAGER_H
