// maps/worlds/do_ban/do_ban.c
// Thành Đồ Bàn (Vijaya / Thành Hoàng Đế, Nhơn Hậu, An Nhơn, Bình Định) — Fire-element (Hệ Hỏa)
// map built on real Copernicus GLO-30 DEM (tile N13 E109, UTM Zone 49N, ±7.5 km) and
// reusable maps/toolkit/ primitives (map_champa_kit, map_earthwork, map_village_kit,
// map_zone_data, map_foliage_grid, map_props_region).
// Real heritage monuments (Tháp Cánh Tiên 20 m Kalan, Đôi voi đá) remain respectful and
// clearly separated from the story's fictional shadowless tower (Ch.IV H8-10).

#include "maps/worlds/do_ban/do_ban.h"

#include "environment/env_shadow.h"
#include "environment/environment_system.h"
#include "maps/map_manager.h"
#include "maps/toolkit/map_champa_kit.h"
#include "maps/toolkit/map_earthwork.h"
#include "maps/toolkit/map_foliage_grid.h"
#include "maps/toolkit/map_imperial_kit.h"
#include "maps/toolkit/map_patch_vfs.h"
#include "maps/toolkit/map_props.h"
#include "maps/toolkit/map_village_kit.h"
#include "maps/toolkit/map_zone_data.h"
#include "raymath.h"
#include "rlgl.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DB_PLAIN_Y       3.20f
#define DB_CANH_TIEN_Y   4.60f
#define DB_WATER_Y       1.45f
#define DB_CORE_MIN_X  (-300.0f)
#define DB_CORE_MAX_X   (300.0f)
#define DB_CORE_MIN_Z  (-300.0f)
#define DB_CORE_MAX_Z   (300.0f)
#define DB_CORE_STEP     2.5f
#define DB_CORE_COLS     241
#define DB_CORE_ROWS     241
#define DB_TILE_CELLS    40
#define DB_REGION_CELLS  100
#define DB_MAX_TILES     96
#define DB_MAX_SOLIDS    192

// Real Copernicus GLO-30 hilltop north-east of Đồ Bàn (from assets/maps/do_ban/elevation.json)
#define DB_PHU_LOC_X     1579.2f
#define DB_PHU_LOC_Z    (-2831.1f)

// ============================================================================
// Hệ Hỏa (Fire) Laterite & Terracotta Rampart Style (Thành Hoàng Đế / Đồ Bàn)
// ============================================================================
static const MapEarthworkStyle kDoBanLateriteStyle = {
    .stoneCol    = {172, 134, 118, 255}, // warm rose-buff Bình Định sandstone toe
    .ramCol      = {166, 102,  76, 255}, // porous red-laterite / iron-rich terracotta earth
    .sherdCol    = {148,  78,  56, 255}, // fired Champa brick/sherd course
    .crestCol    = {174, 130,  98, 255}, // dry sun-baked laterite crest road
    .turfOuter   = {164, 138,  84, 255}, // dry golden savannah grass shoulder
    .turfInner   = {156, 132,  80, 255},
    .bastionCap  = {168, 128,  84, 255},
    .timberDark  = { 72,  46,  34, 255},
    .timberLight = {122,  84,  58, 255},
    .cheekEarth  = {162, 100,  72, 255},
    .bronzeTrim  = false,
};

// ============================================================================
// Two moated rings outside the low court enclosure. Compressed interpretation of the layered citadel (CW winding -> outwardSign=+1)
// ============================================================================

// Thành Nội. The later bathing court is represented inside this gameplay ring.
static const Vector2 kInnerPts[] = {
    {-92.0f, -78.0f}, {92.0f, -78.0f}, {92.0f, 86.0f}, {-92.0f, 86.0f},
};
static const MapEarthworkGate kInnerGates[] = {
    {.edgeIndex = 2, .tCenter = 0.50f, .clearWidth = 11.5f,
     .hasMoatBridge = true, .hasTimberPortal = false, .bridgeWidth = 6.2f, .bridgeRise = 0.44f}, // South Gate (Gopura overlays passage)
    {.edgeIndex = 1, .tCenter = 0.48f, .clearWidth = 9.5f,
     .hasMoatBridge = true, .hasTimberPortal = true,  .bridgeWidth = 5.0f, .bridgeRise = 0.40f}, // East Gate
    {.edgeIndex = 3, .tCenter = 0.52f, .clearWidth = 9.0f,
     .hasMoatBridge = true, .hasTimberPortal = true,  .bridgeWidth = 4.8f, .bridgeRise = 0.38f}, // West Gate
};
static const MapEarthworkRing kInnerRing = {
    .points = kInnerPts, .pointCount = 4, .closed = true, .outwardSign = 1.0f,
    .height = 4.6f, .crestWidth = 4.8f, .outerSlopeWidth = 3.2f, .innerSlopeWidth = 6.4f,
    .footStoneHeight = 1.15f, .moatOffset = 1.6f, .moatWidth = 10.0f, .moatDepth = 2.8f,
    .undulationAmp = 0.14f,
    .gates = kInnerGates, .gateCount = 3,
    .bastions = NULL, .bastionCount = 0,
    .seed = 401u,
    .style = &kDoBanLateriteStyle,
};

// Thành Ngoại (outer earthen/laterite rampart encircling citadel, Gò Sành & ritual hill)
static const Vector2 kOuterPts[] = {
    {-218.0f, -172.0f}, {0.0f, -196.0f}, {204.0f, -166.0f}, {238.0f, -40.0f},
    {228.0f,  108.0f},  {96.0f, 196.0f}, {-96.0f, 196.0f}, {-204.0f, 178.0f},
    {-236.0f,  42.0f},
};
static const MapEarthworkGate kOuterGates[] = {
    {.edgeIndex = 5, .tCenter = 0.50f, .clearWidth = 12.0f, .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 6.0f, .bridgeRise = 0.45f}, // Cửa Nam Ngoại
    {.edgeIndex = 3, .tCenter = 40.0f/148.0f, .clearWidth = 9.5f,  .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 5.0f, .bridgeRise = 0.42f}, // Cửa Đông Ngoại
    {.edgeIndex = 0, .tCenter = 0.52f, .clearWidth = 9.0f,  .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 4.8f, .bridgeRise = 0.40f}, // Cửa Bắc Ngoại
    {.edgeIndex = 8, .tCenter = 0.50f, .clearWidth = 9.0f,  .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 4.8f, .bridgeRise = 0.40f}, // Cửa Tây Ngoại
    // Tân Khai. The offset from the axial Vệ gate is compressed for play.
    {.edgeIndex = 5, .tCenter = .125f, .clearWidth = 9, .hasMoatBridge = true,
     .hasTimberPortal = true, .bridgeWidth = 4.8f, .bridgeRise = .40f},
};
static const MapEarthworkBastion kOuterBastions[] = {
    {.edgeIndex = 5, .tCenter = 0.25f, .width = 13.0f, .projection = 6.2f, .extraHeight = 0.70f},
    {.edgeIndex = 5, .tCenter = 0.72f, .width = 13.0f, .projection = 6.2f, .extraHeight = 0.70f},
    {.edgeIndex = 3, .tCenter = 0.62f, .width = 12.0f, .projection = 5.8f, .extraHeight = 0.65f},
    {.edgeIndex = 1, .tCenter = 0.50f, .width = 12.0f, .projection = 5.8f, .extraHeight = 0.65f},
};
static const MapEarthworkRing kOuterRing = {
    .points = kOuterPts, .pointCount = 9, .closed = true, .outwardSign = 1.0f,
    .height = 5.6f, .crestWidth = 5.6f, .outerSlopeWidth = 3.8f, .innerSlopeWidth = 8.4f,
    .footStoneHeight = 1.25f, .moatOffset = 2.0f, .moatWidth = 13.0f, .moatDepth = 3.0f,
    .undulationAmp = 0.22f,
    .gates = kOuterGates, .gateCount = 5,
    .bastions = kOuterBastions, .bastionCount = 4,
    .seed = 502u,
    .style = &kDoBanLateriteStyle,
};

static const MapEarthworkRing *const kAllRings[2] = {&kInnerRing, &kOuterRing};

