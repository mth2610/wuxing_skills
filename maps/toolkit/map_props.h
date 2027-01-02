#ifndef MAP_PROPS_H
#define MAP_PROPS_H

#include "raylib.h"
#include "map_ecology.h"
#include "core/motion/motion_obstacles.h"
#include "post_process/post_fx.h"
#include <stdbool.h>
#include <stdint.h>
#include <math.h>

// Returns capture time for deterministic fixtures and wall time during play.
double MapProp_GetRenderTime(void);

// Before upload only. Compacts owned, static triangle streams in place.
// False leaves all streams untouched, including on allocation/index overflow.
bool MapProp_IndexStaticMesh(Mesh *mesh);

// Shared math helper for smooth monotonic transitions (LOD, habitat masks).
// Preserve the legacy step for equal/reversed/nearly equal edges and the
// ordinary float path for normal scene distances. A finite pair of edges
// can still overflow a float subtraction; use double only in that case.
static inline float MapMath_SmoothStep01(float edge0, float edge1, float x)
{
    const float span = edge1 - edge0;
    if (!(span > 1e-5f))
        return (x >= edge0) ? 1.0f : 0.0f;
    float t;
    if (isfinite(span)) {
        t = (x - edge0) / span;
    } else if (isfinite(edge0) && isfinite(edge1)) {
        t = (float)(((double)x - (double)edge0) /
                    ((double)edge1 - (double)edge0));
    } else {
        // Keep the existing behavior for non-finite endpoints.
        t = (x - edge0) / span;
    }
    t = (t > 0.0f) ? ((t < 1.0f) ? t : 1.0f) : 0.0f;
    return t * t * (3.0f - 2.0f * t);
}

// Snaps a camera/actor target onto a regular world grid for stable dynamic shadow projections.
// Uses the sanitized step consistently for both divide and multiply (prevents origin collapse
// or NaN focus when gridSize <= 0 or non-finite).
static inline Vector3 MapProp_SnapShadowFocus(Vector3 target, float gridSize)
{
    const float step = (gridSize > 1e-5f && isfinite(gridSize)) ? gridSize : 0.5f;
    const float inv = 1.0f / step;
    const float sx = isfinite(target.x) ? (floorf(target.x * inv + 0.5f) * step) : 0.0f;
    const float sz = isfinite(target.z) ? (floorf(target.z * inv + 0.5f) * step) : 0.0f;
    return (Vector3){isfinite(sx)?sx:(isfinite(target.x)?target.x:0.0f), 0.0f,
                     isfinite(sz)?sz:(isfinite(target.z)?target.z:0.0f)};
}

// Subtractive GPU profiling skip mask (WUXING_MAP_SKIP or WUXING_SONGQUAO_SKIP)
typedef enum
{
    MAP_SKIP_GROUND = 1u << 0,
    MAP_SKIP_ROCKS = 1u << 1,
    MAP_SKIP_DEBRIS = 1u << 2,
    MAP_SKIP_FLORA = 1u << 3,
    MAP_SKIP_SKY = 1u << 4,
    MAP_SKIP_CLOUDSEA = 1u << 5,
    MAP_SKIP_WATER = 1u << 6,
    MAP_SKIP_MIST = 1u << 7,
    MAP_SKIP_SHADOWCASTERS = 1u << 8,
    MAP_SKIP_FLUFF = 1u << 9,
    MAP_SKIP_CLOUDSHADOW = 1u << 10,
    MAP_SKIP_FOGVOLUMES = 1u << 11,
    MAP_SKIP_GODRAYS = 1u << 12,
    MAP_SKIP_GRADE = 1u << 13,
    MAP_SKIP_CLIFF = 1u << 14,
    MAP_SKIP_MEADOW = 1u << 15,
    MAP_SKIP_TREES = 1u << 16,
    MAP_SKIP_VEGETATION_DEPTH = 1u << 17,
} MapSkipMaskFlag;

unsigned int MapProp_GetSkipMask(void);

// --- Ground plane -------------------------------------------------------

typedef struct
{
    Vector4 rect;
    float cornerRadius, mistWidth, cloudLift, cloudBankWidth;
    float groundInset; // plateau-to-rectangle setback; shifts the mist inward
} MapIslandBoundary;
float MapProp_IslandBoundaryDistance(const MapIslandBoundary *boundary, Vector2 worldXZ);

typedef struct
{
    bool built;
    int nx, nz;               // bins along local X / Z
    float minX, minZ;         // local-space origin of the grid
    float invCellX, invCellZ; // 1 / bin size
    int triCount;
    int *cellStart;                // nx*nz + 1 CSR offsets
    int *cellItems;                // triangle indices, binned
    const float *verts;            // borrowed from Mesh.vertices
    const unsigned short *indices; // borrowed from Mesh.indices, may be NULL
    const float *normals;          // borrowed from Mesh.normals, may be NULL
    // Direct O(1) heightfield lookup (used by tiled heightfields or large Open-World DEMs)
    unsigned short *hfHeights;
    int hfW, hfH;
    float hfWidth, hfDepth, hfTotalHeight;
    bool hfPacked16;
} MapGroundLookup;

#define MAP_GROUND_CHUNK_GRID 8
#define MAP_GROUND_MAX_CHUNKS (MAP_GROUND_CHUNK_GRID * MAP_GROUND_CHUNK_GRID)

typedef struct
{
    Mesh mesh;
    Vector3 center;
    float radius;
    Vector3 halfExtents;
} MapGroundChunk;

typedef struct
{
    Model model;
    Vector3 drawOffset;
    MapGroundLookup lookup;
    bool ready;
    const MapEcology *ecology;
    Vector2 tiling;
    Texture2D reliefTexture;
    Texture2D debrisTexture;
    Texture2D rockTexture;
    Texture2D rockNormalTexture;
    MapIslandBoundary boundary;
    MapGroundChunk chunks[MAP_GROUND_MAX_CHUNKS];
    int chunkCount;
} MapGroundSurface;

void MapProp_SetGroundIslandBoundary(MapGroundSurface *ground, const MapIslandBoundary *boundary);
MapGroundSurface MapProp_CreateGround(float width, float depth, float tileSize, const char *splatMapPath, const char *grassTexPath, const char *pathTexPath);
MapGroundSurface MapProp_CreateGroundHeightmap(const char *heightmapPath, float width, float depth,
                                               float cliffDepth, float tileSize,
                                               const char *splatMapPath,
                                               const char *grassTexPath,
                                               const char *pathTexPath);
MapGroundSurface MapProp_CreateGroundHeightfield16(const char *heightmapPath, float width, float depth,
                                                   float totalHeight, float cliffDepth, float tileSize,
                                                   const char *splatMapPath, const char *grassTexPath,
                                                   const char *pathTexPath);
MapGroundSurface MapProp_CreateGroundHeightfieldTiled(const char *heightmapPath, float width, float depth,
                                                      float totalHeight, float cliffDepth, float tileSize,
                                                      const char *splatMapPath, const char *grassTexPath,
                                                      const char *pathTexPath);
MapGroundSurface MapProp_CreateGroundHeightmapEx(const char *heightmapPath, float width, float depth,
                                                 float totalHeight, float cliffDepth, float tileSize,
                                                 const char *splatMapPath,
                                                 const char *grassTexPath,
                                                 const char *pathTexPath);
void MapProp_DrawGround(const MapGroundSurface *ground, Vector3 worldCenter);
void MapProp_PrepareGroundShader(MapGroundSurface *ground);
void MapProp_DrawGroundShadowCaster(MapGroundSurface *ground, Vector3 worldCenter,
                                    Shader depthShader);
void MapProp_SetGroundTint(MapGroundSurface *ground, Color tint);
void MapProp_SetGroundEcology(MapGroundSurface *ground, const MapEcology *ecology);
void MapProp_SetGroundSurfaceMaps(MapGroundSurface *ground,
                                  const char *grassMaterialPath,
                                  const char *soilMaterialPath);
void MapProp_SetGroundReliefMap(MapGroundSurface *ground, const char *reliefPath);
void MapProp_SetGroundDebrisMap(MapGroundSurface *ground, const char *debrisMapPath);
void MapProp_SetGroundRockMaps(MapGroundSurface *ground, const char *diffusePath, const char *normalPath);
void MapProp_SetGroundHabitat(MapGroundSurface *ground,
                              const Vector4 *pathSegments, int segmentCount,
                              Vector4 lakeParams);

typedef struct
{
    float aridFactor;          // 0.0 = lush wood meadow (default), 1.0 = arid earth/stone park
    float strataStrength;      // 0.0..1.0 GPU Gems 3 Ch. 1 3D warped strata & bedrock shelf relief
    Vector3 grusColor;         // Arkosic granite sand / grus albedo
    Vector3 hardpanColor;      // Sun-baked ochre hardpan / cracked clay albedo
    Vector3 lichenColor;       // Dry crustose desert lichen / mineral crust albedo
    float volcanicFactor;      // 0.0 = non-volcanic, 1.0 = volcanic basalt / ash / magma fissure biome
    float magmaGlowStrength;   // 0.0..2.0 sub-surface ember fissure & lava bank incandescence
    Vector3 ashColor;          // Charcoal vesicular basalt ash / tephra albedo
    Vector3 scoriaColor;       // Oxidized iron-red volcanic scoria albedo
    Vector3 sulfurColor;       // Fumarolic yellow-ochre sulfur mineral crust albedo
    float alpineFactor;        // 0.0 = non-alpine, 1.0 = snow peak / permafrost / glacial rime biome
    float snowSparkleStrength; // 0.0..2.0 micro-crystalline snow sun-glint intensity
    Vector3 snowColor;         // Fresh high-albedo wind-packed snowpack color
    Vector3 permafrostColor;   // Dark blue-grey frost-shattered slate & permafrost soil albedo
    Vector3 glacialIceColor;   // Translucent turquoise-cyan shore rime & glazed ice crust tint
    float metallicFactor;      // 0.0 = non-metallic, 1.0 = metalliferous island quarry / gold-silver vein biome
    float oreVeinStrength;     // 0.0..2.0 hydrothermal gold/silver vein & placer glint intensity
    Vector3 goldVeinColor;     // Native gold / electrum metallic F0 reflectance
    Vector3 silverVeinColor;   // Native silver / argentite metallic F0 reflectance
    Vector3 ironSlateColor;    // Dark metalliferous iron-slate & magnetitic host rock albedo
} MapGroundBiomeProfile;

void MapProp_SetGroundBiomeProfile(const MapGroundBiomeProfile *profile);
void MapProp_SetRockAridMode(float aridMode);
void MapProp_SetRockVolcanicMode(float volcanicMode);
void MapProp_SetRockAlpineMode(float alpineMode);
void MapProp_SetRockMetallicMode(float metallicMode);
void MapProp_SetCliffAridMode(float aridMode);
void MapProp_SetCliffVolcanicMode(float volcanicMode);
void MapProp_SetCliffAlpineMode(float alpineMode);
void MapProp_SetCliffMetallicMode(float metallicMode);
void MapProp_SetCliffSeaLevel(float seaLevelY);
void MapProp_UnloadGround(MapGroundSurface *ground);
float MapProp_SampleGroundHeight(const MapGroundSurface *ground, Vector3 worldCenter, float x, float z);
bool MapProp_SampleGroundSurface(const MapGroundSurface *ground, Vector3 worldCenter,
                                 float x, float z, Vector3 *outPosition, Vector3 *outNormal);

// --- Flat strip (stone path, road, bridge deck, ...) --------------------

typedef struct
{
    Model model;
    Vector2 tiling;
    bool useSurfaceMaps;
    bool ready;
} MapStripSurface;

MapStripSurface MapProp_CreateStrip(float length, float width, float tileSize,
                                    const char *diffusePath, const char *normalPath, const char *roughnessPath);
void MapProp_DrawStrip(const MapStripSurface *strip, Vector3 worldCenter, float yOffset);
void MapProp_DrawStripEx(const MapStripSurface *strip, Vector3 worldCenter, float yOffset,
                         float rotationDeg, Vector3 scale);
void MapProp_UnloadStrip(MapStripSurface *strip);

// --- Rock props (one mesh/texture set, many placements) -----------------

typedef struct
{
    Model model;
    bool ready;
    Vector3 boundsCenter;
    float boundsRadius;
    float localRadiusXZ;
    float localMinY;
    float localMaxY;
} MapRockSet;

typedef struct
{
    Vector3 position;
    float radiusScale;
    float heightScale;
    float rotationDeg;
} MapRockPlacement;

MapRockSet MapProp_CreateRocks(const char *diffusePath, const char *normalPath, const char *roughnessPath);
MapRockSet MapProp_CreateMountainCrags(const char *diffusePath, const char *normalPath, const char *roughnessPath);
MapRockSet MapProp_CreateRiverStones(const char *diffusePath, const char *normalPath, const char *roughnessPath);
void MapProp_DrawRocks(const MapRockSet *rocks, const MapRockPlacement *placements, int count, bool drawShadow);
void MapProp_DrawRockShadowCasters(MapRockSet *rocks,
                                   const MapRockPlacement *placements, int count,
                                   Shader depthShader);
void MapProp_UnloadRocks(MapRockSet *rocks);

// --- Unified Rock & Crag System -----------------------------------------

typedef enum
{
    MAP_ROCK_BOULDER = 0,
    MAP_ROCK_CRAG,
    MAP_ROCK_RIVER_STONE,
    MAP_ROCK_GRANITE,
    MAP_ROCK_BASALT,
    MAP_ROCK_SANDSTONE,
    MAP_ROCK_LIMESTONE,
    MAP_ROCK_OBSIDIAN,
    MAP_ROCK_SLATE,
    MAP_ROCK_SCREE,
    MAP_ROCK_ARCHETYPE_COUNT
} MapRockArchetype;

typedef struct
{
    Vector3 position;
    float radiusScale;
    float heightScale;
    float rotationDeg;
    MapRockArchetype archetype;
} MapRockItem;

#define MAP_ROCK_VARIANTS_PER_ARCHETYPE 4

typedef struct
{
    MapRockSet models[MAP_ROCK_ARCHETYPE_COUNT];
    MapRockSet variants[MAP_ROCK_ARCHETYPE_COUNT][MAP_ROCK_VARIANTS_PER_ARCHETYPE - 1];
    MapRockSet farModels[MAP_ROCK_ARCHETYPE_COUNT][MAP_ROCK_VARIANTS_PER_ARCHETYPE];
    MapRockSet boulders;
    MapRockSet crags;
    MapRockSet riverStones;
    char fallbackDiffuse[256];
    char fallbackNormal[256];
    char fallbackRoughness[256];
    bool hasNormalRoughness;
    MapRockItem *items;
    int count;
    int capacity;
    bool ready;
    struct MapRockPose *poses; // optional placement rotations and fitted bounds, owned by system
} MapRockSystem;

