// maps/worlds/gia_dinh/gia_dinh.c
// Thành Gia Định (Thành Bát Quái 1790 / Bến Nghé / Thủy Xưởng Ba Son, TP.HCM) —
// Water-element (Hệ Thủy) map built on real Copernicus GLO-30 DEM (tile N10 E106,
// UTM Zone 48N, ±7.5 km) and reusable maps/toolkit/ primitives (map_port_kit,
// map_earthwork, map_village_kit, map_zone_data, map_foliage_grid, map_props_region).
// Real heritage layout & living Southern traditions (Đình làng hát bội, miếu Nghinh Ông)
// are honored respectfully (Ch. III Giang Hải Phù Sinh).

#include "maps/worlds/gia_dinh/gia_dinh.h"

#include "environment/env_shadow.h"
#include "environment/environment_system.h"
#include "maps/map_manager.h"
#include "maps/toolkit/map_champa_kit.h"
#include "maps/toolkit/map_earthwork.h"
#include "maps/toolkit/map_foliage_grid.h"
#include "maps/toolkit/map_imperial_kit.h"
#include "maps/toolkit/map_patch_vfs.h"
#include "maps/toolkit/map_port_kit.h"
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

#define GD_PLAIN_Y       2.80f
#define GD_WATER_Y       1.15f
#define GD_CORE_MIN_X  (-300.0f)
#define GD_CORE_MAX_X   (300.0f)
#define GD_CORE_MIN_Z  (-300.0f)
#define GD_CORE_MAX_Z   (300.0f)
#define GD_CORE_STEP     1.25f
#define GD_CORE_COLS     481
#define GD_CORE_ROWS     481
#define GD_TILE_CELLS    80
#define GD_REGION_CELLS  100
#define GD_MAX_TILES     96
#define GD_MAX_SOLIDS    192

// ============================================================================
// Hệ Thủy (Water) Biên Hòa Laterite & Dressed Granite Rampart Style (Thành Bát Quái)
// ============================================================================
static const MapEarthworkStyle kGiaDinhLateriteStyle = {
    .stoneCol    = {184, 190, 194, 255}, // dressed grey-white granite quoins & toe
    .ramCol      = {206, 158, 128, 255}, // porous rust-brown đá ong Biên Hòa laterite
    .sherdCol    = {174, 130, 106, 255}, // dark iron-oxide laterite course
    .crestCol    = {158, 152, 138, 255}, // damp coastal granite-gravel parapet walk
    .turfOuter   = { 76, 122,  92, 255}, // humid tropical delta grass shoulder
    .turfInner   = { 82, 128,  96, 255},
    .bastionCap  = {152, 156, 158, 255},
    .timberDark  = { 60,  46,  38, 255},
    .timberLight = {112,  86,  64, 255},
    .cheekEarth  = {148,  92,  70, 255},
    .bronzeTrim  = false,
    .lateriteParapet = true,
};

// ============================================================================
// Archaeological Octagonal Vauban Fortification (Thành Bát Quái 1790, CW winding)
// Edges 1,3,5,7 are cardinal walls holding masonry Vauban gatehouses (from JSON).
// Edges 0,2,4,6 are diagonal faces projecting lotus bastions (8-point star plan).
// ============================================================================
static const Vector2 kCitadelPts[] = {
    {-76.0f, -34.0f}, {-34.0f, -76.0f}, { 34.0f, -76.0f}, { 76.0f, -34.0f},
    { 76.0f,  34.0f}, { 34.0f,  76.0f}, {-34.0f,  76.0f}, {-76.0f,  34.0f},
};
static const MapEarthworkGate kCitadelGates[] = {
    {.edgeIndex = 5, .tCenter = 0.50f, .clearWidth = 9.2f,
     .hasMoatBridge = true, .hasTimberPortal = false, .bridgeWidth = 6.2f, .bridgeRise = 0.42f}, // Nam (Càn/Li axis)
    {.edgeIndex = 3, .tCenter = 0.50f, .clearWidth = 9.0f,
     .hasMoatBridge = true, .hasTimberPortal = false, .bridgeWidth = 5.6f, .bridgeRise = 0.40f}, // Đông (towards Ba Son)
    {.edgeIndex = 1, .tCenter = 0.50f, .clearWidth = 8.8f,
     .hasMoatBridge = true, .hasTimberPortal = false, .bridgeWidth = 5.2f, .bridgeRise = 0.38f}, // Bắc
    {.edgeIndex = 7, .tCenter = 0.50f, .clearWidth = 8.8f,
     .hasMoatBridge = true, .hasTimberPortal = false, .bridgeWidth = 5.2f, .bridgeRise = 0.38f}, // Tây
};
static const MapEarthworkBastion kCitadelBastions[] = {
    {.edgeIndex = 0, .tCenter = 0.50f, .width = 16.0f, .projection = 9.0f, .extraHeight = 0.45f}, // NW
    {.edgeIndex = 2, .tCenter = 0.50f, .width = 16.0f, .projection = 9.0f, .extraHeight = 0.45f}, // NE
    {.edgeIndex = 4, .tCenter = 0.50f, .width = 16.0f, .projection = 9.0f, .extraHeight = 0.45f}, // SE
    {.edgeIndex = 6, .tCenter = 0.50f, .width = 16.0f, .projection = 9.0f, .extraHeight = 0.45f}, // SW
};
static const MapEarthworkRing kCitadelRing = {
    .points = kCitadelPts, .pointCount = 8, .closed = true, .outwardSign = 1.0f,
    .height = 5.4f, .crestWidth = 5.4f, .outerSlopeWidth = 2.8f, .innerSlopeWidth = 6.2f,
    .footStoneHeight = 1.85f, .moatOffset = 1.6f, .moatWidth = 18.0f, .moatDepth = 3.2f,
    .undulationAmp = 0.08f,
    .gates = kCitadelGates, .gateCount = 4,
    .bastions = kCitadelBastions, .bastionCount = 4,
    .seed = 790u,
    .style = &kGiaDinhLateriteStyle,
};