// Axial sandstone & brick ceremonial road network
static const MapSurfacePathSegment kRoads[] = {
    // Gaps coincide with bridge decks. The south processional lane stays dry between the baths.
    {{0, 266.3f}, {0, 286}, 2.7f},
    {{0, 219.7f}, {0, 221.9f}, 2.7f},
    {{0, 105.3f}, {0, 202.9f}, 3.0f},
    {{0, 37}, {0, 91.5f}, 2.8f},
    // Walk around the sanctuary wall to its east entrance, then to the looms.
    {{0, 37}, {40, 37}, 1.9f},
    {{40, 37}, {40, 0}, 1.9f},
    {{40, 26}, {45, 26}, 1.8f},
    {{30.8f, 0}, {97.5f, .72f}, 2.8f},
    {{111.3f, .72f}, {242, -.44f}, 2.5f},
    {{259, .65f}, {270, 1.4f}, 2.4f},
    // Western approach avoids the wall and the banyan, then crosses the west bridge.
    {{0, 37}, {-29, 37}, 1.85f},
    {{-29, 37}, {-49, 43}, 1.85f},
    {{-49, 43}, {-60, .72f}, 1.85f},
    {{-60, .72f}, {-97.5f, .72f}, 1.85f},
    {{-111.3f, .72f}, {-124, .72f}, 1.85f},
    {{-124, .72f}, {-129, -48}, 1.85f},
    {{-129, -48}, {-145, -100}, 1.85f},
    {{-1, 134}, {-133, 134}, 2.4f},
    {{0, 159}, {72, 159}, 1.9f},
    {{72, 159}, {72, 202.9f}, 1.9f},
    {{72, 219.7f}, {72, 225}, 1.9f},
    {{72, 225}, {12, 225}, 1.9f},
    {{12, 225}, {0, 221}, 1.9f},
    {{24, 58.5f}, {40, 58.5f}, 1.6f},
    {{40, 58.5f}, {40, 37}, 1.6f},
    {{-24, 58.5f}, {-45, 58.5f}, 1.6f},
    {{-45, 58.5f}, {-49, 43}, 1.6f},
};

// Tử Cấm Thành. Leave openings on all four sides and raise the SE corner.
// Shared by the bake, vegetation exclusions and movement colliders.
typedef struct { float x, z, width, depth, height; } DbWall;
static const DbWall kCourtWalls[] = {
    {-18.5f,42,31,1.5f,1.8f}, {18.5f,42,31,1.5f,1.8f},
    {-19,74,30,1.5f,1.8f}, {16,74,24,1.5f,1.8f}, {31,74,6,1.5f,3.1f},
    {-34,49.25f,1.5f,13,1.8f}, {-34,67.25f,1.5f,12,1.8f},
    {34,49.25f,1.5f,13,1.8f}, {34,64.25f,1.5f,6,1.8f}, {34,70.25f,1.5f,6,3.1f},
};
enum { DB_COURT_WALL_COUNT = sizeof(kCourtWalls)/sizeof(kCourtWalls[0]) };

static const ChampaBath kBaths[] = {
    {{-15, DB_PLAIN_Y, 56}, 8.5f, 1.6f},
    {{ 15, DB_PLAIN_Y, 56}, 8.5f, 1.6f},
};
#define DB_BATH_WATER_Y (DB_PLAIN_Y - .38f)

static const Vector3 kSouthBridgeStart = {0.0f, DB_PLAIN_Y, 222.0f};
static const Vector3 kSouthBridgeEnd   = {0.0f, DB_PLAIN_Y, 266.0f};

// ============================================================================
// Lighting Phases (default: sun-drenched Binh Dinh golden-crimson late afternoon)
// ============================================================================
static const MapLightingPhase kDoBanLighting[3] = {
    // 0: Golden-amber Central Vietnam afternoon (Hệ Hỏa signature — hot sun vs cool indigo shadow)
    {
        .sky = {216, 180, 146, 255}, .propTint = {255, 240, 218, 255},
        .ambient = {166, 146, 136, 255}, .sun = {255, 220, 164, 255},
        .sunDirection = {-0.62f, -0.46f, -0.62f}, .direct = 1.20f,
        .fogNear = 180.0f, .fogFar = 2800.0f, .fogDensity = 0.0011f, .fogCoverage = 0.28f,
        .post = {.enabled = true, .exposure = 1.00f, .contrast = 1.12f, .saturation = 1.04f,
                 .bloomIntensity = 0.16f, .bloomThreshold = 1.24f, .bloomKnee = 0.36f, .bloomScatter = 0.52f,
                 .hueRestore = 0.18f, .highlightProtection = 0.54f, .gtaoStrength = 0.54f,
                 .shadowTint = {0.88f, 0.90f, 1.06f}, .highlightTint = {1.08f, 1.00f, 0.88f}, .gtaoTint = {0.72f, 0.62f, 0.56f}},
        .night = 0.0f, .moonOcclusion = 0.0f, .godRay = 0.68f, .cloud = 0.28f, .mist = 0.42f,
    },
    // 1: Crimson ember dusk
    {
        .sky = {206, 128, 96, 255}, .propTint = {252, 198, 158, 255},
        .ambient = {138, 108, 118, 255}, .sun = {255, 162, 102, 255},
        .sunDirection = {-0.78f, -0.26f, -0.56f}, .direct = 1.08f,
        .fogNear = 150.0f, .fogFar = 2400.0f, .fogDensity = 0.0014f, .fogCoverage = 0.36f,
        .post = {.enabled = true, .exposure = 1.02f, .contrast = 1.12f, .saturation = 1.08f,
                 .bloomIntensity = 0.22f, .bloomThreshold = 1.16f, .bloomKnee = 0.38f, .bloomScatter = 0.56f,
                 .hueRestore = 0.20f, .highlightProtection = 0.50f, .gtaoStrength = 0.56f,
                 .shadowTint = {0.88f, 0.86f, 1.08f}, .highlightTint = {1.10f, 0.94f, 0.80f}, .gtaoTint = {0.68f, 0.56f, 0.52f}},
        .night = 0.28f, .moonOcclusion = 0.2f, .godRay = 0.84f, .cloud = 0.34f, .mist = 0.58f,
    },
    // 2: Torchlit night (sacred fire braziers & Gò Sành kilns glow against cool indigo sky)
    {
        .sky = {38, 42, 68, 255}, .propTint = {142, 144, 172, 255},
        .ambient = {64, 68, 98, 255}, .sun = {196, 196, 224, 255},
        .sunDirection = {-0.46f, -0.68f, -0.56f}, .direct = 0.58f,
        .fogNear = 120.0f, .fogFar = 2000.0f, .fogDensity = 0.0018f, .fogCoverage = 0.40f,
        .post = {.enabled = true, .exposure = 1.08f, .contrast = 1.08f, .saturation = 0.98f,
                 .bloomIntensity = 0.28f, .bloomThreshold = 1.04f, .bloomKnee = 0.40f, .bloomScatter = 0.62f,
                 .hueRestore = 0.18f, .highlightProtection = 0.50f, .gtaoStrength = 0.48f,
                 .shadowTint = {0.86f, 0.88f, 1.08f}, .highlightTint = {1.06f, 0.94f, 0.86f}, .gtaoTint = {0.64f, 0.58f, 0.66f}},
        .night = 1.0f, .moonOcclusion = 0.0f, .godRay = 0.24f, .cloud = 0.22f, .mist = 0.72f,
    },
};

// ============================================================================
// Runtime State
// ============================================================================
typedef struct {
    Model       model;
    BoundingBox bounds;
} DbTerrainTile;

static MapRegionTerrain      s_region;
static bool                  s_hasDem;
static MapPatchVFS           s_vfs;
static MapWorldManifest      s_manifest;
static MapZoneData           s_zones[4]; // 0:canh_tien, 1:hoang_de, 2:go_sanh, 3:ngon_thap_ao
static int                   s_zoneLoadedCount;

static DbTerrainTile         s_tiles[DB_MAX_TILES];
static int                   s_tileCount;
static Model                 s_roadsModel;
static MapWaterSurface       s_waterSurf, s_bathWater;
static Texture2D             s_terrainGrain;
static MapSurfaceShader      s_terrainShader;
static MapSurfaceShader      s_staticShader;
static MapSurfaceShader      s_batchShader;
static MapSurfaceShader      s_treeShader;
static MapSurfaceShader      s_roadShader;
static MapDebrisSystem       s_roadDebris;
static MapRockSystem         s_bankRocks;
static MapSkyDome            s_sky;
static MapMistSystem         s_mist;
static MapLightingController s_lighting;
static VillageScene          s_scene;
static MapTreeSystem         s_forest;
static MapLandmarkTree       s_landmarks[2];
static MapFoliageGrid        s_foliageGrid;
static MapSolidCollider      s_solidItems[DB_MAX_SOLIDS];
static MapSolidColliderSet   s_solids = {s_solidItems, 0, DB_MAX_SOLIDS};
static Vector3               s_focus;
static Camera3D              s_camera;
static bool                  s_cameraValid;
static bool                  s_ready;
static float                 s_time;