MapRockSystem MapProp_CreateRockSystem(const char *diffusePath, const char *normalPath, const char *roughnessPath, int capacity);
bool MapProp_AddRockItem(MapRockSystem *sys, Vector3 pos, float rScale, float hScale, float rotDeg, MapRockArchetype archetype);
// The terrain callback returns metres or NAN outside its domain (authored Y fallback).
bool MapProp_AddGroundedRock(MapRockSystem *sys, Vector3 pos, float radius, float height,
                             float rotationDeg, MapRockArchetype type,
                             float (*sampleGroundY)(float, float, void *), void *ctx);
// Count includes the fixed anchor. Filter every centre with its own radius.
int MapProp_AddGroundedRockCluster(MapRockSystem *sys, MapRockItem anchor, int count,
                                   float clusterRadius, unsigned int seed,
                                   float (*sampleGroundY)(float, float, void *),
                                   bool (*allowSite)(float, float, float, void *), void *ctx);
int MapProp_AddRockCluster(MapRockSystem *sys, Vector3 center, MapRockArchetype archetype,
                           int count, float clusterRadius, float baseScale, unsigned int seed);
void MapProp_DrawRockSystem(const MapRockSystem *sys, bool drawShadows);
void MapProp_DrawRockSystemShadowCasters(MapRockSystem *sys, Shader depthShader);
void MapProp_ResolveRockSystemCollision(const MapRockSystem *sys, Vector3 *pos,
                                        float agentRadius, float stepHeight,
                                        float *inOutGroundY);
void MapProp_UnloadRockSystem(MapRockSystem *sys);
/* Approximate ellipsoids from runtime placements and model extents, nearest
 * overlapping candidates first. Skips scree and unloaded/invalid models.
 * Include skin/corridor padding in radiusM when collecting. No allocations. */
int MapProp_CollectRockMotionObstacles(const MapRockSystem *sys, Vector3 center,
                                      float radiusM, MotionObstacle *out, int capacity);
void MapProp_PopulateRockItems(MapRockSystem *sys, const MapGroundSurface *ground,
                               Vector3 groundCenter, const MapRockItem *items, int itemCount);
void MapProp_AddCragPlacements(MapRockSystem *sys, const MapGroundSurface *ground,
                               Vector3 groundCenter, const Vector2 *points, int count,
                               float baseScale);
float MapProp_EvaluateRockSuppression(float x, float z, const MapRockItem *items, int itemCount);

int MapProp_GenerateMountainRing(MapRockPlacement *outPlacements, int maxCount,
                                 float mapWidth, float mapDepth,
                                 float minRadiusScale, float maxRadiusScale,
                                 float minHeightScale, float maxHeightScale,
                                 unsigned int seed);

// --- Sea of clouds ------------------------------------------------------

typedef struct
{
    Model model;
    bool ready;
    Vector2 tiling;
    Vector2 size;
    MapIslandBoundary boundary;
    Model mistModel;
    bool mistReady;
    Texture2D mistTexture;
} MapCloudSea;

typedef struct
{
    const Vector3 *points;
    int count;
} MapBoundaryContour;
typedef struct
{
    float innerWidth, outerWidth, heightOffset, outerDrop, opacity;
} MapBoundaryMistStyle;

int MapProp_ExtractBoundaryLoop(const MapGroundSurface *ground, float height, Vector3 *outPoints, int maxPoints);
bool MapProp_SetCloudSeaBoundaryContours(MapCloudSea *cloud,
                                         const MapBoundaryContour *contours, int count, const MapBoundaryMistStyle *style);
bool MapProp_SetCloudSeaGroundBoundary(MapCloudSea *cloud,
                                       const MapGroundSurface *ground, float contourHeight, const MapBoundaryMistStyle *style);
MapCloudSea MapProp_CreateCloudSea(float width, float depth, float tileSize);
void MapProp_SetCloudSeaIslandBoundary(MapCloudSea *cloud, const MapIslandBoundary *boundary);
void MapProp_DrawCloudSea(const MapCloudSea *cloud, Vector3 worldCenter, float yOffset);
void MapProp_DrawIslandMist(const MapCloudSea *cloud, Vector3 worldCenter);
void MapProp_UnloadCloudSea(MapCloudSea *cloud);
// Call after hot reload or backend uniform-state reset.
void MapProp_InvalidateCloudSeaShaderCache(void);

#define MAX_CLIFF_CHUNKS 48

typedef struct
{
    Model model;
    Vector3 center;
    float radius;
    bool ready;
} MapCliffChunk;

typedef struct
{
    MapCliffChunk chunks[MAX_CLIFF_CHUNKS];
    int chunkCount;
    Material material;
    Shader shader;
    bool ready;
} MapCliffSkirt;

MapCliffSkirt MapProp_CreateCliffSkirt(const MapGroundSurface *ground, Vector3 mapCenter, float sliceHeight, float bottomY);
// Writes zero inside the sea-level cliff contour and maxDistance outside.
// Returns false for an unusable contour. The caller must then replace the grid.
bool MapProp_RasterizeCliffShore(const MapCliffSkirt *cliff, float *grid, int res,
                                 float minX, float minZ, float cell, float seaY, float maxDistance);
void MapProp_DrawCliffSkirt(const MapCliffSkirt *cliff, Camera3D cam);
void MapProp_UnloadCliffSkirt(MapCliffSkirt *cliff);

typedef struct
{
    Model model;
    Shader shader;
    int sunLoc, skyLoc, hazeLoc, colorLoc;
    bool ready;
    int nightLoc, moonLoc;
    // Map-local overrides for story skies with an elevated nighttime key.
    // Both default to zero, preserving the environment's day/night cycle.
    float nightFloor, moonOcclusion;
    int cumulusLoc;
    float cumulus; // 0 keeps the original deck, 1 selects sculpted clouds.
    int hasSkyLutLoc, skyLutTexLoc;
    int hasVolCloudLoc, volCloudTexLoc, skyScrInvLoc;
    int hasBakedSkyLoc, bakedSkyTexLoc;
    Texture2D bakedTex;
    bool bakedValid;
    float bakedKey[15];
} MapSkyDome;
MapSkyDome MapProp_CreateSkyDome(void);
void MapProp_PrepareSkyDome(MapSkyDome *sky);
void MapProp_DrawSkyDome(const MapSkyDome *sky);
void MapProp_UnloadSkyDome(MapSkyDome *sky);

// --- Reusable natural surfaces -----------------------------------------

typedef struct
{
    Vector3 position;
    float radius;
    float height;
    float rotationDeg;
    float phase;
    unsigned char tier; // Optional MapGrassTier (0 = auto/legacy, 1 = short, 2 = medium, 3 = tall)
} MapMeadowPlacement;

typedef enum
{
    MAP_MEADOW_GROWTH_AUTO = 0,
    MAP_MEADOW_GROWTH_GRASS,
    MAP_MEADOW_GROWTH_REED,
    MAP_MEADOW_GROWTH_PAMPAS,
    MAP_MEADOW_GROWTH_XERIC_TUSSOCK,
    MAP_MEADOW_GROWTH_ALPINE_MAT,
    MAP_MEADOW_GROWTH_METALLIC_SEDGE
} MapMeadowGrowthForm;

typedef enum
{
    MAP_GRASS_STATE_LUSH = 0,
    MAP_GRASS_STATE_WITHERED = 1,
    MAP_GRASS_STATE_DRY = 2,
    MAP_GRASS_STATE_SCORCHED = 3
} MapGrassState;

typedef enum
{
    MAP_GRASS_TIER_AUTO = 0,   // Legacy flat envelope (or height-classified when useGrassTiers is enabled)
    MAP_GRASS_TIER_SHORT = 1,  // Low ground turf / creeping cushion rosette
    MAP_GRASS_TIER_MEDIUM = 2, // Classic upright-arching pastoral meadow grass
    MAP_GRASS_TIER_TALL = 3    // Tall sweeping wild / riparian tussock grass with seedheads
} MapGrassTier;

typedef struct
{
    float dryness;
    float scorch;
    float emberIntensity;
    float patchVariation;
} MapGrassCondition;

// Canonical grass blade dimension guardrails (1 unit = 1 metre).
// Enforced inside MapProp_CreateMeadow so blades are never subpixel-thin or stubby-short
// while always preserving a slender, graceful silhouette with rich per-clump height variation.
#define MAP_GRASS_BLADE_MIN_HEIGHT_DEFAULT  0.22f
#define MAP_GRASS_BLADE_MAX_HEIGHT_DEFAULT  0.68f
#define MAP_GRASS_BLADE_MIN_WIDTH_DEFAULT   0.0125f
#define MAP_GRASS_BLADE_MAX_WIDTH_DEFAULT   0.0195f

#define MAP_GRASS_BLADE_HEIGHT_HARD_MIN     0.20f
#define MAP_GRASS_BLADE_HEIGHT_HARD_MAX     0.78f
#define MAP_GRASS_BLADE_WIDTH_HARD_MIN      0.012f
#define MAP_GRASS_BLADE_WIDTH_HARD_MAX      0.021f

// 3-tier grass dimension defaults and guardrails (1 unit = 1 metre).
// Short turf: low creeping lawn rosette with broader groundcover blades.
#define MAP_GRASS_SHORT_MIN_HEIGHT_DEFAULT   0.08f
#define MAP_GRASS_SHORT_MAX_HEIGHT_DEFAULT   0.24f
#define MAP_GRASS_SHORT_MIN_WIDTH_DEFAULT    0.0095f
#define MAP_GRASS_SHORT_MAX_WIDTH_DEFAULT    0.0165f
#define MAP_GRASS_SHORT_HEIGHT_HARD_MIN      0.07f
#define MAP_GRASS_SHORT_HEIGHT_HARD_MAX      0.30f
#define MAP_GRASS_SHORT_WIDTH_HARD_MIN       0.0095f
#define MAP_GRASS_SHORT_WIDTH_HARD_MAX       0.0200f

// Medium meadow: classic slender upright-arching pastoral grass.
#define MAP_GRASS_MEDIUM_MIN_HEIGHT_DEFAULT  0.23f
#define MAP_GRASS_MEDIUM_MAX_HEIGHT_DEFAULT  0.58f
#define MAP_GRASS_MEDIUM_MIN_WIDTH_DEFAULT   0.0115f
#define MAP_GRASS_MEDIUM_MAX_WIDTH_DEFAULT   0.0200f
#define MAP_GRASS_MEDIUM_HEIGHT_HARD_MIN     0.20f
#define MAP_GRASS_MEDIUM_HEIGHT_HARD_MAX     0.62f
#define MAP_GRASS_MEDIUM_WIDTH_HARD_MIN      0.0110f
#define MAP_GRASS_MEDIUM_WIDTH_HARD_MAX      0.0220f

// Tall wild / riparian tussock: sweeping fountain arches with golden seedheads.
#define MAP_GRASS_TALL_MIN_HEIGHT_DEFAULT    0.51f
#define MAP_GRASS_TALL_MAX_HEIGHT_DEFAULT    1.10f
#define MAP_GRASS_TALL_MIN_WIDTH_DEFAULT     0.0135f
#define MAP_GRASS_TALL_MAX_WIDTH_DEFAULT     0.0250f
#define MAP_GRASS_TALL_HEIGHT_HARD_MIN       0.44f
#define MAP_GRASS_TALL_HEIGHT_HARD_MAX       1.18f
#define MAP_GRASS_TALL_WIDTH_HARD_MIN        0.0130f
#define MAP_GRASS_TALL_WIDTH_HARD_MAX        0.0280f

#define MAP_REED_BLADE_MIN_HEIGHT_DEFAULT   0.38f
#define MAP_REED_BLADE_MAX_HEIGHT_DEFAULT   1.42f
#define MAP_REED_BLADE_MIN_WIDTH_DEFAULT    0.011f
#define MAP_REED_BLADE_MAX_WIDTH_DEFAULT    0.024f

#define MAP_PAMPAS_BLADE_MIN_HEIGHT_DEFAULT 0.42f
#define MAP_PAMPAS_BLADE_MAX_HEIGHT_DEFAULT 1.38f
#define MAP_PAMPAS_BLADE_MIN_WIDTH_DEFAULT  0.010f
#define MAP_PAMPAS_BLADE_MAX_WIDTH_DEFAULT  0.022f

typedef struct
{
    float minBladeHeight;       // Minimum blade height in metres (0 = tier default)
    float maxBladeHeight;       // Maximum blade height in metres (0 = tier default)
    float minBladeWidth;        // Minimum blade base width in metres (0 = tier default)
    float maxBladeWidth;        // Maximum blade base width in metres (0 = tier default)
    float clumpHeightVariation; // Intra-clump height variation strength (0 = tier default)
    float collarScale;          // Root rosette collar radius multiplier (0 = tier default)
    float leanScale;            // Outward splay / cantilever multiplier (0 = tier default)
    float droopScale;           // Tip weeping droop multiplier (0 = tier default)
    float flowBiasScale;        // Wind-comb vs radial splay multiplier (0 = tier default)
    float seedheadChance;       // 0 = tier default, <0 = disabled, (0..1] = blade-0 seedhead probability
    Color rootTint;             // Optional tier root color (a == 0 uses style.rootColor)
    Color tipTint;              // Optional tier tip color (a == 0 uses style.tipColor)
} MapGrassTierSpec;

typedef MapGrassTier (*MapGrassTierFn)(float x, float z, float moisture, float edgeFactor, void *userData);

static inline MapGrassTierSpec MapProp_DefaultGrassTierSpec(MapGrassTier tier)
{
    if (tier == MAP_GRASS_TIER_SHORT)
    {
        return (MapGrassTierSpec){
            .minBladeHeight = MAP_GRASS_SHORT_MIN_HEIGHT_DEFAULT,
            .maxBladeHeight = MAP_GRASS_SHORT_MAX_HEIGHT_DEFAULT,
            .minBladeWidth = MAP_GRASS_SHORT_MIN_WIDTH_DEFAULT,
            .maxBladeWidth = MAP_GRASS_SHORT_MAX_WIDTH_DEFAULT,
            .clumpHeightVariation = 0.78f,
            .collarScale = 1.28f,
            .leanScale = 1.38f,
            .droopScale = 0.62f,
            .flowBiasScale = 0.52f,
            .seedheadChance = -1.0f,
        };
    }
    if (tier == MAP_GRASS_TIER_TALL)
    {
        return (MapGrassTierSpec){
            .minBladeHeight = MAP_GRASS_TALL_MIN_HEIGHT_DEFAULT,
            .maxBladeHeight = MAP_GRASS_TALL_MAX_HEIGHT_DEFAULT,
            .minBladeWidth = MAP_GRASS_TALL_MIN_WIDTH_DEFAULT,
            .maxBladeWidth = MAP_GRASS_TALL_MAX_WIDTH_DEFAULT,
            .clumpHeightVariation = 1.12f,
            .collarScale = 0.74f,
            .leanScale = 1.24f,
            .droopScale = 1.38f,
            .flowBiasScale = 1.22f,
            .seedheadChance = 0.18f,
        };
    }
    return (MapGrassTierSpec){
        .minBladeHeight = MAP_GRASS_MEDIUM_MIN_HEIGHT_DEFAULT,
        .maxBladeHeight = MAP_GRASS_MEDIUM_MAX_HEIGHT_DEFAULT,
        .minBladeWidth = MAP_GRASS_MEDIUM_MIN_WIDTH_DEFAULT,
        .maxBladeWidth = MAP_GRASS_MEDIUM_MAX_WIDTH_DEFAULT,
        .clumpHeightVariation = 1.02f,
        .collarScale = 1.00f,
        .leanScale = 1.00f,
        .droopScale = 1.00f,
        .flowBiasScale = 1.00f,
        .seedheadChance = 0.06f,
    };
}

