#include "maps/worlds/bai_dau/bai_dau.h"

#include "environment/atmosphere.h"
#include "environment/environment_system.h"
#include "environment/env_shadow.h"
#include "environment/volumetric/volumetric_fog.h"
#include "maps/toolkit/map_shadow.h"
#include "core/gfx_quality.h"
#include "core/gfx_debug.h"
#include "core/clustered_lights.h"
#include "core/resource_manager.h"
#include "maps/map_manager.h"
#include "maps/toolkit/map_props.h"
#include "maps/toolkit/map_profile.h"
#include "maps/toolkit/map_foliage_grid.h"
#include "maps/toolkit/map_patch_vfs.h"
#include "maps/toolkit/map_world_stream.h"
#include "maps/toolkit/map_zone_data.h"
#include "maps/toolkit/map_village_kit.h"
#include "maps/toolkit/map_imperial_kit.h"
#include "maps/toolkit/meadow_palette.h"
#include "post_process/post_fx.h"
#include "post_process/scene_targets.h"
#include "raymath.h"
#include "rlgl.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GRID_STEP 2.5f
#define GRID_MIN_X (-145.0f)
#define GRID_MIN_Z (-117.5f)
#define GRID_COLS 117
#define GRID_ROWS 95
#define GRID_MAX_X (GRID_MIN_X + (GRID_COLS - 1) * GRID_STEP)
#define GRID_MAX_Z (GRID_MIN_Z + (GRID_ROWS - 1) * GRID_STEP)
#define PLAY_MIN_X (-109.0f)
#define PLAY_MAX_X 119.0f
#define PLAY_MIN_Z (-94.0f)
#define PLAY_MAX_Z 101.0f
#define WATER_Y (-0.26f)
#define REGIONAL_WATER_Y (-8.70f)
#define YARD_Y 0.42f
#define MAX_SOLIDS 384
#define REGION_TILE_CELLS 40
#define REGION_TREE_LIMIT 18000

typedef VillageHallSpec Hall;

typedef MapSurfacePathSegment Path;

// Pair the compiled fallback with the same stable ID used by zone patches.
#define STORY_ANCHOR(name, x, z) [name] = {#name, x, z}
static const MapZoneAnchorData kAnchors[BAI_DAU_ANCHOR_COUNT] = {
    STORY_ANCHOR(BAI_DAU_CAKE, 53.0f, 20.0f),
    STORY_ANCHOR(BAI_DAU_DINH, 17.0f, -18.0f),
    STORY_ANCHOR(BAI_DAU_TRAINING, 20.0f, -8.0f),
    STORY_ANCHOR(BAI_DAU_WORKSHOP_PORCH, -7.0f, -34.0f),
    STORY_ANCHOR(BAI_DAU_WORKSHOP_MIRROR, -10.0f, -39.0f),
    STORY_ANCHOR(BAI_DAU_WORKSHOP_MASK, -4.0f, -39.0f),
    STORY_ANCHOR(BAI_DAU_STREAM, -27.0f, -47.0f),
    STORY_ANCHOR(BAI_DAU_GUAVA, -51.0f, -75.0f),
    STORY_ANCHOR(BAI_DAU_FLUTE, -46.0f, -72.0f),
    STORY_ANCHOR(BAI_DAU_GAI_1, -48.0f, -82.0f),
    STORY_ANCHOR(BAI_DAU_GAI_2, -43.0f, -80.0f),
    STORY_ANCHOR(BAI_DAU_GAI_3, -40.0f, -75.0f),
    STORY_ANCHOR(BAI_DAU_ENCOUNTER, -40.0f, -60.0f),
    STORY_ANCHOR(BAI_DAU_RIVER, -56.0f, -25.0f),
    STORY_ANCHOR(BAI_DAU_OFFERING_STONE, -60.0f, -28.0f),
    STORY_ANCHOR(BAI_DAU_HOME_YARD, 18.0f, 40.0f),
    STORY_ANCHOR(BAI_DAU_HOME_DOOR, 20.0f, 37.9f),
    STORY_ANCHOR(BAI_DAU_HOME_WINDOW, 17.8f, 28.95f),
    STORY_ANCHOR(BAI_DAU_PROCESSION, 0.0f, -11.0f),
    STORY_ANCHOR(BAI_DAU_INCENSE, 16.0f, 25.0f),
    STORY_ANCHOR(BAI_DAU_OLD_FERRY, -71.0f, -60.0f),
    STORY_ANCHOR(BAI_DAU_FESTIVAL_STAGE, 24.5f, 4.5f),
    STORY_ANCHOR(BAI_DAU_DRAGON_EYE_STREAM, -48.0f, -92.0f),
    STORY_ANCHOR(BAI_DAU_DRAGON_EYE_HOLLOWS, -23.5f, -195.0f),
    STORY_ANCHOR(BAI_DAU_DRAGON_EYE_SHRINE, -20.0f, -222.0f),
    STORY_ANCHOR(BAI_DAU_DRAGON_EYE_CAVERN, -20.0f, -184.0f),
    STORY_ANCHOR(LAM_KINH_WOOD_BRIDGE, 2835.0f, 250.0f),
    STORY_ANCHOR(LAM_KINH_OUTER_MARKET, 2905.0f, 276.0f),
    STORY_ANCHOR(LAM_KINH_WHITE_BRIDGE, 2970.0f, 225.0f),
    STORY_ANCHOR(LAM_KINH_ANCIENT_WELL, 2998.0f, 204.0f),
    STORY_ANCHOR(LAM_KINH_NGO_MON, 2970.0f, 186.0f),
    STORY_ANCHOR(LAM_KINH_PALACE, 2970.0f, 144.0f),
    STORY_ANCHOR(LAM_KINH_OLD_GARDEN, 2944.0f, 177.0f),
    STORY_ANCHOR(LAM_KINH_TIMBER_YARD, 3042.0f, 264.0f),
    STORY_ANCHOR(LAM_KINH_THAI_MIEU, 2970.0f, 56.0f),
    STORY_ANCHOR(LAM_KINH_VINH_LANG, 2862.0f, 165.0f),
    STORY_ANCHOR(LAM_KINH_INN, 2892.0f, 271.5f),
    STORY_ANCHOR(LAM_KINH_ANTIQUE_SHOP, 2914.0f, 271.5f),
    STORY_ANCHOR(LAM_KINH_MUSIC_SHOP, 2914.0f, 278.5f),
    STORY_ANCHOR(LAM_KINH_SMITHY, 3057.0f, 261.0f),
    STORY_ANCHOR(LAM_KINH_FESTIVAL_YARD, 2996.0f, 270.0f),
    STORY_ANCHOR(LAM_KINH_INDIGO_LANE, 2940.0f, 309.0f),
    STORY_ANCHOR(LAM_KINH_HOE_HOUSE, 2929.0f, 310.0f),
    STORY_ANCHOR(LAM_KINH_KAPOK_FERRY, 3070.0f, 244.0f),
    STORY_ANCHOR(LAM_KINH_HEN_HOUSE, 3090.0f, 260.0f),
    STORY_ANCHOR(LAM_KINH_CARGO_WHARF, 2870.0f, 287.5f),
    STORY_ANCHOR(LAM_KINH_SOUTH_GATE, 2970.0f, 342.0f),
    STORY_ANCHOR(LAM_KINH_WEST_GATE, 2768.0f, 180.0f),
    STORY_ANCHOR(LAM_KINH_EAST_BRIDGE, 3118.0f, 229.0f),
    STORY_ANCHOR(LAM_KINH_PAGODA_SE, 3120.0f, 334.0f),
    STORY_ANCHOR(LAM_KINH_PAGODA_NW, 2820.0f, 64.0f),
};
#undef STORY_ANCHOR

static const Hall kHome = {20.0f, 33.0f, 11.0f, 9.0f, 2.45f, 20.0f, 1.65f, 17.8f, 2.7f, YARD_Y, false};
static const Hall kWorkshop = {-7.0f, -39.0f, 12.0f, 9.0f, 2.85f, -7.0f, 2.3f, 0.0f, 0.0f, YARD_Y, true};

static const Path kPaths[] = {
    {{53, 20}, {30, 16}, 2.1f}, {{30, 16}, {17, -18}, 2.35f},
    {{17, -18}, {-7, -34}, 1.8f}, {{17, -18}, {-17, -25}, 2.2f},
    {{-17, -25}, {-56, -25}, 2.1f}, {{-17, -25}, {-27, -47}, 1.35f},
    {{-27, -47}, {-40, -60}, 1.4f}, {{-40, -60}, {-51, -75}, 1.25f},
    {{-51, -75}, {-43, -80}, 1.3f}, {{18, 40}, {11, 43}, 1.65f},
    {{11, 43}, {9, 17}, 2.0f}, {{9, 17}, {17, -18}, 2.05f},
    {{30, 16}, {33, 42}, 2.55f}, {{33, 42}, {60, 54}, 2.7f},
    {{60, 54}, {90, 60}, 3.0f}, {{90, 60}, {145, 60}, 3.25f},
    // Connecting hamlet lanes to Nhà Bà Lựu, Quán Rượu, Kho Thóc, Nhà Vinh & Xóm Ven Sông
    {{-17, -25}, {-32, -14}, 1.45f}, {{30, 16}, {40, -5}, 1.65f},
    {{40, -5}, {54, -18}, 1.55f}, {{33, 42}, {48, 34}, 1.55f},
    {{9, 17}, {-14, 18}, 1.55f}, {{-14, 18}, {-28, 22}, 1.45f},
    {{-42, -25}, {-58, -13}, 1.45f},
    {{-56, -25}, {-64, -42}, 1.35f},
    {{-64, -42}, {-70, -60}, 1.30f},
    {{-51, -75}, {-48, -92}, 1.20f},
    {{-48, -92}, {-40, -145}, 1.25f},
    {{-40, -145}, {-20, -180}, 1.25f},
    {{-20, -180}, {-20, -222}, 1.15f},
    // Gently curving dirt footpath from Southwest river landing (bến nước) & combat clearing into West Hamlet
    {{-81.5f, 30.2f}, {-70.0f, 29.2f}, 1.80f},
    {{-70.0f, 29.2f}, {-56.0f, 25.4f}, 1.45f},
    {{-56.0f, 25.4f}, {-42.5f, 22.0f}, 1.40f},
    {{-42.5f, 22.0f}, {-28.0f, 22.0f}, 1.45f},
};

static const Path kApproach[] = {
    {{2790, 180}, {2829.5f, 244.5f}, 3.6f},
    {{2840.5f, 255.5f}, {2905, 276}, 3.6f}, {{2905, 276}, {2970, 276}, 3.6f},
    {{2970, 276}, {2970, 238}, 3.6f}, {{2970, 212}, {2970, 186}, 3.6f},
};

static const Vector3 kPondStart = {-8.4f, YARD_Y, 5.4f}, kPondEnd = {-0.6f, YARD_Y, 5.4f};
static const Vector3 kRiceStart = {74.8f, YARD_Y, 12.6f}, kRiceEnd = {77.6f, YARD_Y + 0.12f, 12.6f};

static const Vector2 kRegionalRiver[] = {
    {-1500, 1020}, {-990, 960}, {-510, 690}, {-300, 600}, {-170, 420}, {-70, 260},
    {0, 165}, {245, 180}, {365, 232}, {480, 330}, {600, 380}, {720, 460},
    {990, 525}, {1200, 510}, {1500, 380}, {1710, 290}, {1920, 215}, {2160, 246},
    {2260, 355}, {2400, 620}, {2400, 820},
};

static const Vector2 kBroadleafPosition[] = {
    {-108, -74}, {-90, -97}, {-84, -69}, {-76, -97}, {-80, -54}, {-71, -84},
    {-39, -99}, {-11, -91}, {6, -88}, {-47.5f, 11.5f}, {-20.5f, 6.5f}, {-33, 56},
    {-37, 73}, {-52, 82}, {-15, 66}, {-2, 59}, {13, 71}, {-76, 74},
};

// Phase order matches story time: dawn, morning, noon, afternoon, dusk, night, midnight.
static const MapLightingPhase kLightingPhases[7] = {
    {
        .sky = {166, 184, 194, 255}, .propTint = {216, 214, 206, 255},
        .ambient = {90, 106, 130, 255}, .sun = {255, 208, 152, 255},
        .sunDirection = {0.80f, -0.31f, -0.52f}, .direct = 1.26f,
        .fogNear = 52.0f, .fogFar = 190.0f, .fogDensity = 0.0085f, .fogCoverage = 0.50f,
        .post = {.enabled = true, .exposure = 1.02f, .contrast = 1.04f, .saturation = 0.98f,
                 .bloomIntensity = 0.24f, .bloomThreshold = 1.08f, .bloomKnee = 0.40f, .bloomScatter = 0.62f,
                 .hueRestore = 0.20f, .highlightProtection = 0.40f, .gtaoStrength = 0.42f,
                 .shadowTint = {0.91f, 0.95f, 1.07f}, .highlightTint = {1.06f, 1.00f, 0.90f}, .gtaoTint = {0.64f, 0.68f, 0.60f}},
        .night = 0.0f, .moonOcclusion = 0.0f, .godRay = 1.15f, .cloud = 0.36f, .mist = 1.35f,
    },
    {
        .sky = {166, 198, 218, 255}, .propTint = {236, 232, 220, 255},
        .ambient = {108, 126, 148, 255}, .sun = {255, 238, 198, 255},
        .sunDirection = {0.74f, -0.46f, -0.49f}, .direct = 1.24f,
        .fogNear = 76.0f, .fogFar = 235.0f, .fogDensity = 0.0050f, .fogCoverage = 0.40f,
        .post = {.enabled = true, .exposure = 1.00f, .contrast = 1.04f, .saturation = 0.99f,
                 .bloomIntensity = 0.17f, .bloomThreshold = 1.18f, .bloomKnee = 0.38f, .bloomScatter = 0.55f,
                 .hueRestore = 0.18f, .highlightProtection = 0.42f, .gtaoStrength = 0.38f,
                 .shadowTint = {0.90f, 0.95f, 1.06f}, .highlightTint = {1.04f, 1.00f, 0.93f}, .gtaoTint = {0.66f, 0.70f, 0.62f}},
        .night = 0.0f, .moonOcclusion = 0.0f, .godRay = 0.85f, .cloud = 0.40f, .mist = 0.82f,
    },
    {
        .sky = {168, 204, 224, 255}, .propTint = {242, 240, 234, 255},
        .ambient = {94, 112, 134, 255}, .sun = {255, 250, 230, 255},
        .sunDirection = {0.17f, -0.98f, -0.10f}, .direct = 1.46f,
        .fogNear = 88.0f, .fogFar = 260.0f, .fogDensity = 0.0044f, .fogCoverage = 0.35f,
        .post = {.enabled = true, .exposure = 0.98f, .contrast = 1.05f, .saturation = 0.96f,
                 .bloomIntensity = 0.16f, .bloomThreshold = 1.22f, .bloomKnee = 0.35f, .bloomScatter = 0.52f,
                 .hueRestore = 0.16f, .highlightProtection = 0.46f, .gtaoStrength = 0.40f,
                 .shadowTint = {0.92f, 0.97f, 1.04f}, .highlightTint = {1.02f, 1.00f, 0.95f}, .gtaoTint = {0.64f, 0.68f, 0.60f}},
        .night = 0.0f, .moonOcclusion = 0.0f, .godRay = 0.48f, .cloud = 0.42f, .mist = 0.48f,
    },
    {
        .sky = {160, 190, 204, 255}, .propTint = {238, 228, 210, 255},
        .ambient = {90, 104, 126, 255}, .sun = {255, 222, 168, 255},
        .sunDirection = {-0.52f, -0.70f, 0.30f}, .direct = 1.38f,
        .fogNear = 72.0f, .fogFar = 225.0f, .fogDensity = 0.0058f, .fogCoverage = 0.44f,
        .post = {.enabled = true, .exposure = 1.01f, .contrast = 1.05f, .saturation = 0.98f,
                 .bloomIntensity = 0.22f, .bloomThreshold = 1.14f, .bloomKnee = 0.38f, .bloomScatter = 0.58f,
                 .hueRestore = 0.19f, .highlightProtection = 0.42f, .gtaoStrength = 0.42f,
                 .shadowTint = {0.90f, 0.95f, 1.07f}, .highlightTint = {1.05f, 1.00f, 0.90f}, .gtaoTint = {0.64f, 0.68f, 0.59f}},
        .night = 0.0f, .moonOcclusion = 0.0f, .godRay = 0.85f, .cloud = 0.40f, .mist = 0.75f,
    },
    {
        .sky = {168, 134, 138, 255}, .propTint = {236, 188, 152, 255},
        .ambient = {86, 94, 122, 255}, .sun = {255, 162, 92, 255},
        .sunDirection = {-0.80f, -0.27f, 0.49f}, .direct = 1.24f,
        .fogNear = 52.0f, .fogFar = 195.0f, .fogDensity = 0.0125f, .fogCoverage = 0.54f,
        .post = {.enabled = true, .exposure = 1.05f, .contrast = 1.05f, .saturation = 0.98f,
                 .bloomIntensity = 0.28f, .bloomThreshold = 1.04f, .bloomKnee = 0.42f, .bloomScatter = 0.64f,
                 .hueRestore = 0.24f, .highlightProtection = 0.40f, .gtaoStrength = 0.42f,
                 .shadowTint = {0.88f, 0.93f, 1.10f}, .highlightTint = {1.08f, 0.98f, 0.84f}, .gtaoTint = {0.62f, 0.64f, 0.68f}},
        .night = 0.0f, .moonOcclusion = 0.0f, .godRay = 1.18f, .cloud = 0.34f, .mist = 1.18f,
    },
    {
        .sky = {44, 56, 72, 255}, .propTint = {117, 139, 164, 255},
        .ambient = {109, 122, 146, 255}, .sun = {133, 163, 205, 255},
        .sunDirection = {-0.32f, -0.61f, 0.70f}, .direct = 0.37f,
        .fogNear = 46.0f, .fogFar = 170.0f, .fogDensity = 0.018f, .fogCoverage = 0.50f,
        .post = {.enabled = true, .exposure = 1.15f, .contrast = 1.02f, .saturation = 0.94f,
                 .bloomIntensity = 0.32f, .bloomThreshold = 0.90f, .bloomKnee = 0.46f, .bloomScatter = 0.65f,
                 .hueRestore = 0.30f, .highlightProtection = 0.27f, .gtaoStrength = 0.44f,
                 .shadowTint = {0.84f, 0.92f, 1.12f}, .highlightTint = {1.08f, 0.99f, 0.85f}, .gtaoTint = {0.58f, 0.66f, 0.84f}},
        .night = 1.0f, .moonOcclusion = 0.0f, .godRay = 0.16f, .cloud = 0.0f, .mist = 1.50f,
    },
    {
        .sky = {34, 45, 54, 255}, .propTint = {102, 122, 141, 255},
        .ambient = {96, 110, 131, 255}, .sun = {115, 133, 150, 255},
        .sunDirection = {-0.32f, -0.61f, 0.70f}, .direct = 0.24f,
        .fogNear = 38.0f, .fogFar = 145.0f, .fogDensity = 0.026f, .fogCoverage = 0.58f,
        .post = {.enabled = true, .exposure = 1.18f, .contrast = 1.01f, .saturation = 0.89f,
                 .bloomIntensity = 0.21f, .bloomThreshold = 0.87f, .bloomKnee = 0.43f, .bloomScatter = 0.60f,
                 .hueRestore = 0.22f, .highlightProtection = 0.22f, .gtaoStrength = 0.44f,
                 .shadowTint = {0.82f, 0.90f, 1.14f}, .highlightTint = {1.07f, 0.98f, 0.86f}, .gtaoTint = {0.55f, 0.63f, 0.85f}},
        .night = 1.0f, .moonOcclusion = 1.0f, .godRay = 0.0f, .cloud = 0.0f, .mist = 1.80f,
    },
};

// Single source for every rice-paddy layer (basin, dikes, shader parcels,
// water patches, planting). Perimeter values are ridge centre lines:
// E-W ridges at -54 + 22.2k, N-S ridges at 76.2 / 96.2 / 116.2.
static const MapPaddyLayout kRiceLayout = {
    .minX = 76.2f, .maxX = 116.2f, .minZ = -54.0f, .maxZ = 79.2f,
    .fieldWidth = 20.0f, .fieldDepth = 22.2f,
    .floorY = YARD_Y - 0.30f, .waterY = YARD_Y - 0.04f,
    .rowSpacing = 0.73f, .colSpacing = 0.575f, .seed = 77001u,
};

static const MapSurfaceTerrainParams kBaiDauTerrainParams = {
    .minX = GRID_MIN_X, .maxX = GRID_MAX_X, .minZ = GRID_MIN_Z, .maxZ = GRID_MAX_Z,
    .streamWave = {-47.0f, 2.0f, 27.0f, 0.13f},
    .streamRange = {-71.0f, -58.0f, -17.0f, -12.0f},
    // paddyRect/paddyGrid/paddyGridNS are filled from kRiceLayout at draw time.
    .clayGradient = {34.0f, 88.0f, 0.0f, 0.0f},
    .clayColorA = {0.56f, 0.46f, 0.34f},
    .clayColorB = {0.52f, 0.38f, 0.28f},
};

static const Color kWood = {98, 70, 47, 255};
static const Color kWoodCut = {134, 100, 68, 255};
static const Color kWattle = {166, 144, 112, 255};
static const Color kTile = {120, 66, 48, 255};
static const Color kThatch = {160, 134, 88, 255};
static const Color kStone = {108, 112, 100, 255};
static const Color kBamboo = {114, 114, 76, 255};
static const Color kLantern = {225, 153, 74, 255};

static Model s_terrain;
static BoundingBox s_terrainBounds;
static MapWaterSurface s_villageRiverSurf;
static MapWaterSurface s_riceWaterSurf[6];
static MapWaterSurface s_pondWaterSurf;
static Model s_approachModel;
static MapFoliageGrid s_worldFoliage;
static Texture2D s_terrainGrain;
static Texture2D s_surfaceGrain;
static Texture2D s_terrainEarthGravel;
static MapRegionTerrain s_region;
static MapWorldStream s_worldStream;
static MapPatchVFS s_worldVfs;
static MapWorldManifest s_worldManifest;
static MapZoneData s_baiDauPatchData;
static MapZoneData s_matRongPatchData;
static MapZoneData s_lamKinhPatchData;
static MapDataZoneRuntime s_extraZones[MAP_ZONE_MAX_MANIFEST_ZONES];
static int s_extraZoneCount = 0;
static MapTreeSystem s_forest;
static MapSkyDome s_sky;
static MapWaterSurface s_regionalRiverSurf;
enum { DINH_BANYAN, RIVER_BANYAN, GUAVA_TREE, OLD_FERRY_BANYAN, LANDMARK_COUNT };
static MapLandmarkTree s_landmarks[LANDMARK_COUNT];
static BoundingBox s_approachBounds, s_riceDikeBounds;
static MapMistSystem s_mist;
static bool s_ready;
static MapLightingController s_lighting;
static int s_atmoNightState = -1;
static float s_time;
static const Hall *s_openHall;
static Vector3 s_focus;
static Camera3D s_camera;
static bool s_cameraValid;
static Texture2D s_hazePuff;
static MapSolidCollider s_solidItems[MAX_SOLIDS];
static MapSolidColliderSet s_solids = {s_solidItems, 0, MAX_SOLIDS};

static float Smooth(float edge0, float edge1, float value);
static void MatRong_RegisterZone(MapWorldStream *stream);
static bool LamKinhCitadel_SampleBridge(float x, float z, Vector3 *position, Vector3 *normal);
static void LamKinhCitadel_RegisterZone(MapWorldStream *stream);
static void SyncVillageKitContext(bool shadowPass);
static void BaiDauBeforeBakeCb(bool shadowPass, void *ctx);
static uint64_t BaiDauGroupVariantCb(int groupIndex, void *ctx);
static float LamKinhGroundHeightCb(float x, float z, void *ctx);
static MapSurfaceShader s_villageBatch;
static MapSurfaceShader s_villageStatic;
static int s_villageDebug;

