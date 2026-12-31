#include "song_quao.h"
#include "assets/maps/song_quao/song_quao_generated_meta.h"
#include "maps/toolkit/map_world.h"

static MapWorldRuntime s_world = {0};

static const MapZone kSongQuaoZones[] = {
    {NAT_RIVER, {SONG_QUAO_LAKE_CENTER_X, 0.0f, SONG_QUAO_LAKE_CENTER_Z}, SONG_QUAO_LAKE_RADIUS_X},
    {NAT_FOREST, {94.15f, 0.0f, 150.0f}, 35.0f},
    {NAT_FOREST, {110.0f, 0.0f, 100.0f}, 25.0f},
};

static const LocalFogVolume kSongQuaoMist[] = {
    {.shape = FOG_SHAPE_CYLINDER, .position = {104.0f, 6.35f, 75.0f}, .extents = {14.0f, 0.65f, 22.0f}, .color = {244, 238, 228, 255}, .density = 0.048f, .edgeSoftness = 0.92f, .driftVelocity = {0.015f, 0.0f, 0.02f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {114.0f, 0.45f, 135.0f}, .extents = {22.0f, 0.55f, 18.0f}, .color = {244, 238, 228, 255}, .density = 0.052f, .edgeSoftness = 0.92f, .driftVelocity = {0.02f, 0.0f, 0.01f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {SONG_QUAO_LAKE_CENTER_X, 0.28f, SONG_QUAO_LAKE_CENTER_Z}, .extents = {SONG_QUAO_LAKE_RADIUS_X * 1.45f, 0.48f, SONG_QUAO_LAKE_RADIUS_Z * 1.45f}, .color = {242, 236, 226, 255}, .density = 0.056f, .edgeSoftness = 0.92f, .driftVelocity = {0.02f, 0.0f, 0.015f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {94.0f, 0.42f, 150.0f}, .extents = {16.0f, 0.45f, 12.0f}, .color = {246, 240, 230, 255}, .density = 0.042f, .edgeSoftness = 0.92f, .driftVelocity = {0.015f, 0.0f, 0.01f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {SONG_QUAO_OUTLET_X, -0.40f, SONG_QUAO_OUTLET_Z - 1.5f}, .extents = {16.0f, 1.65f, 14.0f}, .color = {244, 238, 228, 255}, .density = 0.13f, .edgeSoftness = 0.92f, .driftVelocity = {0.0f, -0.02f, 0.04f}, .active = true},
};

static const MapTreePlacement kSongQuaoTrees[] = {
    {.position = {76.0f, 0.0f, 134.0f}, .scaleXZ = 1.15f, .scaleY = 1.10f, .rotationDeg = 25.0f, .phase = 0.12f, .canopyTint = {255, 224, 232, 255}, .archetype = MAP_TREE_PEACH_BLOSSOM},
    {.position = {112.0f, 0.0f, 162.0f}, .scaleXZ = 1.25f, .scaleY = 1.18f, .rotationDeg = 140.0f, .phase = 0.41f, .canopyTint = {255, 214, 226, 255}, .archetype = MAP_TREE_PEACH_BLOSSOM},
    {.position = {82.0f, 0.0f, 168.0f}, .scaleXZ = 1.05f, .scaleY = 1.00f, .rotationDeg = 275.0f, .phase = 0.73f, .canopyTint = {255, 232, 238, 255}, .archetype = MAP_TREE_PEACH_BLOSSOM},
    {.position = {SONG_QUAO_LAKE_CENTER_X - 16.0f, 0.0f, SONG_QUAO_LAKE_CENTER_Z + 9.0f}, .scaleXZ = 1.20f, .scaleY = 1.15f, .rotationDeg = 45.0f, .phase = 0.22f, .canopyTint = {225, 245, 210, 255}, .archetype = MAP_TREE_WEEPING_WILLOW},
    {.position = {SONG_QUAO_LAKE_CENTER_X + 18.0f, 0.0f, SONG_QUAO_LAKE_CENTER_Z - 11.0f}, .scaleXZ = 1.10f, .scaleY = 1.10f, .rotationDeg = 200.0f, .phase = 0.58f, .canopyTint = {215, 240, 200, 255}, .archetype = MAP_TREE_WEEPING_WILLOW},
    {.position = {58.0f, 0.0f, 118.0f}, .scaleXZ = 1.35f, .scaleY = 1.30f, .rotationDeg = 60.0f, .phase = 0.15f, .canopyTint = {230, 245, 225, 255}, .archetype = MAP_TREE_ANCIENT_PINE},
    {.position = {134.0f, 0.0f, 112.0f}, .scaleXZ = 1.40f, .scaleY = 1.35f, .rotationDeg = 185.0f, .phase = 0.67f, .canopyTint = {225, 240, 220, 255}, .archetype = MAP_TREE_ANCIENT_PINE},
    {.position = {62.0f, 0.0f, 195.0f}, .scaleXZ = 1.25f, .scaleY = 1.20f, .rotationDeg = 310.0f, .phase = 0.89f, .canopyTint = {235, 248, 228, 255}, .archetype = MAP_TREE_ANCIENT_PINE},
    {.position = {128.0f, 0.0f, 205.0f}, .scaleXZ = 1.30f, .scaleY = 1.28f, .rotationDeg = 95.0f, .phase = 0.34f, .canopyTint = {228, 242, 222, 255}, .archetype = MAP_TREE_ANCIENT_PINE},
    {.position = {68.0f, 0.0f, 146.0f}, .scaleXZ = 1.00f, .scaleY = 1.10f, .rotationDeg = 15.0f, .phase = 0.05f, .canopyTint = {232, 250, 220, 255}, .archetype = MAP_TREE_BAMBOO},
    {.position = {69.5f, 0.0f, 147.8f}, .scaleXZ = 0.90f, .scaleY = 0.98f, .rotationDeg = 110.0f, .phase = 0.28f, .canopyTint = {226, 245, 214, 255}, .archetype = MAP_TREE_BAMBOO},
    {.position = {67.2f, 0.0f, 148.5f}, .scaleXZ = 1.08f, .scaleY = 1.18f, .rotationDeg = 225.0f, .phase = 0.51f, .canopyTint = {238, 252, 225, 255}, .archetype = MAP_TREE_BAMBOO},
    {.position = {122.0f, 0.0f, 142.0f}, .scaleXZ = 1.05f, .scaleY = 1.12f, .rotationDeg = 40.0f, .phase = 0.19f, .canopyTint = {232, 250, 220, 255}, .archetype = MAP_TREE_BAMBOO},
    {.position = {123.4f, 0.0f, 140.6f}, .scaleXZ = 0.92f, .scaleY = 1.02f, .rotationDeg = 165.0f, .phase = 0.63f, .canopyTint = {226, 245, 214, 255}, .archetype = MAP_TREE_BAMBOO},
    {.position = {72.0f, 0.0f, 122.0f}, .scaleXZ = 1.15f, .scaleY = 1.12f, .rotationDeg = 35.0f, .phase = 0.14f, .canopyTint = {226, 246, 206, 255}, .archetype = MAP_TREE_MEADOW_OAK},
    {.position = {118.0f, 0.0f, 178.0f}, .scaleXZ = 1.22f, .scaleY = 1.18f, .rotationDeg = 155.0f, .phase = 0.48f, .canopyTint = {230, 248, 210, 255}, .archetype = MAP_TREE_MEADOW_OAK},
    {.position = {78.0f, 0.0f, 184.0f}, .scaleXZ = 1.05f, .scaleY = 1.10f, .rotationDeg = 70.0f, .phase = 0.31f, .canopyTint = {236, 250, 216, 255}, .archetype = MAP_TREE_MEADOW_BIRCH},
    {.position = {116.0f, 0.0f, 128.0f}, .scaleXZ = 1.08f, .scaleY = 1.14f, .rotationDeg = 240.0f, .phase = 0.77f, .canopyTint = {232, 248, 212, 255}, .archetype = MAP_TREE_MEADOW_BIRCH},
};

static const EnvLightingPreset kSongQuaoToD[5] = {
    {
        .ambientColor = {80, 95, 130, 255}, .sunColor = {255, 185, 140, 255},
        .sunDirection = {0.85f, -0.22f, -0.46f}, .shadowColor = {40, 52, 75, 130},
        .fog = {.enabled = true, .color = {230, 220, 215, 255}, .start = 15.0f, .end = 150.0f, .density = 0.012f},
        .atmosphere = {
            .color = {230, 220, 215, 255}, .start = 15.0f, .end = 150.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0095f, 0.0165f, 0.0310f}, .mieScattering = 0.0055f, .mieAnisotropy = 0.82f, .multipleScatteringAmp = 2.4f},
            .density = {.baseDensity = 0.012f, .heightFalloff = 0.28f, .baseAltitude = -1.5f, .enableSigmoidLayer = true, .layerAltitude = 2.4f, .layerThickness = 3.4f, .layerDensity = 0.006f},
        },
    },
    {
        .ambientColor = {110, 130, 155, 255}, .sunColor = {255, 246, 220, 255},
        .sunDirection = {0.20f, -0.95f, -0.22f}, .shadowColor = {48, 65, 88, 150},
        .fog = {.enabled = true, .color = {225, 235, 245, 255}, .start = 22.0f, .end = 180.0f, .density = 0.008f},
        .atmosphere = {
            .color = {225, 235, 245, 255}, .start = 22.0f, .end = 180.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0080f, 0.0140f, 0.0260f}, .mieScattering = 0.0035f, .mieAnisotropy = 0.78f, .multipleScatteringAmp = 2.0f},
            .density = {.baseDensity = 0.009f, .heightFalloff = 0.24f, .baseAltitude = -1.5f, .enableSigmoidLayer = true, .layerAltitude = 2.4f, .layerThickness = 3.4f, .layerDensity = 0.004f},
        },
    },
    {
        .ambientColor = {96, 122, 156, 255}, .sunColor = {255, 202, 138, 255},
        .sunDirection = {0.58f, -0.285f, -0.76f}, .shadowColor = {40, 58, 78, 140},
        .fog = {.enabled = true, .color = {236, 228, 218, 255}, .start = 18.0f, .end = 165.0f, .density = 0.0112f},
        .atmosphere = {
            .color = {236, 228, 218, 255}, .start = 18.0f, .end = 165.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0088f, 0.0152f, 0.0285f}, .mieScattering = 0.0042f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.25f},
            .density = {.baseDensity = 0.0112f, .heightFalloff = 0.26f, .baseAltitude = -1.5f, .enableSigmoidLayer = true, .layerAltitude = 2.4f, .layerThickness = 3.4f, .layerDensity = 0.0040f},
        },
    },
    {
        .ambientColor = {65, 80, 115, 255}, .sunColor = {255, 145, 85, 255},
        .sunDirection = {-0.88f, -0.18f, -0.44f}, .shadowColor = {35, 45, 68, 140},
        .fog = {.enabled = true, .color = {245, 195, 165, 255}, .start = 14.0f, .end = 140.0f, .density = 0.014f},
        .atmosphere = {
            .color = {245, 195, 165, 255}, .start = 14.0f, .end = 140.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0120f, 0.0185f, 0.0350f}, .mieScattering = 0.0068f, .mieAnisotropy = 0.85f, .multipleScatteringAmp = 2.6f},
            .density = {.baseDensity = 0.014f, .heightFalloff = 0.30f, .baseAltitude = -1.5f, .enableSigmoidLayer = true, .layerAltitude = 2.4f, .layerThickness = 3.4f, .layerDensity = 0.007f},
        },
    },
    {
        .ambientColor = {34, 52, 92, 255}, .sunColor = {192, 218, 255, 255},
        .sunDirection = {0.48f, -0.46f, -0.74f}, .shadowColor = {8, 14, 32, 200},
        .fog = {.enabled = true, .color = {20, 30, 62, 255}, .start = 16.0f, .end = 155.0f, .density = 0.0150f},
        .atmosphere = {
            .color = {20, 30, 62, 255}, .start = 16.0f, .end = 155.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0045f, 0.0085f, 0.0220f}, .mieScattering = 0.0048f, .mieAnisotropy = 0.82f, .multipleScatteringAmp = 1.85f},
            .density = {.baseDensity = 0.0135f, .heightFalloff = 0.28f, .baseAltitude = -1.5f, .enableSigmoidLayer = true, .layerAltitude = 2.4f, .layerThickness = 3.4f, .layerDensity = 0.0060f},
        },
    },
};
static const float kSongQuaoTimes[5] = {0.25f, 0.50f, 0.6875f, 0.7708f, 0.92f};

