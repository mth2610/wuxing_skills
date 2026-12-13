#include "maps/worlds/ninh_thuan/ninh_thuan.h"
#include "assets/maps/ninh_thuan/ninh_thuan_generated_meta.h"
#include "maps/worlds/ninh_thuan/ninh_thuan_rocks_generated.h"
#include "maps/toolkit/map_world.h"

#define NINH_THUAN_SEA_Y (-1.35f)

static MapWorldRuntime s_world = {0};

static const MapZone kNinhThuanZones[] = {
    {.center = {NINH_THUAN_LAKE_CENTER_X, 0.0f, NINH_THUAN_LAKE_CENTER_Z}, .radius = 22.0f, .type = NAT_RIVER},
    {.center = {135.0f, 0.0f, 195.0f}, .radius = 32.0f, .type = NAT_DESERT_ZONE},
    {.center = {94.10f, 0.0f, 150.0f}, .radius = 45.0f, .type = NAT_DESERT_ZONE},
    {.center = {65.0f, 0.0f, 95.0f}, .radius = 40.0f, .type = NAT_DESERT_ZONE},
};

static const LocalFogVolume kNinhThuanDust[] = {
    {.shape = FOG_SHAPE_CYLINDER, .position = {94.1f, 0.45f, 150.0f}, .extents = {18.0f, 0.70f, 16.0f}, .color = {242, 212, 172, 255}, .density = 0.14f, .edgeSoftness = 0.92f, .driftVelocity = {0.85f, 0.0f, 0.48f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {NINH_THUAN_LAKE_CENTER_X, 0.45f, NINH_THUAN_LAKE_CENTER_Z}, .extents = {16.0f, 0.55f, 14.0f}, .color = {236, 228, 198, 255}, .density = 0.14f, .edgeSoftness = 0.92f, .driftVelocity = {0.60f, 0.0f, 0.35f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {135.0f, 0.45f, 195.0f}, .extents = {16.0f, 0.65f, 16.0f}, .color = {240, 210, 168, 255}, .density = 0.12f, .edgeSoftness = 0.92f, .driftVelocity = {0.75f, 0.0f, 0.40f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {65.0f, 0.55f, 95.0f}, .extents = {18.0f, 0.75f, 18.0f}, .color = {236, 196, 154, 255}, .density = 0.15f, .edgeSoftness = 0.92f, .driftVelocity = {0.90f, 0.0f, 0.50f}, .active = true},
};

static const EnvLightingPreset kNinhThuanToD[5] = {
    {
        .ambientColor = {112, 120, 138, 255},
        .sunColor = {255, 206, 148, 255},
        .sunDirection = {0.82f, -0.30f, -0.49f},
        .shadowColor = {66, 74, 106, 155},
        .fog = {.enabled = true, .color = {238, 214, 182, 255}, .start = 42.0f, .end = 240.0f, .density = 0.0042f},
        .atmosphere = {
            .color = {238, 214, 182, 255}, .start = 42.0f, .end = 240.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0092f, 0.0148f, 0.0255f}, .mieScattering = 0.0052f, .mieAnisotropy = 0.78f, .multipleScatteringAmp = 2.1f},
            .density = {.baseDensity = 0.0042f, .heightFalloff = 0.22f, .baseAltitude = -6.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {124, 134, 152, 255},
        .sunColor = {255, 240, 208, 255},
        .sunDirection = {0.34f, -0.88f, -0.33f},
        .shadowColor = {72, 82, 114, 155},
        .fog = {.enabled = true, .color = {236, 224, 204, 255}, .start = 48.0f, .end = 260.0f, .density = 0.0034f},
        .atmosphere = {
            .color = {236, 224, 204, 255}, .start = 48.0f, .end = 260.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0082f, 0.0138f, 0.0240f}, .mieScattering = 0.0038f, .mieAnisotropy = 0.76f, .multipleScatteringAmp = 1.9f},
            .density = {.baseDensity = 0.0034f, .heightFalloff = 0.20f, .baseAltitude = -6.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {114, 124, 144, 255},
        .sunColor = {255, 218, 166, 255},
        .sunDirection = {0.74f, -0.42f, -0.52f},
        .shadowColor = {64, 74, 108, 165},
        .fog = {.enabled = true, .color = {240, 216, 184, 255}, .start = 42.0f, .end = 235.0f, .density = 0.0028f},
        .atmosphere = {
            .color = {240, 216, 184, 255}, .start = 42.0f, .end = 235.0f, .enabled = false,
            .optics = {.rayleighLMS = {0.0088f, 0.0145f, 0.0250f}, .mieScattering = 0.0052f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.0f},
            .density = {.baseDensity = 0.0028f, .heightFalloff = 0.45f, .baseAltitude = -2.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {94, 98, 124, 255},
        .sunColor = {255, 168, 108, 255},
        .sunDirection = {-0.84f, -0.24f, -0.49f},
        .shadowColor = {60, 66, 98, 150},
        .fog = {.enabled = true, .color = {242, 198, 166, 255}, .start = 36.0f, .end = 220.0f, .density = 0.0048f},
        .atmosphere = {
            .color = {242, 198, 166, 255}, .start = 36.0f, .end = 220.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0110f, 0.0168f, 0.0290f}, .mieScattering = 0.0060f, .mieAnisotropy = 0.82f, .multipleScatteringAmp = 2.3f},
            .density = {.baseDensity = 0.0048f, .heightFalloff = 0.22f, .baseAltitude = -6.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {18, 28, 58, 255},
        .sunColor = {165, 195, 250, 255},
        .sunDirection = {0.52f, -0.44f, -0.73f},
        .shadowColor = {4, 7, 18, 215},
        .fog = {.enabled = true, .color = {12, 18, 42, 255}, .start = 32.0f, .end = 215.0f, .density = 0.0062f},
        .atmosphere = {
            .color = {12, 18, 42, 255}, .start = 32.0f, .end = 215.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0042f, 0.0078f, 0.0195f}, .mieScattering = 0.0045f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 1.75f},
            .density = {.baseDensity = 0.0048f, .heightFalloff = 0.24f, .baseAltitude = -6.0f, .enableSigmoidLayer = false},
        },
    },
};
static const float kNinhThuanTimes[5] = {0.25f, 0.50f, 0.64f, 0.7708f, 0.92f};

static bool NinhThuanCustomizeTree(MapTreePlacement *item, Vector3 groundPos,
                                   float u0, float u1, float u2, void *ctx)
{
    (void)groundPos;
    (void)ctx;
    const bool isDeadSnag = (u2 > 0.72f);
    item->archetype = isDeadSnag
        ? ((u0 > 0.5f) ? MAP_TREE_ANCIENT_PINE : MAP_TREE_MEADOW_OAK)
        : MAP_TREE_ARID_ACACIA;
    item->dryness = isDeadSnag ? (0.94f + u1 * 0.06f) : (0.28f + u2 * 0.52f);
    item->canopyTint = (Color){234, 224, 186, 255};
    return true;
}

static const MapWorldConfig kNinhThuanConfig = {
    .mapId = "NINH_THUAN",
    .baseWidth = NINH_THUAN_MAP_WIDTH,
    .baseDepth = NINH_THUAN_MAP_DEPTH,
    .baseHeightRange = NINH_THUAN_HEIGHT_RANGE,
    .baseCliffDepth = NINH_THUAN_CLIFF_DEPTH,
    .spawnPoint = {160.0f, 222.0f},
    .arenaCenter = {94.15f, 150.0f},
    .arenaRadius = 135.0f,
    .playMinX = 6.0f, .playMaxX = 182.0f, .playMinZ = 6.0f, .playMaxZ = 294.0f,
    .floraWindowFocus = {160.0f, 222.0f},
    .floraWindowAtCenterInMoba = true,

    .zones = kNinhThuanZones,
    .zoneCount = (int)(sizeof(kNinhThuanZones) / sizeof(kNinhThuanZones[0])),

    .wind = {
        .baseDirection = {3.85f, 0.0f, 2.15f},
        .gustAmplitude = 1.75f, .noiseScale = 0.065f, .noiseSpeed = 1.85f,
        .terrainLiftK = 1.35f, .heightGradientK = 0.80f,
    },
    .enableRainToggle = true,

    .gradeLutPath = "assets/maps/ninh_thuan/ninh_thuan_grade.png",
    .todPresets = kNinhThuanToD, .todTimes = kNinhThuanTimes, .todCount = 5, .defaultTod = 0.64f,
    .ambientColor = {114, 124, 144, 255},
    .sunColor = {255, 218, 166, 255},
    .sunDirection = {0.74f, -0.42f, -0.52f},
    .sunIntensity = 1.72f,
    .shadowColor = {64, 74, 108, 165},
    .postProfile = {
        .enabled = true, .exposure = 1.02f, .contrast = 1.10f, .saturation = 1.01f,
        .bloomIntensity = 0.17f, .shadowTint = {0.86f, 0.92f, 1.08f},
        .highlightTint = {1.08f, 0.99f, 0.89f}, .bloomThreshold = 1.10f, .bloomKnee = 0.42f,
    },
    .atmosphere = {
        .color = {240, 216, 184, 255}, .start = 42.0f, .end = 235.0f, .enabled = false,
        .optics = {.rayleighLMS = {0.0088f, 0.0145f, 0.0250f}, .mieScattering = 0.0052f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.0f},
        .density = {.baseDensity = 0.0028f, .heightFalloff = 0.45f, .baseAltitude = -2.0f, .enableSigmoidLayer = false},
    },
    .applyAtmosphereOnDay = true,
    .godRayIntensity = 0.95f,
    .distantFogCoverage = 0.40f,
    .useAtmoParticles = true,
    .atmoParticleMode = ATMO_MODE_DESERT_DUST,
    .atmoBoxExtents = {28.0f, 1.8f, 28.0f},
    .atmoParticleCount = 360,
    .atmoParticleColor = {248, 220, 174, 255},
    .cloudShadow = {
        .enabled = true, .strength = 0.22f, .worldSize = 160.0f, .planeHeight = 90.0f,
        .coverage = 0.36f, .softness = 0.34f, .windSpeedScale = 0.85f,
    },

    .mistVolumes = kNinhThuanDust,
    .mistVolumeCount = (int)(sizeof(kNinhThuanDust) / sizeof(kNinhThuanDust[0])),
    .mistScalePositions = true,
    .mistAutoSeatGround = true,
    .mistGroundOffsetY = 0.45f,
    .mistExtentScaleFactor = 0.65f,

    .hasBiomeProfile = true,
    .biomeProfile = {
        .aridFactor = 1.0f, .strataStrength = 0.50f,
        .grusColor = {0.68f, 0.56f, 0.42f}, .hardpanColor = {0.54f, 0.41f, 0.30f},
        .lichenColor = {0.58f, 0.42f, 0.22f},
    },
    .aridMode = 1.0f,
    .grassState = MAP_GRASS_STATE_DRY,
    .overrideGrassDryness = true,
    .grassDryness = 0.88f,

    .heightfieldPath = "assets/maps/ninh_thuan/ninh_thuan_heightfield.png",
    .heightfieldOwPath = "assets/maps/ninh_thuan/ninh_thuan_heightfield_ow.png",
    .splatPath = "assets/maps/ninh_thuan/ninh_thuan_ecology_splat.png",
    .waterHeightPath = "assets/maps/ninh_thuan/ninh_thuan_water_height.png",
    .habitatPath = "assets/maps/ninh_thuan/ninh_thuan_habitat.png",
    .habitatDistPath = "assets/maps/ninh_thuan/ninh_thuan_habitat_distance.png",
    .groundTileSize = 3.6f,
    .groundTint = {204, 186, 154, 255},
    .groundDiffuseA = "assets/textures/dirt_diffuse.png",
    .groundDiffuseB = "assets/textures/dirt_diffuse.png",
    .groundMaterialA = "assets/textures/dirt_material.png",
    .groundMaterialB = "assets/textures/dirt_material.png",
    .groundReliefPath = "assets/maps/ninh_thuan/ninh_thuan_relief.png",
    .groundDebrisMapPath = "assets/maps/ninh_thuan/ninh_thuan_debris_map.png",
    .groundRockDiffuse = "assets/textures/rocks/granite_diffuse.png",
    .groundRockNormal = "assets/textures/rocks/granite_normal.png",

    .enableCliffSkirt = true, .cliffTopOffsetY = -0.45f, .cliffBottomY = -26.0f,
    .hasCoastalSea = true, .seaY = NINH_THUAN_SEA_Y,
    .coastalSeaConfig = {
        .ecosystem = WATER_ECO_CUSTOM, .waveHeight = 0.28f, .waveScale = 0.45f, .waveSpeed = 1.20f,
        .flowVelocity = {0.20f, 0.14f}, .detailScale = 0.24f, .detailStrength = 0.42f, .maxDepth = 4.2f,
        .absorption = {0.58f, 0.15f, 0.06f}, .scatterColor = {0.06f, 0.52f, 0.50f}, .scatterCoeff = 0.48f,
        .causticsStrength = 0.42f, .causticsScale = 1.45f, .foamThreshold = 0.28f,
        .deepColor = {6, 44, 74, 255}, .shallowColor = {26, 158, 152, 235}, .foamColor = {250, 248, 242, 235},
    },
    .terrainWaterMeshPath = "assets/maps/ninh_thuan/ninh_thuan_water.obj",
    .terrainWaterConfig = {
        .ecosystem = WATER_ECO_CUSTOM,
        .center = {NINH_THUAN_LAKE_CENTER_X, 0.0f, NINH_THUAN_LAKE_CENTER_Z},
        .radiusX = NINH_THUAN_LAKE_RADIUS_X, .radiusZ = NINH_THUAN_LAKE_RADIUS_Z,
        .waveHeight = 0.008f, .waveScale = 1.15f, .waveSpeed = 0.45f,
        .flowVelocity = {0.06f, 0.08f}, .detailScale = 0.18f, .detailStrength = 0.10f, .maxDepth = 1.65f,
        .absorption = {0.50f, 0.14f, 0.08f}, .scatterColor = {0.10f, 0.42f, 0.36f}, .scatterCoeff = 0.30f,
        .causticsStrength = 0.42f, .causticsScale = 2.20f, .foamThreshold = 0.085f,
        .deepColor = {10, 38, 42, 236}, .shallowColor = {42, 102, 88, 96}, .foamColor = {245, 240, 224, 200},
    },

    .rockDiffuse = "assets/textures/rocks/granite_diffuse.png",
    .rockNormal = "assets/textures/rocks/granite_normal.png",
    .rockRoughness = "assets/textures/rocks/granite_roughness.png",
    .rockItems = NINH_THUAN_ROCK_ITEMS,
    .rockCount = NINH_THUAN_ROCK_COUNT,
    .rockScale = {
        .radiusScaleFactor = 0.52f, .heightScaleFactor = 0.25f,
        .seatingMode = MAP_ROCK_SEATING_STACKED_TORS,
    },

    .debrisStyle = MAP_DEBRIS_ARID,
    .debrisScatterChips = true,
    .debrisDrawDistanceMax = 75.0f,
    .debrisInteractive = true,
    .debrisHasRandomScatter = true,
    .debrisRandomCapMoba = 1500,
    .debrisRandomCapOw = 3800,
    .debrisRandomScatter = {
        .type = MAP_DEBRIS_PEBBLE, .margin = 22.0f, .minGroundY = 0.25f, .minNormalY = 0.72f,
        .scaleMin = 0.57f, .scaleMax = 1.67f,
        .colorA = {186, 139, 90, 255}, .colorB = {125, 88, 61, 255},
        .seed = 2891336453u,
    },

    .hasProceduralTrees = true,
    .proceduralTreeMaxCount = 44,
    .proceduralTrees = {
        .margin = 18.0f, .arenaClearRadius = 15.0f, .minGroundY = 1.2f, .minNormalY = 0.80f,
        .minTreeSpacing = 9.5f, .rockClearPadding = 1.6f, .maxAttempts = 640, .seed = 0x91E43Bu,
        .scaleXZMin = 0.90f, .scaleXZRange = 0.42f, .scaleYMin = 0.88f, .scaleYRange = 0.36f,
        .customizeFn = NinhThuanCustomizeTree,
    },
    .treeDrawDistanceBase = 150.0f, .treeDrawDistanceMax = 210.0f, .treeSnowCoverage = -1.0f,

    .floraMode = MAP_WORLD_FLORA_ISLAND,
    .islandShrubCountMoba = 180,
    .islandShrubCountOw = 520,
    .rockShelter = {
        .enabled = true, .shelterRadius = 3.4f, .clearPadding = 0.05f,
        .oasisCenter = {NINH_THUAN_LAKE_CENTER_X, NINH_THUAN_LAKE_CENTER_Z},
        .oasisInnerRadius = 12.0f, .oasisOuterRadius = 24.0f, .strength = 0.65f,
    },
    .islandFlora = {
        .waterCenter = {NINH_THUAN_LAKE_CENTER_X, NINH_THUAN_LAKE_CENTER_Z},
        .margin = 12.0f, .seed = 90421u, .fertility = 0.14f,
        .minGroundY = 0.15f, .minNormalY = 0.72f, .flowerMinY = 0.15f, .flowerMinNormalY = 0.74f,
        .shrubs = {.minSpacing = 2.60f, .seed = 0xD35E27u, .aridWeight = 1.0f},
        .reeds = {.span = {30.0f, 30.0f}, .bankProbe = 1.5f, .minHeight = 0.92f, .seed = 0x541923u},
        .style = {
            .grassRootColor = {112, 82, 48, 255},
            .grassTipColor = {224, 192, 122, 255},
            .shadowDistance = 24.0f,
            .grassState = MAP_GRASS_STATE_DRY,
            .dryness = 0.84f,
            .reedRootColor = {38, 62, 26, 255},
            .reedTipColor = {138, 156, 74, 255},
            .botanicalVariation = 1.0f,
            .enableCoLauPlumes = true,
            .coLauOnReeds = true,
            .coLauPlumeDensity = 0.88f,
            .coLauPlumeTint = {240, 224, 186, 255},
            .grassGrowthForm = MAP_MEADOW_GROWTH_XERIC_TUSSOCK,
            .shrubDrawDistance = 105.0f,
            .minBladeHeight = 0.14f, .maxBladeHeight = 0.64f,
            .minBladeWidth = 0.0085f, .maxBladeWidth = 0.017f,
            .clumpHeightVariation = 1.05f,
            .wildflowers = {
                .seed = 0xD35F10u,
                .species = {MAP_FLOWER_SPECIES_SA_LIEN, MAP_FLOWER_SPECIES_HOANG_THU,
                            MAP_FLOWER_SPECIES_SA_LIEN, MAP_FLOWER_SPECIES_HOANG_THU},
            },
        },
    },

    .shadowFocusRadius = 22.0f, .shadowSnapStep = 0.25f, .shadowHystXZ = 0.50f, .shadowHystY = 0.50f,
    .staticShadowRadiusMoba = 155.0f, .staticShadowRadiusOw = 140.0f,
};

void ResolveCollisionNinhThuanMap(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    MapWorld_ResolveCollision(&s_world, pos, agentRadius, stepHeight, inOutGroundY);
}

void InitNinhThuanMap(void)
{
    MapWorld_Init(&s_world, &kNinhThuanConfig);
    MapManager_RegisterCollisionHooks("NINH_THUAN", ResolveCollisionNinhThuanMap);
}

void DrawNinhThuanMap(void) { MapWorld_Draw(&s_world); }
void DrawTransparentNinhThuanMap(void) { MapWorld_DrawTransparent(&s_world); }
void UpdateNinhThuanMap(float dt) { MapWorld_Update(&s_world, dt); }
void UnloadNinhThuanMap(void) { MapWorld_Unload(&s_world); }
float GetGroundHeightNinhThuanMap(float x, float z) { return MapWorld_GetGroundHeight(&s_world, x, z); }
bool SampleGroundSurfaceNinhThuanMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal) { return MapWorld_SampleGroundSurface(&s_world, x, z, outPosition, outNormal); }
bool GetWaterInfoNinhThuanMap(float x, float z, float *outSurfaceY, float *outWaterDepth) { return MapWorld_GetWaterInfo(&s_world, x, z, outSurfaceY, outWaterDepth); }
void SetWaterInteractorNinhThuanMap(Vector3 position, Vector3 velocity, float radius) { MapWorld_SetWaterInteractor(&s_world, position, velocity, radius); }
void AddWaterRippleNinhThuanMap(Vector3 position, float radius, float intensity) { MapWorld_AddWaterRipple(&s_world, position, radius, intensity); }
void SetRainNinhThuanMap(float intensity) { MapWorld_SetRain(&s_world, intensity); }