// ============================================================================
// Spatial Math & Real-DEM Blending
// ============================================================================
static float DbSmooth(float e0, float e1, float v)
{
    const float span = e1 - e0;
    if (fabsf(span) < 1e-6f) return (v >= e1) ? 1.0f : 0.0f;
    const float t = Clamp((v - e0) / span, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float DbHash01(uint32_t s)
{
    s ^= s >> 16; s *= 0x7feb352du; s ^= s >> 15; s *= 0x846ca68bu; s ^= s >> 16;
    return (float)(s & 0x00FFFFFFu) / 16777215.0f;
}

static float DbPointSegDist(Vector2 p, Vector2 a, Vector2 b)
{
    const float dx = b.x - a.x, dz = b.y - a.y;
    const float l2 = dx * dx + dz * dz;
    const float t = (l2 > 1e-6f) ? Clamp(((p.x - a.x) * dx + (p.y - a.y) * dz) / l2, 0.0f, 1.0f) : 0.0f;
    return hypotf(p.x - (a.x + dx * t), p.y - (a.y + dz * t));
}

// Southern river channel (nhánh Sông Đập Đá / Sông Côn curving below Thành Ngoại)
static float DbRiverCenterZ(float x)
{
    return 240.0f + 9.0f * sinf(x * 0.011f + 0.4f) + 4.0f * cosf(x * 0.023f);
}

static float DbRiverMask(float x, float z)
{
    const float d = fabsf(z - DbRiverCenterZ(x));
    return 1.0f - DbSmooth(11.0f, 16.5f, d);
}

static float DbBathFloor(float x, float z, void *ctx)
{
    (void)ctx;
    return ChampaKit_BathHeight(&kBaths[x > 0], x, z);
}

static float DbDemHeight(float x, float z)
{
    return s_hasDem ? MapProp_SampleRegionHeight(&s_region, x, z) : 0.0f;
}

static float DbTerrainBedY(float x, float z)
{
    const float demY = DbDemHeight(x, z);
    const float boxDist = fmaxf(fabsf(x), fabsf(z));
    if (boxDist >= 300.0f) return demY;

    // Inside playable core: smooth out the Copernicus DSM tower spike around Tháp Cánh Tiên
    // and terrace cleanly at DB_PLAIN_Y, blending 100% back into the real DEM by ±300 m.
    float blendToDem = DbSmooth(240.0f, 300.0f, boxDist);
    // Keep both landing strips at deck height until clear of the abutments.
    if (z > 256) blendToDem *= 1-(1-DbSmooth(4,12,fabsf(x)))*DbSmooth(256,264,z)*(1-DbSmooth(268,284,z));
    if (x > 240) blendToDem *= 1-(1-DbSmooth(5,12,fabsf(z)))*(1-DbSmooth(261,283,x));
    float coreY = DB_PLAIN_Y;

    for (int i = 0; i < s_zoneLoadedCount; ++i)
        coreY = MapZoneData_ApplyHeightStamps(&s_zones[i], x, z, coreY);

    const float rv = DbRiverMask(x, z);
    if (rv > 0.0f) coreY = Lerp(coreY, -0.8f, rv);
    // Cut slightly under the coping to hide the transition to the terrain grid.
    if (fabsf(x) < 25 && z > 46 && z < 57) {
        const ChampaBath *bath = &kBaths[x > 0];
        if (z < bath->bank.z+.32f && hypotf(x-bath->bank.x,z-bath->bank.z) < bath->radius+.35f)
            coreY = bath->bank.y-bath->depth;
    }

    for (int i = 0; i < 2; ++i)
        coreY = MapEarthwork_ShapeTerrain(kAllRings[i], x, z, coreY);

    return Lerp(coreY, demY, blendToDem);
}

static float DbTerrainBedCb(float x, float z, void *ctx)
{
    (void)ctx;
    return DbTerrainBedY(x, z);
}

// Strict engineered-water mask for DepthWaterGrid so low DEM corners never flood accidentally.
static float DbWaterBedCb(float x, float z, void *ctx)
{
    (void)ctx;
    for (int r = 0; r < 2; ++r) {
        float sy, depth;
        if (MapEarthwork_SampleMoat(kAllRings[r], x, z, DB_PLAIN_Y, DB_WATER_Y, &sy, &depth))
            return sy - depth;
    }
    if (DbRiverMask(x, z) > 0.05f) {
        const float y = DbTerrainBedY(x, z);
        if (y < DB_WATER_Y) return y;
    }
    return DB_WATER_Y + 5.0f;
}

static float DbRoadClearance(float x, float z)
{
    const Vector2 p = {x, z};
    float best = 1.0e9f;
    for (size_t i = 0; i < sizeof(kRoads) / sizeof(kRoads[0]); ++i)
        best = fminf(best, DbPointSegDist(p, kRoads[i].a, kRoads[i].b) - kRoads[i].halfWidth);
    return best;
}

static float DbWalkHeight(float x, float z)
{
    const MapBridge southBr = MapBridge_Foot(kSouthBridgeStart, kSouthBridgeEnd, 5.4f, 0.55f);
    Vector3 bp;
    if (MapBridge_Sample(&southBr, x, z, &bp, NULL)) return bp.y;

    for (int r = 0; r < 2; ++r) {
        for (int g = 0; g < kAllRings[r]->gateCount; ++g) {
            MapBridge br;
            if (MapEarthwork_GetGateBridge(kAllRings[r], g, DB_PLAIN_Y, &br) &&
                MapBridge_Sample(&br, x, z, &bp, NULL)) {
                return bp.y;
            }
        }
    }
    for (int r = 0; r < 2; ++r) {
        float ry;
        if (MapEarthwork_SampleWalkHeight(kAllRings[r], x, z, DB_PLAIN_Y, &ry)) return ry;
    }
    if (fabsf(x) < 25 && z > 46 && z < 57) return DbBathFloor(x,z,NULL);
    return DbTerrainBedY(x, z);
}

static float DbWalkHeightCb(float x, float z, void *ctx)
{
    (void)ctx;
    return DbWalkHeight(x, z);
}

static bool DbIsFoliageExcluded(float x, float z, void *ctx)
{
    (void)ctx;
    if (fabsf(x) < 25 && z > 46 && z < 58) return true;
    if (fabsf(x) < 36 && z > 40 && z < 76) {
        for (int i = 0; i < DB_COURT_WALL_COUNT; ++i) {
            const DbWall *w = &kCourtWalls[i];
            if (fabsf(x-w->x)<w->width*.5f+.5f && fabsf(z-w->z)<w->depth*.5f+.5f) return true;
        }
    }
    if (DbTerrainBedY(x, z) < DB_WATER_Y + 0.35f) return true;
    if (DbRoadClearance(x, z) < 1.2f) return true;
    // Keep sacred Tháp Cánh Tiên brick court, Gò Sành kiln yard, and fictional tower terrace clear
    if (fabsf(x) < 34.0f && fabsf(z) < 34.0f) return true;
    if (x > 38.0f && x < 76.0f && z > 10.0f && z < 44.0f) return true;
    if (x > -176.0f && x < -122.0f && z > 104.0f && z < 156.0f) return true;
    if (hypotf(x + 158.0f, z + 112.0f) < 30.0f) return true;
    for (int r = 0; r < 2; ++r)
        if (MapEarthwork_IsFoliageExcluded(kAllRings[r], x, z, 2.2f)) return true;
    for (int i = 0; i < s_zoneLoadedCount; ++i)
        if (MapZoneData_IsFoliageExcluded(&s_zones[i], x, z)) return true;
    return false;
}

static bool DbSampleGrassSurface(float x, float z, Vector3 *pos, Vector3 *normal, void *ctx)
{
    (void)ctx;
    const float y = DbTerrainBedY(x, z);
    const float dx = DbTerrainBedY(x + 0.9f, z) - DbTerrainBedY(x - 0.9f, z);
    const float dz = DbTerrainBedY(x, z + 0.9f) - DbTerrainBedY(x, z - 0.9f);
    if (pos) *pos = (Vector3){x, y, z};
    if (normal) *normal = Vector3Normalize((Vector3){-dx, 1.8f, -dz});
    return true;
}

static float DbGrassDensity(float x, float z, float y, Vector3 normal, void *ctx)
{
    (void)y; (void)ctx;
    if (normal.y < 0.72f) return 0.0f;
    if (DbIsFoliageExcluded(x, z, NULL)) return 0.0f;
    return 0.42f + 0.30f * sinf(x * 0.04f + z * 0.03f);
}

// ============================================================================
// Public Queries (matched to scripts/generate_map_registry.py)
// ============================================================================
float GetGroundHeightDoBanMap(float x, float z)
{
    return DbWalkHeight(x, z);
}

bool SampleGroundSurfaceDoBanMap(float x, float z, Vector3 *outPos, Vector3 *outNormal)
{
    const float y = DbWalkHeight(x, z);
    const float dx = DbWalkHeight(x + 0.6f, z) - DbWalkHeight(x - 0.6f, z);
    const float dz = DbWalkHeight(x, z + 0.6f) - DbWalkHeight(x, z - 0.6f);
    if (outPos) *outPos = (Vector3){x, y, z};
    if (outNormal) *outNormal = Vector3Normalize((Vector3){-dx, 1.2f, -dz});
    return true;
}

bool GetWaterInfoDoBanMap(float x, float z, float *outSurfaceY, float *outDepth)
{
    for (int r = 0; r < 2; ++r) {
        float sy, depth;
        if (MapEarthwork_SampleMoat(kAllRings[r], x, z, DB_PLAIN_Y, DB_WATER_Y, &sy, &depth)) {
            if (outSurfaceY) *outSurfaceY = sy;
            if (outDepth) *outDepth = depth;
            return true;
        }
    }
    const float floor = DbBathFloor(x,z,NULL);
    if (floor < DB_BATH_WATER_Y) {
        if (outSurfaceY) *outSurfaceY = DB_BATH_WATER_Y;
        if (outDepth) *outDepth = DB_BATH_WATER_Y-floor;
        return true;
    }
    const float bedY = DbTerrainBedY(x, z);
    if (DbRiverMask(x, z) > 0.05f && bedY < DB_WATER_Y - 0.05f) {
        if (outSurfaceY) *outSurfaceY = DB_WATER_Y;
        if (outDepth) *outDepth = DB_WATER_Y - bedY;
        return true;
    }
    return false;
}

void SetWaterInteractorDoBanMap(Vector3 pos, Vector3 vel, float radius)
{
    float bathDepth = DB_BATH_WATER_Y - DbBathFloor(pos.x, pos.z, NULL);
    if (s_bathWater.ready) {
        float bathSub = (bathDepth > 0.01f) ? Clamp((DB_BATH_WATER_Y + 0.22f - pos.y) / 0.55f, 0.0f, 1.0f) : 0.0f;
        MapProp_SetWaterInteractor(&s_bathWater, pos, vel, radius, bathSub);
    }
    if (s_waterSurf.ready) {
        float surfY = 0.0f, depth = 0.0f;
        float sub = (GetWaterInfoDoBanMap(pos.x, pos.z, &surfY, &depth) && depth > 0.01f && bathDepth <= 0.0f)
                        ? Clamp((surfY + 0.25f - pos.y) / 0.60f, 0.0f, 1.0f)
                        : 0.0f;
        MapProp_SetWaterInteractor(&s_waterSurf, pos, vel, radius, sub);
    }
}

void AddWaterRippleDoBanMap(Vector3 pos, float radius, float strength)
{
    if (s_bathWater.ready && DbBathFloor(pos.x, pos.z, NULL) < DB_BATH_WATER_Y)
        MapProp_AddWaterRipple(&s_bathWater, pos, radius, strength);
    if (s_waterSurf.ready)
        MapProp_AddWaterRipple(&s_waterSurf, pos, radius, strength);
}

bool DoBan_FindAnchorById(const char *anchorId, Vector3 *outPos)
{
    if (!anchorId || !anchorId[0]) return false;
    for (int i = 0; i < s_zoneLoadedCount; ++i) {
        Vector2 xz;
        if (MapZoneData_FindAnchor(&s_zones[i], anchorId, &xz)) {
            if (outPos) *outPos = (Vector3){xz.x, DbWalkHeight(xz.x, xz.y), xz.y};
            return true;
        }
    }
    return false;
}

void DoBan_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    if (!pos) return;
    MapProp_ResolveSolidCollisions(&s_solids, pos, agentRadius, stepHeight, inOutGroundY,
                                   DbWalkHeightCb, NULL);
}

// ============================================================================
// Terrain Mesh Tiling & Real-DEM Surrounding Tiles (dry Bình Định red-laterite / savannah)
// ============================================================================
static Color DbTerrainVertexColor(float x, float y, float z, Vector3 normal)
{
    const float grain = Clamp(0.5f + 0.22f * sinf(x * 0.05f + z * 0.035f) +
                              0.16f * cosf(z * 0.07f - x * 0.04f), 0.0f, 1.0f);
    // Dry Central Vietnam sun-baked golden savannah grass & iron-rich red-laterite soil!
    const Color dryGrass = ColorLerp((Color){154, 126, 74, 255}, (Color){178, 150, 92, 255}, grain);
    const Color laterite = ColorLerp((Color){142,  82, 52, 255}, (Color){166,  98, 62, 255}, grain);
    const Color hillScrub = ColorLerp((Color){116, 102, 74, 255}, (Color){144, 118, 84, 255}, grain);
    const Color hillPeak  = ColorLerp((Color){ 98,  92, 82, 255}, (Color){128, 112, 92, 255}, grain);
    const float slope = 1.0f - normal.y;
    Color col = ColorLerp(dryGrass, laterite, DbSmooth(0.10f, 0.36f, slope) * 0.90f);
    if (y > 12.0f) col = ColorLerp(col, hillScrub, DbSmooth(12.0f, 55.0f, y) * 0.72f);
    if (y > 90.0f) col = ColorLerp(col, hillPeak, DbSmooth(90.0f, 260.0f, y) * 0.65f);
    if (y < DB_WATER_Y + 0.65f && hypotf(x, z) < 320.0f) {
        col = ColorLerp((Color){106, 86, 68, 255}, col, DbSmooth(DB_WATER_Y - 0.1f, DB_WATER_Y + 0.65f, y));
    }
    const float road = 1.0f - DbSmooth(-0.4f, 1.2f, DbRoadClearance(x, z));
    col = ColorLerp(col, (Color){168, 118, 84, 255}, road * 0.70f);
    return col;
}

static Model DbBuildMeshFromAxes(const float *xs, int cols, const float *zs, int rows)
{
    Mesh mesh = {0};
    mesh.vertexCount = cols * rows;
    mesh.triangleCount = 2 * (cols - 1) * (rows - 1);
    mesh.vertices = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.normals = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.colors = MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.normals || !mesh.colors || !mesh.indices) {
        MemFree(mesh.vertices); MemFree(mesh.texcoords); MemFree(mesh.normals);
        MemFree(mesh.colors); MemFree(mesh.indices);
        return (Model){0};
    }
    const float spanX = DB_CORE_MAX_X - DB_CORE_MIN_X;
    const float spanZ = DB_CORE_MAX_Z - DB_CORE_MIN_Z;
    for (int r = 0; r < rows; ++r) {
        const float z = zs[r];
        for (int c = 0; c < cols; ++c) {
            const float x = xs[c];
            float y = DbTerrainBedY(x, z);
            // Snap extra courtyard edge samples to the neighbouring coarse triangle.
            if ((z == 0 || z == 100) && fabsf(x) < 25) {
                float left = floorf(x/DB_CORE_STEP)*DB_CORE_STEP;
                y = Lerp(DbTerrainBedY(left,z),DbTerrainBedY(left+DB_CORE_STEP,z),(x-left)/DB_CORE_STEP);
            }
            if (fabsf(x) == 100 && z > 45 && z < 60) {
                float nearZ = floorf(z/DB_CORE_STEP)*DB_CORE_STEP;
                y = Lerp(DbTerrainBedY(x,nearZ),DbTerrainBedY(x,nearZ+DB_CORE_STEP),(z-nearZ)/DB_CORE_STEP);
            }
            const float stepSample = (fabsf(x) > 300.0f || fabsf(z) > 300.0f) ? 15.0f : 0.9f;
            const float dx = DbTerrainBedY(x + stepSample, z) - DbTerrainBedY(x - stepSample, z);
            const float dz = DbTerrainBedY(x, z + stepSample) - DbTerrainBedY(x, z - stepSample);
            const Vector3 n = Vector3Normalize((Vector3){-dx, 2.0f * stepSample, -dz});
            const Color col = DbTerrainVertexColor(x, y, z, n);
            const int i = r * cols + c;
            mesh.vertices[i * 3] = x;
            mesh.vertices[i * 3 + 1] = y;
            mesh.vertices[i * 3 + 2] = z;
            mesh.texcoords[i * 2] = Clamp((x - DB_CORE_MIN_X) / spanX, 0.0f, 1.0f);
            mesh.texcoords[i * 2 + 1] = Clamp((z - DB_CORE_MIN_Z) / spanZ, 0.0f, 1.0f);
            mesh.normals[i * 3] = n.x;
            mesh.normals[i * 3 + 1] = n.y;
            mesh.normals[i * 3 + 2] = n.z;
            mesh.colors[i * 4] = col.r;
            mesh.colors[i * 4 + 1] = col.g;
            mesh.colors[i * 4 + 2] = col.b;
            mesh.colors[i * 4 + 3] = 255;
        }
    }
    unsigned short *idx = mesh.indices;
    for (int r = 0; r < rows - 1; ++r) {
        for (int c = 0; c < cols - 1; ++c) {
            const unsigned short a = (unsigned short)(r * cols + c);
            const unsigned short b = (unsigned short)(a + 1);
            const unsigned short d = (unsigned short)(a + cols);
            const unsigned short e = (unsigned short)(d + 1);
            *idx++ = a; *idx++ = d; *idx++ = b;
            *idx++ = b; *idx++ = d; *idx++ = e;
        }
    }
    UploadMesh(&mesh, false);
    return LoadModelFromMesh(mesh);
}