static float Smooth(float edge0, float edge1, float value)
{
    const float t = Clamp((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float RiverBank(float z)
{
    return -80.0f + 13.0f * cosf((z + 29.0f) * 0.032f)
                  + 1.45f * sinf(z * 0.135f + 0.6f)
                  + 0.65f * cosf(z * 0.275f - 1.1f);
}

static float StreamZ(float x)
{
    return -47.0f + 2.0f * sinf((x + 27.0f) * 0.13f);
}

static float PointSegmentDistance(Vector2 point, Vector2 start, Vector2 end)
{
    const Vector2 segment = Vector2Subtract(end, start);
    const float t = Clamp(Vector2DotProduct(Vector2Subtract(point, start), segment) /
                          Vector2LengthSqr(segment), 0.0f, 1.0f);
    return Vector2Distance(point, Vector2Add(start, Vector2Scale(segment, t)));
}

static float RegionalRiverDistance(float x, float z)
{
    float distance = INFINITY;
    const Vector2 point = {x, z};
    for (size_t i = 0; i + 1 < sizeof(kRegionalRiver) / sizeof(kRegionalRiver[0]); ++i)
        distance = fminf(distance, PointSegmentDistance(point, kRegionalRiver[i], kRegionalRiver[i + 1]));
    return distance;
}

static float RicePaddyBasinMask(float x, float z)
{
    const float rect = MapPaddyLayout_BasinMask(&kRiceLayout, x, z, 3.0f);
    // Keep the Lam Kinh approach road (z ≈ 60) raised and dry across the eastern edge.
    const float roadDry = 1.0f - Smooth(2.2f, 4.4f, fabsf(z - 60.0f));
    return rect * (1.0f - roadDry);
}

static float TerrainHeight(float x, float z)
{
    const float bank = Smooth(-3.0f, 4.5f, x - RiverBank(z));
    // Sculpted asymmetric Northern-Vietnam foothill replacing the old smooth radial dome:
    //   - Main NW limestone crest (-60, -84) + secondary E shoulder (-34, -87) + SW rocky spur (-76, -68)
    //   - Diagonal erosion ridges & carved gullies, softly flattened along the guava-grove trail
    //     ((-40,-60) -> (-51,-75) -> (-43,-80)) so story trails stay smoothly walkable.
    const float h1x = (x + 59.0f) / 34.0f, h1z = (z + 83.0f) / 31.0f;
    const float peakMain = 15.2f * (1.0f - Smooth(0.08f, 1.0f, sqrtf(h1x * h1x + h1z * h1z)));
    const float h2x = (x + 33.0f) / 26.0f, h2z = (z + 87.0f) / 25.0f;
    const float peakEast = 10.6f * (1.0f - Smooth(0.10f, 1.0f, sqrtf(h2x * h2x + h2z * h2z)));
    const float h3x = (x + 77.0f) / 21.0f, h3z = (z + 67.0f) / 20.0f;
    const float spurWest = 7.4f * (1.0f - Smooth(0.12f, 1.0f, sqrtf(h3x * h3x + h3z * h3z)));
    float hillBase = fmaxf(peakMain, fmaxf(peakEast, spurWest));
    // Soft smooth-max blend where lobes meet so valleys form organic saddles instead of sharp creases
    const float lobeSum = peakMain * 0.58f + peakEast * 0.34f + spurWest * 0.28f;
    hillBase = fmaxf(hillBase, fminf(15.6f, lobeSum));
    const float hillMask = Smooth(1.2f, 5.5f, hillBase);
    // Ridged spurs & diagonal rain-erosion gullies running down the south-facing slope
    const float ridgeCoord1 = (x + 56.0f) * 0.115f + (z + 78.0f) * 0.068f;
    const float ridgeCoord2 = (x + 48.0f) * 0.065f - (z + 72.0f) * 0.135f;
    const float ridge = (1.0f - fabsf(sinf(ridgeCoord1 + 0.55f * cosf(ridgeCoord2)))) * 2.15f;
    const float gully = -1.35f * powf(0.5f + 0.5f * sinf((x + 62.0f) * 0.155f - (z + 66.0f) * 0.095f), 2.0f);
    const float strata = 0.42f * sinf(hillBase * 1.15f + x * 0.08f);
    // Keep the guava story trail corridor gentle
    const float trailDist = fminf(hypotf(x + 46.0f, z + 68.0f), hypotf(x + 48.0f, z + 76.0f));
    const float sculptFade = Smooth(4.5f, 13.0f, trailDist);
    const float hill = fmaxf(0.0f, hillBase + hillMask * sculptFade * (ridge + gully + strata));

    const float paddy = RicePaddyBasinMask(x, z);
    const float edge = fmaxf(Smooth(48.0f, 88.0f, fabsf(x)), Smooth(47.0f, 91.0f, fabsf(z)));
    const float relief = edge * (1.0f - paddy) *
                         (0.26f * sinf(x * 0.17f + z * 0.05f) + 0.22f * cosf(z * 0.18f));
    const float streamWidth = 2.5f + 0.7f * sinf(x * 0.19f);
    const float stream = 0.42f * (1.0f - Smooth(0.0f, streamWidth, fabsf(z - StreamZ(x)))) *
                         Smooth(-73.0f, -59.0f, x) * (1.0f - Smooth(-19.0f, -13.0f, x));
    return Lerp(-2.2f, YARD_Y + hill + relief - stream - 0.30f * paddy, bank);
}

static float DemWeight(float x, float z)
{
    if (!s_region.heights) return 0.0f;
    const float paddy = RicePaddyBasinMask(x, z);
    return fmaxf(Smooth(96.0f, 226.0f, fabsf(x)), Smooth(90.0f, 221.0f, fabsf(z))) * (1.0f - paddy);
}

// Reaches 1.0 smoothly before the outer edge of s_terrain (|x|=145, |z|=117.5) so
// MAP_SURFACE_TERRAIN and MAP_SURFACE_REGION match seamlessly with zero border line.
static float DemMaterialWeight(float x, float z)
{
    if (!s_region.heights) return 0.0f;
    const float paddy = RicePaddyBasinMask(x, z);
    return fmaxf(Smooth(88.0f, 138.0f, fabsf(x)), Smooth(78.0f, 112.0f, fabsf(z))) * (1.0f - paddy);
}

#include "maps/worlds/bai_dau/lam_kinh_road.inl"

static float ShapeRegionRelief(float x, float z, float demY)
{
    float outY = demY;
    // Soften rigid 30m DEM corner peninsulas right along Sông Chu's waterline (REGIONAL_WATER_Y)
    // via a local 5-point Laplacian round-off + organic alluvial bank meander so river capes curve
    // naturally instead of slicing at 90-degree DEM grid corners.
    const float shoreProx = 1.0f - Smooth(0.0f, 6.5f, fabsf(demY - REGIONAL_WATER_Y));
    if (shoreProx > 0.001f && s_region.heights) {
        const float regW = Smooth(0.15f, 0.85f, DemWeight(x, z));
        if (regW > 0.001f) {
            const float avg = 0.25f * (MapProp_SampleRegionHeight(&s_region, x + 22.0f, z) +
                                       MapProp_SampleRegionHeight(&s_region, x - 22.0f, z) +
                                       MapProp_SampleRegionHeight(&s_region, x, z + 22.0f) +
                                       MapProp_SampleRegionHeight(&s_region, x, z - 22.0f));
            const float meander = 0.58f * sinf(x * 0.036f + z * 0.028f + 0.9f * cosf(z * 0.024f - x * 0.019f))
                                + 0.28f * cosf(x * 0.068f - z * 0.052f);
            outY = Lerp(outY, Lerp(outY, avg, 0.46f) + meander, shoreProx * regW);
        }
    }
    // Add geological ridge crests, diagonal rain-erosion gullies, and limestone ledges on
    // elevated DEM slopes (>5 m) so coarse 30 m SRTM hills break out of smooth clay domes
    // while leaving flat valley floors, roads, and rivers 100% untouched.
    const float elevMask = Smooth(5.0f, 20.0f, outY);
    if (elevMask <= 0.001f) return outY;
    const float r1 = 1.0f - fabsf(sinf(x * 0.0175f + z * 0.0125f + 0.65f * cosf(z * 0.022f - x * 0.014f)));
    const float r2 = 1.0f - fabsf(sinf(x * 0.0310f - z * 0.0240f + 1.1f));
    const float ridge = (r1 * r1 * 5.6f + r2 * 2.4f);
    const float gWave = 0.5f + 0.5f * sinf(x * 0.028f + z * 0.036f + 0.8f * sinf(x * 0.012f));
    const float gully = -3.4f * gWave * gWave;
    const float terrace = 1.35f * sinf(outY * 0.24f + x * 0.018f - z * 0.015f);
    return outY + elevMask * (ridge + gully + terrace);
}

static float BlendedHeight(float x, float z)
{
    const float regional = DemWeight(x, z);
    if (regional >= 1.0f) {
        const float demY = ShapeRegionRelief(x, z, MapProp_SampleRegionHeight(&s_region, x, z));
        return MapWorldStream_ShapeHeight(&s_worldStream, x, z, RoadGrade(x, z, demY));
    }
    const float village = MapZoneData_ApplyHeightStamps(&s_baiDauPatchData, x, z, TerrainHeight(x, z));
    if (regional > 0.0f) {
        float demY = ShapeRegionRelief(x, z, MapProp_SampleRegionHeight(&s_region, x, z));
        // Streamed zones own their final pad elevations, even in the DEM feather.
        float base = Lerp(village, RoadGrade(x, z, demY), regional);
        return MapWorldStream_ShapeHeight(&s_worldStream, x, z, base);
    }
    return village;
}

static float BlendedHeightCb(float x, float z, void *ctx)
{
    (void)ctx;
    return BlendedHeight(x, z);
}

static bool SampleLamKinhTerrain(float x, float z, Vector3 *outPosition, Vector3 *outNormal)
{
    if (MapWorldStream_SamplePatchSurface(&s_worldStream, BlendedHeightCb, NULL,
                                          x, z, outPosition, outNormal)) {
        return true;
    }
    return MapProp_SampleRegionSurface(&s_region, GRID_MIN_X, GRID_MIN_Z, GRID_STEP,
                                       GRID_COLS, GRID_ROWS, BlendedHeightCb, NULL,
                                       x, z, outPosition, outNormal);
}

// Mesh builders must sample the bed underneath a crossing, never the deck.
static float LamKinhTerrainHeightCb(float x, float z, void *ctx)
{
    (void)ctx;
    Vector3 p = {0};
    SampleLamKinhTerrain(x, z, &p, NULL);
    return p.y;
}

static bool SampleLamKinhBridge(float x, float z, Vector3 *position, Vector3 *normal)
{
    if (z >= 4.5f && z <= 13.3f) {
        const MapBridge pond = MapBridge_Foot(kPondStart, kPondEnd, 1.45f, 0.58f);
        const MapBridge rice = MapBridge_Foot(kRiceStart, kRiceEnd, 1.15f, 0.20f);
        if (MapBridge_Sample(&pond, x, z, position, normal) ||
            MapBridge_Sample(&rice, x, z, position, normal)) return true;
    }
    if (!s_region.heights) return false;
    if (x > 2800.0f && LamKinhCitadel_SampleBridge(x, z, position, normal)) return true;
    const MapZoneData *zones[] = {&s_baiDauPatchData, &s_matRongPatchData, &s_lamKinhPatchData};
    for (int i = 0; i < 3 + s_extraZoneCount; ++i) {
        const MapZoneData *data = i < 3 ? zones[i] : &s_extraZones[i - 3].data;
        if (data->propCount && MapZoneData_SampleBridge(data, x, z, LamKinhTerrainHeightCb,
                                                        NULL, position, normal)) return true;
    }
    return false;
}

bool SampleGroundSurfaceLamKinhMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal)
{
    // The open festival stage has four bamboo supports and a low plank floor.
    if (fabsf(x - 24.5f) <= 2.1f && fabsf(z - 4.5f) <= 1.4f) {
        if (outPosition) *outPosition = (Vector3){x, YARD_Y + 0.22f, z};
        if (outNormal) *outNormal = (Vector3){0, 1, 0};
        return true;
    }
    return SampleLamKinhBridge(x, z, outPosition, outNormal) ||
           SampleLamKinhTerrain(x, z, outPosition, outNormal);
}

float GetGroundHeightLamKinhMap(float x, float z)
{
    Vector3 position;
    SampleGroundSurfaceLamKinhMap(x, z, &position, NULL);
    return position.y;
}

bool GetWaterInfoLamKinhMap(float x, float z, float *outSurfaceY, float *outWaterDepth)
{
    if (SampleLamKinhBridge(x, z, NULL, NULL)) return false;
    if (MapWorldStream_GetWaterInfo(&s_worldStream, x, z, outSurfaceY, outWaterDepth)) {
        return true;
    }
    // 1. Ao Làng (village lotus pond)
    if (s_pondWaterSurf.ready) {
        const float dx = (x - s_pondWaterSurf.config.center.x) / fmaxf(s_pondWaterSurf.config.radiusX, 0.1f);
        const float dz = (z - s_pondWaterSurf.config.center.z) / fmaxf(s_pondWaterSurf.config.radiusZ, 0.1f);
        if (dx * dx + dz * dz <= 1.0f) {
            const float surface = s_pondWaterSurf.config.center.y;
            const float depth = fmaxf(0.18f, s_pondWaterSurf.config.maxDepth * (1.0f - 0.65f * (dx * dx + dz * dz)));
            if (outSurfaceY) *outSurfaceY = surface;
            if (outWaterDepth) *outWaterDepth = depth;
            return true;
        }
    }
    // 2. Flooded rice paddies (6 parcels)
    for (int f = 0; f < 6; ++f) {
        if (!s_riceWaterSurf[f].ready) continue;
        const Vector3 c = s_riceWaterSurf[f].config.center;
        if (fabsf(x - c.x) <= s_riceWaterSurf[f].config.radiusX &&
            fabsf(z - c.z) <= s_riceWaterSurf[f].config.radiusZ) {
            const float surface = c.y;
            const float depth = surface - GetGroundHeightLamKinhMap(x, z);
            if (depth > 0.02f) {
                if (outSurfaceY) *outSurfaceY = surface;
                if (outWaterDepth) *outWaterDepth = depth;
                return true;
            }
        }
    }
    // 3. Sông Chu river
    const bool villageRiver = x >= GRID_MIN_X && x <= RiverBank(z) + GRID_STEP && z >= GRID_MIN_Z && z <= GRID_MAX_Z;
    if (!villageRiver && (!s_region.heights || RegionalRiverDistance(x, z) > 114.0f)) return false;
    const float surface = villageRiver ? WATER_Y : REGIONAL_WATER_Y;
    const float depth = surface - GetGroundHeightLamKinhMap(x, z);
    if (depth <= 0.0f) return false;
    if (outSurfaceY) *outSurfaceY = surface;
    if (outWaterDepth) *outWaterDepth = depth;
    return true;
}

void SetWaterInteractorLamKinhMap(Vector3 position, Vector3 velocity, float radius)
{
    if (!s_ready) return;
    if (s_pondWaterSurf.ready) {
        const float dx = (position.x - s_pondWaterSurf.config.center.x) / fmaxf(s_pondWaterSurf.config.radiusX, 0.1f);
        const float dz = (position.z - s_pondWaterSurf.config.center.z) / fmaxf(s_pondWaterSurf.config.radiusZ, 0.1f);
        const float sub = (dx * dx + dz * dz <= 1.15f)
            ? Clamp((s_pondWaterSurf.config.center.y + 0.18f - position.y) / 0.45f, 0.0f, 1.0f)
            : 0.0f;
        MapProp_SetWaterInteractor(&s_pondWaterSurf, position, velocity, radius, sub);
    }
    for (int f = 0; f < 6; ++f) {
        if (!s_riceWaterSurf[f].ready) continue;
        const Vector3 c = s_riceWaterSurf[f].config.center;
        const bool inside = fabsf(position.x - c.x) <= s_riceWaterSurf[f].config.radiusX + 0.5f &&
                            fabsf(position.z - c.z) <= s_riceWaterSurf[f].config.radiusZ + 0.5f;
        const float sub = inside
            ? Clamp((c.y + 0.16f - position.y) / 0.32f, 0.0f, 1.0f)
            : 0.0f;
        MapProp_SetWaterInteractor(&s_riceWaterSurf[f], position, velocity, radius, sub);
    }
    if (s_villageRiverSurf.ready) {
        const bool inRiver = (position.x >= GRID_MIN_X && position.x <= RiverBank(position.z) + GRID_STEP &&
                              position.z >= GRID_MIN_Z && position.z <= GRID_MAX_Z);
        const float sub = inRiver ? Clamp((WATER_Y + 0.18f - position.y) / 0.45f, 0.0f, 1.0f) : 0.0f;
        MapProp_SetWaterInteractor(&s_villageRiverSurf, position, velocity, radius, sub);
    }
}

void AddWaterRippleLamKinhMap(Vector3 position, float radius, float intensity)
{
    if (!s_ready) return;
    if (s_pondWaterSurf.ready) {
        MapProp_AddWaterRipple(&s_pondWaterSurf, position, radius, intensity);
    }
    if (s_villageRiverSurf.ready &&
        position.x >= GRID_MIN_X - radius && position.x <= RiverBank(position.z) + GRID_STEP + radius &&
        position.z >= GRID_MIN_Z - radius && position.z <= GRID_MAX_Z + radius) {
        MapProp_AddWaterRipple(&s_villageRiverSurf, position, radius, intensity);
    }
    for (int f = 0; f < 6; ++f) {
        if (!s_riceWaterSurf[f].ready) continue;
        const Vector3 c = s_riceWaterSurf[f].config.center;
        if (fabsf(position.x - c.x) <= s_riceWaterSurf[f].config.radiusX + radius &&
            fabsf(position.z - c.z) <= s_riceWaterSurf[f].config.radiusZ + radius) {
            MapProp_AddWaterRipple(&s_riceWaterSurf[f], position, radius, intensity);
        }
    }
}

static Vector3 Grounded(float x, float z)
{
    return (Vector3){x, GetGroundHeightLamKinhMap(x, z), z};
}

Vector3 BaiDau_GetAnchor(BaiDauAnchor anchor)
{
    if (anchor < 0 || anchor >= BAI_DAU_ANCHOR_COUNT) anchor = BAI_DAU_HOME_YARD;
    Vector3 position;
    if (LamKinh_FindAnchorById(kAnchors[anchor].id, &position)) return position;
    return Grounded(kAnchors[anchor].x, kAnchors[anchor].z);
}

bool LamKinh_FindAnchorById(const char *anchorId, Vector3 *outPos)
{
    if (!anchorId || !anchorId[0]) return false;
    Vector2 xz = {0};
    if (MapZoneData_FindAnchor(&s_baiDauPatchData, anchorId, &xz) ||
        MapZoneData_FindAnchor(&s_matRongPatchData, anchorId, &xz) ||
        MapZoneData_FindAnchor(&s_lamKinhPatchData, anchorId, &xz)) {
        if (outPos) *outPos = Grounded(xz.x, xz.y);
        return true;
    }
    for (int i = 0; i < s_extraZoneCount; ++i) {
        if (MapZoneData_FindAnchor(&s_extraZones[i].data, anchorId, &xz)) {
            if (outPos) *outPos = Grounded(xz.x, xz.y);
            return true;
        }
    }
    return false;
}

bool LamKinh_HasElevation(void)
{
    return s_region.heights != NULL;
}

Vector3 BaiDau_GetLamKinhEntrance(void)
{
    if (!s_region.heights) return Grounded(PLAY_MAX_X, 60.0f);
    const Vector2 end = kApproach[sizeof(kApproach) / sizeof(kApproach[0]) - 1].b;
    return Grounded(end.x, end.y);
}

static Color PhaseColor(Color color)
{
    return ColorTint(color, s_lighting.current.propTint);
}

typedef struct {
    float road, stream, bank, track;
} VillageSoil;

static float VillageStreamMask(float x, float z)
{
    return (1.0f - Smooth(0.6f, 3.1f, fabsf(z - StreamZ(x)))) *
                   Smooth(-71.0f, -58.0f, x) * (1.0f - Smooth(-17.0f, -12.0f, x));
}

static VillageSoil SampleVillageSoil(float x, float z)
{
    const Vector2 point = {x, z};
    const float edgeWarp = MapFlora_EdgeNoise(x, z);
    VillageSoil soil = {0};
    for (size_t i = 0; i < sizeof(kPaths) / sizeof(kPaths[0]); ++i) {
        const Path *path = &kPaths[i];
        const float distance = PointSegmentDistance(point, path->a, path->b);
        soil.road = fmaxf(soil.road, 1.0f - Smooth(path->halfWidth - 0.85f, path->halfWidth + 1.35f, distance + 0.45f * edgeWarp));
        const float rut = fabsf(distance - 0.30f * path->halfWidth);
        soil.track = fmaxf(soil.track, 1.0f - Smooth(0.20f, 0.70f, rut));
    }
    const float ox = fmaxf(fabsf(x - 15.0f) - 8.0f, 0.0f);
    const float oz = fmaxf(fabsf(z + 11.0f) - 5.0f, 0.0f);
    const float yardDist = hypotf(ox / 7.0f, oz / 10.0f);
    const float yard = 1.0f - Smooth(0.0f, 1.05f, yardDist + 0.28f * edgeWarp);
    soil.road = fmaxf(soil.road, yard * 0.76f);
    soil.track *= 1.0f - yard * 0.9f;
    soil.stream = VillageStreamMask(x, z);
    soil.bank = 1.0f - Smooth(0.2f, 9.2f, x - RiverBank(z) + 0.9f * edgeWarp);
    return soil;
}

static Color LandColor(float x, float y, float z, VillageSoil soil)
{
    const float grain = 0.5f + 0.15f * sinf(x * 0.29f + z * 0.21f) + 0.13f * cosf(z * 0.47f - x * 0.16f);
    Color color = ColorLerp((Color){64, 82, 50, 255}, (Color){102, 113, 68, 255}, grain);
    color = ColorLerp(color, (Color){125, 125, 97, 255}, Smooth(4.0f, 14.0f, y) * 0.58f);
    color = ColorLerp(color, (Color){141, 130, 103, 255}, soil.stream);
    const float southRoad = Smooth(34.0f, 88.0f, z);
    const Color earth = ColorLerp((Color){159, 131, 99, 255}, (Color){150, 102, 76, 255}, southRoad);
    color = ColorLerp(color, ColorBrightness(earth, -soil.track * 0.08f), soil.road);
    const float riceWarp = 0.55f * MapFlora_EdgeNoise(x, z);
    const float edge = fminf(x - 76.0f, 116.5f - x);
    const float rice = Smooth(-1.6f, 1.0f, edge + riceWarp) * Smooth(-55.2f, -52.8f, z + riceWarp) *
                       (1.0f - Smooth(77.8f, 80.2f, z + riceWarp)) * (1.0f - soil.road);
    color = ColorLerp(color, (Color){106, 100, 64, 255}, rice);
    return ColorLerp(color, (Color){139, 124, 100, 255}, soil.bank * 0.91f);
}

// Authored woodland envelopes on the DEM slopes. These are landscape
// art masks, not surveyed land cover. A shared weight ties tree placement
// to the distant ground color underneath the canopy.
typedef struct {
    float x, z, rx, rz, density;
} WoodlandPatch;

static const WoodlandPatch kValleyWoodland[] = {
    {-192.0f, -110.0f, 65.0f, 85.0f, 0.82f},
    {-247.0f,  -35.0f, 76.0f, 82.0f, 0.88f},
    {-299.0f, -154.0f, 90.0f, 96.0f, 0.78f},
    {-137.0f, -229.0f, 98.0f, 62.0f, 0.83f},
    {  29.0f, -198.0f, 98.0f, 72.0f, 0.84f},
    { 112.0f, -125.0f, 78.0f, 68.0f, 0.82f},
    { 169.0f, -158.0f, 84.0f, 96.0f, 0.80f},
    { 236.0f,   14.0f, 81.0f, 70.0f, 0.68f},
};

static float ValleyWoodland(float x, float z)
{
    if (x < -395.0f || x > 325.0f || z < -310.0f || z > 100.0f) return 0.0f;

    const float warpX = 9.3f * sinf(z * 0.053f) + 4.1f * cosf((x + z) * 0.11f);
    const float warpZ = 8.1f * sinf(x * 0.047f) - 4.3f * cosf((x - z) * 0.091f);
    float cover = 0.0f;
    for (size_t i = 0; i < sizeof(kValleyWoodland) / sizeof(kValleyWoodland[0]); ++i) {
        const WoodlandPatch patch = kValleyWoodland[i];
        const float dx = (x + warpX - patch.x) / patch.rx;
        const float dz = (z + warpZ - patch.z) / patch.rz;
        cover = fmaxf(cover, patch.density * (1.0f - Smooth(0.38f, 1.10f, dx*dx + dz*dz)));
    }
    const float glade = Smooth(0.16f, 0.77f, 0.5f + 0.27f * sinf(x * 0.078f + z * 0.041f)
                                                        + 0.20f * cosf(x * 0.11f - z * 0.065f));
    return cover * (0.45f + 0.55f * glade);
}

static Color RegionColor(float x, float y, float z, Vector3 normal)
{
    const float grain = Clamp(0.50f + 0.17f * sinf(x * 0.044f + z * 0.023f)
                           + 0.16f * cosf(z * 0.046f - x * 0.033f)
                           + 0.12f * sinf(x * 0.014f + z * 0.012f), 0.0f, 1.0f);
    const float upland = Smooth(26.0f, 115.0f, y);
    const float scree = fmaxf(Smooth(160.0f, 360.0f, y), (1.0f - Smooth(0.66f, 0.86f, normal.y)) * 0.82f);
    // Cool sage-slate mountain base (#778B83 family) instead of yellow-grey hill wash
    Color color = ColorLerp((Color){68, 92, 68, 255}, (Color){96, 112, 82, 255}, grain);
    color = ColorLerp(color, ColorLerp((Color){54, 82, 72, 255}, (Color){88, 108, 98, 255}, grain), upland * 0.82f);
    color = ColorLerp(color, ColorLerp((Color){88, 96, 92, 255}, (Color){124, 124, 114, 255}, grain), scree * 0.74f);
    const float canopy = fmaxf(ValleyWoodland(x, z) * Smooth(-0.9f, 2.4f, y), RoadWoodland(x, z)) * Smooth(0.65f, 0.88f, normal.y);
    const Color forestFloor = ColorLerp((Color){49, 74, 49, 255}, (Color){79, 98, 61, 255}, grain);
    color = ColorLerp(color, forestFloor, canopy * 0.74f);
    color = ColorLerp(color, (Color){138, 127, 98, 255}, 0.46f * (1.0f - Smooth(-21.0f, -1.0f, y)));
    return color;
}

static bool InsideVillageTerrain(float x, float z)
{
    return x >= GRID_MIN_X && x <= GRID_MAX_X && z >= GRID_MIN_Z && z <= GRID_MAX_Z;
}

static Model CreateGroundMeshEx(const float *xs, int cols, const float *zs, int rows,
                                bool region, const MapRegionPatch *snapPatch)
{
    Mesh mesh = {0};
    mesh.vertexCount = rows * cols;
    mesh.triangleCount = 2 * (rows - 1) * (cols - 1);
    mesh.vertices = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.normals = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.colors = MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.normals || !mesh.colors || !mesh.indices) {
        MemFree(mesh.vertices);
        MemFree(mesh.texcoords);
        MemFree(mesh.normals);
        MemFree(mesh.colors);
        MemFree(mesh.indices);
        return (Model){0};
    }
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < cols; ++col) {
            const int i = row * cols + col;
            const float x = xs[col];
            const float z = zs[row];
            const float yBase = snapPatch
                ? MapProp_SnapRegionPatchBorderHeight(&s_region, snapPatch, x, z, BlendedHeightCb, NULL)
                : BlendedHeight(x, z);
            // Watertight 1-quad underground skirt along the village/region boundary eliminates any
            // 1-pixel rasterization crack between s_villageTerrain and s_villageRegion pipelines.
            const bool interiorSkirtVert = (region && !snapPatch &&
                                            x > GRID_MIN_X + 0.1f && x < GRID_MAX_X - 0.1f &&
                                            z > GRID_MIN_Z + 0.1f && z < GRID_MAX_Z - 0.1f);
            const float y = interiorSkirtVert ? (yBase - 0.05f) : yBase;
            const float blend = region ? 1.0f : DemMaterialWeight(x, z);
            const VillageSoil soil = blend < 1.0f ? SampleVillageSoil(x, z) : (VillageSoil){0};
            Vector3 distantNormal = {0, 1, 0};
            if (blend > 0.0f) {
                float nStep = 12.0f;
                if (snapPatch) {
                    const float edgeDist = fminf(fminf(x - snapPatch->minX, snapPatch->maxX - x),
                                                 fminf(z - snapPatch->minZ, snapPatch->maxZ - z));
                    nStep = Lerp(12.0f, 2.5f, Smooth(0.0f, 18.0f, edgeDist));
                }
                const float dx = BlendedHeight(x + nStep, z) - BlendedHeight(x - nStep, z);
                const float dz = BlendedHeight(x, z + nStep) - BlendedHeight(x, z - nStep);
                distantNormal = Vector3Normalize((Vector3){-dx, 2.0f * nStep, -dz});
            }
            const Color regionalColor = RegionColor(x, y, z, distantNormal);
            Color color = blend < 1.0f ? ColorLerp(LandColor(x, y, z, soil), regionalColor, blend)
                                       : regionalColor;
            mesh.vertices[i * 3] = x;
            mesh.vertices[i * 3 + 1] = y;
            mesh.vertices[i * 3 + 2] = z;
            // The shared border uses the same blended gradient in both meshes.
            mesh.texcoords[i * 2] = region ? x / 5.4f : soil.bank;
            mesh.texcoords[i * 2 + 1] = region ? z / 5.4f : blend;
            Vector3 normal = distantNormal;
            if (blend < 1.0f) {
                const float right = BlendedHeight(x + 0.75f, z) - BlendedHeight(x - 0.75f, z);
                const float down = BlendedHeight(x, z + 0.75f) - BlendedHeight(x, z - 0.75f);
                normal = Vector3Normalize(Vector3Lerp(Vector3Normalize((Vector3){-right, 1.5f, -down}),
                                                      distantNormal, blend));
            }
            mesh.normals[i * 3] = normal.x;
            mesh.normals[i * 3 + 1] = normal.y;
            mesh.normals[i * 3 + 2] = normal.z;
            mesh.colors[i * 4] = color.r;
            mesh.colors[i * 4 + 1] = color.g;
            mesh.colors[i * 4 + 2] = color.b;
            mesh.colors[i * 4 + 3] = region ? 255 : (unsigned char)(255.0f * MeadowHabitat(x, z));
        }
    }
    unsigned short *index = mesh.indices;
    for (int row = 0; row < rows - 1; ++row) {
        for (int col = 0; col < cols - 1; ++col) {
            if (region && !snapPatch) {
                const float mx = 0.5f * (xs[col] + xs[col + 1]);
                const float mz = 0.5f * (zs[row] + zs[row + 1]);
                // Leave a 1-quad underground skirt tucked beneath s_terrain's perimeter (GRID_STEP=2.5m)
                // so no 1-pixel sky crack can ever open along x=+-145 or z=+-117.5.
                const bool strictlyInsideVillage =
                    mx > GRID_MIN_X + GRID_STEP && mx < GRID_MAX_X - GRID_STEP &&
                    mz > GRID_MIN_Z + GRID_STEP && mz < GRID_MAX_Z - GRID_STEP;
                if (strictlyInsideVillage || MapWorldStream_IsInsideAnyPatch(&s_worldStream, mx, mz))
                    continue;
            }
            const unsigned short a = (unsigned short)(row * cols + col);
            const unsigned short b = (unsigned short)(a + 1);
            const unsigned short c = (unsigned short)(a + cols);
            const unsigned short d = (unsigned short)(c + 1);
            *index++ = a; *index++ = c; *index++ = b;
            *index++ = b; *index++ = c; *index++ = d;
        }
    }
    mesh.triangleCount = (int)(index - mesh.indices) / 3;
    UploadMesh(&mesh, false);
    return LoadModelFromMesh(mesh);
}

static Model CreateGroundMesh(const float *xs, int cols, const float *zs, int rows, bool region)
{
    return CreateGroundMeshEx(xs, cols, zs, rows, region, NULL);
}

static Model CreatePatchGroundMeshCb(const float *xs, int cols, const float *zs, int rows, void *ctx)
{
    return CreateGroundMeshEx(xs, cols, zs, rows, true, (const MapRegionPatch *)ctx);
}

static Texture2D CreateTerrainGrain(const MapMeadowPlacement *grass, int count)
{
    return MapProp_BakeTerrainMaskTexture(&(MapTerrainMaskBakeConfig){
        .width = 2048, .height = 1536,
        .minX = GRID_MIN_X, .maxX = GRID_MAX_X, .minZ = GRID_MIN_Z, .maxZ = GRID_MAX_Z,
        .grainImagePath = "assets/textures/grass_ground_diffuse.png",
        .yardCenter = {15.0f, -11.0f},
        .yardInnerRx = 8.0f, .yardOuterRx = 15.0f,
        .yardInnerRz = 5.0f, .yardOuterRz = 15.0f,
        .yardIntensity = 194.0f,
        .paths = kPaths, .pathCount = (int)(sizeof(kPaths) / sizeof(kPaths[0])),
        .meadowPlacements = grass, .meadowCount = count,
    });
}

