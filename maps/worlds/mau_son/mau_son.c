#include "maps/worlds/mau_son/mau_son.h"
#include "assets/maps/mau_son/mau_son_generated_meta.h"
#include "maps/worlds/mau_son/mau_son_rocks_generated.h"
#include "maps/toolkit/map_world.h"

static MapWorldRuntime s_world = {0};

static const MapZone kMauSonZones[] = {
    {.center = {MAU_SON_LAKE_X, 0.0f, MAU_SON_LAKE_Z}, .radius = 30.0f, .type = NAT_RIVER},
    {.center = {MAU_SON_TARN_X, 0.0f, MAU_SON_TARN_Z}, .radius = 28.0f, .type = NAT_RIVER},
    {.center = {MAU_SON_ARENA_X, 0.0f, MAU_SON_ARENA_Z}, .radius = 24.0f, .type = NAT_RIVER},
};

static const LocalFogVolume kMauSonMist[] = {
    {.shape = FOG_SHAPE_CYLINDER, .position = {MAU_SON_LAKE_X, 0.55f, MAU_SON_LAKE_Z}, .extents = {20.0f, 1.05f, 18.0f}, .color = {205, 228, 248, 255}, .density = 0.16f, .edgeSoftness = 0.92f, .driftVelocity = {-0.38f, 0.0f, 0.24f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {MAU_SON_TARN_X, 0.60f, MAU_SON_TARN_Z}, .extents = {16.0f, 1.15f, 16.0f}, .color = {210, 232, 250, 255}, .density = 0.16f, .edgeSoftness = 0.92f, .driftVelocity = {-0.32f, 0.0f, 0.22f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {MAU_SON_ARENA_X, 0.50f, MAU_SON_ARENA_Z}, .extents = {15.0f, 0.70f, 15.0f}, .color = {220, 236, 252, 255}, .density = 0.08f, .edgeSoftness = 0.94f, .driftVelocity = {-0.45f, 0.0f, 0.28f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {MAU_SON_ARCH_X, 0.60f, MAU_SON_ARCH_Z}, .extents = {14.0f, 1.00f, 14.0f}, .color = {208, 226, 246, 255}, .density = 0.12f, .edgeSoftness = 0.92f, .driftVelocity = {-0.40f, 0.0f, 0.25f}, .active = true},
};

static const Vector2 kMauSonTreeClusters[] = {
    {MAU_SON_ARENA_X - 20.0f, MAU_SON_ARENA_Z - 16.0f},
    {MAU_SON_ARENA_X + 22.0f, MAU_SON_ARENA_Z - 18.0f},
    {MAU_SON_ARENA_X - 26.0f, MAU_SON_ARENA_Z + 14.0f},
    {MAU_SON_ARENA_X + 18.0f, MAU_SON_ARENA_Z + 22.0f},
    {MAU_SON_LAKE_X - 24.0f, MAU_SON_LAKE_Z - 18.0f},
    {MAU_SON_LAKE_X + 26.0f, MAU_SON_LAKE_Z - 16.0f},
    {MAU_SON_LAKE_X - 22.0f, MAU_SON_LAKE_Z + 20.0f},
    {MAU_SON_LAKE_X + 28.0f, MAU_SON_LAKE_Z + 18.0f},
    {MAU_SON_MAP_WIDTH * 0.24f, MAU_SON_MAP_DEPTH * 0.34f},
    {MAU_SON_MAP_WIDTH * 0.32f, MAU_SON_MAP_DEPTH * 0.68f},
    {MAU_SON_MAP_WIDTH * 0.72f, MAU_SON_MAP_DEPTH * 0.32f},
    {MAU_SON_MAP_WIDTH * 0.78f, MAU_SON_MAP_DEPTH * 0.66f},
    {MAU_SON_MAP_WIDTH * 0.56f, MAU_SON_MAP_DEPTH * 0.24f},
    {MAU_SON_MAP_WIDTH * 0.44f, MAU_SON_MAP_DEPTH * 0.76f},
};

static const EnvLightingPreset kMauSonToD[5] = {
    {
        .ambientColor = {96, 124, 166, 255},
        .sunColor = {255, 234, 212, 255},
        .sunDirection = {0.72f, -0.40f, -0.56f},
        .shadowColor = {44, 66, 108, 165},
        .fog = {.enabled = true, .color = {188, 210, 236, 255}, .start = 26.0f, .end = 225.0f, .density = 0.0042f},
        .atmosphere = {
            .color = {188, 210, 236, 255}, .start = 26.0f, .end = 225.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0082f, 0.0132f, 0.0260f}, .mieScattering = 0.0044f, .mieAnisotropy = 0.76f, .multipleScatteringAmp = 2.0f},
            .density = {.baseDensity = 0.0042f, .heightFalloff = 0.095f, .baseAltitude = 11.5f, .enableSigmoidLayer = true, .layerAltitude = -1.8f, .layerThickness = 3.2f, .layerDensity = 0.0095f},
        },
    },
    {
        .ambientColor = {104, 130, 166, 255},
        .sunColor = {246, 250, 255, 255},
        .sunDirection = {0.32f, -0.88f, -0.35f},
        .shadowColor = {48, 70, 110, 160},
        .fog = {.enabled = true, .color = {196, 218, 242, 255}, .start = 38.0f, .end = 245.0f, .density = 0.0038f},
        .atmosphere = {
            .color = {196, 218, 242, 255}, .start = 38.0f, .end = 245.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0078f, 0.0128f, 0.0250f}, .mieScattering = 0.0036f, .mieAnisotropy = 0.76f, .multipleScatteringAmp = 1.9f},
            .density = {.baseDensity = 0.0038f, .heightFalloff = 0.22f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {90, 108, 148, 255},
        .sunColor = {255, 198, 162, 255},
        .sunDirection = {0.68f, -0.34f, -0.65f},
        .shadowColor = {40, 56, 94, 170},
        .fog = {.enabled = true, .color = {188, 202, 228, 255}, .start = 30.0f, .end = 215.0f, .density = 0.0048f},
        .atmosphere = {
            .color = {188, 202, 228, 255}, .start = 30.0f, .end = 215.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0092f, 0.0138f, 0.0265f}, .mieScattering = 0.0048f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.1f},
            .density = {.baseDensity = 0.0048f, .heightFalloff = 0.26f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {70, 88, 128, 255},
        .sunColor = {255, 162, 134, 255},
        .sunDirection = {-0.84f, -0.22f, -0.49f},
        .shadowColor = {30, 44, 78, 175},
        .fog = {.enabled = true, .color = {148, 166, 202, 255}, .start = 26.0f, .end = 200.0f, .density = 0.0056f},
        .atmosphere = {
            .color = {148, 166, 202, 255}, .start = 26.0f, .end = 200.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0102f, 0.0142f, 0.0275f}, .mieScattering = 0.0055f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.15f},
            .density = {.baseDensity = 0.0056f, .heightFalloff = 0.26f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {28, 44, 82, 255},
        .sunColor = {186, 218, 255, 255},
        .sunDirection = {0.50f, -0.46f, -0.73f},
        .shadowColor = {10, 18, 38, 210},
        .fog = {.enabled = true, .color = {28, 44, 78, 255}, .start = 26.0f, .end = 200.0f, .density = 0.0060f},
        .atmosphere = {
            .color = {28, 44, 78, 255}, .start = 26.0f, .end = 200.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0050f, 0.0085f, 0.0205f}, .mieScattering = 0.0042f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 1.85f},
            .density = {.baseDensity = 0.0052f, .heightFalloff = 0.24f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
};
static const float kMauSonTimes[5] = {0.28f, 0.50f, 0.68f, 0.78f, 0.92f};

static const MapWorldConfig kMauSonConfig = {
    .mapId = "MAU_SON",
    .baseWidth = MAU_SON_MAP_WIDTH,
    .baseDepth = MAU_SON_MAP_DEPTH,
    .baseHeightRange = MAU_SON_HEIGHT_RANGE,
    .baseCliffDepth = MAU_SON_CLIFF_DEPTH,
    .spawnPoint = {MAU_SON_ARENA_X, MAU_SON_ARENA_Z},
    .arenaCenter = {MAU_SON_ARENA_X, MAU_SON_ARENA_Z},
    .arenaRadius = 115.0f,
    .playMinX = 8.0f, .playMaxX = MAU_SON_MAP_WIDTH - 8.0f,
    .playMinZ = 8.0f, .playMaxZ = MAU_SON_MAP_DEPTH - 8.0f,
    .floraWindowFocus = {MAU_SON_ARENA_X, MAU_SON_ARENA_Z},

    .zones = kMauSonZones,
    .zoneCount = (int)(sizeof(kMauSonZones) / sizeof(kMauSonZones[0])),

    .wind = {
        .baseDirection = {-3.60f, 0.0f, 2.20f},
        .gustAmplitude = 1.95f, .noiseScale = 0.068f, .noiseSpeed = 2.05f,
        .terrainLiftK = 1.65f, .heightGradientK = 0.90f,
    },
    .initialSnowIntensity = 0.85f,
    .enableRainToggle = true,

    .gradeLutPath = "assets/maps/mau_son/mau_son_grade.png",
    .todPresets = kMauSonToD, .todTimes = kMauSonTimes, .todCount = 5, .defaultTod = 0.28f,
    .ambientColor = {96, 124, 166, 255},
    .hasGroundBounceTint = true,
    .groundBounceTint = {0.84f, 0.90f, 1.02f},
    .sunColor = {255, 234, 212, 255},
    .sunDirection = {0.72f, -0.40f, -0.56f},
    .sunIntensity = 1.90f,
    .shadowColor = {44, 66, 108, 165},
    .postProfile = {
        .enabled = true, .exposure = 0.98f, .contrast = 1.05f, .saturation = 1.04f,
        .bloomIntensity = 0.18f, .shadowTint = {0.92f, 0.95f, 1.06f},
        .highlightTint = {1.03f, 1.01f, 0.97f}, .bloomThreshold = 1.48f, .bloomKnee = 0.28f,
        .gtaoStrength = 0.38f, .gtaoTint = {0.64f, 0.80f, 1.08f}, .bloomScatter = 0.72f,
    },
    .atmosphere = {
        .color = {188, 210, 236, 255}, .start = 26.0f, .end = 225.0f, .enabled = true,
        .optics = {.rayleighLMS = {0.0082f, 0.0132f, 0.0260f}, .mieScattering = 0.0044f, .mieAnisotropy = 0.76f, .multipleScatteringAmp = 2.0f},
        .density = {.baseDensity = 0.0042f, .heightFalloff = 0.095f, .baseAltitude = 11.5f, .enableSigmoidLayer = true, .layerAltitude = -1.8f, .layerThickness = 3.2f, .layerDensity = 0.0095f},
    },
    .applyAtmosphereOnDay = true,
    .scaleAtmosphereAltitudesByY = true,
    .godRayIntensity = 1.35f,
    .distantFogCoverage = 0.62f,
    .useAtmoParticles = true,
    .atmoCenterAtFloraFocus = true,
    .atmoParticleMode = ATMO_MODE_ALPINE_SPINDRIFT,
    .atmoBoxExtents = {32.0f, 4.5f, 32.0f},
    .atmoParticleCount = 340,
    .atmoParticleColor = {224, 238, 255, 255},
    .cloudShadow = {
        .enabled = true, .strength = 0.24f, .worldSize = 160.0f, .planeHeight = 88.0f,
        .coverage = 0.38f, .softness = 0.34f, .windSpeedScale = 0.85f,
    },

    .mistVolumes = kMauSonMist,
    .mistVolumeCount = (int)(sizeof(kMauSonMist) / sizeof(kMauSonMist[0])),
    .mistScalePositions = true,
    .mistAutoSeatGround = true,
    .mistGroundOffsetY = 0.65f,
    .mistExtentScaleFactor = 0.65f,

    .hasBiomeProfile = true,
    .biomeProfile = {
        .strataStrength = 0.78f,
        .grusColor = {0.58f, 0.46f, 0.34f}, .hardpanColor = {0.42f, 0.31f, 0.21f},
        .lichenColor = {0.50f, 0.40f, 0.19f}, .ashColor = {0.16f, 0.15f, 0.16f},
        .scoriaColor = {0.34f, 0.14f, 0.10f}, .sulfurColor = {0.62f, 0.50f, 0.16f},
        .alpineFactor = 1.0f, .snowSparkleStrength = 1.35f,
        .snowColor = {0.93f, 0.95f, 0.98f}, .permafrostColor = {0.26f, 0.30f, 0.36f},
        .glacialIceColor = {0.34f, 0.66f, 0.86f},
    },
    .alpineMode = 1.0f,
    .grassState = MAP_GRASS_STATE_LUSH,

    .heightfieldPath = "assets/maps/mau_son/mau_son_heightfield.png",
    .heightfieldOwPath = "assets/maps/mau_son/mau_son_heightfield_ow.png",
    .splatPath = "assets/maps/mau_son/mau_son_ecology_splat.png",
    .waterHeightPath = "assets/maps/mau_son/mau_son_water_height.png",
    .habitatPath = "assets/maps/mau_son/mau_son_habitat.png",
    .habitatDistPath = "assets/maps/mau_son/mau_son_habitat_distance.png",
    .groundTileSize = 36.0f,
    .groundTint = {234, 240, 248, 255},
    .groundDiffuseA = "assets/maps/mau_son/textures/alpine_snow_diffuse.png",
    .groundDiffuseB = "assets/maps/mau_son/textures/frozen_tundra_diffuse.png",
    .groundMaterialA = "assets/maps/mau_son/textures/alpine_snow_material.png",
    .groundMaterialB = "assets/maps/mau_son/textures/frozen_tundra_material.png",
    .groundReliefPath = "assets/maps/mau_son/mau_son_relief.png",
    .groundDebrisMapPath = "assets/maps/mau_son/mau_son_debris_map.png",
    .groundRockDiffuse = "assets/textures/rocks/granite_diffuse.png",
    .groundRockNormal = "assets/textures/rocks/granite_normal.png",

    .enableCliffSkirt = true, .cliffTopOffsetY = -0.45f, .cliffBottomY = -26.0f,
    .hasCloudSea = true,
    .cloudSeaWidth = 320.0f, .cloudSeaDepth = 320.0f, .cloudSeaTileSize = 52.0f,
    .cloudSeaY = -4.20f, .cloudSeaWidthAddsToMap = true, .cloudSeaBoundaryY = -0.35f,
    .cloudSeaRimStyle = {3.6f, 11.5f, 0.8f, 3.8f, 0.68f},

    .terrainWaterMeshPath = "assets/maps/mau_son/mau_son_water.obj",
    .terrainWaterConfig = {
        .ecosystem = WATER_ECO_ALPINE_STREAM,
        .center = {MAU_SON_LAKE_X, 0.0f, MAU_SON_LAKE_Z},
        .radiusX = MAU_SON_LAKE_RX, .radiusZ = MAU_SON_LAKE_RZ,
        .waveHeight = 0.003f, .waveScale = 1.25f, .waveSpeed = 0.55f,
        .flowVelocity = {0.16f, 0.14f}, .detailScale = 0.22f, .detailStrength = 0.16f, .maxDepth = 1.85f,
        .absorption = {0.48f, 0.16f, 0.05f}, .scatterColor = {0.12f, 0.54f, 0.68f}, .scatterCoeff = 0.42f,
        .causticsStrength = 0.44f, .causticsScale = 2.10f, .foamThreshold = 0.12f,
        .deepColor = {8, 34, 64, 255}, .shallowColor = {38, 156, 184, 240}, .foamColor = {236, 246, 255, 245},
    },
    .terrainIceMeshPath = "assets/maps/mau_son/mau_son_water.obj",
    .terrainIceConfig = {
        .center = {MAU_SON_LAKE_X, 0.0f, MAU_SON_LAKE_Z},
        .radiusX = MAU_SON_LAKE_RX, .radiusZ = MAU_SON_LAKE_RZ,
        .driftSpeed = 0.05f, .driftDirection = {0.65f, 0.55f}, .floeCoverage = 0.76f,
        .crackIntensity = 1.12f, .snowCrustAmount = 0.58f,
        .deepIceColor = {16, 54, 102, 255}, .shallowIceColor = {104, 174, 212, 255},
        .snowRimeColor = {238, 245, 252, 255}, .flowMapPath = "assets/maps/mau_son/mau_son_ice_flow.png",
    },

    .rockDiffuse = "assets/textures/rocks/slate_diffuse.png",
    .rockNormal = "assets/textures/rocks/slate_normal.png",
    .rockRoughness = "assets/textures/rocks/slate_roughness.png",
    .rockItems = MAU_SON_ROCK_ITEMS,
    .rockCount = MAU_SON_ROCK_COUNT,
    .rockScale = {
        .radiusScaleFactor = 0.52f, .heightScaleFactor = 0.25f,
        .seatingMode = MAP_ROCK_SEATING_ARCH_LINTELS, .archStartIndex = 2, .archEndIndex = 3,
    },

    .debrisItems = MAU_SON_DEBRIS_ITEMS,
    .debrisCount = MAU_SON_DEBRIS_COUNT,
    .debrisStyle = MAP_DEBRIS_ALPINE,
    .debrisScatterChips = true,
    .debrisDrawDistanceBase = 36.0f,
    .debrisDrawDistanceMax = 75.0f,

    .hasProceduralTrees = true,
    .proceduralTreeMaxCount = 112,
    .proceduralTreeClustersBase = kMauSonTreeClusters,
    .proceduralTreeClusterCount = (int)(sizeof(kMauSonTreeClusters) / sizeof(kMauSonTreeClusters[0])),
    .proceduralTrees = {
        .margin = 16.0f, .arenaClearRadius = 14.5f, .minGroundY = 1.8f, .minNormalY = 0.78f,
        .dryShoreBuffer = 2.6f, .minTreeSpacing = 4.6f, .rockClearPadding = 1.45f,
        .clusterAttempts = 560, .clusterMinRadius = 2.5f, .clusterMaxRadius = 20.5f,
        .maxAttempts = 900, .seed = 0x50F8C1u,
        .species = {
            MAP_TREE_ALPINE_SNOW_SPRUCE, MAP_TREE_OLD_GROWTH_FIR,
            MAP_TREE_ALPINE_SNOW_SPRUCE, MAP_TREE_OLD_GROWTH_FIR,
            MAP_TREE_COLUMNAR_TAIGA_SPRUCE, MAP_TREE_FROSTED_BIRCH,
        },
        .speciesCount = 6,
        .scaleXZMin = 0.96f, .scaleXZRange = 0.42f, .scaleYMin = 0.98f, .scaleYRange = 0.46f,
        .defaultTint = {234, 242, 252, 255},
    },
    .treeDrawDistanceBase = 150.0f, .treeDrawDistanceMax = 210.0f, .treeSnowCoverage = 0.56f,

    .floraMode = MAP_WORLD_FLORA_ISLAND,
    .islandShrubCountMoba = 110,
    .islandShrubCountOw = 400,
    .islandFlora = {
        .waterCenter = {MAU_SON_LAKE_X, MAU_SON_LAKE_Z},
        .margin = 14.0f, .seed = 0x50F8A2u, .fertility = 0.38f,
        .minGroundY = 0.45f, .minNormalY = 0.74f, .flowerMinY = 0.20f, .flowerMinNormalY = 0.78f,
        .shoreHabitatRadius = 3.2f,
        .shrubs = {.minSpacing = 2.90f, .seed = 0x50F8B3u, .alpineWeight = 1.0f},
        .reeds = {.span = {32.0f, 32.0f}, .bankProbe = 1.6f, .minHeight = 0.88f, .seed = 0x731942u},
        .style = {
            .grassRootColor = {74, 82, 96, 255},
            .grassTipColor = {206, 218, 232, 255},
            .shadowDistance = 22.0f,
            .grassState = MAP_GRASS_STATE_LUSH,
            .reedRootColor = {68, 78, 92, 255},
            .reedTipColor = {212, 224, 238, 255},
            .botanicalVariation = 0.85f,
            .coLauPlumeTint = {235, 244, 255, 255},
            .grassGrowthForm = MAP_MEADOW_GROWTH_ALPINE_MAT,
            .shrubDrawDistance = 95.0f,
            .minBladeHeight = 0.12f, .maxBladeHeight = 0.48f,
            .minBladeWidth = 0.0085f, .maxBladeWidth = 0.0165f,
            .clumpHeightVariation = 0.95f,
            .wildflowers = {
                .seed = 0xA19E55u,
                .species = {MAP_FLOWER_SPECIES_TUYET_LIEN, MAP_FLOWER_SPECIES_U_LAN,
                            MAP_FLOWER_SPECIES_KIM_NGAN, MAP_FLOWER_SPECIES_U_LAN},
            },
        },
    },

    .shadowFocusRadius = 22.0f, .shadowSnapStep = 0.25f, .shadowHystXZ = 0.50f, .shadowHystY = 0.50f,
    .staticShadowRadiusMoba = 155.0f, .staticShadowRadiusOw = 140.0f,
};

void ResolveCollisionMauSonMap(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    MapWorld_ResolveCollision(&s_world, pos, agentRadius, stepHeight, inOutGroundY);
}

void InitMauSonMap(void)
{
    MapWorld_Init(&s_world, &kMauSonConfig);
    MapManager_RegisterCollisionHooks("MAU_SON", ResolveCollisionMauSonMap);
}

void DrawMauSonMap(void) { MapWorld_Draw(&s_world); }
void DrawTransparentMauSonMap(void) { MapWorld_DrawTransparent(&s_world); }
void UpdateMauSonMap(float dt) { MapWorld_Update(&s_world, dt); }
void UnloadMauSonMap(void) { MapWorld_Unload(&s_world); }
float GetGroundHeightMauSonMap(float x, float z) { return MapWorld_GetGroundHeight(&s_world, x, z); }
bool SampleGroundSurfaceMauSonMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal) { return MapWorld_SampleGroundSurface(&s_world, x, z, outPosition, outNormal); }
bool GetWaterInfoMauSonMap(float x, float z, float *outSurfaceY, float *outWaterDepth) { return MapWorld_GetWaterInfo(&s_world, x, z, outSurfaceY, outWaterDepth); }
void SetWaterInteractorMauSonMap(Vector3 position, Vector3 velocity, float radius) { MapWorld_SetWaterInteractor(&s_world, position, velocity, radius); }
void AddWaterRippleMauSonMap(Vector3 position, float radius, float intensity) { MapWorld_AddWaterRipple(&s_world, position, radius, intensity); }