static Model DbCreateRegionMeshCb(const float *xs, int cols, const float *zs, int rows, void *ctx)
{
    (void)ctx;
    return DbBuildMeshFromAxes(xs, cols, zs, rows);
}

// Only the two court tiles need sub-metre samples behind the laterite banks.
// Keep all original grid vertices and subdivide only across the flat courtyard.
static int DbCourtAxis(float *values, float start, int cells, float lo, float hi)
{
    int n = 0;
    for (int i = 0; i < cells; ++i) {
        float v = start+i*DB_CORE_STEP;
        int div = v >= lo && v < hi ? 10 : 1;
        for (int j = 0; j < div; ++j) values[n++] = v+j*DB_CORE_STEP/div;
    }
    values[n++] = start+cells*DB_CORE_STEP;
    return n;
}

static void DbBuildCoreTerrain(void)
{
    s_tileCount = 0;
    float xs[DB_TILE_CELLS*10+1], zs[DB_TILE_CELLS*10+1];
    for (int r = 0; r < DB_CORE_ROWS - 1 && s_tileCount < DB_MAX_TILES; r += DB_TILE_CELLS) {
        const int r1 = (r + DB_TILE_CELLS < DB_CORE_ROWS - 1) ? (r + DB_TILE_CELLS) : (DB_CORE_ROWS - 1);
        float startZ = DB_CORE_MIN_Z + r*DB_CORE_STEP;
        for (int c = 0; c < DB_CORE_COLS - 1 && s_tileCount < DB_MAX_TILES; c += DB_TILE_CELLS) {
            const int c1 = (c + DB_TILE_CELLS < DB_CORE_COLS - 1) ? (c + DB_TILE_CELLS) : (DB_CORE_COLS - 1);
            float startX = DB_CORE_MIN_X + c*DB_CORE_STEP;
            bool court = startZ == 0 && (startX == -100 || startX == 0);
            int nCols = DbCourtAxis(xs,startX,c1-c,-25,court ? 25 : -25);
            int nRows = DbCourtAxis(zs,startZ,r1-r,45,court ? 60 : 45);
            Model m = DbBuildMeshFromAxes(xs, nCols, zs, nRows);
            if (m.meshCount > 0) {
                s_tiles[s_tileCount++] = (DbTerrainTile){
                    .model = m,
                    .bounds = GetMeshBoundingBox(m.meshes[0]),
                };
            }
        }
    }
}