typedef struct
{
    Color rootColor;
    Color tipColor;
    int bladesPerClump;
    int bladeSegments;
    float bladeWidthScale;
    float chunkSize;
    float lodDistance;
    float midLodDistance;
    float drawDistance;
    float shadowDistance;
    const char *texturePath;
    float alphaCutoff;
    bool hasPlumes;
    float botanicalVariation;
    MapMeadowGrowthForm growthForm;
    MapGrassState grassState;
    float dryness;
    float scorch;
    const unsigned int *placementSeeds; // Optional stable IDs indexed by the input array, borrowed during creation.
    bool useReedPalette; // Blend authored rootColor/tipColor into reed blades. Zero keeps the wild reed palette.
    float minBladeHeight; // Minimum physical blade height in metres (0 = growthForm default)
    float maxBladeHeight; // Maximum physical blade height in metres (0 = growthForm default)
    float minBladeWidth;  // Minimum physical blade base width in metres (0 = growthForm default)
    float maxBladeWidth;  // Maximum physical blade base width in metres (0 = growthForm default)
    float clumpHeightVariation; // Per-clump tall-vs-short height variation strength (0 = default 1.0)
    float fullCurveDistance; // Grass only. Metres at 720p/45 degrees for full tessellation (0 disables).
    bool packedAtlas; // Canonical only: quantized 4-texel atlas instead of 5 (20% less fetch bandwidth). Env WUXING_MEADOW_ATLAS=packed|0 overrides.
    bool noFocalLod; // Parametric only: select blade detail from true camera distance (no orbit focal offset in LOD bands; draw range keeps it). Env WUXING_MEADOW_FOCAL_LOD=0|1 overrides.
    bool useGrassTiers; // Enable 3-tier grass bounds/morphology (Short/Medium/Tall) for placements with tier or auto-classified by height.
    MapGrassTierSpec grassTiers[3]; // [0]=SHORT, [1]=MEDIUM, [2]=TALL (zero fields fall back to tier defaults).
} MapMeadowStyle;

typedef struct
{
    Model nearModel;
    Model midModel;
    Model farModel;
    Model shadowModel;
    Model realShadowModel;
    Vector3 center;
    float radius;
    int lodLevel;
    bool farLod;
    bool midReady;
    bool shadowReady;
    bool realShadowReady;
    bool visibleThisFrame;
    bool ready;
    BoundingBox shadowBounds;
    bool shadowBoundsReady;
} MapMeadowChunk;

typedef struct
{
    MapMeadowChunk *chunks;
    int chunkCount;
    float lodDistance;
    float midLodDistance;
    float drawDistance;
    float shadowDistance;
    bool noFocalLod;
    bool textured;
    float alphaCutoff;
    bool ready;
    void *parametric;
} MapMeadowSurface;

typedef struct
{
    Vector2 minBounds;
    Vector2 maxBounds;
    float spacing;
    float jitter;
    float minRadius;
    float maxRadius;
    float minHeight;
    float maxHeight;
    float yOffset;
    unsigned int seed;
    Vector2 focalPoints[4];
    int focalCount;
    float focalCoreRadius;
    float focalOuterRadius;
    float focalOuterFloor;
    // Optional terrain query. False rejects the candidate before budget selection.
    bool (*sampleGround)(float x, float z, Vector3 *point);
} MapMeadowDistribution;

// Accumulate accepted root coverage in blue of a packed, initially B=0 field.
// bounds = world minimum XZ and extent XZ in metres. Other channels are preserved.
void MapProp_BakeMeadowCoverage(Color *pixels, int width, int height, Vector4 bounds,
                                const MapMeadowPlacement *grass, int count);

typedef float (*MapFoliageDensityFn)(float x, float z, void *userData);

int MapProp_GenerateMeadowPlacements(MapMeadowPlacement *outPlacements, int maxCount,
                                     const MapGroundSurface *ground, Vector3 groundCenter,
                                     MapMeadowDistribution distribution,
                                     MapFoliageDensityFn densityFn, void *userData);

MapMeadowSurface MapProp_CreateMeadow(const MapMeadowPlacement *placements, int count,
                                      MapMeadowStyle style);
float MapProp_GetMacroFlowAngle(float x, float z);
void MapProp_BeginNatureInteraction(Vector3 focus, float dt);
void MapProp_AddNatureInteractor(Vector3 position, float radius, float strength);
void MapProp_AddNatureWindVorticles(float time);
void MapProp_EndNatureInteraction(void);
void MapProp_ClearNatureInteraction(void);
void MapProp_SetGrassState(MapGrassState state, float emberIntensity);
void MapProp_SetGrassCondition(MapGrassCondition condition);
MapGrassCondition MapProp_GetGrassCondition(void);
void MapProp_ClearGrassBurnZones(void);
void MapProp_AddGrassBurnZone(Vector3 position, float radius, float scorchStrength);

// Surface state zones: restore declarations required by the newer nature module.
// Verify these numeric values against the original engine/recipe enum before use.
typedef enum
{
    MAP_SURFACE_SCORCH = 0,
    MAP_SURFACE_FROST = 1,
    MAP_SURFACE_WET = 2
} MapSurfaceStateKind;

void MapProp_AddSurfaceStateZone(Vector3 position, float radius,
                                 MapSurfaceStateKind kind, float strength,
                                 float durationSec);
void MapProp_UpdateSurfaceStateZones(float dt);


typedef struct
{
    int meadowChunksTested;
    int meadowChunksVisible;
    int meadowFrustumCulled;
    int meadowDistanceCulled;
    int meadowNearDraws;
    int meadowMidDraws;
    int meadowFarDraws;
    int meadowShadowDraws;
    int meadowShadowDistanceCulled;
    int flowerFieldsTested;
    int flowerFieldsFrustumCulled;
    int flowerFieldsDistanceCulled;
    int flowerDraws;
    int flowerNearDraws;
    int flowerFarDraws;
    int flowerShadowDraws;
    int flowerShadowDistanceCulled;
} MapNatureRenderStats;

// Test world-space bounds during a camera draw. Invalid frusta fail open.
bool MapProp_IsBoxVisible(BoundingBox bounds);
bool MapProp_IsBoxInLight(BoundingBox bounds, Matrix lightVP);
void MapProp_ResetNatureRenderStats(void);
MapNatureRenderStats MapProp_GetNatureRenderStats(void);
// True if any MapWaterSurface overlay passed frustum culling and rendered this frame.
// Used by the SSR pass to avoid full-screen mirror raymarching when no water or G-Buffer exists.
bool MapProp_HadVisibleWaterThisFrame(void);
// Copies world-space bounding boxes of visible water overlays rendered this frame (up to maxBoxes).
int MapProp_GetVisibleWaterBoxes(BoundingBox *outBoxes, int maxBoxes);
void MapProp_PrepareMeadow(MapMeadowSurface *meadow, Vector3 worldOffset);
void MapProp_DrawMeadow(MapMeadowSurface *meadow, Vector3 worldOffset, float time,
                        Vector2 windDirection, float windStrength);
void MapProp_DrawMeadowShadowCasters(MapMeadowSurface *meadow, Vector3 worldOffset,
                                     float time, Vector2 windDirection, float windStrength);
void MapProp_UnloadMeadow(MapMeadowSurface *meadow);

// Danh mục 13 loài hoa dại Tiên Hiệp – Kiếm Hiệp (0..12)
typedef enum
{
    MAP_FLOWER_SPECIES_MIXED = -1,     // Bách Hoa Cốc (Pha trộn tự nhiên theo quần thể)
    MAP_FLOWER_SPECIES_TUYET_LIEN = 0, // Bạch Cúc / Thiên Sơn Tuyết Liên
    MAP_FLOWER_SPECIES_KIM_CUC = 1,    // Hoàng Anh / Kim Cúc Cổ Phong
    MAP_FLOWER_SPECIES_BI_NGAN = 2,    // Chu Sa Hồng / Bỉ Ngạn Hoa
    MAP_FLOWER_SPECIES_U_LAN = 3,      // Lam Điệp / U Lan Linh Thảo
    MAP_FLOWER_SPECIES_DAO_THAO = 4,   // Đào Hoa / Vân Mộng Đào Thảo
    MAP_FLOWER_SPECIES_LINH_DANG = 5,  // Tử Mẫu / Tử Linh Đang
    MAP_FLOWER_SPECIES_HUAN_Y = 6,     // Huân Y Thảo / Tử Vân Anh
    MAP_FLOWER_SPECIES_NGOC_LAN = 7,   // Ngọc Lan / Linh Thảo
    MAP_FLOWER_SPECIES_CO_LAU = 8,     // Bạch Miên Cỏ Lau / Pampas Plume
    MAP_FLOWER_SPECIES_SA_LIEN = 9,    // Kim Sa Liên / Hoa Xương Rồng Sa Mạc
    MAP_FLOWER_SPECIES_HOANG_THU = 10, // Hoàng Thứ Hoa / Hoa Gai Vàng Khô Hạn
    MAP_FLOWER_SPECIES_HOA_LIEN = 11,  // Hỏa Liên Thảo / Hoa Lửa Dung Nham
    MAP_FLOWER_SPECIES_KIM_NGAN = 12   // Kim Ngân Linh Thảo / Hoa Tinh Thể Bạc
} MapFlowerSpeciesVariant;

typedef struct
{
    Vector3 position;
    float height;
    float bloomRadius;
    float rotationDeg;
    float phase;
    Color petalColor;
    unsigned char petalCount;
    unsigned char bloomVariant;
    float petalLengthScale;
} MapFlowerPlacement;

typedef struct
{
    Model model;
    Model farModel;
    Model shadowModel;
    bool textured;
    bool farReady;
    bool farLod;
    bool shadowReady;
    float alphaCutoff;
    Vector3 boundsCenter;
    float boundsRadius;
    float drawDistance;
    float lodDistance;
    float shadowDistance;
    bool ready;
    Texture2D instanceTexture;
    int instanceCount;
    int instanceOffset;
    bool ownsInstanceTexture;
    bool parametric;
    BoundingBox shadowBounds;
    bool shadowBoundsReady;
} MapFlowerField;

MapFlowerField MapProp_CreateFlowerField(const MapFlowerPlacement *placements, int count,
                                         Color stemColor, Color centerColor,
                                         const char *petalTexturePath, float alphaCutoff,
                                         int atlasColumns, int atlasRows);
void MapProp_SetFlowerFieldDrawDistance(MapFlowerField *field, float drawDistance);
void MapProp_SetFlowerFieldLod(MapFlowerField *field, float lodDistance, float shadowDistance);
void MapProp_DrawFlowerField(MapFlowerField *field, Vector3 worldOffset, float time,
                             Vector2 windDirection, float windStrength);
void MapProp_DrawFlowerFieldBatch(MapFlowerField *fields, int fieldCount, Vector3 worldOffset,
                                  float time, Vector2 windDirection, float windStrength);
void MapProp_DrawFlowerFieldShadowCaster(MapFlowerField *field, Vector3 worldOffset,
                                         float time, Vector2 windDirection, float windStrength);
void MapProp_DrawFlowerFieldShadowCasterBatch(MapFlowerField *fields, int fieldCount,
                                              Vector3 worldOffset, float time,
                                              Vector2 windDirection, float windStrength);
void MapProp_UnloadFlowerField(MapFlowerField *field);

// --- 3D Cỏ Lau (Pampas Plume / Silvergrass) Flora System -------------------
typedef struct
{
    Vector3 position;
    float height;
    float scale;
    float rotationDeg;
    float phase;
    Color tint;
} MapCoLauPlacement;

typedef struct
{
    Texture2D instanceTexture;
    int instanceCount;
    Vector3 boundsCenter;
    float boundsRadius;
    float drawDistance;
    float lodDistance;
    float shadowDistance;
    bool ready;
} MapCoLauField;

MapCoLauField MapProp_CreateCoLauField(const MapCoLauPlacement *placements, int count);
void MapProp_DrawCoLauField(MapCoLauField *field, Vector3 worldOffset, float time,
                            Vector2 windDirection, float windStrength);
void MapProp_DrawCoLauFieldBatch(MapCoLauField *fields, int fieldCount, Vector3 worldOffset,
                                 float time, Vector2 windDirection, float windStrength);
void MapProp_DrawCoLauFieldShadowCaster(MapCoLauField *field, Vector3 worldOffset,
                                        float time, Vector2 windDirection, float windStrength);
void MapProp_DrawCoLauFieldShadowCasterBatch(MapCoLauField *fields, int fieldCount,
                                             Vector3 worldOffset, float time,
                                             Vector2 windDirection, float windStrength);
void MapProp_UnloadCoLauField(MapCoLauField *field);

// Chế độ chọn loài hoa hiển thị trên toàn cánh đồng (-1 = Hỗn hợp tự nhiên, 0..12 = Loài hoa)
void MapProp_SetFlowerSpeciesOverride(int speciesVariant);
int MapProp_GetFlowerSpeciesOverride(void);

// --- Biome Small Shrubs & Xerophytic Scrub System (map_props_shrubs.inl) -

typedef enum
{
    MAP_SHRUB_XERIC_THORN = 0,   // Bụi gai sa mạc / Hoàng Thứ (Arid thorn acacia scrub)
    MAP_SHRUB_DESERT_SAGE,       // Bụi ngải đắng / Sa Thảo (Silver-grey desert sagebrush)
    MAP_SHRUB_ARID_AGAVE,        // Bụi dứa dại / Lưỡi Hổ (Succulent sword-rosette agave)
    MAP_SHRUB_GNARLED_DEADWOOD,  // Bụi gỗ khô vặn xoắn (Wind-blasted desert/volcanic deadwood)
    MAP_SHRUB_LUSH_AZALEA,       // Bụi đỗ quyên / Trà rừng (Lush valley flowering shrub)
    MAP_SHRUB_ALPINE_JUNIPER,    // Bụi tùng tuyết lùn (Prostrate frost-rimmed alpine juniper)
    MAP_SHRUB_PRICKLY_PEAR,      // Xương rồng tai thỏ (Opuntia littoralis branching cladodes + blooms & fruit)
    MAP_SHRUB_MEADOW_HAWTHORN,   // Táo gai thảo nguyên (Crataegus monogyna white-blossom thorn bush)
    MAP_SHRUB_MEADOW_LILAC,      // Tử đinh hương dại (Syringa vulgaris violet flower panicles)
    MAP_SHRUB_MEADOW_DOG_ROSE,   // Hoa hồng tầm xuân (Rosa canina arching canes + pink wild roses)
    MAP_SHRUB_MEADOW_ELDERBERRY, // Cơm cháy thảo nguyên (Sambucus nigra creamy flat umbel corymbs)
    MAP_SHRUB_MEADOW_ROWAN,      // Thanh lương trà bụi (Sorbus aucuparia feathery leaves + vermilion berries)
    MAP_SHRUB_ARCHETYPE_COUNT
} MapShrubArchetype;