static Model CreateTerrain(void)
{
    float xs[GRID_COLS];
    float zs[GRID_ROWS];
    for (int i = 0; i < GRID_COLS; ++i) xs[i] = GRID_MIN_X + i * GRID_STEP;
    for (int i = 0; i < GRID_ROWS; ++i) zs[i] = GRID_MIN_Z + i * GRID_STEP;
    return CreateGroundMesh(xs, GRID_COLS, zs, GRID_ROWS, false);
}

static Model CreateRegionTileMeshCb(const float *xs, int cols, const float *zs, int rows, void *ctx)
{
    (void)ctx;
    return CreateGroundMesh(xs, cols, zs, rows, true);
}

static void ExtraZoneSyncKitCb(bool shadowPass, void *ctx)
{
    (void)ctx;
    SyncVillageKitContext(shadowPass);
}

static bool CreateRegion(void)
{
    MapPatchVFS_Init(&s_worldVfs, "assets/worlds/lam_kinh", "patches/lam_kinh", "WUXING_LAM_KINH_PATCH_DIR");
    const bool hasManifest = MapWorldManifest_LoadFromVFS(&s_worldManifest, &s_worldVfs);
    const char *elevPath = (hasManifest && s_worldManifest.elevationAsset[0])
        ? s_worldManifest.elevationAsset
        : "assets/maps/lam_kinh/elevation.bin";
    char patchedElev[MAP_PATCH_VFS_PATH_CAP];
    if (MapPatchVFS_ResolveFile(&s_worldVfs, "elevation.bin", patchedElev, sizeof(patchedElev))) {
        elevPath = patchedElev;
    }

    const char *noDEM = getenv("WUXING_BAI_DAU_NO_DEM");
    if ((noDEM && strcmp(noDEM, "1") == 0) ||
        !MapProp_LoadRegionElevation(&s_region, elevPath,
                                     GRID_STEP, GRID_MIN_X, GRID_MIN_Z, GRID_MAX_X, GRID_MAX_Z))
        return false;
    s_region.waterLevelY = REGIONAL_WATER_Y;
    s_region.hasWaterLevel = true;

    // Register streamed sub-zones from manifest (supporting base + post-release patch expansions).
    s_extraZoneCount = 0;
    bool regMatRong = false;
    bool regLamKinh = false;
    if (hasManifest && s_worldManifest.zoneCount > 0) {
        const MapDataZoneHost dataHost = {
            .region = &s_region,
            .buildPatchMesh = CreatePatchGroundMeshCb,
            .sampleGroundY = LamKinhTerrainHeightCb,
            .groundCtx = NULL,
            .staticShader = &s_villageStatic,
            .batchShader = &s_villageBatch,
            .debugView = &s_villageDebug,
            .timeSec = &s_time,
            .variantFn = BaiDauGroupVariantCb,
            .variantCtx = NULL,
            .beforeBakeFn = BaiDauBeforeBakeCb,
            .beforeBakeCtx = NULL,
            .syncKitContext = ExtraZoneSyncKitCb,
            .syncKitCtx = NULL,
        };
        for (int i = 0; i < s_worldManifest.zoneCount; ++i) {
            const MapManifestZoneEntry *e = &s_worldManifest.zones[i];
            if (strcmp(e->builder, "bai_dau") == 0) {
                MapZoneData_LoadFromVFS(&s_baiDauPatchData, &s_worldVfs, e->id, e->file);
            } else if (strcmp(e->builder, "hang_mat_rong") == 0) {
                MapZoneData_LoadFromVFS(&s_matRongPatchData, &s_worldVfs, e->id, e->file);
                MatRong_RegisterZone(&s_worldStream);
                regMatRong = true;
            } else if (strcmp(e->builder, "thanh_lam_kinh") == 0) {
                MapZoneData_LoadFromVFS(&s_lamKinhPatchData, &s_worldVfs, e->id, e->file);
                LamKinhCitadel_RegisterZone(&s_worldStream);
                regLamKinh = true;
            } else if (s_extraZoneCount < MAP_ZONE_MAX_MANIFEST_ZONES) {
                MapDataZoneRuntime *rt = &s_extraZones[s_extraZoneCount];
                memset(rt, 0, sizeof(*rt));
                if (MapZoneData_LoadFromVFS(&rt->data, &s_worldVfs, e->id, e->file) &&
                    MapDataZone_Register(rt, &s_worldStream, &dataHost)) {
                    s_extraZoneCount++;
                    TraceLog(LOG_INFO, "WORLD_VFS: Registered data-driven expansion zone=%s", e->id);
                } else {
                    MapDataZone_Destroy(rt);
                }
            }
        }
    }
    if (!regMatRong) MatRong_RegisterZone(&s_worldStream);
    if (!regLamKinh) LamKinhCitadel_RegisterZone(&s_worldStream);

    if (!MapProp_BuildRegionTiles(&s_region, GRID_MIN_X, GRID_MIN_Z, GRID_STEP,
                                  GRID_COLS, GRID_ROWS, REGION_TILE_CELLS,
                                  CreateRegionTileMeshCb, NULL))
        return false;

    // Build lightweight 30m proxy patches so unloaded distant zones keep a continuous horizon.
    for (int i = 0; i < s_worldStream.zoneCount; ++i) {
        MapRegionPatch *patch = s_worldStream.zones[i].desc.terrainPatch;
        if (patch) {
            MapProp_BuildRegionPatchMesh(patch, true, s_region.stepX, CreatePatchGroundMeshCb, patch);
        }
    }
    return true;
}

static float UnitHash(uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    return (float)(value & 0xffffu) / 65535.0f;
}

#include "maps/worlds/bai_dau/bai_dau_flora.inl"

static bool OnApproach(float x, float z, float clearance)
{
    if (x < ROAD_START-clearance || z < 25.0f || z > 292.0f) return false;
    const Vector2 point = {x,z};
    // Only inspect spans that can contain this point along the east-west axis.
    int first = (int)floorf((x - clearance - ROAD_START)/ROAD_STEP);
    if (first < 0) first = 0;
    if (first > ROAD_LEGS) first = ROAD_LEGS;
    for (int i = first; i < ROAD_TOTAL && s_road[i].a.x <= x+clearance; ++i) {
        const Path *path = &s_road[i];
        const float margin = fminf(clearance, path->halfWidth + clearance - 3.4f);
        if (PointSegmentDistance(point, path->a, path->b) < margin) return true;
    }
    return false;
}

// Shared organic woodland grove field used by both outer forest placement and the baked
// regional canopy macro map (u_regionMacroTex.a) so groves cluster in moist foothills/bends
// with wide grassy clearings between them AND have matching understory ground footprints.
static float RegionalGroveMask(float x, float z)
{
    const float w0 = sinf(x * 0.0072f + z * 0.0056f + 0.7f * cosf(z * 0.0095f - x * 0.0042f));
    const float w1 = cosf(x * 0.0058f - z * 0.0084f + 0.6f * sinf(x * 0.011f));
    const float w2 = 0.35f * sinf(x * 0.0175f - z * 0.0145f + 1.2f);
    return Clamp(0.50f + 0.42f * (w0 * w1) + 0.28f * w2, 0.0f, 1.0f);
}

static void AddForestTree(MapTreePlacement *trees, int *count, float x, float z,
                          uint32_t seed, bool authored, float woodland)
{
    if (*count >= REGION_TREE_LIMIT) return;
    if (!authored && fabsf(x-2970)<79 && z>29 && z<190) return;
    if (fabsf(x-2970)<73 && z>32 && z<104) return;
    // Account for crown reach along the cave portals and the shrine approach.
    if (fabsf(x + 20.0f) < 10.0f && z > -231.0f && z < -161.0f) return;
    Vector3 ground, normal;
    SampleGroundSurfaceLamKinhMap(x, z, &ground, &normal);
    if (ground.y < -6.5f || (authored && ground.y < WATER_Y) || normal.y < 0.52f ||
        MapWorldStream_IsFoliageExcluded(&s_worldStream, x, z) ||
        MapZoneData_IsFoliageExcluded(&s_baiDauPatchData, x, z) ||
        OnApproach(x, z, 9.0f) || GetWaterInfoLamKinhMap(x, z, NULL, NULL)) return;

    const float variant = UnitHash(seed);
    const float formRoll = UnitHash(seed + 431u);
    const float sizeRoll = UnitHash(seed + 183u);
    const float aspectRoll = UnitHash(seed + 61u);
    const float layered = Clamp(woodland, 0.0f, 1.0f);
    const float baseScale = (0.76f + 0.36f * sizeRoll) * (1.0f + 0.26f * layered);

    // 5 explicit botanical silhouette proportions break uniform "mushroom-tree" rows:
    //   40% standard mature | 20% wide low spreading | 15% tall narrow | 15% low sapling | 10% landmark/riparian
    float scaleXZ, scaleY;
    MapTreeArchetype type = (authored || woodland > 0.13f || (fabsf(x) < 235.0f && fabsf(z) < 180.0f))
        ? MAP_TREE_VALLEY_BROADLEAF : MAP_TREE_MEADOW_OAK;

    if (formRoll < 0.40f) {
        // 40% Standard mature canopy
        scaleXZ = baseScale * (0.90f + 0.28f * sizeRoll);
        scaleY  = baseScale * (0.92f + 0.24f * aspectRoll);
    } else if (formRoll < 0.60f) {
        // 20% Wide low spreading crown
        scaleXZ = baseScale * (1.24f + 0.34f * sizeRoll);
        scaleY  = baseScale * (0.70f + 0.20f * aspectRoll);
        if (!authored) type = MAP_TREE_VALLEY_BROADLEAF;
    } else if (formRoll < 0.75f) {
        // 15% Tall slender silhouette (keep gnarled cliff-pine strictly on mountain slopes > 42m;
        // lowland valley groves stay lush full-canopy slender broadleafs — never bare poles!)
        scaleXZ = baseScale * (0.72f + 0.18f * sizeRoll);
        scaleY  = baseScale * (1.20f + 0.26f * aspectRoll);
        if (!authored && ground.y > 42.0f) type = MAP_TREE_ANCIENT_PINE;
        else if (!authored) type = MAP_TREE_VALLEY_BROADLEAF;
    } else if (formRoll < 0.90f) {
        // 15% Low bushy sapling / understory skirt tree
        scaleXZ = baseScale * (0.50f + 0.24f * sizeRoll);
        scaleY  = baseScale * (0.44f + 0.24f * aspectRoll);
        if (!authored) type = MAP_TREE_VALLEY_BROADLEAF;
    } else {
        // 10% Ancient landmark / lush riparian willow or highland bamboo accent
        scaleXZ = baseScale * (1.16f + 0.32f * sizeRoll);
        scaleY  = baseScale * (1.02f + 0.26f * aspectRoll);
        if (!authored && ground.y < -4.5f && RegionalRiverDistance(x, z) < 130.0f && variant < 0.45f)
            type = MAP_TREE_WEEPING_WILLOW;
        else if (!authored && variant < 0.32f)
            type = MAP_TREE_BAMBOO;
        else
            type = MAP_TREE_VALLEY_BROADLEAF;
    }

    if (ground.y > 55.0f && variant > 0.58f) type = MAP_TREE_ANCIENT_PINE;
    else if (!authored && variant < 0.10f && formRoll >= 0.75f) type = MAP_TREE_BAMBOO;

    const Color sunlit = ColorLerp((Color){136, 168, 106, 255}, (Color){204, 220, 138, 255}, variant);
    const Color sheltered = ColorLerp((Color){104, 140, 88, 255}, (Color){170, 192, 118, 255}, variant);
    Color canopyTint = ColorLerp(sunlit, sheltered, layered);
    // Natural multi-species highland foliage accents (warm olive-ochre & deep sage canopies)
    if (!authored && type != MAP_TREE_BAMBOO && UnitHash(seed + 997u) > 0.78f)
        canopyTint = ColorLerp(canopyTint, (Color){194, 174, 96, 255}, 0.38f);
    trees[(*count)++] = (MapTreePlacement){
        .position = ground,
        .scaleXZ = scaleXZ,
        .scaleY = scaleY,
        .rotationDeg = variant * 360.0f,
        .phase = UnitHash(seed + 1723u),
        .canopyTint = canopyTint,
        .archetype = type,
    };
}

static bool InValleyWoodlandGrid(float x, float z)
{
    return x >= -395.0f && x < 325.0f && z >= -310.0f && z < 100.0f;
}

static void AddValleyWoodland(MapTreePlacement *trees, int *count)
{
    // Drive mountain & foothill tree placement from shared terrain masks (elevation, slope,
    // curvature/concavity, and gully flow accumulation) so trees climb up moist gullies onto
    // mountain mid-slopes while steep convex limestone spurs stay exposed and ridge crests
    // break into natural asymmetric groves instead of a uniform ring.
    const int begin = *count;
    const float spacing = 7.6f;
    for (int row = 0; row < 54; ++row) {
        for (int col = 0; col < 95; ++col) {
            const uint32_t seed = (uint32_t)(row * 487 + col * 13 + 32171);
            const float x = -395.0f + spacing * (col + 0.14f + 0.72f * UnitHash(seed + 11u));
            const float z = -310.0f + spacing * (row + 0.14f + 0.72f * UnitHash(seed + 147u));
            if (InsideVillageTerrain(x, z)) continue;
            const float woodland = ValleyWoodland(x, z);
            if (woodland < 0.13f) continue;
            Vector3 gPos, gN;
            SampleGroundSurfaceLamKinhMap(x, z, &gPos, &gN);
            const float yc = gPos.y;
            // Tight local concavity (4.5 m) plus shared drainage-gully flow mask so dome-scale
            // negative curvature does not wipe out mid-slope gully vegetation.
            const float avgN = 0.25f * (BlendedHeight(x + 4.5f, z) + BlendedHeight(x - 4.5f, z) +
                                        BlendedHeight(x, z + 4.5f) + BlendedHeight(x, z - 4.5f));
            const float localConc = Clamp((avgN - yc) * 0.65f + 0.56f, 0.0f, 1.0f);
            const float fx = 0.82f * x - 0.57f * z, fz = 0.57f * x + 0.82f * z;
            const float gullyFlow = 1.0f - fabsf(sinf(fx * 0.068f + 1.2f * cosf(fz * 0.036f)) *
                                                 cosf(fz * 0.048f - 0.9f * sinf(fx * 0.031f)));
            const float moisture = Clamp(localConc * 0.55f + Smooth(0.28f, 0.82f, gullyFlow) * 0.55f, 0.0f, 1.0f);
            // Steep dry convex spurs stay exposed weathered karst; moist gullies carry woodland up the flank
            const float steepRock = (1.0f - Smooth(0.50f, 0.78f, gN.y)) * (1.0f - Smooth(0.42f, 0.72f, moisture));
            // Break up even summit ridge halos using coarse organic grove clustering
            const float ridgeBand = Smooth(31.0f, 43.0f, yc);
            const float ridgeCluster = Smooth(0.24f, 0.80f, 0.5f + 0.5f * sinf(x * 0.072f + z * 0.048f + 0.8f * cosf(x * 0.037f)));
            const float ridgeMod = Lerp(1.0f, 0.16f + 0.84f * ridgeCluster, ridgeBand);
            const float acceptProb = Clamp(woodland * (0.42f + 0.96f * moisture) * (1.0f - 0.78f * steepRock) * ridgeMod, 0.0f, 0.96f);
            if (UnitHash(seed + 347u) > acceptProb) continue;
            AddForestTree(trees, count, x, z, seed, false, woodland);
        }
    }
    TraceLog(LOG_INFO, "LAM_KINH_WOODLAND: valley=%d", *count - begin);
}

#include "maps/worlds/bai_dau/lam_kinh_road_flora.inl"

static void CreateForest(void)
{
    MapTreePlacement *trees = MemAlloc(REGION_TREE_LIMIT * sizeof(MapTreePlacement));
    if (!trees) return;
    int count = 0;
    for (size_t i = 0; i < sizeof(kBroadleafPosition) / sizeof(kBroadleafPosition[0]); ++i)
        AddForestTree(trees, &count, kBroadleafPosition[i].x, kBroadleafPosition[i].y, (uint32_t)i + 77u, true, 0.0f);
    // Foothill midground woodland belt across the sculpted NW hill flanks (mid-layer depth
    // between village hamlet and distant mountain range, respecting slope & guava trail clearings).
    {
        static const Vector2 kHillWoodland[] = {
            {-82.0f, -58.0f}, {-74.5f, -63.0f}, {-68.5f, -58.5f}, {-63.0f, -64.5f},
            {-77.5f, -72.0f}, {-71.0f, -75.5f}, {-65.5f, -71.5f}, {-58.0f, -70.0f},
            {-63.5f, -81.0f}, {-55.5f, -83.5f}, {-69.0f, -85.5f}, {-76.5f, -82.0f},
            {-45.0f, -66.0f}, {-35.5f, -68.5f}, {-31.5f, -75.0f}, {-26.5f, -79.5f},
            {-38.0f, -81.5f}, {-33.5f, -88.0f}, {-24.0f, -86.5f}, {-52.0f, -92.5f},
            {-61.5f, -94.0f}, {-43.5f, -93.0f}, {-85.5f, -66.0f}, {-81.0f, -77.5f},
        };
        for (size_t i = 0; i < sizeof(kHillWoodland) / sizeof(kHillWoodland[0]); ++i) {
            const float tx = kHillWoodland[i].x, tz = kHillWoodland[i].y;
            if (VillageRoadClearance(tx, tz) < 2.4f) continue;
            AddForestTree(trees, &count, tx, tz, 44119u + (uint32_t)i * 73u, true, 0.72f);
        }
    }
    for (size_t i = 0; i < sizeof(kBambooGroves) / sizeof(kBambooGroves[0]); ++i) {
        count += MapFlora_AppendBambooGrove(trees + count, REGION_TREE_LIMIT - count,
                                           kBambooGroves[i], (uint32_t)i * 113u + 5053u, SampleFertileGround);
    }

    if (s_region.heights) {
        // Reserve room before the background tree sweep fills the pool.
        // Irregular woodland belts frame the skyline beyond the shrines.
        for (int row = 0; row < 3; ++row) {
            for (int i = 0; i < 23; ++i) {
                const uint32_t seed = 179923u + row*31u + i;
                AddForestTree(trees,&count,2880+8.0f*i+UnitHash(seed)*4,
                              24-10.5f*row-UnitHash(seed+1)*4,seed,true,1.0f);
            }
        }
        for (int side = -1; side <= 1; side += 2) {
            for (int i = 0; i < 9; ++i) {
                const uint32_t seed = 179500u+17*side+i;
                AddForestTree(trees,&count,2970+side*(45+UnitHash(seed)*14),
                              106+8.6f*i+UnitHash(seed+3)*3,seed,true,0.94f);
            }
            AddForestTree(trees,&count,2970+side*14,196,179650u+side,true,1.0f);
        }
        AddValleyWoodland(trees, &count);
        const int before = count;
        PlantRoadWoods(trees, &count);
        TraceLog(LOG_INFO, "LAM_KINH_WOODLAND: roadside=%d", count-before);
        // Organic asymmetric woodland groves across Sông Chu's opposite bank & surrounding hills:
        // coarse grove centers spawn tight multi-story clusters (5..10 mature + sapling trees)
        // separated by wide open grassy hillsides so distant vistas read as real forests & glades
        // instead of evenly spaced isolated dots.
        for (int row = 0; row <= 32; ++row) {
            for (int col = 0; col <= 72; ++col) {
                const uint32_t seed = (uint32_t)(row * 257 + col * 19 + 3401);
                const float gx = -660.0f + 58.0f * col + 46.0f * (UnitHash(seed + 771u) - 0.5f);
                const float gz = -1080.0f + 58.0f * row + 46.0f * (UnitHash(seed + 419u) - 0.5f);
                if (InsideVillageTerrain(gx, gz) || (InValleyWoodlandGrid(gx, gz) && ValleyWoodland(gx, gz) >= 0.13f) ||
                    (gx > 2825.0f && gx < 3100.0f && gz > 130.0f && gz < 400.0f)) continue;
                const float h = BlendedHeight(gx, gz);
                if (h < REGIONAL_WATER_Y + 1.4f || (h > 105.0f && ValleyWoodland(gx, gz) < 0.08f)) continue;
                const float grove = RegionalGroveMask(gx, gz);
                const float nearBankBonus = (RegionalRiverDistance(gx, gz) < 165.0f && h < 12.0f) ? 0.12f : 0.0f;
                const float gate = (hypotf(gx, gz) < 260.0f) ? 0.44f : 0.56f;
                if (grove + nearBankBonus < gate) continue;
                if (UnitHash(seed) < 0.24f) continue;

                const int members = 5 + (int)(UnitHash(seed + 53u) * 6.0f); // 5..10 trees per grove
                const float groveSpread = 12.0f + 14.0f * UnitHash(seed + 89u);
                const float groveAng = UnitHash(seed + 101u) * 6.2831853f;
                const float ca = cosf(groveAng), sa = sinf(groveAng);
                for (int k = 0; k < members; ++k) {
                    const uint32_t ks = seed + (uint32_t)k * 1013u + 17u;
                    // Asymmetric elongated grove footprint (denser mature core + sprawling sapling skirt)
                    const float rNorm = (k == 0) ? 0.0f : powf(UnitHash(ks + 11u), 0.72f);
                    const float th = UnitHash(ks + 29u) * 6.2831853f;
                    const float lx = cosf(th) * rNorm * groveSpread * 1.25f;
                    const float lz = sinf(th) * rNorm * groveSpread * 0.78f;
                    const float tx = gx + lx * ca - lz * sa;
                    const float tz = gz + lx * sa + lz * ca;
                    if (InsideVillageTerrain(tx, tz)) continue;
                    // Core trees get higher woodland score (taller/fuller); fringe members skew bushier
                    const float memberWoodland = Clamp(0.85f - 0.55f * rNorm, 0.15f, 0.90f);
                    AddForestTree(trees, &count, tx, tz, ks, false, memberWoodland);
                }
            }
        }
        // Outer regional mountain foothill groves (compact 4-tree asymmetric clusters on mid-elevation slopes)
        for (int r = 1; r < s_region.rows; r += 5) {
            for (int c = 1; c < s_region.cols; c += 5) {
                const uint32_t seed = (uint32_t)(r * s_region.cols + c + 13209);
                if (UnitHash(seed) < 0.34f) continue;
                const float gx = s_region.minX + s_region.stepX * c + 77.0f * (UnitHash(seed + 112u) - 0.5f);
                const float gz = s_region.minZ + s_region.stepZ * r + 77.0f * (UnitHash(seed + 592u) - 0.5f);
                if (gx >= -750.0f && gx <= 3500.0f && gz >= -1160.0f && gz <= 710.0f) continue;
                const float gh = BlendedHeight(gx, gz);
                if (gh < 9.0f || gh > 165.0f) continue;
                if (RegionalGroveMask(gx, gz) < 0.54f) continue;
                for (int k = 0; k < 4; ++k) {
                    const uint32_t ks = seed + (uint32_t)k * 997u;
                    const float ox = (k == 0) ? 0.0f : (22.0f * (UnitHash(ks + 13u) - 0.5f));
                    const float oz = (k == 0) ? 0.0f : (22.0f * (UnitHash(ks + 41u) - 0.5f));
                    AddForestTree(trees, &count, gx + ox, gz + oz, ks, false, 0.55f);
                }
            }
        }
        // Curated ancient sacred grove (Rừng cổ thụ Lam Kinh) around Thành Lam Kinh, Vĩnh Lăng & Núi Dầu
        static const float kLamKinhGrove[][2] = {
            {2914.0f, 168.0f}, {2918.0f, 146.0f}, {2914.0f, 122.0f}, {2922.0f, 102.0f},
            {3026.0f, 168.0f}, {3022.0f, 144.0f}, {3026.0f, 118.0f}, {3018.0f,  98.0f},
            {2912.0f,  24.0f}, {2934.0f,  18.0f}, {2956.0f,  22.0f}, {2978.0f,  16.0f},
            {3002.0f,  20.0f}, {3028.0f,  24.0f}, {2944.0f,   4.0f}, {2990.0f,   2.0f},
            {2842.0f, 150.0f}, {2846.0f, 134.0f}, {2862.0f, 132.0f}, {2880.0f, 136.0f},
            {2844.0f, 174.0f}, {2888.0f, 158.0f},
            {2920.0f, 202.0f}, {2942.0f, 202.0f}, {3018.0f, 202.0f}, {3036.0f, 200.0f},
            {2932.0f, 246.0f}, {3004.0f, 246.0f}, {3022.0f, 248.0f},
        };
        for (size_t i = 0; i < sizeof(kLamKinhGrove) / sizeof(kLamKinhGrove[0]); ++i) {
            AddForestTree(trees, &count, kLamKinhGrove[i][0], kLamKinhGrove[i][1],
                          99301u + (uint32_t)i * 73u, true, 0.95f);
        }
    }
    const float forestDrawDist = (GfxQuality_Get() >= GFX_HIGH) ? 1800.0f : 950.0f;
    s_forest = MapProp_CreateTreeSystem(trees, count, NULL, (Vector3){0}, forestDrawDist);
    TraceLog(LOG_INFO, "LAM_KINH_WOODLAND: total=%d drawDist=%.0f", count, forestDrawDist);
    MemFree(trees);
}

static float BaiDau_RegionCanopyCb(float x, float z, float y, Vector3 normal, void *ctx)
{
    (void)ctx;
    if (InsideVillageTerrain(x, z)) return 0.0f;
    if (y < REGIONAL_WATER_Y + 1.2f || RegionalRiverDistance(x, z) < 58.0f) return 0.0f;
    // Align baked macro canopy & understory footprint directly with ValleyWoodland, RoadWoodland,
    // and RegionalGroveMask so ground beneath every hillside grove carries rich leaf-litter & canopy tone.
    const float explicitWood = fmaxf(ValleyWoodland(x, z) * Smooth(-0.5f, 2.5f, y), RoadWoodland(x, z));
    const float groveFootprint = Smooth(0.46f, 0.72f, RegionalGroveMask(x, z)) * Smooth(REGIONAL_WATER_Y + 1.5f, 6.0f, y) * 0.85f;
    const float slopeOk = Smooth(0.62f, 0.88f, normal.y);
    const float uplandForest = Smooth(8.0f, 36.0f, y) * (1.0f - Smooth(240.0f, 440.0f, y)) * 0.70f;
    return Clamp(fmaxf(fmaxf(explicitWood, groveFootprint), uplandForest * RegionalGroveMask(x, z)) * slopeOk, 0.0f, 1.0f);
}

static MapSurfaceShader s_villageMesh;
static MapSurfaceShader s_landmarkSurface, s_landmarkSurfaceFull;
static MapSurfaceShader s_villageTerrain, s_villageTerrainFull;
static MapSurfaceShader s_villageApproach, s_villageApproachFull;
static MapSurfaceShader s_cartRoad, s_cartRoadFull;
static MapSurfaceShader s_villageRegion, s_villageRegionFull;
static MapSurfaceShader s_villageBatch, s_villageBatchFull;
static MapSurfaceShader s_villageStatic, s_villageStaticNoStone, s_villageStaticFull;
static int s_leanShadowQuality = -1;
static Shader s_villageCaster;
static int s_villageDebug;
static bool s_villageReceivesShadow;
static bool s_anyArchLoaded;

static void SyncVillageKitContext(bool shadowPass)
{
    const VillageKitContext ctx = {
        .propTint = s_lighting.current.propTint,
        .nightFactor = s_lighting.current.night,
        .timeSec = s_time,
        .shadowPass = shadowPass,
        .sunDirection = s_lighting.current.sunDirection,
        .directLight = s_lighting.current.direct,
    };
    VillageKit_SetContext(&ctx);
    ImperialKit_SetContext(&ctx);
}

static void BeginVillageReceiver(MapSurfaceShader receiver, bool batch)
{
    const MapSurfaceLightingState state = MapLighting_GetSurfaceState(&s_lighting);
    MapSurface_Begin(receiver, &state, s_villageDebug, batch);
}