// ============================================================================
// VillageScene Architectural Builders (Champa Toolkit + Earthwork Toolkit)
// ============================================================================
static void DbDrawCanhTienGroup(void *user)
{
    (void)user;
    // Sacred red-brick & laterite enclosure wall framing real Tháp Cánh Tiên (opened on East by Gopura)
    const float y = DB_CANH_TIEN_Y;
    ChampaKit_DrawEnclosureWall((Vector3){-28.0f, y, -28.0f}, (Vector3){ 28.0f, y, -28.0f}, 2.6f, NULL, NULL);
    ChampaKit_DrawEnclosureWall((Vector3){-28.0f, y,  28.0f}, (Vector3){ 28.0f, y,  28.0f}, 2.6f, NULL, NULL);
    ChampaKit_DrawEnclosureWall((Vector3){-28.0f, y, -28.0f}, (Vector3){-28.0f, y,  28.0f}, 2.6f, NULL, NULL);
    ChampaKit_DrawEnclosureWall((Vector3){ 28.0f, y, -28.0f}, (Vector3){ 28.0f, y,  -3.2f}, 2.6f, NULL, NULL);
    ChampaKit_DrawEnclosureWall((Vector3){ 28.0f, y,   3.2f}, (Vector3){ 28.0f, y,  28.0f}, 2.6f, NULL, NULL);
    if (s_zoneLoadedCount > 0) MapZoneData_DrawProps(&s_zones[0], DbWalkHeightCb, NULL);
}

static void DbDrawHoangDeGroup(void *user)
{
    (void)user;
    const Color tint = s_lighting.current.propTint;
    MapEarthwork_DrawRampart(&kInnerRing, DB_PLAIN_Y, NULL, NULL, tint);
    MapEarthwork_DrawGates(&kInnerRing, DB_PLAIN_Y, NULL, NULL, tint);
    for (int i = 0; i < DB_COURT_WALL_COUNT; ++i) {
        const DbWall *w = &kCourtWalls[i];
        ChampaKit_DrawLateriteWall((Vector3){w->x,DB_PLAIN_Y,w->z}, w->width>w->depth ? 0 : 90,
                                   fmaxf(w->width,w->depth),w->height);
    }
    for (int i = 0; i < 2; ++i) ChampaKit_DrawHalfMoonBath(&kBaths[i]);
    if (s_zoneLoadedCount > 1) MapZoneData_DrawProps(&s_zones[1], DbWalkHeightCb, NULL);
}

static void DbDrawOuterGroup(void *user)
{
    (void)user;
    const Color tint = s_lighting.current.propTint;
    MapEarthwork_DrawRampart(&kOuterRing, DB_PLAIN_Y, NULL, NULL, tint);
    MapEarthwork_DrawGates(&kOuterRing, DB_PLAIN_Y, NULL, NULL, tint);
    // South River Bridge over nhánh Sông Đập Đá
    const MapBridge br = MapBridge_Foot(kSouthBridgeStart, kSouthBridgeEnd, 5.4f, 0.55f);
    VillageKit_DrawBridgeDeck(&br, tint);
    for (int k = 1; k <= 3; ++k) {
        const float t = (float)k / 4.0f;
        const float mz = Lerp(kSouthBridgeStart.z, kSouthBridgeEnd.z, t);
        const float my = MapBridge_Height(&br, k * 2);
        for (int side = -1; side <= 1; side += 2) {
            VillageBake_EmitCylinderEx((Vector3){(float)side * 2.3f, -1.5f, mz},
                                       (Vector3){(float)side * 2.3f, my, mz},
                                       0.16f, 0.14f, 8, ColorTint((Color){76, 52, 38, 255}, tint));
        }
    }
}

static void DbDrawPhuLocGroup(void *user)
{
    (void)user;
    // The distant hilltop reference has its own culling bounds.
    const ChampaKalanSpec phuLoc = {
        .baseWidth = 10.0f, .totalHeight = 22.0f, .tiers = 4,
        .sandstoneCorners = true, .hasVestibule = true, .litBraziers = false, .glowCore = false, .seed = 7001u,
    };
    ChampaKit_DrawKalan((Vector3){DB_PHU_LOC_X, DbDemHeight(DB_PHU_LOC_X, DB_PHU_LOC_Z), DB_PHU_LOC_Z},
                        90.0f, &phuLoc);
}