typedef struct
{
    Vector3 position;
    float scaleXZ;
    float scaleY;
    float rotationDeg;
    float phase;
    float dryness; // 0.0 = lush, 1.0 = parched arid
    float scorch;  // 0.0 = normal, 1.0 = charred volcanic/ember
    float frost;   // 0.0 = normal, 1.0 = snow/rime crusted
    Color foliageTint;
    Color accentTint; // Blossom buds / thorns / succulent tip tint
    MapShrubArchetype archetype;
} MapShrubPlacement;

typedef struct
{
    Vector2 minBounds;
    Vector2 maxBounds;
    int maxCount;
    float minSpacing;
    unsigned int seed;
    float aridWeight;
    float volcanicWeight;
    float alpineWeight;
    float metallicWeight;
    const MapRockItem *rocks;
    int rockCount;
    float (*sampleWaterClearance)(float x, float z, void *ctx);
    float (*customDensityFn)(float x, float z, void *ctx);
    void *ctx;
    bool useStratifiedGrid;
    Vector2 focalPoints[4];
    int focalCount;
    float focalCoreRadius;
} MapShrubDistributionConfig;

typedef struct
{
    Model lod0Models[MAP_SHRUB_ARCHETYPE_COUNT];
    Model lod1Models[MAP_SHRUB_ARCHETYPE_COUNT];
    bool modelLoaded[MAP_SHRUB_ARCHETYPE_COUNT];
    Texture2D instanceTextures[MAP_SHRUB_ARCHETYPE_COUNT][2]; // [arch][0=LOD0, 1=LOD1]
    int totalCounts[MAP_SHRUB_ARCHETYPE_COUNT];
    int visibleCounts[MAP_SHRUB_ARCHETYPE_COUNT][2];
    void *internalState; // CPU culling/compaction state
    float drawDistance;
    float lodDistance;
    bool ready;
} MapShrubSystem;

int MapFlora_GenerateShrubPlacements(
    MapShrubPlacement *outPlacements,
    const MapGroundSurface *ground,
    Vector3 groundCenter,
    MapShrubDistributionConfig config);

// Optional init-time scope. Placement coordinates and scales must stay immutable.
bool MapFlora_BeginShrubInfluenceIndex(const MapShrubPlacement *shrubs, int count);
void MapFlora_EndShrubInfluenceIndex(void);
float MapFlora_EvaluateShrubUnderstorey(
    float x, float z,
    const MapShrubPlacement *shrubs,
    int shrubCount);

MapShrubSystem MapProp_CreateShrubSystem(
    const MapShrubPlacement *placements, int count,
    const MapGroundSurface *ground, Vector3 worldCenter,
    float drawDistance);
void MapProp_PrepareShrubSystem(MapShrubSystem *sys, Vector3 worldOffset);
void MapProp_DrawShrubSystem(const MapShrubSystem *sys, Vector3 worldOffset,
                             float time, Vector2 windDirection, float windStrength);
void MapProp_DrawShrubShadowCasters(const MapShrubSystem *sys, Vector3 worldOffset,
                                    float time, Vector2 windDirection, float windStrength);
void MapProp_UnloadShrubSystem(MapShrubSystem *sys);

// --- Unified Flora System (Meadows, Reeds, Wildflower Colonies, Shrubs) -

typedef struct
{
    Vector3 center;
    Vector2 radius;
    int flowerCount;
    int primarySpecies;
    unsigned char species[4];
    Color primaryColor;
    Color accentColor;
    Color discalCenterColor;
} MapFloraFlowerCluster;

// Four weighted species slots. Repeated entries favour a local dominant.
typedef struct
{
    unsigned int seed; // Zero disables spontaneous flowers, leaving authored beds intact.
    unsigned char species[4];
    bool (*exclude)(float x, float z, void *ctx);
    void *ctx;
} MapWildflowerMix;

typedef struct
{
    Color grassRootColor;
    Color grassTipColor;
    int bladesPerClump;
    int bladeSegments;
    float bladeWidthScale;
    float lodDistance;
    float midLodDistance;
    float drawDistance;
    float shadowDistance;
    MapGrassState grassState;
    float dryness;
    float scorch;

    Color reedRootColor;
    Color reedTipColor;
    bool hasReedPlumes;
    float botanicalVariation;

    const MapMeadowPlacement *pampasPlacements;
    int pampasCount;
    Color pampasRootColor;
    Color pampasTipColor;
    bool enableCoLauPlumes;
    bool coLauOnReeds; // When true (or by default when reeds present), spawns Cỏ Lau plumes along riparian stream/river margins (ven suối)
    float coLauPlumeDensity;
    Color coLauPlumeTint;

    MapMeadowGrowthForm grassGrowthForm;
    const MapShrubPlacement *shrubPlacements;
    int shrubCount;
    float shrubDrawDistance;
    const unsigned int *grassPlacementSeeds; // Optional stable IDs, borrowed during creation.
    MapEcology *groundEcology; // Optional baked terrain to receive the final root mask at creation.
    MapWildflowerMix wildflowers;
    float minBladeHeight;       // Minimum physical grass blade height in metres (0 = default)
    float maxBladeHeight;       // Maximum physical grass blade height in metres (0 = default)
    float minBladeWidth;        // Minimum physical grass blade base width in metres (0 = default)
    float maxBladeWidth;        // Maximum physical grass blade base width in metres (0 = default)
    float clumpHeightVariation; // Per-clump tall-vs-short variation strength (0 = default 1.0)
    float fullCurveDistance; // Grass only. Metres at 720p/45 degrees for full tessellation (0 disables).
    bool packedAtlas; // Forwarded to the valley meadow style (see MapMeadowStyle.packedAtlas).
    bool noFocalLod; // Forwarded to the valley meadow style (see MapMeadowStyle.noFocalLod).
    bool useGrassTiers; // Forwarded to the valley meadow style (enables Short/Medium/Tall grass tiers).
    MapGrassTierSpec grassTiers[3]; // [0]=SHORT, [1]=MEDIUM, [2]=TALL (zero fields fall back to tier defaults).
    bool editableGrass; // Retain the authored meadow placements for the Open World dev panel.
} MapFloraStyle;

struct MapFloraGrassEdit;
typedef struct MapFloraSystem
{
    MapMeadowSurface valleyMeadow;
    MapMeadowSurface reedMeadow;
    MapMeadowSurface pampasMeadow;
    int valleyGrassCount;
    int reedCount;
    int pampasCount;

    MapCoLauField coLauField;
    int coLauCount;

    MapFlowerField *flowerFields;
    int flowerClusterCount;

    MapShrubSystem shrubs;
    int shrubCount;

    float time;
    Vector2 windDirection;
    float windStrength;
    bool ready;
    struct MapFloraGrassEdit *grassEdit;
} MapFloraSystem;

Color MapProp_GetFlowerSpeciesColor(int variant, bool accent);

typedef struct
{
    Vector2 minBounds;
    Vector2 maxBounds;
    float spacing;
    unsigned int seed;
    MapFoliageDensityFn densityFn;
    void *densityUserData;
    const MapEcology *ecology;
    const MapFloraFlowerCluster *flowerClusters;
    int flowerClusterCount;
    float (*edgeTaperFn)(float x, float z, void *userData);
    void *edgeTaperUserData;
    Vector2 focalPoints[4];
    int focalCount;
    float focalCoreRadius;
    float focalOuterRadius;
    float focalOuterFloor;
    MapFoliageDensityFn heightScaleFn;  // Optional after authored flower and terrain taper
    void *heightScaleUserData;
    bool (*sampleGround)(float x, float z, Vector3 *point); // Alternative to a heightfield
    MapFoliageDensityFn moistureFn; // Optional short turf, uses densityUserData
    MapGrassTierFn grassTierFn; // Optional ecological 3-tier classifier (Short / Medium / Tall)
    void *grassTierUserData;
    bool useGrassTiers; // Select an ecological tier when grassTierFn is absent.
} MapFloraMeadowConfig;

float MapFlora_MeadowPatch(float x, float z);
float MapFlora_MeadowCover(float x, float z, float fertility);
float MapFlora_EdgeNoise(float x, float z);
float MapFlora_SoftEdgeFactor(float distMeters, float featherMeters, float warpAmp, float x, float z);

int MapFlora_GenerateMeadowPlacements(
    MapMeadowPlacement *outPlacements,
    int maxCount,
    const MapGroundSurface *ground,
    Vector3 groundCenter,
    MapFloraMeadowConfig config);

// Compacts generated cluster ranges against the placement exclusion rule.
int MapFlora_ExcludeFlowerPlacements(MapFlowerPlacement *placements, MapFloraFlowerCluster *clusters,
                                     int clusterCount, bool (*isExcluded)(float, float, void *), void *ctx);
void MapFlora_GenerateFlowerPlacements(
    MapFlowerPlacement *outPlacements,
    int totalFlowerCount,
    const MapFloraFlowerCluster *clusters,
    int clusterCount,
    float (*sampleHeight)(float x, float z, void *ctx),
    bool (*isExcluded)(float x, float z, void *ctx),
    void *ctx,
    unsigned int seed);

void MapFlora_GenerateOpenWorldFlowerClusters(
    MapFloraFlowerCluster *outClusters,
    int clusterCount,
    int flowersPerCluster,
    Vector2 primaryCenter,
    Vector2 secondaryCenter,
    float nearRadiusMin,
    float nearRadiusMax,
    float farRadiusMax,
    const int *speciesList,
    int speciesCount,
    Color discalCenterColor,
    float (*sampleHeight)(float x, float z, void *ctx),
    bool (*isExcluded)(float x, float z, void *ctx),
    void *ctx,
    unsigned int seed);

// Optional scoped index for init-time flower influence queries. Cluster centers,
// radii, pointer and count must remain unchanged until End. Single-threaded.
// False means the original linear evaluation remains available.
bool MapFlora_BeginFlowerInfluenceIndex(const MapFloraFlowerCluster *clusters,
                                       int count, Vector4 rect);
void MapFlora_EndFlowerInfluenceIndex(void);

float MapFlora_EvaluateFlowerUnderstorey(
    float x, float z,
    const MapFloraFlowerCluster *clusters,
    int clusterCount);

float MapFlora_EvaluateFlowerSuppression(
    float x, float z,
    const MapFloraFlowerCluster *clusters,
    int clusterCount);

struct MapDemIsland;

typedef struct
{
    Vector2 span;
    float minWaterClearance;
    float maxWaterClearance;
    unsigned char minWetSplatAlpha;
    float maxWetClearance;
    float minSlopeNormalY;
    float minGroundY;
    float minClusterDistance;
    float minRadius;
    float maxRadius;
    float minHeight;
    float maxHeight;
    unsigned int seed;
    const struct MapDemIsland *dem;
    float (*sampleWaterHeight)(float x, float z, void *ctx);
    Color (*sampleSplat)(float x, float z, void *ctx);
    void *ctx;
    float bankProbe; // Positive selects dry ground within this distance of water.
    Vector2 bankCenter;
} MapFloraReedConfig;

int MapFlora_GenerateReedPlacements(
    MapMeadowPlacement *outPlacements, int maxCount,
    const MapGroundSurface *ground, Vector3 groundCenter,
    MapFloraReedConfig config);

typedef struct
{
    Vector2 span;
    float clearingRadius;
    float minSlopeNormalY;
    float minGroundY;
    float minWaterClearance;
    unsigned char maxRockSplatGreen;
    float driftThreshold;
    float minRadius;
    float maxRadius;
    float baseHeight;
    const MapFloraFlowerCluster *flowerClusters;
    int flowerClusterCount;
    unsigned int seed;
    const struct MapDemIsland *dem;
    float (*sampleWaterHeight)(float x, float z, void *ctx);
    Color (*sampleSplat)(float x, float z, void *ctx);
    void *ctx;
} MapFloraPampasConfig;

int MapFlora_GeneratePampasPlacements(
    MapMeadowPlacement *outPlacements, int maxCount,
    const MapGroundSurface *ground, Vector3 groundCenter,
    MapFloraPampasConfig config);

// Terrain-specific constraints and species for an elevation-map landscape.
// Placement buffers live only through initialization.
typedef struct
{
    const struct MapDemIsland *dem;
    const MapGroundSurface *ground;
    Vector2 focus, waterCenter;
    float scaleXZ, margin;
    unsigned int seed;
    float minGroundY, minNormalY, flowerMinY, flowerMinNormalY;
    float shoreHabitatRadius; // Restrict grass to rocky slopes and stream banks.
    float fertility;
    MapFoliageDensityFn shelterFn; // Negative values exclude a site.
    void *shelterCtx;
    MapShrubDistributionConfig shrubs;
    MapFloraReedConfig reeds;
    MapFloraStyle style;
} MapIslandFloraConfig;

MapFloraSystem MapFlora_CreateIsland(MapIslandFloraConfig config);

MapFloraSystem MapProp_CreateFloraSystem(
    const MapMeadowPlacement *grassPlacements, int grassCount,
    const MapMeadowPlacement *reedPlacements, int reedCount,
    const MapFlowerPlacement *flowerPlacements, const MapFloraFlowerCluster *clusters, int clusterCount,
    MapFloraStyle style);

void MapProp_UpdateFloraSystem(MapFloraSystem *flora, Vector3 cameraTarget, float dt);
void MapProp_DrawFloraSystem(MapFloraSystem *flora);
// Profile the surface meadow draws independently of flowers, shrubs, and shadow casters.
void MapProp_DrawFloraSystemWithSkipMask(MapFloraSystem *flora, unsigned int skipMask);
// Try the opaque valley meadow before terrain for draw-order profiling.
void MapProp_DrawFloraShadowCasters(MapFloraSystem *flora);
unsigned int MapProp_GetFloraDevLayers(const MapFloraSystem *flora);
void MapProp_UnloadFloraSystem(MapFloraSystem *flora);

