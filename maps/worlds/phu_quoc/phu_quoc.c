#include "maps/worlds/phu_quoc/phu_quoc.h"
#include "assets/maps/phu_quoc/phu_quoc_generated_meta.h"
#include "maps/worlds/phu_quoc/phu_quoc_rocks_generated.h"
#include "maps/toolkit/map_world.h"

#define PHU_QUOC_SEA_Y (-1.30f)

static MapWorldRuntime s_world = {0};

static const MapZone kPhuQuocZones[] = {
    {.center = {PHU_QUOC_ARENA_X, 0.0f, PHU_QUOC_ARENA_Z}, .radius = 28.0f, .type = NAT_DESERT_ZONE},
    {.center = {PHU_QUOC_LAKE_X, 0.0f, PHU_QUOC_LAKE_Z}, .radius = 26.0f, .type = NAT_RIVER},
    {.center = {PHU_QUOC_PORTAL_X, 0.0f, PHU_QUOC_PORTAL_Z}, .radius = 24.0f, .type = NAT_DESERT_ZONE},
};

static const LocalFogVolume kPhuQuocMist[] = {
    {.shape = FOG_SHAPE_CYLINDER, .position = {PHU_QUOC_LAKE_X, 0.55f, PHU_QUOC_LAKE_Z}, .extents = {18.0f, 0.90f, 16.0f}, .color = {224, 218, 198, 255}, .density = 0.14f, .edgeSoftness = 0.92f, .driftVelocity = {0.35f, 0.0f, 0.22f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {PHU_QUOC_TARN_X, 0.60f, PHU_QUOC_TARN_Z}, .extents = {14.0f, 1.00f, 14.0f}, .color = {216, 224, 236, 255}, .density = 0.14f, .edgeSoftness = 0.92f, .driftVelocity = {0.30f, 0.0f, 0.20f}, .active = true},
    {.shape = FOG_SHAPE_CYLINDER, .position = {PHU_QUOC_PORTAL_X, 0.60f, PHU_QUOC_PORTAL_Z}, .extents = {13.0f, 0.85f, 13.0f}, .color = {232, 222, 192, 255}, .density = 0.11f, .edgeSoftness = 0.94f, .driftVelocity = {0.38f, 0.0f, 0.24f}, .active = true},
};

static const EnvLightingPreset kPhuQuocToD[5] = {
    {
        .ambientColor = {84, 96, 118, 255},
        .sunColor = {255, 214, 158, 255},
        .sunDirection = {0.78f, -0.30f, -0.55f},
        .shadowColor = {38, 46, 68, 165},
        .fog = {.enabled = true, .color = {182, 192, 208, 255}, .start = 34.0f, .end = 225.0f, .density = 0.0044f},
        .atmosphere = {
            .color = {182, 192, 208, 255}, .start = 34.0f, .end = 225.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0092f, 0.0135f, 0.0235f}, .mieScattering = 0.0048f, .mieAnisotropy = 0.78f, .multipleScatteringAmp = 2.0f},
            .density = {.baseDensity = 0.0044f, .heightFalloff = 0.24f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {98, 112, 134, 255},
        .sunColor = {255, 242, 216, 255},
        .sunDirection = {0.32f, -0.88f, -0.35f},
        .shadowColor = {44, 54, 78, 160},
        .fog = {.enabled = true, .color = {196, 206, 220, 255}, .start = 40.0f, .end = 245.0f, .density = 0.0036f},
        .atmosphere = {
            .color = {196, 206, 220, 255}, .start = 40.0f, .end = 245.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0082f, 0.0128f, 0.0225f}, .mieScattering = 0.0038f, .mieAnisotropy = 0.76f, .multipleScatteringAmp = 1.9f},
            .density = {.baseDensity = 0.0036f, .heightFalloff = 0.22f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {88, 98, 120, 255},
        .sunColor = {255, 216, 152, 255},
        .sunDirection = {0.72f, -0.38f, -0.58f},
        .shadowColor = {38, 44, 68, 170},
        .fog = {.enabled = true, .color = {194, 198, 210, 255}, .start = 32.0f, .end = 220.0f, .density = 0.0042f},
        .atmosphere = {
            .color = {194, 198, 210, 255}, .start = 32.0f, .end = 220.0f, .enabled = false,
            .optics = {.rayleighLMS = {0.0094f, 0.0138f, 0.0235f}, .mieScattering = 0.0052f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.1f},
            .density = {.baseDensity = 0.0042f, .heightFalloff = 0.26f, .baseAltitude = -2.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {72, 80, 106, 255},
        .sunColor = {255, 172, 114, 255},
        .sunDirection = {-0.82f, -0.24f, -0.52f},
        .shadowColor = {32, 38, 62, 175},
        .fog = {.enabled = true, .color = {178, 172, 184, 255}, .start = 28.0f, .end = 205.0f, .density = 0.0052f},
        .atmosphere = {
            .color = {178, 172, 184, 255}, .start = 28.0f, .end = 205.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0108f, 0.0148f, 0.0250f}, .mieScattering = 0.0058f, .mieAnisotropy = 0.82f, .multipleScatteringAmp = 2.2f},
            .density = {.baseDensity = 0.0052f, .heightFalloff = 0.24f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {26, 36, 62, 255},
        .sunColor = {206, 220, 246, 255},
        .sunDirection = {0.50f, -0.46f, -0.73f},
        .shadowColor = {10, 14, 28, 210},
        .fog = {.enabled = true, .color = {24, 32, 52, 255}, .start = 26.0f, .end = 200.0f, .density = 0.0058f},
        .atmosphere = {
            .color = {24, 32, 52, 255}, .start = 26.0f, .end = 200.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0052f, 0.0080f, 0.0185f}, .mieScattering = 0.0044f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 1.85f},
            .density = {.baseDensity = 0.0050f, .heightFalloff = 0.24f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
};
static const float kPhuQuocTimes[5] = {0.26f, 0.50f, 0.66f, 0.77f, 0.92f};

static bool PhuQuocCustomizeTree(MapTreePlacement *item, Vector3 groundPos,
                                 float u0, float u1, float u2, void *ctx)
{
    (void)groundPos;
    (void)ctx;
    if (u2 < 0.45f) {
        item->archetype = MAP_TREE_COASTAL_PINE;
        item->dryness = 0.14f + u0 * 0.34f;
        item->canopyTint = (Color){222, 234, 198, 255};
    } else if (u2 < 0.80f) {
        item->archetype = MAP_TREE_MEADOW_BIRCH;
        item->dryness = 0.32f + u1 * 0.30f;
        item->canopyTint = (Color){248, 224, 158, 255};
    } else {
        item->archetype = MAP_TREE_MEADOW_OAK;
        item->dryness = 0.92f + u0 * 0.08f;
        item->canopyTint = (Color){224, 214, 188, 255};
    }
    return true;
}

static const MapWorldConfig kPhuQuocConfig = {
    .mapId = "PHU_QUOC",
    .baseWidth = PHU_QUOC_MAP_WIDTH,
    .baseDepth = PHU_QUOC_MAP_DEPTH,
    .baseHeightRange = PHU_QUOC_HEIGHT_RANGE,
    .baseCliffDepth = PHU_QUOC_CLIFF_DEPTH,
    .spawnPoint = {101.0f, 144.0f},
    .arenaCenter = {101.0f, 144.0f},
    .arenaRadius = 140.0f,
    .playMinX = 8.0f, .playMaxX = 221.0f, .playMinZ = 8.0f, .playMaxZ = 292.0f,
    .floraWindowFocus = {PHU_QUOC_ARENA_X, PHU_QUOC_ARENA_Z},

    .zones = kPhuQuocZones,
    .zoneCount = (int)(sizeof(kPhuQuocZones) / sizeof(kPhuQuocZones[0])),

    .wind = {
        .baseDirection = {3.20f, 0.0f, -1.85f},
        .gustAmplitude = 1.60f, .noiseScale = 0.064f, .noiseSpeed = 1.85f,
        .terrainLiftK = 1.45f, .heightGradientK = 0.85f,
    },
    .enableRainToggle = true,

    .gradeLutPath = "assets/maps/phu_quoc/phu_quoc_grade.png",
    .todPresets = kPhuQuocToD, .todTimes = kPhuQuocTimes, .todCount = 5, .defaultTod = 0.66f,
    .ambientColor = {88, 98, 120, 255},
    .sunColor = {255, 216, 152, 255},
    .sunDirection = {0.72f, -0.38f, -0.58f},
    .sunIntensity = 1.85f,
    .shadowColor = {38, 44, 68, 170},
    .postProfile = {
        .enabled = true, .exposure = 1.02f, .contrast = 1.12f, .saturation = 1.06f,
        .bloomIntensity = 0.20f, .shadowTint = {0.86f, 0.90f, 1.06f},
        .highlightTint = {1.08f, 1.00f, 0.88f}, .bloomThreshold = 1.22f, .bloomKnee = 0.44f,
    },
    .atmosphere = {
        .color = {194, 198, 210, 255}, .start = 32.0f, .end = 220.0f, .enabled = false,
        .optics = {.rayleighLMS = {0.0094f, 0.0138f, 0.0235f}, .mieScattering = 0.0052f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.1f},
        .density = {.baseDensity = 0.0042f, .heightFalloff = 0.26f, .baseAltitude = -2.0f, .enableSigmoidLayer = false},
    },
    .applyAtmosphereOnDay = true,
    .godRayIntensity = 1.05f,
    .distantFogCoverage = 0.55f,
    .useAtmoParticles = true,
    .atmoCenterAtFloraFocus = true,
    .atmoParticleMode = ATMO_MODE_SPIRIT_SPARKS,
    .atmoBoxExtents = {32.0f, 4.5f, 32.0f},
    .atmoParticleCount = 360,
    .atmoParticleColor = {255, 224, 152, 255},
    .cloudShadow = {
        .enabled = true, .strength = 0.24f, .worldSize = 160.0f, .planeHeight = 88.0f,
        .coverage = 0.36f, .softness = 0.34f, .windSpeedScale = 0.85f,
    },

    .mistVolumes = kPhuQuocMist,
    .mistVolumeCount = (int)(sizeof(kPhuQuocMist) / sizeof(kPhuQuocMist[0])),
    .mistScalePositions = true,
    .mistAutoSeatGround = true,
    .mistGroundOffsetY = 0.60f,
    .mistExtentScaleFactor = 0.65f,

    .hasBiomeProfile = true,
    .biomeProfile = {
        .strataStrength = 0.32f,
        .grusColor = {0.58f, 0.54f, 0.46f}, .hardpanColor = {0.36f, 0.34f, 0.32f},
        .lichenColor = {0.64f, 0.56f, 0.28f}, .ashColor = {0.16f, 0.15f, 0.16f},
        .scoriaColor = {0.34f, 0.14f, 0.10f}, .sulfurColor = {0.62f, 0.50f, 0.16f},
        .snowColor = {0.88f, 0.92f, 0.97f}, .permafrostColor = {0.22f, 0.26f, 0.32f},
        .glacialIceColor = {0.36f, 0.72f, 0.86f},
        .metallicFactor = 1.0f, .oreVeinStrength = 1.35f,
        .goldVeinColor = {1.00f, 0.78f, 0.24f}, .silverVeinColor = {0.92f, 0.95f, 0.99f},
        .ironSlateColor = {0.22f, 0.24f, 0.28f},
    },
    .metallicMode = 1.0f,
    .grassState = MAP_GRASS_STATE_DRY,
    .overrideGrassDryness = true,
    .grassDryness = 0.72f,

    .heightfieldPath = "assets/maps/phu_quoc/phu_quoc_heightfield.png",
    .heightfieldOwPath = "assets/maps/phu_quoc/phu_quoc_heightfield_ow.png",
    .splatPath = "assets/maps/phu_quoc/phu_quoc_ecology_splat.png",
    .waterHeightPath = "assets/maps/phu_quoc/phu_quoc_water_height.png",
    .habitatPath = "assets/maps/phu_quoc/phu_quoc_habitat.png",
    .habitatDistPath = "assets/maps/phu_quoc/phu_quoc_habitat_distance.png",
    .groundTileSize = 36.0f,
    .groundTint = {206, 202, 194, 255},
    .groundDiffuseA = "assets/maps/phu_quoc/textures/auriferous_quartz_diffuse.png",
    .groundDiffuseB = "assets/maps/phu_quoc/textures/argentite_slate_diffuse.png",
    .groundMaterialA = "assets/maps/phu_quoc/textures/auriferous_quartz_material.png",
    .groundMaterialB = "assets/maps/phu_quoc/textures/argentite_slate_material.png",
    .groundReliefPath = "assets/maps/phu_quoc/phu_quoc_relief.png",
    .groundDebrisMapPath = "assets/maps/phu_quoc/phu_quoc_debris_map.png",
    .groundRockDiffuse = "assets/textures/rocks/granite_diffuse.png",
    .groundRockNormal = "assets/textures/rocks/granite_normal.png",

    .enableCliffSkirt = true, .cliffTopOffsetY = -0.45f, .cliffBottomY = -26.0f,
    .hasCoastalSea = true, .seaY = PHU_QUOC_SEA_Y,
    .coastalSeaConfig = {
        .ecosystem = WATER_ECO_CUSTOM, .waveHeight = 0.26f, .waveScale = 0.45f, .waveSpeed = 1.15f,
        .flowVelocity = {0.20f, 0.14f}, .detailScale = 0.24f, .detailStrength = 0.40f, .maxDepth = 4.2f,
        .absorption = {0.58f, 0.16f, 0.08f}, .scatterColor = {0.06f, 0.48f, 0.50f}, .scatterCoeff = 0.46f,
        .causticsStrength = 0.40f, .causticsScale = 1.45f, .foamThreshold = 0.28f,
        .deepColor = {6, 40, 68, 255}, .shallowColor = {24, 148, 152, 235}, .foamColor = {248, 246, 240, 235},
    },
    .terrainWaterMeshPath = "assets/maps/phu_quoc/phu_quoc_water.obj",
    .terrainWaterConfig = {
        .ecosystem = WATER_ECO_ALPINE_STREAM,
        .center = {PHU_QUOC_LAKE_X, 0.0f, PHU_QUOC_LAKE_Z},
        .radiusX = PHU_QUOC_LAKE_RX, .radiusZ = PHU_QUOC_LAKE_RZ,
        .waveHeight = 0.012f, .waveScale = 1.25f, .waveSpeed = 0.65f,
        .flowVelocity = {0.18f, 0.14f}, .detailScale = 0.22f, .detailStrength = 0.16f, .maxDepth = 1.80f,
        .absorption = {0.42f, 0.22f, 0.10f}, .scatterColor = {0.14f, 0.48f, 0.44f}, .scatterCoeff = 0.36f,
        .causticsStrength = 0.46f, .causticsScale = 2.00f, .foamThreshold = 0.14f,
        .deepColor = {12, 38, 46, 255}, .shallowColor = {48, 138, 132, 235}, .foamColor = {244, 242, 232, 240},
    },

    .rockDiffuse = "assets/textures/rocks/slate_diffuse.png",
    .rockNormal = "assets/textures/rocks/slate_normal.png",
    .rockRoughness = "assets/textures/rocks/slate_roughness.png",
    .rockItems = PHU_QUOC_ROCK_ITEMS,
    .rockCount = PHU_QUOC_ROCK_COUNT,
    .rockScale = {
        .radiusScaleFactor = 0.35f, .heightScaleFactor = 0.25f,
        .seatingMode = MAP_ROCK_SEATING_ARCH_LINTELS, .archStartIndex = 2, .archEndIndex = 3,
    },
    .oreItems = PHU_QUOC_ORE_ITEMS,
    .oreCount = PHU_QUOC_ORE_COUNT,
    .oreRadiusScaleFactor = 0.30f,
    .oreHeightScaleFactor = 0.22f,

    .debrisItems = PHU_QUOC_DEBRIS_ITEMS,
    .debrisCount = PHU_QUOC_DEBRIS_COUNT,
    .debrisStyle = MAP_DEBRIS_MINERAL,
    .debrisScatterChips = true,
    .debrisDrawDistanceBase = 38.0f,
    .debrisDrawDistanceMax = 75.0f,

    .hasProceduralTrees = true,
    .proceduralTreeMaxCount = 40,
    .proceduralTrees = {
        .margin = 18.0f, .arenaClearRadius = 15.0f, .minGroundY = 1.2f, .minNormalY = 0.78f,
        .minTreeSpacing = 9.0f, .rockClearPadding = 1.5f, .maxAttempts = 620, .seed = 0x3C81B5u,
        .scaleXZMin = 0.92f, .scaleXZRange = 0.40f, .scaleYMin = 0.90f, .scaleYRange = 0.40f,
        .customizeFn = PhuQuocCustomizeTree,
    },
    .treeDrawDistanceBase = 150.0f, .treeDrawDistanceMax = 210.0f, .treeSnowCoverage = -1.0f,

    .floraMode = MAP_WORLD_FLORA_ISLAND,
    .islandShrubCountMoba = 105,
    .islandShrubCountOw = 390,
    .islandFlora = {
        .waterCenter = {PHU_QUOC_LAKE_X, PHU_QUOC_LAKE_Z},
        .margin = 14.0f, .seed = 0x7A4B91u, .fertility = 0.27f,
        .minGroundY = 0.15f, .minNormalY = 0.72f, .flowerMinY = 0.20f, .flowerMinNormalY = 0.78f,
        .shrubs = {.minSpacing = 2.80f, .seed = 0x7A4C01u, .metallicWeight = 1.0f},
        .reeds = {.span = {30.0f, 30.0f}, .bankProbe = 1.6f, .minHeight = 0.88f, .seed = 0x628194u},
        .style = {
            .grassRootColor = {72, 66, 46, 255},
            .grassTipColor = {216, 194, 128, 255},
            .shadowDistance = 22.0f,
            .grassState = MAP_GRASS_STATE_DRY,
            .dryness = 0.72f,
            .reedRootColor = {68, 78, 56, 255},
            .reedTipColor = {218, 224, 214, 255},
            .botanicalVariation = 0.85f,
            .enableCoLauPlumes = true,
            .coLauOnReeds = true,
            .coLauPlumeDensity = 0.85f,
            .coLauPlumeTint = {244, 238, 220, 255},
            .grassGrowthForm = MAP_MEADOW_GROWTH_METALLIC_SEDGE,
            .shrubDrawDistance = 95.0f,
            .minBladeHeight = 0.22f, .maxBladeHeight = 0.66f,
            .minBladeWidth = 0.0125f, .maxBladeWidth = 0.019f,
            .clumpHeightVariation = 1.04f,
            .wildflowers = {
                .seed = 0xC49F12u,
                .species = {MAP_FLOWER_SPECIES_KIM_CUC, MAP_FLOWER_SPECIES_KIM_NGAN,
                            MAP_FLOWER_SPECIES_HOANG_THU, MAP_FLOWER_SPECIES_KIM_CUC},
            },
        },
    },

    .shadowFocusRadius = 22.0f, .shadowSnapStep = 0.25f, .shadowHystXZ = 0.50f, .shadowHystY = 0.50f,
    .staticShadowRadiusMoba = 155.0f, .staticShadowRadiusOw = 140.0f,
};

void ResolveCollisionPhuQuocMap(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    MapWorld_ResolveCollision(&s_world, pos, agentRadius, stepHeight, inOutGroundY);
}

void InitPhuQuocMap(void)
{
    MapWorld_Init(&s_world, &kPhuQuocConfig);
    MapManager_RegisterCollisionHooks("PHU_QUOC", ResolveCollisionPhuQuocMap);
}

void DrawPhuQuocMap(void) { MapWorld_Draw(&s_world); }
void DrawTransparentPhuQuocMap(void) { MapWorld_DrawTransparent(&s_world); }
void UpdatePhuQuocMap(float dt) { MapWorld_Update(&s_world, dt); }
void UnloadPhuQuocMap(void) { MapWorld_Unload(&s_world); }
float GetGroundHeightPhuQuocMap(float x, float z) { return MapWorld_GetGroundHeight(&s_world, x, z); }
bool SampleGroundSurfacePhuQuocMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal) { return MapWorld_SampleGroundSurface(&s_world, x, z, outPosition, outNormal); }
bool GetWaterInfoPhuQuocMap(float x, float z, float *outSurfaceY, float *outWaterDepth) { return MapWorld_GetWaterInfo(&s_world, x, z, outSurfaceY, outWaterDepth); }
void SetWaterInteractorPhuQuocMap(Vector3 position, Vector3 velocity, float radius) { MapWorld_SetWaterInteractor(&s_world, position, velocity, radius); }
void AddWaterRipplePhuQuocMap(Vector3 position, float radius, float intensity) { MapWorld_AddWaterRipple(&s_world, position, radius, intensity); }