static void DbDrawGoSanhGroup(void *user)
{
    (void)user;
    if (s_zoneLoadedCount > 2) MapZoneData_DrawProps(&s_zones[2], DbWalkHeightCb, NULL);
}

static void DbDrawNgonThapAoGroup(void *user)
{
    (void)user;
    if (s_zoneLoadedCount > 3) MapZoneData_DrawProps(&s_zones[3], DbWalkHeightCb, NULL);
}

static const VillageSceneGroup kSceneGroups[] = {
    {{{-42.0f, -2.0f, -42.0f}, {48.0f, 28.0f, 42.0f}}, DbDrawCanhTienGroup, NULL, NULL, {18.0f, 6.0f, 0.0f, 0}},
    {{{-116.0f, -2.0f, -104.0f}, {116.0f, 16.0f, 118.0f}}, DbDrawHoangDeGroup, NULL, NULL, {0.0f, 5.0f, 92.0f, 0}},
    {{{-270.0f, -4.0f, -225.0f}, {270.0f, 18.0f, 280.0f}}, DbDrawOuterGroup, NULL, NULL, {0, 0, 0, 0}},
    {{{1560,-3,-2850}, {1600,96,-2810}}, DbDrawPhuLocGroup, NULL, NULL, {0}},
    {{{-190.0f, -2.0f, 92.0f}, {-26.0f, 14.0f, 166.0f}}, DbDrawGoSanhGroup, NULL, NULL, {-147.0f, 4.5f, 128.0f, 0}},
    {{{-196.0f, -2.0f, -150.0f}, {-120.0f, 26.0f, -74.0f}}, DbDrawNgonThapAoGroup, NULL, NULL, {-158.0f, 6.5f, -112.0f, 0}},
};

static void DbSyncKitContext(bool shadowPass)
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
    ChampaKit_SetContext(&ctx);
}

static void DbBeforeBakeCb(bool shadowPass, void *ctx)
{
    (void)ctx;
    DbSyncKitContext(shadowPass);
}

// ============================================================================
// Flora & Rocks (dry sun-baked Central Vietnam sparse coastal groves)
// ============================================================================
static void DbCreateFlora(void)
{
    s_landmarks[0] = MapProp_BakeLandmarkTreeLods((Vector3){-38.0f, DbWalkHeight(-38.0f, 30.0f), 30.0f}, (MapLandmarkTreeConfig){
        .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.05f, .seed = 6901u,
        .barkStyle = MAP_BARK_FURROWED, .sampleGroundY = DbWalkHeightCb,
    });
    s_landmarks[1] = MapProp_BakeLandmarkTreeLods((Vector3){42.0f, DbWalkHeight(42.0f, 110.0f), 110.0f}, (MapLandmarkTreeConfig){
        .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.12f, .seed = 6907u,
        .barkStyle = MAP_BARK_FURROWED, .sampleGroundY = DbWalkHeightCb,
    });

    s_bankRocks = MapProp_CreateRockSystem("assets/textures/rock_diffuse.png",
                                           "assets/textures/rock_normal.png",
                                           "assets/textures/rock_roughness.png", 120);
    for (int i = 0; i < 48; ++i) {
        const float x = Lerp(-230.0f, 230.0f, (float)i / 47.0f);
        if (fabsf(x) < 12.0f) continue;
        const float side = (i & 1) ? 1.0f : -1.0f;
        const float rz = DbRiverCenterZ(x) + side * (13.8f + 1.5f * DbHash01(7100u + (uint32_t)i));
        const float r = 0.65f + 1.1f * DbHash01(7200u + (uint32_t)i * 17u);
        MapProp_AddGroundedRock(&s_bankRocks, (Vector3){x, 0.0f, rz}, r, r * 0.55f,
                                360.0f * DbHash01(7300u + (uint32_t)i), MAP_ROCK_SANDSTONE,
                                DbTerrainBedCb, NULL);
    }

    enum { TREE_CAP = 360 };
    MapTreePlacement *trees = MemAlloc(TREE_CAP * sizeof(*trees));
    int count = 0;
    if (trees) {
        // Shade at the court edges, bridge landings and along the potters' road.
        static const Vector2 shade[] = {
            {-28,54},{-31,48},{-22,64},{-15,69},{27,55},{30,50},{22,65},
            {14,68},{48,15},{68,23},{64,36},{50,37},{-19,117},{19,116},
            {-22,121},{23,123},{-12,178},{14,184},{-10,218},{11,219},
            {-28,126},{-32,124},{-36,144},{-55,141},{-63,127},{-68,125},
            {-79,125},{-98,120},{-108,143},{-112,140},{-130,124},{-165,128},
        };
        for (size_t i = 0; i < sizeof(shade)/sizeof(shade[0]); ++i) {
            float x = shade[i].x, z = shade[i].y, y = DbTerrainBedY(x,z);
            if (y < DB_PLAIN_Y-.3f || y > DB_PLAIN_Y+.3f) continue;
            float sc = .92f+.5f*DbHash01(843u+(uint32_t)i);
            trees[count++] = (MapTreePlacement){
                .position = {x,y-.12f,z}, .scaleXZ = sc, .scaleY = sc*1.14f,
                .rotationDeg = 137.5f*i, .phase = DbHash01(217u+(uint32_t)i),
                .canopyTint = {146,171,103,255}, .archetype = MAP_TREE_VALLEY_BROADLEAF,
            };
        }
        for (int i = 0; i < 2200 && count < TREE_CAP; ++i) {
            const uint32_t s = 8400u + (uint32_t)i * 73u;
            const float x = Lerp(-290.0f, 290.0f, DbHash01(s));
            const float z = Lerp(-290.0f, 290.0f, DbHash01(s + 13u));
            if (DbIsFoliageExcluded(x, z, NULL)) continue;
            if (DbRoadClearance(x, z) < 5.0f) continue;
            if (hypotf(x, z) < 52.0f) continue; // keep Tháp Cánh Tiên skyline unobstructed!
            if (fabsf(x) < 18.0f && z > 88.0f && z < 142.0f) continue; // keep South Gate axial approach clear!
            const float y = DbWalkHeight(x, z);
            if (y < DB_WATER_Y + 0.6f) continue;
            const float sc = 0.80f + 0.68f * DbHash01(s + 29u);
            const unsigned int kindRoll = s % 5u;
            trees[count++] = (MapTreePlacement){
                .position = {x, y - 0.12f, z},
                .scaleXZ = sc,
                .scaleY = sc * (0.92f + 0.25f * DbHash01(s + 37u)),
                .rotationDeg = 360.0f * DbHash01(s + 41u),
                .phase = DbHash01(s + 47u),
                .canopyTint = ColorLerp((Color){168, 152, 92, 255}, (Color){204, 174, 108, 255}, DbHash01(s + 53u)),
                .archetype = (kindRoll < 3u) ? MAP_TREE_VALLEY_BROADLEAF : MAP_TREE_GUAVA,
            };
        }
        s_forest = MapProp_CreateTreeSystem(trees, count, NULL, (Vector3){0}, 320.0f);
        MemFree(trees);
    }

    MapFoliageGrid_Init(&s_foliageGrid, &(MapFoliageGridConfig){
        .cellSize = 20.0f,
        .halfExtentCells = 4,
        .spacing = 0.56f,
        .maxTuftsPerCell = 1200,
        .buildBudgetMs = 1.5f,
        .minSlopeY = 0.72f,
        .minHeight = 0.20f,
        .maxHeight = 0.48f,
        .minRadius = 0.20f,
        .maxRadius = 0.36f,
        .worldSeed = 7121u,
        .style = {
            .rootColor = {84, 62, 34, 255},
            .tipColor = {174, 146, 78, 255},
            .bladesPerClump = 6,
            .bladeSegments = 3,
            .bladeWidthScale = 0.16f,
            .chunkSize = 10.0f,
            .lodDistance = 42.0f,
            .midLodDistance = 28.0f,
            .drawDistance = 110.0f,
            .shadowDistance = 24.0f,
            .packedAtlas = true,
            .noFocalLod = true,
            .growthForm = MAP_MEADOW_GROWTH_GRASS,
            .botanicalVariation = 0.46f,
            .minBladeHeight = 0.21f,
            .maxBladeHeight = 0.54f,
            .minBladeWidth = 0.0125f,
            .maxBladeWidth = 0.019f,
            .clumpHeightVariation = 0.96f,
        },
        .sampleSurface = DbSampleGrassSurface,
        .isExcluded = DbIsFoliageExcluded,
        .sampleDensity = DbGrassDensity,
        .ctx = NULL,
    });
}