struct MapGrassEditTier;
struct MapGrassEditSettings;
unsigned int MapProp_GetMeadowEditTierMask(const MapMeadowStyle *style);
bool MapProp_GetMeadowEditLimits(const MapMeadowStyle *style, int tier, struct MapGrassEditTier *out);
void MapProp_GetMeadowEditDefaults(const MapMeadowStyle *style, struct MapGrassEditSettings *out);
bool MapProp_ResolveMeadowEdit(MapMeadowStyle *style, const struct MapGrassEditSettings *requested,
                              struct MapGrassEditSettings *resolved);
const MapMeadowStyle *MapProp_GetFloraGrassEditStyle(const MapFloraSystem *flora);
void MapProp_GetFloraGrassEditSettings(const MapFloraSystem *flora, struct MapGrassEditSettings *out);
bool MapProp_ApplyFloraGrassEdit(MapFloraSystem *flora, const struct MapGrassEditSettings *settings);

// --- Debris System ------------------------------------------------------

typedef enum
{
    MAP_DEBRIS_LEAF = 0,
    MAP_DEBRIS_PEBBLE,
    MAP_DEBRIS_TWIG,
    MAP_DEBRIS_MOSS,
    MAP_DEBRIS_TYPE_COUNT
} MapDebrisType;

typedef struct
{
    Vector3 position;
    float rotationDeg;
    float scale;
    Color color;
    unsigned char type;
} MapDebrisPlacement;

typedef enum {
    MAP_DEBRIS_WOODLAND, MAP_DEBRIS_RIVER, MAP_DEBRIS_ARID,
    MAP_DEBRIS_VOLCANIC, MAP_DEBRIS_ALPINE, MAP_DEBRIS_MINERAL
} MapDebrisStyle;

typedef struct {
    const MapGroundSurface *ground;
    Vector3 worldCenter;
    const struct MapDemIsland *dem;
    bool (*sampleSurface)(float x, float z, Vector3 *position, Vector3 *normal);
    float scaleXZ;  // Baked anchor coordinates only. Piece dimensions stay in metres.
    float drawDistance;
    MapDebrisStyle style;
    bool scatterChips;
} MapDebrisConfig;

typedef struct
{
    Model models[MAP_DEBRIS_TYPE_COUNT];
    bool modelLoaded[MAP_DEBRIS_TYPE_COUNT];
    Texture2D instanceTextures[MAP_DEBRIS_TYPE_COUNT];
    int instanceCounts[MAP_DEBRIS_TYPE_COUNT];
    MapDebrisPlacement *placements;
    int placementCount;
    float drawDistance;
    bool ready;
    MapDebrisStyle style;
    Vector2 *normalXZ;
    float *instanceData[MAP_DEBRIS_TYPE_COUNT];
    bool interactive;
    Mesh contactQuad;
} MapDebrisSystem;

MapDebrisSystem MapProp_CreateDebrisSystemEx(const MapDebrisPlacement *placements, int count,
                                           MapDebrisConfig config);
// Call after assigning the system to its final address. One interactive bed per map.
void MapProp_EnableDebrisInteraction(MapDebrisSystem *debris);
MapDebrisSystem MapProp_CreateDebrisSystem(
    const MapDebrisPlacement *placements, int count,
    const MapGroundSurface *ground, Vector3 worldCenter, float drawDistance);
void MapProp_DrawDebrisSystem(const MapDebrisSystem *debris, Vector3 cameraPosition);
void MapProp_DrawDebrisShadowCasters(const MapDebrisSystem *debris);
void MapProp_UnloadDebrisSystem(MapDebrisSystem *debris);

// --- Water System -------------------------------------------------------

typedef enum
{
    WATER_ECO_ALPINE_STREAM = 0,
    WATER_ECO_FOREST_SWAMP,
    WATER_ECO_TROPICAL_SHALLOW,
    WATER_ECO_STAGNANT_POND,
    WATER_ECO_CUSTOM
} MapWaterEcosystem;

typedef enum
{
    WATER_SHAPE_RADIAL = 0,
    WATER_SHAPE_RECT,
    WATER_SHAPE_STRIP,
    WATER_SHAPE_TERRAIN
} MapWaterShape;

typedef struct
{
    MapWaterShape shape;
    MapWaterEcosystem ecosystem;
    Vector3 center;
    float radiusX;
    float radiusZ;
    float bankWidth;
    float waveHeight;
    float waveScale;
    float waveSpeed;
    float bankGroundY;
    float detailScale;
    float detailStrength;
    int segments;
    int rings;
    unsigned int seed;
    Color deepColor;
    Color shallowColor;
    Color foamColor;
    Color bankInnerColor;
    Color bankOuterColor;
    float maxDepth;
    Vector3 absorption;
    Vector3 scatterColor;
    float scatterCoeff;
    Vector2 flowVelocity;
    float causticsStrength;
    float causticsScale;
    float foamThreshold;
    float refractionStrength;
    // Unified surface parameters (append-only; zero selects inland defaults, no size-based isOcean heuristic)
    float oceanMode;          // 0 = directional inland waves, 1 = Gerstner swells + ocean capillary ripples
    float surfStrength;       // 0 = inland meniscus/riffle foam, 1 = coastal surf rollers & reef caustics
    float shoreFieldIsSdf;    // 0 = flowFieldTex holds SWE velocity, 1 = coastal shore SDF (RG=dir, B=dist)
    float horizonFade;        // 0 = no patch-edge horizon fog, 1 = fade expansive sea edge to horizon
    float minAlpha;           // minimum opacity (0.0 transparent inland, ~0.28 deep ocean)
    float opacityScale;       // Beer-Lambert depth -> alpha multiplier (0 = preset/default)
    float reflectScale;       // Fresnel reflection multiplier (0 = preset/default)
    float uniformDepth;       // >0 overrides edge-distance depth (e.g. flat flooded rice paddies)
    float bankReflect;        // 0..1 shoreline foliage reflection band (0.0 sea, ~0.46 inland)
    bool disableWaveField;    // true skips 128x128 CPU SWE grid (shader ripples/wakes remain active)
    bool disableSceneDepth;   // true skips scene-depth snapshot & NDC linearization
} MapWaterConfig;

#define MAX_WATER_RIPPLES 8
#define MAX_WATER_SHADOW_SPOTS 4
#define MAX_WATER_OBSTACLES 12
#define WATER_FIELD_SIZE 128

typedef struct
{
    Vector3 position;
    float spawnTime;
    float maxRadius;
    float amplitude;
    float speed;
    float wavelength;
    float decay;
    bool active;
} MapWaterRippleRing;

typedef struct
{
    Model waterModel;
    Model bankModel;
    Model bedModel;
    MapWaterConfig config;
    Texture2D causticTex;
    Texture2D bedDiffuseTex;
    Vector3 interactorPos;
    Vector3 interactorVel;
    float interactorRadius;
    float interactorSubmerged;
    MapWaterRippleRing ripples[MAX_WATER_RIPPLES];
    int nextRipple;
    float lastTime;
    Vector4 obstacles[MAX_WATER_OBSTACLES];
    int obstacleCount;
    float *waveHeightField;
    float *waveNextField;
    float *waveVelocityField;
    unsigned char *wavePixels;
    Texture2D waveFieldTex;
    float waveStepRemainder;
    float waveWakeTimer;
    float waveFootstepTimer;
    float waveLastImpulseTime;
    Vector3 waveGridCenter;
    float waveGridRadius;
    Vector3 boundsCenter;
    Vector3 boundsHalfExtents;
    float boundsRadius;
    bool ready;
    unsigned char *waveUploadedPixels;
    unsigned int waveUploadedTextureId;
    // Shallow Water Equations (SWE) Saint-Venant Virtual Pipe Physics Simulation
    float *bedHeight;
    float *waterDepth;
    float *smoothEta;
    float *fluxL;
    float *fluxR;
    float *fluxT;
    float *fluxB;
    float *velU;
    float *velV;
    Vector3 interactorPrevPos;
    bool hasInteractorPrev;
    // Terrain hydrology: SWE bound to the real DEM bed (set via MapProp_SetWaterTerrainSource).
    // eqDepth = steady-state depth of the baked river (open-boundary / upstream feed);
    // rain, runoff, infiltration and Manning friction act on top of it.
    float (*sampleBed)(float x, float z, void *ctx);
    float (*sampleSurface)(float x, float z, void *ctx); // absolute WSE, < -1e5f = no water
    void *terrainCtx;
    float *eqDepth;
    unsigned char *flowPixels; // RGBA8: R/G = local velocity (0.5 + v * 0.25), A = wet
    Texture2D flowFieldTex;
    bool flowDirty;
    bool hydrologyReady;
    bool hydroNeedsFullRefresh;
    bool windowHasWater;
    float manning;       // Manning roughness n (s/m^(1/3)), default 0.045
    float rainDropAccum; // fractional raindrop splashes carried between substeps
    unsigned int rngState;
    Texture2D reflectionField; // Optional owned static architecture, shares flow sampler on non-SWE water.
    Vector4 reflectionUV;      // minX, minZ, inverse width and depth
} MapWaterSurface;

MapWaterConfig MapProp_DefaultWaterConfig(MapWaterEcosystem eco);
MapWaterSurface MapProp_CreateWaterSurface(MapWaterConfig config);
MapWaterSurface MapProp_CreateTerrainWater(const char *meshPath, MapWaterConfig config);
// Wrap a world-space depth-encoded mesh (from MapProp_CreateRiverRibbon, MapProp_CreateBankRiver,
// or MapProp_CreateDepthWaterGrid) in the unified transparent MapWaterSurface renderer.
MapWaterSurface MapProp_WrapDepthWaterModel(Model model, MapWaterConfig config);
MapWaterSurface MapProp_CreateWaterStrip(Vector3 start, Vector3 end, float width, MapWaterConfig config);
MapWaterSurface MapProp_CreateWaterSpline(const Vector3 *points, const float *widths, int pointCount, MapWaterConfig config);
MapWaterSurface MapProp_CreateWaterPatch(Vector3 center, float width, float depth, MapWaterConfig config);
Vector3 MapProp_GetWaterEdgePoint(const MapWaterSurface *water, float angleRad,
                                  float radialScale);
bool MapProp_SampleWaterBed(const MapWaterSurface *water, float x, float z,
                            float *outBedHeight, Vector3 *outNormal);
void MapProp_SetWaterInteractor(MapWaterSurface *water, Vector3 position, Vector3 velocity,
                                float radius, float submerged);
void MapProp_AddWaterRipple(MapWaterSurface *water, Vector3 position, float radius, float intensity);
// Schedules a volume-conserving Mexican-hat wavelet water impulse (Thuy-Anh solver).
// Routed automatically inside MapProp_UpdateWaterSurface() to any water surface whose
// bounds contain position once TimeFX_Elapsed() reaches now + delaySec.
void MapProp_ScheduleWaterImpulse(Vector3 position, float radius, float ringRadius,
                                  float velocity, float height, float foam, float delaySec);
void MapProp_SetGlobalWaterInteractor(Vector3 position, Vector3 velocity, float radius, float submerged);
void MapProp_PushGlobalWaterRipple(Vector3 position, float radius, float intensity);
void MapProp_UpdateGlobalWaterSWE(float dt);
void MapProp_ClearWaterImpulses(void);
// Registers a transient soft contact shadow spot on water surfaces (e.g. hovering dragon/actor).
// Automatically expires after 0.15s if not refreshed so killed VFX never leave stuck shadows.
void MapProp_SetWaterShadowSpot(int slot, Vector3 worldPos, float radius, float opacity);
void MapProp_ClearWaterShadowSpots(void);
void MapProp_AddWaterObstacle(MapWaterSurface *water, Vector3 position, float radius, float strength);
// Replace the ordered list of {world X, world Z, radius, strength} obstacles.
// Pass zero count to clear the list. Identical lists keep the cached SWE mask.
void MapProp_SetWaterObstacles(MapWaterSurface *water, const Vector4 *obstacles, int count);
// Stage changed wave/flow textures after update and before drawing, with the GPU frame active.
void MapProp_PrepareWaterSurface(MapWaterSurface *water);
// Bind a terrain-water SWE grid to the real DEM: bed height + steady water-surface elevation.
// Without this the grid stays a flat-bed ripple field (legacy behaviour).
// Builds the coastal surf texture from the cliff's sea-level slice or ground.
void MapProp_BuildOceanShoreField(MapWaterSurface *water, const MapGroundSurface *ground,
                                  const MapCliffSkirt *cliff, Vector3 center,
                                  float width, float depth, float seaY, float seaSpan);
void MapProp_SetWaterTerrainSource(MapWaterSurface *water,
                                   float (*sampleBed)(float x, float z, void *ctx),
                                   float (*sampleSurface)(float x, float z, void *ctx),
                                   void *ctx);
void MapProp_UpdateWaterSurface(MapWaterSurface *water, float dt);

// --- Rain mode (global weather state, drives water SWE + rain streaks) ---
// intensity: 0 = dry, 1 = ~65 mm/h (heavy), 2 = storm. Smoothed internally.
void MapProp_SetRain(float intensity);
float MapProp_GetRainTarget(void);
float MapProp_GetRain(void);                      // smoothed visible rain intensity
float MapProp_GetRunoff(void);                    // smoothed catchment runoff (stream swell driver)
float MapProp_GetWetness(void);                   // smoothed ground saturation 0..1
void MapProp_UpdateRain(float dt);                // call once per frame (idempotent per dt)
void MapProp_DrawRain(Vector3 focus, float time); // transparent pass; rain streaks around focus
void MapProp_DrawWaterBed(const MapWaterSurface *water, float time);
void MapProp_DrawWaterOverlay(const MapWaterSurface *water, float time);
void MapProp_DrawWaterSurface(const MapWaterSurface *water, float time);
void MapProp_UnloadWaterSurface(MapWaterSurface *water);

// --- Snow mode (global alpine weather state) ----------------------------
void MapProp_SetSnow(float intensity); // 0 = clear, 1 = gentle snowfall, 2 = blizzard
float MapProp_GetSnow(void);
void MapProp_UpdateSnow(float dt);
void MapProp_DrawSnow(Vector3 focus, Camera3D cam, float time);

// --- Glacial Ice Sheet & Floating Ice Floes (map_props_ice.inl) --------
typedef struct
{
    Vector3 center;
    float radiusX;
    float radiusZ;
    float driftSpeed;
    Vector2 driftDirection;
    float floeCoverage;      // 0.0..1.0 ice shelf & Voronoi ice floe coverage (default 0.48)
    float crackIntensity;    // Parallax internal fracture brightness (default 1.35)
    float snowCrustAmount;   // Surface snow/hoarfrost rime on thick ice plates (default 0.65)
    Color deepIceColor;      // Deep sub-surface glacial cobalt-blue
    Color shallowIceColor;   // Translucent cyan-turquoise ice crystal tint
    Color snowRimeColor;     // Crisp white hoarfrost surface crust
    const char *flowMapPath; // Baked mau_son_ice_flow.png (RG=dir, B=freeze weight, A=lake mask)
    float mapWidth;
    float mapDepth;
} MapIceConfig;

