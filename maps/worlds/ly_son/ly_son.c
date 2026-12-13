#include "maps/worlds/ly_son/ly_son.h"
#include "assets/maps/ly_son/ly_son_generated_meta.h"
#include "maps/worlds/ly_son/ly_son_rocks_generated.h"
#include "maps/toolkit/map_world.h"
#include <math.h>

#define LY_SON_SEA_Y (-1.25f)

static MapWorldRuntime s_world = {0};

static const MapZone kLySonZones[] = {
    {.center = {LY_SON_ARENA_X, 0.0f, LY_SON_ARENA_Z}, .radius = 28.0f, .type = NAT_DESERT_ZONE},
    {.center = {LY_SON_CALDERA_X, 0.0f, LY_SON_CALDERA_Z}, .radius = 36.0f, .type = NAT_DESERT_ZONE},
    {.center = {LY_SON_TOVO_X, 0.0f, LY_SON_TOVO_Z}, .radius = 24.0f, .type = NAT_DESERT_ZONE},
};

static const EnvLightingPreset kLySonToD[5] = {
    {
        .ambientColor = {68, 80, 102, 255},
        .sunColor = {255, 160, 106, 255},
        .sunDirection = {0.82f, -0.26f, -0.51f},
        .shadowColor = {24, 28, 42, 175},
        .fog = {.enabled = true, .color = {88, 94, 112, 255}, .start = 26.0f, .end = 185.0f, .density = 0.0068f},
        .atmosphere = {
            .color = {88, 94, 112, 255}, .start = 26.0f, .end = 185.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0110f, 0.0135f, 0.0220f}, .mieScattering = 0.0062f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.2f},
            .density = {.baseDensity = 0.0065f, .heightFalloff = 0.28f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {84, 96, 118, 255},
        .sunColor = {255, 220, 182, 255},
        .sunDirection = {0.32f, -0.88f, -0.35f},
        .shadowColor = {32, 36, 52, 165},
        .fog = {.enabled = true, .color = {112, 120, 138, 255}, .start = 36.0f, .end = 220.0f, .density = 0.0048f},
        .atmosphere = {
            .color = {112, 120, 138, 255}, .start = 36.0f, .end = 220.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0090f, 0.0125f, 0.0210f}, .mieScattering = 0.0045f, .mieAnisotropy = 0.78f, .multipleScatteringAmp = 2.0f},
            .density = {.baseDensity = 0.0048f, .heightFalloff = 0.24f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {64, 78, 104, 255},
        .sunColor = {255, 166, 94, 255},
        .sunDirection = {0.68f, -0.34f, -0.65f},
        .shadowColor = {22, 26, 40, 180},
        .fog = {.enabled = true, .color = {86, 94, 114, 255}, .start = 28.0f, .end = 195.0f, .density = 0.0058f},
        .atmosphere = {
            .color = {86, 94, 114, 255}, .start = 28.0f, .end = 195.0f, .enabled = false,
            .optics = {.rayleighLMS = {0.0108f, 0.0138f, 0.0225f}, .mieScattering = 0.0064f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.25f},
            .density = {.baseDensity = 0.0058f, .heightFalloff = 0.28f, .baseAltitude = -2.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {56, 62, 86, 255},
        .sunColor = {255, 118, 66, 255},
        .sunDirection = {-0.84f, -0.22f, -0.49f},
        .shadowColor = {20, 22, 36, 175},
        .fog = {.enabled = true, .color = {82, 82, 102, 255}, .start = 24.0f, .end = 180.0f, .density = 0.0070f},
        .atmosphere = {
            .color = {82, 82, 102, 255}, .start = 24.0f, .end = 180.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0125f, 0.0145f, 0.0240f}, .mieScattering = 0.0068f, .mieAnisotropy = 0.82f, .multipleScatteringAmp = 2.3f},
            .density = {.baseDensity = 0.0068f, .heightFalloff = 0.28f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
    {
        .ambientColor = {26, 30, 48, 255},
        .sunColor = {168, 184, 232, 255},
        .sunDirection = {0.50f, -0.46f, -0.73f},
        .shadowColor = {8, 10, 20, 215},
        .fog = {.enabled = true, .color = {22, 24, 38, 255}, .start = 24.0f, .end = 180.0f, .density = 0.0072f},
        .atmosphere = {
            .color = {22, 24, 38, 255}, .start = 24.0f, .end = 180.0f, .enabled = true,
            .optics = {.rayleighLMS = {0.0055f, 0.0072f, 0.0165f}, .mieScattering = 0.0050f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 1.85f},
            .density = {.baseDensity = 0.0058f, .heightFalloff = 0.26f, .baseAltitude = -3.0f, .enableSigmoidLayer = false},
        },
    },
};
static const float kLySonTimes[5] = {0.25f, 0.50f, 0.68f, 0.78f, 0.92f};

static bool LySonCustomizeTree(MapTreePlacement *item, Vector3 groundPos,
                               float u0, float u1, float u2, void *ctx)
{
    (void)groundPos;
    (void)ctx;
    const float sx = MapManager_GetWorldScaleXZ();
    const float dCal = hypotf(item->position.x - LY_SON_CALDERA_X * sx,
                              item->position.z - LY_SON_CALDERA_Z * sx) / fmaxf(sx, 0.5f);
    const bool nearCaldera = (dCal < 68.0f || u2 > 0.45f);
    item->archetype = nearCaldera
        ? ((u0 > 0.5f) ? MAP_TREE_MEADOW_OAK : MAP_TREE_ANCIENT_PINE)
        : MAP_TREE_COASTAL_PINE;
    item->dryness = nearCaldera ? 1.0f : (0.52f + u2 * 0.38f);
    item->scorch = nearCaldera ? (0.62f + u1 * 0.34f) : (0.10f + u0 * 0.18f);
    item->canopyTint = (Color){216, 204, 178, 255};
    return true;
}

static const MapWorldConfig kLySonConfig = {
    .mapId = "LY_SON",
    .baseWidth = LY_SON_MAP_WIDTH,
    .baseDepth = LY_SON_MAP_DEPTH,
    .baseHeightRange = LY_SON_HEIGHT_RANGE,
    .baseCliffDepth = LY_SON_CLIFF_DEPTH,
    .spawnPoint = {144.0f, 105.0f},
    .arenaCenter = {144.0f, 105.0f},
    .arenaRadius = 140.0f,
    .playMinX = 8.0f, .playMaxX = 292.0f, .playMinZ = 8.0f, .playMaxZ = 202.0f,
    .floraWindowFocus = {LY_SON_ARENA_X, LY_SON_ARENA_Z},

    .zones = kLySonZones,
    .zoneCount = (int)(sizeof(kLySonZones) / sizeof(kLySonZones[0])),

    .wind = {
        .baseDirection = {3.40f, 0.0f, 1.95f},
        .gustAmplitude = 1.65f, .noiseScale = 0.062f, .noiseSpeed = 1.95f,
        .terrainLiftK = 1.55f, .heightGradientK = 0.85f,
    },
    .enableRainToggle = true,

    .gradeLutPath = "assets/maps/ly_son/ly_son_grade.png",
    .todPresets = kLySonToD, .todTimes = kLySonTimes, .todCount = 5, .defaultTod = 0.68f,
    .ambientColor = {76, 84, 104, 255},
    .sunColor = {255, 166, 94, 255},
    .sunDirection = {0.68f, -0.34f, -0.65f},
    .sunIntensity = 1.95f,
    .shadowColor = {22, 26, 40, 180},
    .postProfile = {
        .enabled = true, .exposure = 1.04f, .contrast = 1.14f, .saturation = 1.08f,
        .bloomIntensity = 0.18f, .shadowTint = {0.88f, 0.90f, 1.06f},
        .highlightTint = {1.10f, 0.96f, 0.84f}, .bloomThreshold = 1.30f, .bloomKnee = 0.44f,
    },
    .atmosphere = {
        .color = {86, 94, 114, 255}, .start = 28.0f, .end = 195.0f, .enabled = false,
        .optics = {.rayleighLMS = {0.0108f, 0.0138f, 0.0225f}, .mieScattering = 0.0064f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.25f},
        .density = {.baseDensity = 0.0058f, .heightFalloff = 0.28f, .baseAltitude = -2.0f, .enableSigmoidLayer = false},
    },
    .applyAtmosphereOnDay = true,
    .godRayIntensity = 1.15f,
    .distantFogCoverage = 0.55f,
    .useAtmoParticles = true,
    .atmoCenterAtFloraFocus = true,
    .atmoParticleMode = ATMO_MODE_WAR_EMBERS,
    .atmoBoxExtents = {32.0f, 4.5f, 32.0f},
    .atmoParticleCount = 380,
    .atmoParticleColor = {255, 132, 48, 255},
    .cloudShadow = {
        .enabled = true, .strength = 0.28f, .worldSize = 155.0f, .planeHeight = 85.0f,
        .coverage = 0.40f, .softness = 0.32f, .windSpeedScale = 0.85f,
    },

    .hasBiomeProfile = true,
    .biomeProfile = {
        .strataStrength = 0.85f,
        .grusColor = {0.22f, 0.20f, 0.21f}, .hardpanColor = {0.16f, 0.15f, 0.16f},
        .lichenColor = {0.58f, 0.46f, 0.16f}, .volcanicFactor = 1.0f, .magmaGlowStrength = 1.35f,
        .ashColor = {0.15f, 0.14f, 0.15f}, .scoriaColor = {0.34f, 0.13f, 0.09f},
        .sulfurColor = {0.64f, 0.50f, 0.16f},
    },
    .volcanicMode = 1.0f,
    .grassState = MAP_GRASS_STATE_DRY,
    .grassEmberIntensity = 0.65f,
    .overrideGrassDryness = true,
    .grassDryness = 0.94f,

    .heightfieldPath = "assets/maps/ly_son/ly_son_heightfield.png",
    .heightfieldOwPath = "assets/maps/ly_son/ly_son_heightfield_ow.png",
    .splatPath = "assets/maps/ly_son/ly_son_ecology_splat.png",
    .waterHeightPath = "assets/maps/ly_son/ly_son_water_height.png",
    .habitatPath = "assets/maps/ly_son/ly_son_habitat.png",
    .habitatDistPath = "assets/maps/ly_son/ly_son_habitat_distance.png",
    .groundTileSize = 44.0f,
    .groundTint = {142, 134, 132, 255},
    .groundDiffuseA = "assets/maps/ly_son/textures/pahoehoe_crust_diffuse.png",
    .groundDiffuseB = "assets/maps/ly_son/textures/volcanic_ash_diffuse.png",
    .groundMaterialA = "assets/maps/ly_son/textures/pahoehoe_crust_material.png",
    .groundMaterialB = "assets/maps/ly_son/textures/volcanic_ash_material.png",
    .groundReliefPath = "assets/maps/ly_son/ly_son_relief.png",
    .groundDebrisMapPath = "assets/maps/ly_son/ly_son_debris_map.png",
    .groundRockDiffuse = "assets/textures/rocks/basalt_diffuse.png",
    .groundRockNormal = "assets/textures/rocks/basalt_normal.png",

    .enableCliffSkirt = true, .cliffTopOffsetY = -0.45f, .cliffBottomY = -26.0f,
    .hasCoastalSea = true, .seaY = LY_SON_SEA_Y,
    .coastalSeaConfig = {
        .ecosystem = WATER_ECO_CUSTOM, .waveHeight = 0.30f, .waveScale = 0.45f, .waveSpeed = 1.25f,
        .flowVelocity = {0.22f, 0.16f}, .detailScale = 0.24f, .detailStrength = 0.42f, .maxDepth = 4.4f,
        .absorption = {0.62f, 0.22f, 0.12f}, .scatterColor = {0.06f, 0.42f, 0.46f}, .scatterCoeff = 0.42f,
        .causticsStrength = 0.32f, .causticsScale = 1.40f, .foamThreshold = 0.30f,
        .deepColor = {6, 32, 56, 255}, .shallowColor = {20, 118, 126, 235}, .foamColor = {246, 240, 232, 235},
    },
    .terrainLavaMeshPath = "assets/maps/ly_son/ly_son_water.obj",
    .terrainLavaConfig = {
        .center = {LY_SON_CALDERA_X, 0.0f, LY_SON_CALDERA_Z},
        .radiusX = LY_SON_CALDERA_RX, .radiusZ = LY_SON_CALDERA_RZ,
        .flowSpeed = 0.30f, .flowDirection = {-0.65f, 0.75f}, .crustCoverage = 0.62f,
        .glowIntensity = 1.92f, .pulseSpeed = 0.90f, .waveHeight = 0.025f,
        .coreColor = {255, 228, 122, 255}, .magmaColor = {255, 82, 16, 255}, .crustColor = {32, 29, 34, 255},
        .flowMapPath = "assets/maps/ly_son/ly_son_lava_flow.png",
    },
    .volcanoVents = LY_SON_VOLCANO_VENTS,
    .volcanoVentCount = LY_SON_VENT_COUNT,

    .rockDiffuse = "assets/textures/rocks/basalt_diffuse.png",
    .rockNormal = "assets/textures/rocks/basalt_normal.png",
    .rockRoughness = "assets/textures/rocks/basalt_roughness.png",
    .rockItems = LY_SON_ROCK_ITEMS,
    .rockCount = LY_SON_ROCK_COUNT,
    .rockScale = {
        .radiusScaleFactor = 0.35f, .heightScaleFactor = 0.25f,
        .seatingMode = MAP_ROCK_SEATING_ARCH_LINTELS, .archStartIndex = 2, .archEndIndex = 3,
    },

    .debrisItems = LY_SON_DEBRIS_ITEMS,
    .debrisCount = LY_SON_DEBRIS_COUNT,
    .debrisStyle = MAP_DEBRIS_VOLCANIC,
    .debrisScatterChips = true,
    .debrisDrawDistanceBase = 36.0f,
    .debrisDrawDistanceMax = 75.0f,

    .hasProceduralTrees = true,
    .proceduralTreeMaxCount = 32,
    .proceduralTrees = {
        .margin = 16.0f, .arenaClearRadius = 14.5f, .minGroundY = 1.4f, .minNormalY = 0.78f,
        .minTreeSpacing = 9.0f, .rockClearPadding = 1.5f, .maxAttempts = 580, .seed = 0x7A2F19u,
        .scaleXZMin = 0.88f, .scaleXZRange = 0.38f, .scaleYMin = 0.86f, .scaleYRange = 0.38f,
        .customizeFn = LySonCustomizeTree,
    },
    .treeDrawDistanceBase = 150.0f, .treeDrawDistanceMax = 210.0f, .treeSnowCoverage = -1.0f,

    .floraMode = MAP_WORLD_FLORA_ISLAND,
    .islandShrubCountMoba = 95,
    .islandShrubCountOw = 380,
    .islandFlora = {
        .waterCenter = {LY_SON_CALDERA_X, LY_SON_CALDERA_Z},
        .margin = 14.0f, .seed = 0x71F0E3u, .fertility = 0.21f,
        .minGroundY = 0.15f, .minNormalY = 0.72f, .flowerMinY = 0.25f, .flowerMinNormalY = 0.78f,
        .shrubs = {.minSpacing = 3.10f, .seed = 0x71F0A2u, .volcanicWeight = 1.0f},
        .style = {
            .grassRootColor = {42, 34, 24, 255},
            .grassTipColor = {168, 134, 74, 255},
            .shadowDistance = 22.0f,
            .grassState = MAP_GRASS_STATE_DRY,
            .dryness = 0.94f,
            .botanicalVariation = 0.85f,
            .grassGrowthForm = MAP_MEADOW_GROWTH_XERIC_TUSSOCK,
            .shrubDrawDistance = 95.0f,
            .minBladeHeight = 0.14f, .maxBladeHeight = 0.62f,
            .minBladeWidth = 0.0085f, .maxBladeWidth = 0.017f,
            .clumpHeightVariation = 1.05f,
            .wildflowers = {
                .seed = 0xB146A4u,
                .species = {MAP_FLOWER_SPECIES_BI_NGAN, MAP_FLOWER_SPECIES_HOA_LIEN,
                            MAP_FLOWER_SPECIES_BI_NGAN, MAP_FLOWER_SPECIES_HOA_LIEN},
            },
        },
    },

    .shadowFocusRadius = 22.0f, .shadowSnapStep = 0.25f, .shadowHystXZ = 0.50f, .shadowHystY = 0.50f,
    .staticShadowRadiusMoba = 155.0f, .staticShadowRadiusOw = 140.0f,
};

void ResolveCollisionLySonMap(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    MapWorld_ResolveCollision(&s_world, pos, agentRadius, stepHeight, inOutGroundY);
}

void InitLySonMap(void)
{
    MapWorld_Init(&s_world, &kLySonConfig);
    MapManager_RegisterCollisionHooks("LY_SON", ResolveCollisionLySonMap);
}

void DrawLySonMap(void) { MapWorld_Draw(&s_world); }
void DrawTransparentLySonMap(void) { MapWorld_DrawTransparent(&s_world); }
void UpdateLySonMap(float dt) { MapWorld_Update(&s_world, dt); }
void UnloadLySonMap(void) { MapWorld_Unload(&s_world); }
float GetGroundHeightLySonMap(float x, float z) { return MapWorld_GetGroundHeight(&s_world, x, z); }
bool SampleGroundSurfaceLySonMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal) { return MapWorld_SampleGroundSurface(&s_world, x, z, outPosition, outNormal); }
bool GetWaterInfoLySonMap(float x, float z, float *outSurfaceY, float *outWaterDepth) { return MapWorld_GetWaterInfo(&s_world, x, z, outSurfaceY, outWaterDepth); }
void SetWaterInteractorLySonMap(Vector3 position, Vector3 velocity, float radius) { MapWorld_SetWaterInteractor(&s_world, position, velocity, radius); }
void AddWaterRippleLySonMap(Vector3 position, float radius, float intensity) { MapWorld_AddWaterRipple(&s_world, position, radius, intensity); }
void SetRainLySonMap(float intensity) { MapWorld_SetRain(&s_world, intensity); }
