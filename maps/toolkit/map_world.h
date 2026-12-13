#ifndef MAP_WORLD_H
#define MAP_WORLD_H

#include "maps/toolkit/map_props.h"
#include "maps/map_manager.h"
#include "environment/environment_system.h"
#include "environment/atmosphere.h"
#include "environment/volumetric/volumetric_fog.h"
#include "environment/wind/wind_system.h"
#include "post_process/post_fx.h"
#include <stdbool.h>

// Unified Parameter-Driven World Foundation
// Every landscape map configures MapWorldConfig parameters and delegates its full
// lifecycle (Init, Update, Draw, DrawTransparent, Unload, ground/water/collision/motion)
// to this single toolkit runtime. No rendering or spatial technique is map-exclusive.

typedef enum
{
    MAP_WORLD_FLORA_NONE = 0,
    MAP_WORLD_FLORA_ISLAND,
    MAP_WORLD_FLORA_VALLEY,
} MapWorldFloraMode;

typedef struct
{
    bool enabled;
    float shelterRadius;
    float clearPadding;
    Vector2 oasisCenter;
    float oasisInnerRadius;
    float oasisOuterRadius;
    float strength;
} MapWorldRockShelterConfig;

typedef struct
{
    int grassCapacity;
    int reedCountMoba;
    int reedCountOw;
    int pampasCountMoba;
    int pampasCountOw;
    float meadowMarginX;
    float meadowMarginZ;
    float meadowSpacingMoba;
    float meadowSpacingOw;
    unsigned int meadowSeed;
    float cliffMinY;
    float cliffFadeY;
    float minNormalY;
    float fullNormalY;
    Vector2 lakeCenter;
    float lakeRadiusX;
    float lakeRadiusZ;
    float lakeWaterY;
    Vector2 focalPrimary;
    Vector2 focalSecondary;
    Vector2 basinRefPoint;
    const MapFloraFlowerCluster *flowerClusters;
    int flowerClusterCount;
    unsigned int flowerSeed;
    float flowerMinY;
    float flowerMinNormalY;
    float flowerMinShore;
    float flowerMinRockSupp;
    float reedMinWaterClearance;
    float reedMaxWaterClearance;
    unsigned char reedMinWetAlpha;
    float reedMaxWetClearance;
    float reedMinClusterDist;
    float pampasClearingRadius;
    int shrubMaxCountMoba;
    int shrubMaxCountOw;
    float shrubMargin;
    float shrubMinSpacing;
    unsigned int shrubSeed;
    float shrubMinShore;
    bool allowLayeredEcologyEnv;
    const char *layeredEcologyEnvVar;
    MapFloraStyle style;
} MapWorldValleyFloraConfig;