typedef struct
{
    Model model;
    Shader shader;
    Texture2D noiseTex;
    Texture2D plateTex;
    Texture2D flowTex;
    MapIceConfig config;
    Vector3 boundsCenter;
    float boundsRadius;
    bool ready;
} MapIceSurface;

MapIceSurface MapProp_CreateTerrainIce(const char *meshPath, MapIceConfig config);
void MapProp_DrawIceSurface(const MapIceSurface *ice, float time);
void MapProp_UnloadIceSurface(MapIceSurface *ice);

// --- Molten Lava & Magma Surface System (map_props_lava.inl) ------------
typedef struct
{
    Vector3 center;
    float radiusX;
    float radiusZ;
    float flowSpeed;
    Vector2 flowDirection;
    float crustCoverage;     // 0.0..1.0 cooled basalt crust plate coverage (default 0.58)
    float glowIntensity;     // HDR blackbody emission multiplier (default 2.4)
    float pulseSpeed;        // Convective thermal pulse speed (default 0.85)
    float waveHeight;        // Slow viscous magma heave amplitude (default 0.025)
    Color coreColor;         // Incandescent white-gold core
    Color magmaColor;        // Molten orange-crimson magma
    Color crustColor;        // Cooled dark basaltic slag crust
    const char *flowMapPath; // Optional D8 baked lava flowmap RGBA8 (RG=dir, B=speed, A=caldera)
    float mapWidth;          // World X span for flowmap UVs
    float mapDepth;          // World Z span for flowmap UVs
} MapLavaConfig;

typedef struct
{
    Model model;
    Shader shader;
    Texture2D noiseTex;
    Texture2D crackTex;
    Texture2D flowTex;
    MapLavaConfig config;
    Vector3 boundsCenter;
    float boundsRadius;
    bool ready;
} MapLavaSurface;

MapLavaSurface MapProp_CreateTerrainLava(const char *meshPath, MapLavaConfig config);
void MapProp_DrawLavaSurface(const MapLavaSurface *lava, float time);
void MapProp_UnloadLavaSurface(MapLavaSurface *lava);

// --- Geothermal Fumarole & Volcanic Vent System (map_props_volcano.inl) -
typedef struct
{
    Vector3 position;
    float radius;
    float heatIntensity;
    float steamDensity;
    float phase;
} MapVolcanoVent;

typedef struct
{
    MapVolcanoVent vents[16];
    int fogVolumeIds[16];
    int count;
    float time;
    bool ready;
} MapVolcanoVentSystem;

MapVolcanoVentSystem MapProp_CreateVolcanoVentSystem(const MapVolcanoVent *vents, int count);
void MapProp_UpdateVolcanoVentSystem(MapVolcanoVentSystem *sys, Vector3 cameraPos, float dt);
void MapProp_DrawVolcanoPlumes(const MapVolcanoVentSystem *sys, Camera3D cam);
void MapProp_UnloadVolcanoVentSystem(MapVolcanoVentSystem *sys);

// --- Atmospheric Fluff / Floating Spores System -------------------------

typedef struct
{
    Vector3 position;
    float phase;
    float size;
    float speed;
    float rot;
    float rotSpeed;
    float opacity;
} MapFluffParticle;

typedef struct
{
    MapFluffParticle *particles;
    int count;
    Texture2D texture;
    bool ready;
} MapFluffSystem;

MapFluffSystem MapProp_CreateFluffSystem(int count, unsigned int seed);
void MapProp_UpdateFluffSystem(MapFluffSystem *fluff, Vector3 cameraTarget,
                               const MapGroundSurface *ground, Vector3 groundCenter,
                               float minGroundY, float dt);
void MapProp_DrawFluffSystem(const MapFluffSystem *fluff, Camera3D cam);
void MapProp_UnloadFluffSystem(MapFluffSystem *fluff);

// --- DEM-based Island System --------------------------------------------

typedef struct MapDemIsland
{
    float mapWidth;
    float mapDepth;
    float heightRange;
    float cliffDepth;
    Vector3 mapCenter;
    Image splatImage;
    bool splatLoaded;
    Image waterHeightImage;
    bool waterHeightLoaded;
    bool ready;
} MapDemIsland;

bool MapDem_InitIsland(MapDemIsland *dem,
                       float mapWidth, float mapDepth,
                       float heightRange, float cliffDepth,
                       const char *splatPath,
                       const char *waterHeightPath);
void MapDem_UnloadIsland(MapDemIsland *dem);
Color MapDem_SampleSplat(const MapDemIsland *dem, float x, float z);
float MapDem_SampleWaterHeight(const MapDemIsland *dem, float x, float z);
bool MapDem_IsAbyss(const MapDemIsland *dem, const MapGroundSurface *ground, float x, float z);
float MapDem_GetGroundHeight(const MapDemIsland *dem, const MapGroundSurface *ground,
                             float x, float z);
bool MapDem_SampleGroundSurface(const MapDemIsland *dem, const MapGroundSurface *ground,
                                float x, float z, Vector3 *outPosition, Vector3 *outNormal);
bool MapDem_GetWaterInfo(const MapDemIsland *dem, const MapGroundSurface *ground,
                         float x, float z, float *outSurfaceY, float *outWaterDepth);
void MapDem_SetWaterInteractor(const MapDemIsland *dem, const MapGroundSurface *ground,
                               MapWaterSurface *water, Vector3 position, Vector3 velocity, float radius);
void MapDem_AddWaterRipple(MapWaterSurface *water, Vector3 position, float radius, float intensity);

typedef struct
{
    MapFloraSystem *flora;
    MapRockSystem *rocks;
    struct MapOreSystem *ores;
    struct MapTreeSystem *trees;
    unsigned int skipMask;
    unsigned int hiddenLayers;
} MapDemShadowCasterCtx;

void MapDem_DefaultShadowCasterCallback(Shader depthShader, void *userData);
void MapDem_CaptureStaticShadows(MapRockSystem *rocks, Vector3 center, float radius, unsigned int skipMask);
void MapDem_CaptureStaticShadowsEx(MapRockSystem *rocks, struct MapOreSystem *ores,
                                   Vector3 center, float radius, unsigned int skipMask);
void MapDem_UpdateShadowFocusAndStaticCache(Vector3 cameraTarget, Vector3 *ioLastFocus, Vector3 *ioStaticCenter,
                                            float focusRadius, float snapStep, float hystXZ, float hystY,
                                            float scaleXZ, Vector3 mapCenter, float staticRadius,
                                            MapRockSystem *rocks, unsigned int skipMask);
void MapDem_UpdateShadowFocusAndStaticCacheEx(Vector3 cameraTarget, Vector3 *ioLastFocus, Vector3 *ioStaticCenter,
                                              float focusRadius, float snapStep, float hystXZ, float hystY,
                                              float scaleXZ, Vector3 mapCenter, float staticRadius,
                                              MapRockSystem *rocks, struct MapOreSystem *ores, unsigned int skipMask);

// --- 3D Mineral Ore & Crystal Cluster System (map_props_ore.inl) --------
typedef enum
{
    MAP_ORE_GOLD_VEIN = 0,       // Native gold nugget seam & auriferous quartz crystal cluster
    MAP_ORE_SILVER_LODE,         // Native silver & argentite/galena metallic crystal blades
    MAP_ORE_COPPER_PYRITE,       // Chalcopyrite brass cubes with emerald malachite patina
    MAP_ORE_CELESTIAL_METEORITE, // Huyền Thiết meteoric iron spire with golden Sword-Qi veins
    MAP_ORE_TYPE_COUNT
} MapOreType;

typedef struct
{
    Vector3 position;
    float radiusScale;
    float heightScale;
    float rotationDeg;
    MapOreType type;
} MapOrePlacement;

typedef struct MapOreSystem
{
    Model models[MAP_ORE_TYPE_COUNT];
    Vector3 boundsCenter[MAP_ORE_TYPE_COUNT];
    float boundsRadius[MAP_ORE_TYPE_COUNT];
    Shader shader;
    Texture2D rockTex;
    Texture2D rockNormalTex;
    Texture2D veinTex;
    MapOrePlacement *items;
    int count;
    int capacity;
    bool ready;
} MapOreSystem;

MapOreSystem MapProp_CreateOreSystem(const MapOrePlacement *items, int count,
                                     const MapGroundSurface *ground, Vector3 groundCenter);
void MapProp_DrawOreSystem(const MapOreSystem *sys, float time);
void MapProp_DrawOreShadowCasters(MapOreSystem *sys, Shader depthShader);
void MapProp_UnloadOreSystem(MapOreSystem *sys);

// --- 3D Trees & Bamboo Groves System (map_props_trees.inl) --------------
typedef enum
{
    MAP_TREE_ANCIENT_PINE = 0,
    MAP_TREE_BAMBOO,
    MAP_TREE_PEACH_BLOSSOM,
    MAP_TREE_WEEPING_WILLOW,
    MAP_TREE_MEADOW_OAK,            // Sồi cổ thụ thảo nguyên (Broad spreading oak with emerald leaf fans)
    MAP_TREE_MEADOW_BIRCH,          // Bạch dương thảo nguyên (Slender white-barked birch with spring-jade fans)
    MAP_TREE_ALPINE_SNOW_SPRUCE,    // Thông tuyết cao sơn (Alpine snow spruce with drooping snow-laden whorls)
    MAP_TREE_GNARLED_MOUNTAIN_PINE, // Tùng tuyết cổ thụ (S-curved Huangshan pine with tiered snow boughs)
    MAP_TREE_FROSTED_BIRCH,         // Bạch dương băng giá (Silver-white birch with dark base & frosted amber fans)
    MAP_TREE_COLUMNAR_TAIGA_SPRUCE, // Bách tuyết cột đứng (Slender boreal taiga spire with dense snow whorls)
    MAP_TREE_OLD_GROWTH_FIR,        // Vân sam cổ thụ tuyết phủ (Heavy-snow broad old-growth alpine fir)
    MAP_TREE_FROZEN_DEADWOOD,       // Cổ mộc băng giá (Ancient leafless frost-rimmed alpine deadwood)
    MAP_TREE_ARID_ACACIA,           // Keo gai sa mạc (Wind-sculpted flat-topped desert acacia / tamarisk)
    MAP_TREE_COASTAL_PINE,          // Thông biển nghiêng gió (Wind-sheared coastal island pine)
    MAP_TREE_VALLEY_BROADLEAF,      // Full rounded canopy for humid valley woodland.
    MAP_TREE_BANYAN,                // Spreading crown with buttresses and aerial roots.
    MAP_TREE_GUAVA,                // Small peeling-bark tree with hanging fruit.
    MAP_TREE_ARCHETYPE_COUNT
} MapTreeArchetype;

typedef enum
{
    MAP_TREE_STATE_LUSH = 0,     // Full canopy, rich chlorophyll / blossom palette
    MAP_TREE_STATE_AUTUMN = 1,   // Senescent amber/gold/russet shift, ~15% outer tip shedding
    MAP_TREE_STATE_WITHERED = 2, // Parched olive-ochre, turgor droop, ~55% leaf shedding
    MAP_TREE_STATE_DRY_BARE = 3, // 100% leafless weathered deadwood skeleton
    MAP_TREE_STATE_SCORCHED = 4  // Leafless charred carbon bark with subtle tip embers
} MapTreeState;

typedef struct
{
    Vector3 position;
    float scaleXZ;
    float scaleY;
    float rotationDeg;
    float phase;
    Color canopyTint;
    MapTreeArchetype archetype;
    float dryness; // 0.0 = lush healthy, 0.35 = autumn, 0.70 = parched sparse, 1.0 = bare dry tree
    float scorch;  // 0.0 = unburned, 1.0 = charred volcanic/fire-scorched bark & tip embers
} MapTreePlacement;

// Returns the number written (0..3). The sampler can reject unsuitable ground.
int MapFlora_AppendBambooGrove(MapTreePlacement *out, int capacity, Vector2 center, uint32_t seed,
                               bool (*sampleGround)(float x, float z, Vector3 *ground));

typedef struct MapTreeSystem
{
    Model models[MAP_TREE_ARCHETYPE_COUNT][4]; // 0 = Hero LOD0, 1 = Mid LOD1, 2 = Far LOD2, 3 = Distant Impostor LOD3
    bool modelLoaded[MAP_TREE_ARCHETYPE_COUNT];
    Texture2D instanceTextures[MAP_TREE_ARCHETYPE_COUNT];
    Texture2D barkMaterial; // Borrowed from ResourceManager.
    int instanceCounts[MAP_TREE_ARCHETYPE_COUNT];
    float viewRadius[MAP_TREE_ARCHETYPE_COUNT]; // Union of all visible LODs, including sway.
    float *allTexels[MAP_TREE_ARCHETYPE_COUNT];     // Immutable source texels (8 floats/instance)
    float *visibleTexels[MAP_TREE_ARCHETYPE_COUNT]; // CPU-compacted visible texels [LOD0 | LOD1 | LOD2 | LOD3]
    int texWidth[MAP_TREE_ARCHETYPE_COUNT];
    int texHeight[MAP_TREE_ARCHETYPE_COUNT];
    int lodOffsets[MAP_TREE_ARCHETYPE_COUNT][4];
    int lodCounts[MAP_TREE_ARCHETYPE_COUNT][4];
    unsigned int lastUploadedHash[MAP_TREE_ARCHETYPE_COUNT];
    MapTreePlacement *placements;
    int totalPlacements;
    float drawDistance;
    float lod0Distance;
    float lod1Distance;
    float lod2Distance;
    float effectiveLod0Dist;
    float effectiveLod1Dist;
    float effectiveLod2Dist;
    float snowCoverage;  // -1.0 = auto per-archetype; 0.0..1.0 = explicit snow coverage ratio
    float globalDryness; // 0.0..1.0 global minimum dryness override (zero mesh rebuild)
    float globalScorch;  // 0.0..1.0 global minimum scorch override (zero mesh rebuild)
    bool preparedThisFrame;
    bool prepareCached; // Camera/quality/size epsilon cache for MapProp_PrepareTreeSystem (shrubs pattern).
    Camera3D preparedCamera;
    float preparedDrawDistance;
    float preparedLod0Distance;
    float preparedLod1Distance;
    int preparedQuality;
    int preparedScreenW;
    int preparedScreenH;
    bool ready;
    void *shadowState; // Private immutable caster atlas and mesh bounds.
    float effectiveLeafLod0Dist; // Camera-space distance for broadleaf geometry.
    int barkIndexCount[MAP_TREE_ARCHETYPE_COUNT][4]; // [0..barkIndexCount) opaque solid bark, rest cutout foliage.
    void *spatialTiles; // Private per-archetype 36m spatial tile index (TreeSpatialState).
    unsigned char *lastLod[MAP_TREE_ARCHETYPE_COUNT]; // Per-instance LOD hysteresis state (0..3, 255=unset).
} MapTreeSystem;