// ============================================================================
// Shadow Callback & PrepareFrame
// ============================================================================
static void DbDrawCasters(Shader depth, bool staticPass)
{
    if (!s_ready || depth.id == 0) return;
    DbSyncKitContext(true);
    const Matrix lightVP = EnvShadow_GetActiveLightVP();
    VillageScene_DrawShadowCasters(&s_scene, depth, staticPass, lightVP, s_staticShader.shader.id != 0);
    for (int i = 0; i < 2; ++i) {
        if (MapProp_IsBoxInLight(s_landmarks[i].bounds, lightVP))
            MapProp_DrawLandmarkTree(&s_landmarks[i], WHITE, (Shader){0}, depth, staticPass);
    }
    if (s_forest.ready)
        MapProp_DrawTreeSystemShadowCasters(&s_forest, depth, s_time, (Vector2){0.74f, 0.42f}, 0.22f);
}

static void DbShadowCasterCb(Shader depth, void *user)
{
    (void)user;
    DbDrawCasters(depth, false);
}

void DoBan_PrepareFrame(Camera3D camera)
{
    s_camera = camera;
    s_cameraValid = true;
    for (int i = 0; i < 2; ++i) MapProp_PrepareLandmarkTree(&s_landmarks[i], camera);
    EnvShadow_SetFocus(camera.target, 48.0f);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, DbBeforeBakeCb, NULL);
    if (s_ready && EnvShadow_NeedsStaticCapture()) {
        EnvShadow_BeginStaticCapture(camera.target, 180.0f);
        if (EnvShadow_IsCapturing()) {
            DbDrawCasters(EnvShadow_GetDepthShader(), true);
            EnvShadow_EndStaticCapture();
        }
    }
    MapFoliageGrid_Update(&s_foliageGrid, camera.target, 6);
    if (s_forest.ready) MapProp_PrepareTreeSystem(&s_forest, camera);
}

// ============================================================================
// Lifecycle (Init / Update / Draw / DrawTransparent / Unload)
// ============================================================================
static bool DbRoadDebrisSurface(float x, float z, Vector3 *point, Vector3 *normal)
{
    if (!SampleGroundSurfaceDoBanMap(x, z, point, normal) || point->y <= DB_WATER_Y + 0.05f)
        return false;
    if (DbRoadClearance(x, z) < 0.05f) point->y += 0.058f;
    return true;
}

static void DbLoadZoneData(void)
{
    s_zoneLoadedCount = 0;
    MapPatchVFS_Init(&s_vfs, "assets/worlds/do_ban", "patches/do_ban", "WUXING_DO_BAN_PATCH_DIR");
    MapWorldManifest_Init(&s_manifest);
    if (!MapWorldManifest_LoadFromVFS(&s_manifest, &s_vfs)) return;
    for (int i = 0; i < s_manifest.zoneCount && s_zoneLoadedCount < 4; ++i) {
        MapZoneData_Init(&s_zones[s_zoneLoadedCount]);
        if (MapZoneData_LoadFromVFS(&s_zones[s_zoneLoadedCount], &s_vfs,
                                    s_manifest.zones[i].id, s_manifest.zones[i].file)) {
            s_zoneLoadedCount++;
        }
    }
}

void InitDoBanMap(void)
{
    UnloadDoBanMap();
    VillageKit_Init();
    VillageKit_SetStoneProfile(VK_STONE_SANDSTONE);
    DbLoadZoneData();

    const char *elevPath = (s_manifest.elevationAsset[0])
        ? s_manifest.elevationAsset
        : "assets/maps/do_ban/elevation.bin";
    s_hasDem = MapProp_LoadRegionElevation(&s_region, elevPath,
        DB_CORE_STEP, DB_CORE_MIN_X, DB_CORE_MIN_Z, DB_CORE_MAX_X, DB_CORE_MAX_Z);

    s_terrainShader = MapSurface_LoadShader("#define MAP_SURFACE_TERRAIN 1\n", false);
    s_staticShader  = MapSurface_LoadShader("#define MAP_SURFACE_VILLAGE 1\n", false);
    s_batchShader   = MapSurface_LoadShader("#define MAP_SURFACE_BATCH 1\n", true);
    s_treeShader    = MapSurface_LoadShader("#define MAP_SURFACE_TREE 1\n", false);
    s_roadShader    = MapSurface_LoadShader("#define MAP_SURFACE_APPROACH 1\n#define MAP_CART_ROAD 1\n", false);

    DbBuildCoreTerrain();
    if (s_hasDem) {
        MapProp_BuildRegionTiles(&s_region, DB_CORE_MIN_X, DB_CORE_MIN_Z, DB_CORE_STEP,
                                 DB_CORE_COLS, DB_CORE_ROWS, DB_REGION_CELLS,
                                 DbCreateRegionMeshCb, NULL);
    }
    s_ready = (s_tileCount > 0);
    s_time = 0.0f;
    s_cameraValid = false;

    // Spawn on South Gate ceremonial axis facing Đôi voi đá, south Gopura & Tháp Cánh Tiên!
    s_focus = (Vector3){0.0f, DbWalkHeight(0.0f, 122.0f), 122.0f};

    if (s_ready) {
        s_terrainGrain = MapProp_BakeTerrainMaskTexture(&(MapTerrainMaskBakeConfig){
            .width = 1024, .height = 1024,
            .minX = DB_CORE_MIN_X, .maxX = DB_CORE_MAX_X,
            .minZ = DB_CORE_MIN_Z, .maxZ = DB_CORE_MAX_Z,
            .grainImagePath = "assets/textures/grass_ground_diffuse.png",
        });
        if (s_terrainGrain.id) {
            for (int i = 0; i < s_tileCount; ++i) {
                if (s_tiles[i].model.materialCount > 0)
                    SetMaterialTexture(&s_tiles[i].model.materials[0], MATERIAL_MAP_DIFFUSE, s_terrainGrain);
            }
        }

        s_roadsModel = MapProp_CreateRoadRibbon(kRoads, (int)(sizeof(kRoads) / sizeof(kRoads[0])),
            DbTerrainBedCb, NULL, 2.0f, 0.06f,
            (Color){194, 146, 116, 255}, (Color){166, 118, 92, 255}, 0.88f,
            VillageKit_GetTexture(VK_TEX_LATERITE));

        enum { ROAD_DEBRIS_CAP = 4200 };
        MapDebrisPlacement *roadItems = (MapDebrisPlacement *)MemAlloc(ROAD_DEBRIS_CAP * sizeof(*roadItems));
        if (roadItems) {
            const int n = MapProp_AppendPathDebris(roadItems, 0, ROAD_DEBRIS_CAP,
                                                   kRoads, (int)(sizeof(kRoads) / sizeof(kRoads[0])),
                                                   7201u, 2.8f, 0.90f);
            s_roadDebris = MapProp_CreateDebrisSystemEx(roadItems, n, (MapDebrisConfig){
                .sampleSurface = DbRoadDebrisSurface, .style = MAP_DEBRIS_ARID,
                .scatterChips = true, .drawDistance = 72.0f,
            });
            MemFree(roadItems);
        }

        const Color shallowCol = {42, 82, 82, 255};
        const Color deepCol = {12, 34, 44, 255};
        const Vector2 flow = {0.36f, 0.03f};
        Model waterMesh = MapProp_CreateDepthWaterGrid(
            DB_CORE_MIN_X, DB_CORE_MAX_X, DB_CORE_MIN_Z, DB_CORE_MAX_Z,
            3.0f, DB_WATER_Y, 0.9f,
            shallowCol, deepCol, 2.6f, flow, DbWaterBedCb, NULL);
        s_waterSurf = MapProp_WrapDepthWaterModel(
            waterMesh, MapProp_DefaultRiverWaterConfig(shallowCol, deepCol, 2.6f, flow, 7721u));

        MapWaterConfig bath = MapProp_DefaultPondWaterConfig(
            (Vector3){0, DB_BATH_WATER_Y, 52}, 25, 6, DB_PLAIN_Y, 7781u);
        bath.maxDepth = kBaths[0].depth + DB_BATH_WATER_Y - DB_PLAIN_Y;
        Model pools = MapProp_CreateDepthWaterGrid(-25,25,46,57,.32f,DB_BATH_WATER_Y,.16f,
            bath.shallowColor,bath.deepColor,bath.maxDepth,(Vector2){0,1},DbBathFloor,NULL);
        s_bathWater = MapProp_WrapDepthWaterModel(pools,bath);
        s_sky = MapProp_CreateSkyDome();
        MapMist_Init(&s_mist);
        DbCreateFlora();
    }

    s_solids.count = 0;
    for (int i = 0; i < DB_COURT_WALL_COUNT; ++i) {
        const DbWall *w = &kCourtWalls[i];
        MapProp_AddSolidCollider(&s_solids,w->x,w->z,w->width*.5f,w->depth*.5f,DB_PLAIN_Y+w->height,false);
    }
    for (int i = 0; i < s_zoneLoadedCount; ++i) MapZoneData_AddColliders(&s_zones[i], &s_solids);

    VillageScene_Init(&s_scene, kSceneGroups, (int)(sizeof(kSceneGroups)/sizeof(kSceneGroups[0])));
    MapManager_SetActiveMetadata(&(MapSpatialMetadata){
        .spawnPoint = s_focus,
        .arenaCenter = {0.0f, DB_PLAIN_Y, 0.0f},
        .arenaRadius = 260.0f,
        .hasPlayableRect = true,
        .minX = -270.0f, .maxX = 270.0f,
        .minZ = -260.0f, .maxZ = 270.0f,
    });
    MapManager_RegisterCollisionHooks("DO_BAN", DoBan_ResolveCollision);
    Environment_SetTimeOfDaySpeed(0.0f);
    MapLighting_Init(&s_lighting, kDoBanLighting, 3);
    MapLighting_SetPhase(&s_lighting, 0, false, &s_sky);
    static const float devClockTimes[] = {0.625f, 0.75f, 0.0f};
    MapLighting_UseDevTime(&s_lighting, &s_sky, devClockTimes);
    MapManager_SetGrassEditSource(NULL, &s_foliageGrid);
    MapLighting_Apply(&s_lighting, &s_sky);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, DbBeforeBakeCb, NULL);
    EnvShadow_SetFocus(s_focus, 48.0f);
    if (s_ready) EnvShadow_SetMapCasterCallback(DbShadowCasterCb, NULL);
}