typedef struct
{
    const char *mapId;

    // Base (1.0x MOBA) dimensions & spatial metadata
    float baseWidth;
    float baseDepth;
    float baseHeightRange;
    float baseCliffDepth;
    Vector2 spawnPoint;
    Vector2 arenaCenter;
    float arenaRadius;
    float playMinX, playMaxX, playMinZ, playMaxZ;
    Vector2 floraWindowFocus;
    bool floraWindowAtCenterInMoba;
    bool useMapCenterInitialShadowFocus;

    // Virtual gameplay trigger zones (in base 1.0x coordinates; auto-scaled)
    const MapZone *zones;
    int zoneCount;

    // Wind & weather
    WindMacroConfig wind;
    float initialSnowIntensity;
    bool enableRainToggle;
    int fluffCount;
    unsigned int fluffSeed;
    float fluffMinGroundY;

    // Color grade, Time-of-Day, Lighting, PostFX, Atmosphere, Cloud Shadows
    const char *gradeLutPath;
    const EnvLightingPreset *todPresets;
    const float *todTimes;
    int todCount;
    float defaultTod;
    Color ambientColor;
    bool hasGroundBounceTint;
    Vector3 groundBounceTint;
    Color sunColor;
    Vector3 sunDirection;
    float sunIntensity;
    Color shadowColor;
    PostFXMapProfile postProfile;
    AtmosphereProfile atmosphere;
    bool applyAtmosphereOnDay;
    bool scaleAtmosphereAltitudesByY;
    float godRayIntensity;
    float distantFogCoverage;
    bool useAtmoParticles;
    bool atmoCenterAtFloraFocus;
    AtmosphereMode atmoParticleMode;
    Vector3 atmoBoxExtents;
    int atmoParticleCount;
    Color atmoParticleColor;
    EnvCloudShadowConfig cloudShadow;

    // Mist / Fog volumes (base 1.0x coordinates)
    const LocalFogVolume *mistVolumes;
    int mistVolumeCount;
    bool mistScalePositions;
    bool mistAutoSeatGround;
    float mistGroundOffsetY;
    float mistExtentScaleFactor;

    // Biome shader profiles & grass condition
    bool hasBiomeProfile;
    MapGroundBiomeProfile biomeProfile;
    float aridMode;
    float volcanicMode;
    float alpineMode;
    float metallicMode;
    MapGrassState grassState;
    float grassEmberIntensity;
    bool overrideGrassDryness;
    float grassDryness;
    float grassScorch;

    // DEM, Heightfield, Ecology, Terrain Textures
    const char *heightfieldPath;
    const char *heightfieldOwPath;
    const char *splatPath;
    const char *waterHeightPath;
    const char *habitatPath;
    const char *habitatDistPath;
    bool loadSignedShore;
    float groundTileSize;
    Color groundTint;
    const char *groundDiffuseA;
    const char *groundDiffuseB;
    const char *groundMaterialA;
    const char *groundMaterialB;
    const char *groundReliefPath;
    const char *groundDebrisMapPath;
    const char *groundRockDiffuse;
    const char *groundRockNormal;

    // Sky, Cliff Skirt, Cloud Sea
    bool enableCliffSkirt;
    float cliffTopOffsetY;
    float cliffBottomY;
    bool hasCloudSea;
    float cloudSeaWidth;
    float cloudSeaDepth;
    float cloudSeaTileSize;
    float cloudSeaY;
    bool cloudSeaWidthAddsToMap;
    float cloudSeaBoundaryY;
    MapBoundaryMistStyle cloudSeaRimStyle;
    bool cloudSeaRimScalesWithWorld;

    // Coastal Ocean Patch
    bool hasCoastalSea;
    float seaY;
    MapWaterConfig coastalSeaConfig;

    // Interior Conformal Water / Lava / Glacial Ice / Volcano Vents
    const char *terrainWaterMeshPath;
    MapWaterConfig terrainWaterConfig;
    bool terrainWaterHasObstacles;
    const char *terrainLavaMeshPath;
    MapLavaConfig terrainLavaConfig;
    const char *terrainIceMeshPath;
    MapIceConfig terrainIceConfig;
    const MapVolcanoVent *volcanoVents;
    int volcanoVentCount;

    // Rocks & Mineral Ores
    const char *rockDiffuse;
    const char *rockNormal;
    const char *rockRoughness;
    const MapRockItem *rockItems;
    int rockCount;
    MapRockScaleConfig rockScale;
    const MapOrePlacement *oreItems;
    int oreCount;
    float oreRadiusScaleFactor;
    float oreHeightScaleFactor;

    // Debris (Authored + Procedural Scatter + Optional Interactive Bed)
    const MapDebrisPlacement *debrisItems;
    int debrisCount;
    MapDebrisStyle debrisStyle;
    bool debrisScatterChips;
    float debrisDrawDistanceBase;
    float debrisDrawDistanceMax;
    bool debrisInteractive;
    bool debrisTintFreshLeaves;
    Color debrisFreshLeafColor;
    bool debrisUseShoreBandGrid;
    int debrisShoreGridExtraCap;
    float debrisGridMinX, debrisGridMaxX, debrisGridMinZ, debrisGridMaxZ;
    float debrisGridStep;
    float debrisMinShore, debrisMaxShore, debrisMinGroundY;
    bool debrisHasRandomScatter;
    int debrisRandomCapMoba;
    int debrisRandomCapOw;
    MapDebrisScatterConfig debrisRandomScatter;

    // Trees (Authored and/or Procedural Scatter)
    const MapTreePlacement *authoredTrees;
    int authoredTreeCount;
    bool hasProceduralTrees;
    int proceduralTreeMaxCount;
    MapTreeScatterConfig proceduralTrees;
    const Vector2 *proceduralTreeClustersBase; // Base 1.0x cluster offsets (optional)
    int proceduralTreeClusterCount;
    float treeDrawDistanceBase;
    float treeDrawDistanceMax;
    float treeSnowCoverage; // < 0 = auto per-archetype

    // Flora
    MapWorldFloraMode floraMode;
    MapIslandFloraConfig islandFlora;
    int islandShrubCountMoba;
    int islandShrubCountOw;
    MapWorldRockShelterConfig rockShelter;
    MapWorldValleyFloraConfig valleyFlora;

    // Shadows
    float shadowFocusRadius;
    float shadowSnapStep;
    float shadowHystXZ;
    float shadowHystY;
    float staticShadowRadiusMoba;
    float staticShadowRadiusOw;
} MapWorldConfig;