MapTreeSystem MapProp_CreateTreeSystem(const MapTreePlacement *placements, int count,
                                       const MapGroundSurface *ground, Vector3 worldCenter,
                                       float drawDistance);
void MapProp_SetTreeSnowCoverage(MapTreeSystem *sys, float coverage);
void MapProp_SetTreeCondition(MapTreeSystem *sys, float globalDryness, float globalScorch);
void MapProp_SetTreeState(MapTreeSystem *sys, MapTreeState state);
void MapProp_PrepareTreeSystem(MapTreeSystem *sys, Camera3D camera);
void MapProp_DrawTreeSystem(const MapTreeSystem *sys, float time, Vector2 windDirection, float windStrength);
void MapProp_DrawTreeSystemShadowCasters(const MapTreeSystem *sys, Shader depthShader,
                                         float time, Vector2 windDirection, float windStrength);
Vector3 MapProp_ResolveTreeSystemCollision(const MapTreeSystem *sys, Vector3 pos, float radius);
void MapProp_UnloadTreeSystem(MapTreeSystem *sys);

// Optional init-time scope. Placement coordinates and scales must stay immutable.
bool MapFlora_BeginTreeInfluenceIndex(const MapTreePlacement *trees, int count);
void MapFlora_EndTreeInfluenceIndex(void);

// Ecological guild helper: evaluate root-collar exclusion, canopy shade, and drip-line shrub mantle boost
void MapFlora_EvaluateTreeUnderstorey(float x, float z,
                                      const MapTreePlacement *trees, int treeCount,
                                      float *outGrassDensityScale, float *outGrassHeightScale,
                                      float *outShrubBoost);

// --- Unified Toolkit Extensions (Rim Cache, Rock Shelter/Scaling, Canopy, Debris Scatter, Trees, Surface, Region, Lighting, Solids) ---

// Solid box / cylinder obstacle pool with step-up support (map_props_cull.inl)
typedef struct
{
    float x, z, rx, rz, top;
    bool round;
} MapSolidCollider;

typedef struct
{
    MapSolidCollider *items;
    int count;
    int capacity;
} MapSolidColliderSet;

void MapProp_AddSolidCollider(MapSolidColliderSet *set, float x, float z,
                              float rx, float rz, float top, bool round);
void MapProp_ResolveSolidCollisions(const MapSolidColliderSet *set,
                                    Vector3 *pos, float agentRadius, float stepHeight,
                                    float *inOutGroundY,
                                    float (*sampleGroundY)(float x, float z, void *ctx), void *ctx);

// Plateau cliff-drop rim safety cache (map_props_ground.inl)
#define MAP_GROUND_RIM_GRID 32
typedef struct
{
    unsigned char safe[MAP_GROUND_RIM_GRID * MAP_GROUND_RIM_GRID];
    float mapWidth;
    float mapDepth;
    float cliffMinY;
    bool ready;
} MapGroundRimCache;

void MapProp_BuildGroundRimCache(MapGroundRimCache *cache, const MapGroundSurface *ground,
                                 Vector3 groundCenter, float mapWidth, float mapDepth, float cliffMinY);
bool MapProp_IsGroundRimSafe(const MapGroundRimCache *cache, float x, float z);
float MapProp_EvaluateGroundRimTaper(const MapGroundRimCache *cache, const MapGroundSurface *ground,
                                     Vector3 groundCenter, float cx, float cz,
                                     float cliffMinY, float minNormalY);

// Rock shelter broadphase index + scaled rock seating modes (map_props_rocks.inl)
typedef enum
{
    MAP_ROCK_SEATING_STANDARD = 0,
    MAP_ROCK_SEATING_ARCH_LINTELS,
    MAP_ROCK_SEATING_STACKED_TORS,
    MAP_ROCK_SEATING_SLOPE_AWARE,
} MapRockSeatingMode;

typedef struct
{
    float scaleXZ;
    float scaleY;
    float radiusScaleFactor;
    float heightScaleFactor;
    MapRockSeatingMode seatingMode;
    int archStartIndex;
    int archEndIndex;
} MapRockScaleConfig;

bool MapProp_BeginRockShelterIndex(const MapRockItem *items, int count,
                                   float shelterRadius, Vector4 domain);
void MapProp_EndRockShelterIndex(void);
bool MapProp_EvaluateRockShelter(float x, float z, const MapRockItem *items, int count,
                                 float shelterRadius, float clearPadding, float *outShelter);
void MapProp_PopulateScaledRockItems(MapRockSystem *sys, const MapGroundSurface *ground,
                                     Vector3 groundCenter, const MapRockItem *sourceItems, int count,
                                     MapRockScaleConfig cfg);

// Signed shore sampler (unsigned char buffer from MapEcology_LoadBakedAssets), organic bank fade, and tree canopy density thinning (map_props_flora.inl)
float MapFlora_EvaluateSignedShore(const unsigned char *shoreField, int w, int h,
                                   float mapWidth, float mapDepth, float x, float z);
float MapFlora_EvaluateBankFade(float x, float z, float signedShoreMeters);
void MapFlora_ApplyTreeCanopyDensity(MapMeadowPlacement *placements, int *ioCount,
                                     unsigned int **outSeeds,
                                     const MapTreePlacement *trees, int treeCount,
                                     unsigned int seedOffset);

// Procedural debris scatter (map_props_debris.inl)
typedef struct
{
    unsigned char type;
    int targetCount;
    int maxAttempts;
    float margin;
    float minGroundY;
    float minNormalY;
    float scaleMin;
    float scaleMax;
    Color colorA;
    Color colorB;
    bool useShoreBand;
    float minShoreMeters;
    float maxShoreMeters;
    unsigned int seed;
    bool (*excludeFn)(float x, float z, void *ctx);
    void *excludeCtx;
} MapDebrisScatterConfig;

int MapProp_AppendScatteredDebris(MapDebrisPlacement *outItems, int currentCount, int capacity,
                                  const MapGroundSurface *ground, Vector3 groundCenter,
                                  const MapDemIsland *dem,
                                  const unsigned char *shoreField, int shoreW, int shoreH,
                                  float mapWidth, float mapDepth,
                                  MapDebrisScatterConfig cfg);

// Hero landmark tree baker & procedural tree scatter (map_props_trees.inl)
typedef enum
{
    MAP_LANDMARK_TREE_BANYAN = 0,
    MAP_LANDMARK_TREE_GUAVA,
    MAP_LANDMARK_TREE_FRUIT = MAP_LANDMARK_TREE_GUAVA, // Legacy name.
} MapLandmarkTreeStyle;

// Each explicit style occupies a separate cylindrical UV band (tree_bark.glsl).
typedef enum
{
    MAP_BARK_AUTO = 0,
    MAP_BARK_FURROWED,
    MAP_BARK_PLATED,
    MAP_BARK_PEELING,
    MAP_BARK_BANDED,
    MAP_BARK_MOSSY,
    MAP_BARK_BAMBOO,
    MAP_BARK_COUNT
} MapTreeBarkStyle;

typedef struct
{
    MapLandmarkTreeStyle style;
    float scale;
    uint32_t seed;
    Color barkColor;
    Color leafDarkColor;
    Color leafLightColor;
    Color fruitColorA;
    Color fruitColorB;
    float (*sampleGroundY)(float x, float z, void *ctx);
    void *sampleCtx;
    MapTreeBarkStyle barkStyle; // AUTO uses the species and seed. barkColor overrides the base tint.
} MapLandmarkTreeConfig;

Model MapProp_BakeLandmarkTree(Vector3 ground, MapLandmarkTreeConfig cfg);

typedef struct {
    Model detail, distant;
    Texture2D barkMaterial; // Borrowed from ResourceManager.
    BoundingBox bounds;
    float leafLength;
    bool useDistant;
} MapLandmarkTree;

MapLandmarkTree MapProp_BakeLandmarkTreeLods(Vector3 ground, MapLandmarkTreeConfig cfg);
void MapProp_PrepareLandmarkTree(MapLandmarkTree *tree, Camera3D camera);
// Begin the MAP_SURFACE_TREE receiver first. Supply the active depth shader for casters.
void MapProp_DrawLandmarkTree(const MapLandmarkTree *tree, Color tint, Shader receiver, Shader depth, bool staticPass);
void MapProp_UnloadLandmarkTree(MapLandmarkTree *tree);

typedef struct
{
    float scaleXZ;
    float margin;
    Vector2 arenaCenter;
    float arenaClearRadius;
    float minGroundY;
    float minNormalY;
    float dryShoreBuffer;
    float minTreeSpacing;
    float rockClearPadding;
    const MapRockItem *rocks;
    int rockCount;
    const Vector2 *clusterCenters;
    int clusterCount;
    int clusterAttempts;
    float clusterMinRadius;
    float clusterMaxRadius;
    int maxAttempts;
    unsigned int seed;
    MapTreeArchetype species[8];
    int speciesCount;
    float scaleXZMin;
    float scaleXZRange;
    float scaleYMin;
    float scaleYRange;
    Color defaultTint;
    bool (*customizeFn)(MapTreePlacement *item, Vector3 groundPos, float u0, float u1, float u2, void *ctx);
    void *customizeCtx;
} MapTreeScatterConfig;

int MapFlora_GenerateTreePlacements(MapTreePlacement *outTrees, int maxCount,
                                    const MapGroundSurface *ground, Vector3 groundCenter,
                                    const MapDemIsland *dem, MapTreeScatterConfig cfg);

// Generalized multi-mode world surface receiver & ribbon/mask builders (map_props_surface.inl)
typedef struct
{
    Shader shader;
    int lightDir, strength, shadowMap, staticMap;
    int sunColor, skyAmbient, groundAmbient, upView;
    int cloud, worldFromView, debug, gfxDebugView, gfxDebugFlags, night, haze, aerialSkip, lamp;
    int regionMacroTex, regionMacroBounds, hasRegionMacro;
    int surfaceGrain, hasSurfaceGrain;
    int stoneWeather; // village/batch only: 0 off, <1 fired brick, 1 dressed stone (rock_weathering field)
    int surfaceBounds, streamWave, streamRange, paddyRect, paddyGrid, paddyGridNS;
    int clayGradient, clayColorA, clayColorB;
    int roadStyle, roadDetail, roadEdge, roadGravelDark, roadGravelLight, roadVergeTint;
} MapSurfaceShader;

typedef struct
{
    Vector4 style;       // (gravelExposure, shoulderGravel, gravelTintMix, dampContrast)
    Vector4 detail;      // (looseStrength, rutDepth, wetBase, reliefScale)
    Vector4 edge;        // (rutStrength, edgeBreakup, vergeMix, alphaFeather)
    Vector3 gravelDark;
    Vector3 gravelLight;
    Vector3 vergeTint;
} MapSurfaceRoadParams;

typedef struct
{
    Color sky;
    Color propTint;
    Color sun;
    Vector3 sunDirection;
    float direct;
    float night;
    float moonOcclusion;
} MapSurfaceLightingState;

typedef struct
{
    float minX, maxX, minZ, maxZ;
    Vector4 streamWave;   // (centerZ, ampZ, phaseX, freqX)
    Vector4 streamRange;  // (xIn0, xIn1, xOut0, xOut1); xOut1 <= xIn0 disables stream
    Vector4 paddyRect;    // (minX, maxX, minZ, maxZ); maxX <= minX disables field
    Vector4 paddyGrid;    // (furrowOriginX, furrowFreq, dikeOriginZ, dikePitch)
    Vector4 paddyGridNS;  // (dikeOriginX, dikePitchX, 0, 0); pitch <= 0.01 disables the N-S dike mask
    Vector4 clayGradient; // (zStart, zEnd, 0, 0)
    Vector3 clayColorA;
    Vector3 clayColorB;
} MapSurfaceTerrainParams;

typedef struct
{
    Vector2 a, b;
    float halfWidth;
} MapSurfacePathSegment;

// Scatter 3D gravel pebbles (with occasional road-edge cobbles) and shoulder leaf/twig litter
// deterministically along any array of MapSurfacePathSegment corridors.
int MapProp_AppendPathDebris(MapDebrisPlacement *outItems, int currentCount, int capacity,
                             const MapSurfacePathSegment *paths, int pathCount,
                             unsigned int seed, float pebblesPerMeter, float litterPerMeter);

typedef struct
{
    int width, height;
    float minX, maxX, minZ, maxZ;
    const char *grainImagePath;
    Vector2 yardCenter;
    float yardInnerRx, yardOuterRx;
    float yardInnerRz, yardOuterRz;
    float yardIntensity;
    const MapSurfacePathSegment *paths;
    int pathCount;
    const MapMeadowPlacement *meadowPlacements;
    int meadowCount;
} MapTerrainMaskBakeConfig;

MapSurfaceShader MapSurface_LoadShader(const char *defines, bool batch);
void MapSurface_Begin(MapSurfaceShader receiver, const MapSurfaceLightingState *lighting,
                      int debugView, bool batch);
void MapSurface_SetTerrainParams(MapSurfaceShader receiver, const MapSurfaceTerrainParams *params);
void MapSurface_SetRoadParams(MapSurfaceShader receiver, const MapSurfaceRoadParams *params);
MapSurfaceRoadParams MapProp_DefaultDirtRoadParams(void);
MapSurfaceRoadParams MapProp_DefaultDryStreamRoadParams(void);
MapSurfaceRoadParams MapProp_DefaultLateriteRoadParams(void);
MapSurfaceRoadParams MapProp_DefaultRammedEarthRoadParams(void);
MapSurfaceRoadParams MapProp_DefaultStoneRoadParams(void);
MapSurfaceRoadParams MapProp_DefaultDikeRoadParams(void);
void MapSurface_SetLamp(MapSurfaceShader receiver, Vector4 lamp);
// Built-stone weathering strength for MAP_SURFACE_VILLAGE/BATCH variants (0 = off).
// Shares the rock-system world-space field (rock_weathering.glsl, scale 0.62) so
// village paving/lanterns/wells age continuously with nearby prop_lit boulders.
void MapSurface_SetStoneWeather(MapSurfaceShader receiver, float strength);
void MapSurface_SetSurfaceGrain(MapSurfaceShader receiver, bool enabled);
void MapSurface_DrawModel(Model model, Color tint, Shader shader, Texture2D diffuseOverride);
void MapSurface_DrawModelEx(Model model, Matrix worldTransform, Color tint, Shader shader, Shader depthCaster);
Texture2D MapProp_BakeTerrainMaskTexture(const MapTerrainMaskBakeConfig *cfg);
Texture2D MapProp_LoadTerrainGrainTexture(const char *grainImagePath);
// Packed 512x512 RGBA8 terrain soil+gravel LUT: .r = earth luminance (matches TerrainGrain),
// .g = periodic Voronoi pebble mineral contrast, .b = periodic pebble dome height.
Texture2D MapProp_LoadTerrainEarthGravelTexture(const char *earthImagePath);
Model MapProp_CreateRoadRibbon(const MapSurfacePathSegment *paths, int pathCount,
                               float (*sampleHeight)(float x, float z, void *ctx), void *ctx,
                               float stepMeters, float liftY, Color colorA, Color colorB,
                               float edgeFadeMeters, Texture2D diffuseTex);