// Granite & compacted gravel delta port road network
static const MapSurfacePathSegment kRoads[] = {
    // Inner axial courtyard cross
    {{0.0f,  19.0f}, {0.0f,  72.0f}, 3.0f},
    {{0.0f, -19.0f}, {0.0f, -72.0f}, 2.6f},
    {{19.0f,  0.0f}, {72.0f,  0.0f}, 2.8f},
    {{-19.0f, 0.0f}, {-72.0f, 0.0f}, 2.6f},
    // South approach -> Chợ Bến Nghé -> riverfront bridge across Rạch Bến Nghé
    {{0.0f, 102.0f}, {0.0f, 156.0f}, 3.2f},
    {{0.0f, 198.0f}, {0.0f, 256.0f}, 2.8f},
    {{0.0f, 138.0f}, {38.0f, 138.0f}, 2.6f},
    {{38.0f, 138.0f}, {136.0f, 138.0f}, 2.4f},
    {{136.0f, 138.0f}, {146.0f, 88.0f}, 2.4f},
    // East gate -> Đình làng hát bội & Ba Son shipyard
    {{102.0f, 0.0f}, {146.0f, 0.0f}, 2.8f},
    {{146.0f, 0.0f}, {146.0f, 40.0f}, 2.5f},
    {{146.0f, 0.0f}, {146.0f, -38.0f}, 2.5f},
    // North & West arterial roads
    {{0.0f, -102.0f}, {0.0f, -154.0f}, 2.6f},
    {{-102.0f, 0.0f}, {-220.0f, 0.0f}, 2.6f},
};

static const Vector3 kBenNgheBridgeStart = {0.0f, GD_PLAIN_Y, 156.0f};
static const Vector3 kBenNgheBridgeEnd   = {0.0f, GD_PLAIN_Y, 198.0f};

// ============================================================================
// Lighting Phases (default: crisp tropical monsoon coastal daylight — Hệ Thủy)
// ============================================================================
// The lower end stops beside each boat. Keep the central pier on its zone anchor.
static const MapBridge kLandings[] = {
    {{38,2.92f,154}, {38,1.97f,171}, 3.80f, 0.08f, false},
    {{22,2.92f,155}, {22,1.97f,166}, 2.65f, 0.04f, false},
    {{53,2.92f,155}, {53,1.97f,165}, 2.65f, 0.04f, false},
};
#define GD_LANDING_COUNT (int)(sizeof(kLandings)/sizeof(kLandings[0]))

static const MapLightingPhase kGiaDinhLighting[3] = {
    // 0: Bright humid cerulean-teal Saigon river daylight
    {
        .sky = {179, 208, 216, 255}, .propTint = {252, 250, 244, 255},
        .ambient = {133, 158, 174, 255}, .sun = {255, 224, 182, 255},
        .sunDirection = {-0.62f, -0.49f, -0.61f}, .direct = 1.58f,
        .fogNear = 24.0f, .fogFar = 1400.0f, .fogDensity = 0.00235f, .fogCoverage = 0.94f,
        .post = {.enabled = true, .exposure = 1.00f, .contrast = 1.04f, .saturation = 1.07f,
                 .bloomIntensity = 0.14f, .bloomThreshold = 1.28f, .bloomKnee = 0.36f, .bloomScatter = 0.48f,
                 .hueRestore = 0.24f, .highlightProtection = 0.82f, .gtaoStrength = 0.72f,
                 .gtaoRadius = 2.6f, .gamutCompression = 0.90f,
                 .shadowTint = {0.86f, 0.94f, 1.04f}, .highlightTint = {1.04f, 1.02f, 0.96f}, .gtaoTint = {0.10f, 0.07f, 0.045f}},
        .night = 0.0f, .moonOcclusion = 0.0f, .godRay = 0.58f, .cloud = 0.35f, .mist = 0.46f,
    },
    // 1: Monsoon silver-teal overcast dusk
    {
        .sky = {112, 142, 166, 255}, .propTint = {224, 232, 238, 255},
        .ambient = {116, 134, 148, 255}, .sun = {236, 224, 206, 255},
        .sunDirection = {-0.72f, -0.34f, -0.60f}, .direct = 0.92f,
        .fogNear = 140.0f, .fogFar = 2200.0f, .fogDensity = 0.0016f, .fogCoverage = 0.44f,
        .post = {.enabled = true, .exposure = 1.04f, .contrast = 1.06f, .saturation = 0.98f,
                 .bloomIntensity = 0.18f, .bloomThreshold = 1.18f, .bloomKnee = 0.38f, .bloomScatter = 0.54f,
                 .hueRestore = 0.18f, .highlightProtection = 0.52f, .gtaoStrength = 0.52f,
                 .gtaoRadius = 2.6f, .gamutCompression = 0.90f,
                 .shadowTint = {0.84f, 0.92f, 1.06f}, .highlightTint = {1.02f, 1.00f, 0.96f}, .gtaoTint = {0.58f, 0.64f, 0.70f}},
        .night = 0.32f, .moonOcclusion = 0.3f, .godRay = 0.44f, .cloud = 0.62f, .mist = 0.70f,
    },
    // 2: Lantern-lit riverfront night (Bến Nghé & hát bội lanterns reflected on Sông Sài Gòn)
    {
        .sky = {28, 44, 68, 255}, .propTint = {138, 156, 182, 255},
        .ambient = {56, 78, 108, 255}, .sun = {196, 214, 236, 255},
        .sunDirection = {-0.44f, -0.70f, -0.56f}, .direct = 0.56f,
        .fogNear = 110.0f, .fogFar = 1900.0f, .fogDensity = 0.0019f, .fogCoverage = 0.42f,
        .post = {.enabled = true, .exposure = 1.10f, .contrast = 1.08f, .saturation = 1.00f,
                 .bloomIntensity = 0.26f, .bloomThreshold = 1.06f, .bloomKnee = 0.40f, .bloomScatter = 0.60f,
                 .hueRestore = 0.18f, .highlightProtection = 0.52f, .gtaoStrength = 0.46f,
                 .gtaoRadius = 2.6f, .gamutCompression = 0.90f,
                 .shadowTint = {0.84f, 0.92f, 1.10f}, .highlightTint = {1.04f, 0.98f, 0.90f}, .gtaoTint = {0.54f, 0.62f, 0.70f}},
        .night = 1.0f, .moonOcclusion = 0.0f, .godRay = 0.20f, .cloud = 0.30f, .mist = 0.76f,
    },
};

// ============================================================================
// Runtime State
// ============================================================================
typedef struct {
    Model       model;
    BoundingBox bounds;
} GdTerrainTile;

static MapRegionTerrain      s_region;
static bool                  s_hasDem;
static MapPatchVFS           s_vfs;
static MapWorldManifest      s_manifest;
static MapZoneData           s_zones[4]; // 0:bat_quai, 1:ben_nghe, 2:ba_son, 3:dinh_lang
static int                   s_zoneLoadedCount;

static GdTerrainTile         s_tiles[GD_MAX_TILES];
static int                   s_tileCount;
static Model                 s_roadsModel;
static MapWaterSurface       s_waterSurf;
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
static MapSolidCollider      s_solidItems[GD_MAX_SOLIDS];
static MapSolidColliderSet   s_solids = {s_solidItems, 0, GD_MAX_SOLIDS};
static Vector3               s_focus;
static Camera3D              s_camera;
static bool                  s_cameraValid;
static bool                  s_ready;
static float                 s_time;