static const MapWorldConfig kSongQuaoConfig = {
    .mapId = "SONG_QUAO",
    .baseWidth = SONG_QUAO_MAP_WIDTH,
    .baseDepth = SONG_QUAO_MAP_DEPTH,
    .baseHeightRange = SONG_QUAO_HEIGHT_RANGE,
    .baseCliffDepth = SONG_QUAO_CLIFF_DEPTH,
    .spawnPoint = {94.15f, 150.0f},
    .arenaCenter = {94.15f, 150.0f},
    .arenaRadius = 135.0f,
    .playMinX = 6.0f, .playMaxX = 182.0f, .playMinZ = 6.0f, .playMaxZ = 294.0f,
    .floraWindowFocus = {94.15f, 150.0f},
    .floraWindowAtCenterInMoba = true,
    .useMapCenterInitialShadowFocus = true,

    .zones = kSongQuaoZones,
    .zoneCount = (int)(sizeof(kSongQuaoZones) / sizeof(kSongQuaoZones[0])),

    .wind = {
        .baseDirection = {3.20f, 0.0f, 1.65f},
        .gustAmplitude = 1.45f, .noiseScale = 0.058f, .noiseSpeed = 1.65f,
        .terrainLiftK = 1.45f, .heightGradientK = 0.72f,
    },
    .enableRainToggle = true,
    .fluffCount = 64,
    .fluffSeed = 0x6a1f29u,
    .fluffMinGroundY = -2.40f,

    .gradeLutPath = "assets/maps/song_quao/song_quao_grade.png",
    .todPresets = kSongQuaoToD, .todTimes = kSongQuaoTimes, .todCount = 5, .defaultTod = 0.6875f,
    .ambientColor = {82, 110, 148, 255},
    .sunColor = {255, 204, 142, 255},
    .sunDirection = {0.58f, -0.285f, -0.76f},
    .sunIntensity = 2.35f,
    .shadowColor = {32, 48, 72, 158},
    .postProfile = {
        .enabled = true, .exposure = 1.04f, .contrast = 1.07f, .saturation = 1.02f,
        .bloomIntensity = 0.20f, .shadowTint = {0.92f, 0.96f, 1.05f},
        .highlightTint = {1.06f, 1.01f, 0.91f}, .bloomThreshold = 1.28f, .bloomKnee = 0.42f,
    },
    .atmosphere = {
        .color = {236, 228, 218, 255}, .start = 18.0f, .end = 165.0f, .enabled = true,
        .optics = {.rayleighLMS = {0.0088f, 0.0152f, 0.0285f}, .mieScattering = 0.0042f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.25f},
        .density = {.baseDensity = 0.0112f, .heightFalloff = 0.26f, .baseAltitude = -1.5f, .enableSigmoidLayer = true, .layerAltitude = 2.4f, .layerThickness = 3.4f, .layerDensity = 0.0052f},
    },
    .applyAtmosphereOnDay = true,
    .godRayIntensity = 0.85f,
    .distantFogCoverage = 2.0f / 3.0f,
    .cloudShadow = {
        .enabled = true, .strength = 0.42f, .worldSize = 135.0f, .planeHeight = 80.0f,
        .coverage = 0.42f, .softness = 0.28f, .windSpeedScale = 0.75f,
    },

    .mistVolumes = kSongQuaoMist,
    .mistVolumeCount = (int)(sizeof(kSongQuaoMist) / sizeof(kSongQuaoMist[0])),

    .grassState = MAP_GRASS_STATE_LUSH,

    .heightfieldPath = "assets/maps/song_quao/song_quao_heightfield.png",
    .splatPath = "assets/maps/song_quao/song_quao_ecology_splat.png",
    .waterHeightPath = "assets/maps/song_quao/song_quao_water_height.png",
    .habitatPath = "assets/maps/song_quao/song_quao_habitat.png",
    .habitatDistPath = "assets/maps/song_quao/song_quao_habitat_distance.png",
    .loadSignedShore = true,
    .groundTileSize = 3.6f,
    .groundTint = {42, 58, 28, 255},
    .groundDiffuseA = "assets/textures/verdant_meadow_substrate_diffuse.png",
    .groundDiffuseB = "assets/textures/dirt_diffuse.png",
    .groundMaterialA = "assets/textures/verdant_meadow_substrate_material.png",
    .groundMaterialB = "assets/textures/dirt_material.png",
    .groundReliefPath = "assets/textures/verdant_terrain_relief.png",
    .groundDebrisMapPath = "assets/maps/song_quao/song_quao_debris_map.png",
    .groundRockDiffuse = "assets/textures/rock_diffuse.png",
    .groundRockNormal = "assets/textures/rock_normal.png",

    .enableCliffSkirt = true, .cliffTopOffsetY = -0.45f, .cliffBottomY = -26.0f,
    .hasCloudSea = true,
    .cloudSeaWidth = 1400.0f, .cloudSeaDepth = 1400.0f, .cloudSeaTileSize = 65.0f,
    .cloudSeaY = -5.20f, .cloudSeaBoundaryY = -4.85f,
    .cloudSeaRimStyle = {.innerWidth = 1.2f, .outerWidth = 3.6f, .heightOffset = 0.22f, .outerDrop = 0.42f, .opacity = 0.32f},
    .cloudSeaRimScalesWithWorld = true,

    .terrainWaterMeshPath = "assets/maps/song_quao/song_quao_water.obj",
    .terrainWaterHasObstacles = true,
    .terrainWaterConfig = {
        .ecosystem = WATER_ECO_CUSTOM,
        .center = {SONG_QUAO_MAP_WIDTH * 0.5f, 0.0f, SONG_QUAO_MAP_DEPTH * 0.5f},
        .radiusX = SONG_QUAO_MAP_WIDTH * 0.5f, .radiusZ = SONG_QUAO_MAP_DEPTH * 0.5f,
        .waveHeight = 0.012f, .waveScale = 1.15f, .waveSpeed = 0.58f,
        .flowVelocity = {0.24f, 0.35f}, .detailScale = 0.18f, .detailStrength = 0.12f, .maxDepth = 1.70f,
        .absorption = {0.52f, 0.14f, 0.06f}, .scatterColor = {0.08f, 0.38f, 0.36f}, .scatterCoeff = 0.28f,
        .causticsStrength = 0.38f, .causticsScale = 2.10f, .foamThreshold = 0.095f,
        .deepColor = {8, 30, 44, 238}, .shallowColor = {34, 88, 92, 96}, .foamColor = {245, 250, 255, 220},
    },

    .rockDiffuse = "assets/textures/rocks/granite_diffuse.png",
    .rockNormal = "assets/textures/rocks/granite_normal.png",
    .rockRoughness = "assets/textures/rocks/granite_roughness.png",
    .rockItems = SONG_QUAO_ROCK_ITEMS,
    .rockCount = SONG_QUAO_ROCK_ITEM_COUNT,
    .rockScale = {
        .radiusScaleFactor = 0.55f, .heightScaleFactor = 0.25f,
        .seatingMode = MAP_ROCK_SEATING_SLOPE_AWARE,
    },

    .debrisItems = SONG_QUAO_DEBRIS_ITEMS,
    .debrisCount = SONG_QUAO_DEBRIS_ITEM_COUNT,
    .debrisStyle = MAP_DEBRIS_RIVER,
    .debrisScatterChips = true,
    .debrisDrawDistanceMax = 75.0f,
    .debrisInteractive = true,
    .debrisTintFreshLeaves = true,
    .debrisFreshLeafColor = {118, 142, 66, 255},
    .debrisUseShoreBandGrid = true,
    .debrisShoreGridExtraCap = 1600,
    .debrisGridMinX = 30.0f, .debrisGridMaxX = SONG_QUAO_MAP_WIDTH - 18.0f,
    .debrisGridMinZ = 20.0f, .debrisGridMaxZ = SONG_QUAO_MAP_DEPTH - 30.0f,
    .debrisGridStep = 0.82f, .debrisMinShore = -0.12f, .debrisMaxShore = 0.55f, .debrisMinGroundY = -0.85f,

    .authoredTrees = kSongQuaoTrees,
    .authoredTreeCount = (int)(sizeof(kSongQuaoTrees) / sizeof(kSongQuaoTrees[0])),
    .treeDrawDistanceBase = 120.0f, .treeDrawDistanceMax = 185.0f, .treeSnowCoverage = -1.0f,

    .floraMode = MAP_WORLD_FLORA_VALLEY,
    .valleyFlora = {
        .grassCapacity = 90000,
        .reedCountMoba = 800, .reedCountOw = 2200,
        .pampasCountMoba = 420, .pampasCountOw = 1200,
        .meadowMarginX = 10.0f, .meadowMarginZ = 8.0f,
        .meadowSpacingMoba = 0.30f, .meadowSpacingOw = 0.44f,
        .meadowSeed = 0x51a7c3u,
        .cliffMinY = -0.22f, .cliffFadeY = -0.05f,
        .minNormalY = 0.76f, .fullNormalY = 0.86f,
        .lakeCenter = {SONG_QUAO_LAKE_CENTER_X, SONG_QUAO_LAKE_CENTER_Z},
        .lakeRadiusX = SONG_QUAO_LAKE_RADIUS_X, .lakeRadiusZ = SONG_QUAO_LAKE_RADIUS_Z,
        .lakeWaterY = SONG_QUAO_LAKE_WATER_Y,
        .focalPrimary = {94.15f, 150.0f},
        .focalSecondary = {SONG_QUAO_LAKE_CENTER_X, SONG_QUAO_LAKE_CENTER_Z},
        .basinRefPoint = {95.0f, 150.0f},
        .flowerClusters = SONG_QUAO_FLOWER_CLUSTERS,
        .flowerClusterCount = SONG_QUAO_FLOWER_CLUSTER_COUNT,
        .flowerSeed = 0x9371a5u,
        .flowerMinY = -0.65f, .flowerMinNormalY = 0.62f, .flowerMinShore = 0.20f, .flowerMinRockSupp = 0.65f,
        .reedMinWaterClearance = 0.005f, .reedMaxWaterClearance = 0.34f,
        .reedMinWetAlpha = 82, .reedMaxWetClearance = 0.46f, .reedMinClusterDist = 0.085f,
        .pampasClearingRadius = 11.5f,
        .shrubMaxCountMoba = 180, .shrubMaxCountOw = 720,
        .shrubMargin = 14.0f, .shrubMinSpacing = 2.60f, .shrubSeed = 0x5A8811u, .shrubMinShore = 0.85f,
        .allowLayeredEcologyEnv = true,
        .layeredEcologyEnvVar = "WUXING_SONGQUAO_ECOLOGY",
        .style = {
            .wildflowers = {
                .seed = 0x9371a5u,
                .species = {MAP_FLOWER_SPECIES_TUYET_LIEN, MAP_FLOWER_SPECIES_DAO_THAO,
                            MAP_FLOWER_SPECIES_LINH_DANG, MAP_FLOWER_SPECIES_KIM_CUC},
            },
            .grassRootColor = {35, 54, 20, 255},
            .grassTipColor = {98, 132, 62, 255},
            .bladesPerClump = 6,
            .bladeSegments = 4,
            .bladeWidthScale = 0.13f,
            .lodDistance = 36.0f,
            .midLodDistance = 24.0f,
            .drawDistance = 122.0f,
            .shadowDistance = 24.0f,
            .fullCurveDistance = 8.5f,
            .packedAtlas = true,
            .noFocalLod = true,
            .grassState = MAP_GRASS_STATE_LUSH,
            .reedRootColor = {22, 36, 16, 255},
            .reedTipColor = {104, 138, 58, 255},
            .botanicalVariation = 1.0f,
            .pampasRootColor = {28, 38, 18, 255},
            .pampasTipColor = {176, 178, 122, 255},
            .enableCoLauPlumes = true,
            .coLauOnReeds = true,
            .coLauPlumeDensity = 0.92f,
            .coLauPlumeTint = {238, 239, 233, 255},
            .shrubDrawDistance = 95.0f,
            .minBladeHeight = 0.24f, .maxBladeHeight = 0.76f,
            .minBladeWidth = 0.013f, .maxBladeWidth = 0.0205f,
            .clumpHeightVariation = 1.08f,
        },
    },

    .shadowFocusRadius = 18.0f, .shadowSnapStep = 2.0f, .shadowHystXZ = 1.50f, .shadowHystY = 0.50f,
    .staticShadowRadiusMoba = 96.0f, .staticShadowRadiusOw = 140.0f,
};