static void BaiDau_SyncLeanSurfaceShaders(void)
{
    int sq = EnvShadow_GetQuality();
    if (sq < 0 || sq > 3) sq = 2;
    if (s_leanShadowQuality == sq && s_villageTerrain.shader.id != 0)
        return;
    s_leanShadowQuality = sq;

    char defs[320];
    snprintf(defs, sizeof(defs),
             "#define MAP_SURFACE_TREE 1\n#define MAP_SHADOW_FILTER_QUALITY %d\n"
             "#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n", sq);
    s_landmarkSurface = MapSurface_LoadShader(defs, false);

    snprintf(defs, sizeof(defs),
             "#define MAP_SURFACE_TERRAIN 1\n%s%s#define MAP_SHADOW_FILTER_QUALITY %d\n"
             "#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n",
             s_terrainEarthGravel.id
                 ? "#define TERRAIN_EARTH_TEXTURE 1\n#define TERRAIN_PACKED_EARTH_GRAVEL 1\n"
                 : (VillageKit_GetTexture(VK_TEX_EARTH).id ? "#define TERRAIN_EARTH_TEXTURE 1\n" : ""),
             (s_terrainEarthGravel.id && s_surfaceGrain.id) ? "#define TERRAIN_SURFACE_GRAIN_LUT 1\n" : "",
             sq);
    s_villageTerrain = MapSurface_LoadShader(defs, false);

    snprintf(defs, sizeof(defs),
             "#define MAP_SURFACE_VILLAGE 1\n%s#define MAP_SHADOW_FILTER_QUALITY %d\n"
             "#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n",
             s_surfaceGrain.id ? "#define VILLAGE_SURFACE_GRAIN_LUT 1\n" : "", sq);
    s_villageStatic = MapSurface_LoadShader(defs, false);

    snprintf(defs, sizeof(defs),
             "#define MAP_SURFACE_VILLAGE 1\n%s#define MAP_SURFACE_NO_STONE_WEATHER 1\n"
             "#define MAP_SHADOW_FILTER_QUALITY %d\n#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n",
             s_surfaceGrain.id ? "#define VILLAGE_SURFACE_GRAIN_LUT 1\n" : "", sq);
    s_villageStaticNoStone = MapSurface_LoadShader(defs, false);

    snprintf(defs, sizeof(defs),
             "#define MAP_SURFACE_REGION 1\n#define MAP_SHADOW_FILTER_QUALITY %d\n"
             "#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n", sq);
    s_villageRegion = MapSurface_LoadShader(defs, false);

    snprintf(defs, sizeof(defs),
             "#define MAP_SURFACE_BATCH 1\n#define MAP_SHADOW_FILTER_QUALITY %d\n"
             "#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n", sq);
    s_villageBatch = MapSurface_LoadShader(defs, true);

    snprintf(defs, sizeof(defs),
             "#define MAP_SURFACE_APPROACH 1\n#define MAP_CART_ROAD 1\n#define MAP_SHADOW_FILTER_QUALITY %d\n"
             "#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n", sq);
    s_cartRoad = MapSurface_LoadShader(defs, false);

    snprintf(defs, sizeof(defs),
             "#define MAP_SURFACE_APPROACH 1\n#define MAP_SHADOW_FILTER_QUALITY %d\n"
             "#define MAP_SURFACE_NO_DEBUG 1\n#define MAP_SURFACE_NO_CLUSTERED 1\n", sq);
    s_villageApproach = MapSurface_LoadShader(defs, false);
}

static bool BaiDau_NeedsFullSurfaceShader(void)
{
    return s_villageDebug != 0 || GfxDebug_GetView() != GFX_DEBUG_NONE ||
           GfxDebug_GetShaderFlags() != 0u || ClusteredLights_IsActive();
}

static MapSurfaceShader BaiDau_ActiveTerrainShader(void)
{
    if (BaiDau_NeedsFullSurfaceShader()) {
        if (!s_villageTerrainFull.shader.id) {
            const char *defs = (s_terrainEarthGravel.id && s_surfaceGrain.id)
                ? "#define MAP_SURFACE_TERRAIN 1\n#define TERRAIN_EARTH_TEXTURE 1\n#define TERRAIN_PACKED_EARTH_GRAVEL 1\n#define TERRAIN_SURFACE_GRAIN_LUT 1\n"
                : (s_terrainEarthGravel.id
                    ? "#define MAP_SURFACE_TERRAIN 1\n#define TERRAIN_EARTH_TEXTURE 1\n#define TERRAIN_PACKED_EARTH_GRAVEL 1\n"
                    : (VillageKit_GetTexture(VK_TEX_EARTH).id
                        ? "#define MAP_SURFACE_TERRAIN 1\n#define TERRAIN_EARTH_TEXTURE 1\n"
                        : "#define MAP_SURFACE_TERRAIN 1\n"));
            s_villageTerrainFull = MapSurface_LoadShader(defs, false);
        }
        if (s_villageTerrainFull.shader.id) return s_villageTerrainFull;
    }
    return s_villageTerrain;
}

static MapSurfaceShader BaiDau_ActiveRegionShader(void)
{
    if (BaiDau_NeedsFullSurfaceShader()) {
        if (!s_villageRegionFull.shader.id)
            s_villageRegionFull = MapSurface_LoadShader("#define MAP_SURFACE_REGION 1\n", false);
        if (s_villageRegionFull.shader.id) return s_villageRegionFull;
    }
    return s_villageRegion;
}

static MapSurfaceShader BaiDau_ActiveStaticShader(void)
{
    if (BaiDau_NeedsFullSurfaceShader()) {
        if (!s_villageStaticFull.shader.id)
            s_villageStaticFull = MapSurface_LoadShader("#define MAP_SURFACE_VILLAGE 1\n", false);
        if (s_villageStaticFull.shader.id) return s_villageStaticFull;
    }
    return s_villageStatic;
}

static MapSurfaceShader BaiDau_ActiveStaticNoStoneShader(void)
{
    if (BaiDau_NeedsFullSurfaceShader())
        return BaiDau_ActiveStaticShader();
    return s_villageStaticNoStone.shader.id ? s_villageStaticNoStone : s_villageStatic;
}

static MapSurfaceShader BaiDau_ActiveBatchShader(void)
{
    if (BaiDau_NeedsFullSurfaceShader()) {
        if (!s_villageBatchFull.shader.id)
            s_villageBatchFull = MapSurface_LoadShader("#define MAP_SURFACE_BATCH 1\n", true);
        if (s_villageBatchFull.shader.id) return s_villageBatchFull;
    }
    return s_villageBatch;
}

static MapSurfaceShader BaiDau_ActiveLandmarkShader(void)
{
    if (BaiDau_NeedsFullSurfaceShader()) {
        if (!s_landmarkSurfaceFull.shader.id)
            s_landmarkSurfaceFull = MapSurface_LoadShader("#define MAP_SURFACE_TREE 1\n", false);
        if (s_landmarkSurfaceFull.shader.id) return s_landmarkSurfaceFull;
    }
    return s_landmarkSurface;
}

static MapSurfaceShader BaiDau_ActiveCartRoadShader(void)
{
    if (BaiDau_NeedsFullSurfaceShader()) {
        if (!s_cartRoadFull.shader.id)
            s_cartRoadFull = MapSurface_LoadShader("#define MAP_SURFACE_APPROACH 1\n#define MAP_CART_ROAD 1\n", false);
        if (s_cartRoadFull.shader.id) return s_cartRoadFull;
    }
    return s_cartRoad;
}

static MapSurfaceShader BaiDau_ActiveApproachShader(void)
{
    if (BaiDau_NeedsFullSurfaceShader()) {
        if (!s_villageApproachFull.shader.id)
            s_villageApproachFull = MapSurface_LoadShader("#define MAP_SURFACE_APPROACH 1\n", false);
        if (s_villageApproachFull.shader.id) return s_villageApproachFull;
    }
    return s_villageApproach;
}

static void DrawVillageMesh(Model model, Color tint, Shader shader)
{
    const Texture2D regTex = s_surfaceGrain.id ? s_surfaceGrain : s_terrainGrain;
    const bool isRegion = (s_villageRegion.shader.id && shader.id == s_villageRegion.shader.id) ||
                          (s_villageRegionFull.shader.id && shader.id == s_villageRegionFull.shader.id);
    const Texture2D overrideTex = (isRegion && regTex.id)
        ? regTex : (Texture2D){0};
    MapSurface_DrawModel(model, tint, shader, overrideTex);
}

// Optional GLB kit pieces under assets/models/architecture/. A missing file
// keeps the procedural geometry. Models are owned by ResourceManager (never unloaded here).
typedef enum {
    ARCH_DOOR_LEAF, ARCH_SHUTTER_BAMBOO, ARCH_DINH, ARCH_DINH_ALTAR,
    ARCH_DINH_BRACKET, ARCH_WATER_JAR, ARCH_CAKE_HEARTH, ARCH_COUNT
} ArchAsset;

static const char *const kArchNames[ARCH_COUNT] = {
    "door_leaf", "shutter_bamboo_closed", "dinh", "dinh_altar_table",
    "dinh_knee_bracket", "veranda_water_jar", "cake_hearth",
};
static Model s_arch[ARCH_COUNT];

static void LoadArchModels(void)
{
    s_anyArchLoaded = false;
    for (int i = 0; i < ARCH_COUNT; ++i) {
        char path[128];
        snprintf(path, sizeof(path), "assets/models/architecture/%s.glb", kArchNames[i]);
        s_arch[i] = FileExists(path) ? ResourceManager_LoadModel(path) : (Model){0};
        if (s_arch[i].meshCount > 0) s_anyArchLoaded = true;
    }
}

static bool DrawArch(ArchAsset id, Vector3 at, float heading, Vector3 scale)
{
    if (s_arch[id].meshCount == 0) return false;
    const Model model = s_arch[id];
    if (s_villageCaster.id || (s_villageReceivesShadow && s_villageMesh.shader.id)) {
        const Matrix local = MatrixMultiply(MatrixMultiply(MatrixScale(scale.x, scale.y, scale.z),
                             MatrixRotateY(heading * DEG2RAD)), MatrixTranslate(at.x, at.y, at.z));
        if (!s_villageCaster.id) BeginVillageReceiver(s_villageMesh, false);
        MapSurface_DrawModelEx(model, local, PhaseColor(WHITE), s_villageMesh.shader, s_villageCaster);
        if (!s_villageCaster.id) BeginVillageReceiver(s_villageBatch, true);
    } else {
        DrawModelEx(model, at, (Vector3){0, 1, 0}, heading, scale, PhaseColor(WHITE));
    }
    return true;
}

// Seamless village textures (assets/textures/village/). UVs are in world meters so the
// Shared village textures & architectural primitives live in maps/toolkit/map_village_kit.h.
typedef VillageKitTexId VillageTex;
#define TEX_WALL   VK_TEX_WALL
#define TEX_THATCH VK_TEX_THATCH
#define TEX_TILE   VK_TEX_TILE
#define TEX_PLANK  VK_TEX_PLANK
#define TEX_MAT    VK_TEX_MAT
#define TEX_EARTH  VK_TEX_EARTH
#define TEX_STONE  VK_TEX_STONE
#define TEX_BAMBOO VK_TEX_BAMBOO
#define TEX_COUNT  VK_TEX_COUNT

static inline Texture2D VillageTexObj(VillageTex id)
{
    return VillageKit_GetTexture(id);
}

static int TexForColor(Color c)
{
    if (ColorIsEqual(c, kWattle)) return TEX_WALL;
    if (ColorIsEqual(c, kWood) || ColorIsEqual(c, kWoodCut)) return TEX_PLANK;
    return -1;
}

static inline void VillageSetTexture(unsigned int id)
{
    if (!s_villageCaster.id) rlSetTexture(id);
}

static inline Color VillageFaceTint(Color tint, Vector3 normal)
{
    return VillageKit_FaceTint(tint, normal);
}

static inline void TexVert(Vector3 p, int axis, float inv, float offset)
{
    const float u = (axis == 1 ? p.z : p.x) * inv;
    const float v = (axis == 2 ? p.z : p.y) * inv;
    rlTexCoord2f(u + offset, v);
    rlVertex3f(p.x, p.y, p.z);
}

static inline void RoofVertex(Vector3 p, float u, float v)
{
    rlTexCoord2f(u, v);
    rlVertex3f(p.x, p.y, p.z);
}

static void Box(float x, float y, float z, float w, float h, float d, Color color)
{
    const int tex = TexForColor(color);
    if (tex >= 0 && VillageTexObj((VillageTex)tex).id != 0) {
        const Color base = tex == TEX_WALL ? (Color){186, 180, 172, 255}
                         : ColorIsEqual(color, kWoodCut) ? (Color){184, 158, 128, 255}
                         : (Color){142, 112, 88, 255};
        VillageKit_DrawTexBox((VillageTex)tex, x, y, z, w, h, d, PhaseColor(base));
        return;
    }
    VillageBake_EmitCube((Vector3){x, y + h * 0.5f, z}, w, h, d, PhaseColor(color));
}

static void Post(Vector3 a, Vector3 b, float bottom, float top, Color color)
{
    VillageBake_EmitCylinderEx(a, b, bottom, top, 7, PhaseColor(color));
}

static void DrawOfferingStone(void)
{
    const Vector3 ground = BaiDau_GetAnchor(BAI_DAU_OFFERING_STONE);
    enum { SIDES = 10 };
    static const float radii[] = {0.76f, 0.88f, 0.67f, 0.48f};
    static const float heights[] = {-0.06f, 0.18f, 0.48f, 0.58f};
    Vector3 ring[4][SIDES];
    const bool textured = VillageTexObj(TEX_STONE).id != 0;
    const Color base = textured ? (Color){147, 145, 128, 255} : kStone;
    for (int level = 0; level < 4; ++level) {
        for (int side = 0; side < SIDES; ++side) {
            const float angle = 2.0f * PI * side / SIDES;
            const float chipped = 0.91f + 0.15f * UnitHash((uint32_t)side + 451u);
            const float r = radii[level] * chipped;
            ring[level][side] = (Vector3){
                ground.x + r * cosf(angle) - 0.025f * level,
                ground.y + heights[level] + 0.065f * (UnitHash((uint32_t)(side * 7 + level * 41)) - 0.5f),
                ground.z + r * sinf(angle) * 0.83f + 0.031f * level,
            };
        }
    }

    if (VillageBake_IsActive()) {
        const Texture2D texObj = s_villageCaster.id ? (Texture2D){0} : VillageTexObj(TEX_STONE);
        for (int side = 0; side < SIDES; ++side) {
            const int next = (side + 1) % SIDES;
            const float angle = 2.0f * PI * (side + 0.5f) / SIDES;
            const Vector3 normal = {cosf(angle), 0, sinf(angle)};
            const Color face = VillageFaceTint(PhaseColor(base), normal);
            const int axis = fabsf(normal.x) > fabsf(normal.z) ? 1 : 0;
            for (int level = 0; level < 3; ++level) {
                const Vector3 a = ring[level][side], b = ring[level + 1][side];
                const Vector3 c = ring[level + 1][next], d = ring[level][next];
                const Vector2 uva = {(axis == 1 ? a.z : a.x) * 1.75f, a.y * 1.75f};
                const Vector2 uvb = {(axis == 1 ? b.z : b.x) * 1.75f, b.y * 1.75f};
                const Vector2 uvc = {(axis == 1 ? c.z : c.x) * 1.75f, c.y * 1.75f};
                const Vector2 uvd = {(axis == 1 ? d.z : d.x) * 1.75f, d.y * 1.75f};
                VillageBake_EmitTri(texObj, false, a, uva, face, b, uvb, face, c, uvc, face);
                VillageBake_EmitTri(texObj, false, a, uva, face, c, uvc, face, d, uvd, face);
            }
            const Color top = PhaseColor(ColorBrightness(base, 0.065f));
            const Vector3 tp0 = {ground.x - 0.075f, ground.y + 0.59f, ground.z + 0.093f};
            const Vector3 tp1 = ring[3][next], tp2 = ring[3][side];
            VillageBake_EmitTri(texObj, false,
                                tp0, (Vector2){tp0.x * 1.75f, tp0.z * 1.75f}, top,
                                tp1, (Vector2){tp1.x * 1.75f, tp1.z * 1.75f}, top,
                                tp2, (Vector2){tp2.x * 1.75f, tp2.z * 1.75f}, top);
        }
        return;
    }

    rlCheckRenderBatchLimit(21 * SIDES);
    VillageSetTexture(VillageTexObj(TEX_STONE).id);
    rlBegin(RL_TRIANGLES);
    for (int side = 0; side < SIDES; ++side) {
        const int next = (side + 1) % SIDES;
        const float angle = 2.0f * PI * (side + 0.5f) / SIDES;
        const Vector3 normal = {cosf(angle), 0, sinf(angle)};
        const Color face = VillageFaceTint(PhaseColor(base), normal);
        const int axis = fabsf(normal.x) > fabsf(normal.z) ? 1 : 0;
        rlColor4ub(face.r, face.g, face.b, face.a);
        for (int level = 0; level < 3; ++level) {
            const Vector3 a = ring[level][side], b = ring[level + 1][side];
            const Vector3 c = ring[level + 1][next], d = ring[level][next];
            TexVert(a, axis, 1.75f, 0.0f); TexVert(b, axis, 1.75f, 0.0f); TexVert(c, axis, 1.75f, 0.0f);
            TexVert(a, axis, 1.75f, 0.0f); TexVert(c, axis, 1.75f, 0.0f); TexVert(d, axis, 1.75f, 0.0f);
        }
        const Color top = PhaseColor(ColorBrightness(base, 0.065f));
        rlColor4ub(top.r, top.g, top.b, top.a);
        TexVert((Vector3){ground.x - 0.075f, ground.y + 0.59f, ground.z + 0.093f}, 2, 1.75f, 0.0f);
        TexVert(ring[3][next], 2, 1.75f, 0.0f);
        TexVert(ring[3][side], 2, 1.75f, 0.0f);
    }
    rlEnd();
    VillageSetTexture(0);
}

static void AddSolid(float x, float z, float rx, float rz, float top, bool round)
{
    MapProp_AddSolidCollider(&s_solids, x, z, rx, rz, top, round);
}

static void FinishBox(VillageTex tex, float x, float y, float z, float w, float h, float d,
                      Color tint, Color fallback)
{
    VillageKit_DrawFinishBox(tex, x, y, z, w, h, d, tint, fallback);
}

static void UtilityWalls(float x, float z, float w, float d, float h)
{
    VillageKit_DrawUtilityWalls(x, z, w, d, h, YARD_Y);
}

static void TimberColumn(float x, float base, float z, float top, float radius)
{
    VillageKit_DrawTimberColumn(x, base, z, top, radius);
}

typedef VillageHipRoofStyle RoofStyle;
#define ROOF_THATCH VK_HIP_ROOF_THATCH
#define ROOF_HOME   VK_HIP_ROOF_HOME
#define ROOF_CLAY   VK_HIP_ROOF_CLAY
#define ROOF_DINH   VK_HIP_ROOF_DINH

static void Roof(float x, float y, float z, float w, float d, float rise, RoofStyle style)
{
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    VillageKit_DrawHippedRoof(x, y, z, w, d, rise, style, eye);
}

static bool BaiDauHallOpeningCb(bool isShutter, Vector3 pos, float heading, Vector3 scale, void *ctx)
{
    (void)ctx;
    return DrawArch(isShutter ? ARCH_SHUTTER_BAMBOO : ARCH_DOOR_LEAF, pos, heading, scale);
}

static void HallShell(const Hall *hall, bool build)
{
    if (build) {
        VillageKit_AddWalkableHallSolids(&s_solids, hall);
        return;
    }
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    VillageKit_DrawWalkableHall(hall, s_openHall == hall, eye, BaiDauHallOpeningCb, NULL);
}

static void DrawLamp(float x, float y, float z)
{
    Box(x, y, z, 0.23f, 0.08f, 0.23f, kWood);
    VillageBake_EmitCube((Vector3){x, y + 0.22f, z}, 0.15f, 0.27f, 0.15f, s_lighting.currentPhase > 3 ? kLantern : PhaseColor(kLantern));
    Box(x, y + 0.35f, z, 0.23f, 0.08f, 0.23f, kWood);
}

static void DrawHouse(void)
{
    HallShell(&kHome, false);
    for (int i = 0; i < 3; ++i) {
        const float x = 19.0f + i * 1.65f;
        Box(x, YARD_Y + 0.17f, 31.0f, 0.90f, 0.20f, 2.1f, kWoodCut);
        FinishBox(TEX_MAT, x, YARD_Y + 0.37f, 31.0f, 0.85f, 0.032f, 2.02f,
                  (Color){232, 215, 170, 255}, kThatch);
        Box(x, YARD_Y + 0.402f, 30.3f, 0.68f, 0.10f, 0.32f, kThatch);
    }
    Box(17.2f, YARD_Y + 0.34f, 34.9f, 1.7f, 0.15f, 1.32f, kWood);
    DrawLamp(16.7f, YARD_Y + 0.49f, 34.6f);
    FinishBox(TEX_MAT, 14.6f, YARD_Y, 40.2f, 3.1f, 0.055f, 4.3f,
              (Color){206, 182, 134, 255}, kWoodCut);
    UtilityWalls(27.8f, 34.0f, 3.7f, 4.7f, 2.12f);
    Roof(27.8f, YARD_Y + 2.12f, 34.0f, 4.1f, 5.2f, 0.96f, ROOF_THATCH);
    VillageBake_EmitCylinder((Vector3){25.5f, YARD_Y, 41.5f}, 0.94f, 1.03f, 0.83f, 12, PhaseColor(kStone));
    VillageBake_EmitCylinder((Vector3){25.5f, YARD_Y + 0.83f, 41.5f}, 0.67f, 0.67f, 0.01f, 12, PhaseColor((Color){52, 60, 50, 255}));
    VillageKit_DrawAncientPaving((Vector3){19.8f, YARD_Y, 39.2f}, 0.0f, 7.2f, 3.2f, VK_PAVING_COURTYARD_BRICK, 117u);
    VillageKit_DrawSteppingStones((Vector3){19.6f, YARD_Y, 41.0f}, (Vector3){11.8f, YARD_Y, 42.6f}, 8, 119u);
}

static void DrawVerandaJar(Vector3 at)
{
    if (DrawArch(ARCH_WATER_JAR, at, 0.0f, (Vector3){1, 1, 1})) return;
    const Color clay = {116, 88, 64, 255};
    static const float height[] = {0.0f, 0.12f, 0.37f, 0.56f, 0.65f, 0.69f};
    static const float radii[] = {0.18f, 0.25f, 0.31f, 0.26f, 0.18f, 0.20f};
    const int sides = 16;
    if (VillageBake_IsActive()) {
        const Vector2 z = {0.0f, 0.0f};
        for (int band = 0; band < 6; ++band) {
            const bool lip = band == 5;
            const float lower = lip ? height[5] : height[band];
            const float upper = lip ? height[5] : height[band + 1];
            const float radiusA = radii[band];
            const float radiusB = lip ? 0.155f : radii[band + 1];
            for (int i = 0; i < sides; ++i) {
                const float a = 2.0f * PI * i / sides, b = 2.0f * PI * (i + 1) / sides;
                const Vector3 normal = {cosf((a + b) * 0.5f), lip ? 0.75f : 0.0f, sinf((a + b) * 0.5f)};
                const Color tint = VillageFaceTint(PhaseColor(lip ? kWoodCut : clay), normal);
                VillageBake_EmitQuad(
                    (Texture2D){0}, false,
                    (Vector3){at.x + radiusA * cosf(a), at.y + lower, at.z + radiusA * sinf(a)}, z, tint,
                    (Vector3){at.x + radiusB * cosf(a), at.y + upper, at.z + radiusB * sinf(a)}, z, tint,
                    (Vector3){at.x + radiusB * cosf(b), at.y + upper, at.z + radiusB * sinf(b)}, z, tint,
                    (Vector3){at.x + radiusA * cosf(b), at.y + lower, at.z + radiusA * sinf(b)}, z, tint);
            }
        }
        VillageBake_EmitCylinder((Vector3){at.x, at.y + 0.61f, at.z}, 0.162f, 0.16f, 0.02f, sides,
                                 PhaseColor((Color){52, 52, 42, 255}));
        return;
    }
    rlCheckRenderBatchLimit(4 * sides * 7);
    rlSetTexture(0);
    rlBegin(RL_QUADS);
    for (int band = 0; band < 6; ++band) {
        const bool lip = band == 5;
        const float lower = lip ? height[5] : height[band];
        const float upper = lip ? height[5] : height[band + 1];
        const float radiusA = radii[band];
        const float radiusB = lip ? 0.155f : radii[band + 1];
        for (int i = 0; i < sides; ++i) {
            const float a = 2.0f * PI * i / sides, b = 2.0f * PI * (i + 1) / sides;
            const Vector3 normal = {cosf((a + b) * 0.5f), lip ? 0.75f : 0.0f, sinf((a + b) * 0.5f)};
            const Color tint = VillageFaceTint(PhaseColor(lip ? kWoodCut : clay), normal);
            rlColor4ub(tint.r, tint.g, tint.b, tint.a);
            rlVertex3f(at.x + radiusA * cosf(a), at.y + lower, at.z + radiusA * sinf(a));
            rlVertex3f(at.x + radiusB * cosf(a), at.y + upper, at.z + radiusB * sinf(a));
            rlVertex3f(at.x + radiusB * cosf(b), at.y + upper, at.z + radiusB * sinf(b));
            rlVertex3f(at.x + radiusA * cosf(b), at.y + lower, at.z + radiusA * sinf(b));
        }
    }
    rlEnd();
    DrawCylinder((Vector3){at.x, at.y + 0.61f, at.z}, 0.162f, 0.16f, 0.02f, sides,
                 PhaseColor((Color){52, 52, 42, 255}));
}

static void DrawWorkshopAwning(void)
{
    const float x = -7.0f, width = 12.80f;
    const float outer = -31.62f, inner = -35.18f;
    const float y = YARD_Y + 2.34f, high = YARD_Y + 2.90f;
    const Vector3 left = {x - width * 0.5f, y, outer}, right = {x + width * 0.5f, y, outer};
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    const bool near = VillageBake_IsActive() ? true
                    : (Vector3DistanceSqr(eye, (Vector3){x, y, outer}) < 95.0f * 95.0f);
    VillageKit_DrawRoofAwning(left, right, (Vector3){left.x, high, inner}, (Vector3){right.x, high, inner},
                              0.013f, 0.22f, 0.022f, 7, TEX_TILE, 0.14f,
                              (Color){220, 214, 204, 255}, kTile, eye);
    for (int edge = -1; edge <= 1; edge += 2) {
        const float side = x + edge * width * 0.5f;
        Post((Vector3){side, y - 0.065f, outer}, (Vector3){side, high - 0.065f, inner},
             0.068f, 0.065f, kWood);
    }
    if (near) {
        for (int i = 1; i < 17; ++i) {
            const float side = left.x + width * i / 17.0f;
            Box(side, y - 0.19f, outer + 0.18f, 0.10f, 0.10f, 0.48f, kWoodCut);
        }
    }
}

static void DrawWorkshop(void)
{
    HallShell(&kWorkshop, false);
    if (s_villageCaster.id || s_openHall != &kWorkshop) DrawWorkshopAwning();
    for (int i = 0; i < 4; ++i) {
        const float x = -12.4f + 3.6f * i;
        TimberColumn(x, YARD_Y, -32.4f, YARD_Y + 2.34f, 0.135f);
        if (s_villageCaster.id || s_openHall != &kWorkshop)
            Post((Vector3){x, YARD_Y + 1.85f, -32.4f},
                 (Vector3){x, YARD_Y + 2.27f, -33.05f}, 0.065f, 0.065f, kWoodCut);
    }
    if (s_villageCaster.id || s_openHall != &kWorkshop)
        Box(-7.0f, YARD_Y + 2.17f, -32.4f, 11.4f, 0.16f, 0.24f, kWood);
    Box(-4.0f, YARD_Y, -39.0f, 2.47f, 0.64f, 1.25f, kWood);
    Box(-4.0f, YARD_Y + 0.64f, -39.0f, 2.72f, 0.13f, 1.40f, kWoodCut);
    Box(-10.0f, YARD_Y, -39.0f, 2.15f, 0.69f, 1.12f, kWood);
    Box(-10.0f, YARD_Y + 0.69f, -39.0f, 2.37f, 0.12f, 1.27f, kWoodCut);
    DrawLamp(-9.17f, YARD_Y + 0.81f, -39.42f);
    DrawVerandaJar((Vector3){-2.25f, YARD_Y, -33.3f});
    Box(-9.65f, YARD_Y + 0.22f, -42.2f, 2.7f, 0.38f, 1.11f, kWood);
    Box(-9.65f, YARD_Y + 0.60f, -42.2f, 2.66f, 0.081f, 1.05f, kWattle);
    for (int i = 0; i < 6; ++i)
        Post((Vector3){-12.4f, YARD_Y + 0.13f * (i % 3), -33.0f + 0.23f * i},
             (Vector3){-10.4f, YARD_Y + 0.13f * (i % 3), -33.0f + 0.23f * i}, 0.10f, 0.10f, kWoodCut);
    VillageKit_DrawAncientPaving((Vector3){-7.0f, YARD_Y, -31.2f}, 0.0f, 10.6f, 4.0f, VK_PAVING_COURTYARD_BRICK, 211u);
}

static Vector3 CakeYardPoint(float x, float z)
{
    Vector3 p = Grounded(x, z);
    p.y += 0.024f;
    return p;
}