// ============================================================================
// Spatial Math, River Hydrology & Real-DEM Blending
// ============================================================================
static float GdSmooth(float e0, float e1, float v)
{
    const float span = e1 - e0;
    if (fabsf(span) < 1e-6f) return (v >= e1) ? 1.0f : 0.0f;
    const float t = Clamp((v - e0) / span, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float GdHash01(uint32_t s)
{
    s ^= s >> 16; s *= 0x7feb352du; s ^= s >> 15; s *= 0x846ca68bu; s ^= s >> 16;
    return (float)(s & 0x00FFFFFFu) / 16777215.0f;
}

static float GdPointSegDist(Vector2 p, Vector2 a, Vector2 b)
{
    const float dx = b.x - a.x, dz = b.y - a.y;
    const float l2 = dx * dx + dz * dz;
    const float t = (l2 > 1e-6f) ? Clamp(((p.x - a.x) * dx + (p.y - a.y) * dz) / l2, 0.0f, 1.0f) : 0.0f;
    return hypotf(p.x - (a.x + dx * t), p.y - (a.y + dz * t));
}

// Sông Sài Gòn (east N-S wide tidal river; west bank lines up with Ba Son & Đình Làng ~169-174 m)
static float GdSaigonCenterX(float z)
{
    return 206.0f + 8.0f * sinf(z * 0.0085f + 0.3f);
}

static float GdSaigonMask(float x, float z)
{
    const float d = fabsf(x - GdSaigonCenterX(z));
    return 1.0f - GdSmooth(30.0f, 39.0f, d);
}

// Rạch Thị Nghè (north E-W creek feeding Sông Sài Gòn)
static float GdThiNgheCenterZ(float x)
{
    return -178.0f + 5.0f * cosf(x * 0.012f);
}

static float GdThiNgheMask(float x, float z)
{
    if (x > GdSaigonCenterX(z) + 12.0f) return 0.0f;
    const float d = fabsf(z - GdThiNgheCenterZ(x));
    return 1.0f - GdSmooth(15.5f, 21.5f, d);
}

// Rạch Bến Nghé (south E-W trading canal beside Chợ Bến Nghé feeding Sông Sài Gòn)
static float GdBenNgheCenterZ(float x)
{
    return 176.0f + 3.0f * sinf(x * 0.014f);
}

static float GdBenNgheMask(float x, float z)
{
    if (x > GdSaigonCenterX(z) + 12.0f) return 0.0f;
    const float d = fabsf(z - GdBenNgheCenterZ(x));
    return 1.0f - GdSmooth(15.0f, 20.5f, d);
}

static float GdAnyRiverMask(float x, float z)
{
    return fmaxf(GdSaigonMask(x, z), fmaxf(GdThiNgheMask(x, z), GdBenNgheMask(x, z)));
}

static float GdDemHeight(float x, float z)
{
    return s_hasDem ? MapProp_SampleRegionHeight(&s_region, x, z) : 0.0f;
}

static float GdTerrainBedY(float x, float z)
{
    const float demY = GdDemHeight(x, z);
    const float boxDist = fmaxf(fabsf(x), fabsf(z));
    if (boxDist >= 560.0f) return demY;

    const float blendToDem = GdSmooth(240.0f, 300.0f, boxDist);
    float coreY = GD_PLAIN_Y;

    if (boxDist < 300.0f) {
        for (int i = 0; i < s_zoneLoadedCount; ++i)
            coreY = MapZoneData_ApplyHeightStamps(&s_zones[i], x, z, coreY);
    }

    float yBase = Lerp(coreY, demY, blendToDem);
    const float riverFade = 1.0f - GdSmooth(460.0f, 560.0f, boxDist);
    if (riverFade > 0.0f) {
        const float sg = GdSaigonMask(x, z) * riverFade;
        if (sg > 0.0f) yBase = Lerp(yBase, -2.4f, sg);
        const float tn = GdThiNgheMask(x, z) * riverFade;
        if (tn > 0.0f) yBase = Lerp(yBase, -1.6f, tn);
        const float bn = GdBenNgheMask(x, z) * riverFade;
        if (bn > 0.0f) yBase = Lerp(yBase, -1.6f, bn);
    }

    if (boxDist < 300.0f) {
        yBase = MapEarthwork_ShapeTerrain(&kCitadelRing, x, z, yBase);
    }
    return yBase;
}

static float GdTerrainBedCb(float x, float z, void *ctx)
{
    (void)ctx;
    return GdTerrainBedY(x, z);
}

// Strict engineered-water mask for DepthWaterGrid so low real-DEM outer corners never flood accidentally.
static float GdWaterBedCb(float x, float z, void *ctx)
{
    (void)ctx;
    float sy, depth;
    if (MapEarthwork_SampleMoat(&kCitadelRing, x, z, GD_PLAIN_Y, GD_WATER_Y, &sy, &depth))
        return sy - depth;
    if (GdAnyRiverMask(x, z) > 0.05f) {
        const float y = GdTerrainBedY(x, z);
        if (y < GD_WATER_Y) return y;
    }
    return GD_WATER_Y + 5.0f;
}

static float GdRoadClearance(float x, float z)
{
    const Vector2 p = {x, z};
    float best = 1.0e9f;
    for (size_t i = 0; i < sizeof(kRoads) / sizeof(kRoads[0]); ++i)
        best = fminf(best, GdPointSegDist(p, kRoads[i].a, kRoads[i].b) - kRoads[i].halfWidth);
    return best;
}

static float GdWalkHeight(float x, float z)
{
    const MapBridge bnBr = MapBridge_Foot(kBenNgheBridgeStart, kBenNgheBridgeEnd, 5.4f, 0.72f);
    Vector3 bp;
    if (MapBridge_Sample(&bnBr, x, z, &bp, NULL)) return bp.y;
    for (int i = 0; i < GD_LANDING_COUNT; ++i)
        if (MapBridge_Sample(&kLandings[i], x, z, &bp, NULL)) return bp.y;

    for (int g = 0; g < kCitadelRing.gateCount; ++g) {
        MapBridge br;
        if (MapEarthwork_GetGateBridge(&kCitadelRing, g, GD_PLAIN_Y, &br) &&
            MapBridge_Sample(&br, x, z, &bp, NULL)) {
            return bp.y;
        }
    }
    float ry;
    if (MapEarthwork_SampleWalkHeight(&kCitadelRing, x, z, GD_PLAIN_Y, &ry)) return ry;
    return GdTerrainBedY(x, z);
}

static float GdWalkHeightCb(float x, float z, void *ctx)
{
    (void)ctx;
    return GdWalkHeight(x, z);
}

static bool GdIsFoliageExcluded(float x, float z, void *ctx)
{
    (void)ctx;
    if (GdTerrainBedY(x, z) < GD_WATER_Y + 0.35f) return true;
    const float verge = 0.34f + 0.34f*sinf(x*1.1f + z*0.73f) + 0.23f*cosf(z*1.39f - x*0.28f);
    if (GdRoadClearance(x, z) < verge) return true;
    for (int i = 0; i < GD_LANDING_COUNT; ++i)
        if (MapBridge_Sample(&kLandings[i], x, z, NULL, NULL)) return true;
    // Paving and prop footprints come from the same data as the baked scene.
    if (MapEarthwork_IsFoliageExcluded(&kCitadelRing, x, z, -0.65f)) return true;
    for (int i = 0; i < s_zoneLoadedCount; ++i)
        if (MapZoneData_IsFoliageExcluded(&s_zones[i], x, z)) return true;
    return false;
}

static bool GdSampleGrassSurface(float x, float z, Vector3 *pos, Vector3 *normal, void *ctx)
{
    (void)ctx;
    const float y = GdTerrainBedY(x, z);
    const float dx = GdTerrainBedY(x + 0.9f, z) - GdTerrainBedY(x - 0.9f, z);
    const float dz = GdTerrainBedY(x, z + 0.9f) - GdTerrainBedY(x, z - 0.9f);
    if (pos) *pos = (Vector3){x, y, z};
    if (normal) *normal = Vector3Normalize((Vector3){-dx, 1.8f, -dz});
    return true;
}

static float GdGrassDensity(float x, float z, float y, Vector3 normal, void *ctx)
{
    (void)y; (void)ctx;
    if (normal.y < 0.72f) return 0.0f;
    if (GdIsFoliageExcluded(x, z, NULL)) return 0.0f;
    return 0.76f + 0.14f * sinf(x * 0.23f + z * 0.11f) + 0.10f * cosf(x * 0.53f - z * 0.46f);
}

// ============================================================================
// Public Queries (matched to scripts/generate_map_registry.py)
// ============================================================================
float GetGroundHeightGiaDinhMap(float x, float z)
{
    return GdWalkHeight(x, z);
}

bool SampleGroundSurfaceGiaDinhMap(float x, float z, Vector3 *outPos, Vector3 *outNormal)
{
    const float y = GdWalkHeight(x, z);
    const float dx = GdWalkHeight(x + 0.6f, z) - GdWalkHeight(x - 0.6f, z);
    const float dz = GdWalkHeight(x, z + 0.6f) - GdWalkHeight(x, z - 0.6f);
    if (outPos) *outPos = (Vector3){x, y, z};
    if (outNormal) *outNormal = Vector3Normalize((Vector3){-dx, 1.2f, -dz});
    return true;
}

bool GetWaterInfoGiaDinhMap(float x, float z, float *outSurfaceY, float *outDepth)
{
    for (int i = 0; i < GD_LANDING_COUNT; ++i)
        if (MapBridge_Sample(&kLandings[i], x, z, NULL, NULL)) return false;
    const MapBridge crossing = MapBridge_Foot(kBenNgheBridgeStart, kBenNgheBridgeEnd, 5.4f, 0.72f);
    if (MapBridge_Sample(&crossing, x, z, NULL, NULL)) return false;
    for (int g = 0; g < kCitadelRing.gateCount; ++g) {
        MapBridge br;
        if (MapEarthwork_GetGateBridge(&kCitadelRing, g, GD_PLAIN_Y, &br) &&
            MapBridge_Sample(&br, x, z, NULL, NULL)) return false;
    }
    float sy, depth;
    if (MapEarthwork_SampleMoat(&kCitadelRing, x, z, GD_PLAIN_Y, GD_WATER_Y, &sy, &depth)) {
        if (outSurfaceY) *outSurfaceY = sy;
        if (outDepth) *outDepth = depth;
        return true;
    }
    const float bedY = GdTerrainBedY(x, z);
    if (GdAnyRiverMask(x, z) > 0.05f && bedY < GD_WATER_Y - 0.05f) {
        if (outSurfaceY) *outSurfaceY = GD_WATER_Y;
        if (outDepth) *outDepth = GD_WATER_Y - bedY;
        return true;
    }
    return false;
}

void SetWaterInteractorGiaDinhMap(Vector3 pos, Vector3 vel, float radius)
{
    if (!s_waterSurf.ready) return;
    float surfY = 0.0f, depth = 0.0f;
    float sub = (GetWaterInfoGiaDinhMap(pos.x, pos.z, &surfY, &depth) && depth > 0.01f)
                    ? Clamp((surfY + 0.25f - pos.y) / 0.60f, 0.0f, 1.0f)
                    : 0.0f;
    MapProp_SetWaterInteractor(&s_waterSurf, pos, vel, radius, sub);
}

void AddWaterRippleGiaDinhMap(Vector3 pos, float radius, float strength)
{
    if (s_waterSurf.ready) MapProp_AddWaterRipple(&s_waterSurf, pos, radius, strength);
}

bool GiaDinh_FindAnchorById(const char *anchorId, Vector3 *outPos)
{
    if (!anchorId || !anchorId[0]) return false;
    for (int i = 0; i < s_zoneLoadedCount; ++i) {
        Vector2 xz;
        if (MapZoneData_FindAnchor(&s_zones[i], anchorId, &xz)) {
            if (outPos) *outPos = (Vector3){xz.x, GdWalkHeight(xz.x, xz.y), xz.y};
            return true;
        }
    }
    return false;
}

void GiaDinh_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    if (!pos) return;
    MapProp_ResolveSolidCollisions(&s_solids, pos, agentRadius, stepHeight, inOutGroundY,
                                   GdWalkHeightCb, NULL);
}

// ============================================================================
// Terrain Mesh Tiling & Real-DEM Surrounding Tiles (alluvial delta & wet clay)
// ============================================================================
static Color GdTerrainVertexColor(float x, float y, float z, Vector3 normal)
{
    const float grain = Clamp(0.5f + 0.22f * sinf(x * 0.05f + z * 0.035f) +
                              0.16f * cosf(z * 0.07f - x * 0.04f), 0.0f, 1.0f);
    // Humid Southern delta turf, damp alluvial silt along rivers, pale granite gravel roads
    const Color deltaGrass = ColorLerp((Color){ 86, 112,  55, 255}, (Color){134, 147,  77, 255}, grain);
    const Color riverSilt  = ColorLerp((Color){106,  96,  78, 255}, (Color){128, 114,  92, 255}, grain);
    const Color citySubstr = ColorLerp((Color){122, 124, 118, 255}, (Color){142, 138, 128, 255}, grain);
    const float slope = 1.0f - normal.y;
    Color col = ColorLerp(deltaGrass, riverSilt, GdSmooth(0.10f, 0.34f, slope) * 0.85f);
    if (y > 8.0f) col = ColorLerp(col, citySubstr, GdSmooth(8.0f, 22.0f, y) * 0.65f);
    if (y < GD_WATER_Y + 0.70f && hypotf(x, z) < 340.0f) {
        col = ColorLerp((Color){ 78,  82,  76, 255}, col, GdSmooth(GD_WATER_Y - 0.1f, GD_WATER_Y + 0.70f, y));
    }
    const float road = 1.0f - GdSmooth(-0.4f, 1.2f, GdRoadClearance(x, z));
    col = ColorLerp(col, (Color){164, 158, 146, 255}, road * 0.78f);
    return col;
}

static Model GdBuildMeshFromAxes(const float *xs, int cols, const float *zs, int rows)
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
    for (int r = 0; r < rows; ++r) {
        const float z = zs[r];
        for (int c = 0; c < cols; ++c) {
            const float x = xs[c];
            const float y = GdTerrainBedY(x, z);
            const float stepSample = (fabsf(x) > 300.0f || fabsf(z) > 300.0f) ? 15.0f : 0.9f;
            const float dx = GdTerrainBedY(x + stepSample, z) - GdTerrainBedY(x - stepSample, z);
            const float dz = GdTerrainBedY(x, z + stepSample) - GdTerrainBedY(x, z - stepSample);
            const Vector3 n = Vector3Normalize((Vector3){-dx, 2.0f * stepSample, -dz});
            const Color col = GdTerrainVertexColor(x, y, z, n);
            const int i = r * cols + c;
            mesh.vertices[i * 3] = x;
            mesh.vertices[i * 3 + 1] = y;
            mesh.vertices[i * 3 + 2] = z;
            const float regional = GdSmooth(240.0f, 300.0f, fmaxf(fabsf(x), fabsf(z)));
            mesh.texcoords[i * 2] = (1.0f - GdSmooth(GD_WATER_Y + 0.2f, GD_PLAIN_Y, y))
                                     * (1.0f - regional);
            mesh.texcoords[i * 2 + 1] = regional;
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

static Model GdCreateRegionMeshCb(const float *xs, int cols, const float *zs, int rows, void *ctx)
{
    (void)ctx;
    return GdBuildMeshFromAxes(xs, cols, zs, rows);
}

static void GdBuildCoreTerrain(void)
{
    s_tileCount = 0;
    float xs[GD_TILE_CELLS + 1], zs[GD_TILE_CELLS + 1];
    for (int r = 0; r < GD_CORE_ROWS - 1 && s_tileCount < GD_MAX_TILES; r += GD_TILE_CELLS) {
        const int r1 = (r + GD_TILE_CELLS < GD_CORE_ROWS - 1) ? (r + GD_TILE_CELLS) : (GD_CORE_ROWS - 1);
        const int nRows = (r1 - r) + 1;
        for (int i = 0; i < nRows; ++i) zs[i] = GD_CORE_MIN_Z + (float)(r + i) * GD_CORE_STEP;
        for (int c = 0; c < GD_CORE_COLS - 1 && s_tileCount < GD_MAX_TILES; c += GD_TILE_CELLS) {
            const int c1 = (c + GD_TILE_CELLS < GD_CORE_COLS - 1) ? (c + GD_TILE_CELLS) : (GD_CORE_COLS - 1);
            const int nCols = (c1 - c) + 1;
            for (int i = 0; i < nCols; ++i) xs[i] = GD_CORE_MIN_X + (float)(c + i) * GD_CORE_STEP;
            Model m = GdBuildMeshFromAxes(xs, nCols, zs, nRows);
            if (m.meshCount > 0) {
                s_tiles[s_tileCount++] = (GdTerrainTile){
                    .model = m,
                    .bounds = GetMeshBoundingBox(m.meshes[0]),
                };
            }
        }
    }
}

// ============================================================================
// VillageScene Architectural Builders (Port Kit + Earthwork Toolkit)
// ============================================================================
static void GdDrawBatQuaiGroup(void *user)
{
    (void)user;
    const Color tint = s_lighting.current.propTint;
    MapEarthwork_DrawRampart(&kCitadelRing, GD_PLAIN_Y, NULL, NULL, tint);
    MapEarthwork_DrawGates(&kCitadelRing, GD_PLAIN_Y, NULL, NULL, tint);
    if (s_zoneLoadedCount > 0) MapZoneData_DrawProps(&s_zones[0], GdWalkHeightCb, NULL);
}

static void GdDrawBenNgheGroup(void *user)
{
    (void)user;
    const MapBridge br = MapBridge_Foot(kBenNgheBridgeStart, kBenNgheBridgeEnd, 5.4f, 0.72f);
    VillageKit_DrawTimberDeck(&br, true, true, -2.0f);
    for (int i = 0; i < GD_LANDING_COUNT; ++i)
        VillageKit_DrawTimberDeck(&kLandings[i], false, true, -2.0f);
    if (s_zoneLoadedCount > 1) MapZoneData_DrawProps(&s_zones[1], GdWalkHeightCb, NULL);
}

static void GdDrawBaSonGroup(void *user)
{
    (void)user;
    if (s_zoneLoadedCount > 2) MapZoneData_DrawProps(&s_zones[2], GdWalkHeightCb, NULL);
}

static void GdDrawDinhLangGroup(void *user)
{
    (void)user;
    if (s_zoneLoadedCount > 3) MapZoneData_DrawProps(&s_zones[3], GdWalkHeightCb, NULL);
}

static const VillageSceneGroup kSceneGroups[4] = {
    {{{-118.0f, -2.0f, -118.0f}, {118.0f, 18.0f, 118.0f}}, GdDrawBatQuaiGroup, NULL, NULL, {0.0f, 5.0f, 76.0f, 0}},
    {{{-12.0f, -3.0f, 114.0f}, {84.0f, 18.0f, 204.0f}}, GdDrawBenNgheGroup, NULL, NULL, {36.0f, 4.5f, 148.0f, 0}},
    {{{122.0f, -3.0f, -92.0f}, {210.0f, 18.0f, -22.0f}}, GdDrawBaSonGroup, NULL, NULL, {160.0f, 4.5f, -56.0f, 0}},
    {{{118.0f, -3.0f, 26.0f}, {210.0f, 18.0f, 102.0f}}, GdDrawDinhLangGroup, NULL, NULL, {154.0f, 4.5f, 64.0f, 0}},
};

static void GdSyncKitContext(bool shadowPass)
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
    PortKit_SetContext(&ctx);
}

static void GdBeforeBakeCb(bool shadowPass, void *ctx)
{
    (void)ctx;
    GdSyncKitContext(shadowPass);
}

// ============================================================================
// Flora & Rocks (humid Southern tropical banyans, delta groves & bank boulders)
// ============================================================================
static void GdCreateFlora(void)
{
    s_landmarks[0] = MapProp_BakeLandmarkTreeLods((Vector3){-34.0f, GdWalkHeight(-34.0f, 118.0f), 118.0f}, (MapLandmarkTreeConfig){
        .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.10f, .seed = 8101u,
        .barkStyle = MAP_BARK_FURROWED, .sampleGroundY = GdWalkHeightCb,
    });
    s_landmarks[1] = MapProp_BakeLandmarkTreeLods((Vector3){134.0f, GdWalkHeight(134.0f, 62.0f), 62.0f}, (MapLandmarkTreeConfig){
        .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.15f, .seed = 8107u,
        .barkStyle = MAP_BARK_FURROWED, .sampleGroundY = GdWalkHeightCb,
    });

    s_bankRocks = MapProp_CreateRockSystem("assets/textures/rock_diffuse.png",
                                           "assets/textures/rock_normal.png",
                                           "assets/textures/rock_roughness.png", 120);
    for (int i = 0; i < 40; ++i) {
        const float z = Lerp(-220.0f, 220.0f, (float)i / 39.0f);
        if (z > -82.0f && z < -28.0f) continue; // keep Ba Son slipways clear
        if (z > 36.0f && z < 96.0f) continue;   // keep Đình Làng shore clear
        const float rx = GdSaigonCenterX(z) - 34.0f - 2.0f * GdHash01(8200u + (uint32_t)i);
        const float r = 0.60f + 0.90f * GdHash01(8300u + (uint32_t)i * 17u);
        MapProp_AddGroundedRock(&s_bankRocks, (Vector3){rx, 0.0f, z}, r, r * 0.50f,
                                360.0f * GdHash01(8400u + (uint32_t)i), MAP_ROCK_GRANITE,
                                GdTerrainBedCb, NULL);
    }

    enum { TREE_CAP = 1120 };
    MapTreePlacement *trees = MemAlloc(TREE_CAP * sizeof(*trees));
    int count = 0;
    if (trees) {
        for (int i = 0; i < 5600 && count < TREE_CAP; ++i) {
            const uint32_t s = 9100u + (uint32_t)i * 79u;
            const float x = Lerp(-290.0f, 290.0f, GdHash01(s));
            const float z = Lerp(-290.0f, 290.0f, GdHash01(s + 13u));
            if (GdIsFoliageExcluded(x, z, NULL)) continue;
            if (GdRoadClearance(x, z) < 4.5f) continue;
            if ((fabsf(x) < 25 && fabsf(z) < 25) ||
                (x > 10 && x < 70 && z > 120 && z < 162) ||
                (x > 126 && x < 176 && z > -86 && z < -25) ||
                (x > 124 && x < 174 && z > 30 && z < 98)) continue;
            if (fabsf(x) < 18.0f && z > 84.0f && z < 146.0f) continue; // clear South Gate view corridor
            const float y = GdWalkHeight(x, z);
            if (y < GD_WATER_Y + 0.55f) continue;
            const float sc = 0.90f + 1.03f * GdHash01(s + 29u);
            const unsigned int kindRoll = s % 9u;
            trees[count++] = (MapTreePlacement){
                .position = {x, y - 0.12f, z},
                .scaleXZ = sc,
                .scaleY = sc * (0.94f + 0.24f * GdHash01(s + 37u)),
                .rotationDeg = 360.0f * GdHash01(s + 41u),
                .phase = GdHash01(s + 47u),
                .canopyTint = ColorLerp((Color){ 78, 128,  92, 255}, (Color){108, 152, 102, 255}, GdHash01(s + 53u)),
                .archetype = kindRoll == 0 ? MAP_TREE_BANYAN :
                             kindRoll < 3 ? MAP_TREE_BAMBOO :
                             kindRoll < 7 ? MAP_TREE_VALLEY_BROADLEAF : MAP_TREE_GUAVA,
            };
        }
        s_forest = MapProp_CreateTreeSystem(trees, count, NULL, (Vector3){0}, 690.0f);
        MemFree(trees);
    }

    MapFoliageGrid_Init(&s_foliageGrid, &(MapFoliageGridConfig){
        .cellSize = 20.0f,
        .halfExtentCells = 4,
        .spacing = 0.39f,
        .maxTuftsPerCell = 2800,
        .buildBudgetMs = 0.0f,
        .minSlopeY = 0.72f,
        .minHeight = 0.22f,
        .maxHeight = 0.52f,
        .minRadius = 0.20f,
        .maxRadius = 0.36f,
        .worldSeed = 8821u,
        .style = {
            .rootColor = { 42,  68,  46, 255},
            .tipColor = { 148, 162,  78, 255},
            .bladesPerClump = 10,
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
            .botanicalVariation = 0.44f,
            .minBladeHeight = 0.22f,
            .maxBladeHeight = 0.56f,
            .minBladeWidth = 0.0125f,
            .maxBladeWidth = 0.0195f,
            .clumpHeightVariation = 0.94f,
        },
        .sampleSurface = GdSampleGrassSurface,
        .isExcluded = GdIsFoliageExcluded,
        .sampleDensity = GdGrassDensity,
        .ctx = NULL,
    });
}

// ============================================================================
// Shadow Callback & PrepareFrame
// ============================================================================
static void GdDrawCasters(Shader depth, bool staticPass)
{
    if (!s_ready || depth.id == 0) return;
    GdSyncKitContext(true);
    const Matrix lightVP = EnvShadow_GetActiveLightVP();
    VillageScene_DrawShadowCasters(&s_scene, depth, staticPass, lightVP, s_staticShader.shader.id != 0);
    for (int i = 0; i < 2; ++i) {
        if (MapProp_IsBoxInLight(s_landmarks[i].bounds, lightVP))
            MapProp_DrawLandmarkTree(&s_landmarks[i], WHITE, (Shader){0}, depth, staticPass);
    }
    if (!staticPass)
        MapFoliageGrid_DrawShadowCasters(&s_foliageGrid, s_camera.target, 48.0f, s_time,
                                         (Vector2){0.62f, 0.50f}, 0.24f);
    if (s_forest.ready)
        MapProp_DrawTreeSystemShadowCasters(&s_forest, depth, s_time, (Vector2){0.62f, 0.50f}, 0.24f);
}

static void GdShadowCasterCb(Shader depth, void *user)
{
    (void)user;
    GdDrawCasters(depth, false);
}

void GiaDinh_PrepareFrame(Camera3D camera)
{
    s_camera = camera;
    s_cameraValid = true;
    for (int i = 0; i < 2; ++i) MapProp_PrepareLandmarkTree(&s_landmarks[i], camera);
    EnvShadow_SetFocus(camera.target, 48.0f);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, GdBeforeBakeCb, NULL);
    if (s_ready && EnvShadow_NeedsStaticCapture()) {
        EnvShadow_BeginStaticCapture(camera.target, 180.0f);
        if (EnvShadow_IsCapturing()) {
            GdDrawCasters(EnvShadow_GetDepthShader(), true);
            EnvShadow_EndStaticCapture();
        }
    }
    MapFoliageGrid_Update(&s_foliageGrid, camera.target, 6);
    if (s_forest.ready) MapProp_PrepareTreeSystem(&s_forest, camera);
}

// ============================================================================
// Lifecycle (Init / Update / Draw / DrawTransparent / Unload)
// ============================================================================
static bool GdRoadDebrisSurface(float x, float z, Vector3 *point, Vector3 *normal)
{
    if (!SampleGroundSurfaceGiaDinhMap(x, z, point, normal) || point->y <= GD_WATER_Y + 0.05f)
        return false;
    if (GdRoadClearance(x, z) < 0.05f) point->y += 0.032f;
    return true;
}

static void GdLoadZoneData(void)
{
    s_zoneLoadedCount = 0;
    MapPatchVFS_Init(&s_vfs, "assets/worlds/gia_dinh", "patches/gia_dinh", "WUXING_GIA_DINH_PATCH_DIR");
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

void InitGiaDinhMap(void)
{
    UnloadGiaDinhMap();
    VillageKit_Init();
    VillageKit_SetStoneProfile(VK_STONE_GRANITE);
    GdLoadZoneData();

    const char *elevPath = (s_manifest.elevationAsset[0])
        ? s_manifest.elevationAsset
        : "assets/maps/gia_dinh/elevation.bin";
    s_hasDem = MapProp_LoadRegionElevation(&s_region, elevPath,
        GD_CORE_STEP, GD_CORE_MIN_X, GD_CORE_MIN_Z, GD_CORE_MAX_X, GD_CORE_MAX_Z);

    s_terrainShader = MapSurface_LoadShader("#define MAP_SURFACE_TERRAIN 1\n", false);
    s_staticShader  = MapSurface_LoadShader("#define MAP_SURFACE_VILLAGE 1\n", false);
    s_batchShader   = MapSurface_LoadShader("#define MAP_SURFACE_BATCH 1\n", true);
    s_treeShader    = MapSurface_LoadShader("#define MAP_SURFACE_TREE 1\n", false);
    s_roadShader    = MapSurface_LoadShader("#define MAP_SURFACE_APPROACH 1\n#define MAP_CART_ROAD 1\n", false);

    GdBuildCoreTerrain();
    if (s_hasDem) {
        MapProp_BuildRegionTiles(&s_region, GD_CORE_MIN_X, GD_CORE_MIN_Z, GD_CORE_STEP,
                                 GD_CORE_COLS, GD_CORE_ROWS, GD_REGION_CELLS,
                                 GdCreateRegionMeshCb, NULL);
    }
    s_ready = (s_tileCount > 0);
    s_time = 0.0f;
    s_cameraValid = false;

    // Spawn on South Gate axial bridge approach facing Thành Bát Quái Vauban gatehouse
    s_focus = (Vector3){0.0f, GdWalkHeight(0.0f, 118.0f), 118.0f};

    if (s_ready) {
        s_terrainGrain = MapProp_BakeTerrainMaskTexture(&(MapTerrainMaskBakeConfig){
            .width = 1536, .height = 1536,
            .paths = kRoads, .pathCount = (int)(sizeof(kRoads) / sizeof(kRoads[0])),
            .yardCenter = {0,0}, .yardInnerRx = 19, .yardInnerRz = 19,
            .yardOuterRx = 24, .yardOuterRz = 24, .yardIntensity = 212,
            .minX = GD_CORE_MIN_X, .maxX = GD_CORE_MAX_X,
            .minZ = GD_CORE_MIN_Z, .maxZ = GD_CORE_MAX_Z,
            .grainImagePath = "assets/textures/grass_ground_diffuse.png",
        });
        if (s_terrainGrain.id) {
            for (int i = 0; i < s_tileCount; ++i) {
                if (s_tiles[i].model.materialCount > 0)
                    SetMaterialTexture(&s_tiles[i].model.materials[0], MATERIAL_MAP_DIFFUSE, s_terrainGrain);
            }
        }

        s_roadsModel = MapProp_CreateRoadRibbon(kRoads, (int)(sizeof(kRoads) / sizeof(kRoads[0])),
            GdTerrainBedCb, NULL, 1.0f, 0.032f,
            (Color){174, 170, 162, 255}, (Color){142, 138, 130, 255}, 0.88f,
            VillageKit_GetTexture(VK_TEX_STONE));

        enum { ROAD_DEBRIS_CAP = 4200 };
        MapDebrisPlacement *roadItems = (MapDebrisPlacement *)MemAlloc(ROAD_DEBRIS_CAP * sizeof(*roadItems));
        if (roadItems) {
            const int n = MapProp_AppendPathDebris(roadItems, 0, ROAD_DEBRIS_CAP,
                                                   kRoads, (int)(sizeof(kRoads) / sizeof(kRoads[0])),
                                                   7301u, 2.6f, 0.85f);
            s_roadDebris = MapProp_CreateDebrisSystemEx(roadItems, n, (MapDebrisConfig){
                .sampleSurface = GdRoadDebrisSurface, .style = MAP_DEBRIS_MINERAL,
                .scatterChips = true, .drawDistance = 72.0f,
            });
            MemFree(roadItems);
        }

        const Color shallowCol = {84, 116, 89, 255};
        const Color deepCol = {19, 55, 50, 255};
        const Vector2 flow = {0.38f, 0.04f};
        Model waterMesh = MapProp_CreateDepthWaterGrid(
            -560.0f, 560.0f, -560.0f, 560.0f,
            4.0f, GD_WATER_Y, 0.9f,
            shallowCol, deepCol, 2.8f, flow, GdWaterBedCb, NULL);
        MapWaterConfig river = MapProp_DefaultRiverWaterConfig(shallowCol, deepCol, 2.8f, flow, 7731u);
        river.absorption = (Vector3){0.66f, 0.48f, 0.57f};
        river.scatterColor = (Vector3){0.23f, 0.32f, 0.19f};
        river.causticsStrength = 0.15f;
        river.detailStrength = 0.52f;
        river.waveScale = 2.1f;
        river.reflectScale = 1.08f;
        river.bankReflect = 0.84f;
        s_waterSurf = MapProp_WrapDepthWaterModel(waterMesh, river);

        s_sky = MapProp_CreateSkyDome();
        MapMist_Init(&s_mist);
        GdCreateFlora();
    }

    s_solids.count = 0;
    for (int i = 0; i < s_zoneLoadedCount; ++i) MapZoneData_AddColliders(&s_zones[i], &s_solids);

    VillageScene_Init(&s_scene, kSceneGroups, 4);
    MapManager_SetActiveMetadata(&(MapSpatialMetadata){
        .spawnPoint = s_focus,
        .arenaCenter = {0.0f, GD_PLAIN_Y, 0.0f},
        .arenaRadius = 260.0f,
        .hasPlayableRect = true,
        .minX = -270.0f, .maxX = 270.0f,
        .minZ = -260.0f, .maxZ = 270.0f,
    });
    MapManager_RegisterCollisionHooks("GIA_DINH", GiaDinh_ResolveCollision);
    Environment_SetTimeOfDaySpeed(0.0f);
    MapLighting_Init(&s_lighting, kGiaDinhLighting, 3);
    s_lighting.groundBounceTint = (Vector3){0.86f, 0.70f, 0.54f};
    s_lighting.cloudWorldSize = 330.0f;
    s_lighting.cloudPlaneHeight = 125.0f;
    s_lighting.cloudCoverage = 0.44f;
    s_lighting.cloudSoftness = 0.14f;
    s_lighting.cloudWindSpeedScale = 0.64f;
    s_lighting.cloudDetailStrength = 0.85f;
    s_lighting.riverAtmosphere = true;
    s_lighting.waterAltitude = GD_WATER_Y;
    s_sky.cumulus = 1.0f;
    const char *phase = getenv("WUXING_GIA_DINH_PHASE");
    const int initial = phase && phase[0] >= '0' && phase[0] <= '2' && !phase[1] ? phase[0] - '0' : 0;
    MapLighting_SetPhase(&s_lighting, initial, false, &s_sky);
    static const float devClockTimes[] = {0.583333f, 0.75f, 0.0f};
    MapLighting_UseDevTime(&s_lighting, &s_sky, devClockTimes);
    MapManager_SetGrassEditSource(NULL, &s_foliageGrid);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, GdBeforeBakeCb, NULL);
    if (s_waterSurf.ready && !VillageScene_BakeWaterReflections(&s_scene, &s_waterSurf,
            (Rectangle){-128,-128,352,352}, GD_WATER_Y, 2048))
        TraceLog(LOG_WARNING, "Gia Dinh: waterfront reflection bake failed");
    EnvShadow_SetFocus(s_focus, 48.0f);
    if (s_ready) EnvShadow_SetMapCasterCallback(GdShadowCasterCb, NULL);
}

void UpdateGiaDinhMap(float dt)
{
    if (!s_ready || !isfinite(dt) || dt < 0.0f) return;
    s_time += dt;
    MapLighting_Update(&s_lighting, dt, &s_sky);
}

void DrawGiaDinhMap(void)
{
    if (!s_ready) return;
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    const Color tint = s_lighting.current.propTint;
    const MapSurfaceLightingState surfaceState = MapLighting_GetSurfaceState(&s_lighting);
    const bool useBaked = (s_staticShader.shader.id != 0);

    // 1. Baked Vauban citadel, gates, Chợ Bến Nghé shophouses, Ba Son slipways, hát bội & shrine
    VillageScene_DrawOpaque(&s_scene, eye, s_staticShader, &surfaceState, 0, useBaked);

    // 2. Landmark banyans & granite riverside boulders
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
        .minX = GD_CORE_MIN_X, .maxX = GD_CORE_MAX_X,
        .minZ = GD_CORE_MIN_Z, .maxZ = GD_CORE_MAX_Z,
        .clayGradient = {120.0f, 240.0f, 0.0f, 0.0f},
        .clayColorA = {0.51f, 0.44f, 0.32f},
        .clayColorB = {0.47f, 0.41f, 0.32f},
    };
    MapSurface_SetTerrainParams(s_terrainShader, &tp);
    for (int i = 0; i < s_tileCount; ++i) {
        if (MapProp_IsBoxVisible(s_tiles[i].bounds))
            MapSurface_DrawModel(s_tiles[i].model, tint, s_terrainShader.shader, s_terrainGrain);
    }
    if (s_hasDem) {
        MapProp_DrawRegionTiles(&s_region, eye, 7800.0f, tint, s_terrainShader.shader, s_terrainGrain);
    }
    if (s_terrainShader.shader.id) EndShaderMode();

    // 3b. Granite gravel port roads via unified corridor shader.
    if (s_roadsModel.meshCount > 0) {
        const MapSurfaceRoadParams roadParams = MapProp_DefaultRammedEarthRoadParams();
        MapSurface_Begin(s_roadShader, &surfaceState, 0, false);
        MapSurface_SetRoadParams(s_roadShader, &roadParams);
        MapSurface_DrawModel(s_roadsModel, tint, s_roadShader.shader, (Texture2D){0});
        if (s_roadShader.shader.id) EndShaderMode();
    }

    // 4. Overlay aprons
    GdSyncKitContext(false);
    VillageScene_DrawOverlayAndDynamic(&s_scene, s_staticShader, s_batchShader, &surfaceState, 0, useBaked);
    if (s_roadDebris.ready) MapProp_DrawDebrisSystem(&s_roadDebris, eye);

    // 5. Humid delta grass & coastal broadleaf groves
    MapFoliageGrid_Draw(&s_foliageGrid, eye, s_time, (Vector2){0.62f, 0.50f}, 0.24f);
    if (s_forest.ready) MapProp_DrawTreeSystem(&s_forest, s_time, (Vector2){0.62f, 0.50f}, 0.24f);

    // 6. Sky dome last for Early-Z
    MapProp_DrawSkyDome(&s_sky);
}

void DrawTransparentGiaDinhMap(void)
{
    if (!s_ready) return;
    if (s_waterSurf.ready) MapProp_DrawWaterOverlay(&s_waterSurf, s_time);
}

void UnloadGiaDinhMap(void)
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
        s_tiles[i] = (GdTerrainTile){0};
    }
    s_tileCount = 0;
    if (s_hasDem) MapProp_UnloadRegionTerrain(&s_region);
    s_hasDem = false;
    if (s_roadsModel.meshCount > 0) UnloadModel(s_roadsModel);
    s_roadsModel = (Model){0};
    MapProp_UnloadDebrisSystem(&s_roadDebris);
    MapProp_UnloadWaterSurface(&s_waterSurf);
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