Model MapProp_CreateRiverRibbon(const Vector2 *points, int pointCount, float halfWidth, float surfaceY,
                                int crossCols, Color shallowColor, Color deepColor, float maxDepth,
                                float (*sampleHeight)(float x, float z, void *ctx), void *ctx);

// Builds a sparse depth-encoded inland water mesh covering only submerged cells
// (bed < surfaceY + shoreMargin). Wrap with MapProp_WrapDepthWaterModel for unified rendering.
Model MapProp_CreateDepthWaterGrid(float minX, float maxX, float minZ, float maxZ,
                                   float stepMeters, float surfaceY, float shoreMargin,
                                   Color shallowColor, Color deepColor, float maxDepth,
                                   Vector2 flowDir,
                                   float (*sampleBed)(float x, float z, void *ctx), void *ctx);

typedef struct
{
    float minX, minZ, maxZ;
    int strips, rows;
    float surfaceY;
    float bankOvershoot;
    Color shallowColor, deepColor;
    float depthSpan;
    float (*bankX)(float z, void *ctx);
    float (*bankTangent)(float z, void *ctx); // Optional; finite-difference of bankX if NULL
    float (*groundHeight)(float x, float z, void *ctx);
    void *ctx;
} MapBankRiverConfig;

Model MapProp_CreateBankRiver(const MapBankRiverConfig *cfg);

typedef struct
{
    const float *ewRidgeZ;
    int ewRidgeCount;
    float ewMinX, ewStepX;
    int ewSlices;
    const float *nsRidgeX;
    int nsRidgeCount;
    float nsMinZ, nsStepZ;
    int nsSlices;
    float minFloorY;
    float texMeters;
    Texture2D diffuseTex;
    float (*groundHeight)(float x, float z, void *ctx);
    float (*roadClearance)(float x, float z, void *ctx); // Optional road taper distance callback
    void *ctx;
    unsigned int seed;      // crown jitter + breach placement (0 = fixed legacy profile)
    float crownJitter;      // 0..0.5: per-slice crown lift variation fraction (0 = off)
    float breachEvery;      // metres between seeded low breaches along a ridge (<=0.5 = off)
} MapPaddyDikeConfig;

Model MapProp_CreatePaddyDikes(const MapPaddyDikeConfig *cfg);

// --- Unified flooded-paddy layout (map_props_paddy.inl) ----------------------
// One descriptor drives every paddy layer from the same numbers: dike ridge
// lines (geometry), terrain basin mask, terrain-shader parcel/furrow/dike
// uniforms, per-parcel water rects, and the rice planting grid. Perimeter
// values are ridge CENTRE lines; fieldWidth/fieldDepth are parcel pitches.
typedef struct
{
    float        minX, maxX, minZ, maxZ;
    float        fieldWidth;   // N-S parcel pitch (ridge spacing along X)
    float        fieldDepth;   // E-W parcel pitch (ridge spacing along Z)
    float        floorY;       // absolute basin floor elevation
    float        waterY;       // absolute flood surface elevation
    float        rowSpacing;   // rice pitch along Z within a parcel
    float        colSpacing;   // rice pitch along X within a parcel
    unsigned int seed;
} MapPaddyLayout;

int  MapPaddyLayout_EwRidgeCount(const MapPaddyLayout *layout);
int  MapPaddyLayout_NsRidgeCount(const MapPaddyLayout *layout);
int  MapPaddyLayout_FillEwRidges(const MapPaddyLayout *layout, float *outZ, int maxOut);
int  MapPaddyLayout_FillNsRidges(const MapPaddyLayout *layout, float *outX, int maxOut);
// Shader uniforms derived from the layout: rect for u_paddyRect, grid for
// u_paddyGrid (furrow freq = 2pi/colSpacing so mud furrows align with planting
// columns), gridNS for u_paddyGridNS. Any output may be NULL.
void MapPaddyLayout_TerrainParams(const MapPaddyLayout *layout, Vector4 *rect, Vector4 *grid, Vector4 *gridNS);
// Parcel rect (x0,x1,z0,z1) inset metres from the ridge centres. nsIndex < 0
// spans all columns (one water patch per E-W field). False if out of range.
bool MapPaddyLayout_FieldRect(const MapPaddyLayout *layout, int ewIndex, int nsIndex, float inset, Vector4 *outRect);
// Smooth 0..1 basin mask over the layout rect (feather outside the perimeter ridges).
float MapPaddyLayout_BasinMask(const MapPaddyLayout *layout, float x, float z, float feather);
// Fills a dike config from the layout (ridge arrays must outlive the call;
// slice step 0.5 m E-W, 1.0 m N-S; seeded crown jitter + breaches enabled).
void MapPaddyLayout_DikeConfig(const MapPaddyLayout *layout,
                               const float *ewRidgeZ, const float *nsRidgeX,
                               float (*groundHeight)(float, float, void *),
                               float (*roadClearance)(float, float, void *), void *ctx,
                               float texMeters, Texture2D diffuseTex,
                               MapPaddyDikeConfig *outCfg);
// Rice planting grid: rows/columns per parcel with dike margins, per-parcel
// maturity, seeded holes/jitter, and optional ground (NAN = skip) / clearance
// (>= 0.545 m post-jitter) callbacks. Column bounds are fitted against the
// clearance callback by bisection, so rows bend around roads instead of
// planting through them. Returns tufts written (<= capacity).
int MapPaddyLayout_GenerateRice(const MapPaddyLayout *layout,
                                MapMeadowPlacement *out, int capacity,
                                float (*sampleGroundY)(float, float, void *), void *groundCtx,
                                float (*clearance)(float, float, void *), void *clearanceCtx);

// Regional DEM terrain tiles (map_props_region.inl)
typedef struct
{
    Model model;
    Model coarseModel;
    float minX, minZ, maxX, maxZ;
    BoundingBox bounds;
} MapRegionTile;

typedef struct
{
    float *heights;
    int cols, rows;
    float minX, minZ, stepX, stepZ;
    float *meshX, *meshZ;
    int meshCols, meshRows;
    MapRegionTile *tiles;
    int tileCount;
    // Baked Regional DEM Macro Map (RGBA8: RG=Sobel normal XZ, B=horizon self-shadow, A=canopy carpet)
    Texture2D macroTex;
    unsigned char *macroBaseRgba;
    int macroW, macroH;
    Vector3 macroLastSunDir;
    bool macroReady;
    float waterLevelY;
    bool hasWaterLevel;
} MapRegionTerrain;

typedef struct
{
    float minX, minZ, maxX, maxZ;
    float step;
    int cols, rows;
    Model model;
    Model proxyModel;
    BoundingBox bounds;
    bool ready;
    bool proxyReady;
} MapRegionPatch;

typedef Model (*MapRegionMeshBuilderFn)(const float *xs, int cols, const float *zs, int rows, void *ctx);

bool MapProp_LoadRegionElevation(MapRegionTerrain *region, const char *path,
                                 float minStep, float localMinX, float localMinZ,
                                 float localMaxX, float localMaxZ);
float MapProp_SampleRegionHeight(const MapRegionTerrain *region, float x, float z);
bool MapProp_SampleRegionSurface(const MapRegionTerrain *region,
                                 float localMinX, float localMinZ, float localStep,
                                 int localCols, int localRows,
                                 float (*heightFn)(float x, float z, void *ctx), void *ctx,
                                 float x, float z, Vector3 *outPosition, Vector3 *outNormal);
bool MapProp_BuildRegionTiles(MapRegionTerrain *region,
                              float localMinX, float localMinZ, float localStep,
                              int localCols, int localRows, int tileCells,
                              MapRegionMeshBuilderFn buildMeshFn,
                              void *ctx);
void MapProp_DrawRegionTiles(const MapRegionTerrain *region, Vector3 eye, float maxDrawDistance,
                             Color tint, Shader shader, Texture2D diffuseOverride);
void MapProp_BakeRegionMacroMap(MapRegionTerrain *region,
                                float (*canopyFn)(float x, float z, float y, Vector3 normal, void *ctx),
                                void *ctx, Vector3 sunToLight);
void MapProp_UpdateRegionHorizonShadow(MapRegionTerrain *region, Vector3 sunToLight);
void MapProp_UnloadRegionTerrain(MapRegionTerrain *region);

// Multi-patch high-res terrain insets stitched onto DEM grid boundaries
bool MapProp_InitRegionPatch(MapRegionPatch *patch, float minX, float minZ,
                             float maxX, float maxZ, float step);
bool MapProp_BuildRegionPatchMesh(MapRegionPatch *patch, bool isProxy, float proxyStep,
                                  MapRegionMeshBuilderFn buildMeshFn, void *ctx);
void MapProp_DrawRegionPatch(const MapRegionPatch *patch, Vector3 eye, float maxDrawDistance,
                             Color tint, Shader shader, Texture2D diffuseOverride);
bool MapProp_PointInsideRegionPatch(const MapRegionPatch *patch, float x, float z);
bool MapProp_SampleRegionPatchSurface(const MapRegionPatch *patch,
                                      float (*heightFn)(float x, float z, void *ctx), void *ctx,
                                      float x, float z, Vector3 *outPosition, Vector3 *outNormal);
float MapProp_SnapRegionPatchBorderHeight(const MapRegionTerrain *region, const MapRegionPatch *patch,
                                          float x, float z,
                                          float (*heightFn)(float x, float z, void *ctx), void *ctx);
void MapProp_UnloadRegionPatchHighRes(MapRegionPatch *patch);
void MapProp_UnloadRegionPatch(MapRegionPatch *patch);

// Multi-phase lighting, atmosphere & PostFX controller (map_props_lighting.inl)
typedef struct
{
    Color sky;
    Color propTint;
    Color ambient;
    Color sun;
    Vector3 sunDirection;
    float direct;
    float fogNear;
    float fogFar;
    float fogDensity;
    float fogCoverage;
    PostFXMapProfile post;
    float night;
    float moonOcclusion;
    float godRay;
    float cloud;
    float mist;
} MapLightingPhase;

typedef struct
{
    const MapLightingPhase *phases;
    int phaseCount;
    int currentPhase;
    MapLightingPhase current;
    MapLightingPhase from;
    float progress;
    float transitionSeconds;
    bool initialized;
    Vector3 groundBounceTint;
    Color shadowColor;
    float cloudWorldSize;
    float cloudPlaneHeight;
    float cloudCoverage;
    float cloudSoftness;
    float cloudWindSpeedScale;
    void (*applyMistCallback)(const MapLightingPhase *phase, void *ctx);
    void *applyMistCtx;
    float cloudDetailStrength;
    bool riverAtmosphere;
    float waterAltitude;
} MapLightingController;

void MapLighting_Init(MapLightingController *ctrl, const MapLightingPhase *phases, int phaseCount);
void MapLighting_SetPhase(MapLightingController *ctrl, int phase, bool allowBlend, MapSkyDome *sky);
void MapLighting_Update(MapLightingController *ctrl, float dt, MapSkyDome *sky);
void MapLighting_Apply(const MapLightingController *ctrl, MapSkyDome *sky);
/* Register a preview curve with one normalized clock time per authored phase. */
void MapLighting_UseDevTime(MapLightingController *ctrl, MapSkyDome *sky, const float *phaseTimes);
MapSurfaceLightingState MapLighting_GetSurfaceState(const MapLightingController *ctrl);
void MapLighting_RestoreDefaults(void);

// Unified MapWaterSurface presets (map_props_water.inl)
MapWaterConfig MapProp_DefaultOceanWaterConfig(Vector3 center, float radiusX, float radiusZ,
                                               unsigned int seed);
MapWaterConfig MapProp_DefaultRiverWaterConfig(Color shallowColor, Color deepColor,
                                               float maxDepth, Vector2 flowVelocity,
                                               unsigned int seed);
MapWaterConfig MapProp_DefaultPondWaterConfig(Vector3 center, float radiusX, float radiusZ,
                                              float bankGroundY, unsigned int seed);
MapWaterConfig MapProp_DefaultPaddyWaterConfig(unsigned int seed);

// Roadside / path-corridor grass scatterer (map_props_flora.inl)
typedef struct
{
    const MapSurfacePathSegment *paths;
    int pathCount;
    float stepMeters;
    int lanes;
    float edgeOffset;
    float laneStride;
    float laneJitter;
    float minHeight, maxHeight;
    float minRadius, maxRadius;
    float minSlopeY;
    unsigned int seed;
    bool (*isExcluded)(float x, float z, float clearance, void *ctx);
    bool (*sampleSurface)(float x, float z, Vector3 *outPos, Vector3 *outNormal, void *ctx);
    bool (*isWater)(float x, float z, void *ctx);
    void *ctx;
} MapRoadsideGrassConfig;

int MapProp_GenerateRoadsideGrass(const MapRoadsideGrassConfig *cfg,
                                  MapMeadowPlacement *outPlacements, int capacity);

// Phase-responsive local river/valley mist system (map_props_lighting.inl)
enum { MAP_MIST_MAX_VOLUMES = 16 };

typedef struct
{
    Vector3 position;
    Vector3 extents;
    Color color;
    float density;
    float edgeSoftness;
    float advectSpeed;
    float advectNoiseScale;
    float advectStrength;
} MapMistVolumeDesc;

typedef struct
{
    MapMistVolumeDesc base[MAP_MIST_MAX_VOLUMES];
    int ids[MAP_MIST_MAX_VOLUMES];
    int count;
} MapMistSystem;

void MapMist_Init(MapMistSystem *sys);
bool MapMist_AddVolume(MapMistSystem *sys, MapMistVolumeDesc desc);
void MapMist_ApplyLightingPhase(const MapLightingPhase *phase, void *mistSysCtx);
void MapMist_DrawBillboardFallback(const MapMistSystem *sys, int expectedFullCount,
                                   Camera3D camera, Texture2D hazePuff,
                                   const Vector2 *locations, int locationCount,
                                   float minSurfaceY, float time, float moonOcclusion,
                                   float (*sampleGroundY)(float x, float z, void *ctx), void *ctx);
void MapMist_Unload(MapMistSystem *sys);

// Dynamic vegetation TAA motion-vector pass (recorded automatically during visible draws)
void MapProp_BeginVelocityFrame(void);
bool MapProp_HasDynamicVelocityDraws(void);
void MapProp_DrawDynamicVelocityPass(Matrix currViewProjNoJitter, Matrix prevViewProjNoJitter);

#endif // MAP_PROPS_H