static void DrawCakeYardGround(void)
{
    const int segments = 28;
    const float inv = 1.0f / VillageKit_GetArchTexMeters(TEX_EARTH);
    const Vector3 center = CakeYardPoint(52.0f, 20.0f);
    Vector3 core[29], edge[29];
    const Color earth = PhaseColor(VillageTexObj(TEX_EARTH).id ? (Color){201, 208, 207, 194}
                                                        : (Color){151, 116, 82, 194});
    for (int i = 0; i < segments; ++i) {
        const float angle = 2.0f * PI * i / segments;
        const float c = cosf(angle), sine = sinf(angle);
        const float x = copysignf(sqrtf(fabsf(c)), c);
        const float z = copysignf(sqrtf(fabsf(sine)), sine);
        const float wear = (UnitHash((uint32_t)i + 613u) - 0.5f) * 0.65f;
        core[i] = CakeYardPoint(52.0f + (5.33f + wear) * x, 20.0f + (4.38f + wear) * z);
        edge[i] = CakeYardPoint(52.0f + (7.02f + wear) * x, 20.0f + (5.98f + wear) * z);
    }
    core[segments] = core[0];
    edge[segments] = edge[0];

    if (VillageBake_IsActive()) {
        const Texture2D texObj = s_villageCaster.id ? (Texture2D){0} : VillageTexObj(TEX_EARTH);
        const Color edgeCol = {earth.r, earth.g, earth.b, 0};
        for (int i = 0; i < segments; ++i) {
            const Vector3 v0 = center, v1 = core[i + 1], v2 = core[i];
            const Vector3 e0 = edge[i], e1 = edge[i + 1];
            const Vector2 u0 = {v0.x * inv, v0.z * inv};
            const Vector2 u1 = {v1.x * inv, v1.z * inv};
            const Vector2 u2 = {v2.x * inv, v2.z * inv};
            const Vector2 ue0 = {e0.x * inv, e0.z * inv};
            const Vector2 ue1 = {e1.x * inv, e1.z * inv};
            VillageBake_EmitTri(texObj, true, v0, u0, earth, v1, u1, earth, v2, u2, earth);
            VillageBake_EmitTri(texObj, true, v2, u2, earth, e1, ue1, edgeCol, e0, ue0, edgeCol);
            VillageBake_EmitTri(texObj, true, v2, u2, earth, v1, u1, earth, e1, ue1, edgeCol);
        }
        return;
    }

    rlCheckRenderBatchLimit(9 * segments);
    VillageSetTexture(VillageTexObj(TEX_EARTH).id);
    rlBegin(RL_TRIANGLES);
    for (int i = 0; i < segments; ++i) {
        const Vector3 vertices[] = {center, core[i + 1], core[i],
            core[i], edge[i + 1], edge[i], core[i], core[i + 1], edge[i + 1]};
        for (int k = 0; k < 9; ++k) {
            const unsigned char alpha = (k == 4 || k == 5 || k == 8) ? 0 : earth.a;
            rlColor4ub(earth.r, earth.g, earth.b, alpha);
            TexVert(vertices[k], 2, inv, 0.0f);
        }
    }
    rlEnd();
    VillageSetTexture(0);
}

static void DrawCakeHearth(Vector3 at)
{
    if (DrawArch(ARCH_CAKE_HEARTH, at, 0.0f, (Vector3){1, 1, 1})) return;
    const Color fireClay = {112, 75, 57, 255};
    const Color charcoal = {58, 47, 40, 255};
    FinishBox(TEX_STONE, at.x, at.y, at.z, 1.04f, 0.10f, 0.72f,
              (Color){146, 136, 117, 255}, kStone);
    Box(at.x, at.y + 0.10f, at.z - 0.27f, 0.86f, 0.42f, 0.16f, fireClay);
    for (int side = -1; side <= 1; side += 2)
        Box(at.x + side * 0.345f, at.y + 0.10f, at.z, 0.17f, 0.42f, 0.63f, fireClay);
    Box(at.x, at.y + 0.103f, at.z, 0.52f, 0.025f, 0.60f, charcoal);
    Post((Vector3){at.x, at.y + 0.56f, at.z}, (Vector3){at.x, at.y + 0.92f, at.z},
         0.27f, 0.34f, charcoal);
    VillageBake_EmitCylinder((Vector3){at.x, at.y + 0.91f, at.z}, 0.35f, 0.34f, 0.035f, 16, PhaseColor(kWoodCut));
}

static void DrawCakeYard(void)
{
    if (!s_villageCaster.id) {
        DrawCakeYardGround();
        VillageKit_DrawAncientPaving((Vector3){50.8f, YARD_Y, 19.6f}, 0.0f, 9.6f, 8.2f, VK_PAVING_COURTYARD_BRICK, 151u);
    }
    UtilityWalls(57.0f, 17.8f, 2.5f, 6.6f, 2.17f);
    Roof(56.5f, YARD_Y + 2.17f, 17.8f, 6.9f, 8.1f, 1.32f, ROOF_THATCH);
    for (int i = 0; i < 3; ++i) TimberColumn(53.75f, YARD_Y, 14.9f + 2.9f * i, YARD_Y + 2.19f, 0.105f);
    Box(53.75f, YARD_Y + 2.01f, 17.8f, 0.17f, 0.15f, 6.15f, kWood);
    DrawCakeHearth((Vector3){54.65f, YARD_Y, 15.04f});
    // Lush gourd trellis (giàn bầu) with leafy vines and hanging bottle gourds
    VillageKit_DrawGourdTrellis((Vector3){49.2f, YARD_Y, 19.95f}, 0.0f, 6.8f, 7.4f, 2.28f, 101u);
    Box(53.0f, YARD_Y + 0.45f, 17.1f, 3.8f, 0.17f, 1.25f, kWoodCut);
    Post((Vector3){51.55f, YARD_Y, 17.1f}, (Vector3){51.55f, YARD_Y + 0.46f, 17.1f}, 0.12f, 0.12f, kWood);
    Post((Vector3){54.45f, YARD_Y, 17.1f}, (Vector3){54.45f, YARD_Y + 0.46f, 17.1f}, 0.12f, 0.12f, kWood);
    VillageBake_EmitCylinder((Vector3){51.5f, YARD_Y, 21.6f}, 0.42f, 0.53f, 0.46f, 10, PhaseColor(kStone));
    Post((Vector3){51.5f, YARD_Y + 0.28f, 21.6f}, (Vector3){51.76f, YARD_Y + 0.96f, 21.6f}, 0.095f, 0.058f, kWoodCut);
    VillageKit_DrawFirewoodStack((Vector3){56.5f, YARD_Y, 22.8f}, 90.0f);
    VillageKit_DrawBasketsCluster((Vector3){53.8f, YARD_Y, 22.4f}, 207u);
    VillageKit_DrawDryingRack((Vector3){47.6f, YARD_Y, 25.0f}, 12.0f);
    VillageKit_DrawOxCart((Vector3){44.6f, YARD_Y, 13.6f}, 22.0f, true);
}

static void DrawTrainingYardProps(void)
{
    const float x = 22.6f, y = YARD_Y, z = -8.0f;
    const int sides = 16;
    const Color straw = PhaseColor(VillageTexObj(TEX_THATCH).id ? (Color){196, 188, 172, 255}
                                                        : (Color){167, 138, 88, 255});
    if (VillageBake_IsActive()) {
        const Texture2D texObj = s_villageCaster.id ? (Texture2D){0} : VillageTexObj(TEX_THATCH);
        for (int i = 0; i < sides; ++i) {
            const float u = (float)i / sides, v = (float)(i + 1) / sides;
            const float a = u * 2.0f * PI, b = v * 2.0f * PI;
            const Vector3 n = {cosf(a), 0, sinf(a)};
            const Vector3 m = {cosf(b), 0, sinf(b)};
            const Color face = VillageFaceTint(straw, Vector3Normalize(Vector3Add(n, m)));
            VillageBake_EmitQuad(
                texObj, false,
                (Vector3){x + 0.44f * n.x, y, z + 0.44f * n.z}, (Vector2){u * 2.0f, 1.0f}, face,
                (Vector3){x + 0.36f * n.x, y + 1.45f, z + 0.36f * n.z}, (Vector2){u * 2.0f, 0.0f}, face,
                (Vector3){x + 0.36f * m.x, y + 1.45f, z + 0.36f * m.z}, (Vector2){v * 2.0f, 0.0f}, face,
                (Vector3){x + 0.44f * m.x, y, z + 0.44f * m.z}, (Vector2){v * 2.0f, 1.0f}, face);
        }
    } else {
        rlCheckRenderBatchLimit(4 * sides);
        VillageSetTexture(VillageTexObj(TEX_THATCH).id);
        rlBegin(RL_QUADS);
        for (int i = 0; i < sides; ++i) {
            const float u = (float)i / sides, v = (float)(i + 1) / sides;
            const float a = u * 2.0f * PI, b = v * 2.0f * PI;
            const Vector3 n = {cosf(a), 0, sinf(a)};
            const Vector3 m = {cosf(b), 0, sinf(b)};
            const Color face = VillageFaceTint(straw, Vector3Normalize(Vector3Add(n, m)));
            rlColor4ub(face.r, face.g, face.b, face.a);
            RoofVertex((Vector3){x + 0.44f*n.x, y, z + 0.44f*n.z}, u*2.0f, 1.0f);
            RoofVertex((Vector3){x + 0.36f*n.x, y + 1.45f, z + 0.36f*n.z}, u*2.0f, 0.0f);
            RoofVertex((Vector3){x + 0.36f*m.x, y + 1.45f, z + 0.36f*m.z}, v*2.0f, 0.0f);
            RoofVertex((Vector3){x + 0.44f*m.x, y, z + 0.44f*m.z}, v*2.0f, 1.0f);
        }
        rlEnd();
        VillageSetTexture(0);
    }
    VillageBake_EmitCylinder((Vector3){x, y + 1.43f, z}, 0.361f, 0.364f, 0.025f, sides,
                             PhaseColor((Color){186, 154, 90, 255}));
    const Color twine = {110, 86, 54, 255};
    for (int i = 0; i < 3; ++i) {
        const float offset = 0.27f + i * 0.47f;
        const float radius = Lerp(0.44f, 0.36f, offset / 1.45f);
        VillageBake_EmitCylinder((Vector3){x, y + offset, z}, radius + 0.010f, radius + 0.011f, 0.035f,
                                 sides, PhaseColor(twine));
    }
    for (int i = 0; i < 19; ++i) {
        const float angle = i * 2.399963f;
        const float radius = 0.33f * sqrtf(UnitHash((uint32_t)i + 173u));
        const Vector3 stem = {x + radius*cosf(angle), y + 1.452f, z + radius*sinf(angle)};
        Post(stem, Vector3Add(stem, (Vector3){0.018f, 0.025f + 0.082f*UnitHash((uint32_t)i + 411u), 0}),
             0.015f, 0.009f, (Color){191, 161, 101, 255});
    }

    const Vector3 drum = {24.2f, y + 0.94f, -12.3f};
    for (int i = -1; i <= 1; i += 2) {
        const float dz = drum.z + i * 0.40f;
        Box(drum.x, y, dz, 1.11f, 0.16f, 0.17f, kWood);
        Box(drum.x - 0.34f, y + 0.12f, dz, 0.18f, 0.38f, 0.18f, kWoodCut);
        Box(drum.x + 0.34f, y + 0.12f, dz, 0.18f, 0.38f, 0.18f, kWoodCut);
    }
    const Color shell = {117, 62, 41, 255};
    const Color hide = {179, 146, 106, 255};
    for (int i = -1; i <= 1; i += 2) {
        Vector3 outer = Vector3Add(drum, (Vector3){i*0.36f, 0, 0});
        Post(drum, outer, 0.60f, 0.515f, shell);
        Post(outer, Vector3Add(outer, (Vector3){i*0.052f, 0, 0}), 0.525f, 0.531f, kWood);
        outer.x += i*0.054f;
        VillageBake_EmitCylinderEx(Vector3Add(outer, (Vector3){-i*0.016f, 0, 0}), outer, 0.49f, 0.49f, 24,
                                   PhaseColor(hide));
    }
}

static void DrawDinhForecourt(void)
{
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    if (s_villageCaster.id || (!VillageBake_IsActive() && Vector3DistanceSqr(eye, (Vector3){17.0f, YARD_Y, -18.0f}) > 70.0f * 70.0f))
        return;

    // A small staggered apron fans out from the bottom stair. The outer
    // stones taper into the dirt instead of ending in a raised rectangle.
    const Color low = {144, 135, 111, 255}, high = {176, 165, 137, 255};
    for (int row = 0; row < 5; ++row) {
        const float z = -19.00f + row * 0.49f;
        const float span = 6.55f - row * 0.46f;
        const int stones = row < 2 ? 8 : 7;
        const float width = span / stones;
        for (int col = 0; col < stones; ++col) {
            const uint32_t seed = 7301u + (uint32_t)(row * 43 + col * 17);
            if ((col == 0 || col == stones - 1) && row > 1 && UnitHash(seed) < 0.50f)
                continue;
            const float shift = (row % 2 == 0 ? -0.15f : 0.15f) * width;
            const float x = 17.0f - span * 0.5f + (col + 0.5f) * width + shift;
            const float stoneZ = z + (UnitHash(seed + 13u) - 0.5f) * 0.095f;
            const float h = 0.045f + 0.025f * UnitHash(seed + 17u);
            const float ground = GetGroundHeightLamKinhMap(x, stoneZ);
            const Color tint = ColorLerp(low, high, UnitHash(seed + 37u));
            FinishBox(TEX_STONE, x, ground - 0.031f, stoneZ, width * 0.957f, h,
                      0.41f + 0.05f * UnitHash(seed + 43u), tint, kStone);
        }
    }
}

static void DrawDinh(void)
{
    DrawDinhForecourt();
    VillageKit_DrawAncientPaving((Vector3){17.0f, YARD_Y, -11.4f}, 0.0f, 15.2f, 10.6f, VK_PAVING_DINH_FLAGSTONE, 307u);
    VillageKit_DrawSteppingStones((Vector3){17.2f, YARD_Y, 1.2f}, (Vector3){17.0f, YARD_Y, -5.8f}, 8, 313u);
    const bool model = DrawArch(ARCH_DINH, (Vector3){17.0f, YARD_Y, -25.0f}, 0.0f, (Vector3){1, 1, 1});
    if (!model) {
        const float floor = YARD_Y + 0.45f;
        const float beam = YARD_Y + 3.40f;
        const Color foundation = {147, 145, 129, 255};
        FinishBox(TEX_STONE, 17.0f, YARD_Y - 0.03f, -25.0f, 13.7f, 0.38f, 9.5f, foundation, kStone);
        FinishBox(TEX_STONE, 17.0f, YARD_Y + 0.35f, -25.0f, 13.78f, 0.10f, 9.56f,
                  (Color){184, 177, 157, 255}, kStone);
        FinishBox(TEX_STONE, 17.0f, YARD_Y, -19.90f, 7.0f, 0.16f, 1.3f, foundation, kStone);
        FinishBox(TEX_STONE, 17.0f, YARD_Y + 0.16f, -20.15f, 6.82f, 0.15f, 0.8f, foundation, kStone);
        FinishBox(TEX_PLANK, 17.0f, floor, -25.0f, 12.08f, 0.042f, 7.65f,
                  (Color){154, 120, 92, 255}, kWood);
        FinishBox(TEX_WALL, 17.0f, floor, -29.2f, 11.8f, 2.9f, 0.22f,
                  (Color){191, 173, 147, 255}, kWattle);
        // Wider middle bay gives the altar and processional axis a clear opening.
        static const float columnX[] = {11.2f, 14.2f, 19.8f, 22.8f};
        for (int i = 0; i < 4; ++i) {
            const float px = columnX[i];
            TimberColumn(px, floor, -21.0f, beam + 0.10f, 0.22f);
            TimberColumn(px, floor, -28.8f, beam + 0.10f, 0.20f);
            Box(px, beam - 0.12f, -24.9f, 0.25f, 0.27f, 8.12f, kWood);
            Box(px, floor + 0.13f, -29.04f, 0.20f, 2.78f, 0.35f, kWood);
            if (i < 3) {
                const float next = columnX[i + 1];
                const float inset = i == 1 ? 0.95f : 0.62f;
                const Vector3 leftBrace = {px, beam - 0.65f, -21.0f};
                const Vector3 rightBrace = {next, beam - 0.65f, -21.0f};
                const Vector3 scale = {1.0f, 1.0f, inset / 0.95f};
                if (!DrawArch(ARCH_DINH_BRACKET, leftBrace, 90.0f, scale))
                    Post(leftBrace, (Vector3){px + inset, beam - 0.05f, -21.0f}, 0.087f, 0.10f, kWoodCut);
                if (!DrawArch(ARCH_DINH_BRACKET, rightBrace, -90.0f, scale))
                    Post(rightBrace, (Vector3){next - inset, beam - 0.05f, -21.0f}, 0.087f, 0.10f, kWoodCut);
            }
        }
        Box(17.0f, beam - 0.08f, -21.0f, 12.1f, 0.28f, 0.30f, kWood);
        Box(17.0f, beam - 0.08f, -28.8f, 12.1f, 0.28f, 0.30f, kWood);
        Box(17.0f, floor + 0.08f, -29.03f, 11.8f, 0.20f, 0.35f, kWood);
        const Color seasonedWood = {134, 108, 85, 255};
        for (int bay = -1; bay <= 1; ++bay) {
            const float cx = 17.0f + bay * 3.75f;
            const float panelWidth = bay == 0 ? 3.58f : 3.02f;
            FinishBox(TEX_PLANK, cx, floor + 0.32f, -29.01f, panelWidth, 1.09f, 0.115f, seasonedWood, kWood);
            Box(cx, floor + 1.42f, -28.94f, panelWidth + 0.11f, 0.10f, 0.18f, kWoodCut);
            for (int slat = -4; slat <= 4; ++slat)
                Box(cx + slat * panelWidth / 10.0f, floor + 1.55f, -28.94f, 0.060f, 0.92f, 0.11f, kWood);
        }
        Roof(17.0f, YARD_Y + 3.6f, -25.0f, 15.4f, 12.0f, 2.05f, ROOF_DINH);
    }
    if (!DrawArch(ARCH_DINH_ALTAR, (Vector3){17.0f, YARD_Y + 0.45f, -27.6f}, 0.0f, (Vector3){1, 1, 1})) {
        const float floor = YARD_Y + 0.49f;
        for (int ix = -1; ix <= 1; ix += 2)
            for (int iz = -1; iz <= 1; iz += 2)
                Box(17.0f + ix * 0.92f, floor, -27.6f + iz * 0.36f, 0.16f, 0.79f, 0.16f, kWood);
        Box(17.0f, floor + 0.61f, -27.6f, 2.04f, 0.19f, 0.87f, kWood);
        Box(17.0f, floor + 0.79f, -27.6f, 2.20f, 0.12f, 1.04f, kWoodCut);
        VillageBake_EmitCylinder((Vector3){17.0f, floor + 0.91f, -27.48f}, 0.19f, 0.13f, 0.16f, 12, PhaseColor(kTile));
        FinishBox(TEX_MAT, 17.0f, floor + 0.012f, -25.7f, 2.12f, 0.027f, 1.8f,
                  (Color){215, 192, 144, 255}, kThatch);
    }
    DrawLamp(11.7f, YARD_Y + 0.46f, -20.8f);
    DrawLamp(22.2f, YARD_Y + 0.46f, -20.8f);
    UtilityWalls(28.0f, -24.6f, 4.4f, 5.2f, 1.95f);
    Roof(28.0f, YARD_Y + 1.95f, -24.6f, 5.2f, 6.0f, 1.02f, ROOF_THATCH);

    // Leave the approach from the window to the banyan clear for the procession.
    for (int i = 0; i < 2; ++i) {
        const float x = 13.7f + 7.0f * i;
        Post((Vector3){x, YARD_Y, 1.4f}, (Vector3){x, YARD_Y + 2.8f, 1.4f}, 0.13f, 0.11f, kBamboo);
    }
    Post((Vector3){13.7f, YARD_Y + 2.8f, 1.4f}, (Vector3){20.7f, YARD_Y + 2.8f, 1.4f}, 0.12f, 0.12f, kBamboo);
    for (int i = 0; i < 4; ++i) {
        const float x = 29.0f + 4.8f * (float)(i % 2);
        const float z = -4.4f + 4.2f * (float)(i / 2);
        Post((Vector3){x, YARD_Y, z}, (Vector3){x, YARD_Y + 2.8f, z}, 0.095f, 0.07f, kBamboo);
    }
    Roof(31.4f, YARD_Y + 2.8f, -2.3f, 5.6f, 5.0f, 0.72f, ROOF_THATCH);
    // Festival silk flags (cờ hội ngũ sắc) preparing for hội làng 3 days away + communal stone well
    VillageKit_DrawFestivalFlag((Vector3){12.6f, YARD_Y, 1.4f}, 4.8f, (Color){188, 44, 34, 255}, 0.0f);
    VillageKit_DrawFestivalFlag((Vector3){21.8f, YARD_Y, 1.4f}, 4.8f, (Color){214, 158, 40, 255}, 1.4f);
    VillageKit_DrawFestivalFlag((Vector3){7.2f, YARD_Y, -18.0f}, 5.2f, (Color){188, 44, 34, 255}, 2.7f);
    VillageKit_DrawFestivalFlag((Vector3){26.6f, YARD_Y, -18.0f}, 5.2f, (Color){52, 128, 72, 255}, 3.9f);
    VillageKit_DrawStoneWell((Vector3){27.5f, YARD_Y, -13.8f}, 18.0f);
    VillageKit_DrawStoneLantern((Vector3){11.4f, YARD_Y, -13.2f});
    VillageKit_DrawStoneLantern((Vector3){23.2f, YARD_Y, -13.2f});
    // Rạp Hội Xuân Phả & Trống Chầu on the festival square (Ep 2-4)
    for (int i = 0; i < 4; ++i) {
        const float px = 22.0f + 5.0f * (float)(i % 2);
        const float pz = 2.6f + 3.8f * (float)(i / 2);
        Post((Vector3){px, YARD_Y, pz}, (Vector3){px, YARD_Y + 2.65f, pz}, 0.085f, 0.07f, kBamboo);
    }
    Roof(24.5f, YARD_Y + 2.65f, 4.5f, 5.8f, 4.6f, 0.85f, ROOF_THATCH);
    FinishBox(TEX_PLANK, 24.5f, YARD_Y, 4.5f, 4.2f, 0.22f, 2.8f, (Color){142, 108, 76, 255}, kWood);
    // Trống chầu (festival drum) on wooden stand beside the stage
    Box(20.8f, YARD_Y, 4.2f, 0.56f, 0.62f, 0.52f, kWood);
    VillageBake_EmitCylinder((Vector3){20.8f, YARD_Y + 0.68f, 4.2f}, 0.36f, 0.36f, 0.54f, 14, PhaseColor((Color){158, 56, 38, 255}));
    DrawTrainingYardProps();
}

static float LamKinhGroundHeightCb(float x, float z, void *ctx)
{
    (void)ctx;
    return GetGroundHeightLamKinhMap(x, z);
}

static float VillageRiverBankCb(float z, void *ctx)
{
    (void)ctx;
    return RiverBank(z);
}

static float VillageRiverTangentCb(float z, void *ctx)
{
    (void)ctx;
    return -0.416f * sinf((z + 29.0f) * 0.032f);
}

static MapWaterSurface CreateVillageRiver(void)
{
    const Color shallowCol = {44, 82, 72, 255};
    const Color deepCol = {12, 30, 38, 255};
    Model mesh = MapProp_CreateBankRiver(&(MapBankRiverConfig){
        .minX = GRID_MIN_X, .minZ = GRID_MIN_Z, .maxZ = GRID_MAX_Z,
        .strips = 24, .rows = 1 + (GRID_ROWS - 1) * 2,
        .surfaceY = WATER_Y, .bankOvershoot = GRID_STEP,
        .shallowColor = shallowCol, .deepColor = deepCol,
        .depthSpan = 1.9f,
        .bankX = VillageRiverBankCb,
        .bankTangent = VillageRiverTangentCb,
        .groundHeight = LamKinhGroundHeightCb,
    });
    MapWaterConfig cfg = MapProp_DefaultRiverWaterConfig(shallowCol, deepCol, 2.2f, (Vector2){0.12f, 0.34f}, 4201u);
    cfg.opacityScale = 0.56f;
    cfg.waveHeight = 0.017f;
    cfg.waveScale = 0.88f;
    cfg.detailStrength = 0.08f;
    cfg.causticsStrength = 0.24f;
    cfg.reflectScale = 0.94f;
    cfg.bankReflect = 0.54f;
    return MapProp_WrapDepthWaterModel(mesh, cfg);
}

static MapWaterSurface CreateRegionalRiver(void)
{
    const Color shallowCol = {58, 102, 82, 255};
    const Color deepCol = {12, 34, 48, 255};
    Model mesh = MapProp_CreateRiverRibbon(kRegionalRiver, (int)(sizeof(kRegionalRiver) / sizeof(kRegionalRiver[0])),
                                           114.0f, REGIONAL_WATER_Y, 15,
                                           shallowCol, deepCol, 2.6f,
                                           LamKinhGroundHeightCb, NULL);
    MapWaterConfig cfg = MapProp_DefaultRiverWaterConfig(shallowCol, deepCol, 3.0f, (Vector2){0.30f, 0.08f}, 4211u);
    cfg.waveHeight = 0.020f;
    cfg.waveScale = 0.70f;
    cfg.detailStrength = 0.09f;
    cfg.opacityScale = 0.78f;
    cfg.reflectScale = 0.90f;
    cfg.bankReflect = 0.78f;
    return MapProp_WrapDepthWaterModel(mesh, cfg);
}

static Model CreateApproachModel(void)
{
    return MapProp_CreateRoadRibbon(s_road, ROAD_TOTAL,
                                    LamKinhTerrainHeightCb, NULL, 0.95f, 0.065f,
                                    (Color){134, 94, 71, 255}, (Color){175, 132, 93, 255},
                                    8.0f, VillageTexObj(TEX_EARTH));
}

static bool WorldFoliage_SurfaceCb(float x, float z, Vector3 *outPos, Vector3 *outNormal, void *ctx)
{
    (void)ctx;
    return SampleGroundSurfaceLamKinhMap(x, z, outPos, outNormal);
}

static float ApproachEdgeDist(float x, float z)
{
    if (x < ROAD_START - 8.0f || z < 20.0f || z > 296.0f) return 1.0e9f;
    const Vector2 point = {x, z};
    int first = (int)floorf((x - 8.0f - ROAD_START) / ROAD_STEP);
    if (first < 0) first = 0;
    if (first > ROAD_LEGS) first = ROAD_LEGS;
    float best = 1.0e9f;
    for (int i = first; i < ROAD_TOTAL && s_road[i].a.x <= x + 8.0f; ++i) {
        const Path *path = &s_road[i];
        const float d = PointSegmentDistance(point, path->a, path->b) - path->halfWidth;
        if (d < best) best = d;
    }
    return best;
}

static bool WorldFoliage_ExcludedCb(float x, float z, void *ctx)
{
    (void)ctx;
    // Match Bãi Dâu's s_flora bounds [-94.0..71.6] x [-93.0..100.2] strictly where s_flora
    // actually spawns (ground.y >= WATER_Y + 0.08f). On southern hill slopes dropping toward
    // Sông Chu (y < -0.18m yet still > 8m above REGIONAL_WATER_Y), s_flora stops spawning so
    // s_worldFoliage MUST take over immediately with zero bare dead-zone seam.
    const float warp = 3.2f * MapFlora_EdgeNoise(x * 0.45f, z * 0.45f);
    if (x >= -89.0f + warp && x <= 66.5f + warp && z >= -88.0f + warp && z <= 94.5f + warp) {
        if (GetGroundHeightLamKinhMap(x, z) >= WATER_Y + 0.08f)
            return true;
    }
    if (RicePaddyBasinMask(x, z) > 0.08f) return true;
    if (VillageRoadClearance(x, z) < 0.30f) return true;
    if (ApproachEdgeDist(x, z) < 0.25f || SampleLamKinhBridge(x, z, NULL, NULL)) return true;
    if (GetWaterInfoLamKinhMap(x, z, NULL, NULL)) return true;
    if (MapWorldStream_IsFoliageExcluded(&s_worldStream, x, z)) return true;
    if (MapZoneData_IsFoliageExcluded(&s_baiDauPatchData, x, z)) return true;
    return false;
}