void ResolveCollisionSongQuaoMap(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    MapWorld_ResolveCollision(&s_world, pos, agentRadius, stepHeight, inOutGroundY);
}

void InitSongQuaoMap(void)
{
    MapWorld_Init(&s_world, &kSongQuaoConfig);
    MapManager_RegisterCollisionHooks("SONG_QUAO", ResolveCollisionSongQuaoMap);
}

void DrawSongQuaoMap(void) { MapWorld_Draw(&s_world); }
void DrawTransparentSongQuaoMap(void) { MapWorld_DrawTransparent(&s_world); }
void UpdateSongQuaoMap(float dt) { MapWorld_Update(&s_world, dt); }
void UnloadSongQuaoMap(void) { MapWorld_Unload(&s_world); }
float GetGroundHeightSongQuaoMap(float x, float z) { return MapWorld_GetGroundHeight(&s_world, x, z); }
bool SampleGroundSurfaceSongQuaoMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal) { return MapWorld_SampleGroundSurface(&s_world, x, z, outPosition, outNormal); }
bool GetWaterInfoSongQuaoMap(float x, float z, float *outSurfaceY, float *outWaterDepth) { return MapWorld_GetWaterInfo(&s_world, x, z, outSurfaceY, outWaterDepth); }
void SetWaterInteractorSongQuaoMap(Vector3 position, Vector3 velocity, float radius) { MapWorld_SetWaterInteractor(&s_world, position, velocity, radius); }
void AddWaterRippleSongQuaoMap(Vector3 position, float radius, float intensity) { MapWorld_AddWaterRipple(&s_world, position, radius, intensity); }
void SetRainSongQuaoMap(float intensity) { MapWorld_SetRain(&s_world, intensity); }