typedef struct MapWorldRuntime
{
    const MapWorldConfig *config;
    float scaleXZ;
    float scaleY;
    float mapWidth;
    float mapDepth;
    float heightRange;
    float cliffDepth;
    Vector3 mapCenter;
    Vector3 staticShadowCenter;
    Vector3 floraWindowCenter;
    Vector3 lastShadowFocus;
    unsigned int skipMask;

    MapDemIsland dem;
    MapGroundSurface ground;
    MapEcology habitat;
    MapSkyDome sky;
    MapCloudSea cloudSea;
    MapCliffSkirt cliff;
    MapWaterSurface coastalSea;
    MapWaterSurface terrainWater;
    MapLavaSurface terrainLava;
    MapIceSurface terrainIce;
    MapVolcanoVentSystem vents;
    MapRockSystem rocks;
    MapOreSystem ores;
    MapDebrisSystem debris;
    MapFloraSystem flora;
    MapTreeSystem trees;
    MapFluffSystem fluff;

    unsigned char *shoreField;
    int shoreFieldW;
    int shoreFieldH;
    MapGroundRimCache rimCache;

    MapZone scaledZones[MAX_MAP_ZONES];
    int scaledZoneCount;

    Vector3 playerPos;
    Vector3 playerVel;
    float playerRadius;
    bool hasPlayerInteractor;

    WindMacroConfig prevWindMacro;
    AtmosphereMode prevAtmoMode;
    bool shadowWasEnabled;
    bool ready;
} MapWorldRuntime;

void MapWorld_Init(MapWorldRuntime *world, const MapWorldConfig *cfg);
void MapWorld_Update(MapWorldRuntime *world, float dt);
void MapWorld_Draw(MapWorldRuntime *world);
void MapWorld_DrawTransparent(MapWorldRuntime *world);
void MapWorld_Unload(MapWorldRuntime *world);

float MapWorld_GetGroundHeight(const MapWorldRuntime *world, float x, float z);
bool MapWorld_SampleGroundSurface(const MapWorldRuntime *world, float x, float z,
                                  Vector3 *outPosition, Vector3 *outNormal);
bool MapWorld_GetWaterInfo(const MapWorldRuntime *world, float x, float z,
                           float *outSurfaceY, float *outWaterDepth);
void MapWorld_SetWaterInteractor(MapWorldRuntime *world, Vector3 position, Vector3 velocity, float radius);
void MapWorld_AddWaterRipple(MapWorldRuntime *world, Vector3 position, float radius, float intensity);
void MapWorld_SetRain(MapWorldRuntime *world, float intensity);
void MapWorld_ResolveCollision(const MapWorldRuntime *world, Vector3 *pos,
                               float agentRadius, float stepHeight, float *inOutGroundY);
int MapWorld_CollectMotionObstacles(const MapWorldRuntime *world, Vector3 center, float radiusM,
                                    MotionObstacle *out, int capacity);

#endif // MAP_WORLD_H