static float WorldFoliage_DensityCb(float x, float z, float y, Vector3 normal, void *ctx)
{
    (void)ctx;
    if (y < REGIONAL_WATER_Y + 0.10f) return 0.0f;
    const float wave = 0.84f + 0.16f * sinf(x * 0.023f + z * 0.017f) * cosf(z * 0.029f - x * 0.011f);
    const float slopeFactor = Smooth(0.70f, 0.85f, normal.y);
    const float altFactor = 1.0f - 0.35f * Smooth(70.0f, 130.0f, y);
    const float lowland = 1.0f - Smooth(6.0f, 30.0f, y - REGIONAL_WATER_Y);
    const float riparian = 1.0f - Smooth(4.0f, 30.0f, RegionalRiverDistance(x, z));
    const float moisture = Clamp(0.45f * lowland + 0.55f * riparian, 0.0f, 1.0f);
    const float cover = MapFlora_MeadowCover(x, z, wave * altFactor * (0.80f + 0.20f * moisture));
    // Feather road shoulders and paddy rims organically instead of cutting along a straight corridor edge.
    const float roadEdge = fminf(VillageRoadClearance(x, z) - 0.30f, ApproachEdgeDist(x, z) - 0.25f);
    const float vergeFade = MapFlora_SoftEdgeFactor(roadEdge, 2.50f, 0.95f, x, z);
    const float paddyFade = 1.0f - Smooth(0.0f, 0.45f, RicePaddyBasinMask(x, z) + 0.12f * MapFlora_EdgeNoise(x, z));
    return cover * slopeFactor * vergeFade * paddyFade;
}

static MapGrassTier WorldFoliage_TierCb(float x, float z, float y, Vector3 normal, float density, void *ctx)
{
    (void)normal;
    (void)ctx;
    const float edgeWarp = MapFlora_EdgeNoise(x * 0.45f, z * 0.45f);
    const float roadEdge = fminf(VillageRoadClearance(x, z), ApproachEdgeDist(x, z));
    const uint32_t hSeed = ((uint32_t)(int32_t)floorf(x * 31.7f) * 73856093u) ^
                           ((uint32_t)(int32_t)floorf(z * 47.3f) * 19349663u) ^ 0x62f19u;
    const float dice = UnitHash(hSeed);

    const float lowland = 1.0f - Smooth(6.0f, 30.0f, y - REGIONAL_WATER_Y);
    const float riparian = 1.0f - Smooth(4.0f, 26.0f, RegionalRiverDistance(x, z));
    const float moisture = Clamp(0.45f * lowland + 0.55f * riparian, 0.0f, 1.0f);
    const float colony = 0.5f + 0.5f * (sinf(x * 0.068f + z * 0.052f + 0.8f * cosf(z * 0.11f - x * 0.06f)) * 0.62f +
                                        cosf(z * 0.088f - x * 0.074f + 1.3f) * 0.38f);
    const float micro = MapFlora_MeadowPatch(x * 0.55f + 3.1f, z * 0.52f - 4.7f);

    float shortWeight = 1.0f - Smooth(1.20f, 3.40f, roadEdge - 0.75f * edgeWarp);
    shortWeight = fmaxf(shortWeight, 0.82f * (1.0f - Smooth(0.20f, 0.42f, density)));
    shortWeight = fmaxf(shortWeight, Smooth(28.0f, 44.0f, y - REGIONAL_WATER_Y) * (1.0f - Smooth(0.35f, 0.65f, colony)) * 0.82f);
    if (moisture < 0.36f && micro < 0.38f)
        shortWeight = fmaxf(shortWeight, Smooth(0.36f, 0.20f, moisture) * Smooth(0.38f, 0.18f, micro) * 0.78f);

    float tallWeight = Smooth(0.32f, 0.62f, riparian) * Smooth(0.24f, 0.52f, colony) * 0.88f;
    tallWeight = fmaxf(tallWeight, Smooth(0.80f, 1.02f, moisture + 0.35f * colony + 0.18f * micro) * 0.82f);
    tallWeight *= Smooth(1.80f, 3.80f, roadEdge) * Smooth(0.28f, 0.64f, density);

    return VillageBlendGrassTiers(shortWeight, tallWeight, dice);
}

static void InitWorldFoliageGrid(void)
{
    const float density = LamKinhDensityScale();
    // 5x5 cells at 36m = 180x180m resident carpet (72..90m radius around focus), strictly
    // larger than drawDistance=64m so the 38..64m perimeter fade ALWAYS finishes inside
    // resident cells while halving map_grid indirect draw calls and compute dispatches vs 24m cells.
    const float gridSpacing = 0.50f / sqrtf(density);
    // Keep maxTuftsPerCell above ceil(36 / spacing)^2 so StepBuild never truncates mid-cell;
    // cap atlas budget at ~2.5 MB/cell (~62 MB max across 25 cells, <= previous 66 MB for 49 cells).
    const int atlasTuftCap = 2600000 / (7 * 64);
    int maxTuftsPerCell = (int)(5500.0f * density);
    if (maxTuftsPerCell > atlasTuftCap) maxTuftsPerCell = atlasTuftCap;
    if (maxTuftsPerCell < 500) maxTuftsPerCell = 500;
    TraceLog(LOG_INFO, "LAM_KINH_GRID: density=%.2f spacing=%.3f maxTuftsPerCell=%d", density, gridSpacing, maxTuftsPerCell);
    MapFoliageGridConfig gridCfg = {
        .cellSize = 36.0f,
        .halfExtentCells = 2,
        .spacing = gridSpacing,
        .maxTuftsPerCell = maxTuftsPerCell,
        .buildBudgetMs = 4.5f,
        .minSlopeY = 0.68f,
        .minHeight = 0.30f,
        .maxHeight = 0.56f,
        .minRadius = 0.30f,
        .maxRadius = 0.46f,
        .worldSeed = 5701u,
        .style = {
            // Exact palette match to Bãi Dâu s_flora for an invisible village -> region handoff
            .rootColor = {48, 66, 35, 255},
            .tipColor = {120, 144, 64, 255},
            .bladesPerClump = 7,
            .bladeSegments = 4,
            .bladeWidthScale = 0.190f,
            .chunkSize = 12.0f,
            .lodDistance = 34.0f,
            .midLodDistance = 17.5f,
            .drawDistance = 64.0f,
            .shadowDistance = 22.0f,
            .packedAtlas = true,
            .noFocalLod = true,
            .useGrassTiers = true,
            .growthForm = MAP_MEADOW_GROWTH_GRASS,
            .botanicalVariation = 0.68f,
            .minBladeHeight = 0.24f,
            .maxBladeHeight = 0.64f,
            .minBladeWidth = 0.0150f,
            .maxBladeWidth = 0.0215f,
            .clumpHeightVariation = 1.08f,
        },
        .sampleSurface = WorldFoliage_SurfaceCb,
        .isExcluded = WorldFoliage_ExcludedCb,
        .sampleDensity = WorldFoliage_DensityCb,
        .sampleTier = WorldFoliage_TierCb,
        .ctx = NULL,
    };
    FillBaiDauGrassTiers(gridCfg.style.grassTiers);
    MapFoliageGrid_Init(&s_worldFoliage, &gridCfg);
}

static void DrawApproach(void)
{
    if (s_approachModel.meshCount > 0 && MapProp_IsBoxVisible(s_approachBounds)) {
        const MapSurfaceRoadParams roadParams = MapProp_DefaultDirtRoadParams();
        const MapSurfaceShader roadSh = BaiDau_ActiveCartRoadShader();
        BeginVillageReceiver(roadSh, false);
        MapSurface_SetRoadParams(roadSh, &roadParams);
        DrawVillageMesh(s_approachModel, PhaseColor(WHITE), roadSh.shader);
        if (roadSh.shader.id) EndShaderMode();
    }
}

static float VillageRoadClearanceCb(float x, float z, void *ctx)
{
    (void)ctx;
    return VillageRoadClearance(x, z);
}

static Model CreateRiceDikes(void)
{
    float ewZ[16], nsX[16];
    MapPaddyLayout_FillEwRidges(&kRiceLayout, ewZ, 16);
    MapPaddyLayout_FillNsRidges(&kRiceLayout, nsX, 16);
    MapPaddyDikeConfig cfg;
    MapPaddyLayout_DikeConfig(&kRiceLayout, ewZ, nsX, LamKinhGroundHeightCb, VillageRoadClearanceCb, NULL,
                              VillageKit_GetArchTexMeters(TEX_EARTH), VillageTexObj(TEX_EARTH), &cfg);
    return MapProp_CreatePaddyDikes(&cfg);
}

static void DrawRiceFields(void)
{
    if (!s_riceDikes.meshCount || !MapProp_IsBoxVisible(s_riceDikeBounds)) return;
    // Raised bunds share the unified corridor shader with ruts and edge feathering disabled.
    const MapSurfaceRoadParams dikeParams = MapProp_DefaultDikeRoadParams();
    const MapSurfaceShader dikeSh = BaiDau_ActiveApproachShader();
    BeginVillageReceiver(dikeSh, false);
    MapSurface_SetRoadParams(dikeSh, &dikeParams);
    DrawVillageMesh(s_riceDikes, PhaseColor(WHITE), dikeSh.shader);
    if (dikeSh.shader.id) EndShaderMode();
}

// Build crystal-clear flooded rice paddies (Ruộng Lúa Nước) and Ao Làng using the
// toolkit's MapWaterSurface presets.
static void CreateVillageWaterSurfaces(void)
{
    s_pondWaterSurf = MapProp_CreateWaterSurface(
        MapProp_DefaultPondWaterConfig((Vector3){-4.5f, YARD_Y + 0.04f, 3.0f}, 5.65f, 4.35f, YARD_Y, 4129u));

    for (int f = 0; f < RICE_FIELDS; ++f) {
        Vector4 rect;
        if (!MapPaddyLayout_FieldRect(&kRiceLayout, f, -1, 0.42f, &rect)) continue;
        if (f == 5) rect.z = fmaxf(rect.z, 64.2f); // approach road crosses this parcel at z ≈ 60
        const float cx = 0.5f * (rect.x + rect.y);
        const float cz = 0.5f * (rect.z + rect.w);
        const float w = rect.y - rect.x;
        const float d = rect.w - rect.z;
        if (d < 2.0f) continue;

        const MapWaterConfig paddyCfg = MapProp_DefaultPaddyWaterConfig(5201u + (unsigned int)f * 97u);
        s_riceWaterSurf[f] = MapProp_CreateWaterPatch((Vector3){cx, kRiceLayout.waterY, cz}, w, d, paddyCfg);
    }
}

static void DrawMountainSilhouette(void)
{
    static const float profile[] = {14, 25, 33, 49, 47, 64, 63, 69, 57, 40, 46, 29, 22, 17};
    const Color base = ColorLerp(s_lighting.current.sky, (Color){63, 87, 90, 255}, 0.71f);
    const float depth = -132.0f;
    for (size_t i = 0; i + 1 < sizeof(profile) / sizeof(profile[0]); ++i) {
        const float x0 = -182.0f + 28.0f * (float)i;
        const float x1 = x0 + 28.0f;
        const Vector3 bottom0 = {x0, -7.0f, depth};
        const Vector3 bottom1 = {x1, -7.0f, depth};
        const Vector3 top0 = {x0, profile[i], depth};
        const Vector3 top1 = {x1, profile[i + 1], depth};
        DrawTriangle3D(bottom0, bottom1, top0, base);
        DrawTriangle3D(bottom1, top1, top0, base);
    }
    const Color eye = ColorLerp(base, s_lighting.current.sky, s_lighting.currentPhase == 6 ? 0.18f : 0.38f);
    DrawSphereEx((Vector3){-25.5f, 52.8f, depth + 0.22f}, 3.26f, 5, 8, eye);
    DrawSphereEx((Vector3){7.0f, 55.6f, depth + 0.22f}, 2.9f, 5, 8, eye);
}

void BaiDau_ClampPlayer(Vector3 *position)
{
    if (!position) return;
    if (s_region.heights) {
        position->x = Clamp(position->x, s_region.minX, s_region.minX + (s_region.cols - 1) * s_region.stepX);
        position->z = Clamp(position->z, s_region.minZ, s_region.minZ + (s_region.rows - 1) * s_region.stepZ);
    } else {
        position->x = Clamp(position->x, PLAY_MIN_X, PLAY_MAX_X);
        position->z = Clamp(position->z, PLAY_MIN_Z, PLAY_MAX_Z);
    }
    const float bank = RiverBank(position->z);
    if (fabsf(position->z) <= 83.0f && position->x > bank - 10.0f)
        position->x = fmaxf(position->x, bank + 0.30f);
}

void BaiDau_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    if (!pos) return;
    BaiDau_ClampPlayer(pos);
    MapProp_ResolveSolidCollisions(&s_solids, pos, agentRadius, stepHeight, inOutGroundY,
                                   LamKinhGroundHeightCb, NULL);
    if (s_roadRocks.ready && pos->x > 350 && pos->x < 2140)
        MapProp_ResolveRockSystemCollision(&s_roadRocks, pos, agentRadius, stepHeight, inOutGroundY);
    MapWorldStream_ResolveCollision(&s_worldStream, pos, agentRadius, stepHeight, inOutGroundY);
    if (inOutGroundY) *inOutGroundY = fmaxf(*inOutGroundY, GetGroundHeightLamKinhMap(pos->x, pos->z));
}

static void ApplyVillageMistPhase(const MapLightingPhase *phase, void *ctx)
{
    (void)ctx;
    for (int i = 0; i < s_mist.count; ++i) {
        LocalFogVolume volume = {
            .shape = FOG_SHAPE_SPHERE,
            .position = s_mist.base[i].position,
            .extents = s_mist.base[i].extents,
            .color = s_mist.base[i].color,
            .density = s_mist.base[i].density,
            .edgeSoftness = s_mist.base[i].edgeSoftness,
            .active = true,
        };
        if (phase->moonOcclusion > 0.0f && i >= 6) {
            const float x = i == 6 ? -41.0f : -15.0f;
            const float z = i == 6 ? -25.0f : -19.0f;
            const float t = phase->moonOcclusion;
            if (t > 0.5f) {
                volume.position = Grounded(x, z);
                volume.position.y += 0.60f;
                volume.extents = (Vector3){22.5f, 1.32f, 12.0f};
                volume.density = i == 6 ? 0.026f : 0.015f;
            }
            volume.density *= fabsf(2.0f * t - 1.0f);
        }
        volume.color = ColorLerp((Color){232, 236, 233, 255}, phase->sky, 0.45f);
        volume.density *= phase->mist;
        FogVolume_Update(s_mist.ids[i], &volume);
    }
}

static void SyncBaiDauAtmosphere(void)
{
    const int isNight = (s_lighting.current.night >= 0.45f) ? 1 : 0;
    if (isNight == s_atmoNightState) return;
    s_atmoNightState = isNight;
    if (isNight) {
        Atmosphere_SetMode(ATMO_MODE_MOONLIGHT_DUST);
        Atmosphere_Configure(s_focus, (Vector3){15.0f, 5.0f, 15.0f},
                             180, (Color){180, 205, 235, 255});
    } else {
        // Clear night-arena moonlight dust motes during sunny daylight so faint additive
        // dots do not float over bright meadows and dark river reflections.
        Atmosphere_Configure(s_focus, (Vector3){15.0f, 5.0f, 15.0f},
                             0, (Color){255, 245, 215, 255});
    }
}

void BaiDau_SetStoryLighting(int phase)
{
    const bool allowBlend = (s_time > 0.0f && !getenv("WUXING_BAI_DAU_PHASE"));
    MapLighting_SetPhase(&s_lighting, phase, allowBlend, &s_sky);
    SyncBaiDauAtmosphere();
}

Color BaiDau_GetSkyColor(void)
{
    return s_lighting.current.sky;
}

void BaiDau_SetInteriorFocus(Vector3 playerPosition)
{
    s_focus = playerPosition;
    s_openHall = NULL;
    if (VillageKit_PointInsideHall(&kHome, playerPosition)) s_openHall = &kHome;
    else if (VillageKit_PointInsideHall(&kWorkshop, playerPosition)) s_openHall = &kWorkshop;
}

static bool VillageInCapture(Vector3 focus, float extent, float x, float z, float radius)
{
    // Include a margin for the light-space projection of tall roof edges.
    const float limit = extent * 1.42f + radius + 12.0f;
    return fabsf(focus.x - x) <= limit && fabsf(focus.z - z) <= limit;
}

// Data-driven rural house specs shared between rendering and solid collider registration
// via the reusable map_village_kit toolkit.
enum {
    VH_BA_LUU = 0,
    VH_WINE_SHOP,
    VH_GRANARY,
    VH_NE_FARMER,
    VH_VINH,
    VH_SE_FARMER,
    VH_WEST_1,
    VH_WEST_2,
    VH_WEST_3,
    VH_COUNT
};

static const VillageHouseSpec kVillageHouses[VH_COUNT] = {
    [VH_BA_LUU] = {
        .origin = {-32.0f, YARD_Y, -10.0f}, .yawDeg = 180.0f,
        .width = 7.2f, .depth = 5.2f, .wallHeight = 2.24f,
        .roofStyle = VK_ROOF_THATCH, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasStonePaving = true, .hasWaterJar = true,
        .hasLamp = true, .hasBackFence = true, .bays = 1,
    },
    [VH_WINE_SHOP] = {
        .origin = {40.5f, YARD_Y, -10.5f}, .yawDeg = 0.0f,
        .width = 8.4f, .depth = 5.2f, .wallHeight = 2.34f,
        .roofStyle = VK_ROOF_THATCH, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasStonePaving = true, .hasWaterJar = true,
        .hasLamp = true, .hasBackFence = true, .bays = 3,
    },
    [VH_GRANARY] = {
        .origin = {56.0f, YARD_Y, -24.0f}, .yawDeg = 0.0f,
        .width = 8.6f, .depth = 5.6f, .wallHeight = 2.62f,
        .roofStyle = VK_ROOF_CLAY_TILE, .wallStyle = VK_WALL_TIMBER,
        .hasVeranda = true, .hasYardApron = true, .hasWaterJar = false,
        .hasLamp = false, .hasBackFence = false, .bays = 3,
    },
    [VH_NE_FARMER] = {
        .origin = {44.5f, YARD_Y, -34.5f}, .yawDeg = 14.0f,
        .width = 8.0f, .depth = 5.2f, .wallHeight = 2.35f,
        .roofStyle = VK_ROOF_CLAY_TILE, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasKitchenAnnex = true, .hasStonePaving = true,
        .hasWaterJar = true, .hasLamp = true, .hasBackFence = true, .bays = 3,
    },
    [VH_VINH] = {
        .origin = {50.0f, YARD_Y, 38.0f}, .yawDeg = 180.0f,
        .width = 7.4f, .depth = 5.2f, .wallHeight = 2.26f,
        .roofStyle = VK_ROOF_THATCH, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasKitchenAnnex = true, .hasYardApron = true,
        .hasWaterJar = true, .hasLamp = true, .hasBackFence = true, .bays = 1,
    },
    [VH_SE_FARMER] = {
        .origin = {63.0f, YARD_Y, 34.5f}, .yawDeg = -148.0f,
        .width = 7.8f, .depth = 5.0f, .wallHeight = 2.30f,
        .roofStyle = VK_ROOF_CLAY_TILE, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasStonePaving = true, .hasWaterJar = true,
        .hasLamp = true, .hasBackFence = true, .bays = 3,
    },
    [VH_WEST_1] = {
        .origin = {-13.5f, YARD_Y, 15.0f}, .yawDeg = -22.0f,
        .width = 7.4f, .depth = 5.0f, .wallHeight = 2.42f,
        .roofStyle = VK_ROOF_THATCH, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasYardApron = true, .hasWaterJar = true,
        .hasLamp = true, .hasBackFence = true, .bays = 1,
    },
    [VH_WEST_2] = {
        .origin = {-28.5f, YARD_Y, 28.5f}, .yawDeg = 152.0f,
        .width = 8.4f, .depth = 5.4f, .wallHeight = 2.62f,
        .roofStyle = VK_ROOF_CLAY_TILE, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasKitchenAnnex = true, .hasStonePaving = true,
        .hasWaterJar = true, .hasLamp = true, .hasBackFence = true, .bays = 3,
    },
    [VH_WEST_3] = {
        .origin = {-37.0f, YARD_Y, 7.5f}, .yawDeg = 58.0f,
        .width = 7.0f, .depth = 4.9f, .wallHeight = 2.10f,
        .roofStyle = VK_ROOF_THATCH, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasYardApron = true, .hasWaterJar = true,
        .hasLamp = true, .hasBackFence = true, .bays = 1,
    },
};

static void DrawBaLuuHouse(void)
{
    VillageKit_DrawHouse(&kVillageHouses[VH_BA_LUU]);
    VillageKit_DrawDryingRack((Vector3){-27.8f, YARD_Y, -13.6f}, -18.0f);
    VillageKit_DrawBasketsCluster((Vector3){-35.2f, YARD_Y, -13.8f}, 311u);
    VillageKit_DrawFirewoodStack((Vector3){-36.4f, YARD_Y, -9.2f}, 90.0f);
}

static void DrawWineShopAndMarket(void)
{
    VillageKit_DrawHouse(&kVillageHouses[VH_WINE_SHOP]);
    // Extra clay wine jars lined under the eaves of Quán Rượu Cha Thằng Tí
    for (int i = 0; i < 4; ++i) {
        VillageKit_DrawWaterJar((Vector3){37.0f + 0.85f * i, YARD_Y, -7.25f}, 0.92f);
    }
    // Outdoor drinking table + two wooden benches + oil lamp
    Box(41.5f, YARD_Y + 0.56f, -5.6f, 1.85f, 0.10f, 0.92f, kWood);
    Box(41.5f, YARD_Y + 0.32f, -4.75f, 1.75f, 0.08f, 0.32f, kWoodCut);
    Box(41.5f, YARD_Y + 0.32f, -6.45f, 1.75f, 0.08f, 0.32f, kWoodCut);
    VillageKit_DrawOilLamp((Vector3){41.5f, YARD_Y + 0.66f, -5.6f});
    // Three varied Chợ Phiên market stalls along the village lane
    VillageKit_DrawMarketStall((Vector3){37.8f, YARD_Y, 1.6f}, 0.0f, 0);
    VillageKit_DrawMarketStall((Vector3){43.0f, YARD_Y, 1.6f}, 4.0f, 1);
    VillageKit_DrawMarketStall((Vector3){48.2f, YARD_Y, 1.8f}, -6.0f, 2);
    VillageKit_DrawStoneLantern((Vector3){34.6f, YARD_Y, 1.2f});
    VillageKit_DrawBasketsCluster((Vector3){36.4f, YARD_Y, -4.8f}, 419u);
}

static void DrawGranary(void)
{
    VillageKit_DrawHouse(&kVillageHouses[VH_GRANARY]);
    VillageKit_DrawHouse(&kVillageHouses[VH_NE_FARMER]);
    // Golden woven rice-drying mats on the threshing yard
    FinishBox(TEX_MAT, 53.5f, YARD_Y + 0.01f, -18.8f, 3.6f, 0.03f, 2.8f,
              (Color){236, 206, 128, 255}, kThatch);
    FinishBox(TEX_MAT, 58.2f, YARD_Y + 0.01f, -18.8f, 3.2f, 0.03f, 2.8f,
              (Color){228, 198, 120, 255}, kThatch);
    // Two iconic conical Vietnamese haystacks (cây rơm) + loaded rice oxcart
    VillageKit_DrawHaystack((Vector3){62.4f, YARD_Y, -22.2f}, 1.56f, 3.15f);
    VillageKit_DrawHaystack((Vector3){63.6f, YARD_Y, -26.2f}, 1.32f, 2.68f);
    VillageKit_DrawOxCart((Vector3){51.2f, YARD_Y, -29.8f}, -28.0f, true);
    VillageKit_DrawFirewoodStack((Vector3){50.8f, YARD_Y, -23.8f}, 0.0f);
    VillageKit_DrawBasketsCluster((Vector3){52.4f, YARD_Y, -20.8f}, 523u);
}

static void DrawVinhHouse(void)
{
    VillageKit_DrawHouse(&kVillageHouses[VH_VINH]);
    VillageKit_DrawHouse(&kVillageHouses[VH_SE_FARMER]);
    // Bamboo fishing rod leaning on Vinh's porch
    Post((Vector3){52.6f, YARD_Y, 34.9f}, (Vector3){53.4f, YARD_Y + 2.75f, 35.4f}, 0.024f, 0.014f, kBamboo);
    VillageKit_DrawFirewoodStack((Vector3){45.2f, YARD_Y, 37.8f}, 90.0f);
    VillageKit_DrawGourdTrellis((Vector3){61.2f, YARD_Y, 27.6f}, -18.0f, 4.6f, 3.4f, 2.15f, 617u);
    VillageKit_DrawDryingRack((Vector3){57.5f, YARD_Y, 31.2f}, 15.0f);
}

static void DrawRiversideHamlet(void)
{
    VillageKit_DrawHouse(&kVillageHouses[VH_WEST_1]);
    VillageKit_DrawHouse(&kVillageHouses[VH_WEST_2]);
    VillageKit_DrawHouse(&kVillageHouses[VH_WEST_3]);
    // Shared hamlet stone well, drying rack, haystack, and rustic courtyard props
    VillageKit_DrawStoneWell((Vector3){-22.4f, YARD_Y, 17.6f}, -24.0f);
    VillageKit_DrawDryingRack((Vector3){-20.5f, YARD_Y, 13.8f}, 12.0f);
    VillageKit_DrawFirewoodStack((Vector3){-23.8f, YARD_Y, 26.2f}, 45.0f);
    VillageKit_DrawHaystack((Vector3){-36.2f, YARD_Y, 26.5f}, 1.38f, 2.75f);
    VillageKit_DrawBasketsCluster((Vector3){-17.8f, YARD_Y, 18.8f}, 733u);
    VillageKit_DrawStoneLantern((Vector3){-21.0f, YARD_Y, 19.6f});

    // Bamboo hamlet gateway (cổng làng tre) & interrupted split-bamboo garden fences
    // guiding the eye along the curving dirt path from the river landing into the courtyard.
    VillageKit_DrawBambooGate((Vector3){-46.0f, YARD_Y, 22.8f}, -74.0f, 3.8f);
    VillageKit_DrawStoneLantern((Vector3){-46.4f, YARD_Y, 25.6f});
    VillageBambooFenceSpec northFence = {.height = 1.08f, .seed = 7411u, .gapStart = 4.2f, .gapLength = 2.1f};
    VillageKit_DrawBambooFenceEx((Vector3){-47.4f, YARD_Y, 19.8f}, (Vector3){-43.5f, YARD_Y, 11.4f}, &northFence);
    VillageBambooFenceSpec southFence = {.height = 1.02f, .seed = 7433u, .gapStart = 3.4f, .gapLength = 1.9f};
    VillageKit_DrawBambooFenceEx((Vector3){-44.8f, YARD_Y, 25.8f}, (Vector3){-35.8f, YARD_Y, 29.8f}, &southFence);

    // Small rustic riverside landing (bến nước nhỏ) connecting Sông Chu to the village footpath
    const float pierZ = 28.0f;
    const float pierBankX = RiverBank(pierZ) + 3.0f;
    VillageKit_DrawRiverPier((Vector3){pierBankX, YARD_Y, pierZ}, 192.0f, 6.8f, WATER_Y, false);
    VillageKit_DrawSteppingStones((Vector3){pierBankX + 0.5f, YARD_Y, pierZ + 0.3f},
                                  (Vector3){pierBankX + 6.2f, YARD_Y, pierZ + 1.5f}, 7, 7451u);
    VillageKit_DrawFishingNetRack((Vector3){RiverBank(22.8f) + 3.2f, YARD_Y, 22.8f}, 24.0f, 7477u);
    VillageKit_DrawBasketsCluster((Vector3){pierBankX + 1.4f, YARD_Y, pierZ - 2.2f}, 7489u);
    VillageKit_DrawStoneLantern((Vector3){pierBankX + 2.8f, YARD_Y, pierZ - 2.4f});
}

static void DrawRiversideHamletDynamic(void)
{
    const float pierZ = 28.0f;
    const float pierBankX = RiverBank(pierZ) + 3.0f;
    VillageKit_DrawRiverPierSkiff((Vector3){pierBankX, YARD_Y, pierZ}, 192.0f, 6.8f, WATER_Y);
}

static void DrawVillagePond(void)
{
    // Ao Làng: natural MapWaterSurface lotus pond at (-4.5, 3.0) with wooden footbridge,
    // resting pavilion (chòi nghỉ), stone lantern, and ancient stepping stones
    const float cx = -4.5f, cz = 3.0f;
    VillageKit_DrawLotusCluster((Vector3){cx, YARD_Y + 0.04f, cz}, 3.4f, 20, 829u);
    VillageKit_DrawFootbridge(kPondStart, kPondEnd, 1.45f, 0.58f);
    VillageKit_DrawPavilion((Vector3){-11.4f, YARD_Y, -1.6f}, 24.0f, 2.35f, 2.55f, true);
    VillageKit_DrawAncientPaving((Vector3){-11.4f, YARD_Y, -1.6f}, 24.0f, 4.6f, 4.6f, VK_PAVING_DINH_FLAGSTONE, 839u);
    VillageKit_DrawSteppingStones((Vector3){-10.2f, YARD_Y, 0.8f}, (Vector3){-8.4f, YARD_Y, 5.0f}, 6, 853u);
    VillageKit_DrawStoneLantern((Vector3){-8.8f, YARD_Y, 0.4f});
}