void UpdateDoBanMap(float dt)
{
    if (!s_ready || !isfinite(dt) || dt < 0.0f) return;
    s_time += dt;
    MapLighting_Update(&s_lighting, dt, &s_sky);
    if (s_bathWater.ready) {
        MapProp_UpdateWaterSurface(&s_bathWater,dt);
        MapProp_PrepareWaterSurface(&s_bathWater);
    }
}

void DrawDoBanMap(void)
{
    if (!s_ready) return;
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    const Color tint = s_lighting.current.propTint;
    const MapSurfaceLightingState surfaceState = MapLighting_GetSurfaceState(&s_lighting);
    const bool useBaked = (s_staticShader.shader.id != 0);

    // 1. Baked Champa temples, Kosa Grha, Gopuras, elephants, laterite walls & Gò Sành kilns
    VillageScene_DrawOpaque(&s_scene, eye, s_staticShader, &surfaceState, 0, useBaked);

    // 2. Landmark banyans & river sandstone boulders
    MapSurface_Begin(s_treeShader, &surfaceState, 0, false);
    for (int i = 0; i < 2; ++i) {
        if (MapProp_IsBoxVisible(s_landmarks[i].bounds))
            MapProp_DrawLandmarkTree(&s_landmarks[i], tint, s_treeShader.shader, (Shader){0}, false);
    }
    if (s_treeShader.shader.id) EndShaderMode();
    MapProp_DrawRockSystem(&s_bankRocks, false);

    // 3. Core terrain + real Copernicus GLO-30 DEM tiles out to ±7.5 km
    MapSurface_Begin(s_terrainShader, &surfaceState, 0, false);
    const MapSurfaceTerrainParams tp = {
        .minX = DB_CORE_MIN_X, .maxX = DB_CORE_MAX_X,
        .minZ = DB_CORE_MIN_Z, .maxZ = DB_CORE_MAX_Z,
        .clayGradient = {140.0f, 240.0f, 0.0f, 0.0f},
        .clayColorA = {0.64f, 0.44f, 0.34f},
        .clayColorB = {0.56f, 0.38f, 0.30f},
    };
    MapSurface_SetTerrainParams(s_terrainShader, &tp);
    for (int i = 0; i < s_tileCount; ++i) {
        if (MapProp_IsBoxVisible(s_tiles[i].bounds)) {
            if (s_tiles[i].model.materialCount > 0)
                s_tiles[i].model.materials[0].shader = s_terrainShader.shader;
            DrawModel(s_tiles[i].model, (Vector3){0}, 1.0f, tint);
        }
    }
    if (s_hasDem) {
        MapProp_DrawRegionTiles(&s_region, eye, 7800.0f, tint, s_terrainShader.shader, s_terrainGrain);
    }
    if (s_terrainShader.shader.id) EndShaderMode();

    // 3b. Laterite ceremonial roads via unified corridor shader.
    if (s_roadsModel.meshCount > 0) {
        const MapSurfaceRoadParams roadParams = MapProp_DefaultLateriteRoadParams();
        MapSurface_Begin(s_roadShader, &surfaceState, 0, false);
        MapSurface_SetRoadParams(s_roadShader, &roadParams);
        MapSurface_DrawModel(s_roadsModel, tint, s_roadShader.shader, (Texture2D){0});
        if (s_roadShader.shader.id) EndShaderMode();
    }

    // 4. Overlay aprons
    DbSyncKitContext(false);
    VillageScene_DrawOverlayAndDynamic(&s_scene, s_staticShader, s_batchShader, &surfaceState, 0, useBaked);
    if (s_roadDebris.ready) MapProp_DrawDebrisSystem(&s_roadDebris, eye);

    // 5. Dry golden savannah grass & sparse trees
    MapFoliageGrid_Draw(&s_foliageGrid, eye, s_time, (Vector2){0.74f, 0.42f}, 0.22f);
    if (s_forest.ready) MapProp_DrawTreeSystem(&s_forest, s_time, (Vector2){0.74f, 0.42f}, 0.22f);

    // 6. Sky dome last for Early-Z
    MapProp_DrawSkyDome(&s_sky);
}

void DrawTransparentDoBanMap(void)
{
    if (!s_ready) return;
    if (s_bathWater.ready) MapProp_DrawWaterOverlay(&s_bathWater,s_time);
    if (s_waterSurf.ready) MapProp_DrawWaterOverlay(&s_waterSurf, s_time);
}

void UnloadDoBanMap(void)
{
    if (s_ready) {
        EnvShadow_SetMapCasterCallback(NULL, NULL);
        MapLighting_RestoreDefaults();
        MapMist_Unload(&s_mist);
        VillageKit_SetStoneProfile(VK_STONE_LIMESTONE);
    }
    VillageScene_Unload(&s_scene);
    for (int i = 0; i < s_tileCount; ++i) {
        if (s_tiles[i].model.meshCount > 0) UnloadModel(s_tiles[i].model);
        s_tiles[i] = (DbTerrainTile){0};
    }
    s_tileCount = 0;
    if (s_hasDem) MapProp_UnloadRegionTerrain(&s_region);
    s_hasDem = false;
    if (s_roadsModel.meshCount > 0) UnloadModel(s_roadsModel);
    s_roadsModel = (Model){0};
    MapProp_UnloadDebrisSystem(&s_roadDebris);
    MapProp_UnloadWaterSurface(&s_waterSurf);
    MapProp_UnloadWaterSurface(&s_bathWater);
    MapProp_UnloadRockSystem(&s_bankRocks);
    MapProp_UnloadSkyDome(&s_sky);
    for (int i = 0; i < 2; ++i) MapProp_UnloadLandmarkTree(&s_landmarks[i]);
    if (s_terrainGrain.id != 0) UnloadTexture(s_terrainGrain);
    s_terrainGrain = (Texture2D){0};
    MapProp_UnloadTreeSystem(&s_forest);
    s_forest = (MapTreeSystem){0};
    MapFoliageGrid_Unload(&s_foliageGrid);
    for (int i = 0; i < s_zoneLoadedCount; ++i) MapZoneData_Free(&s_zones[i]);
    s_zoneLoadedCount = 0;
    s_solids.count = 0;
    s_ready = false;
    s_cameraValid = false;
}