static void DrawVillageGate(void)
{
    VillageKit_DrawAncientPaving((Vector3){32.8f, YARD_Y, 44.5f}, 0.0f, 7.6f, 4.4f, VK_PAVING_DINH_FLAGSTONE, 881u);
    VillageKit_DrawVillageGate((Vector3){32.8f, YARD_Y, 44.5f}, 0.0f, 5.6f, true);
    VillageKit_DrawFestivalFlag((Vector3){27.6f, YARD_Y, 45.8f}, 5.0f, (Color){188, 44, 34, 255}, 0.5f);
    VillageKit_DrawFestivalFlag((Vector3){38.0f, YARD_Y, 45.8f}, 5.0f, (Color){214, 158, 40, 255}, 2.1f);
    VillageKit_DrawStoneLantern((Vector3){37.1f, YARD_Y, 45.3f});
}

static void DrawRiverPier(void)
{
    VillageKit_DrawRiverPier((Vector3){-59.2f, YARD_Y, -13.0f}, 180.0f, 8.2f, WATER_Y, true);
    VillageKit_DrawBasketsCluster((Vector3){-58.0f, YARD_Y, -11.4f}, 911u);
    VillageKit_DrawStoneLantern((Vector3){-58.2f, YARD_Y, -14.8f});
}

static void DrawRiceWatchHut(void)
{
    // Chòi Canh Lúa (rustic thatched watch pavilion at the central paddy dike junction)
    VillageKit_DrawPavilion((Vector3){96.2f, YARD_Y + 0.12f, 12.6f}, 12.0f, 2.05f, 2.45f, false);
    VillageKit_DrawOilLamp((Vector3){96.2f, YARD_Y + 0.85f, 12.6f});
    VillageKit_DrawBasketsCluster((Vector3){94.8f, YARD_Y + 0.10f, 12.8f}, 977u);
    // Bù nhìn rơm (Vietnamese straw scarecrow with nón lá conical hat in the flooded paddy)
    const Vector3 sc = {86.5f, YARD_Y - 0.30f, 3.2f};
    Post(sc, (Vector3){sc.x, sc.y + 1.88f, sc.z}, 0.042f, 0.036f, kBamboo);
    Post((Vector3){sc.x - 0.65f, sc.y + 1.42f, sc.z}, (Vector3){sc.x + 0.65f, sc.y + 1.42f, sc.z}, 0.032f, 0.032f, kBamboo);
    Box(sc.x, sc.y + 0.92f, sc.z, 0.44f, 0.62f, 0.24f, (Color){126, 94, 62, 255});
    VillageBake_EmitSphereEx((Vector3){sc.x, sc.y + 1.66f, sc.z}, 0.13f, 7, 9, PhaseColor((Color){210, 188, 128, 255}));
    VillageBake_EmitCylinder((Vector3){sc.x, sc.y + 1.72f, sc.z}, 0.02f, 0.36f, 0.22f, 14, PhaseColor((Color){218, 198, 138, 255}));
    // Haystack & bamboo water-channel bridge on the western paddy edge
    VillageKit_DrawHaystack((Vector3){74.0f, YARD_Y, -9.8f}, 1.42f, 2.85f);
    VillageKit_DrawFootbridge(kRiceStart, kRiceEnd, 1.15f, 0.20f);
}

static void DrawOldFerryLanding(void)
{
    // Bến Đò Cũ (Ep 2-4): 6 dark stone steps descending to Sông Chu, Cây đa ôm cây thị,
    // Miếu đá nhỏ không tên, and Lão Sầm's gear hut.
    const float bx = -72.2f, bz = -60.0f;
    const Color darkStone = {82, 86, 80, 255};
    for (int step = 0; step < 6; ++step) {
        const float sx = bx - (float)step * 0.52f;
        const float sy = YARD_Y - 0.18f - (float)step * 0.11f;
        FinishBox(TEX_STONE, sx, sy, bz, 0.64f, 0.18f, 2.4f, darkStone, kStone);
    }
    // Miếu đá nhỏ không tên (small unlabelled stone shrine) on the high bank
    const Vector3 shrine = Grounded(-67.7f, -55.8f);
    FinishBox(TEX_STONE, shrine.x, shrine.y - 0.10f, shrine.z, 1.50f, 0.28f, 1.50f, darkStone, kStone);
    FinishBox(TEX_STONE, shrine.x, shrine.y + 0.18f, shrine.z, 1.12f, 0.92f, 1.12f, (Color){116, 114, 102, 255}, kStone);
    Roof(shrine.x, shrine.y + 1.10f, shrine.z, 1.56f, 1.56f, 0.52f, ROOF_DINH);
    // Cold incense bowl & clear water bowl
    VillageBake_EmitCylinder((Vector3){shrine.x - 0.25f, shrine.y + 0.20f, shrine.z + 0.66f}, 0.11f, 0.08f, 0.10f, 10, PhaseColor(kStone));
    // Persimmon trunk intertwined with OLD_FERRY_BANYAN ("cây đa ôm cây thị")
    const Vector3 treeBase = Grounded(-70.2f, -57.2f);
    Post((Vector3){treeBase.x + 0.36f, treeBase.y - 0.1f, treeBase.z + 0.24f},
         (Vector3){treeBase.x + 0.08f, treeBase.y + 3.4f, treeBase.z + 0.05f}, 0.24f, 0.16f, (Color){78, 56, 42, 255});
    // Lão Sầm's thatched gear hut & resting oar
    const Vector3 hut = Grounded(-65.5f, -63.0f);
    UtilityWalls(hut.x, hut.z, 2.8f, 2.6f, 1.65f);
    Roof(hut.x, hut.y + 1.65f, hut.z, 3.4f, 3.2f, 0.78f, ROOF_THATCH);
    VillageKit_DrawBasketsCluster((Vector3){hut.x - 1.6f, hut.y, hut.z + 0.8f}, 941u);
    Post((Vector3){hut.x - 1.45f, hut.y, hut.z - 0.6f}, (Vector3){hut.x - 1.15f, hut.y + 1.85f, hut.z - 0.6f}, 0.045f, 0.035f, kWoodCut);
}

static void DrawDragonEyeTrough(void)
{
    // Khe Nước Mắt Rồng (Ep 5): split-bamboo water trough (máng nước) + tảng đá đầu trâu
    static const Vector2 pts[] = {
        {-48.0f, -92.0f}, {-45.0f, -86.5f}, {-41.5f, -81.0f}, {-38.0f, -75.0f}, {-34.5f, -69.5f}
    };
    for (size_t i = 0; i + 1 < sizeof(pts) / sizeof(pts[0]); ++i) {
        const Vector3 a = Grounded(pts[i].x, pts[i].y);
        const Vector3 b = Grounded(pts[i + 1].x, pts[i + 1].y);
        const Vector3 ta = {a.x, a.y + 0.78f, a.z};
        const Vector3 tb = {b.x, b.y + 0.72f, b.z};
        Post((Vector3){a.x - 0.28f, a.y - 0.1f, a.z}, ta, 0.045f, 0.04f, kBamboo);
        Post((Vector3){a.x + 0.28f, a.y - 0.1f, a.z}, ta, 0.045f, 0.04f, kBamboo);
        Post(ta, tb, 0.11f, 0.11f, kBamboo);
    }
    // Tảng đá đầu trâu (buffalo-head boulder) landmark
    const Vector3 rock = Grounded(-50.2f, -90.6f);
    VillageBake_EmitSphereEx((Vector3){rock.x, rock.y + 0.75f, rock.z}, 1.25f, 7, 8, PhaseColor(kStone));
    VillageBake_EmitSphereEx((Vector3){rock.x + 0.85f, rock.y + 0.55f, rock.z + 0.35f}, 0.68f, 6, 7, PhaseColor((Color){96, 100, 88, 255}));
}

static void DrawDinhDynamic(void)
{
    VillageKit_DrawFestivalFlag((Vector3){12.6f, YARD_Y, 1.4f}, 4.8f, (Color){188, 44, 34, 255}, 0.0f);
    VillageKit_DrawFestivalFlag((Vector3){21.8f, YARD_Y, 1.4f}, 4.8f, (Color){214, 158, 40, 255}, 1.4f);
    VillageKit_DrawFestivalFlag((Vector3){7.2f, YARD_Y, -18.0f}, 5.2f, (Color){188, 44, 34, 255}, 2.7f);
    VillageKit_DrawFestivalFlag((Vector3){26.6f, YARD_Y, -18.0f}, 5.2f, (Color){52, 128, 72, 255}, 3.9f);
}

static void DrawCakeYardDynamic(void)
{
    VillageKit_DrawGourdTrellisDynamic((Vector3){49.2f, YARD_Y, 19.95f}, 0.0f, 6.8f, 7.4f, 2.28f, 101u);
}

static void DrawVinhDynamic(void)
{
    VillageKit_DrawGourdTrellisDynamic((Vector3){61.2f, YARD_Y, 27.6f}, -18.0f, 4.6f, 3.4f, 2.15f, 617u);
}

static void DrawVillagePondDynamic(void)
{
    VillageKit_DrawLotusCluster((Vector3){-4.5f, YARD_Y + 0.04f, 3.0f}, 3.4f, 20, 829u);
}

static void DrawVillageGateDynamic(void)
{
    VillageKit_DrawFestivalFlag((Vector3){27.6f, YARD_Y, 45.8f}, 5.0f, (Color){188, 44, 34, 255}, 0.5f);
    VillageKit_DrawFestivalFlag((Vector3){38.0f, YARD_Y, 45.8f}, 5.0f, (Color){214, 158, 40, 255}, 2.1f);
}

static void DrawRiverPierDynamic(void)
{
    VillageKit_DrawRiverPierSkiff((Vector3){-59.2f, YARD_Y, -13.0f}, 180.0f, 8.2f, WATER_Y);
}

static void DrawGroupStaticCb(void *idxPtr);
static void DrawGroupDynamicCb(void *idxPtr);

static void DrawZonePropsCb(void *data)
{
    MapZoneData_DrawProps(data, LamKinhTerrainHeightCb, NULL);
}

static const VillageSceneGroup kGroups[] = {
    {{{-7,-2,-41},{42,15,6}}, DrawGroupStaticCb, DrawGroupDynamicCb, (void *)(intptr_t)0, {11.7f,1.10f,-20.8f,22.2f}},
    {{{40,-2,10},{65,10,30}}, DrawGroupStaticCb, DrawGroupDynamicCb, (void *)(intptr_t)1, {54.65f,0.70f,15.04f,54.65f}},
    {{{9,-2,24},{34,10,47}}, DrawGroupStaticCb, NULL, (void *)(intptr_t)2, {16.7f,1.13f,34.6f,16.7f}},
    {{{-21,-2,-49},{5,10,-26}}, DrawGroupStaticCb, NULL, (void *)(intptr_t)3, {-9.17f,1.45f,-39.42f,-9.17f}},
    {{{-62,-2,-30},{-58,4,-26}}, DrawGroupStaticCb, NULL, (void *)(intptr_t)4, {0,0,0,0}},
    {{{-39,-2,-17},{-25,9,-5}}, DrawGroupStaticCb, NULL, (void *)(intptr_t)5, {-34.6f,0.95f,-13.1f,-34.6f}},
    {{{33,-2,-16},{52,9,5}}, DrawGroupStaticCb, NULL, (void *)(intptr_t)6, {41.5f,1.15f,-5.6f,41.5f}},
    {{{38,-2,-40},{67,10,-15}}, DrawGroupStaticCb, NULL, (void *)(intptr_t)7, {44.5f,1.10f,-31.5f,44.5f}},
    {{{43,-2,24},{70,9,44}}, DrawGroupStaticCb, DrawGroupDynamicCb, (void *)(intptr_t)8, {47.2f,0.95f,34.8f,61.0f}},
    {{{-92,-2,2},{-8,11,36}}, DrawGroupStaticCb, DrawGroupDynamicCb, (void *)(intptr_t)9, {-48.2f,1.25f,25.0f,-21.0f}},
    {{{-15,-2,-5},{3,9,9}}, DrawGroupStaticCb, DrawGroupDynamicCb, (void *)(intptr_t)10, {-8.8f,1.35f,0.4f,-8.8f}},
    {{{22,-2,42},{44,10,49}}, DrawGroupStaticCb, DrawGroupDynamicCb, (void *)(intptr_t)11, {37.1f,1.50f,45.3f,37.1f}},
    {{{-70,-2,-17},{-56,4,-9}}, DrawGroupStaticCb, DrawGroupDynamicCb, (void *)(intptr_t)12, {-58.2f,1.35f,-14.8f,-58.2f}},
    {{{72,-2,-13},{102,8,18}}, DrawGroupStaticCb, NULL, (void *)(intptr_t)13, {96.2f,1.25f,12.6f,96.2f}},
    {{{-78,-2,-68},{-64,8,-52}}, DrawGroupStaticCb, NULL, (void *)(intptr_t)14, {0,0,0,0}},
    {{{-54,-1,-96},{-32,16,-67}}, DrawGroupStaticCb, NULL, (void *)(intptr_t)15, {0,0,0,0}},
    {{{-145,-8,-118},{145,100,118}}, DrawZonePropsCb, NULL, &s_baiDauPatchData, {0,0,0,0}},
};

enum { VILLAGE_GROUP_COUNT = (int)(sizeof(kGroups) / sizeof(kGroups[0])) };

static void DrawGroupStaticCb(void *idxPtr)
{
    static void (*const kStaticFns[VILLAGE_GROUP_COUNT])(void) = {
        DrawDinh, DrawCakeYard, DrawHouse, DrawWorkshop, DrawOfferingStone,
        DrawBaLuuHouse, DrawWineShopAndMarket, DrawGranary, DrawVinhHouse,
        DrawRiversideHamlet, DrawVillagePond, DrawVillageGate, DrawRiverPier, DrawRiceWatchHut,
        DrawOldFerryLanding, DrawDragonEyeTrough,
    };
    const int idx = (int)(intptr_t)idxPtr;
    if (idx >= 0 && idx < VILLAGE_GROUP_COUNT && kStaticFns[idx]) kStaticFns[idx]();
}

static void DrawGroupDynamicCb(void *idxPtr)
{
    static void (*const kDynFns[VILLAGE_GROUP_COUNT])(void) = {
        DrawDinhDynamic, DrawCakeYardDynamic, NULL, NULL, NULL,
        NULL, NULL, NULL, DrawVinhDynamic,
        DrawRiversideHamletDynamic, DrawVillagePondDynamic, DrawVillageGateDynamic, DrawRiverPierDynamic, NULL,
        NULL, NULL,
    };
    const int idx = (int)(intptr_t)idxPtr;
    if (idx >= 0 && idx < VILLAGE_GROUP_COUNT && kDynFns[idx]) kDynFns[idx]();
}

static VillageScene s_villageScene;

static uint64_t BaiDauGroupVariantCb(int groupIndex, void *ctx)
{
    (void)ctx;
    if (groupIndex == 2 && s_openHall == &kHome) return 1u;
    if (groupIndex == 3 && s_openHall == &kWorkshop) return 2u;
    return 0u;
}

static void BaiDauBeforeBakeCb(bool shadowPass, void *ctx)
{
    (void)ctx;
    s_villageCaster = shadowPass ? (Shader){.id = 1u} : (Shader){0};
    SyncVillageKitContext(shadowPass);
}

#include "maps/worlds/bai_dau/nui_mat_rong.inl"
#include "maps/worlds/bai_dau/lam_kinh_citadel.inl"

static void EnsureVillageBaked(void)
{
    if (!s_ready || s_anyArchLoaded || s_villageStatic.shader.id == 0) return;
    VillageScene_Sync(&s_villageScene, &s_lighting, BaiDauGroupVariantCb, NULL, BaiDauBeforeBakeCb, NULL);
    s_villageCaster = (Shader){0};
}

static void DrawVillageCasters(Shader depth, bool staticPass)
{
    if (!s_ready || depth.id == 0) return;
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    if (hidden & MAP_DEV_LAYER_SHADOWS) return;

    Vector3 focus;
    float extent;
    EnvShadow_GetActiveCaptureBounds(&focus, &extent);
    s_villageCaster = depth;
    SyncVillageKitContext(true);
    const Matrix lightVP = EnvShadow_GetActiveLightVP();
    const bool useBaked = (!s_anyArchLoaded && s_villageStatic.shader.id != 0);
    if (!(hidden & MAP_DEV_LAYER_BUILDINGS))
        VillageScene_DrawShadowCasters(&s_villageScene, depth, staticPass, lightVP, useBaked);
    MapWorldStream_DrawCasters(&s_worldStream, depth, staticPass, lightVP);
    if (!(hidden & MAP_DEV_LAYER_TREES)) {
        for (int i = 0; i < LANDMARK_COUNT; ++i) {
            const MapLandmarkTree *tree = &s_landmarks[i];
            if (MapProp_IsBoxInLight(tree->bounds, lightVP))
                MapProp_DrawLandmarkTree(tree, WHITE, (Shader){0}, depth, staticPass);
        }
    }
    s_villageCaster = (Shader){0};

    if (VillageInCapture(focus, extent, 0.0f, 0.0f, 120.0f)) {
        if (!(hidden & MAP_DEV_LAYER_ROCKS))
            MapProp_DrawRockSystemShadowCasters(&s_villageRocks, depth);
        if (!staticPass && !GfxDebug_Get()->noGrassShadow) {
            MapProp_DrawFloraShadowCasters(&s_flora);
            // Rice stands in flooded paddy water (which does not sample shadowMap) and
            // rejects self-shadowing via 0.38m foliage bias; skipping dynamic rice casters
            // saves ~2.5ms in the field shadow pass with no visible loss.
        }
    }
    if (!staticPass && !(hidden & MAP_DEV_LAYER_GRASS) && !GfxDebug_Get()->noGrassShadow)
        MapFoliageGrid_DrawShadowCasters(&s_worldFoliage, focus, extent, s_time, (Vector2){0.77f, 0.41f}, 0.074f);
    if (!(hidden & MAP_DEV_LAYER_ROCKS) && s_roadRocks.ready && focus.x + extent > 350 && focus.x - extent < 2140)
        MapProp_DrawRockSystemShadowCasters(&s_roadRocks, depth);
    if (!(hidden & MAP_DEV_LAYER_SHRUBS) && s_roadShrubs.ready && !staticPass)
        MapProp_DrawShrubShadowCasters(&s_roadShrubs, (Vector3){0}, s_time, (Vector2){0.77f, 0.41f}, 0.12f);
    if (!(hidden & MAP_DEV_LAYER_TREES) && s_forest.ready)
        MapProp_DrawTreeSystemShadowCasters(&s_forest, depth, s_time, (Vector2){0.77f, 0.41f}, 0.22f);
}

static void DrawVillageShadowCasters(Shader depth, void *user)
{
    (void)user;
    DrawVillageCasters(depth, false);
}

static void DrawVillageStaticCastersCb(Shader depth, bool staticPass, void *user)
{
    (void)user;
    DrawVillageCasters(depth, staticPass);
}

void LamKinh_PrepareFrame(Camera3D camera)
{
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    s_camera = camera;
    s_cameraValid = true;
    MapWorldStream_UpdateStreaming(&s_worldStream, camera.position, 1);
    // The player can stay in the village while the camera surveys a remote zone.
    // Keep normal gameplay centred on the player and stream remote views at the target.
    const float dx = camera.target.x - s_focus.x, dz = camera.target.z - s_focus.z;
    const Vector3 foliageFocus = dx * dx + dz * dz > 24.0f * 24.0f ? camera.target : s_focus;
    // Completions cap prevents multi-cell GPU upload hitches during exploration;
    // on a large camera/player jump (>24m teleport/spawn), synchronously finish the ring
    // so no half-built 24m square boundary ever appears.
    static Vector3 s_lastFoliageFocus = {1e9f, 0.0f, 1e9f};
    const float jumpDx = foliageFocus.x - s_lastFoliageFocus.x;
    const float jumpDz = foliageFocus.z - s_lastFoliageFocus.z;
    const bool largeJump = (jumpDx * jumpDx + jumpDz * jumpDz > 24.0f * 24.0f);
    if (!(hidden & MAP_DEV_LAYER_GRASS)) {
        s_lastFoliageFocus = foliageFocus;
        MapFoliageGrid_Update(&s_worldFoliage, foliageFocus, largeJump ? 0 : 4);
    }
    if (!(hidden & MAP_DEV_LAYER_TREES)) {
        for (int i = 0; i < LANDMARK_COUNT; ++i)
            MapProp_PrepareLandmarkTree(&s_landmarks[i], camera);
    }
    // 20 m dynamic cascade: matches the meadow caster hard cap (HIGH 20 m) and the
    // authored grass shadowDistance (22 m), so every texel of the cascade can receive
    // grass casters (the old 26 m cascade left a 20-26 m caster-less seam band).
    // 2048 px over 40 m = 1.95 cm/texel; the 105 m static shadow cache dynamically
    // recenters across streamed zones and covers buildings/trees beyond the cascade.
    EnvShadow_SetFocus(camera.target, 20.0f);
    if (s_ready) BaiDau_SyncLeanSurfaceShaders();
    if (!(hidden & MAP_DEV_LAYER_BUILDINGS)) EnsureVillageBaked();
    MapWorldStream_PrepareFrame(&s_worldStream, camera, &s_lighting);
    if (s_ready && !(hidden & MAP_DEV_LAYER_SHADOWS)) {
        MapWorldStream_UpdateStaticShadow(&s_worldStream, camera.target,
                                          (Vector3){5.0f, 0.0f, -15.0f}, 88.0f, 50.0f,
                                          DrawVillageStaticCastersCb, NULL);
    }
    if (s_roadShrubs.ready && !(hidden & MAP_DEV_LAYER_SHRUBS)) MapProp_PrepareShrubSystem(&s_roadShrubs, (Vector3){0});
    if (s_forest.ready && !(hidden & MAP_DEV_LAYER_TREES)) MapProp_PrepareTreeSystem(&s_forest, camera);
    if (s_sky.ready && !(hidden & MAP_DEV_LAYER_SKY)) MapProp_PrepareSkyDome(&s_sky);
}

// Persistent river/stream mist managed via toolkit MapMistSystem.
static void CreateRiverMist(void)
{
    MapMist_Init(&s_mist);
    // 3 seamlessly tiled 32m-half-extent bank volumes + 1 stream volume cover the same
    // Z=[-88..+80] river & X=[-63..-27] stream reach with minimal per-ray overlap overhead.
    static const float bankZ[] = {-56.0f, -4.0f, 48.0f};
    for (size_t i = 0; i < sizeof(bankZ) / sizeof(bankZ[0]) && s_mist.count < 8; ++i) {
        const float x = RiverBank(bankZ[i]) + 2.0f;
        MapMist_AddVolume(&s_mist, (MapMistVolumeDesc){
            .position = {x, WATER_Y + 0.90f, bankZ[i]},
            .extents = {13.5f, 1.08f, 32.0f},
            .color = {232, 236, 233, 255},
            .density = 0.026f,
            .edgeSoftness = 0.68f,
            .advectSpeed = 0.14f, .advectNoiseScale = 0.23f, .advectStrength = 0.52f,
        });
    }
    if (s_mist.count < 8) {
        const float sx = -45.0f;
        const float sz = StreamZ(sx);
        MapMist_AddVolume(&s_mist, (MapMistVolumeDesc){
            .position = {sx, Grounded(sx, sz).y + 0.55f, sz},
            .extents = {18.0f, 0.68f, 7.0f},
            .color = {232, 236, 233, 255},
            .density = 0.018f,
            .edgeSoftness = 0.68f,
            .advectSpeed = 0.14f, .advectNoiseScale = 0.23f, .advectStrength = 0.52f,
        });
    }
    TraceLog(LOG_INFO, "LAM_KINH_MIST: volumes=%d", s_mist.count);
}

void InitLamKinhMap(void)
{
    // Same-scale map activation can call Init again with the old resources still live.
    UnloadLamKinhMap();
    MapWorldStream_Init(&s_worldStream);
    BuildRoadPath();
    if (!CreateRegion()) {
        MapProp_UnloadRegionTerrain(&s_region);
        TraceLog(LOG_WARNING, "LAM_KINH: regional elevation unavailable; using Bãi Dâu terrain only");
    }
    LoadArchModels();
    VillageKit_Init();
    VillageScene_Init(&s_villageScene, kGroups, VILLAGE_GROUP_COUNT - (s_baiDauPatchData.propCount == 0));
    s_villageMesh = MapSurface_LoadShader(NULL, false);
    s_landmarkSurfaceFull = (MapSurfaceShader){0};
    s_surfaceGrain = MapProp_LoadTerrainGrainTexture("assets/textures/grass_ground_diffuse.png");
    s_terrainEarthGravel = MapProp_LoadTerrainEarthGravelTexture("assets/textures/village/yard_earth.png");
    s_villageTerrainFull = (MapSurfaceShader){0};
    s_villageBatchFull = (MapSurfaceShader){0};
    s_villageStaticFull = (MapSurfaceShader){0};
    s_cartRoadFull = (MapSurfaceShader){0};
    s_villageApproachFull = (MapSurfaceShader){0};
    s_villageRegionFull = (MapSurfaceShader){0};
    s_leanShadowQuality = -1;
    BaiDau_SyncLeanSurfaceShaders();
    const char *debug = getenv("WUXING_BAI_DAU_DEBUG");
    s_villageDebug = debug ? atoi(debug) : 0;
    if (s_villageDebug < 0 || s_villageDebug > 12) s_villageDebug = 0; // 12 = village stone weathering mask

    s_terrain = CreateTerrain();
    s_ready = s_terrain.meshCount > 0;
    if (s_ready) s_terrainBounds = GetModelBoundingBox(s_terrain);
    s_time = 0.0f;
    s_solids.count = 0;
    s_openHall = NULL;
    s_cameraValid = false;
    s_focus = BaiDau_GetAnchor(BAI_DAU_CAKE);
    if (s_ready) {
        if (s_region.heights) {
            SceneTargets_SetClipPlanes(1.0f, (GfxQuality_Get() >= GFX_HIGH) ? 6000.0f : 2800.0f);
        }
        CreateVillageFlora();
        s_villageRiverSurf = CreateVillageRiver();
        if (s_region.heights) {
            s_regionalRiverSurf = CreateRegionalRiver();
            s_approachModel = CreateApproachModel();
            if (s_approachModel.meshCount) s_approachBounds = GetModelBoundingBox(s_approachModel);
            InitWorldFoliageGrid();
            MapFoliageGrid_Update(&s_worldFoliage, s_focus, 0);
        }
        const Texture2D earthSlotTex = s_terrainEarthGravel.id ? s_terrainEarthGravel : VillageTexObj(TEX_EARTH);
        if (earthSlotTex.id && s_terrain.materialCount > 0)
            SetMaterialTexture(&s_terrain.materials[0], MATERIAL_MAP_NORMAL, earthSlotTex);
        if (s_terrainGrain.id && s_terrain.materialCount > 0)
            SetMaterialTexture(&s_terrain.materials[0], MATERIAL_MAP_DIFFUSE, s_terrainGrain);
        if (s_surfaceGrain.id && s_terrain.materialCount > 0)
            SetMaterialTexture(&s_terrain.materials[0], MATERIAL_MAP_EMISSION, s_surfaceGrain);
        Image image = GenImageGradientRadial(64, 64, 0.04f, WHITE, (Color){255, 255, 255, 0});
        if (image.data) {
            s_hazePuff = LoadTextureFromImage(image);
            UnloadImage(image);
            if (s_hazePuff.id != 0) SetTextureFilter(s_hazePuff, TEXTURE_FILTER_BILINEAR);
        }
        CreateForest();
        if (s_region.heights) CreateRoadVerge();
        // Capture the same tree under every bark material without changing its seed.
        MapTreeBarkStyle courtyardBark = MAP_BARK_FURROWED;
        const char *preview = getenv("WUXING_BAI_DAU_BARK");
        if (preview && preview[0] >= '1' && preview[0] < '0' + MAP_BARK_COUNT && !preview[1])
            courtyardBark = (MapTreeBarkStyle)(preview[0] - '0');
        s_landmarks[DINH_BANYAN] = MapProp_BakeLandmarkTreeLods(Grounded(2.0f, -18.8f), (MapLandmarkTreeConfig){
            .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.0f, .seed = 831u,
            .barkStyle = courtyardBark,
            .sampleGroundY = LamKinhGroundHeightCb,
        });
        s_landmarks[RIVER_BANYAN] = MapProp_BakeLandmarkTreeLods(Grounded(-60.6f, -35.3f), (MapLandmarkTreeConfig){
            .style = MAP_LANDMARK_TREE_BANYAN, .scale = 0.74f, .seed = 7251u,
            .barkStyle = MAP_BARK_MOSSY,
            .sampleGroundY = LamKinhGroundHeightCb,
        });
        const Vector3 guava = BaiDau_GetAnchor(BAI_DAU_GUAVA);
        s_landmarks[GUAVA_TREE] = MapProp_BakeLandmarkTreeLods(Grounded(guava.x - 1.14f, guava.z), (MapLandmarkTreeConfig){
            .style = MAP_LANDMARK_TREE_GUAVA, .scale = 1.0f, .seed = 2119u,
            .sampleGroundY = LamKinhGroundHeightCb,
        });
        s_landmarks[OLD_FERRY_BANYAN] = MapProp_BakeLandmarkTreeLods(Grounded(-70.2f, -57.2f), (MapLandmarkTreeConfig){
            .style = MAP_LANDMARK_TREE_BANYAN, .scale = 0.82f, .seed = 4409u,
            .barkStyle = MAP_BARK_MOSSY,
            .sampleGroundY = LamKinhGroundHeightCb,
        });
        CreateRice();
        s_riceDikes = CreateRiceDikes();
        if (s_riceDikes.meshCount) s_riceDikeBounds = GetModelBoundingBox(s_riceDikes);
        CreateVillageWaterSurfaces();
        CreateVillageStone();
        CreateVillageDebris();
        s_sky = MapProp_CreateSkyDome();
        s_sky.cumulus = 0.72f;
        CreateRiverMist();
    }
    HallShell(&kHome, true);
    HallShell(&kWorkshop, true);
    AddSolid(57.0f, 17.8f, 1.25f, 3.3f, YARD_Y + 2.17f, false);
    AddSolid(-4.0f, -39.0f, 1.36f, 0.70f, YARD_Y + 0.77f, false);
    AddSolid(-10.0f, -39.0f, 1.19f, 0.635f, YARD_Y + 0.81f, false);
    AddSolid(-9.65f, -42.2f, 1.35f, 0.56f, YARD_Y + 0.68f, false);
    AddSolid(28.0f, -24.6f, 2.2f, 2.6f, YARD_Y + 1.95f, false);
    AddSolid(17.0f, -29.2f, 5.9f, 0.11f, YARD_Y + 3.35f, false);
    AddSolid(27.8f, 34.0f, 1.85f, 2.35f, YARD_Y + 2.12f, false);
    AddSolid(25.5f, 41.5f, 1.03f, 1.03f, YARD_Y + 0.83f, true);
    AddSolid(2.0f, -18.8f, 1.02f, 1.02f, YARD_Y + 6.8f, true);
    AddSolid(-60.6f, -35.3f, 0.74f, 0.74f, YARD_Y + 4.9f, true);
    const Vector3 guava = BaiDau_GetAnchor(BAI_DAU_GUAVA);
    AddSolid(guava.x - 1.14f, guava.z, 0.51f, 0.51f, guava.y + 4.0f, true);
    const Vector3 stone = BaiDau_GetAnchor(BAI_DAU_OFFERING_STONE);
    AddSolid(stone.x, stone.z, 0.89f, 0.89f, stone.y + 0.62f, true);
    // Solid colliders for all toolkit-generated village houses & props
    for (int i = 0; i < VH_COUNT; ++i) {
        VillageKit_AddHouseSolids(&s_solids, &kVillageHouses[i]);
    }
    AddSolid(37.8f, 1.6f, 1.70f, 1.15f, YARD_Y + 1.2f, false);    // Chợ Phiên stall 1
    AddSolid(43.0f, 1.6f, 1.70f, 1.15f, YARD_Y + 1.2f, false);    // Chợ Phiên stall 2
    AddSolid(48.2f, 1.8f, 1.70f, 1.15f, YARD_Y + 1.2f, false);    // Chợ Phiên stall 3
    AddSolid(62.4f, -22.2f, 1.56f, 1.56f, YARD_Y + 3.1f, true);   // Cây rơm 1
    AddSolid(63.6f, -26.2f, 1.32f, 1.32f, YARD_Y + 2.7f, true);   // Cây rơm 2
    AddSolid(-35.8f, 23.4f, 1.38f, 1.38f, YARD_Y + 2.7f, true);   // Cây rơm 3
    AddSolid(27.5f, -13.8f, 1.05f, 1.05f, YARD_Y + 1.2f, true);   // Giếng Đình
    AddSolid(-22.4f, 17.6f, 1.05f, 1.05f, YARD_Y + 1.2f, true);   // Giếng Xóm Tây
    AddSolid(44.6f, 13.6f, 1.35f, 0.95f, YARD_Y + 1.1f, false);   // Xe bò Lò Bánh
    AddSolid(51.2f, -29.8f, 1.35f, 0.95f, YARD_Y + 1.1f, false);  // Xe bò Kho Thóc
    AddSolid(29.7f, 44.5f, 0.62f, 0.62f, YARD_Y + 4.45f, false);  // Cổng Làng left pillar
    AddSolid(35.9f, 44.5f, 0.62f, 0.62f, YARD_Y + 4.45f, false);  // Cổng Làng right pillar
    AddSolid(-67.7f, -55.8f, 0.85f, 0.85f, YARD_Y + 1.6f, false); // Miếu Bến Đò Cũ
    AddSolid(-70.2f, -57.2f, 0.80f, 0.80f, YARD_Y + 5.2f, true);  // Cây đa ôm cây thị (Bến Cũ)
    AddSolid(-65.5f, -63.0f, 1.55f, 1.45f, YARD_Y + 2.2f, false); // Túp lều Lão Sầm
    for (int i = 0; i < 4; ++i)
        AddSolid(22.0f + 5.0f * (i % 2), 2.6f + 3.8f * (i / 2), 0.085f, 0.085f, YARD_Y + 2.65f, true);
    AddSolid(20.8f, 4.2f, 0.45f, 0.45f, YARD_Y + 1.1f, true);     // Trống chầu
    AddSolid(-50.2f, -90.6f, 1.35f, 1.35f, GetGroundHeightLamKinhMap(-50.2f, -90.6f) + 1.8f, true); // Tảng đá đầu trâu
    MapZoneData_AddColliders(&s_baiDauPatchData, &s_solids);

    const float minX = s_region.heights ? s_region.minX : PLAY_MIN_X;
    const float minZ = s_region.heights ? s_region.minZ : PLAY_MIN_Z;
    const float maxX = s_region.heights ? minX + (s_region.cols - 1) * s_region.stepX : PLAY_MAX_X;
    const float maxZ = s_region.heights ? minZ + (s_region.rows - 1) * s_region.stepZ : PLAY_MAX_Z;
    MapManager_SetActiveMetadata(&(MapSpatialMetadata){
        .spawnPoint = BaiDau_GetAnchor(BAI_DAU_CAKE),
        .arenaCenter = {(minX + maxX) * 0.5f, 0.0f, (minZ + maxZ) * 0.5f},
        .arenaRadius = hypotf(maxX - minX, maxZ - minZ) * 0.5f,
        .hasPlayableRect = true,
        .minX = minX,
        .maxX = maxX,
        .minZ = minZ,
        .maxZ = maxZ,
    });
    MapManager_RegisterCollisionHooks("LAM_KINH", BaiDau_ResolveCollision);
    Environment_SetTimeOfDaySpeed(0.0f);
    MapLighting_Init(&s_lighting, kLightingPhases, (int)(sizeof(kLightingPhases) / sizeof(kLightingPhases[0])));
    s_lighting.applyMistCallback = ApplyVillageMistPhase;
    BaiDau_SetStoryLighting(1);
    static const float devClockTimes[] = {0.25f, 0.375f, 0.50f, 0.625f, 0.75f, 0.875f, 0.0f};
    MapLighting_UseDevTime(&s_lighting, &s_sky, devClockTimes);
    MapManager_SetGrassEditSource(&s_flora, &s_worldFoliage);
    if (s_ready) {
        unsigned int layers = MapProp_GetFloraDevLayers(&s_flora) |
            MAP_DEV_LAYER_TERRAIN | MAP_DEV_LAYER_ROCKS | MAP_DEV_LAYER_TREES |
            MAP_DEV_LAYER_BUILDINGS | MAP_DEV_LAYER_ROADS | MAP_DEV_LAYER_WATER |
            MAP_DEV_LAYER_FOG | MAP_DEV_LAYER_SHADOWS;
        if (s_worldFoliage.initialized || s_rice.ready) layers |= MAP_DEV_LAYER_GRASS;
        if (s_roadShrubs.ready) layers |= MAP_DEV_LAYER_SHRUBS;
        if (s_groundDebris.ready) layers |= MAP_DEV_LAYER_DEBRIS;
        if (s_sky.ready) layers |= MAP_DEV_LAYER_SKY;
        MapManager_SetDevLandscapeLayers(layers);
    }
    if (s_region.heights) {
        const Vector3 sunToLight = Vector3Normalize(Vector3Negate(s_lighting.current.sunDirection));
        MapProp_BakeRegionMacroMap(&s_region, BaiDau_RegionCanopyCb, NULL, sunToLight);
    }
    EnsureVillageBaked();
    MapWorldStream_UpdateStreaming(&s_worldStream, s_focus, 0);
    EnvShadow_SetFocus(s_focus, 26.0f);
    if (s_ready) EnvShadow_SetMapCasterCallback(DrawVillageShadowCasters, NULL);
}

void UpdateLamKinhMap(float dt)
{
    if (!s_ready || !isfinite(dt) || dt < 0.0f) return;
    if (s_region.heights) {
        SceneTargets_SetClipPlanes(1.0f, (GfxQuality_Get() >= GFX_HIGH) ? 6000.0f : 2800.0f);
        if (s_forest.ready)
            s_forest.drawDistance = (GfxQuality_Get() >= GFX_HIGH) ? 1800.0f : 950.0f;
    }
    s_time += dt;
    MapLighting_Update(&s_lighting, dt, &s_sky);
    if (s_region.macroReady) {
        const Vector3 sunToLight = Vector3Normalize(Vector3Negate(s_lighting.current.sunDirection));
        MapProp_UpdateRegionHorizonShadow(&s_region, sunToLight);
    }
    SyncBaiDauAtmosphere();
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    const unsigned int vegLayers = MAP_DEV_LAYER_GRASS | MAP_DEV_LAYER_REEDS |
                                   MAP_DEV_LAYER_FLOWERS | MAP_DEV_LAYER_SHRUBS |
                                   MAP_DEV_LAYER_TREES;
    MapProp_ResetNatureRenderStats();
    if ((hidden & vegLayers) != vegLayers) {
        MapProp_BeginNatureInteraction(s_focus, dt);
        MapProp_AddNatureWindVorticles(s_time);
        MapProp_AddNatureInteractor(s_focus, 1.25f, 1.35f);
        if (fabsf(s_focus.x) <= 255.0f && fabsf(s_focus.z) <= 235.0f)
            MapProp_UpdateFloraSystem(&s_flora, s_focus, dt);
        MapProp_EndNatureInteraction();
    }
    MapWorldStream_Update(&s_worldStream, dt, s_focus);
    if (fabsf(s_focus.x) > 255.0f || fabsf(s_focus.z) > 235.0f) return;
    if (s_rice.ready && !(hidden & MAP_DEV_LAYER_GRASS)) MapProp_PrepareMeadow(&s_rice, (Vector3){0});
    if (!(hidden & MAP_DEV_LAYER_WATER)) {
        if (s_pondWaterSurf.ready) {
            const Vector3 pc = s_pondWaterSurf.config.center;
            const float pr = fmaxf(s_pondWaterSurf.config.radiusX, s_pondWaterSurf.config.radiusZ) + 12.0f;
            const float dx = s_focus.x - pc.x, dz = s_focus.z - pc.z;
            if (dx * dx + dz * dz <= pr * pr) {
                MapProp_UpdateWaterSurface(&s_pondWaterSurf, dt);
                MapProp_PrepareWaterSurface(&s_pondWaterSurf);
            }
        }
        for (int f = 0; f < RICE_FIELDS; ++f) {
            if (!s_riceWaterSurf[f].ready) continue;
            const Vector3 rc = s_riceWaterSurf[f].config.center;
            if (fabsf(s_focus.x - rc.x) <= s_riceWaterSurf[f].config.radiusX + 10.0f &&
                fabsf(s_focus.z - rc.z) <= s_riceWaterSurf[f].config.radiusZ + 10.0f) {
                MapProp_UpdateWaterSurface(&s_riceWaterSurf[f], dt);
                MapProp_PrepareWaterSurface(&s_riceWaterSurf[f]);
            }
        }
    }
}

// Lightweight distant village silhouette proxy rendered when viewing Bãi Dâu from >530m
// (e.g. Núi Mắt Rồng or Lam Kinh approach) so the village remains anchored in the valley.
static void DrawVillageDistantProxy(Vector3 eye, unsigned int hidden)
{
    const float d2 = eye.x * eye.x + eye.z * eye.z;
    const unsigned int proxyLayers = MAP_DEV_LAYER_BUILDINGS | MAP_DEV_LAYER_TREES;
    if (d2 > 3200.0f * 3200.0f || (hidden & proxyLayers) == proxyLayers) return;
    const Color roofClay = PhaseColor((Color){142, 84, 58, 255});
    const Color roofThatch = PhaseColor((Color){158, 134, 92, 255});
    const Color wallBuff = PhaseColor((Color){174, 156, 128, 255});
    const Color crownGreen = PhaseColor((Color){54, 86, 48, 255});

    BeginVillageReceiver(s_villageBatch, false);
    if (!(hidden & MAP_DEV_LAYER_BUILDINGS)) {
        // Đình Làng main hall + pitched terracotta silhouette
        DrawCube((Vector3){17.0f, YARD_Y + 2.4f, -29.0f}, 16.0f, 4.8f, 9.5f, wallBuff);
        DrawCube((Vector3){17.0f, YARD_Y + 5.6f, -29.0f}, 18.5f, 2.6f, 11.2f, roofClay);
        // Village hamlet roof clusters (West / Center / South-East)
        static const float kClusters[][4] = {
            {-26.0f, 12.0f, 11.0f, 7.0f},
            {-12.0f, 26.0f, 10.0f, 6.5f},
            { 40.0f,  8.0f, 12.0f, 7.5f},
            { 48.0f, -18.0f, 10.5f, 6.8f},
            { 28.0f, 34.0f,  9.0f, 6.0f},
        };
        for (size_t i = 0; i < sizeof(kClusters) / sizeof(kClusters[0]); ++i) {
            const float cx = kClusters[i][0], cz = kClusters[i][1];
            const float sx = kClusters[i][2], sz = kClusters[i][3];
            DrawCube((Vector3){cx, YARD_Y + 1.8f, cz}, sx, 3.6f, sz, wallBuff);
            DrawCube((Vector3){cx, YARD_Y + 4.0f, cz}, sx + 1.8f, 1.8f, sz + 1.6f, roofThatch);
        }
    }
    if (!(hidden & MAP_DEV_LAYER_TREES)) {
        // Landmark ancient banyan crowns (Đình Banyan & River Banyan)
        DrawCylinderEx((Vector3){2.0f, YARD_Y + 6.5f, -18.8f}, (Vector3){2.0f, YARD_Y + 13.5f, -18.8f},
                       11.5f, 5.5f, 8, crownGreen);
        DrawCylinderEx((Vector3){-60.6f, YARD_Y + 5.0f, -35.3f}, (Vector3){-60.6f, YARD_Y + 10.5f, -35.3f},
                       8.8f, 4.2f, 8, crownGreen);
    }
    if (s_villageBatch.shader.id) EndShaderMode();
}

void DrawLamKinhMap(void)
{
    if (!s_ready) return;
    const Vector3 origin = {0};
    const Color tint = s_lighting.current.propTint;
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    const unsigned int skip = MapProp_GetSkipMask();
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    const bool inVillageRange = (fabsf(eye.x) <= 530.0f && fabsf(eye.z) <= 485.0f);
    const bool inFloraRange = (fabsf(eye.x) <= 280.0f && fabsf(eye.z) <= 260.0f);
    const bool useBaked = (!s_anyArchLoaded && s_villageStatic.shader.id != 0);

    const MapSurfaceLightingState surfaceState = MapLighting_GetSurfaceState(&s_lighting);
    MapProfile_Mark("map_setup");

    // Front-to-back opaque ordering for hardware Early-Z / Hi-Z occlusion:
    // 1. Solid foreground village architecture, landmark trees, and rocks.
    if (inVillageRange) {
        if (!(hidden & MAP_DEV_LAYER_BUILDINGS))
            VillageScene_DrawOpaqueEx(&s_villageScene, eye, BaiDau_ActiveStaticShader(),
                                      BaiDau_ActiveStaticNoStoneShader(), s_surfaceGrain,
                                      &surfaceState, s_villageDebug, useBaked);
    } else {
        DrawVillageDistantProxy(eye, hidden);
    }
    MapProfile_Mark("map_village");
    MapWorldStream_DrawOpaque(&s_worldStream, eye, &surfaceState);
    MapProfile_Mark("map_stream");

    if (!(hidden & MAP_DEV_LAYER_TREES)) {
        const MapSurfaceShader landmarkSh = BaiDau_ActiveLandmarkShader();
        BeginVillageReceiver(landmarkSh, false);
        for (int i = 0; i < LANDMARK_COUNT; ++i) {
            const MapLandmarkTree *tree = &s_landmarks[i];
            const float range = i == GUAVA_TREE ? 160.0f : 210.0f;
            const Vector3 center = Vector3Lerp(tree->bounds.min, tree->bounds.max, 0.5f);
            if (Vector3DistanceSqr(eye, center) < range * range && MapProp_IsBoxVisible(tree->bounds))
                MapProp_DrawLandmarkTree(tree, PhaseColor(WHITE), landmarkSh.shader, (Shader){0}, false);
        }
        if (landmarkSh.shader.id) EndShaderMode();
    }
    MapProfile_Mark("map_landmarks");

    if (!(hidden & MAP_DEV_LAYER_ROCKS) && s_roadRocks.ready && eye.x > 130 && eye.x < 2390)
        MapProp_DrawRockSystem(&s_roadRocks, false);
    if (s_roadShrubs.ready && !(skip & MAP_SKIP_FLORA) && !(hidden & MAP_DEV_LAYER_SHRUBS))
        MapProp_DrawShrubSystem(&s_roadShrubs, origin, s_time, (Vector2){0.77f, 0.41f}, 0.12f);
    if (inFloraRange && !(hidden & MAP_DEV_LAYER_ROCKS)) MapProp_DrawRockSystem(&s_villageRocks, false);
    MapProfile_Mark("map_rocks");

    // 2. Opaque meadow/flora/rice (already sorted front-to-back) before terrain so Early-Z
    //    culls covered terrain fragments underneath dense grass carpets.
    if (inFloraRange) {
        if (!(skip & MAP_SKIP_FLORA)) MapProp_DrawFloraSystemWithSkipMask(&s_flora, skip);
        if (s_rice.ready && !(skip & (MAP_SKIP_MEADOW | MAP_SKIP_FLORA)) && !(hidden & MAP_DEV_LAYER_GRASS))
            MapProp_DrawMeadow(&s_rice, origin, s_time, s_flora.windDirection, kRiceWind);
    }
    MapProfile_Mark("map_rice");
    if (!(skip & (MAP_SKIP_MEADOW | MAP_SKIP_FLORA)) && !(hidden & MAP_DEV_LAYER_GRASS))
        MapFoliageGrid_Draw(&s_worldFoliage, eye, s_time, (Vector2){0.77f, 0.41f}, 0.074f);
    MapProfile_Mark("map_grid");

    // 3. Village paddy dikes and local terrain (rivers render transparently after terrain).
    if (inVillageRange && !(hidden & MAP_DEV_LAYER_ROADS)) {
        DrawRiceFields();
    }
    if (!(hidden & MAP_DEV_LAYER_TERRAIN) && MapProp_IsBoxVisible(s_terrainBounds)) {
        const MapSurfaceShader terrainSh = BaiDau_ActiveTerrainShader();
        BeginVillageReceiver(terrainSh, false);
        MapSurfaceTerrainParams terrainParams = kBaiDauTerrainParams;
        MapPaddyLayout_TerrainParams(&kRiceLayout, &terrainParams.paddyRect,
                                     &terrainParams.paddyGrid, &terrainParams.paddyGridNS);
        MapSurface_SetTerrainParams(terrainSh, &terrainParams);
        const MapSurfaceRoadParams roadParams = MapProp_DefaultDirtRoadParams();
        MapSurface_SetRoadParams(terrainSh, &roadParams);
        MapSurface_SetSurfaceGrain(terrainSh, s_surfaceGrain.id != 0);
        DrawVillageMesh(s_terrain, tint, terrainSh.shader);
        if (terrainSh.shader.id) EndShaderMode();
    }
    if (inVillageRange && s_pondWaterSurf.ready && !(hidden & MAP_DEV_LAYER_WATER))
        MapProp_DrawWaterBed(&s_pondWaterSurf, s_time);
    MapProfile_Mark("map_ground");

    // 4. Surfaces that blend over local terrain (cake-yard alpha apron, dynamic props, debris decals).
    if (inVillageRange && !(hidden & MAP_DEV_LAYER_BUILDINGS)) {
        SyncVillageKitContext(false);
        s_villageReceivesShadow = true;
        VillageScene_DrawOverlayAndDynamicEx(&s_villageScene, BaiDau_ActiveStaticNoStoneShader(),
                                             BaiDau_ActiveBatchShader(), s_surfaceGrain,
                                             &surfaceState, s_villageDebug, useBaked);
        s_villageReceivesShadow = false;
    }
    MapProfile_Mark("map_overlay");
    if (inFloraRange && !(hidden & MAP_DEV_LAYER_DEBRIS)) MapProp_DrawDebrisSystem(&s_groundDebris, eye);
    MapProfile_Mark("map_debris");

    // 5. Forest canopies before distant DEM hills and sky so canopies Early-Z occlude background mountains.
    if (s_forest.ready && !(skip & MAP_SKIP_TREES) && !(hidden & MAP_DEV_LAYER_TREES))
        MapProp_DrawTreeSystem(&s_forest, s_time, (Vector2){0.77f, 0.41f}, 0.22f);
    MapProfile_Mark("map_trees");

    // 6. Distant terrain silhouette & front-to-back regional DEM tiles.
    if (!s_region.heights && !(hidden & MAP_DEV_LAYER_TERRAIN)) {
        DrawMountainSilhouette();
    }
    if (s_region.tileCount && !(hidden & MAP_DEV_LAYER_TERRAIN)) {
        const MapSurfaceShader regionSh = BaiDau_ActiveRegionShader();
        BeginVillageReceiver(regionSh, false);
        const Texture2D regGrain = s_surfaceGrain.id ? s_surfaceGrain : s_terrainGrain;
        MapProp_DrawRegionTiles(&s_region, eye, 7800.0f, tint, regionSh.shader, regGrain);
        MapWorldStream_DrawTerrainPatches(&s_worldStream, eye, 7800.0f, tint, regionSh.shader, regGrain);
        if (regionSh.shader.id) EndShaderMode();
    }
    MapProfile_Mark("map_region");

    // Feathered road shoulders blend against the regional terrain.
    if (s_region.heights && !(hidden & MAP_DEV_LAYER_ROADS)) DrawApproach();
    MapProfile_Mark("map_road");

    // 7. Sky dome last: depth-tested at far plane so Early-Z rejects every occluded pixel.
    if (!(skip & MAP_SKIP_SKY) && !(hidden & MAP_DEV_LAYER_SKY))
        MapProp_DrawSkyDome(&s_sky);
    MapProfile_Mark("map_sky");
}

void DrawTransparentLamKinhMap(void)
{
    const unsigned int skip = MapProp_GetSkipMask();
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    MapProfile_Mark("map_pre_water");
    if (s_ready && !(skip & MAP_SKIP_WATER) && !(hidden & MAP_DEV_LAYER_WATER)) {
        const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
        if (s_regionalRiverSurf.ready) MapProp_DrawWaterOverlay(&s_regionalRiverSurf, s_time);
        if (fabsf(eye.x) <= 530.0f && fabsf(eye.z) <= 485.0f) {
            if (s_villageRiverSurf.ready) MapProp_DrawWaterOverlay(&s_villageRiverSurf, s_time);
            if (s_pondWaterSurf.ready) MapProp_DrawWaterOverlay(&s_pondWaterSurf, s_time);
            for (int f = 0; f < RICE_FIELDS; ++f) {
                if (s_riceWaterSurf[f].ready) MapProp_DrawWaterOverlay(&s_riceWaterSurf[f], s_time);
            }
        }
        MapWorldStream_DrawTransparent(&s_worldStream, eye);
    }
    MapProfile_Mark("map_water");
    if ((hidden & MAP_DEV_LAYER_FOG) || !s_cameraValid || Vector3LengthSqr(s_focus) > 156.0f * 156.0f) return;
    static const Vector2 locations[] = {
        {-65.0f, -42.0f}, {-59.0f, -26.0f}, {-53.0f, -15.0f}, {-66.0f, 5.0f},
        {-43.0f, -32.0f}, {-39.0f, -22.0f}, {-27.0f, -26.0f}, {-13.0f, -17.0f},
    };
    MapMist_DrawBillboardFallback(&s_mist, 8, s_camera, s_hazePuff,
                                  locations, (int)(sizeof(locations) / sizeof(locations[0])),
                                  WATER_Y, s_time, s_lighting.current.moonOcclusion,
                                  LamKinhGroundHeightCb, NULL);
}

void UnloadLamKinhMap(void)
{
    if (s_ready) {
        SceneTargets_SetClipPlanes(1.0f, 1000.0f);
        EnvShadow_SetMapCasterCallback(NULL, NULL);
        MapLighting_RestoreDefaults();
        MapProp_ClearNatureInteraction();
        MapMist_Unload(&s_mist);
        Atmosphere_Reset();
    }
    s_atmoNightState = -1;
    VillageScene_Unload(&s_villageScene);
    MapWorldStream_Unload(&s_worldStream);
    MatRong_UnloadProxy();
    LamKinhCitadel_UnloadProxy();
    for (int i = 0; i < s_extraZoneCount; ++i) MapDataZone_Destroy(&s_extraZones[i]);
    s_extraZoneCount = 0;
    MapZoneData_Free(&s_baiDauPatchData);
    MapZoneData_Free(&s_matRongPatchData);
    MapZoneData_Free(&s_lamKinhPatchData);
    if (s_ready) UnloadModel(s_terrain);
    MapProp_UnloadSkyDome(&s_sky);
    MapProp_UnloadWaterSurface(&s_regionalRiverSurf);
    MapProp_UnloadWaterSurface(&s_villageRiverSurf);
    if (s_approachModel.meshCount > 0) UnloadModel(s_approachModel);
    s_approachModel = (Model){0};
    MapFoliageGrid_Unload(&s_worldFoliage);
    for (int i = 0; i < LANDMARK_COUNT; ++i)
        MapProp_UnloadLandmarkTree(&s_landmarks[i]);
    if (s_terrainGrain.id != 0) UnloadTexture(s_terrainGrain);
    s_terrainGrain = (Texture2D){0};
    if (s_surfaceGrain.id != 0) UnloadTexture(s_surfaceGrain);
    s_surfaceGrain = (Texture2D){0};
    if (s_terrainEarthGravel.id != 0) UnloadTexture(s_terrainEarthGravel);
    s_terrainEarthGravel = (Texture2D){0};
    s_villageTerrainFull = (MapSurfaceShader){0};
    s_villageRegionFull = (MapSurfaceShader){0};
    s_villageStaticFull = (MapSurfaceShader){0};
    s_villageStaticNoStone = (MapSurfaceShader){0};
    s_villageBatchFull = (MapSurfaceShader){0};
    s_landmarkSurfaceFull = (MapSurfaceShader){0};
    s_cartRoadFull = (MapSurfaceShader){0};
    s_villageApproachFull = (MapSurfaceShader){0};
    s_leanShadowQuality = -1;
    MapProp_UnloadFloraSystem(&s_flora);
    MapProp_UnloadMeadow(&s_rice);
    if (s_riceDikes.meshCount) UnloadModel(s_riceDikes);
    s_riceDikes = (Model){0};
    MapProp_UnloadWaterSurface(&s_pondWaterSurf);
    for (int f = 0; f < RICE_FIELDS; ++f) MapProp_UnloadWaterSurface(&s_riceWaterSurf[f]);
    MapProp_UnloadShrubSystem(&s_roadShrubs);
    MapProp_UnloadRockSystem(&s_roadRocks);
    MapProp_UnloadRockSystem(&s_villageRocks);
    MapProp_UnloadDebrisSystem(&s_groundDebris);
    MapProp_UnloadTreeSystem(&s_forest);
    s_forest = (MapTreeSystem){0};
    MapProp_UnloadRegionTerrain(&s_region);
    if (s_hazePuff.id != 0) UnloadTexture(s_hazePuff);
    s_hazePuff = (Texture2D){0};
    s_terrain = (Model){0};
    s_ready = false;
    s_solids.count = 0;
    s_openHall = NULL;
    s_cameraValid = false;
}

